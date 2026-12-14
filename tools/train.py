# SPDX-License-Identifier: GPL-3.0-or-later
"""Trains the evaluation network of docs/NEURAL.md, stage 1.

    ./selfplay ENABLE.txt s.tsv 200000 100000 sample 1
    ./selfplay features ENABLE.txt s.tsv s.feat
    python3 tools/train.py --data s.feat --out run1 --epochs 3

Inputs are the records that `selfplay features` writes, read with tools/features.py: 254
tokens a position (225 squares, 27 tile types, one game-state token and one summary token),
each projected to the model width and given a learned embedding for its place.  The network
is a transformer encoder (6 layers, width 128, 8 heads by default: about 1.2 million
parameters).  From the summary token it predicts the final result for the side to move as
win, draw or loss (cross-entropy) and the final spread in hundreds of points (squared error,
weight 0.15).  The labels come from static players' games, so the net learns how static
players convert positions.

Shards are memory-mapped and turned into tensors a batch at a time, so the data need not fit
in memory.  Positions are split into training and validation by game (all of a game's
positions on one side), unless --val names held-out shards (docs/NEURAL.md: base seeds
900000 and above).  The run is reproducible: the same data, seed and thread count give the
same losses and the same weights on the same machine.

The output folder gets `model.pt` (the weights, a plain state dict) and `train.json` (the
settings, the data with its SHA-256, and the losses before training and after each pass),
both rewritten after every pass, so a session cut short keeps what it finished.

Only ENABLE shards are accepted unless --lexicon names the word list: a net for a list
Tilefish has no right to publish is the owner's decision (docs/NEURAL.md).
"""
import argparse
import hashlib
import json
import math
import os
import platform
import sys
import time

# tools/ holds a profile.py, which would hide the standard library's profile module that PyTorch
# imports while training; Python and pytest put tools/ first, so move it to the end.
_HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:] = [p for p in sys.path if os.path.abspath(p or os.curdir) != _HERE] + [_HERE]

import numpy as np  # noqa: E402
import torch  # noqa: E402
from torch import nn  # noqa: E402

import features as ft  # noqa: E402

SQUARES, TILE_TYPES = 225, 27
TOKENS = SQUARES + TILE_TYPES + 2  # squares, tile types, game state, summary
SPREAD_WEIGHT = 0.15
SPREAD_SCALE = 100.0
# Fixed input scaling (the features are raw counts and points): held tiles, unseen tiles,
# then the state: scores, spread, tiles in the bag, opponent's rack, scoreless turns.
TILE_SCALE = (7.0, 12.0, 1.0)
STATE_SCALE = (500.0, 500.0, 200.0, 100.0, 7.0, 6.0)


class Net(nn.Module):
    def __init__(self, layers=6, width=128, heads=8, ff=4):
        super().__init__()
        self.squares = nn.Linear(ft.SQUARE_FEATURES, width)
        self.tiles = nn.Linear(3, width)
        self.state = nn.Linear(6, width)
        self.summary = nn.Parameter(torch.zeros(1, 1, width))
        self.place = nn.Parameter(torch.zeros(1, TOKENS, width))
        nn.init.normal_(self.summary, std=0.02)
        nn.init.normal_(self.place, std=0.02)
        layer = nn.TransformerEncoderLayer(width, heads, ff * width, dropout=0.0, activation="gelu",
                                           batch_first=True, norm_first=True)
        self.encoder = nn.TransformerEncoder(layer, layers, enable_nested_tensor=False)
        self.norm = nn.LayerNorm(width)
        self.wdl = nn.Linear(width, 3)
        self.spread = nn.Linear(width, 1)
        self.register_buffer("tile_scale", torch.tensor(TILE_SCALE))
        self.register_buffer("state_scale", torch.tensor(STATE_SCALE))

    def forward(self, squares, tiles, state):
        n = squares.shape[0]
        x = torch.cat([self.squares(squares), self.tiles(tiles / self.tile_scale),
                       self.state(state / self.state_scale)[:, None], self.summary.expand(n, -1, -1)], dim=1)
        h = self.norm(self.encoder(x + self.place))[:, -1]
        return self.wdl(h), self.spread(h).squeeze(-1)


def net_args(config):
    return {k: config[k] for k in ("layers", "width", "heads", "ff")}


