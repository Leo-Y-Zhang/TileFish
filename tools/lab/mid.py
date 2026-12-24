"""Adds up `late.sh mid` and `late.sh midbank`: players on turns with 8 to 20 tiles in the bag, one of each game.

  python mid.py [--half even|odd] [--to BENCH.tsv.gz] FILE...     FILE: bank-*.jsonl of one or more runs, and mid-*.tsv or a bench

What a player gains on the engine as it was (at 1 s, or at 0.3 s if it was asked with less than 1 s) a game and player, in points of
winning chance: by games won, and by the final spread as if it were off by 15 points (less noise).  --to: writes the bench anew
with every value the runs have worked out.  Intervals: normal, a game is the unit."""
import glob, gzip, json, math, sys

args = sys.argv[1:]
def take(k):
    if k not in args: return None
    i = args.index(k)
    v = args[i + 1]
    del args[i:i + 2]
    return v
half, to = take("--half"), take("--to")
rows, runs, moves, deals = {}, [], {}, {}
for f in [p for a in args for p in sorted(glob.glob(a, recursive=True))]:
    if ".tsv" in f:
        for l in (gzip.open(f, "rt") if f.endswith("gz") else open(f)):
            x = l.rstrip("\n").split("\t")
            rows[int(x[0]), int(x[1])] = x
        continue
    got, names = {}, None
    for l in open(f, encoding="utf-8"):
        r = json.loads(l)
        if "names" in r: names = r["names"]
        else:
            got[r["s"], r["i"]] = r
            k = r["s"], r["i"]
            if len(r["all"]) > 1 and r.get("n", 0) >= deals.get(k, 0):  # the values on the most deals; one move alone has none
                moves.setdefault(k, {}).update({m[0]: m[1:4] for m in r["all"]})
                deals[k] = r.get("n", 0)
    if names is None: print("no end:", f)
    else: runs.append((names, got))
if to:
    with gzip.open(to, "wt", newline="\n") as o:
        for k, x in sorted(rows.items()):
            have = [m.split(":") for m in x[10].split("|")]
            known = moves.get(k, {})
            text = [m[0] for m in have] + [t for t in known if t not in {m[0] for m in have}]
            old = {m[0]: m[1:] for m in have}
            if deals.get(k): x[9] = str(deals[k])
            x[10] = "|".join(t + ":" + ":".join(("%.5f %.2f %.5f" % tuple(known[t])).split() if t in known else old[t]) for t in text)
            o.write("\t".join(x) + "\n")
ok = lambda k: half is None or k[1] % 2 == {"even": 0, "odd": 1}[half]
by = {}  # player -> position -> (move, ms)
for names, got in runs:
    for k, r in got.items():
        if ok(k):
            for n, p in zip(names, r["picks"]): by.setdefault(n, {})[k] = (r, p[0], p[1])
def line(name, d):  # d: position -> (weight, difference in wins, in soft wins, other move)
    out = "%-58s" % name[:58]
    for j in (1, 2):
        v = [100 * x[0] * x[j] for x in d]
        m = sum(v) / len(v)
        out += " %6.3f +- %.3f" % (m, math.sqrt(sum((a - m) ** 2 for a in v)) / len(v))
    return out + "  %3.0f%% other" % (100 * sum(x[3] for x in d) / len(d))
every = {k: r for _, got in runs for k, r in got.items() if ok(k)}
W = lambda r: r["w"]
V = lambda r, m: [m[0]] + moves.get((r["s"], r["i"]), {}).get(m[0], m[1:4])  # one move only: nothing lost or gained
print("deals a move:", sorted({deals.get(k, 0) for k in every}))
print(len(every), "turns;", "a turn is %.2f turns a game and player" % (sum(map(W, every.values())) / len(every)))
sec = {}
for n in by:
    sec[n] = next((float(o[5:]) for o in n.split(":")[1].split(",") if o.startswith("time=")), 12)
print("%-58s %-16s %-16s" % ("gain a game", "won", "soft"))
print(line("(1 s on 0.3 s, as they were)", [(W(r), V(r, r["base"])[1] - V(r, r["base3"])[1], V(r, r["base"])[3] - V(r, r["base3"])[3], r["base"][0] != r["base3"][0]) for r in every.values()]))
print(line("(best by static play on 1 s)", [(W(r), V(r, r["best"])[1] - V(r, r["base"])[1], V(r, r["best"])[3] - V(r, r["base"])[3], r["best"][0] != r["base"][0]) for r in every.values()]))
for n, d in by.items():
    b = "base" if sec[n] >= 1 else "base3"
    t = sorted(x[2] for x in d.values())
    print(line(n.replace("champion:", ""), [(W(r), V(r, m)[1] - V(r, r[b])[1], V(r, m)[3] - V(r, r[b])[3], m[0] != r[b][0]) for r, m, _ in d.values()]),
          "  ms %d, 95%% %d, last %d" % (sum(t) / len(t), t[int(0.95 * len(t))], t[-1]), len(d))
