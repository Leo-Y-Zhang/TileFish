"""Temporary: what Macondo 1.0's engine does with short searches on one thread, four at once as in a match.
    tmp_macondo_study.py ENGINE DATA LEXICON WORDS PART...
"""
import collections
import json
import multiprocessing as mp
import os
import random
import statistics
import struct
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import macondo_zig_bot as bot  # noqa: E402
import referee  # noqa: E402

ENGINE, DATA, LEX, WORDS = sys.argv[1:5]
EMPTY = bot.EMPTY


def engine(options=()):
    e = bot.Siu(ENGINE)
    for name, value in [("DataPath", DATA), ("Lexicon", LEX), ("Threads", 1), *options]:
        e.send("setoption name %s value %s" % (name, value))
    e.send("position cgp %s AEINRST/ 0/0 0 -lex %s" % (EMPTY, LEX))
    e.send("go sim candidates 10 depth 2 movetime 200 " + bot.SIM)
    for line in e.until("bestmove "):
        if "error" in line:
            raise SystemExit(line)
    return e


def positions(args):
    """Every position of static games on seeds of our own (4100 on): (tiles in the bag, unseen, CGP)."""
    first, games = args
    referee.load_words(WORDS)
    e = engine()
    out = []
    for seed in range(first, first + games):
        g = referee.Game(referee.WORDS, seed)
        while not g.over:
            cgp = g.cgp(show_opp=not g.bag)
            board = bot.squares(cgp.split()[0])
            rack = cgp.split()[1].split("/")[0]
            s = [int(x) for x in cgp.split()[2].split("/")]
            out.append((len(g.bag), 100 - 225 + board.count(".") - len(rack), len(rack), s[0] - s[1], cgp))
            e.send("position cgp %s -lex %s" % (cgp, LEX))
            e.send("go gen")
            g.apply(bot.for_referee(e.until("bestmove ")[-1].split()[1]))
    e.send("quit")
    return out


def timed(job):
    """Runs one `go` a position on an engine with these options: (seconds, lines) each."""
    options, commands = job
    e = engine(options)
    out = []
    for cgp, go in commands:
        e.send("position cgp %s -lex %s" % (cgp, LEX))
        e.send("isready")
        e.until("readyok")
        t = time.monotonic()
        e.send(go)
        lines = e.until("bestmove ")
        out.append((time.monotonic() - t, lines))
    e.send("quit")
    return out


def run(pool, options, commands):
    parts = pool.map(timed, [(options, commands[k::4]) for k in range(4)])
    out = [None] * len(commands)
    for k, part in enumerate(parts):
        out[k::4] = part
    return out


def q(v, p):
    v = sorted(v)
    return v[min(len(v) - 1, int(p * len(v)))]


def sims(pool, P):
    mid = [p for p in P if p[0] >= 7]
    random.Random(1).shuffle(mid)
    mid = mid[:400]
    print("sims: %d positions with 7 or more in the bag" % len(mid))
    for tables in ("false", "auto"):
        for plies, cands in ((2, 10), (5, 10), (5, 100)):
            go = "go sim candidates %d depth %d top 1 movetime 100 %s" % (cands, plies, bot.SIM)
            r = run(pool, [("RackTables", tables)], [(p[4], go) for p in mid])
            n = [int(bot.fields([x for x in lines if x.startswith("info sim status")][0])["rollouts"]) for _, lines in r]
            over = [1000 * t - 100 for t, _ in r]
            print("rack tables %-5s %d plies %3d candidates: play-outs in 0.1 s: mean %.0f, quarter %d, median %d | ms over: median %.1f, 95%% %.1f, worst %.1f"
                  % (tables, plies, cands, statistics.mean(n), q(n, .25), q(n, .5), q(over, .5), q(over, .95), max(over)), flush=True)


