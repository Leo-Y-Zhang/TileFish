#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Is Macondo held back behind tools/macondo_zig_bot.py?  Two tests on positions of finished matches.

    macondo_check.py NEW_ENGINE OLD_ENGINE DATA LEXICON POSITIONS OUT JOB JOBS

1. The same engine?  Both versions run the same simulations and endgames without a clock: every line must be equal,
   and the time tells whether one is slower.
2. Endgames that ran out of time: what each way of asking for them plays after 0.3 s and 1 s, through the adapter's
   own code, and what each answer is worth (a long search of that move alone).
"""
import json
import multiprocessing
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import macondo_zig_bot as mz  # noqa: E402

NEW, OLD, DATA, LEX, POSITIONS, OUT, JOB, JOBS = sys.argv[1:9]
MODE = ["simming", "2", "15", "leaves=0", "stopcondition=99.9"]
WAYS = [  # name, seconds, table in MB, depth (o: as for 1.0.8, n: as for 1.0.10), further words
    ("old", 0.3, 16, "o", ""),
    ("new", 0.3, 16, "n", ""),
    ("all", 0.3, 16, "n", " alldepths"),
    ("nocap", 0.3, 16, "n", " nocap"),
    ("both", 0.3, 16, "n", " alldepths nocap"),
    ("both64", 0.3, 64, "n", " alldepths nocap"),
    ("new-1s", 1.0, 64, "n", ""),
    ("both-1s", 1.0, 64, "n", " alldepths nocap"),
]


def tiles(cgp):
    """Tiles the mover cannot see, and those on the rack, as the adapter counts them."""
    rows, racks = cgp.split()[:2]
    rack = len(racks.split("/")[0])
    return 100 - (225 - mz.squares(rows).count(".")) - rack, rack


def table(bot, size):
    bot.siu.send("setoption name EndgameHash value %d" % size)
    bot.siu.send("isready")
    bot.siu.until("readyok")


def worth(bot, cgp, move):
    """The change in spread after `move`, searched alone for up to 6 s: [spread, exact, depth]."""
    bot.siu.send("position cgp %s -lex %s" % (cgp, LEX))
    bot.siu.send("go endgame depth 25 id movetime 6000 only %s" % move)
    done = [mz.fields(ln) for ln in bot.siu.until("bestmove ") if ln.startswith("info endgame depth ")]
    return [int(done[-1]["spread"]), int(done[-1]["exact"]), int(done[-1]["depth"])] if done else None


def available():
    """Megabytes of memory the machine still has."""
    return int([ln for ln in open("/proc/meminfo") if ln.startswith("MemAvailable")][0].split()[1]) // 1024


def endgames(part):
    # An engine for each table size: in run 51670276118, where one engine changed its table for every search, all three
    # machines were shut down, two of them after 6 to 7 minutes of this test; memory is the likely cause, not a proven one.
    bots = {16: mz.Bot(NEW, DATA, LEX, 1, MODE), 64: mz.Bot(NEW, DATA, LEX, 1, MODE)}
    for size in bots:
        table(bots[size], size)
    out = []
    for k, (kind, source, first, reached, played, cgp) in part:
        if available() < 2500:
            print("stopped: %d MB of memory left" % available(), flush=True)
            break
        unseen, rack = tiles(cgp)
        n = unseen + rack
        picks = {}
        for w in range(len(WAYS)):
            name, seconds, size, depth, words = WAYS[(w + k) % len(WAYS)]
            bot = bots[size]
            start = time.monotonic()
            bot.siu.send("position cgp %s -lex %s" % (cgp, LEX))
            plies = max(2, n - 1) if depth == "o" else min(25, max(2, 2 * n))
            move, lines = bot.search("endgame depth %d winout id%s" % (plies, words), start + seconds - mz.MARGIN)
            ms = round(1000 * (time.monotonic() - start), 1)
            if bot.owed:
                bot.siu.until("bestmove ")
                bot.owed = False
            done = [mz.fields(ln) for ln in lines if ln.startswith("info endgame depth ")]
            if not done:
                move = bot.static()
            picks[name] = [move, int(done[-1]["depth"]) if done else 0, ms, int(done[-1]["exact"]) if done else 0]
        moves = sorted({p[0] for p in picks.values()})
        value = {}
        if len(moves) > 1:
            value = {m: worth(bots[64], cgp, m) for m in moves}
        out.append({"k": k, "kind": kind, "source": source, "first": first, "reached": reached, "n": n,
                    "played": played, "scores": cgp.split()[2], "picks": picks, "worth": value})
    for bot in bots.values():
        bot.siu.proc.kill()
        bot.siu.proc.wait()
    return out


def same(rows):
    """Both versions without a clock: equal lines, and the time each took."""
    bots = {"new": mz.Bot(NEW, DATA, LEX, 1, MODE), "old": mz.Bot(OLD, DATA, LEX, 1, MODE)}
    spent = {("sim", v): 0.0 for v in bots} | {("endgame", v): 0.0 for v in bots}
    count, equal = {"sim": 0, "endgame": 0}, {"sim": 0, "endgame": 0}
    for i, (kind, _, _, _, _, cgp) in enumerate(rows):
        what = "sim" if kind == "sim" else "endgame"
        unseen, _ = tiles(cgp)
        go = "go sim candidates 15 depth %d stopcondition 99.9 cycle 1 summaries 0 bestcap 0 leaves 0 cap 200" % (
            unseen if unseen <= 14 else 2) if what == "sim" else "go endgame depth 4 winout id"
        said = {}
        for v in (("new", "old") if i % 2 else ("old", "new")):
            siu = bots[v].siu
            siu.send("position cgp %s -lex %s" % (cgp, LEX))
            start = time.monotonic()
            siu.send(go)
            lines = siu.until("bestmove ")
            spent[what, v] += time.monotonic() - start
            keep = []
            for ln in lines:
                words = ln.split()
                if ln.startswith("info sim move ") or ln.startswith("bestmove "):
                    keep.append(ln)
                elif ln.startswith("info sim status "):
                    keep.append([mz.fields(ln).get(x) for x in ("status", "iters", "rollouts", "nodes")])
                elif ln.startswith("info endgame depth "):
                    keep.append([mz.fields(ln).get(x) for x in ("depth", "move", "spread", "exact", "nodes")])
                elif "error" in words:
                    keep.append(ln)
            said[v] = keep
        count[what] += 1
        equal[what] += said["new"] == said["old"] and len(said["new"]) > 1
    return {"count": count, "equal": equal, "seconds": {"%s %s" % k: round(s, 2) for k, s in spent.items()}}


def main():
    rows = [tuple(ln.rstrip("\n").split("\t")) for ln in open(POSITIONS, encoding="utf-8")]
    os.makedirs(OUT, exist_ok=True)
    if JOB == "0":
        got = same([r for r in rows if r[0] == "sim"] + [r for r in rows if r[0] == "hard"][:60])
        print("same engine:", json.dumps(got), flush=True)
        with open(OUT + "/same.json", "w") as f:
            json.dump(got, f)
    mine = [(k, r) for k, r in enumerate(rows) if r[0] != "sim"][int(JOB)::int(JOBS)]
    with multiprocessing.Pool(4) as pool, open(OUT + "/endgames-%s.jsonl" % JOB, "w") as f:
        for part in pool.imap_unordered(endgames, [mine[i:i + 8] for i in range(0, len(mine), 8)]):
            for r in part:
                f.write(json.dumps(r) + "\n")
            f.flush()
            print("%d answered, %d MB of memory left" % (len(part), available()), flush=True)
    print("done", len(mine), flush=True)


if __name__ == "__main__":
    main()
