"""Lab: with a fixed amount of work and a seed, two engines give the same hints, reviews and moves with 8 tiles or more in the bag and with none,
and the same moves to play with 2 to 7.   hints_same.py OLD NEW"""
import json, subprocess, sys


class Engine:
    def __init__(self, exe):
        self.p = subprocess.Popen([exe, "--lexicon", "ENABLE.txt", "--threads", "1"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)

    def say(self, text):
        self.p.stdin.write(text + "\n")
        self.p.stdin.flush()

    def ask(self, text):
        self.say(text)
        while True:
            line = self.p.stdout.readline()
            if not line:
                raise RuntimeError("engine gone at " + text)
            k = line.find("{")
            if k >= 0:
                r = json.loads(line[k:])
                r.pop("seconds", None)
                if "hint" in r:
                    r["hint"].pop("seconds", None)
                return r


def walk(e, seed, count, answers):
    e.say("player champion:iters=200,time=1000,inf=0,seed=%d" % seed)
    st = e.ask("ui new first %d" % seed)["state"]
    n = 0
    while not st["over"]:
        turn, bag = st["turn"], st["bag"]
        e.ask("ui seat %d" % turn)
        phase = "none" if bag == 0 else "one" if bag == 1 else "2 to 7" if bag <= 7 else "8 and more"
        here = []
        if bag > 1:
            here += [("hint", e.ask("ui hint 1000")), ("go", e.ask("go json"))]
        elif bag == 0:
            here += [("hint", e.ask("ui hint 0 nodes=30000"))]
        for kind, r in here:
            answers.append((kind, phase, r))
        e.ask("ui seat %d" % (1 - turn))
        st = e.ask("ui bot static")["state"]
        if bag > 1:
            answers.append(("review", phase, e.ask("ui review %d 1000" % n)))
        n += 1


count = {}
for seed in range(1, 9):
    both = []
    for exe in sys.argv[1:3]:
        e, a = Engine(exe), []
        walk(e, seed, count, a)
        e.p.kill()
        both.append(a)
    assert len(both[0]) == len(both[1])
    for a, b in zip(*both):
        same = "every number" if a == b else "the move, other numbers" if a[0] == "go" and a[2]["best"] == b[2]["best"] else "NO"
        count[a[:2] + (same,)] = count.get(a[:2] + (same,), 0) + 1
for k in sorted(count):
    print("%-7s bag %-11s same: %-24s %d" % (k + (count[k],)))
