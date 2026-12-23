#!/usr/bin/env python3
"""Long self-play at a few milliseconds a move, every move checked by the referee's own rules.

    python3 tools/longrun.py ENGINE LEXICON.txt [--seconds 1200] [--workers 4] [--seed 1] [--out out/longrun]

The rules checked against are those of tools/referee.py (a separate, simple implementation:
its own board, word list, scoring and end of the game), not the generator that made the move.
Each worker keeps one engine process for all its games.  A game draws its settings: the
player, the time a move, whether the engine is told the history, and how often a random legal
play is made instead of the engine's (which gives boards no good player would reach).
Checked on every move:
  * the engine answers, in time, and its process lives
  * the move is legal and the engine, told to make it, has the same scores as the referee
  * on every fourth move, each play the engine lists (`gen`) is legal and has the right score
Whatever breaks is written to OUT/broken-*.txt with the commands that led to it, and the exit
code is then 1.  Moves later than three times their limit and 0.2 s are counted; only one
more than 10 s late is a failure, because a shared machine can stop for a moment.
"""
import argparse
import json
import multiprocessing
import os
import platform
import random
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import referee  # noqa: E402

CGP = re.compile(r"^\S+(?:/\S+){14} \S*/\S* (-?\d+)/(-?\d+)")
PLAY = re.compile(r"^\s*\d+\. (.+?)\s+score\s+(-?\d+)\s+leave ")
PLAYERS = ["champion", "champion", "champion:deep=0", "champion:halve=0", "sim", "sim:plies=4,cands=8", "sim:inf=0", "static+", "static"]
COUNTS = ("games", "moves", "listed", "illegal", "wrong_scores", "crashes", "hangs", "slow", "late")


class Logged(referee.Engine):
    """An engine that remembers what it was sent."""
    sent = ()

    def start(self):
        self.sent = []
        super().start()

    def send(self, line):
        self.sent.append(line)
        del self.sent[:-400]
        super().send(line)

    def lines(self, *commands):
        """The commands' whole output."""
        for c in commands:
            self.send(c)
        self.send("isready")

        def read():
            out = []
            while True:
                line = self.readline()
                if line == "readyok":
                    return out
                out.append(line)
        return self.deadline(120, read)


