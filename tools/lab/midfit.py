"""What do two plies (and play-outs to the end) miss of a move with 8 to 20 tiles in the bag, by judge 1?

  python midfit.py [--look] bank-*.jsonl     (of `late.sh mid` or `midbank` with note=N)
Fits a bonus to the judge's values on the even games, whole and by halves of them; --look: tries the choice by it on the odd games."""
import glob, json, sys
import numpy as np

look = "--look" in sys.argv
R = {}
for f in [p for a in sys.argv[1:] if a != "--look" for p in sorted(glob.glob(a, recursive=True))]:
    for l in open(f, encoding="utf-8"):
        r = json.loads(l)
        if "note" in r and len(r["all"]) > 1: R[r["s"], r["i"]] = r
rows = []
for q, (k, r) in enumerate(sorted(R.items())):
    for m, x in zip(r["all"], r["note"]):
        # judge: win, soft; type tiles equity leave score | two plies: win points empty bag | end: win soft points
        rows.append([q, k[1], r["w"], r["bag"], m[1], m[3], m[2]] + x)
A = np.array(rows, float)
q, game, weight, bag, jw, js, jp, typ, played, eq, leave, score, f, fe, empty, left_leaf, yw, ys, ye = A.T
start = np.flatnonzero(np.r_[True, q[1:] != q[:-1]])
size = np.diff(np.r_[start, len(q)])
who = np.repeat(np.arange(len(start)), size)
top = lambda v: np.maximum.reduceat(v, start)[who]
P = np.clip(top(f), 0.001, 0.999)
P4 = 4 * P * (1 - P)
F, Y = f + 0.0008 * fe, ys + 0.0008 * ye
left = np.maximum(0, bag - played)
de = (eq - top(eq)) / 10
even = game % 2 == 0
first = even[start]
W = weight[start]
print("%d positions, %d moves; %d on the even games" % (len(start), len(q), first.sum()))
near = F > top(F) - 0.12
def inside(v, use):
    n = np.add.reduceat(use * 1.0, start)[who]
    if v.ndim == 1: return (v - np.add.reduceat(v * use, start)[who] / np.maximum(1, n))[use]
    return (v - np.add.reduceat(v * use[:, None], start, 0)[who] / np.maximum(1, n)[:, None])[use]
def fit(X, d, use, ridge=0.5):
    x, y = inside(P4[:, None] * X, use), inside(d, use)
    H = x.T @ x + ridge * np.eye(X.shape[1])
    b = np.linalg.solve(H, x.T @ y)
    e = y - x @ b
    s2 = (e ** 2).sum() / max(1, len(y) - np.add.reduceat(use, start).astype(bool).sum() - X.shape[1])
    return b, np.sqrt(np.diag(np.linalg.inv(H)) * s2)
def choose(v): return np.lexsort((-v, who))[start]
def gain(v, base, sel):
    a, b = choose(v), choose(base)
    out = []
    for J in (jw, js):
        g = 100 * (W * (J[a] - J[b]))[sel]
        out.append("%6.3f +- %.3f" % (g.mean(), g.std() / np.sqrt(len(g))))
    return "  ".join(out) + "  %2.0f%% other" % (100 * (a != b)[sel].mean())
halves = [("even", first)] + ([("ODD", ~first)] if look else [])
for h, sel in halves:
    print("%s games: choice among the judged moves, gain a game on two plies (won, soft)" % h)
    print("  play-outs to the end (1,000 deals)   ", gain(Y, F, sel))
    for a in (0.25, 0.5, 0.75): print("  %.2f of it, the rest two plies       " % a, gain(a * Y + (1 - a) * F, F, sel))
# how much of each the judge follows
use = even & near
x = np.stack([inside(F, use), inside(Y - F, use)], 1)
b = np.linalg.lstsq(x, inside(js + 0.0008 * jp, use), rcond=None)[0]
print("the judge's differences = %.2f * (two plies') + %.2f * (what the end says beyond them)" % tuple(b))
hot = np.stack([(left == k) * 1.0 for k in range(1, 8)], 1)
sets = {"tiles played": (["played"], np.c_[played]),
        "played, equity": (["played", "equity/10"], np.c_[played, de]),
        "+ leave, exchange": (["played", "equity/10", "leave/10", "exchange"], np.c_[played, de, leave / 10, played == 0]),
        "+ tiles left 1-7": (["played", "equity/10", "leave/10", "exchange"] + ["left %d" % k for k in range(1, 8)], np.c_[played, de, leave / 10, played == 0, hot]),
        "+ at the leaf": (["played", "equity/10", "leave/10", "exchange", "empty", "tiles there"], np.c_[played, de, leave / 10, played == 0, empty, left_leaf])}
half = game // 2 % 2
for base, name in ((F, "two plies"), (Y, "play-outs to the end")):
    d = js + 0.0008 * jp - base
    print("\nwhat the judge says beyond %s, by moves within 12%% of the best, even games" % name)
    for n, (cols, X) in sets.items():
        b, se = fit(X, d, use)
        print("%-20s" % n, "  ".join("%s %.4f (%.4f)" % z for z in zip(cols, b, se)))
        # fitted on one quarter of the games, tried on the other, inside the even half
        for s in (0.5, 1.0):
            v = base.copy()
            for z in (0, 1): v += np.where(half == z, s * P4 * (X @ fit(X, d, use & (half != z))[0]), 0)
            print("     x%.1f, crossed in the even games: %s" % (s, gain(v, base, first)))
            if look: print("     x%.1f, ODD games:              %s" % (s, gain(base + s * P4 * (X @ b), base, ~first)))
