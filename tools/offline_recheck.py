# SPDX-License-Identifier: GPL-3.0-or-later
"""Works out the offline check of docs/NEURAL.md a second time, sharing no code with tools/offline_check.py.

    python3 tools/offline_recheck.py --engine ./tilefish --words ENABLE.txt --net net.nn --shard held.tsv \\
        --win ENABLE.win --first offline.json --processes 4

There PyTorch reads the features file; here the engine reads the text of the same positions and
runs its own forward pass, the unseen tiles are counted from the board as written, and the
interval is drawn with other random numbers.  For a net that judges positions after a move, the
move and the win model's estimate come from the engine as well (`nn moves 1`).  It fails if either mean loss is more than 0.0002
from the first check's or the verdict is not the same.
"""
import argparse
import json
import math
import random
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

TOLERANCE, RESAMPLES, SEED = 2e-4, 1000, 20261222


def positions(path, after):
    """(CGP, spread now, unseen tiles, expected score 1, 1/2 or 0, how many tiles would end the game or 0) of every
    line of the shard; for a net that judges positions after a move, without the random opening."""
    out = []
    with open(path, encoding="ascii") as f:
        head = next(f)
        opening = int(head.split(" random=")[1].split()[0]) if after else 0
        for line in f:
            _, ply, bag, cgp, _, result = line.rstrip("\n").split("\t")
            if int(ply) < opening:
                continue
            board, racks, scores = cgp.split(" ")[:3]
            mine, theirs = (int(x) for x in scores.split("/"))
            on_board = sum(ch.isalpha() for ch in board)
            rack = len(racks.split("/")[0])
            out.append((cgp, mine - theirs, 100 - on_board - rack, float(result), rack if bag == "0" else 0))
    return out


def ask(engine, words, net, cgps, after):
    """What the engine says of each position (after its best static move), from one process."""
    script = [f"nn load {net}"] + [f"cgp {c}\nnn {'moves 1' if after else 'eval'}" for c in cgps] + ["quit"]
    run = subprocess.run([engine, "--quiet", "--threads", "1", "--lexicon", words], input="\n".join(script) + "\n",
                         capture_output=True, text=True, check=True)
    got = [json.loads(line) for line in run.stdout.splitlines() if line.startswith('{"') and '"p_win"' in line]
    if len(got) != len(cgps):
        raise SystemExit(f"offline_recheck: {len(got)} answers for {len(cgps)} positions\n{run.stdout[:500]}")
    return got


def played(move):
    """How many tiles a move puts on the board: `8D WO(R)D` puts three (0 for an exchange or a pass)."""
    where, _, word = move.partition(" ")
    return sum(ch.isalpha() for ch in re.sub(r"\([^)]*\)", "", word)) if any(ch.isdigit() for ch in where) else 0


def cost(y, p):
    p = min(max(p, 5e-8), 1 - 5e-8)
    return -(y * math.log(p) + (1 - y) * math.log(1 - p))


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    for name in ("engine", "words", "net", "shard", "win", "first"):
        p.add_argument("--" + name, required=True)
    p.add_argument("--processes", type=int, default=4)
    a = p.parse_args()
    with open(a.first, encoding="utf-8") as f:
        first = json.load(f)
    after = first.get("view") == "after"
    at = positions(a.shard, after)
    table = {int(t): (float(x), float(y)) for t, x, y in
             (line.split() for line in open(a.win, encoding="ascii") if line.strip() and line[0] != "#")}
    parts = [at[i::a.processes] for i in range(a.processes)]
    with ThreadPoolExecutor(a.processes) as pool:
        answers = list(pool.map(lambda part: ask(a.engine, a.words, a.net, [x[0] for x in part], after), parts))
    net, now = [], []
    for part, scores in zip(parts, answers):
        for (_, spread, unseen, y, last), g in zip(part, scores):
            if after and last and played(g["move"]) == last:
                continue  # the move ended the game
            x, k = table[min(unseen, max(table))]
            net.append(cost(y, g["p_win"] + g["p_draw"] / 2))
            now.append(cost(y, g["win_model"] if after else 1 / (1 + math.exp(-(x + k * spread))) if x + k * spread > -700 else 0.0))
    gaps = [n - w for n, w in zip(net, now)]
    rng = random.Random(SEED)
    means = sorted(sum(rng.choices(gaps, k=len(gaps))) / len(gaps) for _ in range(RESAMPLES))
    lo, hi = means[int(0.025 * RESAMPLES)], means[int(0.975 * RESAMPLES) - 1]
    mine = {"positions": len(net), "net_loss": round(sum(net) / len(net), 6), "win_model_loss": round(sum(now) / len(now), 6),
            "difference": round(sum(gaps) / len(gaps), 6), "ci95": [round(lo, 6), round(hi, 6)], "passes": hi < 0}
    apart = {k: round(abs(mine[k] - first[k]), 6) for k in ("net_loss", "win_model_loss")}
    agree = mine["positions"] == first["positions"] and max(apart.values()) <= TOLERANCE and mine["passes"] == first["passes"]
    print(json.dumps({"second computation": mine, "apart from the first": apart, "agree": agree}, indent=1))
    return 0 if agree else 1


if __name__ == "__main__":
    sys.exit(main())
