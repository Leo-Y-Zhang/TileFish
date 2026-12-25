"""Adds up the pieces of late.sh.   python late.py late-*.jsonl... [-v]      (turns a game: a player's, from the same games)"""
import collections, glob, json, random, sys

files = [p for a in sys.argv[1:] for p in sorted(glob.glob(a, recursive=True))]
rows, seen, ngames = [], set(), 0
for f in files:
    for l in open(f, encoding="utf-8"):
        r = json.loads(l)
        if "games" in r:
            if ("g", r["first"]) not in seen: seen.add(("g", r["first"])); ngames += r["games"]
        elif r["i"] not in seen: seen.add(r["i"]); rows.append(r)
rng = random.Random(7)


def weight(r):  # of the decided turns one in five was judged; it stands for the others
    return 0 if "moves" not in r else (dec_all[r["bag"]] / max(1, dec_judged[r["bag"]]) if r["decided"] else 1)


dec_all = collections.Counter(r["bag"] for r in rows if r["decided"])
dec_judged = collections.Counter(r["bag"] for r in rows if r["decided"] and "moves" in r)


def gap(r, a, b, table="j1", k=0):  # how much better move a is than move b, per cent of winning chance (k = 0) or points (k = 1)
    if a == b or not r[table]: return 0.0
    return (100 if k == 0 else 1) * (r[table][a][k] - r[table][b][k])


def pick(r, who): return {"1s": r["picks"][:2], "0.3s": r["picks"][2:3], "long": r["picks"][3:4], "best0": [r["best0"]], "best1": [r["best1"]], "best2": [r["best2"]]}[who]


def loss(r, who, ref="best1", table="j1", k=0):
    a, P = pick(r, ref)[0], pick(r, who)
    return sum(gap(r, a, b, table, k) for b in P) / len(P)


