"""Lab: what the commands say with 2 to 7 tiles in the bag, in no time, after a stop, with many threads.   rev88_cli.py ENGINE table | siu TIMES"""
import json, queue, random, subprocess, sys, threading, time

BIN = sys.argv[1]
ROWS = ["15", "3Q7U3", "3U2TAURINE2", "1CHANSONS2W3", "2AI6JO3", "DIRL1PO3IN3", "E1D2EF3V4", "F1I2p1TRAIK3", "O1L2T4E4", "ABy1PIT2BRIG2",
        "ME1MOZELLE5", "1GRADE1O1NOH3", "WE3R1V7", "AT5E7", "G14"]


def cgp(bag, rack="ENOSTXY", other="", scores="356/378", zeros=0):
    rows = list(ROWS)
    for at, less in ((14, "15"), (13, "1T5E7"), (13, "7E7"), (13, "15"), (12, "1E3R1V7")):
        if bag <= 2:
            break
        rows[at] = less
        bag -= 1
    return "%s %s/%s %s %d" % ("/".join(rows), rack, other, scores, zeros)


def run(*commands, threads=1, seconds=120):
    t = time.time()
    r = subprocess.run([BIN, "--quiet", "--threads", str(threads), "--lexicon", "ENABLE.txt"], input="\n".join(commands + ("quit",)), text=True,
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=seconds)
    if r.returncode:
        print("EXIT %d: %s\n%s" % (r.returncode, commands, r.stderr[-1500:]))
    return r.stdout, time.time() - t


def tail_of(out, n=1500):
    return "\n".join(x for x in out[-n:].split("\n") if " | " not in x and "+--" not in x)


def table():
    for bag in range(2, 8):
        for spec in ("0.001", "0.95", "1"):
            out, took = run("cgp " + cgp(bag), "go " + spec)
            print("== bag %d go %s (%.2fs)\n%s" % (bag, spec, took, tail_of(out)))
    for bag in range(2, 8):
        for spec in ("0.001 json", "1 json"):
            out, took = run("cgp " + cgp(bag), "go " + spec)
            a = json.loads([x for x in out.split("\n") if x.startswith("{")][0], parse_constant=lambda x: print("NOT JSON:", x))
            print("json bag %d %s: %s exact %s best %s, %d moves, first %s" % (bag, spec, a["method"], a["exact"], a["best"], len(a["moves"]), a["moves"][0]))
    for bag in (2, 4, 6):
        out, took = run("cgp " + cgp(bag), "go 1", threads=256)
        print("== bag %d, 256 threads (%.2fs)\n%s" % (bag, took, tail_of(out, 900)))
        out, took = run("cgp " + cgp(bag, zeros=5), "go 1")
        print("== bag %d, five scoreless turns before (%.2fs)\n%s" % (bag, took, tail_of(out, 900)))
        out, took = run("cgp " + cgp(bag), "go 1 include pass")
        print("== bag %d, include pass (%.2fs)\n%s" % (bag, took, tail_of(out)))
        out, took = run("cgp " + cgp(bag), "go movetime 1000", "go movetime 1")
        print("== bag %d, protocol (%.2fs)\n%s" % (bag, took, tail_of(out)))
    out, took = run("cgp " + cgp(2), "player champion:time=1000000000,wide=5000,pre=0,seed=3", "go", seconds=300)
    print("== bag 2, a time of 1e9 (%.2fs)\n%s" % (took, tail_of(out, 900)))


class Siu:
    def __init__(self):
        self.p = subprocess.Popen([BIN, "siu"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, bufsize=1)
        self.q = queue.Queue()
        threading.Thread(target=self.reader, daemon=True).start()

    def reader(self):
        for x in self.p.stdout:
            self.q.put((x.rstrip(), time.time()))
        self.q.put((None, time.time()))

    def send(self, x):
        self.p.stdin.write(x + "\n")
        self.p.stdin.flush()

    def until(self, start, seconds=60):
        got = []
        while True:
            x, self.at = self.q.get(timeout=seconds)
            if x is None:
                print("ENDED", self.p.wait(), self.p.stderr.read()[-1500:])
                return got
            got.append(x)
            if x.startswith(start):
                return got


def siu(times):
    random.seed(5)
    s = Siu()
    s.send("siu")
    s.until("siuok")
    first = {}
    slow, zero = [], 0
    for k in range(times):
        bag, threads = random.randint(2, 7), random.choice([1, 2, 4, 4, 16])
        s.send("setoption name Threads value %d" % threads)
        s.send("position cgp " + cgp(bag, zeros=random.choice([0, 0, 4, 5])))
        s.send("isready")
        s.until("readyok")
        limit = random.choice([1, 5, 50, 1000, 3100, 20000])
        t = time.time()
        s.send("go auto movetime %d" % limit)
        wait = random.choice([0, 0, 0.002, 0.02, 0.2, 0.9, 1.2])
        time.sleep(wait)
        s.send("stop")
        t1 = time.time()
        said = s.until("bestmove")
        late = s.at - min(t1, t + limit / 1000)
        if late > 0.1:
            slow.append((round(late, 3), "bag %d threads %d limit %d stop after %g" % (bag, threads, limit, wait)))
        status = [x for x in said if x.startswith("info sim status")]
        if status and " iters 0 " in status[0]:
            zero += 1
            first.setdefault("no iterations", said[:6] + said[-1:])
        first.setdefault((bag, "peg" if any(x.startswith("info peg") for x in said) else "sim"), said[:5] + said[-1:])
    for k, v in first.items():
        print("--", k)
        print("\n".join(v))
    print("%d searches stopped, %d of them without an iteration; answers more than 0.1 s late: %s" % (times, zero, sorted(slow)[-20:]))
    s.send("quit")
    print("exit", s.p.wait(20))


if __name__ == "__main__":
    siu(int(sys.argv[3])) if sys.argv[2] == "siu" else table()
