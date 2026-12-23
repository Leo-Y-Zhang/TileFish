#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Which of several engines picks the better move, position by position?  (tools/duels.cpp values the moves.)

    duels.py ask positions.jsonl OUT.jsonl MS NAME "ENGINE" ["INIT"]    one engine's move in every position: four at once,
                                                                        a thread each, as in the matches
    duels.py join positions.jsonl MOVES.tsv OUT.jsonl...                the moves to value, for `duels judge`
    duels.py score BASE ASKED.jsonl... -- VALUES.jsonl...               every engine against BASE, by tiles in the bag

ENGINE and INIT are the referee's (--a and --a-init).  A score is a mean over positions of (the chance of winning after
the engine's move - after BASE's), in points a turn; `a game` counts one player's turns of a whole game, and is what the
engine would score above BASE's 50% if each turn's gain simply added up.  95% intervals from a bootstrap over games.
"""
import glob
import json
import os
import queue
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

BINS = [(0, 0), (1, 1), (2, 7), (8, 16), (17, 34), (35, 60), (61, 86)]


def read(path):
    with open(path, encoding="utf-8") as f:
        return [json.loads(line) for line in f if line.strip()]


def ask(positions, out, ms, name, engine, init=""):
    from referee import Engine  # Linux only (/proc), so not at the top
    work, lock, done = queue.Queue(), threading.Lock(), []
    for p in positions:
        work.put(p)

    def run():
        e = Engine(engine, name, init)
        while True:
            try:
                p = work.get_nowait()
            except queue.Empty:
                break
            t0 = time.time()
            try:
                mv, err = e.best(p["cgp"], ms), None
            except Exception as ex:  # a crash or a hang: start it again and note it
                e.kill()
                e.start()
                mv, err = "pass", str(ex)
            r = {"i": p["i"], "mv": mv, "t": round(time.time() - t0, 3)}
            if err:
                r["err"] = err
            if isinstance(e.info, dict):
                r["info"] = {k: e.info[k] for k in ("phase", "by", "iters", "pos", "nodes", "rollouts", "depth", "solved", "fallback") if k in e.info}
            with lock:
                done.append(r)
        e.close()

    threads = [threading.Thread(target=run) for _ in range(4)]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    with open(out, "w", encoding="utf-8") as f:
        for r in sorted(done, key=lambda r: r["i"]):
            f.write(json.dumps(dict(r, who=name), separators=(",", ":")) + "\n")
    late = [r["t"] for r in done]
    print("%s: %d moves, %.0f ms a move, the slowest %.0f, %d errors" % (name, len(done), 1000 * sum(late) / len(late), 1000 * max(late), sum("err" in r for r in done)))


def join(positions, out, files):
    moves = {}
    for path in files:
        for r in read(path):
            moves.setdefault(r["i"], [])
            if r["mv"] not in moves[r["i"]]:
                moves[r["i"]].append(r["mv"])
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        for p in positions:
            if len(moves.get(p["i"], [])) > 0:
                f.write("%d\t%s\t%s\n" % (p["i"], p["cgp"], "|".join(moves[p["i"]])))


def score(base, asked, valued, boot=2000):
    import numpy as np
    from collections import defaultdict
    value, bag = {}, {}
    for path in valued:
        for v in read(path):
            value[v["i"]] = v
    picks = defaultdict(dict)
    for path in asked:
        for r in read(path):
            picks[r["who"]][r["i"]] = r
    names = sorted(picks)
    for v in value.values():
        bag[v["i"]] = v["bag"]

    def of(name, i, key):
        r, v = picks[name].get(i), value.get(i)
        if r is None or v is None or r["mv"] not in v["in"]:
            return None
        at = v["at"][v["in"].index(r["mv"])]
        return None if at < 0 else at if key == "at" else v[key][at] if key in v else 0.0

    games = sorted({i // 100 for i in value})
    where = {g: k for k, g in enumerate(games)}
    rng = np.random.default_rng(1)
    pick = rng.integers(0, len(games), (boot, len(games)))
    turns = [sum(lo <= b <= hi for b in bag.values()) / len(games) / 2 for lo, hi in BINS]
    print("%d positions of %d games; a player's turns a game: %s" % (len(value), len(games), " ".join("%.2f" % t for t in turns)))
    print("against %s, points of winning chance a turn; then a game" % base)
    print("%-26s %6s" % ("tiles in the bag", "same") + "".join("%17s" % ("%d-%d" % b) for b in BINS) + "%19s" % "a game" + "%17s" % "spread a game")
    rows = {}
    for name in names:
        if name == base:
            continue
        S = np.zeros((len(games), len(BINS) + 2))
        C = np.zeros((len(games), len(BINS)))
        same = bad = 0
        for i in value:
            a, b = of(name, i, "at"), of(base, i, "at")
            if a is None or b is None:
                bad += 1
                continue
            same += a == b
            k = next(k for k, (lo, hi) in enumerate(BINS) if lo <= bag[i] <= hi)
            C[where[i // 100], k] += 1
            if a != b:
                d = 100 * (of(name, i, "w") - of(base, i, "w"))
                S[where[i // 100], k] += d
                S[where[i // 100], -2] += d / 2
                S[where[i // 100], -1] += (of(name, i, "s") - of(base, i, "s")) / 2
        B, N = S[pick].sum(1), C[pick].sum(1)
        cells = []
        for k in range(len(BINS)):
            m = B[:, k] / np.maximum(1, N[:, k])
            cells.append("%+.3f +-%.3f" % (S[:, k].sum() / max(1, C[:, k].sum()), 1.96 * m.std()))
        g = B[:, -2] / len(games)
        s = B[:, -1] / len(games)
        rows[name] = S[:, -2].sum() / len(games)
        print("%-26s %5.0f%%" % (name[:26], 100 * same / max(1, len(value) - bad)) + "".join("%17s" % c for c in cells) + "%19s" % ("%+.2f +-%.2f" % (rows[name], 1.96 * g.std())) +
              "%17s" % ("%+.2f +-%.2f" % (S[:, -1].sum() / len(games), 1.96 * s.std())) + ("   %d without a legal move" % bad if bad else ""))
    return rows


def main(a):
    if a[:1] == ["ask"] and len(a) in (6, 7):
        ask(read(a[1]), a[2], int(a[3]), a[4], a[5], *a[6:])
    elif a[:1] == ["join"] and len(a) > 3:
        join(read(a[1]), a[2], a[3:])
    elif a[:1] == ["score"] and "--" in a:
        cut = a.index("--")
        score(a[1], sorted(f for x in a[2:cut] for f in glob.glob(x)), sorted(f for x in a[cut + 1:] for f in glob.glob(x)))
    else:
        raise SystemExit(__doc__)


if __name__ == "__main__":
    main(sys.argv[1:])
