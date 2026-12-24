"""Adds up the pieces of `late.sh bank`.   python bank.py bank-*.jsonl... [--half even|odd]

For every player asked: the winning chance it loses (against the best move the judge knows) a turn and a game and player, what it
gains on the engine as it was in the studies (1 s, or 0.3 s if it was asked with time=0.3 or less), and its time a move.
The turns come from 2,800 games; intervals from drawing whole games again.  Points of winning chance, per cent."""
import collections, glob, json, random, sys

args = sys.argv[1:]
half = None
if "--half" in args:
    k = args.index("--half")
    half = {"even": 0, "odd": 1}[args[k + 1]]
    del args[k:k + 2]
GAMES = {740010: 434, 740020: 1232, 740030: 574, 740050: 560}
R, names = {}, None
for f in [p for a in args for p in sorted(glob.glob(a, recursive=True))]:
    for l in open(f, encoding="utf-8"):
        r = json.loads(l)
        if "names" in r:
            assert names in (None, r["names"]), "pieces of different runs"
            names = r["names"]
        else:
            R[r["s"], r["i"]] = r
R = [r for k, r in sorted(R.items()) if half is None or k[1] // 100 % 2 == half]
seeds = sorted({r["s"] for r in R})
games = sum(GAMES[s] for s in seeds) / (1 if half is None else 2)
rng = random.Random(9)
by = collections.defaultdict(list)
for r in R: by[r["s"], r["i"] // 100].append(r)
by = list(by.values())
draws = [[rng.randrange(len(by)) for _ in by] for _ in range(1000)]


def ci(f, per_game=False):
    a = [sum(r["w"] * f(r) for r in g) for g in by]
    b = [1 if per_game else sum(r["w"] for r in g) for g in by]
    scale = len(by) / (2 * games) if per_game else 1  # the games without such a turn lose nothing; two players
    q = lambda I: scale * sum(a[i] for i in I) / sum(b[i] for i in I)
    s = sorted(map(q, draws))
    return "%6.2f (%5.2f to %5.2f)" % (q(range(len(by))), s[25], s[974])


checks = [(r["check"][0] - r["best"][1], r["check"][1] - r["best"][2]) for r in R if "check" in r]
if checks:
    print("%d turns of %d games; %d values worked out again: %d the same, largest difference %.4f of a win, %.2f points" % (
        len(R), games, len(checks), sum(abs(a) < 1e-4 and abs(b) < 0.02 for a, b in checks), max(abs(a) for a, _ in checks), max(abs(b) for _, b in checks)))
print("%-52s %-24s %-24s %-24s %-24s %s" % ("", "lost a turn", "lost a game", "gain a game", "gain in points a turn", "other move, ms: mean, 95%, longest"))
rows = [("the engine at 1 s (studies)", lambda r: r["base"], None), ("the engine at 0.3 s (studies)", lambda r: r["base3"], None)]
rows += [(n, (lambda r, k=k: r["picks"][k][0]), k) for k, n in enumerate(names)]
short = lambda n: any(x in n for x in ("time=0.3", "time=0.2", "time=0.1"))
for n, move, k in rows:
    base = "base3" if short(n) else "base"
    loss = lambda r: 100 * (r["best"][1] - move(r)[1])
    line = "%-52s %s %s" % (n.replace("champion:", "")[:52], ci(loss), ci(loss, True))
    if k is not None:
        t = sorted(r["picks"][k][1] for r in R)
        line += " %s %s %3.0f%%, %d, %d, %d" % (ci(lambda r: 100 * (move(r)[1] - r[base][1]), True), ci(lambda r: move(r)[2] - r[base][2]),
                                               100 * sum(move(r)[0] != r[base][0] for r in R) / len(R), sum(t) / len(t), t[int(0.95 * len(t))], t[-1])
    print(line)
print("\nlost a turn by tiles in the bag" + "".join("%8d" % b for b in range(2, 8)))
for n, move, k in rows:
    cells = []
    for b in range(2, 8):
        S = [r for r in R if r["bag"] == b]
        cells.append(sum(r["w"] * 100 * (r["best"][1] - move(r)[1]) for r in S) / max(1e-9, sum(r["w"] for r in S)))
    print("%-31s" % n.replace("champion:", "")[:31] + "".join("%8.2f" % c for c in cells))
