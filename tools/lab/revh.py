"""Lab: review of the hints and reviews with 2 to 7 tiles in the bag.   revh.py same|ask|mutant K"""
import json, re, subprocess, sys, threading, time

OLD, NEW = "./tf_old", "./tf_new"


class Engine:
    def __init__(self, binary, threads=1, siu=False):
        args = [binary] + (["siu"] if siu else ["--quiet", "--threads", str(threads), "--lexicon", "ENABLE.txt"])
        self.p = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, bufsize=1)
        if siu:
            self.ask(["siu"], "siuok")

    def ask(self, lines, until=None):
        """What it says until a line that starts with `until` (without one: until it has answered a wrong command)."""
        dog = threading.Timer(150, lambda: (print("HANGS after", [x[:150] for x in lines[-2:]], flush=True), self.p.kill()))
        dog.daemon = True
        dog.start()
        try:
            return self.talk(lines, until)
        finally:
            dog.cancel()

    def talk(self, lines, until):
        self.p.stdin.write("\n".join(lines) + ("\n" if until else "\nui seat 9\n"))
        self.p.stdin.flush()
        out = []
        while True:
            line = self.p.stdout.readline()
            if not line:
                return out + ["DIED %s" % self.p.wait()]
            line = line.rstrip("\n")
            if line.startswith(until) if until else "usage: ui seat 0|1" in line:
                return out + ([line] if until else [])
            out.append(line)
            if until == "bestmove" and line.startswith("error"):
                return out


def js(lines):
    return next((json.loads(x) for x in lines if x.startswith("{")), None)


PLAY = ["ui seat 0", "ui bot static", "ui seat 1", "ui bot static"]


def games(seeds):
    """(cgp, tiles in the bag, index in the game, seed)"""
    e, out = Engine(NEW), []
    for seed in seeds:
        e.ask(["ui new first %d" % seed])
        for n in range(60):
            cgp = next((x for x in e.ask(["showcgp"]) if x.count("/") > 14), None)
            c = cgp.split()
            rack = c[1].split("/")[0]
            out.append((cgp, 100 - len(re.findall("[A-Za-z]", c[0])) - 7 - len(rack), n, seed))
            if not any((js(e.ask(PLAY[i:i + 2])[1:]) or {}).get("ok") for i in (0, 2)):
                break
    return out


def strip(d, late):
    if not isinstance(d, dict):
        return d
    h = d.get("hint", d)
    h.pop("seconds", None)
    if late:  # the win% shown may differ there, the choice may not
        return [h["best"], h["method"]] + [[m["move"], m["value"], m["iterations"], m["pruned"]] for m in h["moves"]]
    return d


def same():
    pos = games(range(1, 9))
    pick, seen, count, bad = [], {}, {}, []
    for p in pos:
        if p[1] >= 0 and seen.get(p[1], 0) < (1 if p[1] < 2 or p[1] > 12 else 2):
            seen[p[1]] = seen.get(p[1], 0) + 1
            pick.append(p)
    print("positions by tiles in the bag:", dict(sorted(seen.items())))
    a, b = Engine(OLD), Engine(NEW)

    def both(kind, line, bag, late=False):
        x, y = [strip(js(e.ask([line])), late) for e in (a, b)]
        k = (kind, "2-7" if 2 <= bag <= 7 else "0-1" if bag < 2 else "8+")
        count.setdefault(k, [0, 0])[0] += 1
        if x is None or x != y:
            count[k][1] += 1
            print("DIFFERENT", k, bag, str(x)[:300], "|", str(y)[:300], flush=True)

    for cgp, bag, n, seed in pick:
        few = 2 <= bag <= 7
        for name in ("champion:iters=300,seed=5,time=600,inf=0", "champion:iters=60,seed=5,time=600"):
            for e in (a, b):
                e.ask(["engine " + name, "cgp " + cgp, "ui seat 0"])
            both("go", "go 600 json", bag, few)
            if not few:
                both("hint", "ui hint 600", bag)
                moves = js(b.ask(["go 600 json"]))["moves"]
                for m in {moves[min(3, len(moves) - 1)]["move"], "pass"}:
                    both("include", "go 600 json include " + m, bag)
        if bag in (2, 3):
            for e in (a, b):
                e.ask(["engine champion:seed=5,time=600", "cgp " + cgp])
            both("solver", "go 600 json", bag, True)
        print("same work so far:", bag, {str(k): v for k, v in count.items()}, flush=True)
    print()
    for seed in (1, 2, 3):  # reviews of the same games
        for e in (a, b):
            e.ask(["engine champion:iters=200,seed=5,time=600", "ui new first %d" % seed] + PLAY * 25)
        for _, bag, n, s in pos:
            if s == seed and not 2 <= bag <= 7:
                both("review", "ui review %d 600" % n, bag)
    for k, v in sorted(count.items()):
        print("same work, old and new:", k, "compared", v[0], "different", v[1])