def late(pool, P):
    ends = [p for p in P if p[1] <= 7]
    random.Random(3).shuffle(ends)
    ends = ends[:360]
    pegs = [p for p in P if p[1] == 8]
    print("late: %d endgames, %d pre-endgames" % (len(ends), len(pegs)))
    for ms in (100, 300, 1000):
        for size in ((16, 256) if ms == 100 else (16, 64) if ms == 1000 else (16,)):
            for deep in ("id ", ""):
                r = run(pool, [("EndgameHash", size)], [(p[4], "go endgame depth %d winout %smovetime %d" % (bot.plan(p[1], p[2], p[3], 5)[1], deep, ms - 3)) for p in ends])
                none = sum(not any(x.startswith("info endgame depth") for x in lines) for _, lines in r)
                passes = sum(lines[-1] == "bestmove pass" for _, lines in r)
                full, depth, first = 0, [], []
                for (t, lines), p in zip(r, ends):
                    d = [bot.fields(x) for x in lines if x.startswith("info endgame depth")]
                    if d:
                        want = bot.plan(p[1], p[2], p[3], 5)[1]
                        full += int(d[-1]["depth"]) >= want or d[-1]["exact"] == "1"
                        depth.append(int(d[-1]["depth"]))
                        first.append(int(d[0]["time"]))
                over = [1000 * t - ms for t, _ in r]
                print("endgame %4d ms, table %3d MB, %-3s: solved %d of %d, no depth finished %d, passes %d, depth median %s, first depth after median %s ms, 95%% %s | ms over: 95%% %.1f, 99%% %.1f, worst %.1f"
                      % (ms, size, deep or "-", full, len(ends), none, passes, q(depth or [0], .5), q(first or [0], .5), q(first or [0], .95), q(over, .95), q(over, .99), max(over)), flush=True)
        for deep in ("id ", ""):
            r = run(pool, [("EndgameHash", 16)], [(p[4], "go peg depth %d cutoff %smovetime %d" % (bot.plan(p[1], p[2], p[3], 5)[1], deep, ms - 3)) for p in pegs])
            done = partial = 0
            depth = collections.Counter()
            for _, lines in r:
                st = bot.fields([x for x in lines if x.startswith("info peg status")][0])
                steps = [int(x.split()[3]) for x in lines if x.startswith("info peg depth ")]
                done += st["status"] == "done"
                partial += st["status"] != "done" and not steps
                depth[max(steps, default=0) if st["status"] != "done" else "all"] += 1
            over = [1000 * t - ms for t, _ in r]
            print("pre-endgame %4d ms, %-3s: solved %d of %d, no depth finished %d, depths %s | ms over: 95%% %.1f, 99%% %.1f, worst %.1f"
                  % (ms, deep or "-", done, len(pegs), partial, dict(depth), q(over, .95), q(over, .99), max(over)), flush=True)


def looks(job):
    model, commands = job
    lib = sorted(os.listdir(DATA + "/onnxruntime"))[-1]
    e = engine([("OnnxRuntimeLib", DATA + "/onnxruntime/" + lib), ("OnnxThreads", 1), ("Model", model)])
    out = collections.defaultdict(list)
    for i, cgp in enumerate(commands):
        e.send("position cgp %s -lex %s" % (cgp, LEX))
        t = time.monotonic()
        e.send("go gen top 50")
        moves = [x.split()[3] for x in e.until("bestmove ") if x.startswith("info gen move")]
        out["list"].append(time.monotonic() - t)
        for size in (1, 1, 1, 1, 5, 10, 50) if i else (1, 5):
            t = time.monotonic()
            e.send("mleval " + " ".join(moves[:size]))
            e.until("mlevalok")
            if i and len(moves) >= size:
                out[size].append((time.monotonic() - t) / size)
    e.send("quit")
    return dict(out)


def net(pool, P):
    mid = [p[4] for p in P if p[0] >= 2]
    random.Random(2).shuffle(mid)
    for model in ("macondo-tf-csw", "macondo-tf-selfplay"):
        for at_once in (4, 1):
            got = pool.map(looks, [(model, mid[k:k + 6]) for k in range(0, 6 * at_once, 6)])
            for key in got[0]:
                v = [1000 * x for g in got for x in g[key]]
                print("%s, %d engines at once, %s: ms a position: median %.1f, best %.1f, worst %.1f" % (model, at_once, "list of 50" if key == "list" else "batches of %d" % key, q(v, .5), min(v), max(v)), flush=True)


def leaves(first):
    """Static play with Macondo's own leave values against the MAGPIE project's, pairs of games."""
    os.makedirs(DATA + "/strategy/" + LEX, exist_ok=True)
    subprocess.run(["cp", LEX + ".klv2", DATA + "/strategy/" + LEX + "/magpie.klv2"], check=True)
    for name, spec in (("magpie's leaves", "gen leavefile magpie.klv2"), ("no table before the endgame", "gen pegfile none")):
        e = engine()
        e.send("position cgp %s / 0/0 0 -lex %s" % (EMPTY, LEX))
        e.send("autoplayer 1 own gen")
        e.send("autoplayer 2 other " + spec)
        t = time.monotonic()
        e.send("autoplay games 200000 seed %d log pairs threads 4" % first)
        pairs = collections.defaultdict(list)
        for raw in e.proc.stdout:
            line = raw.decode().strip()
            if line.startswith("loggame "):
                f = line.split(",")
                pairs[f[8]].append(int(f[1]) - int(f[2]))
            elif line.startswith("autoplayok") or "error" in line:
                print(line)
                break
        e.send("quit")
        w = [sum(1.0 if d > 0 else .5 if d == 0 else 0. for d in v) / len(v) for v in pairs.values()]
        s = [sum(v) / len(v) for v in pairs.values()]
        n = len(w)
        print("static, own leaves against %s: %d pairs, wins %.2f%% +-%.2f, spread %.2f +-%.2f (%.0f s)" % (
            name, n, 100 * statistics.mean(w), 196 * statistics.pstdev(w) / n ** .5, statistics.mean(s), 1.96 * statistics.pstdev(s) / n ** .5, time.monotonic() - t), flush=True)


