"""Lab: how long do several builds take for a move in given positions, asked as the referee asks?
   python latelab.py LEXICON POSITIONS.tsv ROUNDS "MS MS..." NAME=ENGINE...
Four positions at a time, each engine with one thread; every position is asked of all builds before the next one."""
import collections, subprocess, sys, threading, time
lex, path, rounds, limits = sys.argv[1], sys.argv[2], int(sys.argv[3]), [int(x) for x in sys.argv[4].split()]
builds = [a.split("=") for a in sys.argv[5:]]
places = [l.rstrip("\n").split("\t")[1] for l in open(path)]
took, lock = collections.defaultdict(list), threading.Lock()


class Engine:
    def __init__(self, exe):
        self.p = subprocess.Popen([exe, "--lexicon", lex, "--threads", "1", "--quiet"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)
        self.ask("isready", "readyok")
        self.send("player champion")

    def send(self, s):
        self.p.stdin.write(s + "\n")
        self.p.stdin.flush()

    def ask(self, s, end):
        self.send(s)
        while True:
            l = self.p.stdout.readline()
            if not l:
                raise EOFError("the engine has stopped at: " + s)
            if l.startswith(end):
                return l.strip()


def kind(cgp):
    board, racks = cgp.split()[:2]
    own = racks.split("/")[0].count("?")
    return own, 2 - own - sum(c.islower() for c in board), "bag 1" if racks.endswith("/") else "bag 0"


def work(k):
    es = [(n, Engine(x)) for n, x in builds]
    for r in range(rounds):
        for i in range(k, len(places), 4):
            for ms in limits:
                for n, e in es:
                    e.send("position cgp " + places[i])
                    t = time.monotonic()
                    e.ask("go movetime %d" % ms, "bestmove")
                    with lock:
                        took[n, ms].append((time.monotonic() - t, i))


ts = [threading.Thread(target=work, args=(k,)) for k in range(4)]
[t.start() for t in ts]
[t.join() for t in ts]
assert all(len(v) == rounds * len(places) for v in took.values()) and len(took) == len(builds) * len(limits)
for ms in limits:
    late = 1.2 * ms / 1000 + 0.02
    for n, _ in builds:
        v = sorted(took[n, ms])
        L = [x for x in v if x[0] > late]
        by = collections.Counter("own %d, unseen %d, %s" % kind(places[i]) for _, i in L)
        print("LATE %-7s %4d ms: %3d of %d moves over %.3f s; half %.3f, 95%% %.3f, longest %.3f s%s" % (
            n, ms, len(L), len(v), late, v[len(v) // 2][0], v[int(.95 * len(v))][0], v[-1][0], "  " + "; ".join("%d x %s" % (c, b) for b, c in by.most_common()) if by else ""))