def ask():
    pos = games(range(21, 40))
    faults, late, slow, asked = {}, {}, [], 0

    def fault(kind, text):
        faults.setdefault(kind, []).append(text)
        if len(faults[kind]) <= 2:
            print("FAULT", kind, "|", text[:400], flush=True)

    def timed(limit, where, call):
        t = time.time()
        r = call()
        t = time.time() - t
        if t > 1.2 * limit + 0.02:
            slow.append((round(t / limit, 2), where))
        return r

    def rows(where, d):
        names = [m["move"] for m in d["moves"]]
        if len(names) != len(set(names)):
            fault("a move twice", where + str([n for n in set(names) if names.count(n) > 1]) + " " + d["method"])
        for m in d["moves"] + d.get("include", []):
            if m["win"] is not None and not 0 <= m["win"] <= 1:
                fault("win% out of range", where + str(m))
        if d["exact"]:
            fault("exact", where)

    for p in pos:
        if 2 <= p[1] <= 7 and len(late.setdefault(p[1], [])) < 3:
            late[p[1]].append(p)
    print("positions:", {k: len(v) for k, v in sorted(late.items())})
    e, s = Engine(NEW, 2), Engine(NEW, siu=True)
    print("siu:", s.ask(["setoption name lexicon value ENABLE", "setoption name threads value 2", "isready"], "readyok")[-2:])
    for bag, ps in sorted(late.items()):
        print("asked so far:", asked, "before", bag, "tiles", flush=True)
        for cgp, _, n, seed in ps:
            c = cgp.split()
            board, rack, scores = c[0], c[1].split("/")[0], " ".join(c[2:4])
            gen = [x.split()[3] for x in s.ask(["position cgp %s %s/ %s" % (board, rack, scores), "go gen"], "bestmove") if x.startswith("info gen move")]
            if not gen:
                print("no moves from siu", s.ask(["go gen"], "bestmove")[-2:])
            other = [m for m in gen if m != "pass" and not m.startswith("ex.")]
            last = other[-1].replace(".", " ", 1) if other else "pass"
            e.ask(["cgp " + cgp, "ui seat 0"])
            listed = [m["move"] for m in js(e.ask(["go 1 json"]))["moves"]]
            for sec in (0.05, 0.3, 1.0, 3.0):
                for what in ("pass", listed[0], listed[-1], last, "8A ZZZZZ", "exch " + rack[0]):
                    where = "bag %d, %gs, %s: " % (bag, sec, what)
                    out = timed(sec, where, lambda: e.ask(["go %g json include %s" % (sec, what)]))
                    d = js(out)
                    asked += 1
                    if d is None:
                        if not any("error:" in x for x in out):
                            fault("no answer", where + str(out)[:120])
                        continue
                    rows(where, d)
                    inc = d.get("include")
                    if not inc or len(inc) != 2 or inc[0]["move"] != d["best"]:
                        fault("include", where + str(inc)[:150])
                        continue
                    if inc[1]["win"] is None:
                        fault("asked, no figure", where + d["method"])
                    if inc[0]["iterations"] != inc[1]["iterations"]:
                        fault("not as often", where + "%s %s" % (inc[0]["iterations"], inc[1]["iterations"]))
            for sec in (0.1, 1):
                h = timed(sec, "hint %g bag %d" % (sec, bag), lambda: js(e.ask(["ui hint %g" % sec])))
                rows("hint %g bag %d: " % (sec, bag), h["hint"])
            twice = " ".join((other[-1:] or ["pass"]) * 2) + " pass pass"
            for go in ("also " + twice, "only " + " ".join(gen[:40]), "only " + twice, ""):
                for opp in ("", rack[:1]):
                    out = timed(0.4, "siu bag %d %s" % (bag, go[:28]),
                                lambda: s.ask(["position cgp %s %s/%s %s" % (board, rack, opp, scores), "go sim movetime 400 " + go], "bestmove"))
                    at = max([i for i, x in enumerate(out) if x.startswith("info sim status")] or [0])
                    names = [m[1] for m in (re.match(r"info sim move (\S+)", y) for x in out[at:] for y in x.split("\n")) if m]
                    if any(x.startswith("error") for x in out) or not names:
                        fault("siu: nothing", str(out[-1:])[:140])
                    if len(names) != len(set(names)):
                        fault("siu: a move twice", "bag %d %s" % (bag, go[:28]))
                    for x in out:
                        m = re.search(r" (?:wp|win) (-?[\d.]+|-?nan)", x)
                        if m and not 0 <= float(m[1]) <= 100:
                            fault("siu: wp", x[:120])
                    if go.startswith("also") and names and not {"pass", other[-1] if other else "pass"} <= set(names):
                        fault("siu: asked and lost", "bag %d %s %s" % (bag, go[:60], names[-3:]))
        cgp, _, n, seed = ps[0]  # verdicts in a game itself
        e.ask(["ui new first %d" % seed] + PLAY * 25)
        for sec in (0.1, 0.5, 1):
            for mv in ("pass", "8A ZZZZZ", js(e.ask(["ui review %d 0.3" % n]))["alts"][-1]["move"]):
                v = timed(sec, "judge %g bag %d %s" % (sec, bag, mv), lambda: js(e.ask(["ui judge %d %s %g" % (n, mv, sec)])))
                if v and v.get("ok"):
                    alts = [x["move"] for x in v["alts"]]
                    if len(alts) != len(set(alts)):
                        fault("judge: a move twice", "bag %d %g %s" % (bag, sec, mv))
                    if v["exact"] or not 0 <= v["playedWin"] <= 1 or abs(max(0, v["bestWin"] - v["playedWin"]) - v["winLoss"]) > 0.001:
                        fault("judge", str(v)[:200])
    only = 0  # one legal move
    for cgp, bag, n, seed in pos:
        for rack in ("V", "C", "VV", "Q") if bag == 0 and seed < 29 else ():
            c = cgp.split()
            r = js(e.ask(["cgp %s %s/ %s" % (c[0], rack, " ".join(c[2:])), "ui seat 0", "go 0.5 json"]))
            if r and len(r["moves"]) == 1:
                only += 1
                for q in ("go 0.5 json include pass", "ui hint 0.5"):
                    d = js(e.ask([q]))
                    d = d and d.get("hint", d)
                    if not d or len(d["moves"]) != 1:
                        fault("one legal move", q + " " + str(d)[-260:])
    print("asked", asked, "times; positions with one legal move", only)
    for k, v in faults.items():
        print("FAULT %s: %d times, e.g. %s" % (k, len(v), " || ".join(v[:4])))
    slow.sort(reverse=True)
    print("later than 1.2 times the limit and 20 ms:", len(slow), slow[:8])


