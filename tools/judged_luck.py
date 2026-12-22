#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""How much luck is left in moves judged by a look two plies ahead, and what choosing by it is worth.

    for d in 1 2 4 8 16 32; do ./selfplay ENABLE.txt d$d.tsv 5000 900000 candidates 16 deals $d; done
    ./selfplay features ENABLE.txt d32.tsv d32.feat after
    python3 tools/judged_luck.py --base d32.feat d*.tsv

The shards hold the same moves of the same positions, judged on more and more deals: the deals of a
shorter look are the first ones of a longer look.  Taking them out of the longest look leaves deals
that the shorter one has not seen, and those are its judge:

  gain   by how many points (hundredths of a chance of winning) the move that K deals like best beats
         the static evaluation's choice, with its standard error
  left   the least that a net could leave (tools/train.py, `left`, the first of its numbers) on
         positions judged on K deals: the share of the static evaluation's squared error in the
         differences between moves that is only the luck of those deals
"""
import argparse
import os
import sys

import numpy as np

sys.path.append(os.path.dirname(os.path.abspath(__file__)))
import features as ft  # noqa: E402


def read(path):
    """(deals, the moves' names, their chances of winning [positions, moves]) of a judged shard."""
    with open(path, encoding="utf-8") as f:
        meta = dict(x.split("=", 1) for x in f.readline().split()[4:])
        judged = [[m.split("|") for m in line.rstrip("\n").split("\t")[6].split(";")] for line in f]
    return int(meta["deals"]), [[m[0] for m in p] for p in judged], np.array([[float(m[1]) for m in p] for p in judged])


def study(looks, base=None):
    """One result for every look but the longest; `looks` are (deals, chances of winning), `base` the static evaluation's."""
    looks = sorted(looks, key=lambda x: x[0])
    most, longest = looks[-1]
    apart = lambda x: x - x.mean(1, keepdims=True)  # noqa: E731 - the differences between a position's moves
    out = []
    for deals, win in looks[:-1]:
        rest = (most * longest - deals * win) / (most - deals)
        better = 100 * (rest[np.arange(len(win)), win.argmax(1)] - rest[:, 0])
        row = {"deals": deals, "gain": better.mean(), "error": better.std(ddof=1) / len(better) ** 0.5}
        if base is not None:
            luck = (apart(win) * (apart(win) - apart(rest))).mean()  # what the unseen deals do not repeat
            row["left"] = luck / ((apart(win) - apart(base)) ** 2).mean()
        out.append(row)
    return out


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    a.add_argument("shards", nargs="+")
    a.add_argument("--base", help="one of them as network inputs (selfplay features ... after), for `left`")
    args = a.parse_args(argv)
    looks = [read(p) for p in args.shards]
    if any(names != looks[0][1] for _, names, _ in looks) or len({d for d, _, _ in looks}) != len(looks) or len(looks) < 2:
        raise SystemExit("judged_luck: the shards must hold the same moves, judged on different numbers of deals")
    base = None
    if args.base:
        logit = ft.read(args.base)[2]["base_logit"].astype(float)
        base = (1 / (1 + np.exp(-logit))).reshape(looks[0][2].shape)
    print(f"{len(looks[0][1])} positions, {len(looks[0][1][0])} moves each")
    for r in study([(d, w) for d, _, w in looks], base):
        print(f"{r['deals']:4} deals: gain {r['gain']:6.3f} +- {r['error']:.3f} points" + (f", left {r['left']:.4f}" if "left" in r else ""))


if __name__ == "__main__":
    main()
