"""Scores the runs of egrace.sh together.   python egscore.py BASE DIR...   (the artifacts of one or more runs)"""
import collections, glob, random, sys
base, dirs = sys.argv[1], sys.argv[2:]
val, picks = {}, collections.defaultdict(dict)
for d in dirs:
    for f in glob.glob(d + "/**/values-*.tsv", recursive=True):
        for l in open(f, encoding="utf-8"):
            i, m, w, p, e = l.rstrip("\n").split("\t")
            if e == "1": val[int(i), m] = (float(w), float(p))
    for f in glob.glob(d + "/**/picks-*.tsv", recursive=True):
        n, ms = f.replace("\\", "/").split("/")[-1][6:].rsplit("-", 2)[:2]
        for l in open(f, encoding="utf-8"):
            i, m, s, dep, nodes, secs = l.rstrip("\n").split("\t")[:6]
            picks[int(ms), n][int(i)] = (m, int(s), int(dep), int(nodes), float(secs))
best = {}
for (i, m), v in val.items():
    if i not in best or v[1] > best[i][1]: best[i] = v
print("%d moves with an exact value in %d positions" % (len(val), len(best)))
rng = random.Random(1)
for ms in sorted({k[0] for k in picks}):
    b = picks.get((ms, base), {})
    for (q, n), P in sorted(picks.items()):
        if q != ms: continue
        loss = {i: (100 * (best[i][0] - val[i, x[0]][0]), best[i][1] - val[i, x[0]][1]) for i, x in P.items() if (i, x[0]) in val}
        N = len(loss); games = sorted({i // 100 for i in loss})
        by = collections.defaultdict(float)
        for i, x in loss.items():
            if n != base and i in b and (i, b[i][0]) in val: by[i // 100] += x[0] - 100 * (best[i][0] - val[i, b[i][0]][0])
        d = [by[g] for g in games]; boot = sorted(sum(rng.choices(d, k=len(d))) for _ in range(300)) if n != base and d else [0]
        print("%5d ms %-10s loses %.3f of winning chance, %.3f points a turn, %3d moves not the best; solved %.1f%%, depth %.2f, %7.0f nodes/s, %5.1f ms%s%s" % (
            ms, n, sum(x[0] for x in loss.values()) / N, sum(x[1] for x in loss.values()) / N, sum(x[1] > 0 for x in loss.values()),
            100 * sum(x[1] for x in P.values()) / len(P), sum(min(20, x[2]) for x in P.values()) / len(P),
            sum(x[3] for x in P.values()) / max(1e-9, sum(x[4] for x in P.values())), 1000 * sum(x[4] for x in P.values()) / len(P),
            "" if n == base else "; against %s %+.3f (%+.3f to %+.3f)" % (base, sum(d) / N, boot[int(.025 * len(boot))] / N, boot[int(.975 * len(boot))] / N),
            "" if N == len(P) else "; %d without an exact value" % (len(P) - N)))
