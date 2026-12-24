#!/usr/bin/env python3
"""The tables of the speed race, from the folder tools/race/run.sh wrote:   python3 tools/race/table.py race

Best of the rounds, with every round beside it.  An endgame counts as proven where the engine says so within the time,
and as right where the value it had at the end of the time is the exact one.  Exact values are those that an engine
proved in any run; two engines proving different values is an error."""
import collections
import glob
import os
import re
import sys

folder = sys.argv[1]
ENGINES = ["Tilefish", "MAGPIE", "Macondo"]
SOLVERS = ["Tilefish", "MAGPIE", "Macondo", "Macondo (at once)"]
SETUPS = {"same": "the same values", "own": "as they ship"}

rounds, info = collections.defaultdict(list), {}
for line in open(folder + "/results.tsv"):
    f = line.rstrip("\n").split("\t")
    if len(f) == 2:
        info[f[0]] = f[1]
    else:
        rounds[tuple(f[:4])].append(f[4])

TASKS = {"static-shuffled": "Best play, random order", "static-played": "Best play, order of play"}
for name in sorted({k[0] for k in rounds if k[0].startswith("sim-")}, key=lambda s: int(s[4:])):
    TASKS[name] = "Simulation, %s play-outs a candidate" % format(int(name[4:]), ",")
print("Machine: %s\n\nBuilt: %s\n" % (info["machine"], info["built"]))
print("| Task | Threads | Leave values | %s |" % " | ".join(ENGINES))
print("|---|---|---|" + "---|" * len(ENGINES))
work = collections.defaultdict(set)
for setup in SETUPS:
    for task in TASKS:
        for threads in ("1", "4"):
            cells = []
            for engine in ENGINES:
                texts = rounds.get((task, setup, engine, threads))
                if not texts:
                    continue
                numbers = [float(t.split()[0]) for t in texts]
                if task.startswith("sim-"):
                    cells.append("%s positions/s (%s)" % (format(max(numbers), ",.0f"), ", ".join("%.0f" % n for n in numbers)))
                    work[TASKS[task]].update((engine, t.split(" rollouts")[0].split()[-1]) for t in texts)
                else:
                    cells.append("%.1f us (%s)" % (min(numbers), ", ".join("%.1f" % n for n in numbers)))
            if cells:
                print("| %s | %s | %s | %s |" % (TASKS[task], threads, SETUPS[setup], " | ".join(cells)))
print()
for name in work:
    print("%s, in every run: %s" % (name, ", ".join("%s %s" % x for x in sorted(work[name]))))
for key in sorted(k for k in rounds if k[2] == "MAGPIE" and k[0].startswith("sim-")):
    print("MAGPIE %s: %s" % (" ".join(key[:2] + key[3:]), ", ".join(t.split(" s, ")[1] for t in rounds[key])))

# With the same leave values the three must find plays of the same value.  Their adjustments for a bag that is nearly
# empty differ (as shipped), so the positions are split at 14 tiles in the bag, from which no play leaves fewer than 7.
for task, n in (("static-played", "the best play"), ("sim", "the 15 candidates")):
    files = {e: [[float(x) for x in line.split()] for line in open("%s/check/%s-%s.txt" % (folder, task, e))] for e in ENGINES}
    bags = [int(row[0]) for row in files["Tilefish"]]
    files["Tilefish"] = [row[1:] for row in files["Tilefish"]]
    for name, chosen in (("14 or more", [i for i, b in enumerate(bags) if b >= 14]), ("7 to 13", [i for i, b in enumerate(bags) if b < 14])):
        def same(a, b, i):
            x, y = (sorted(files[e][i], reverse=True) for e in (a, b))
            return len(x) == len(y) and all(abs(p - q) < 0.006 for p, q in zip(x, y))
        if chosen:
            print("Value of %s, %s tiles in the bag, %d positions: the same in Tilefish and MAGPIE %d, Tilefish and Macondo %d, "
                  "MAGPIE and Macondo %d" % ((n, name, len(chosen)) + tuple(
                      sum(same(a, b, i) for i in chosen) for a, b in (ENGINES[:2], ENGINES[::2], ENGINES[1:]))))

runs = collections.defaultdict(list)
exact, provers = {}, collections.defaultdict(set)
for file in sorted(glob.glob(folder + "/eg/*.t*")):  # .truth: 20 s on 4 threads; .txt: the runs that are timed
    name = re.match(r"(.*)-(\d+)-(\d+)-\d+\.txt$", os.path.basename(file))
    rows = {}
    for line in open(file):
        i, value, proven, secs, depth = line.split()
        rows[int(i)] = (value, proven == "1", float(secs))
        if proven == "1":
            known = exact.setdefault(int(i), (value, file))
            if known[0] != value:
                print("DIFFERENT EXACT VALUES: endgame %s is %s in %s and %s in %s" % (i, known[0], known[1], value, file))
            provers[int(i)].add(re.match(r"\w+", os.path.basename(file)).group())
    if name:
        runs[name.groups()].append(rows)
count = collections.Counter(len(p) for p in provers.values())
print("\nEndgames: %s; exact value known for %d, proven by all three engines %d, by two %d, by one %d (%s)" % (
    info["endgames"], len(exact), count[3], count[2], count[1],
    ", ".join("%s %d" % x for x in sorted(collections.Counter(min(p) for p in provers.values() if len(p) == 1).items()))))
rival = {i for i, p in provers.items() if p - {"Tilefish"}}  # not on the word of Tilefish alone
print("\n| Time | Threads | Engine | Proven | Right at the end | Right, of the %d that MAGPIE or Macondo proved too | Longest search |" % len(rival))
print("|---|---|---|---|---|---|---|")
for ms, threads in sorted({k[1:] for k in runs}, key=lambda x: (int(x[1]), int(x[0]))):
    for engine in SOLVERS:
        tries = runs.get((engine, ms, threads))
        if not tries:
            continue
        proven = [sum(p and s <= int(ms) / 1000 for _, p, s in r.values()) for r in tries]
        right = [sum(i in exact and v == exact[i][0] for i, (v, _, _) in r.items()) for r in tries]
        vouched = [sum(r[i][0] == exact[i][0] for i in rival) for r in tries]
        print("| %s ms | %s | %s | %d (%s) | %d (%s) | %d (%s) | %.0f ms |" % (
            ms, threads, engine, max(proven), ", ".join(map(str, proven)), max(right), ", ".join(map(str, right)),
            max(vouched), ", ".join(map(str, vouched)),
            1000 * max(s for r in tries for _, _, s in r.values())))
for threads in ("1", "4"):  # the same endgames, the same proof: the total time of those that every engine proves in 1 s
    long = {e: runs[e, "1000", threads] for e in SOLVERS if runs.get((e, "1000", threads))}
    common = [i for i in exact if all(r[i][1] for tries in long.values() for r in tries)]
    print("\nTime to prove the %d endgames that all prove in 1 s every time, %s thread(s), best round: %s" % (
        len(common), threads, ", ".join("%s %.2f s" % (e, min(sum(r[i][2] for i in common) for r in tries)) for e, tries in long.items())))
    for extra in (0, 0.01):
        print("Proven within %.0f ms in the 1 s runs, best round: %s" % (100 + 1000 * extra, ", ".join(
            "%s %d" % (e, max(sum(p and s <= 0.1 + extra for _, p, s in r.values()) for r in tries)) for e, tries in long.items())))
