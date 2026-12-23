"""Do two solvers agree on every endgame that both call solved?   python egproof.py A B DIR..."""
import collections, glob, sys
a, b, dirs = sys.argv[1], sys.argv[2], sys.argv[3:]
got = collections.defaultdict(dict)
for d in dirs:
    for f in glob.glob(d + "/**/picks-*.tsv", recursive=True):
        n = f.replace("\\", "/").split("/")[-1][6:].rsplit("-", 2)[0]
        for l in open(f, encoding="utf-8"):
            x = l.rstrip("\n").split("\t")
            if len(x) > 6 and x[2] == "1":
                old = got[n].setdefault(int(x[0]), x[6])
                if old != x[6]: print("%s contradicts itself in %s: %s and %s" % (n, x[0], old, x[6]))
both = set(got[a]) & set(got[b]); bad = [i for i in both if got[a][i] != got[b][i]]
print("%s solved %d, %s solved %d, both %d; they differ in %d %s" % (a, len(got[a]), b, len(got[b]), len(both), len(bad), [(i, got[a][i], got[b][i]) for i in bad[:8]]))
