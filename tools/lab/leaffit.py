"""Fits an estimate of the chance of winning where the play-outs of turns with 8 to 20 tiles in the bag stop (late.sh leaves).

Reads leaves.bin and leaves.txt.  Fits on the even positions; on the odd ones it says how far each estimate is from play-outs to
the end, for the differences between the candidates of a position, and what choosing by it is worth."""
import json, sys
import numpy as np

L = [("over", "u1"), ("bag", "u1"), ("n", "u1", 2), ("face", "u1", 2), ("tiles", "u1", 2), ("spread", "<i2"), ("leave", "<i2", 2)]
A = np.fromfile("leaves.bin", dtype=np.dtype([("pos", "<i4"), ("cand", "u1"), ("deal", "u1"), ("end", "<i2"), ("at", np.dtype(L), 3)]))
C = np.loadtxt("leaves.txt", dtype=np.float32)  # pos game cand bag spread type played equity leave score
print(len(A), "play-outs,", len(C), "moves,", int(A["pos"].max()) + 1, "positions")
wm = np.zeros((101, 2))
for t in range(101):
    b = 1.7 / np.sqrt(10 + 50 * t)
    wm[t] = b * (3 + 0.08 * t), b
if len(sys.argv) > 1:
    for l in open(sys.argv[1]):
        if l.strip() and l[0] != "#":
            t, a, b = l.split()
            wm[int(t)] = float(a), float(b)
sig = lambda z: 1 / (1 + np.exp(-np.clip(z, -30, 30)))
even = A["pos"] % 2 == 0


def features(q, kind):  # q: notes of one number of tiles in the bag
    one = np.ones(len(q), np.float32)
    S = q["spread"].astype(np.float32) / 50
    l0, l1 = q["leave"][:, 0] / np.float32(1000), q["leave"][:, 1] / np.float32(1000)
    x = [one, S]
    if kind >= 1: x += [l0, l1]
    if kind >= 2: x += [(q["tiles"][:, 0] & 3).astype(np.float32), ((q["tiles"][:, 0] >> 2) & 7).astype(np.float32), (q["tiles"][:, 0] >> 5).astype(np.float32), q["face"][:, 0] / np.float32(10)]
    return np.stack(x, 1)


def logistic(x, y, ridge=3.0):
    w = np.zeros(x.shape[1])
    for _ in range(12):
        H, g = np.diag([ridge] * x.shape[1]).astype(float), -ridge * w
        for i in range(0, len(x), 1 << 20):
            X, Y = x[i:i + (1 << 20)].astype(np.float64), y[i:i + (1 << 20)]
            p = sig(X @ w)
            g += X.T @ (Y - p)
            H += (X * (p * (1 - p))[:, None]).T @ X
        d = np.linalg.solve(H, g)
        w += d
        if np.abs(d).max() < 1e-5: break
    return w


