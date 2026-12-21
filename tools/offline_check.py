# SPDX-License-Identifier: GPL-3.0-or-later
"""The offline check of docs/NEURAL.md ("Registered evaluation", step 1): no games.

    ./selfplay ENABLE.txt held.tsv 20000 910000 sample 1 threads 4
    ./selfplay features ENABLE.txt held.tsv held.feat
    python3 tools/offline_check.py --model model.pt --record train.json \\
        --shard held.tsv --features held.feat --win ENABLE.win --out offline.json

On held-out positions the net's log-loss for the result must beat that of the win model the
search uses now.  Both give the side to move an expected score, a draw counting half: the net
P(win) + P(draw)/2, the win model 1/(1 + exp(-(a + b*spread))) with a and b for the number of
unseen tiles (WinModel::win in tilefish.cpp).  With y = 1, 1/2 or 0 for a win, a draw or a
loss, an estimate p costs -(y log p + (1 - y) log(1 - p)).  The check passes only if the 95%
bootstrap interval of the mean difference (net minus win model), over whole games, lies
entirely below 0.  The losses by tiles left in the bag are a description, not a test.

It refuses a shard whose base seed is below 900000 (those are for training), one the net was
trained on or watched during training (train.json records the SHA-256 of each file), and one
made with another word list than the net's.
"""
import argparse
import json
import os
import sys

# tools/ holds a profile.py, which would hide the standard library's module of that name (see train.py).
_HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:] = [p for p in sys.path if os.path.abspath(p or os.curdir) != _HERE] + [_HERE]

import numpy as np  # noqa: E402
import torch  # noqa: E402

import features as ft  # noqa: E402
import train  # noqa: E402

FIRST_HELD_OUT_SEED = 900000
RESAMPLES, BOOTSTRAP_SEED = 10_000, 1
BAGS = ((0, 0), (1, 6), (7, 40), (41, 86))  # tiles in the bag; the net plays a part only from 7 up


def read_win(path):
    """The win model's a and b, indexed by the number of unseen tiles."""
    rows = {}
    with open(path, encoding="ascii") as f:
        for line in f:
            if line.strip() and not line.startswith("#"):
                t, a, b = line.split()
                rows[int(t)] = (float(a), float(b))
    if sorted(rows) != list(range(len(rows))) or len(rows) < 2:
        raise SystemExit(f"offline_check: {path} is not a whole win model")
    table = np.array([rows[t] for t in range(len(rows))])
    return table[:, 0], table[:, 1]


def win_logit(a, b, spread, unseen):
    t = np.minimum(unseen, len(a) - 1)
    return a[t] + b[t] * spread


def loss_from_logit(y, z):
    """Log-loss of p = 1/(1 + exp(-z)), worked out on the log scale so that it stays finite."""
    return y * np.logaddexp(0, -z) + (1 - y) * np.logaddexp(0, z)


def loss_from_wdl(y, logits):
    """Log-loss of the expected score P(win) + P(draw)/2 from (loss, draw, win) logits."""
    lose, draw, win = np.asarray(logits, np.float64).T
    total = np.logaddexp(np.logaddexp(lose, draw), win)
    half = draw - np.log(2)
    return -(y * (np.logaddexp(win, half) - total) + (1 - y) * (np.logaddexp(lose, half) - total))


def verdict(net_loss, win_loss, game):
    """Mean difference of the two losses with its bootstrap interval over games."""
    _, g = np.unique(game, return_inverse=True)
    total = np.bincount(g, weights=np.asarray(net_loss) - np.asarray(win_loss))
    count = np.bincount(g)
    rng = np.random.default_rng(BOOTSTRAP_SEED)
    means = np.empty(RESAMPLES)
    for i in range(RESAMPLES):
        pick = rng.integers(0, len(count), len(count))
        means[i] = total[pick].sum() / count[pick].sum()
    lo, hi = np.percentile(means, [2.5, 97.5])
    return {"difference": round(float(total.sum() / count.sum()), 6), "ci95": [round(float(lo), 6), round(float(hi), 6)],
            "passes": bool(hi < 0)}