MUTANTS = [  # the changed code, broken
    ("guests count when the better half is taken", "std::fill(guest.begin() + (std::ptrdiff_t)invited, guest.end(), 1);", ""),
    ("win% too high by what a usual move has", "open * (worth - usual_worth(P))", "open * worth"),
    ("a move asked about is not searched deeper", "few && k < in.size() && na && few < FINAL + MOST_ASKED", "few && k < in.size() && na && few < 0"),
    ("the solver's margins are nothing", "row.gap_err = 1.96 * std::hypot(r.err, lr.rows[0].err)", "row.gap_err = 0"),
    ("a review does not name the move played", "        c.asked = {actual};\n", ""),
]


def mutant(k):
    name, a, b = MUTANTS[k]
    text = open("tilefish.cpp", encoding="utf-8").read()
    assert text.count(a) == 1, (name, text.count(a))
    open("tilefish.cpp", "w", encoding="utf-8").write(text.replace(a, b))
    subprocess.run(["sh", "build.sh"], check=True, stdout=subprocess.DEVNULL)
    r = subprocess.run(["./tilefish", "--threads", "2", "selftest quick"], stdout=subprocess.PIPE, text=True)
    print("MUTANT", name, "| self-test exit", r.returncode, "|", [x[:260] for x in r.stdout.split("\n") if "FAIL" in x][:4])
    r = subprocess.run([sys.executable, "tools/test_output.py", "./tilefish"], stderr=subprocess.PIPE, text=True)
    print("MUTANT", name, "| test_output exit", r.returncode, "|", re.findall(r"^(?:FAIL|ERROR): .*", r.stderr, re.M))


if __name__ == "__main__":
    {"same": same, "ask": ask}.get(sys.argv[1], lambda: mutant(int(sys.argv[2])))()
