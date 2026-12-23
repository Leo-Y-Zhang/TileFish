#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Speed race: Macondo's endgames, through SIU, the engine's own protocol (tools/race/run.sh runs it).

    race_macondo.py ENGINE DATA FILE MS THREADS [FLAG]
    race_macondo.py ENGINE DATA FILE moves N      not timed: the N best static values of each position

FLAG: "id" (deepen step by step, unless given) or "" (the engine's default: search to the end at once).
Prints a line an endgame: its number, value, 1 if proven (Macondo's "exact"), seconds, depth.  The clock runs from
"go" to the line that says so, or to the end of the search where none does: by then the engine has started and has
read the position.  Macondo's own benchmark (macondo-zig-bench) times the other two tasks.
"""
import subprocess
import sys
import time

engine, data, positions, ms, threads = sys.argv[1:6]
flag = sys.argv[6] if len(sys.argv) > 6 else "id"
siu = subprocess.Popen([engine], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, bufsize=1)


def send(line):
    siu.stdin.write(line + "\n")
    siu.stdin.flush()


def read():
    line = siu.stdout.readline()
    if not line or "error" in line:
        raise SystemExit("race_macondo: " + (line or "the engine has exited"))
    return line


def position(cgp):
    send("position cgp %s -lex CSW24" % cgp)
    send("isready")
    while not read().startswith("readyok"):
        pass


def moves(cgp, n):
    position(cgp)
    send("go gen top %s" % n)
    values = []
    while True:
        words = read().split()
        if words[:3] == ["info", "gen", "move"]:
            values.append("%.3f" % float(words[words.index("eq") + 1]))
        elif words[:1] == ["bestmove"]:
            return values


def solve(cgp):
    position(cgp)
    start = time.perf_counter()
    send("go endgame %s movetime %s" % (flag, ms))
    value, exact, depth, end = "none", 0, 0, None
    while True:
        line = read()
        now = time.perf_counter() - start
        words = line.split()
        if line.startswith("info endgame depth "):
            depth, value = int(words[3]), int(words[words.index("spread") + 1])
            if words[words.index("exact") + 1] == "1" and not exact:
                exact, end = 1, now
        elif words[:1] == ["bestmove"]:
            return value, exact, "%.5f" % (end or now), depth


cgps = open(positions).read().split("\n")[:-1]
send("setoption name DataPath value %s" % data)
if ms == "moves":
    for cgp in cgps:
        print("", *moves(cgp, threads))
else:
    # The engine empties its table inside the clock: a table of the size its adapter (tools/macondo_zig_bot.py) gives
    # a turn of this length.
    for name, option in (("Lexicon", "CSW24"), ("Threads", threads), ("RackTables", "false"),
                         ("EndgameHash", 16 if int(ms) < 1000 else 64)):
        send("setoption name %s value %s" % (name, option))
    solve(cgps[0])  # once more below: the first solve loads and makes its tables
    for i, cgp in enumerate(cgps):
        print(i, *solve(cgp))
send("quit")
