#!/usr/bin/env python3
"""The tables of the speed race, from the folder tools/race/run.sh wrote:   python3 tools/race/table.py race

Best of the rounds.  An endgame counts as proven where the engine says so within the time, and as right where the
value it had at the end of the time is the exact one.  Exact values are those that an engine proved in any run; two
engines proving different values is an error."""
import collections
import glob
import os
import re
import sys

folder = sys.argv[1]
ENGINES = ["Tilefish", "Tilefish (new solver)", "MAGPIE", "MAGPIE without PAT", "Macondo"]
best, every, info = {}, collections.defaultdict(list), {}
for line in open(folder + "/results.tsv"):
    f = line.rstrip("\n").split("\t")
    if len(f) == 2:
        info[f[0]] = f[1]
        continue
    task, engine, threads, text = f
    number = float(text.split()[0])
    every[task, engine, threads].append(number)
    keep = min if "us/position" in text else max
    best[task, engine, threads] = keep(best.get((task, engine, threads), number), number)

print("Machine:", info["machine"])
names = {"static-shuffled": "Best static play, positions in random order", "static-played": "Best static play, in the order of play",
         "sim": "Simulation"}
for (task, engine, threads), number in sorted(best.items(), key=lambda x: (x[0][0], x[0][2], ENGINES.index(x[0][1]))):
    unit = "us a position" if task != "sim" else "positions/s"
    print("| %s | %s | %s | %s %s | rounds: %s |" % (
        names[task], threads, engine, format(number, ",.0f" if number > 1000 else ".1f"), unit,
        ", ".join("%g" % x for x in every[task, engine, threads])))

runs = collections.defaultdict(list)
exact = {}
for file in sorted(glob.glob(folder + "/eg/*.txt")):
    rows = {}
    for line in open(file):
        i, value, proven, secs, depth = line.split()
        rows[int(i)] = (value, proven == "1", float(secs))
        if proven == "1":
            known = exact.setdefault(int(i), (value, file))
            if known[0] != value:
                print("DIFFERENT EXACT VALUES: endgame %s is %s in %s and %s in %s" % (i, known[0], known[1], value, file))
    name = re.match(r"(.*)-(\d+)-(\d+)-\d+\.txt$", os.path.basename(file))
    if name:
        runs[name.groups()].append(rows)
print("\nEndgames: %s, exact value known for %d" % (info["endgames"], len(exact)))
print("| time | threads | engine | proven (each round) | right (each round) | longest search |")
for ms, threads in sorted({k[1:] for k in runs}, key=lambda x: (int(x[1]), int(x[0]))):
    for engine in ENGINES:
        rounds = runs.get((engine, ms, threads))
        if not rounds:
            continue
        proven = [sum(p and s <= int(ms) / 1000 for _, p, s in r.values()) for r in rounds]
        right = [sum(i in exact and v == exact[i][0] for i, (v, _, _) in r.items()) for r in rounds]
        print("| %s ms | %s | %s | %s | %s | %.0f ms |" % (
            ms, threads, engine, "does not say" if engine == "MAGPIE" else proven, right,
            1000 * max(s for r in rounds for _, _, s in r.values())))
