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

A net trained with --view after judges the same positions right after the static player's move
there: `selfplay features ... after`, and --leaves ENABLE.leaves.  The win model is then asked as
the search asks it where a play-out stops: the opponent is to move, and the tiles kept count
with their leave value.  Left out are positions from the random opening of a game, which did
not go on with that move, and positions where the move ended the game.

It refuses a shard whose base seed is below 900000 (those are for training), one the net was
trained on or watched during training (train.json records the SHA-256 of each file), and one
made with another word list than the net's, or inputs of the other view.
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


def read_leaves(path):
    """{tiles kept: points}: the search's leave values as text, up to six tiles in the order A to Z, ?."""
    with open(path, encoding="ascii") as f:
        return {k: float(v) for k, v in (line.split() for line in f if line.strip() and line[0] != "#")}


def after_logit(a, b, leaves, recs):
    """The win model for the player who has just moved and not drawn yet."""
    kept = recs["rack"].astype(np.int64)
    names = ["".join(letter * n for letter, n in zip("ABCDEFGHIJKLMNOPQRSTUVWXYZ?", (*row[1:], row[0]))) for row in kept]
    worth = np.array([leaves[n] if 0 < len(n) < 7 and bag else 0.0 for n, bag in zip(names, recs["bag"])])  # 7: a pass
    spread = recs["my_score"].astype(np.int64) - recs["opp_score"] + worth
    return -win_logit(a, b, -spread, recs["unseen"].sum(axis=1, dtype=np.int64) + kept.sum(1) - recs["opp_n"])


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


def read_shard(path, view="move"):
    """(header fields, game numbers) of a self-play shard; for the view after a move without the random opening."""
    with open(path, encoding="utf-8") as f:
        head = f.readline().split()
        rows = [line.split("\t", 2)[:2] for line in f if line.strip()]
    if head[:3] != ["#", "tilefish", "selfplay"]:
        raise SystemExit(f"offline_check: {path} is not a self-play shard")
    fields = dict(field.split("=", 1) for field in head[4:])
    first = int(fields["random"]) if view == "after" else 0
    return fields, np.array([int(game) for game, ply in rows if int(ply) >= first], np.uint64)


def net_logits(net, recs, premium, batch):
    out = []
    with torch.no_grad():
        for i in range(0, len(recs), batch):
            x = ft.tensors(np.asarray(recs[i:i + batch]), premium)
            base = np.stack([recs[k][i:i + batch] for k in ("base_spread", "base_logit")], 1) if net.base else np.zeros((0, 2), np.float32)
            out.append(net(*(torch.from_numpy(x[k]) for k in ("squares", "tiles", "state")), torch.from_numpy(base))[0].double().numpy())
    return np.concatenate(out)


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    p.add_argument("--model", required=True, help="the net's weights (model.pt)")
    p.add_argument("--record", required=True, help="the training run's own record (train.json)")
    p.add_argument("--shard", required=True, help="held-out positions (selfplay)")
    p.add_argument("--features", required=True, help="the same positions as network inputs (selfplay features)")
    p.add_argument("--win", required=True, help="the win model the search uses")
    p.add_argument("--leaves", help="the search's leave values as text (nets that judge positions after a move)")
    p.add_argument("--out", required=True)
    p.add_argument("--batch", type=int, default=256)
    args = p.parse_args(argv)

    with open(args.record, encoding="utf-8") as f:
        record = json.load(f)
    view = record["config"].get("view", "move")
    shard, games = read_shard(args.shard, view)
    seed = int(shard["seed"])
    if seed < FIRST_HELD_OUT_SEED:
        raise SystemExit(f"offline_check: {args.shard} has base seed {seed}; held-out positions use {FIRST_HELD_OUT_SEED} and above")
    meta, premium, recs = train.open_shard(args.features)
    if meta.get("view", "move") != view:
        raise SystemExit(f"offline_check: the net judges the view '{view}', the features show '{meta.get('view', 'move')}'")
    if view == "after" and not args.leaves:
        raise SystemExit("offline_check: a net that judges positions after a move needs --leaves")
    if not np.array_equal(np.asarray(recs["game"]), games):
        raise SystemExit("offline_check: the shard and the features do not match")
    if not shard["lexicon"] == meta["lexicon"] == record["config"]["lexicon"]:
        raise SystemExit("offline_check: the net and the positions use different word lists")
    digest = train.sha256(args.features)
    watched = record["validation"] if isinstance(record["validation"], list) else []
    if digest in {d["sha256"] for d in record["data"] + watched}:
        raise SystemExit("offline_check: the net was trained on these positions, or watched on them")

    if view == "after":  # nothing is left to judge where the move ended the game
        going = (recs["bag"] > 0) | (recs["rack"].sum(axis=1) > 0)
        recs, games = np.asarray(recs)[going], games[going]
    net = train.Net(**train.net_args(record["config"])).eval()
    net.load_state_dict(torch.load(args.model, map_location="cpu", weights_only=True))
    y = recs["result"] / 2.0
    spread = recs["my_score"].astype(np.int64) - recs["opp_score"]
    unseen = recs["unseen"].sum(axis=1, dtype=np.int64)
    mine = loss_from_wdl(y, net_logits(net, recs, premium, args.batch))
    model = win_logit(*read_win(args.win), spread, unseen) if view == "move" else after_logit(*read_win(args.win), read_leaves(args.leaves), recs)
    if view == "after" and np.abs(model - recs["base_logit"]).max() > 0.01:
        raise SystemExit("offline_check: the features were made with another win model or other leave values")
    theirs = loss_from_logit(y, model)

    bag = np.asarray(recs["bag"])
    result = {"check": "docs/NEURAL.md, registered evaluation, step 1", "lexicon": meta["lexicon"], "view": view, "seed": seed,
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
