# SPDX-License-Identifier: GPL-3.0-or-later
"""Reads studies made by tools/nnstudy.cpp and scores ways of adding the net's opinion to the search.

    python3 tools/nnstudy.py study-*.jsonl [--boot 2000] [--json summary.json]
    python3 tools/nnstudy.py looks.jsonl --truth experiments/nnstudy-quick-dev.jsonl.gz

The second form takes only the net's first looks from the study (`play 2` will do) and everything
else from positions judged before, so that a new net is measured in a minute (tools/nnstudy.cpp:
finalists 30 margin 1 sim 0.3 deals 2 play 2 root 16, the same SEED and positions).

For every finalist of every position a study holds the simulation's value, the net's estimate
less the win model's on the same deals, and the chance of winning when static players play the
position out to the end.  A rule (weight, tau, deals) ranks the finalists as Simulator::look
does,

    value + weight * trust * gap,   trust = tau^2 / (tau^2 + error^2)   (1 when tau is 0)

where gap is how much better the net finds a move than the win model does, less the same for
the first finalist.  Its gain is the played-out chance of its choice less that of the search's
own, in percentage points of winning chance a move; the choice never sees the play-outs that
score it, so luck does not favour any rule.  Intervals are 95%, from a bootstrap over positions.
"""
import argparse
import gzip
import json
import sys

import numpy as np

WEIGHTS, TAUS, DEALS = (0.25, 0.5, 0.75, 1.0), (0.0, 0.01, 0.02, 0.03, 0.05), (8, 16, 32, 64, 128)
BAGS = ((8, 20), (21, 50), (51, 86))
EQUITY = (0.0, 0.0005, 0.001, 0.002, 0.004)  # winning chance that a point of static equity adds to the net's first look
SEED = 1


def load(paths):
    """The positions with at least two finalists, by number, and how many there were in all."""
    seen, out = set(), []
    for path in paths:
        with (gzip.open if path.endswith(".gz") else open)(path, "rt", encoding="utf-8") as f:
            for line in f:
                p = json.loads(line)
                if p["i"] in seen:
                    raise SystemExit(f"nnstudy: position {p['i']} is there twice ({path})")
                seen.add(p["i"])
                if "t" in p:
                    out.append(p)
    return sorted(out, key=lambda p: p["i"]), len(seen)


def gaps(p, deals):
    """(mean, standard error) of each finalist's net-less-win-model difference less the first one's."""
    d = np.asarray(p["d"], float)[:, :deals]
    x = d - d[0]
    return x.mean(1), np.sqrt(np.maximum(1e-12, x.var(1)) / max(1, d.shape[1] - 1))


def choose(p, weight, tau, deals):
    """The finalist a rule picks (the first of equals)."""
    gap, err = gaps(p, deals)
    trust = tau * tau / (tau * tau + err * err) if tau > 0 else 1.0
    return int(np.argmax(np.asarray(p["post"]) + weight * trust * gap))


