# SPDX-License-Identifier: GPL-3.0-or-later
"""Trains the evaluation network of docs/NEURAL.md, stage 1.

    ./selfplay ENABLE.txt s.tsv 200000 100000 sample 1
    ./selfplay features ENABLE.txt s.tsv s.feat
    python3 tools/train.py --data s.feat --out run1 --epochs 3

    # Two GPUs, and shards kept as text (a twentieth of the size) that become inputs as they are read:
    torchrun --nproc_per_node=2 tools/train.py --data shards/*.tsv --val held.feat --out run2 --epochs 1 \\
        --selfplay ./selfplay --words ENABLE.txt --tokens lines --width 256 --batch 2048

Inputs are the records that `selfplay features` writes, read with tools/features.py.  The network
is a transformer encoder (6 layers, width 128, 8 heads by default) over one token for each of the
27 tile types, one for the game state, one summary token and the board, in one of two forms:

  --tokens squares   a token a square: 254 tokens, about 1.2 million parameters by default
  --tokens lines     a token a row and a token a column, each holding its 15 squares and the
                     letters that fit along it: 59 tokens, so several times cheaper at one width
  --tokens fast      no transformer at all: the rows and columns pass two small layers and are added
                     up, a few microseconds a look, for the end of every play-out (class FastNet)

and judges a position before a move, as the player to move sees it, or with --view after right
after one, as the player who made it sees it before drawing (`selfplay features ... after`).
With --base static such a net starts from what the static evaluation says there (the score, the
value of the tiles kept, the win model) and learns only what to add to it.  With --deals K --ahead A
it also learns, with weight A against 1 - A for the game's result, what the static evaluation
says two plies later on the mean of K deals: a label with far less luck in it.  Its points tell
moves apart best, and a few of them are lost in a loss made for final spreads: --ahead-points W
gives their squared error (in hundreds of points) a weight of its own.

Shards of `selfplay ... candidates M deals K` hold several moves of each position, judged on the same
deals (--deals K --ahead 1).  What tells moves apart is the differences between them, which then
carry little luck; what they share, the luck of the deals, is most of what is left over.  So the
loss takes the two apart: the squared errors of the differences within a position and of its mean,
each divided by what the static evaluation gets, which makes the loss 1 before training.  Held-out
shards of this kind also show `gain`: how much better the net's choice among a position's moves is
than the static evaluation's.

From the summary token it predicts the final result for the side to move as win, draw or loss
(cross-entropy) and the final spread in hundreds of points (squared error, weight 0.15).  The
labels come from static players' games, so the net learns how static players convert positions.
The board is the same with its rows and columns swapped, so half the positions of each pass,
picked at random, are turned that way.

The shards are read a piece at a time, in a random order that depends only on the seed, and a
piece's records go to the training device as they are and become inputs there; neither the data
nor its inputs need fit in memory.  Positions are split into training and validation by game (all
of a game's positions on one side), unless --val names held-out shards (docs/NEURAL.md: base
seeds 900000 and above).  On a CPU the run is reproducible: the same data, seed and thread count
give the same losses and the same weights on the same machine.  On a GPU it uses half precision
and faster kernels that are not exactly repeatable.

The output folder gets `model.pt` (the weights, a plain state dict) and `train.json` (the
settings, the data with its SHA-256, and the losses before training and after each pass), both
rewritten after every pass and every --save-minutes in between, so a session cut short keeps what
it finished.  --max-hours stops a run cleanly before a session's own limit would kill it.  --init
goes on from the weights of a net of the same shape: what one lesson taught serves the next.

Only ENABLE shards are accepted unless --lexicon names the word list: a net for a list
Tilefish has no right to publish is the owner's decision (docs/NEURAL.md).
"""
import argparse
import hashlib
import json
import math
import os
import platform
import queue
import subprocess
import sys
import tempfile
import threading
import time

# tools/ holds a profile.py, which would hide the standard library's profile module that PyTorch
# imports while training; Python and pytest put tools/ first, so move it to the end.
_HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:] = [p for p in sys.path if os.path.abspath(p or os.curdir) != _HERE] + [_HERE]

import numpy as np  # noqa: E402
import torch  # noqa: E402
import torch.distributed as dist  # noqa: E402
from torch import nn  # noqa: E402

import features as ft  # noqa: E402

SIDE, SQUARES, TILE_TYPES = 15, 225, 27
TOKENS = SQUARES + TILE_TYPES + 2  # squares, tile types, game state, summary
LINE_TOKENS = 2 * SIDE + TILE_TYPES + 2  # rows, columns, tile types, game state, summary
LINE_FEATURES = 59  # a square as its line sees it: tile, blank, premium and the letters that fit that way
SPREAD_WEIGHT = 0.15
SPREAD_SCALE = 100.0
# Fixed input scaling (the features are raw counts and points): held tiles, unseen tiles,
# then the state: scores, spread, tiles in the bag, opponent's rack, scoreless turns.
TILE_SCALE = (7.0, 12.0, 1.0)
STATE_SCALE = (500.0, 500.0, 200.0, 100.0, 7.0, 6.0)
AT = {name: ft.RECORD.fields[name][1] for name in ft.RECORD.names}  # where each field starts in a record
TURNED = torch.arange(SQUARES).view(SIDE, SIDE).T.flatten()


