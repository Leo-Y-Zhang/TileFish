"""Adds up same.sh.   python same.py NAME A1 B1 A2 B2"""
import collections, math, sys

name = sys.argv[1]
A, B, A2, B2 = ([l.rstrip("\n").rsplit("|", 1) for l in open(f, encoding="utf-8")] for f in sys.argv[2:6])
assert len(A) == len(B) == len(A2) == len(B2) and len(A) > 0
order = ["bag 21 and more", "bag 8 to 20", "bag 2 to 7", "bag 1", "endgame"]


def part(b):
    return order[0] if b > 20 else order[1] if b > 7 else order[2] if b > 1 else order[3] if b else order[4]


n, move, same, repeat, ta, tb = (collections.Counter() for _ in range(6))
logs, shown = collections.defaultdict(list), 0
for a, b, a2, b2 in zip(A, B, A2, B2):
    x, y = a[0].split("|"), b[0].split("|")
    assert x[:3] == y[:3], "not the same positions"
    k = x[2], part(int(x[1]))
    n[k] += 1
    move[k] += x[3] == y[3]
    same[k] += a[0] == b[0]
    repeat[k] += a[0] == a2[0] and b[0] == b2[0]
    p, q = float(a[1]) + float(a2[1]), float(b[1]) + float(b2[1])
    ta[k] += p
    tb[k] += q
    logs[k].append(math.log(max(p, 1e-3) / max(q, 1e-3)))
    if a[0] != b[0] and shown < 12:
        shown += 1
        print("  other:", a[0][:230], "\n        ", b[0][:230])
print("== %s: %d positions" % (name, len({l[0].split("|")[0] for l in A})))
for k in sorted(n, key=lambda k: (k[0], order.index(k[1]))):
    L = logs[k]
    m = sum(L) / len(L)
    sd = (sum((v - m) ** 2 for v in L) / max(1, len(L) - 1) / len(L)) ** 0.5
    print("%-34s %-16s %5d answers: %5d the same move, %5d the same in every number, %5d repeat; %.0f ms an answer, time A/B %.3f, turn by turn %.3f (%.3f to %.3f)" % (
        k[0], k[1], n[k], move[k], same[k], repeat[k], ta[k] / 2 / n[k], ta[k] / tb[k], math.exp(m), math.exp(m - 2 * sd), math.exp(m + 2 * sd)))
print("%s: %d answers, %d the same move, %d the same in every number, %d repeat" % (name, sum(n.values()), sum(move.values()), sum(same.values()), sum(repeat.values())))
