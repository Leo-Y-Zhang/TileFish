"""Scores the runs of pegrace.sh.   python pegscore.py BASE DIR...   (the artifacts of one or more runs with the same positions)"""
import collections, glob, random, sys
base, dirs = sys.argv[1], sys.argv[2:]
val, picks = {}, collections.defaultdict(dict)
for d in dirs:
    for f in glob.glob(d + "/**/pegvalues-*.tsv", recursive=True):
        for l in open(f, encoding="utf-8"):
            i, m, w, p, e = l.rstrip("\n").split("\t")
            old = val.get((int(i), m))
            if old is None or float(e) > old[2]: val[int(i), m] = (float(w), float(p), float(e))
    for f in glob.glob(d + "/**/pegpicks-*.tsv", recursive=True):
        n, ms = f.replace("\\", "/").split("/")[-1][9:].rsplit("-", 2)[:2]
        for l in open(f, encoding="utf-8"):
            x = l.rstrip("\n").split("\t"); picks[int(ms), n][int(x[0])] = (x[1], int(x[4]), float(x[5]))
best = {}
for (i, m), v in val.items():
    if i not in best or v[:2] > best[i][:2]: best[i] = v
print("%d moves valued in %d positions; %.0f%% of their endgames solved" % (len(val), len(best), 100 * sum(v[2] for v in val.values()) / max(1, len(val))))
rng = random.Random(1)
for ms in sorted({k[0] for k in picks}):
    b = picks.get((ms, base), {})
    for (q, n), P in sorted(picks.items()):
        if q != ms: continue
        L = [i for i, x in P.items() if (i, x[0]) in val]
        lose = lambda i, x: (100 * (best[i][0] - val[i, x[0]][0]), best[i][1] - val[i, x[0]][1])
        d = [lose(i, P[i])[0] - lose(i, b[i])[0] for i in L if n != base and i in b and (i, b[i][0]) in val]
        t = sorted(sum(rng.choices(d, k=len(d))) / len(d) for _ in range(400)) if d else [0]
        print("%5d ms %-9s loses %.2f of winning chance, %.2f points a turn; %4.1f%% proven, %4.0f ms%s" % (
            ms, n, sum(lose(i, P[i])[0] for i in L) / len(L), sum(lose(i, P[i])[1] for i in L) / len(L), 100 * sum(x[1] for x in P.values()) / len(P),
            1000 * sum(x[2] for x in P.values()) / len(P), "" if not d else "; against %s %+.2f (%+.2f to %+.2f)" % (base, sum(d) / len(d), t[int(.025 * len(t))], t[int(.975 * len(t))])))
