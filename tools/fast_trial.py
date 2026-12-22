# SPDX-License-Identifier: GPL-3.0-or-later
"""Which cheap net learns to tell moves apart?  (docs/NEURAL.md, stage 2: a net for the play-outs.)

    ./selfplay ENABLE.txt train.tsv 42000 200000 first 850000000 sample 6 candidates 4 deals 8 threads 4
    ./selfplay features ENABLE.txt train.tsv train.feat after
    ./selfplay ENABLE.txt val.tsv 5000 900000 sample 1 candidates 16 deals 16 threads 4
    ./selfplay features ENABLE.txt val.tsv val.feat after
    python3 tools/fast_trial.py train.feat val.feat "width=64 lr=2e-3" "width=64 pool=sum" ...

Trains each design on the same judged positions (one after the other) and prints for each what is left of the
static evaluation's squared error on the held-out ones, and how much better its choice of move is, exactly as
tools/train.py measures the transformers.  No design here is played.

A design: every row and column (a line) is two small layers of what stands on it (a letter, a blank, the letters
that do not fit across it) and of the tiles kept and unseen; lines with the same premium squares share their
weights, rows and columns too, so turning the board changes nothing; their smooth maximum and their sum go through
one more layer with the tiles.  The first layer is a sum of a few rows of weights, which is what makes it cheap.
"""
import math
import os
import sys
import time

_HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:] = [p for p in sys.path if os.path.abspath(p or os.curdir) != _HERE] + [_HERE]

import numpy as np  # noqa: E402
import torch  # noqa: E402
from torch import nn  # noqa: E402

import train as tr  # noqa: E402

SIDE, SQUARES = 15, 225
KIND = torch.tensor([min(i, SIDE - 1 - i) for i in range(SIDE)] * 2)  # which of the 8 kinds of line each is
PER_SQUARE = 53  # the letter there (26), a blank (1), the letters that do not fit (26)
TILES = 27 * 3 + 6


def line_inputs(raw):
    """[n, 30, 795] the 15 rows and the 15 columns, and [n, 87] the tiles and the state, from records as bytes."""
    n = len(raw)
    board = raw[:, tr.AT["board"]:tr.AT["board"] + SQUARES]
    masks = [raw[:, tr.AT[k]:tr.AT[k] + 4 * SQUARES].reshape(n, SQUARES, 4) for k in ("xchk_across", "xchk_down")]
    bit = torch.arange(8, dtype=torch.uint8, device=raw.device)
    letter = nn.functional.one_hot((board & 31).long(), 27)[..., 1:].to(torch.uint8)
    empty = (board == 0).to(torch.uint8)[..., None]
    out = []
    for k, m in enumerate(masks):
        fits = ((m[..., None] >> bit) & 1).flatten(2)[..., 1:27]
        x = torch.cat([letter, (board >> 7)[..., None], (1 - fits) * empty], dim=-1).view(n, SIDE, SIDE, PER_SQUARE)
        out.append((x if k == 0 else x.transpose(1, 2)).flatten(2))
    held, unseen = (raw[:, tr.AT[k]:tr.AT[k] + 27].float() for k in ("rack", "unseen"))
    tiles = torch.cat([held / 7, unseen / 12, unseen / unseen.sum(1, keepdim=True).clamp(min=1)], dim=1)
    mine, theirs = tr._int16(raw, tr.AT["my_score"]), tr._int16(raw, tr.AT["opp_score"])
    state = torch.stack([mine, theirs, mine - theirs] + [raw[:, tr.AT[k]].int() for k in ("bag", "opp_n", "zeros")], 1).float()
    return torch.cat(out, 1).float(), torch.cat([tiles, state / state.new_tensor(tr.STATE_SCALE)], 1)


class FastNet(nn.Module):
    def __init__(self, width=64, second=0, last=32, pool="both", act="relu", per_kind=1, see_tiles=1):
        super().__init__()
        second = second or width
        self.kinds = 8 if per_kind else 1
        self.pool, self.act, self.see_tiles = pool, {"relu": torch.relu, "gelu": nn.functional.gelu}[act], see_tiles
        self.squares = nn.Parameter(torch.empty(self.kinds, SIDE * PER_SQUARE, width).uniform_(-1, 1) * 0.05)
        self.line_bias = nn.Parameter(torch.empty(8, width).uniform_(-0.1, 0.1))
        self.tiles = nn.Linear(TILES, 8 * width, bias=False)
        self.join = nn.Linear(width, second)
        self.end = nn.Linear(second * (2 if pool == "both" else 1) + TILES, last)
        self.wdl, self.spread = nn.Linear(last, 3), nn.Linear(last, 1)
        for p in (self.wdl.weight, self.wdl.bias, self.spread.weight, self.spread.bias):
            nn.init.zeros_(p)
        with torch.no_grad():
            self.wdl.bias[1] = -4.0  # draws are rare
        self.register_buffer("kind", KIND.clone())

    def forward(self, lines, tiles, base):
        n = len(lines)
        kind = self.kind if self.kinds > 1 else torch.zeros_like(self.kind)
        h = torch.bmm(lines.transpose(0, 1), self.squares[kind]).transpose(0, 1) + self.line_bias[self.kind]
        if self.see_tiles:
            h = h + self.tiles(tiles).view(n, 8, -1)[:, self.kind]
        k = self.join(self.act(h))
        parts = []
        if self.pool in ("both", "max"):
            parts.append(torch.logsumexp(k, dim=1) - math.log(30))
        if self.pool in ("both", "sum"):
            parts.append(self.act(k).mean(1))
        z = self.act(self.end(torch.cat(parts + [tiles], 1)))
        return self.wdl(z) + base[:, 1:] * base.new_tensor([-0.5, 0.0, 0.5]), self.spread(z).squeeze(-1) + base[:, 0] / tr.SPREAD_SCALE


