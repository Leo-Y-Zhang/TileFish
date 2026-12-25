"""Two builds of the engine on the ends of the same games, in turn: work done in the time, and memory.   python memspeed.py A B THREADS GAMES"""
import json, re, subprocess, sys


class Engine:
    def __init__(self, path, threads):
        self.p = subprocess.Popen([path, "--lexicon", "ENABLE.txt", "--threads", str(threads), "--quiet"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)

    def ask(self, line):
        self.p.stdin.write(line + "\nui state\n")
        self.p.stdin.flush()
        out = []
        while True:
            l = self.p.stdout.readline()
            if not l: raise SystemExit("the engine ended: " + "".join(out)[-500:])
            if l.startswith("{") and '"state"' in l: return "".join(out), json.loads(l)["state"]
            out.append(l)

    def memory(self):
        return int(re.search(r"VmHWM:\s+(\d+)", open("/proc/%d/status" % self.p.pid).read())[1]) / 1024


threads, games = int(sys.argv[3]), int(sys.argv[4])
E = [Engine(p, threads) for p in sys.argv[1:3]]
few, ends = [[], []], [[], []]
for seed in range(1, games + 1):
    for k in ((0, 1) if seed % 2 else (1, 0)):
        e = E[k]
        e.ask("player static")
        _, st = e.ask("new %d" % seed)
        asked = set()
        while not st["over"]:
            b = st["bag"]
            if b in (2, 3) and "few" not in asked or b == 0 and "end" not in asked:
                asked.add("end" if b == 0 else "few")
                e.ask("player champion")
                said, _ = e.ask("go movetime 1500")
                e.ask("player static")
                i = json.loads(re.search(r"^info (\{.*\})", said, re.M)[1])
                if b: few[k].append(i.get("endgames", 0))
                else: ends[k].append((i["solved"], i["nodes"], i["t"]["search"]))
            _, st = e.ask("auto 1")
for k, name in enumerate("AB"):
    s = [x for x in ends[k]]
    print("%s, %d threads: %d turns with 2 or 3 tiles, %.0f endgames each; %d endgames, %d solved, %.4f s each, %.0f nodes a second; memory at most %.0f MB" % (
        name, threads, len(few[k]), sum(few[k]) / max(1, len(few[k])), len(s), sum(x[0] for x in s), sum(x[2] for x in s) / len(s), sum(x[1] for x in s) / sum(x[2] for x in s), E[k].memory()))
r = [b / a for a, b in zip(few[0], few[1]) if a and b]
print("endgames B/A turn by turn: mean %.3f of %d turns" % (sum(r) / max(1, len(r)), len(r)))