def interval(x, boot, rng):
    """(mean, low, high) over positions."""
    x = np.asarray(x, float)
    means = np.concatenate([x[rng.integers(0, len(x), (200, len(x)))].mean(1) for _ in range(max(1, boot // 200))])
    return float(x.mean()), *(float(v) for v in np.percentile(means, [2.5, 97.5]))


def fit(positions, boot, rng):
    """Least squares of the played-out difference on the simulation's and the net's: the two weights, with intervals."""
    parts = []
    for p in positions:
        gap, _ = gaps(p, len(p["d"][0]))
        x = np.stack([np.asarray(p["post"][1:]) - p["post"][0], gap[1:]], 1)
        w = 1 / (np.asarray(p["tse"][1:]) ** 2 + 1e-4)
        parts.append((x.T * w @ x, x.T * w @ np.asarray(p["t"][1:])))
    a, b = np.array([q[0] for q in parts]), np.array([q[1] for q in parts])
    solve = lambda pick: np.linalg.solve(a[pick].sum(0), b[pick].sum(0))  # noqa: E731
    draws = np.array([solve(rng.integers(0, len(parts), len(parts))) for _ in range(boot)])
    lo, hi = np.percentile(draws, [2.5, 97.5], axis=0)
    return [{"weight": round(float(v), 3), "ci95": [round(float(x), 3), round(float(y), 3)]}
            for v, x, y in zip(solve(slice(None)), lo, hi)]


def spread_of_gaps(positions):
    """(mean gap, how far apart true gaps are, the scatter of one deal's gap), the noise of the mean taken off."""
    g, e, one = [], [], []
    for p in positions:
        gap, err = gaps(p, len(p["d"][0]))
        g += list(gap[1:])
        e += list(err[1:] ** 2)
        one += list(err[1:] ** 2 * (len(p["d"][0]) - 1))
    return float(np.mean(g)), float(np.sqrt(max(0.0, np.var(g) - np.mean(e)))), float(np.sqrt(np.mean(one)))


def summary(positions, total, boot):
    rng = np.random.default_rng(SEED)
    most = len(positions[0]["d"][0])
    mean, tau, one = spread_of_gaps(positions)
    s = {"positions": total, "with a choice": len(positions), "deals": most,
         "finalists": round(float(np.mean([len(p["post"]) for p in positions])), 2),
         "ms a pass": round(float(np.median([p["ms"] for p in positions])), 2),
         "mean gap": round(mean, 5), "true spread of gaps": round(tau, 5), "scatter of one deal": round(one, 4),
         "best weights": dict(zip(("simulation", "net"), fit(positions, boot, rng))), "rules": []}
    for deals in [d for d in DEALS if d <= most]:
        for tau in TAUS:
            for weight in WEIGHTS:
                pick = [choose(p, weight, tau, deals) for p in positions]
                gain, lo, hi = interval([100 * p["t"][c] for p, c in zip(positions, pick)], boot, rng)
                s["rules"].append({"deals": deals, "tau": tau, "weight": weight, "changed": sum(c > 0 for c in pick),
                                   "gain": round(gain, 3), "ci95": [round(lo, 3), round(hi, 3)]})
    s["by bag, weight 0.5, tau 0.02"] = []
    for lo_bag, hi_bag in BAGS:
        part = [p for p in positions if lo_bag <= p["bag"] <= hi_bag]
        if len(part) > 1:
            pick = [choose(p, 0.5, 0.02, most) for p in part]
            gain, lo, hi = interval([100 * p["t"][c] for p, c in zip(part, pick)], boot, rng)
            s["by bag, weight 0.5, tau 0.02"].append({"bag": [lo_bag, hi_bag], "positions": len(part), "changed": sum(c > 0 for c in pick),
                                                      "gain": round(gain, 3), "ci95": [round(lo, 3), round(hi, 3)]})
    return s


def judged(looks, truth):
    """Positions judged before, with the net's first looks and the players' choices in `looks` at the same moves (or
    the choices that were made when the positions were judged, if `looks` has none)."""
    seen, out = {p["i"]: p for p in looks if "a" in p}, []
    for p in truth:
        if p["i"] in seen:
            at = {m: k for k, m in enumerate(seen[p["i"]]["m"])}
            missing = [m for m in p["m"] if m not in at]
            if missing:
                raise SystemExit(f"nnstudy: position {p['i']} is not the one judged before (no {missing[0]})")
            s, here = seen[p["i"]], {m: k for k, m in enumerate(p["m"])}
            picks = {name: here.get(s["m"][c], -1) if c >= 0 else -1 for name, c in s.get("q", {}).items()}
            out.append({**p, **{k: [s[k][at[m]] for m in p["m"]] for k in ("a", "as") if k in s}, "q": picks or p.get("q", {})})
    return out


def quick(positions, boot):
    """What choosing in an instant gains over the best static move (studies made with `quick` or `tries`).  `less`: a
    choice's gain less that of the first one of the study, on the same positions, so that luck in common cancels."""
    rng, rows = np.random.default_rng(SEED), []
    positions = [p for p in positions if "q" in p and "a" in p]
    first = None

    def row(name, pick, compare=False):
        nonlocal first
        gain = {p["i"]: 100 * (p["t"][c] - p["t"][int(np.argmax(p["st"]))]) for p, c in zip(positions, pick) if c >= 0}
        if gain:
            mean, lo, hi = interval(list(gain.values()), boot, rng)
            rows.append({"choice": name, "positions": len(gain), "gain": round(mean, 3), "ci95": [round(lo, 3), round(hi, 3)]})
            if compare and first is None:
                first = gain
            elif compare and len(gain.keys() & first.keys()) > 1:
                mean, lo, hi = interval([gain[i] - first[i] for i in sorted(gain.keys() & first.keys())], boot, rng)
                rows[-1]["less"] = {"gain": round(mean, 3), "ci95": [round(lo, 3), round(hi, 3)]}
    if positions:
        for t in dict.fromkeys(name for p in positions for name in p["q"]):
            row(f"search {t} s" if t.replace(".", "", 1).isdigit() else t, [p["q"].get(t, -1) for p in positions], True)
        if all("post" in p for p in positions):
            row("the study's search", [0] * len(positions))
        for b in EQUITY:
            row(f"net, first look + {b} x equity", [int(np.argmax(np.asarray(p["a"]) + b * np.asarray(p["st"]))) for p in positions])
        if all("as" in p for p in positions):
            row("net, first look at the spread", [int(np.argmax(p["as"])) for p in positions])
    return rows


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    a.add_argument("studies", nargs="+")
    a.add_argument("--boot", type=int, default=2000)
    a.add_argument("--json", help="write the whole summary here too")
    a.add_argument("--truth", nargs="+", help="positions judged before: score only the first looks of the net")
    args = a.parse_args(argv)
    positions, total = load(args.studies)
    if len(positions) < 2:
        raise SystemExit("nnstudy: too few positions with a choice")
    if args.truth:
        positions = judged(positions, load(args.truth)[0])
        s = {"positions": len(positions)}
    else:
        s = summary([p for p in positions if "d" in p], total, args.boot)  # without: a play-out ended its game
    s["quick"] = quick(positions, args.boot)
    if args.json:
        with open(args.json, "w", encoding="utf-8", newline="\n") as f:
            json.dump(s, f, indent=1)
            f.write("\n")
    for k, v in s.items():
        if k not in ("rules", "quick"):
            print(f"{k}: {json.dumps(v)}")
    if s.get("rules"):
        print(f"{'deals':>5} {'tau':>5} {'weight':>6} {'changed':>7} {'gain':>7}  95% interval (points of winning chance a move)")
    for r in s.get("rules", []):
        print(f"{r['deals']:5} {r['tau']:5} {r['weight']:6} {r['changed']:7} {r['gain']:7.3f}  {r['ci95'][0]:.3f} to {r['ci95'][1]:.3f}")
    if s["quick"]:
        print("choice, against the best static move (points of winning chance a move)")
    for r in s["quick"]:
        less = f"   less the first: {r['less']['gain']:.3f}  {r['less']['ci95'][0]:.3f} to {r['less']['ci95'][1]:.3f}" if "less" in r else ""
        print(f"{r['choice']:36} {r['positions']:5} {r['gain']:7.3f}  {r['ci95'][0]:.3f} to {r['ci95'][1]:.3f}{less}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
