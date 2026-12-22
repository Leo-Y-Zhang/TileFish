# SPDX-License-Identifier: GPL-3.0-or-later
"""Works out the offline check of docs/NEURAL.md a second time, sharing no code with tools/offline_check.py.

    python3 tools/offline_recheck.py --engine ./tilefish --words ENABLE.txt --net net.nn --shard held.tsv \\
        --win ENABLE.win --first offline.json --processes 4

There PyTorch reads the features file; here the engine reads the text of the same positions and
runs its own forward pass, the unseen tiles are counted from the board as written, and the
interval is drawn with other random numbers.  It fails if either mean loss is more than 0.0002
from the first check's or the verdict is not the same.
"""
import argparse
import json
import math
import random
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

TOLERANCE, RESAMPLES, SEED = 2e-4, 1000, 20261222


def positions(path):
    """(CGP, spread now, unseen tiles, expected score 1, 1/2 or 0) of every line of the shard."""
    out = []
    with open(path, encoding="ascii") as f:
        next(f)
        for line in f:
            _, _, _, cgp, _, result = line.rstrip("\n").split("\t")
            board, racks, scores = cgp.split(" ")[:3]
            mine, theirs = (int(x) for x in scores.split("/"))
            on_board = sum(ch.isalpha() for ch in board)
            out.append((cgp, mine - theirs, 100 - on_board - len(racks.split("/")[0]), float(result)))
    return out


def ask(engine, words, net, cgps):
    """The net's expected score for each position, from one engine process."""
    script = [f"nn load {net}"] + [f"cgp {c}\nnn eval" for c in cgps] + ["quit"]
    run = subprocess.run([engine, "--quiet", "--threads", "1", "--lexicon", words], input="\n".join(script) + "\n",
                         capture_output=True, text=True, check=True)
    got = [json.loads(line) for line in run.stdout.splitlines() if line.startswith('{"p_win"')]
    if len(got) != len(cgps):
        raise SystemExit(f"offline_recheck: {len(got)} answers for {len(cgps)} positions\n{run.stdout[:500]}")
    return [g["p_win"] + g["p_draw"] / 2 for g in got]


def cost(y, p):
    p = min(max(p, 5e-8), 1 - 5e-8)
    return -(y * math.log(p) + (1 - y) * math.log(1 - p))


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    for name in ("engine", "words", "net", "shard", "win", "first"):
        p.add_argument("--" + name, required=True)
    p.add_argument("--processes", type=int, default=4)
    a = p.parse_args()
    at = positions(a.shard)
    table = {int(t): (float(x), float(y)) for t, x, y in
             (line.split() for line in open(a.win, encoding="ascii") if line.strip() and line[0] != "#")}
    parts = [at[i::a.processes] for i in range(a.processes)]
    with ThreadPoolExecutor(a.processes) as pool:
        answers = list(pool.map(lambda part: ask(a.engine, a.words, a.net, [x[0] for x in part]), parts))
    net, now = [], []
    for part, scores in zip(parts, answers):
        for (_, spread, unseen, y), score in zip(part, scores):
            x, k = table[min(unseen, max(table))]
            net.append(cost(y, score))
            now.append(cost(y, 1 / (1 + math.exp(-(x + k * spread))) if x + k * spread > -700 else 0.0))
    gaps = [n - w for n, w in zip(net, now)]
    rng = random.Random(SEED)
    means = sorted(sum(rng.choices(gaps, k=len(gaps))) / len(gaps) for _ in range(RESAMPLES))
    lo, hi = means[int(0.025 * RESAMPLES)], means[int(0.975 * RESAMPLES) - 1]
    mine = {"positions": len(at), "net_loss": round(sum(net) / len(net), 6), "win_model_loss": round(sum(now) / len(now), 6),
            "difference": round(sum(gaps) / len(gaps), 6), "ci95": [round(lo, 6), round(hi, 6)], "passes": hi < 0}
    with open(a.first, encoding="utf-8") as f:
        first = json.load(f)
    apart = {k: round(abs(mine[k] - first[k]), 6) for k in ("net_loss", "win_model_loss")}
    agree = mine["positions"] == first["positions"] and max(apart.values()) <= TOLERANCE and mine["passes"] == first["passes"]
    print(json.dumps({"second computation": mine, "apart from the first": apart, "agree": agree}, indent=1))
    return 0 if agree else 1


if __name__ == "__main__":
    sys.exit(main())
