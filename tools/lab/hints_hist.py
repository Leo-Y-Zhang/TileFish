"""Lab: positions of real games, with the opponent's last move known.  The champion's move there (4 s, 4 threads), a hint, and what reviews of
the two engines say of the champion's move.   hints_hist.py LEXICON SECS SEED ENGINE...  -> out/hist-JOB.jsonl"""
import json, os, subprocess, sys, time

lex, secs, seed, exes = sys.argv[1], float(sys.argv[2]), int(sys.argv[3]), sys.argv[4:]
job, jobs = int(os.environ.get("JOB", "0")), int(os.environ.get("JOBS", "1"))


class Engine:
    def __init__(self, exe):
        self.name = exe[5:]
        self.p = subprocess.Popen([exe, "--lexicon", lex, "--threads", "4"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)

    def ask(self, text):
        self.p.stdin.write(text + "\n")
        self.p.stdin.flush()
        while True:
            line = self.p.stdout.readline()
            if not line:
                raise RuntimeError("engine gone at " + text)
            k = line.find("{")
            if k >= 0:
                return json.loads(line[k:])


engines = [Engine(e) for e in exes]
begin = time.time()
out = open("out/hist-%d.jsonl" % job, "w", encoding="utf-8")
n = 0
for k in range(job, 100000, jobs):
    if time.time() - begin > secs:
        break
    want = 2 + k // jobs % 6
    for e in engines:
        st = e.ask("ui new first %d" % (seed + k))["state"]
        while not st["over"] and st["bag"] > want:
            e.ask("ui seat %d" % (1 - st["turn"]))
            st = e.ask("ui bot static")["state"]
        moves = len(st["history"])
    if st["over"] or not 2 <= st["bag"] <= 7:
        continue
    x = {"seed": seed + k, "bag": st["bag"], "answers": {}}
    for e in engines:
        e.ask("ui seat %d" % st["turn"])
    a = engines[0]
    x["L"] = a.ask("go 4 json")["best"]
    x["again"] = a.ask("go 4 json")["best"]
    for e in engines:
        r = x["answers"][e.name] = {}
        r["h4long"] = e.ask("ui hint 4")["hint"]["best"]
        r["h4"] = e.ask("ui hint 0.75")["hint"]["best"]
        e.ask("ui force " + x["L"])
        for q, t in (("r5", 0.5), ("r5b", 0.5), ("r3s", 1.5)):
            v = e.ask("ui review %d %s" % (moves, t))
            r[q] = [v["winLoss"], v["best"], v["bestWin"], v["playedWin"]] if v["ok"] else None
    out.write(json.dumps(x) + "\n")
    out.flush()
    n += 1
print(n, "positions")
for e in engines:
    R = [json.loads(x) for x in open("out/hist-%d.jsonl" % job, encoding="utf-8")]
    for q in ("r5", "r5b", "r3s"):
        v = [x["answers"][e.name][q][0] for x in R if x["answers"][e.name][q]]
        print("%-10s %-4s the champion's move loses 3%%+ in %.1f%%, 6%%+ in %.1f%%, mean %.2f%% (%d)" % (
            e.name, q, 100 * sum(a >= 0.03 for a in v) / len(v), 100 * sum(a >= 0.06 for a in v) / len(v), 100 * sum(v) / len(v), len(v)))
    print("%-10s hint 4 s differs from the champion's in %.1f%% (asked twice: %.1f%%)" % (
        e.name, 100 * sum(x["answers"][e.name]["h4long"] != x["L"] for x in R) / len(R), 100 * sum(x["again"] != x["L"] for x in R) / len(R)))
for e in engines:
    e.p.kill()
