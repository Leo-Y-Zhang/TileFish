#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Speed race: Macondo's endgames, through SIU, the engine's own protocol (tools/race/run.sh runs it).

    race_macondo.py ENGINE DATA FILE MS THREADS

Prints a line an endgame: its number, value, 1 if proven (Macondo's "exact"), seconds, depth.  The clock runs from
"go" to the line that says so, or to the end of the search where none does: by then the engine has started and has
read the position.  Macondo's own benchmark (macondo-zig-bench) times the other two tasks.
"""
import subprocess
import sys
import time

engine, data, positions, ms, threads = sys.argv[1:6]
siu = subprocess.Popen([engine], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, bufsize=1)


def send(line):
    siu.stdin.write(line + "\n")
    siu.stdin.flush()


def read():
    line = siu.stdout.readline()
    if not line or "error" in line:
        raise SystemExit("race_macondo: " + (line or "the engine has exited"))
    return line


def solve(cgp):
    send("position cgp %s -lex CSW24" % cgp)
    send("isready")
    while not read().startswith("readyok"):
        pass
    start = time.perf_counter()
    send("go endgame id movetime %s" % ms)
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


# The engine empties its table inside the clock: a table of the size its adapter (tools/macondo_zig_bot.py) gives
# a turn of this length.
for name, option in (("DataPath", data), ("Lexicon", "CSW24"), ("Threads", threads), ("RackTables", "false"),
                     ("EndgameHash", 16 if int(ms) < 1000 else 64)):
    send("setoption name %s value %s" % (name, option))
cgps = open(positions).read().split("\n")[:-1]
solve(cgps[0])  # once more below: the first solve loads and makes its tables
for i, cgp in enumerate(cgps):
    print(i, *solve(cgp))
send("quit")