def open_shard(path):
    """(meta, premium, records) like features.read, with the records memory-mapped."""
    with open(path, "rb") as f:
        head = f.read(65536)
    meta, premium, start = ft.parse_header(head, path)
    size = os.path.getsize(path) - start
    if size % ft.RECORD.itemsize:
        raise ValueError(f"{path}: {size} bytes of records is not a whole number of records (cut short?)")
    if size == 0:
        return meta, premium, np.zeros(0, ft.RECORD)
    return meta, premium, np.memmap(path, dtype=ft.RECORD, mode="r", offset=start)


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


def wdl_class(result):
    """0 loss, 1 draw, 2 win, from the features' result (0, 0.5, 1)."""
    return np.rint(np.asarray(result) * 2).astype(np.int64)


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


class Data:
    """Positions from several shards, addressed as (shard, record) pairs."""

    def __init__(self, paths, lexicon):
        self.shards, self.info, self.premium = [], [], None
        for p in paths:
            meta, premium, recs = open_shard(p)
            lex = meta.get("lexicon", "")
            if lex != lexicon:
                raise SystemExit(f"train: {p} was made with lexicon '{lex}'; only '{lexicon}' is accepted "
                                 "(name another word list with --lexicon; do not mix lists)")
            if self.premium is None:
                self.premium = premium
            elif not np.array_equal(premium, self.premium):
                raise SystemExit(f"train: {p} has another board layout")
            self.shards.append(recs)
            self.info.append({"file": os.path.basename(p), "lexicon": lex, "positions": len(recs), "sha256": sha256(p)})
        self.sid = np.concatenate([np.full(len(r), i, np.int64) for i, r in enumerate(self.shards)] or [np.zeros(0, np.int64)])
        self.rid = np.concatenate([np.arange(len(r), dtype=np.int64) for r in self.shards] or [np.zeros(0, np.int64)])
        self.game = np.concatenate([np.asarray(r["game"], np.uint64) for r in self.shards] or [np.zeros(0, np.uint64)])

    def batch(self, idx):
        order = np.lexsort((self.rid[idx], self.sid[idx]))  # read each shard in file order
        idx = idx[order]
        parts = [self.shards[s][self.rid[idx[self.sid[idx] == s]]] for s in np.unique(self.sid[idx])]
        x = ft.tensors(np.concatenate(parts), self.premium)
        return (torch.from_numpy(x["squares"]), torch.from_numpy(x["tiles"]), torch.from_numpy(x["state"]),
                torch.from_numpy(wdl_class(x["result"])), torch.from_numpy(x["spread"] / SPREAD_SCALE))


def losses(net, batch, device):
    sq, tl, st, wdl, spread = (t.to(device) for t in batch)
    logits, pred = net(sq, tl, st)
    ce = nn.functional.cross_entropy(logits, wdl)
    mse = nn.functional.mse_loss(pred, spread)
    return ce + SPREAD_WEIGHT * mse, ce, mse, (logits.argmax(1) == wdl).float().mean()


def evaluate(net, data, idx, batch_size, device):
    """Mean loss, cross-entropy, spread error and accuracy over the positions idx."""
    if len(idx) == 0:
        return None
    net.eval()
    sums, count = np.zeros(4), 0
    with torch.no_grad():
        for i in range(0, len(idx), batch_size):
            part = idx[i:i + batch_size]
            vals = losses(net, data.batch(part), device)
            sums += np.array([float(v) for v in vals]) * len(part)
            count += len(part)
    net.train()
    loss, ce, mse, acc = sums / count
    return {"loss": round(loss, 6), "wdl_ce": round(ce, 6), "spread_mse": round(mse, 6), "wdl_accuracy": round(acc, 6)}


def parse(argv):
    a = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    a.add_argument("--data", nargs="+", required=True, help="features files to train on")
    a.add_argument("--val", nargs="*", default=[], help="held-out features files (else a split by game)")
    a.add_argument("--val-fraction", type=float, default=0.05)
    a.add_argument("--out", required=True)
    a.add_argument("--lexicon", default="ENABLE", help="the word list every shard must be made with")
    a.add_argument("--layers", type=int, default=6)
    a.add_argument("--width", type=int, default=128)
    a.add_argument("--heads", type=int, default=8)
    a.add_argument("--ff", type=int, default=4, help="feed-forward width as a multiple of the model width")
    a.add_argument("--epochs", type=int, default=3)
    a.add_argument("--batch", type=int, default=512)
    a.add_argument("--lr", type=float, default=3e-4)
    a.add_argument("--weight-decay", type=float, default=0.01)
    a.add_argument("--warmup", type=float, default=0.02, help="share of the steps spent warming up")
    a.add_argument("--seed", type=int, default=1)
    a.add_argument("--threads", type=int, default=0, help="CPU threads (0: PyTorch's default)")
    a.add_argument("--device", default="auto", help="auto, cpu or cuda")
    return a.parse_args(argv)