def interval(R, f, total=False):
    """Mean of f over the turns (or its sum a game and player) with a 95 % interval, games drawn again."""
    by = collections.defaultdict(list)
    for r in R:
        if weight(r): by[r["i"] // 100].append((weight(r), f(r)))
    g = [(sum(w * x for w, x in v), sum(w for w, _ in v)) for v in by.values()]
    zero = ngames - len(g)
    def value(s):
        a, b = sum(x for x, _ in s), sum(y for _, y in s)
        return a / (2 * ngames) if total else a / max(1e-9, b)
    if not g: return 0, 0, 0
    boot = sorted(value(rng.choices(g, k=len(g))) for _ in range(1000))
    return value(g), boot[25], boot[974]


def show(name, x): return "%s %5.2f (%5.2f to %5.2f)" % (name, *x)


print("%d games, %d turns with 2 to 7 in the bag (%.3f a player and game); decided %d, of them judged %d" % (
    ngames, len(rows), len(rows) / (2 * ngames), sum(dec_all.values()), sum(dec_judged.values())))
print("\nLoss of winning chance (%), valued by judge 1 on fresh deals")
for b in list(range(2, 8)) + [0]:
    R = [r for r in rows if (r["bag"] == b or not b) and weight(r)]
    n = sum((r["bag"] == b or not b) for r in rows)
    print("bag %s: %.3f turns a game, %3d judged | %s | %s | %s | %s | %s" % (
        b or "all", n / (2 * ngames), len(R), show("1 s a turn", interval(R, lambda r: loss(r, "1s"))), show("0.3 s", interval(R, lambda r: loss(r, "0.3s"))),
        show("long", interval(R, lambda r: loss(r, "long"))), show("1 s in points", interval(R, lambda r: loss(r, "1s", k=1))),
        "a game at 1 s %.3f, 0.3 s %.3f" % tuple(interval(R, lambda r, w=w: loss(r, w), True)[0] * (n / max(1e-9, sum(weight(r) for r in R))) for w in ("1s", "0.3s"))))
J = [r for r in rows if weight(r)]
print("\nall turns: %s | %s" % (show("a game at 1 s", interval(J, lambda r: loss(r, "1s"), True)), show("at 0.3 s", interval(J, lambda r: loss(r, "0.3s"), True))))
print("judge 0's choice (static play, exact endgames) against the engine's at 1 s, valued by judge 1: %s" % show("gain", interval(J, lambda r: loss(r, "1s") - loss(r, "best0"))))
print("the same by judge 0: %s" % show("gain", interval(J, lambda r: loss(r, "1s", "best0", "j0"))))
S = [r for r in J if r["best2"] >= 0]
if S:
    print("\nThe %d turns with the strongest judge (its own deals: %s)" % (len(S), S[0]["n"][1]))
    print("  loss at 1 s: judge 1's choice, valued by judge 1  %s" % show("", interval(S, lambda r: loss(r, "1s", table="j1s"))))
    print("               the same choice, valued by judge 2   %s" % show("", interval(S, lambda r: loss(r, "1s", table="j2"))))
    print("               judge 2's own choice, valued by it   %s" % show("", interval(S, lambda r: loss(r, "1s", "best2", "j2"))))
    print("               judge 2's choice, valued by judge 1  %s" % show("", interval(S, lambda r: loss(r, "1s", "best2", "j1s"))))
    print("               judge 0's choice, valued by judge 2  %s" % show("", interval(S, lambda r: loss(r, "1s", table="j2") - loss(r, "best0", table="j2"))))
print("\nWhere the loss is (judge 1, at 1 s)")
tiles = lambda r, i: r["moves"][i][4] if r["moves"][i][3] == 0 else 0
total = sum(weight(r) * loss(r, "1s") for r in J)
for name, f in [("best move not among the 30 of the engine", lambda r: r["moves"][r["best1"]][1] >= 30),
                ("among the 30, but left out before the first deal (34 points behind)", lambda r: r["moves"][r["best1"]][1] < 30 and r["moves"][r["best1"]][2] > 34),
                ("best move a pass", lambda r: r["moves"][r["best1"]][3] == 2),
                ("best move an exchange", lambda r: r["moves"][r["best1"]][3] == 1),
                ("best move empties the bag, the engine's does not", lambda r: tiles(r, r["best1"]) >= r["bag"] > tiles(r, r["picks"][0])),
                ("the engine's move empties the bag, the best does not", lambda r: tiles(r, r["best1"]) < r["bag"] <= tiles(r, r["picks"][0])),
                ("both empty it", lambda r: min(tiles(r, r["best1"]), tiles(r, r["picks"][0])) >= r["bag"]),
                ("neither", lambda r: max(tiles(r, r["best1"]), tiles(r, r["picks"][0])) < r["bag"])]:
    L = [r for r in J if r["best1"] not in r["picks"][:2] and f(r)]
    big = [r for r in L if loss(r, "1s") >= 1 and loss(r, "1s") > 2 * r["se"][r["picks"][0]] * 100]
    print("  %-68s %3d turns, %3d of them surely lose 1%% or more, %5.1f%% of the loss" % (name, len(L), len(big), 100 * sum(weight(r) * loss(r, "1s") for r in L) / max(1e-9, total)))
D = [r for r in J if r["best1"] not in r["picks"][:2]]
print("  %d of %d judged turns: both asks at 1 s differ from the judge's choice; both asks agree in %.0f%%" % (len(D), len(J), 100 * sum(r["picks"][0] == r["picks"][1] for r in J) / max(1, len(J))))
print("  mean standard error from the deals of one turn's loss: %.2f" % (100 * sum(r["se"][r["picks"][0]] for r in J if r["se"]) / max(1, sum(bool(r["se"]) for r in J))))
if "-v" in sys.argv:
    for r in sorted(J, key=lambda r: -loss(r, "1s"))[:12]: print(r["i"], r["bag"], r["spread"], "%.1f" % loss(r, "1s"), [m[:3] for m in r["moves"]], r["picks"], r["j1"])