def read_shard(path):
    """(header fields, game numbers) of a self-play shard."""
    with open(path, encoding="utf-8") as f:
        head = f.readline().split()
        games = np.array([int(line.split("\t", 1)[0]) for line in f if line.strip()], np.uint64)
    if head[:3] != ["#", "tilefish", "selfplay"]:
        raise SystemExit(f"offline_check: {path} is not a self-play shard")
    return dict(field.split("=", 1) for field in head[4:]), games


def net_logits(net, recs, premium, batch):
    out = []
    with torch.no_grad():
        for i in range(0, len(recs), batch):
            x = ft.tensors(np.asarray(recs[i:i + batch]), premium)
            out.append(net(*(torch.from_numpy(x[k]) for k in ("squares", "tiles", "state")))[0].double().numpy())
    return np.concatenate(out)


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    p.add_argument("--model", required=True, help="the net's weights (model.pt)")
    p.add_argument("--record", required=True, help="the training run's own record (train.json)")
    p.add_argument("--shard", required=True, help="held-out positions (selfplay)")
    p.add_argument("--features", required=True, help="the same positions as network inputs (selfplay features)")
    p.add_argument("--win", required=True, help="the win model the search uses")
    p.add_argument("--out", required=True)
    p.add_argument("--batch", type=int, default=256)
    args = p.parse_args(argv)

    with open(args.record, encoding="utf-8") as f:
        record = json.load(f)
    shard, games = read_shard(args.shard)
    seed = int(shard["seed"])
    if seed < FIRST_HELD_OUT_SEED:
        raise SystemExit(f"offline_check: {args.shard} has base seed {seed}; held-out positions use {FIRST_HELD_OUT_SEED} and above")
    meta, premium, recs = train.open_shard(args.features)
    if not np.array_equal(np.asarray(recs["game"]), games):
        raise SystemExit("offline_check: the shard and the features do not match")
    if not shard["lexicon"] == meta["lexicon"] == record["config"]["lexicon"]:
        raise SystemExit("offline_check: the net and the positions use different word lists")
    digest = train.sha256(args.features)
    watched = record["validation"] if isinstance(record["validation"], list) else []
    if digest in {d["sha256"] for d in record["data"] + watched}:
        raise SystemExit("offline_check: the net was trained on these positions, or watched on them")

    net = train.Net(**train.net_args(record["config"])).eval()
    net.load_state_dict(torch.load(args.model, map_location="cpu", weights_only=True))
    y = recs["result"] / 2.0
    spread = recs["my_score"].astype(np.int64) - recs["opp_score"]
    unseen = recs["unseen"].sum(axis=1, dtype=np.int64)
    mine = loss_from_wdl(y, net_logits(net, recs, premium, args.batch))
    theirs = loss_from_logit(y, win_logit(*read_win(args.win), spread, unseen))

    bag = np.asarray(recs["bag"])
    result = {"check": "docs/NEURAL.md, registered evaluation, step 1", "lexicon": meta["lexicon"], "seed": seed,
              "positions": len(recs), "games": len(np.unique(games)), "net_loss": round(float(mine.mean()), 6),
              "win_model_loss": round(float(theirs.mean()), 6), **verdict(mine, theirs, games),
              "resamples": RESAMPLES, "by_bag": [], "model_sha256": train.sha256(args.model), "features_sha256": digest}
    for lo, hi in BAGS:
        at = (bag >= lo) & (bag <= hi)
        if at.any():
            result["by_bag"].append({"bag": [lo, hi], "positions": int(at.sum()), "net_loss": round(float(mine[at].mean()), 6),
                                     "win_model_loss": round(float(theirs[at].mean()), 6)})
    with open(args.out, "w", encoding="utf-8", newline="\n") as f:
        json.dump(result, f, indent=1)
        f.write("\n")
    return result


if __name__ == "__main__":
    print(json.dumps(main(), indent=1))