class LineStem(nn.Module):
    """A line's token from its 15 squares: each square's features to `channels` numbers, two rounds of looking `reach`
    squares along the line, the same everywhere, and then all 15 together."""
    def __init__(self, features, width, channels=32, reach=3):
        super().__init__()
        self.square = nn.Linear(features, channels)
        self.along = nn.ModuleList(nn.Conv1d(channels, channels, 2 * reach + 1, padding=reach) for _ in range(2))
        self.join = nn.Linear(SIDE * channels, width)

    def forward(self, lines):  # [n, 30, 15 * features]
        n = len(lines)
        x = self.square(lines.reshape(n * 2 * SIDE, SIDE, -1)).transpose(1, 2)
        for conv in self.along:
            x = x + conv(nn.functional.gelu(x))
        return self.join(nn.functional.gelu(x).flatten(1)).view(n, 2 * SIDE, -1)


class Net(nn.Module):
    def __init__(self, layers=6, width=128, heads=8, ff=4, tokens="squares", base="none", stem="flat", fit=False, see_base=False):
        super().__init__()
        self.base, self.fit, self.see_base = base == "static", fit, see_base
        if tokens == "squares":
            self.squares = nn.Linear(ft.SQUARE_FEATURES, width)
        elif stem == "conv":
            self.lines = LineStem(LINE_FEATURES + 2 * fit, width)
        else:
            self.lines = nn.Linear(SIDE * (LINE_FEATURES + 2 * fit), width)
        self.tiles = nn.Linear(3, width)
        self.state = nn.Linear(6 + 2 * see_base, width)
        self.summary = nn.Parameter(torch.zeros(1, 1, width))
        self.place = nn.Parameter(torch.zeros(1, TOKENS if tokens == "squares" else LINE_TOKENS, width))
        nn.init.normal_(self.summary, std=0.02)
        nn.init.normal_(self.place, std=0.02)
        layer = nn.TransformerEncoderLayer(width, heads, ff * width, dropout=0.0, activation="gelu",
                                           batch_first=True, norm_first=True)
        self.encoder = nn.TransformerEncoder(layer, layers, enable_nested_tensor=False)
        self.norm = nn.LayerNorm(width)
        self.wdl = nn.Linear(width, 3)
        self.spread = nn.Linear(width, 1)
        if self.base:  # before training the net says what the static evaluation says
            for p in (self.wdl.weight, self.wdl.bias, self.spread.weight, self.spread.bias):
                nn.init.zeros_(p)
            with torch.no_grad():
                self.wdl.bias[1] = -4.0  # draws are rare
        self.register_buffer("tile_scale", torch.tensor(TILE_SCALE))
        self.register_buffer("state_scale", torch.tensor(STATE_SCALE))

    @staticmethod
    def line_inputs(squares, tiles=None):
        """[n, 30, 885]: the 15 rows with the letters that fit across, then the 15 columns with those that fit down.
        With `tiles`, [n, 30, 915]: also how likely an unseen tile fits each square that way, and how many of 7 held do."""
        grid = squares.reshape(-1, SIDE, SIDE, ft.SQUARE_FEATURES)
        turned = grid.transpose(1, 2)
        columns = torch.cat([turned[..., :33], turned[..., LINE_FEATURES:]], dim=-1)
        lines = torch.cat([grid[..., :LINE_FEATURES], columns], dim=1)
        if tiles is not None:
            letters = lines[..., 33:]  # [n, 30, 15, 26]; a blank fits wherever a letter does
            counts = tiles[:, 1:, :] * tiles.new_tensor([1 / 7, 0.0, 1.0])
            fit = torch.einsum("nlsk,nkc->nlsc", letters, counts[..., [2, 0]])
            blank = (tiles[:, 0, :] * tiles.new_tensor([1 / 7, 0.0, 1.0]))[:, None, None, [2, 0]]
            lines = torch.cat([lines, fit + letters.amax(-1, keepdim=True) * blank], dim=-1)
        return lines.flatten(2)

    def forward(self, squares, tiles, state, base=None):
        """Loss, draw and win logits and the final spread; `base` [n, 2]: the static evaluation's spread and log-odds."""
        n = squares.shape[0]
        board = self.squares(squares) if hasattr(self, "squares") else self.lines(self.line_inputs(squares, tiles if self.fit else None))
        state = state / self.state_scale
        if self.see_base:
            state = torch.cat([state, base / base.new_tensor([200.0, 4.0])], dim=1)
        x = torch.cat([board, self.tiles(tiles / self.tile_scale),
                       self.state(state)[:, None], self.summary.expand(n, -1, -1)], dim=1)
        h = self.norm(self.encoder(x + self.place))[:, -1]
        wdl, spread = self.wdl(h), self.spread(h).squeeze(-1)
        if self.base:
            wdl = wdl + base[:, 1:] * base.new_tensor([-0.5, 0.0, 0.5])
            spread = spread + base[:, 0] / SPREAD_SCALE
        return wdl, spread