out = {}
f = {}  # estimates for the player the search is for
y = np.where(A["end"] > 0, 1.0, np.where(A["end"] == 0, 0.5, 0.0)).astype(np.float32)
for h, side in ((0, 1), (1, 0), (2, 1)):  # after 2, 3 and 4 more turns: who is to move
    q = A["at"][:, h]
    over = q["over"] == 1
    mine = y if side == 0 else 1 - y
    T = np.where(q["bag"] > 0, q["bag"] + 7, q["n"][:, 1])
    old = sig(wm[T, 0] + wm[T, 1] * (q["spread"] + (q["leave"][:, 0] - q["leave"][:, 1].astype(np.float32)) / 100))
    got = {"win model": old.astype(np.float32)}
    for kind in (1, 2): got["fit %d" % kind] = np.zeros(len(A), np.float32)
    for b in range(1, 21):
        at = np.flatnonzero(~over & (q["bag"] == b))
        if not len(at): continue
        tr = even[at]
        for kind in (1, 2):
            x = features(q[at], kind)
            if tr.sum() < 2000:
                got["fit %d" % kind][at] = old[at]
                continue
            w = logistic(x[tr], mine[at][tr])
            got["fit %d" % kind][at] = sig(x @ w)
            out["%d %d bag %d" % (h + 2, kind, b)] = [int(tr.sum())] + [round(float(v), 4) for v in w]
    # nothing in the bag: by the tiles on the two racks, with what they are worth
    e = ~over & (q["bag"] == 0)
    for n0 in range(1, 8):
        for n1 in range(1, 8):
            at = np.flatnonzero(e & (q["n"][:, 0] == n0) & (q["n"][:, 1] == n1))
            if not len(at): continue
            tr = even[at]
            x = np.stack([np.ones(len(at)), q["spread"][at] / 50, q["face"][at, 0] / 10, q["face"][at, 1] / 10], 1).astype(np.float32)
            if tr.sum() < 500:
                for kind in (1, 2): got["fit %d" % kind][at] = old[at]
                continue
            w = logistic(x[tr], mine[at][tr])
            for kind in (1, 2): got["fit %d" % kind][at] = sig(x @ w)
            out["%d 1 racks %d %d" % (h + 2, n0, n1)] = [int(tr.sum())] + [round(float(v), 4) for v in w]
    for k, v in got.items():
        v = v if side == 0 else 1 - v
        f["%d turns, %s" % (h + 2, k)] = np.where(over, y, v)
    f["%d turns, fit 1, to the end when the bag is empty" % (h + 2)] = np.where(over | e, y, f["%d turns, fit 1" % (h + 2)])
    f["%d turns, fit 1, to the end from 3" % (h + 2)] = np.where(over | (q["bag"] <= 3), y, f["%d turns, fit 1" % (h + 2)])
    print("after %d turns: over %.3f, bag empty %.3f, 1 to 3 %.3f, 4 to 7 %.3f, more %.3f" % (h + 2, over.mean(), e.mean(),
          (~over & (q["bag"] > 0) & (q["bag"] <= 3)).mean(), (~over & (q["bag"] > 3) & (q["bag"] <= 7)).mean(), (~over & (q["bag"] > 7)).mean()))
for sd in (15, 30):
    z = np.arange(-900, 901)
    from math import erfc, sqrt
    soft = np.array([0.5 * erfc(-v / (sd * sqrt(2))) for v in z], np.float32)
    f["to the end, soft %d" % sd] = soft[np.clip(A["end"], -900, 900) + 900]
f["to the end"] = y

# by position, move and deal
K = int(A["deal"].max()) + 1
first = np.flatnonzero(A["deal"] == 0)
at = first[:, None] + np.arange(K)
pos, cand = A["pos"][first], A["cand"][first]
start = np.flatnonzero(np.r_[True, pos[1:] != pos[:-1]])
size = np.diff(np.r_[start, len(pos)])
who = np.repeat(np.arange(len(start)), size)
points = A["end"][at].mean(1)
Y = y[at]
equity = C[:, 7]
save = {"moves": C, "points": points.astype(np.float32)}
print("\n%-52s %10s %10s %10s %26s" % ("odd positions", "off, all", "off, ten", "noise", "gain a turn on the win model"))
test = pos[start] % 2 == 1
base = None
for name, v in f.items():
    F = v[at]
    D = F - Y
    M = np.add.reduceat(D, start, 0) / size[:, None]
    E = D - M[who]
    G = F - (np.add.reduceat(F, start, 0) / size[:, None])[who]
    m = E.mean(1)
    noise = E.var(1) / (K - 1)
    odd = pos % 2 == 1
    r = [np.sqrt(max(0, (m ** 2 - noise)[odd & (cand < c)].mean())) for c in (99, 10)]
    sd = np.sqrt(G.var(1)[odd].mean())
    # choose by the estimate on one half of the deals, value by play-outs to the end on the other
    won = np.zeros(len(start))
    for a, b in ((slice(0, K // 2), slice(K // 2, K)), (slice(K // 2, K), slice(0, K // 2))):
        g = F[:, a].mean(1) + 0.0008 * points  # (the same tie-break for all)
        order = np.lexsort((-g, who))
        won += Y[order[start], b].mean(1) / 2
    if base is None: base = won
    d = 100 * (won - base)[test]
    print("%-52s %10.4f %10.4f %10.3f %12.3f +- %.3f" % (name, r[0], r[1], sd, d.mean(), d.std() / np.sqrt(len(d))))
    save["f " + name] = np.stack([F[:, :K // 2].mean(1), F[:, K // 2:].mean(1)], 1).astype(np.float32)
save["y"] = np.stack([Y[:, :K // 2].mean(1), Y[:, K // 2:].mean(1)], 1).astype(np.float32)
np.savez_compressed("out/leaves.npz", **save)
json.dump(out, open("out/leaffit.json", "w"), indent=0)