def choices(job):
    """What the adapter plays in a mode with `ms` a move, position by position."""
    mode, ms, items = job
    b = bot.Bot(ENGINE, DATA, LEX, 1, mode.split(":"))
    out = []
    for cgp, hist in items:
        b.position, b.history = cgp, hist
        move, info = b.best(ms, time.monotonic())
        out.append((move, info))
    b.siu.send("quit")
    return out


def judge(items):
    """The chance of winning after each of these moves when static players play the game out, in points."""
    e = engine()
    out = []
    for cgp, moves in items:
        if len(moves) < 2:
            out.append({m: 0.0 for m in moves})
            continue
        e.send("position cgp %s -lex %s" % (cgp, LEX))
        e.send("go sim only %s depth 32 iterations %d leaves 0 summaries 0" % (" ".join(moves), PLAYOUTS))
        got = {}
        for line in e.until("bestmove "):
            if line.startswith("info sim move "):
                f = line.split()
                got[f[3]] = float(f[f.index("wp") + 1])
        out.append(got)
    e.send("quit")
    return out


PLAYOUTS = 2000


def game_positions(args):
    """Positions of static games with 2 or more tiles in the bag, every third turn: (bag, CGP, history)."""
    first, games = args
    referee.load_words(WORDS)
    e = engine()
    out = []
    for seed in range(first, first + games):
        g = referee.Game(referee.WORDS, seed)
        k = seed % 3
        while not g.over and len(g.bag) >= 2:
            cgp = g.cgp(show_opp=False)
            if k % 3 == 0:
                out.append((len(g.bag), cgp, g.mover_gcg(LEX) or ""))
            k += 1
            e.send("position cgp %s -lex %s" % (cgp, LEX))
            e.send("go gen")
            g.apply(bot.for_referee(e.until("bestmove ")[-1].split()[1]))
    e.send("quit")
    return out


def modes(pool, args):
    """modes N MS MODE...: which mode picks better moves in the same time, judged by play-outs."""
    n, ms, names = int(args[0]), [int(x) for x in args[1].split(",")], args[2:]
    P = [p for part in pool.map(game_positions, [(4400 + 100 * k, n // 28 + 1) for k in range(4)]) for p in part]
    random.Random(4).shuffle(P)
    P = P[:n]
    print(len(P), "positions", flush=True)
    picks, about = {}, {}
    for t in ms:
        for name in ["static"] + names if t == ms[0] else names:
            start = time.monotonic()
            got = [None] * len(P)
            for k, part in enumerate(pool.map(choices, [(name, t, [(p[1], p[2]) for p in P[k::4]]) for k in range(4)])):
                got[k::4] = part
            picks[name if name == "static" else "%s@%d" % (name, t)] = [m for m, _ in got]
            work = [i.get("playouts", i.get("looks", 0)) for _, i in got]
            used = [i["ms"] for _, i in got]
            print("%-24s %5d ms: %.0f s, play-outs or looks %.0f, ms used median %.1f, 95%% %.1f, worst %.1f" % (
                name, t, time.monotonic() - start, statistics.mean(work), q(used, .5), q(used, .95), max(used)), flush=True)
    start = time.monotonic()
    todo = [(p[1], sorted({v[i] for v in picks.values()})) for i, p in enumerate(P)]
    truth = [None] * len(P)
    for k, part in enumerate(pool.map(judge, [todo[k::4] for k in range(4)])):
        truth[k::4] = part
    print("judged %.1f moves a position in %.0f s" % (statistics.mean(len(m) for _, m in todo), time.monotonic() - start))

    def show(x):
        return "%6.3f +-%.3f" % (statistics.mean(x), 1.96 * statistics.pstdev(x) / max(1, len(x)) ** .5) if x else "-"
    ranges = ((2, 7), (8, 30), (31, 60), (61, 86))
    print("points of winning chance a move over the best static move:   all | " + " | ".join("%d to %d" % r for r in ranges))
    for name, v in picks.items():
        gain = [truth[i].get(m, 0) - truth[i].get(picks["static"][i], 0) for i, m in enumerate(v)]
        print("%-26s %s | %s" % (name, show(gain), " | ".join(show([g for g, p in zip(gain, P) if lo <= p[0] <= hi]) for lo, hi in ranges)), flush=True)
    with open("study.json", "w") as f:  # goes into the log's meta by way of b.info
        json.dump({"positions": [[p[0], p[1]] for p in P], "picks": picks, "truth": truth}, f, separators=(",", ":"))


def main():
    parts = sys.argv[5:]
    if parts[0] == "modes":
        with mp.Pool(4) as pool:
            return modes(pool, parts[1:])
    print(json.dumps({"cpu": open("/proc/cpuinfo").read().split("model name")[1].split("\n")[0], "cpus": os.cpu_count()}))
    with mp.Pool(4) as pool:
        P = [p for part in pool.map(positions, [(4100 + 1000 // 10 * k, 30) for k in range(4)]) for p in part]
        print(len(P), "positions")
        if "sims" in parts:
            sims(pool, P)
        if "late" in parts:
            late(pool, P)
        if "net" in parts:
            net(pool, P)
    if "leaves" in parts:
        leaves(4001)


if __name__ == "__main__":
    main()
