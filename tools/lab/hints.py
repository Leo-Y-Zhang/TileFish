"""Lab: asks engines for hints, moves and reviews at positions.tsv and has every move named valued by the judge (late value).
   hints.py LEXICON SECS ENGINE...    -> out/hints-JOB.jsonl"""
import json, os, random, subprocess, sys, threading, time

lex, secs, engines = sys.argv[1], float(sys.argv[2]), sys.argv[3:]
job = os.environ.get("JOB", "0")
SETS = os.environ.get("SETS", "")   # names of the questions to ask; empty: all


class Engine:
    def __init__(self, exe, threads):
        self.name = exe[5:]
        self.p = subprocess.Popen([exe, "--lexicon", lex, "--threads", str(threads)], stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, text=True, bufsize=1)

    def ask(self, text):
        begin = time.time()
        self.p.stdin.write(text + "\n")
        self.p.stdin.flush()
        while True:
            line = self.p.stdout.readline()
            if not line:
                raise RuntimeError("engine gone at " + text)
            k = line.find("{")
            if k >= 0:
                r = json.loads(line[k:])
                r["ms"] = round(1000 * (time.time() - begin))
                return r


def rows(ms):
    return [[m["move"], m["win"], m["value"], m["iterations"], m["static"], m["pruned"]] for m in ms[:6]]


def brief(q, r):
    if q.startswith("go"):
        out = {"best": r["best"], "method": r["method"], "rows": rows(r["moves"]), "ms": r["ms"]}
        if "include" in r:
            out["include"] = [[m["move"], m["win"], m["value"], m["iterations"], m.get("gapMargin")] for m in r["include"]]
        return out
    if "hint" in q:
        h = r["hint"]
        return {"best": h["best"], "method": h["method"], "rows": rows(h["moves"]), "ms": r["ms"]}
    keys = ("best", "played", "same", "winLoss", "winMargin", "valueLoss", "bestWin", "playedWin", "method", "alts", "ms")
    return {k: r.get(k) for k in keys}


# name, threads, question; @L: the champion's move with the most time, @H: the play of highest static equity, @R: some other one
ASK = [("c4s", 4, "go 1 json"), ("h4s", 4, "ui hint 1"), ("c4", 4, "go 0.75 json"), ("c4b", 4, "go 0.75 json"), ("h4", 4, "ui hint 0.75"), ("h4long", 4, "ui hint 4"),
       ("i2", 4, "go 2 json include @H"),
       ("rL5", 4, "ui judge 0 @L 0.5"), ("rH5", 4, "ui judge 0 @H 0.5"), ("rR5", 4, "ui judge 0 @R 0.5"), ("rL3", 4, "ui judge 0 @L 0.3"),
       ("rH3", 4, "ui judge 0 @H 0.3"), ("rT5", 4, "ui judge 0 @T 0.5"), ("pL", 4, "ui judge 0 @L 3"), ("pH", 4, "ui judge 0 @H 3"),
       ("c1", 1, "go 1.5 json"), ("c1b", 1, "go 1.5 json"), ("h1", 1, "ui hint 1.5"), ("rL1", 1, "ui judge 0 @L 1"), ("rH1", 1, "ui judge 0 @H 1"),
       ("rL6s", 1, "ui judge 0 @L 0.6"), ("rH6s", 1, "ui judge 0 @H 0.6"), ("rL3s", 1, "ui judge 0 @L 0.3"), ("rH3s", 1, "ui judge 0 @H 0.3"),
       ("rL15s", 1, "ui judge 0 @L 0.15"), ("rH15s", 1, "ui judge 0 @H 0.15")]
if SETS:
    ASK = [a for a in ASK if a[0] in SETS.split(",")]


def ask_all(eng, threads, x):
    out = x["answers"].setdefault(eng.name, {})
    eng.ask("ui cgp " + x["cgp"])
    forced = False
    for name, th, q in ASK:
        if th != threads:
            continue
        for k, m in x["played"].items():
            q = q.replace("@" + k, m)
        if "@T" in q:  # what its own hint named
            q = q.replace("@T", out["h4s"]["best"])
        if q.startswith("ui judge") and not forced:
            eng.ask("ui force " + x["played"]["H"])
            forced = True
        r = eng.ask(q)
        out[name] = {"error": r.get("error")} if r.get("ok") is False else brief(q, r)


def main():
    positions = [x.rstrip("\n").split("\t") for x in open("positions.tsv", encoding="utf-8")]
    begin = time.time()
    four = [Engine(e, 4) for e in engines]
    one = [[Engine(e, 1) for _ in range(4)] for e in engines]
    done = 0
    out = open("out/hints-%s.jsonl" % job, "w", encoding="utf-8")
    for at in range(0, len(positions), 8):
        if time.time() - begin > secs:
            break
        batch = []
        for pid, bag, cgp in positions[at:at + 8]:
            x = {"id": int(pid), "bag": int(bag), "cgp": cgp, "played": {}, "answers": {}}
            four[0].ask("ui cgp " + cgp)
            ms = [m["move"] for m in four[0].ask("ui moves 60")["moves"]]
            if len(ms) < 2:
                continue
            x["played"]["H"] = ms[0]
            x["played"]["R"] = random.Random(int(pid)).choice(ms[1:])
            x["L"] = brief("go", four[0].ask("go 4 json"))
            x["played"]["L"] = x["L"]["best"]
            batch.append(x)
        for x in batch:
            for e in (four if x["id"] % 2 else four[::-1]):
                ask_all(e, 4, x)
        for v in one:
            todo = list(batch)
            lock = threading.Lock()

            def work(eng):
                while True:
                    with lock:
                        if not todo:
                            return
                        x = todo.pop()
                    ask_all(eng, 1, x)
            ts = [threading.Thread(target=work, args=(b,)) for b in v]
            for t in ts:
                t.start()
            for t in ts:
                t.join()
        asked = time.time()
        with open("value.tsv", "w", encoding="utf-8") as g:
            for x in batch:
                named = list(x["played"].values())
                for a in x["answers"].values():
                    named += [r["best"] for r in a.values() if r.get("best")]
                g.write("%d\t%s\t%s\n" % (x["id"], x["cgp"], "|".join(dict.fromkeys(named))))
        got = {}
        text = subprocess.run(["./late", "value", lex, "value.tsv", "4"], stdout=subprocess.PIPE, text=True, check=True).stdout
        for line in text.splitlines():
            r = json.loads(line)
            got[r["i"]] = r
        for x in batch:
            x["judged"] = {k: v for k, v in got[x["id"]].items() if k != "cgp"}
            out.write(json.dumps(x) + "\n")
        out.flush()
        done += len(batch)
        print("%d turns after %.0f s, the last batch judged in %.0f" % (done, time.time() - begin, time.time() - asked), flush=True)
    out.close()
    for e in four + [b for v in one for b in v]:
        e.p.kill()


main()