def worker(job):
    engine_path, lexicon, seconds, seed, k, out = job
    if not referee.WORDS:
        referee.load_words(lexicon)
    rnd = random.Random(seed * 1000 + k)
    n = dict.fromkeys(COUNTS, 0)
    n["slowest"] = 0.0
    stderr = os.path.join(out, "stderr-%d.txt" % k)
    command = "%s --quiet --threads %d --lexicon %s 2>>%s" % (engine_path, 1 + k % 2, lexicon, stderr)
    engine = Logged("proto:" + command, "tilefish")
    name = os.path.splitext(os.path.basename(lexicon))[0]
    until = time.time() + seconds

    def broken(kind, text):
        n[kind] += 1
        path = os.path.join(out, "broken-%d-%d.txt" % (k, sum(n[c] for c in COUNTS[3:])))
        if n[kind] <= 20:
            with open(path, "w") as f:
                f.write("# %s: %s\n" % (kind, text) + "\n".join(engine.sent) + "\n")
            print("BROKEN %s: %s  (%s)" % (kind, text[:300], path), flush=True)

    while time.time() < until:
        g = referee.Game(referee.WORDS, rnd.randrange(1 << 40))
        player, ms = rnd.choice(PLAYERS), rnd.choice((1, 2, 5, 10, 25))
        with_history, wild = rnd.random() < 0.4, rnd.choice((0, 0, 0.1, 0.5, 1))
        try:
            engine.lines("new %d" % rnd.randrange(1 << 30), "player " + player)
        except (EOFError, OSError):
            broken("crashes", "new game")
            engine.kill()
            engine.start()
            continue
        turns = 0
        while not g.over and turns < 200 and time.time() < until + 60:
            turns += 1
            cgp = g.cgp(show_opp=not g.bag)
            had_bag = bool(g.bag)
            history = g.mover_gcg(name) if with_history else None
            t0 = time.time()
            try:
                text = engine.best(cgp, ms, history)
                spent = time.time() - t0
                listed = [PLAY.match(x) for x in engine.lines("gen 100000")] if turns % 4 == 1 or rnd.random() < wild else []
            except (EOFError, OSError) as ex:
                broken("hangs" if time.time() - t0 > 60 else "crashes", "%r at %s" % (ex, cgp))
                engine.kill()
                engine.start()
                break
            n["moves"] += 1
            n["slowest"] = max(n["slowest"], round(spent, 3))
            n["slow"] += spent > 3 * ms / 1000.0 + 0.2
            if spent > 10:
                broken("late", "%.1f s for %d ms at %s" % (spent, ms, cgp))
            plays = [(m.group(1), int(m.group(2))) for m in listed if m]
            for play, score in plays:
                try:
                    right = g.check_and_score(g.parse(play), g.racks[g.turn])[0]
                    n["listed"] += 1
                    if right != score and not play.startswith(("exch", "pass")):
                        broken("wrong_scores", "%s listed with %d, right %d, at %s" % (play, score, right, cgp))
                except (referee.IllegalMove, ValueError, IndexError) as ex:
                    broken("illegal", "listed %s: %s at %s" % (play, ex, cgp))
            if plays and rnd.random() < wild:
                try:
                    g.check_and_score(g.parse(text), g.racks[g.turn])
                except (referee.IllegalMove, ValueError, IndexError) as ex:
                    broken("illegal", "%s: %s at %s" % (text, ex, cgp))
                text = rnd.choice(plays)[0]
            _, err = g.apply(text)
            if err:
                broken("illegal", "%s at %s" % (err, cgp))
                continue
            try:
                answer = engine.lines("move " + text, "showcgp")
            except (EOFError, OSError) as ex:
                broken("crashes", "%r after %s at %s" % (ex, text, cgp))
                engine.kill()
                engine.start()
                break
            scores = [m for m in map(CGP.match, answer) if m]
            # After six scoreless turns the racks count, and the engine does not know the other one.
            if not (g.over and had_bag):
                right = [g.scores[g.turn], g.scores[1 - g.turn]]
                if g.over and g.moves[-1][4] > 0:
                    # Played out: the referee gives that player twice the other rack's points, as tournaments
                    # do; the engine takes them from one and gives them to the other.  The margin is the same.
                    right = [s - g.moves[-1][4] // 2 for s in right]
                if not scores or list(map(int, scores[-1].groups())) != right:
                    broken("wrong_scores", "%s after %s: the referee has %s, the engine %s at %s" % (
                        "game over" if g.over else "scores", text, right, answer[-1:], cgp))
        n["games"] += 1
    engine.close()
    return n


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("engine")
    ap.add_argument("lexicon")
    ap.add_argument("--seconds", type=float, default=1200)
    ap.add_argument("--workers", type=int, default=os.cpu_count() or 2)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--out", default="out/longrun")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    jobs = [(os.path.abspath(a.engine), os.path.abspath(a.lexicon), a.seconds, a.seed, k, os.path.abspath(a.out)) for k in range(a.workers)]
    with multiprocessing.Pool(a.workers) as pool:
        results = pool.map(worker, jobs, chunksize=1)
    total = {c: sum(r[c] for r in results) for c in COUNTS}
    total["slowest"] = max(r["slowest"] for r in results)
    total["system"] = "%s %s" % (platform.system(), platform.machine())
    print("LONGRUN " + json.dumps(total))
    with open(os.path.join(a.out, "total.json"), "w") as f:
        json.dump(total, f)
    if not total["moves"]:
        sys.exit("no move was made")
    sys.exit(1 if any(total[c] for c in ("illegal", "wrong_scores", "crashes", "hangs", "late")) else 0)


if __name__ == "__main__":
    main()