def measure(net, val, group):
    """As train.evaluate_judged: what is left of the static evaluation's error, and the gain of the net's choice."""
    net.eval()
    sums, better = torch.zeros(8, dtype=torch.float64), []
    with torch.no_grad():
        for part in val.split(64 * group):
            n = len(part) // group
            seen = tr.look_ahead(part)
            logits, pred = net(*line_inputs(part), tr.static_base(part))
            win, label = tr.expected_score(logits), seen[:, 0].view(n, group)
            better.append(100 * (label.gather(1, win.view(n, group).argmax(1, keepdim=True))[:, 0] - label[:, 0]))
            sums += torch.cat([tr.judged_parts(win, pred * tr.SPREAD_SCALE, seen, group) * n, tr.static_parts(part, group) * n]).double()
    net.train()
    b = torch.cat(better)
    loss = (sums[:4] @ tr.judged_weights(group, sums[4:8])).item()
    return loss, (sums[:4] / sums[4:8]).tolist(), b.mean().item(), (b.std() / len(b) ** 0.5).item()


def go(recs, val, group, design):
    opts = dict(o.split("=") for o in design.split())
    lr, batch, passes = float(opts.pop("lr", 2e-3)), int(opts.pop("batch", 512)), int(opts.pop("passes", 1))
    decay, part_of = float(opts.pop("decay", 0.01)), float(opts.pop("part", 1))
    torch.manual_seed(int(opts.pop("seed", 1)))
    net = FastNet(**{k: v if k in ("pool", "act") else int(v) for k, v in opts.items()})
    opt = torch.optim.AdamW(net.parameters(), lr=lr, weight_decay=decay)
    positions, size = int(len(recs) // group * part_of), group * recs.dtype.itemsize
    flat = recs[:len(recs) // group * group].view(np.uint8).reshape(-1, size)
    steps, step, t0, seen_loss = passes * (positions * group // batch), 0, time.time(), []
    first = torch.from_numpy(np.array(flat[:(1 << 16) // group])).view(-1, recs.dtype.itemsize)
    weights = tr.judged_weights(group, tr.static_parts(first, group))
    rng = np.random.default_rng(1)
    for _ in range(passes):
        order = rng.permutation(positions)
        for i in range(positions * group // batch):
            part = torch.from_numpy(flat[np.sort(order[i * batch // group:(i + 1) * batch // group])]).view(-1, recs.dtype.itemsize)
            for g in opt.param_groups:
                g["lr"] = lr * min(1, (step + 1) / (0.02 * steps + 1)) * (0.05 + 0.475 * (1 + math.cos(math.pi * step / steps)))
            logits, pred = net(*line_inputs(part), tr.static_base(part))
            loss = tr.judged_parts(tr.expected_score(logits), pred * tr.SPREAD_SCALE, tr.look_ahead(part), group) @ weights
            opt.zero_grad(set_to_none=True)
            loss.backward()
            nn.utils.clip_grad_norm_(net.parameters(), 1.0)
            opt.step()
            seen_loss.append(loss.item())
            step += 1
    seconds = time.time() - t0
    loss, left, gain, err = measure(net, val, 16)
    print(f"{design:44} parameters {sum(p.numel() for p in net.parameters()):8}  train {np.mean(seen_loss[-steps // 5:]):.4f}  held-out {loss:.4f}  "
          f"left {left[0]:.4f} {left[1]:.4f} mean {left[2]:.3f} {left[3]:.3f}  gain {gain:.3f} +-{err:.3f}  {steps * batch / seconds:.0f} records/s", flush=True)
    return net


if __name__ == "__main__":
    torch.set_num_threads(os.cpu_count())
    meta, _, recs = tr.open_shard(sys.argv[1])
    vmeta, _, held = tr.open_shard(sys.argv[2])
    group = int(meta["candidates"])
    assert int(vmeta["candidates"]) == 16
    val = torch.from_numpy(np.array(held).view(np.uint8).reshape(len(held), -1))
    print(len(recs), "records,", group, "moves a position;", len(val), "held out", flush=True)
    for design in sys.argv[3:]:
        go(recs, val, group, design)
