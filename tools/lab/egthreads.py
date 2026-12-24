"""Time to proof and nodes of the runs of egthreads.sh, thread counts and versions against the first name with one thread.
python egthreads.py DIR...   (the artifacts of one or more runs)"""
import collections, glob, math, sys
P = collections.defaultdict(dict)
val = {}
for d in sys.argv[1:]:
    for f in glob.glob(d + "/**/values-*.tsv", recursive=True):
        for l in open(f, encoding="utf-8"):
            i, m, w, p, e = l.rstrip("\n").split("\t")
            if e == "1": val[int(i), m] = (float(w), float(p))
    for f in sorted(glob.glob(d + "/**/picks-*.tsv", recursive=True)):
        n, ms = f.replace("\\", "/").split("/")[-1][6:].rsplit("-", 2)[:2]
        for l in open(f, encoding="utf-8"):
            i, m, s, dep, nodes, secs, pts = l.rstrip("\n").split("\t")
            P[int(ms), n][int(i)] = (m, int(s), int(dep), int(nodes), max(float(secs), 1e-6), float(pts))
best = {}
for (i, m), v in val.items(): best[i] = max(best.get(i, -1e9), v[1])
top = max(k[0] for k in P)
names = sorted({k[1] for k in P}, key=lambda n: (n.rsplit("x", 1)[0], int(n.rsplit("x", 1)[1])))
base = {n: n.rsplit("x", 1)[0] + "x1" for n in names}
base = {n: b if b in names else next(k for k in names if k.endswith("x1")) for n, b in base.items()}
for ms in sorted({k[0] for k in P}):
    for n in names:
        x = P.get((ms, n))
        if not x: continue
        b = P.get((ms, base[n])) or P.get((ms, names[0]))
        both = [i for i in x if i in b and x[i][1] and b[i][1]]
        r = [math.log(x[i][4] / b[i][4]) for i in both]
        known = [i for i in x if (i, x[i][0]) in val]
        wrong = [i for i in x if x[i][1] and i in best and x[i][5] != best[i]]
        se = 1.96 * (sum((q - sum(r) / len(r)) ** 2 for q in r) / len(r) / len(r)) ** .5 if r else 0
        print("%6d ms %-9s %d: proven %.1f%%, mean %.1f ms, sum of those proven by both %.3f of one thread's (each: %.3f, x%.3f), nodes %.3f, %.0f nodes/s; loses %.3f points, %.3f win%%; %d wrong; 95%% within %.1f ms, longest %.1f ms" % (
            ms, n, len(x), 100 * sum(q[1] for q in x.values()) / len(x), 1000 * sum(q[4] for q in x.values()) / len(x),
            sum(x[i][4] for i in both) / max(1e-9, sum(b[i][4] for i in both)), math.exp(sum(r) / max(1, len(r))), math.exp(se),
            sum(x[i][3] for i in both) / max(1, sum(b[i][3] for i in both)), sum(q[3] for q in x.values()) / sum(q[4] for q in x.values()),
            sum(best[i] - val[i, x[i][0]][1] for i in known) / max(1, len(known)),
            sum(100 * ((best[i] > 0) + .5 * (best[i] == 0) - val[i, x[i][0]][0]) for i in known) / max(1, len(known)), len(wrong),
            1000 * sorted(q[4] for q in x.values())[int(.95 * (len(x) - 1))], 1000 * max(q[4] for q in x.values())))
        if ms == top and b is not x:
            for lo, hi in ((0, .003), (.003, .03), (.03, .3), (.3, 3), (3, 1e9)):
                k = [i for i in both if lo <= b[i][4] < hi]
                if k: print("          one thread takes %5.0f to %5.0f ms: %3d endgames, time %.3f (each %.3f), nodes %.3f" % (1000 * lo, min(1000 * hi, 99999), len(k),
                    sum(x[i][4] for i in k) / sum(b[i][4] for i in k), math.exp(sum(math.log(x[i][4] / b[i][4]) for i in k) / len(k)), sum(x[i][3] for i in k) / sum(b[i][3] for i in k)))
