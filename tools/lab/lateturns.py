"""How often a turn with 2 to 7 tiles in the bag comes up in real matches, and how close those are.   python lateturns.py LOG.jsonl.gz..."""
import collections, glob, gzip, json, sys
for path in [p for a in sys.argv[1:] for p in sorted(glob.glob(a))]:
    games, turns, close, plays = 0, collections.Counter(), collections.Counter(), collections.Counter()
    for line in gzip.open(path, "rt", encoding="utf-8"):
        g = json.loads(line)
        if "record" not in g: continue
        games += 1
        for r in g["record"]:
            if not 2 <= r.get("bag", 0) <= 7: continue
            turns[r["p"], r["bag"]] += 1
            w = (r.get("info") or {}).get("best") or {}
            if r["p"] == 0 and w.get("w") is not None: close[min(4, int(5 * w["w"]))] += 1; plays[0.005 < w["w"] < 0.995] += 1
    if games:
        print("%-46s %5d games; our turns a game, 2 to 7: %s = %.3f; theirs %.3f; our chance 0-20-40-60-80-100%%: %s; open %.0f%%" % (
            path.split("/")[-1], games, " ".join("%.3f" % (turns[0, b] / games) for b in range(2, 8)), sum(turns[0, b] for b in range(2, 8)) / games,
            sum(turns[1, b] for b in range(2, 8)) / games, " ".join("%.0f" % (100 * close[k] / max(1, sum(close.values()))) for k in range(5)),
            100 * plays[True] / max(1, sum(plays.values()))))