def main(argv=None):
    args = parse(argv)
    if args.threads:
        torch.set_num_threads(args.threads)
    torch.manual_seed(args.seed)
    torch.use_deterministic_algorithms(True, warn_only=True)
    device = torch.device("cuda" if args.device == "auto" and torch.cuda.is_available() else
                          ("cpu" if args.device == "auto" else args.device))

    data = Data(args.data, args.lexicon)
    if args.val:
        held = Data(args.val, args.lexicon)
        train_idx, val_idx = np.arange(len(data.sid)), np.arange(len(held.sid))
    else:
        held = data
        v = is_validation(data.sid, data.game, args.val_fraction)
        train_idx, val_idx = np.flatnonzero(~v), np.flatnonzero(v)
    if len(train_idx) == 0:
        raise SystemExit("train: no training positions")

    config = {k: getattr(args, k) for k in ("layers", "width", "heads", "ff", "epochs", "batch", "lr", "weight_decay",
                                            "warmup", "seed", "val_fraction", "lexicon")}
    net = Net(**net_args(config)).to(device)
    opt = torch.optim.AdamW(net.parameters(), lr=args.lr, weight_decay=args.weight_decay)
    steps = args.epochs * math.ceil(len(train_idx) / args.batch)
    warm = max(1, int(args.warmup * steps))
    sched = torch.optim.lr_scheduler.LambdaLR(
        opt, lambda s: min(1.0, (s + 1) / warm) * (0.1 + 0.45 * (1 + math.cos(math.pi * min(1.0, s / max(1, steps))))))
    rng = np.random.default_rng(args.seed)

    os.makedirs(args.out, exist_ok=True)
    record = {
        "network": "docs/NEURAL.md stage 1",
        "config": config,
        "parameters": sum(p.numel() for p in net.parameters()),
        "tokens": TOKENS,
        "targets": {"wdl": "cross-entropy (loss, draw, win)", "spread": f"squared error of spread/{SPREAD_SCALE:g}",
                    "spread_weight": SPREAD_WEIGHT},
        "data": data.info,
        "validation": held.info if args.val else "split by game from the training shards",
        "positions": {"train": int(len(train_idx)), "validation": int(len(val_idx))},
        "software": {"python": platform.python_version(), "torch": torch.__version__, "numpy": np.__version__,
                     "device": str(device), "threads": torch.get_num_threads()},
        "epochs": [],
    }

    def save():
        torch.save(net.state_dict(), os.path.join(args.out, "model.pt"))
        tmp = os.path.join(args.out, "train.json.tmp")
        with open(tmp, "w", encoding="utf-8", newline="\n") as f:
            json.dump(record, f, indent=1)
            f.write("\n")
        os.replace(tmp, os.path.join(args.out, "train.json"))

    start = evaluate(net, data, train_idx, args.batch, device)
    record["epochs"].append({"epoch": 0, "train_loss": start["loss"], "validation": evaluate(
        net, held, val_idx, args.batch, device), "seconds": 0.0})
    print(f"epoch 0  train {start['loss']:.4f}", flush=True)
    for epoch in range(1, args.epochs + 1):
        t0, total, count = time.time(), 0.0, 0
        perm = train_idx[rng.permutation(len(train_idx))]
        for i in range(0, len(perm), args.batch):
            part = perm[i:i + args.batch]
            loss = losses(net, data.batch(part), device)[0]
            opt.zero_grad(set_to_none=True)
            loss.backward()
            opt.step()
            sched.step()
            total += float(loss.detach()) * len(part)
            count += len(part)
        val = evaluate(net, held, val_idx, args.batch, device)
        record["epochs"].append({"epoch": epoch, "train_loss": round(total / count, 6), "validation": val,
                                 "seconds": round(time.time() - t0, 1)})
        save()
        print(f"epoch {epoch}  train {total / count:.4f}" + (f"  validation {val['loss']:.4f}" if val else ""), flush=True)
    if args.epochs == 0:
        save()
    return record


if __name__ == "__main__":
    main()