class FastNet(nn.Module):
    """A net cheap enough to judge the end of every play-out (--tokens fast).

    Every row and every column passes two small layers: what stands on each of its squares (a letter, a blank; on an
    empty one the letters that do not fit along the line) together with the tiles kept and unseen and the state, and
    then a mix of what came out.  Lines with the same premium squares share their weights, a row with a column too, so
    that turning the board changes nothing.  The lines are added up and meet the tiles once more in a last layer."""
    INPUTS, ABOUT = 26 + 1 + 26, 3 * TILE_TYPES + 6

    def __init__(self, width=64, base="none", second=0, last=32, **_):
        super().__init__()
        kinds, second, self.base = SIDE // 2 + 1, second or width, base == "static"
        self.squares = nn.Parameter(torch.empty(kinds, SIDE * self.INPUTS, width).uniform_(-0.05, 0.05))
        self.line_bias = nn.Parameter(torch.empty(kinds, width).uniform_(-0.1, 0.1))
        self.tiles = nn.Linear(self.ABOUT, kinds * width, bias=False)
        self.join = nn.Linear(width, second)
        self.end = nn.Linear(second + self.ABOUT, last)
        self.wdl, self.spread = nn.Linear(last, 3), nn.Linear(last, 1)
        if self.base:  # before training the net says what the static evaluation says
            for p in (self.wdl.weight, self.wdl.bias, self.spread.weight, self.spread.bias):
                nn.init.zeros_(p)
            with torch.no_grad():
                self.wdl.bias[1] = -4.0  # draws are rare
        self.register_buffer("tile_scale", torch.tensor(TILE_SCALE))
        self.register_buffer("state_scale", torch.tensor(STATE_SCALE))
        self.register_buffer("kind", torch.tensor([min(i, SIDE - 1 - i) for i in range(SIDE)] * 2), persistent=False)

    @staticmethod
    def line_inputs(squares):
        """[n, 30, 795]: the 15 rows, then the 15 columns, with what stands on each of their 15 squares."""
        grid = squares.reshape(-1, SIDE, SIDE, ft.SQUARE_FEATURES)
        there, empty = grid[..., 1:28], grid[..., :1]
        across, down = (torch.cat([there, empty - empty * grid[..., at:at + 26]], dim=-1) for at in (33, 59))
        return torch.cat([across, down.transpose(1, 2)], dim=1).flatten(2)

    def forward(self, squares, tiles, state, base=None):
        about = torch.cat([(tiles / self.tile_scale).transpose(1, 2).flatten(1), state / self.state_scale], dim=1)
        lines = torch.bmm(self.line_inputs(squares).transpose(0, 1), self.squares[self.kind]).transpose(0, 1)
        lines = lines + self.line_bias[self.kind] + self.tiles(about).view(len(about), SIDE // 2 + 1, -1)[:, self.kind]
        pooled = torch.relu(self.join(torch.relu(lines))).mean(1)
        h = torch.relu(self.end(torch.cat([pooled, about], dim=1)))
        wdl, spread = self.wdl(h), self.spread(h).squeeze(-1)
        if self.base:
            wdl = wdl + base[:, 1:] * base.new_tensor([-0.5, 0.0, 0.5])
            spread = spread + base[:, 0] / SPREAD_SCALE
        return wdl, spread


def make(shape):
    """An untrained net of a shape from net_args."""
    return (FastNet if shape["tokens"] == "fast" else Net)(**shape)


def net_args(config):
    """The net's shape from a run's settings (runs before 22 December 2026 all used squares)."""
    return {**{k: config[k] for k in ("layers", "width", "heads", "ff")}, "tokens": config.get("tokens", "squares"),
            "base": config.get("base", "none"), "stem": config.get("stem", "flat"), "fit": config.get("fit", False),
            "see_base": config.get("see_base", False)}


def _int16(raw, at):
    v = raw[:, at].int() + 256 * raw[:, at + 1].int()
    return torch.where(v < 32768, v, v - 65536)


def expand(raw, premium, turn=None):
    """(squares, tiles, state, result class, spread) of records as bytes [n, 2099], on their own device.

    The inputs are the numbers of features.tensors.  `turn` [n] marks positions to give with rows
    and columns swapped; the premium squares are symmetric and the targets stand.
    """
    n = len(raw)
    board = raw[:, AT["board"]:AT["board"] + SQUARES]
    across, down = (raw[:, AT[k]:AT[k] + 4 * SQUARES].reshape(n, SQUARES, 4) for k in ("xchk_across", "xchk_down"))
    if turn is not None:
        at, one = TURNED.to(raw.device), turn[:, None]
        board = torch.where(one, board[:, at], board)
        across, down = (torch.where(one[..., None], down[:, at], across), torch.where(one[..., None], across[:, at], down))
    bit = torch.arange(8, dtype=torch.uint8, device=raw.device)
    letters = [((m[..., None] >> bit) & 1).flatten(2)[..., 1:27] for m in (across, down)]
    squares = torch.cat([nn.functional.one_hot((board & 31).long(), 27).byte(), (board >> 7)[..., None],
                         nn.functional.one_hot(premium, 5).byte().expand(n, -1, -1)] + letters, dim=-1).float()
    held, unseen = (raw[:, AT[k]:AT[k] + TILE_TYPES].float() for k in ("rack", "unseen"))
    tiles = torch.stack([held, unseen, unseen / unseen.sum(1, keepdim=True).clamp(min=1)], dim=-1)
    mine, theirs = _int16(raw, AT["my_score"]), _int16(raw, AT["opp_score"])
    state = torch.stack([mine, theirs, mine - theirs] + [raw[:, AT[k]].int() for k in ("bag", "opp_n", "zeros")], dim=1)
    return squares, tiles, state.float(), raw[:, AT["result"]].long(), _int16(raw, AT["final_spread"]).float() / SPREAD_SCALE


def look_ahead(raw):
    """[n, 2] the chance of winning and the spread that a look two plies ahead gives (None: the records have none)."""
    at = ft.RECORD_AFTER.itemsize
    return raw[:, at:at + 8].clone(memory_format=torch.contiguous_format).view(torch.float32) if raw.shape[1] > at else None


def static_base(raw):
    """[n, 2] what the static evaluation says of records of the view after a move (None: of the other view)."""
    at = ft.RECORD.itemsize
    # A copy, always: a slice of one record or none counts as contiguous where it is, off a float's boundary.
    return raw[:, at:at + 8].clone(memory_format=torch.contiguous_format).view(torch.float32) if raw.shape[1] > at else None


def open_shard(path):
    """(meta, premium, records) like features.read, with the records memory-mapped."""
    with open(path, "rb") as f:
        head = f.read(65536)
    meta, premium, start = ft.parse_header(head, path)
    size, kind = os.path.getsize(path) - start, ft.record_type(meta)
    if size % kind.itemsize:
        raise ValueError(f"{path}: {size} bytes of records is not a whole number of records (cut short?)")
    if size == 0:
        return meta, premium, np.zeros(0, kind)
    return meta, premium, np.memmap(path, dtype=kind, mode="r", offset=start)


def is_validation(shard, game, fraction):
    """True for positions whose game falls in the validation part (a fixed hash of shard and game)."""
    with np.errstate(over="ignore"):
        z = (np.asarray(game, np.uint64) + np.uint64(1)) * np.uint64(0x9E3779B97F4A7C15)
        z += (np.asarray(shard, np.uint64) + np.uint64(1)) * np.uint64(0xD1B54A32D192ED03)
        z ^= z >> np.uint64(30)  # SplitMix64's finaliser
        z *= np.uint64(0xBF58476D1CE4E5B9)
        z ^= z >> np.uint64(27)
        z *= np.uint64(0x94D049BB133111EB)
        z ^= z >> np.uint64(31)
    return (z % np.uint64(1_000_000)).astype(np.float64) < fraction * 1_000_000


def judged_parts(win, points, seen, group):
    """How far chances of winning and spreads [n] are from the look ahead's `seen` [n, 2]: the mean square of the two for
    the differences between the moves of a position (`group` records in a row), then of the two for a position's mean."""
    off = (torch.stack([win, points / SPREAD_SCALE], 1) - seen / seen.new_tensor([1.0, SPREAD_SCALE])).view(-1, group, 2)
    mean = off.mean(1, keepdim=True)
    return torch.cat([((off - mean) ** 2).mean((0, 1)), (mean ** 2).mean((0, 1))])


def judged_weights(group, size):
    """Weights for judged_parts by which the static evaluation, whose parts are `size`, loses 1: a position gives
    group - 1 differences and one mean, each counted in units of the luck and of the errors in it at the start."""
    return size.new_tensor([group - 1, group - 1, 1, 1]) / (2 * group) / size.clamp(min=1e-12)


def static_parts(part, group):
    base = static_base(part)
    return judged_parts(torch.sigmoid(base[:, 1]), base[:, 0], look_ahead(part), group)


def wdl_class(result):
    """0 loss, 1 draw, 2 win, from the features' result (0, 0.5, 1)."""
    return np.rint(np.asarray(result) * 2).astype(np.int64)


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def plies(path):
    """The ply (second column) of every position of a text shard."""
    data = np.fromfile(path, np.uint8)
    data = data[np.flatnonzero(data[:4096] == 10)[0] + 1:]  # past the header line
    tabs = np.flatnonzero(data == 9).reshape(-1, 5)[:, :2]  # game<TAB>ply<TAB>...: five tabs a line
    ply = np.zeros(len(tabs), np.int64)
    for k in range(int((tabs[:, 1] - tabs[:, 0]).max(initial=1)) - 1):
        at = tabs[:, 0] + 1 + k
        ply = np.where(at < tabs[:, 1], 10 * ply + data[np.minimum(at, len(data) - 1)] - 48, ply)
    return ply


class Shard:
    """A file of positions: network inputs (`selfplay features`), or the text of `selfplay` (.tsv)."""

    def __init__(self, path, lexicon, selfplay=None, words=None, view="move", deals=0):
        self.path, self.tool, self.text = path, (selfplay, words), path.endswith(".tsv")
        self.view, self.rows, seen_as = view, None, view  # rows: the lines used (None: all)
        if self.text:
            if not all(self.tool):
                raise SystemExit(f"train: {path} is text; name the converter and its word list with --selfplay and --words")
            with open(path, "rb") as f:
                self.head = f.readline()
                self.n = sum(block.count(b"\n") for block in iter(lambda: f.read(1 << 20), b""))
            head = self.head.decode("ascii").split()
            if head[:3] != ["#", "tilefish", "selfplay"]:
                raise SystemExit(f"train: {path} is not a self-play shard")
            meta = dict(field.split("=", 1) for field in head[4:])
            # In the first `random` plies the game did not go on with the static player's move.
            if view == "after" and "candidates" not in meta:
                self.rows = np.flatnonzero(plies(path) >= int(meta["random"])).astype(np.uint32)
                self.n = len(self.rows)
        else:
            meta, self.premium, self.recs = open_shard(path)
            self.n, seen_as = len(self.recs), meta.get("view", "move")
        # `group` records in a row belong together, the moves judged in one position; n counts such groups.
        self.group, found, made_with = int(meta.get("candidates", 1)), int(meta.get("deals", 0)), meta.get("lexicon", "")
        self.net = meta.get("net", "")  # the net that judged where the look ahead stopped, if one did
        self.deals = deals if self.text and self.group == 1 else found
        if self.deals != deals and (deals or self.group == 1):
            raise SystemExit(f"train: {path} was made with deals={found}, not {deals} (--deals)")
        if not self.text:
            self.n, rest = divmod(self.n, self.group)
            if rest:
                raise SystemExit(f"train: {path} ends in the middle of a position's moves (cut short?)")
        if seen_as != view:
            raise SystemExit(f"train: {path} holds positions of the view '{seen_as}', not '{view}' (--view)")
        if made_with != lexicon:
            raise SystemExit(f"train: {path} was made with lexicon '{made_with}'; only '{lexicon}' is accepted "
                             "(name another word list with --lexicon; do not mix lists)")
        self.info = {"file": os.path.basename(path), "lexicon": made_with, "positions": self.n * self.group, "sha256": sha256(path)}

    def reader(self):
        """A function that takes group numbers and gives (premium squares, their records as bytes, in that order)."""
        size = ft.record_type({"view": self.view, "deals": self.deals}).itemsize
        if not self.text:
            raw = self.recs[:self.n * self.group].view(np.uint8).reshape(self.n, self.group * size)

            def read(idx):
                order = np.argsort(idx)  # from the front of the file to the back
                out = np.empty((len(idx), self.group * size), np.uint8)
                out[order] = raw[idx[order]]
                return self.premium, out.reshape(-1, size)
            return read
        with open(self.path, "rb") as f:
            lines = f.read().split(b"\n")[1:-1]
        after = ["after"] + (["deals", str(self.deals)] if self.deals and self.group == 1 else []) if self.view == "after" else []

        def read(idx):
            with tempfile.TemporaryDirectory() as d:
                src, dst = os.path.join(d, "piece.tsv"), os.path.join(d, "piece.feat")
                with open(src, "wb") as f:
                    f.write(self.head + b"\n".join([lines[i] for i in (idx if self.rows is None else self.rows[idx])]) + b"\n")
                subprocess.run([self.tool[0], "features", self.tool[1], src, dst, *after], check=True, capture_output=True)
                _, premium, recs = open_shard(dst)
                return premium, np.array(recs).view(np.uint8).reshape(len(idx) * self.group, size)
        return read


def pieces(shards, keep, size, rng, rank=0, world=1):
    """One pass over the shards in a random order: (premium squares, records, which to turn) a piece at a time.

    `keep` holds the group numbers to use of each shard (None: all), `size` counts records.  Of every piece a process
    takes each world-th group from its rank on, so its batches make up the batches of a single process.
    """
    for s in rng.permutation(len(shards)):
        order = rng.permutation(shards[s].n) if keep[s] is None else rng.permutation(keep[s])
        turn = rng.random(len(order)) < 0.5
        read, group = shards[s].reader(), shards[s].group
        for i in range(0, len(order), size // group):
            n = len(order[i:i + size // group]) // world * world
            if n:
                yield *read(order[i:i + n][rank::world]), np.repeat(turn[i:i + n][rank::world], group)


def steps_in_a_pass(counts, size, batch, world):
    return sum(math.ceil(min(size, n - i) // world / (batch // world)) for n in counts for i in range(0, n, size))


def ahead(items):
    """The same items, the next one made in a thread while the last one is in use."""
    q = queue.Queue(maxsize=1)

    def work():
        try:
            for item in items:
                q.put((item, None))
            q.put((None, None))
        except BaseException as e:  # noqa: BLE001 - raised again below, in the thread that asked
            q.put((None, e))
    threading.Thread(target=work, daemon=True).start()
    while True:
        item, error = q.get()
        if error is not None:
            raise error
        if item is None:
            return
        yield item


def outputs(net, inputs, amp, base):
    squares, tiles, state = inputs[:3]
    with torch.autocast(squares.device.type, torch.float16, enabled=amp):
        logits, pred = net(squares, tiles, state, base)
    return logits.float(), pred.float()


def expected_score(logits):
    """A win counts 1, a draw a half."""
    return logits.softmax(1) @ logits.new_tensor([0.0, 0.5, 1.0])


def judged_loss(net, inputs, amp, base, seen, group, weights):
    """What is minimised when the moves of a position are judged together: 1 for the static evaluation at the start."""
    logits, pred = outputs(net, inputs, amp, base)
    return judged_parts(expected_score(logits), pred * SPREAD_SCALE, seen, group) @ weights


def evaluate_judged(net, raw, premium, batch, group, amp=False, world=1):
    """On positions with `group` moves judged: the loss and its parts (`left`; 1 is as far off as the static evaluation),
    and `gain`: by how many points (hundredths of a chance of winning) the net's choice among them beats the static
    evaluation's.  The look ahead is the judge; the luck in it averages out, for the net has not seen these."""
    net.eval()
    sums = torch.zeros(11, dtype=torch.float64, device=raw.device)
    with torch.no_grad():
        for part in raw.split(max(1, batch // group) * group):
            seen, n = look_ahead(part), len(part) // group
            logits, pred = outputs(net, expand(part, premium), amp, static_base(part))
            win = expected_score(logits)
            label = seen[:, 0].view(n, group)
            better = 100 * (label.gather(1, win.view(n, group).argmax(1, keepdim=True))[:, 0] - label[:, 0])
            sums += torch.cat([judged_parts(win, pred * SPREAD_SCALE, seen, group) * n, static_parts(part, group) * n,
                               torch.stack([better.sum(), (better ** 2).sum(), better.new_tensor(n)])]).double()
    if world > 1:
        dist.all_reduce(sums)
    net.train()
    n = sums[10].item()
    if not n:
        return None
    gain, square = sums[8].item() / n, sums[9].item() / n
    return {"loss": round((sums[:4] @ judged_weights(group, sums[4:8])).item(), 6),
            "left": [round(v, 4) for v in (sums[:4] / sums[4:8]).tolist()],
            "gain": round(gain, 4), "gain_error": round(math.sqrt(max(0.0, square - gain * gain) / n), 4), "judged": int(n)}


def losses(net, inputs, amp=False, base=None, ahead=None, weight=0.0, points=SPREAD_WEIGHT):
    """(what is minimised, cross-entropy of the result, squared error of the spread, accuracy); `ahead` [n, 2] with
    `weight` > 0 adds the look ahead's labels, its spread with the weight `points`."""
    wdl, spread = inputs[3:]
    logits, pred = outputs(net, inputs, amp, base)
    ce = nn.functional.cross_entropy(logits, wdl)
    mse = nn.functional.mse_loss(pred, spread)
    total = ce + SPREAD_WEIGHT * mse
    if weight and len(logits):
        z = logits.log_softmax(1)  # the expected score, a draw counting half, and what is left of 1
        win, rest = torch.logaddexp(z[:, 2], z[:, 1] - math.log(2)), torch.logaddexp(z[:, 0], z[:, 1] - math.log(2))
        seen = -(ahead[:, 0] * win + (1 - ahead[:, 0]) * rest).mean() + points * nn.functional.mse_loss(pred, ahead[:, 1] / SPREAD_SCALE)
        total = (1 - weight) * total + weight * seen
    return total, ce, mse, (logits.argmax(1) == wdl).float().mean()


def evaluate(net, raw, premium, batch, amp=False, world=1):
    """Mean loss, cross-entropy, spread error and accuracy over records on the device (all processes' together)."""
    net.eval()
    sums = torch.zeros(5, dtype=torch.float64, device=raw.device)
    with torch.no_grad():
        for part in raw.split(batch):
            sums += torch.stack([v.double() for v in losses(net, expand(part, premium), amp, static_base(part))] + [sums.new_ones(())]) * len(part)
    if world > 1:
        dist.all_reduce(sums)
    net.train()
    if not sums[4]:
        return None
    loss, ce, mse, acc = (sums[:4] / sums[4]).tolist()
    return {"loss": round(loss, 6), "wdl_ce": round(ce, 6), "spread_mse": round(mse, 6), "wdl_accuracy": round(acc, 6)}


def parse(argv):
    a = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    a.add_argument("--data", nargs="+", required=True, help="shards to train on: features files, or .tsv with --selfplay")
    a.add_argument("--val", nargs="*", default=[], help="held-out shards (else a split by game)")
    a.add_argument("--val-fraction", type=float, default=0.05)
    a.add_argument("--out", required=True)
    a.add_argument("--lexicon", default="ENABLE", help="the word list every shard must be made with")
    a.add_argument("--selfplay", help="the selfplay program, which turns .tsv shards into inputs")
    a.add_argument("--words", help="the word list file it needs for that")
    a.add_argument("--view", choices=["move", "after"], default="move", help="judge positions before a move, or right after one")
    a.add_argument("--base", choices=["none", "static"], default="none", help="static: learn what to add to the static evaluation")
    a.add_argument("--deals", type=int, default=0, help="deals of a look two plies ahead for each position (--view after)")
    a.add_argument("--ahead", type=float, default=0.0, help="weight of that look as a label, against 1 less it for the result")
    a.add_argument("--ahead-points", type=float, default=SPREAD_WEIGHT, help="weight of its spread's squared error")
    a.add_argument("--init", help="weights to start from (a model.pt of the same shape) instead of random ones")
    a.add_argument("--tokens", choices=["squares", "lines", "fast"], default="squares")
    a.add_argument("--stem", choices=["flat", "conv"], default="flat", help="conv: a line's token looks along the line first (--tokens lines)")
    a.add_argument("--fit", action="store_true", help="tell each square how likely unseen tiles fit it, and how many held ones do")
    a.add_argument("--see-base", action="store_true", help="the static evaluation's numbers as inputs too (--base static)")
    a.add_argument("--layers", type=int, default=6)
    a.add_argument("--width", type=int, default=128)
    a.add_argument("--heads", type=int, default=8)
    a.add_argument("--ff", type=int, default=4, help="feed-forward width as a multiple of the model width")
    a.add_argument("--epochs", type=int, default=3)
    a.add_argument("--batch", type=int, default=512, help="positions a step, over all processes")
    a.add_argument("--piece", type=int, default=1 << 19, help="positions read at a time")
    a.add_argument("--lr", type=float, default=3e-4)
    a.add_argument("--weight-decay", type=float, default=0.01)
    a.add_argument("--warmup", type=float, default=0.02, help="share of the steps spent warming up")
    a.add_argument("--last-lr", type=float, default=0.1, help="the rate at the end, as a share of --lr")
    a.add_argument("--no-turn", action="store_true", help="never swap rows and columns")
    a.add_argument("--seed", type=int, default=1)
    a.add_argument("--threads", type=int, default=0, help="CPU threads (0: PyTorch's default)")
    a.add_argument("--device", default="auto", help="auto, cpu or cuda")
    a.add_argument("--full-precision", action="store_true", help="no half precision on a GPU")
    a.add_argument("--save-minutes", type=float, default=20.0)
    a.add_argument("--max-hours", type=float, default=math.inf, help="stop after the piece in hand once this has passed")
    return a.parse_args(argv)


def main(argv=None):
    started = time.time()
    args = parse(argv)
    rank, world, local = (int(os.environ.get(k, d)) for k, d in (("RANK", 0), ("WORLD_SIZE", 1), ("LOCAL_RANK", 0)))
    if (args.see_base and args.base == "none") or ((args.stem != "flat" or args.fit) and args.tokens != "lines"):
        raise SystemExit("train: --see-base needs --base static, --stem conv and --fit need --tokens lines")
    if (args.base != "none" or args.deals) and args.view != "after":
        raise SystemExit("train: --base static and --deals need --view after")
    if not 0 <= args.ahead <= 1 or (args.ahead > 0) != (args.deals > 0):
        raise SystemExit("train: --ahead between 0 and 1, and --deals, go together")
    if args.threads:
        torch.set_num_threads(args.threads)
    gpu = args.device == "cuda" or (args.device == "auto" and torch.cuda.is_available())
    device = torch.device("cuda", local) if gpu else torch.device("cpu")
    amp = gpu and not args.full_precision
    if world > 1:
        if args.batch % world or not args.val:
            raise SystemExit("train: several processes need a batch they can share evenly, and held-out shards (--val)")
        dist.init_process_group("nccl" if gpu else "gloo")
    if gpu:
        torch.cuda.set_device(device)
    torch.manual_seed(args.seed)
    torch.use_deterministic_algorithms(not gpu)
    size, share = max(1, args.piece // args.batch) * args.batch, args.batch // world

    shards = [Shard(p, args.lexicon, args.selfplay, args.words, args.view, args.deals) for p in args.data]
    group = shards[0].group
    if any(s.group != group for s in shards) or args.batch % (world * group):
        raise SystemExit("train: every shard needs the same number of moves judged in a position, and --batch a multiple of it")
    if group > 1 and args.ahead != 1:
        raise SystemExit("train: moves judged in a position have only the look ahead's labels (--ahead 1)")
    keep = [None] * len(shards)
    if args.val:
        held = [Shard(p, args.lexicon, args.selfplay, args.words, args.view) for p in args.val]
        val_rows = [np.arange(s.n)[rank::world] for s in held]
    else:
        if any(s.text for s in shards):
            raise SystemExit("train: text shards need held-out shards (--val)")
        held = shards
        masks = [is_validation(np.full(s.n, i), s.recs["game"][::group], args.val_fraction) for i, s in enumerate(shards)]
        keep, val_rows = [np.flatnonzero(~m) for m in masks], [np.flatnonzero(m) for m in masks]
    if any(s.group != held[0].group for s in held) or (held[0].group > 1) != (group > 1):
        raise SystemExit("train: held-out shards must be of one kind, with moves judged in a position if --data has them")
    if len({s.net for s in shards + held}) > 1:
        raise SystemExit("train: the shards' moves were not all judged by the same net")
    counts = [s.n if k is None else len(k) for s, k in zip(shards, keep)]
    if not sum(counts):
        raise SystemExit("train: no training positions")

    def to_device(premium, *arrays):
        if not np.array_equal(premium, layout):
            raise SystemExit("train: the shards have different board layouts")
        return [torch.from_numpy(x).to(device) for x in arrays]

    first = next(i for i, n in enumerate(counts) if n)
    sample = (np.arange(counts[first]) if keep[first] is None else keep[first])[:(1 << 16) // group]
    layout, raw = shards[first].reader()(sample[rank::world])
    premium = torch.from_numpy(layout.astype(np.int64)).to(device)
    before = to_device(layout, raw)[0]
    val_raw = torch.cat([to_device(*s.reader()(rows))[0] for s, rows in zip(held, val_rows)])
    weights = None
    if group > 1:  # the same in every process
        parts = static_parts(before, group)
        if world > 1:
            dist.all_reduce(parts)
        weights = judged_weights(group, parts / world)

    def measure(raw, group):
        if group > 1:
            return evaluate_judged(net, raw, premium, share, group, amp, world)
        return evaluate(net, raw, premium, share, amp, world)

    config = {k: getattr(args, k) for k in ("tokens", "layers", "width", "heads", "ff", "epochs", "batch", "piece", "lr",
                                            "weight_decay", "warmup", "seed", "val_fraction", "lexicon")}
    config.update(turn=not args.no_turn, precision="half" if amp else "full", view=args.view, base=args.base, deals=args.deals, ahead=args.ahead,
                  ahead_points=args.ahead_points, candidates=group, stem=args.stem, fit=args.fit, see_base=args.see_base,
                  last_lr=args.last_lr, judged_by=shards[0].net)
    net = make(net_args(config))
    if args.init:
        try:
            net.load_state_dict(torch.load(args.init, map_location="cpu", weights_only=True))
        except RuntimeError as e:  # it lists every tensor that is missing, unknown or of another shape
            raise SystemExit(f"train: {args.init} is not a net of this shape\n{e}")
        config["init"] = sha256(args.init)
    net = net.to(device)
    model = nn.parallel.DistributedDataParallel(net, device_ids=[local] if gpu else None) if world > 1 else net
    opt = torch.optim.AdamW(net.parameters(), lr=args.lr, weight_decay=args.weight_decay, fused=gpu)
    scaler = torch.amp.GradScaler(device.type, enabled=amp)
    steps = args.epochs * steps_in_a_pass(counts, size // group, args.batch // group, world)
    warm = max(1, int(args.warmup * steps))
    sched = torch.optim.lr_scheduler.LambdaLR(
        opt, lambda s: min(1.0, (s + 1) / warm) * (
            args.last_lr + (1 - args.last_lr) / 2 * (1 + math.cos(math.pi * min(1.0, s / max(1, steps))))))
    rng = np.random.default_rng(args.seed)

    record = {
        "network": "docs/NEURAL.md stage 1",
        "config": config,
        "parameters": sum(p.numel() for p in net.parameters()),
        "tokens": 2 * SIDE if args.tokens == "fast" else net.place.shape[1],
        "targets": {"wdl": "cross-entropy (loss, draw, win)", "spread": f"squared error of spread/{SPREAD_SCALE:g}",
                    "spread_weight": SPREAD_WEIGHT},
        "data": [s.info for s in shards],
        "validation": [s.info for s in held] if args.val else "split by game from the training shards",
        "positions": {"train": sum(counts) * group, "validation": sum(s.n * s.group for s in held) if args.val else len(val_raw)},
        "software": {"python": platform.python_version(), "torch": torch.__version__, "numpy": np.__version__,
                     "device": torch.cuda.get_device_name(device) if gpu else "cpu", "processes": world,
                     "threads": torch.get_num_threads()},
        "stopped_early": False,
        "epochs": [],
    }

    def save():
        if rank:
            return
        os.makedirs(args.out, exist_ok=True)
        torch.save(net.state_dict(), os.path.join(args.out, "model.pt"))
        tmp = os.path.join(args.out, "train.json.tmp")
        with open(tmp, "w", encoding="utf-8", newline="\n") as f:
            json.dump(record, f, indent=1)
            f.write("\n")
        os.replace(tmp, os.path.join(args.out, "train.json"))

    def say(text):
        if not rank:
            print(text, flush=True)

    def finish_pass(epoch, sums, t0):
        """The pass so far, measured on the held-out positions and put in the record."""
        total = sums.clone()
        if world > 1:
            dist.all_reduce(total)
        seconds = time.time() - t0
        return {"epoch": epoch, "train_loss": round((total[0] / total[1]).item(), 6),
                "validation": measure(val_raw, held[0].group), "positions": int(total[1]),
                "seconds": round(seconds, 1), "positions_per_second": round(total[1].item() / max(seconds, 1e-9))}

    start = measure(before, group)
    record["epochs"].append({"epoch": 0, "train_loss": start["loss"], "validation": measure(val_raw, held[0].group),
                             "positions": 0, "seconds": 0.0})
    del before
    say(f"epoch 0  train {start['loss']:.4f}  {record['parameters']} parameters, {steps} steps")
    saved = time.time()
    for epoch in range(1, args.epochs + 1):
        t0, sums = time.time(), torch.zeros(2, dtype=torch.float64, device=device)
        for piece_layout, raw, turn in ahead(pieces(shards, keep, size, rng, rank, world)):
            raw, turn = to_device(piece_layout, raw, turn)
            for i in range(0, len(raw), share):
                part = raw[i:i + share]
                given = expand(part, premium, None if args.no_turn else turn[i:i + share]), amp, static_base(part), look_ahead(part)
                loss = (judged_loss(model, *given, group, weights) if group > 1 else
                        losses(model, *given, args.ahead, args.ahead_points)[0])
                opt.zero_grad(set_to_none=True)
                scaler.scale(loss).backward()
                scaler.unscale_(opt)
                nn.utils.clip_grad_norm_(net.parameters(), 1.0)
                scaler.step(opt)
                scaler.update()
                sched.step()
                sums += torch.stack([loss.detach().double(), sums.new_ones(())]) * len(part)
            late = torch.tensor(time.time() - started > args.max_hours * 3600, dtype=torch.int, device=device)
            if world > 1:
                dist.all_reduce(late, dist.ReduceOp.MAX)
            done = int(sums[1]) * world
            say(f"  epoch {epoch}  {done} of {sum(counts) * group}  loss {(sums[0] / sums[1]).item():.4f}  "
                f"{done / (time.time() - t0):.0f} positions/s")
            if late and done < sum(counts) // world * world * group:
                record["stopped_early"] = True
                break
            if time.time() - saved > 60 * args.save_minutes:
                save()
                saved = time.time()
        record["epochs"].append(finish_pass(epoch, sums, t0))
        save()
        e = record["epochs"][-1]
        say(f"epoch {epoch}  train {e['train_loss']:.4f}" + (f"  validation {e['validation']['loss']:.4f}" if e["validation"] else "")
            + (f"  gain {e['validation']['gain']:.3f} points" if e["validation"] and "gain" in e["validation"] else "")
            + f"  {e['positions_per_second']} positions/s")
        if late:
            break
    if args.epochs == 0:
        save()
    if world > 1:
        dist.destroy_process_group()
    return record


if __name__ == "__main__":
    main()
