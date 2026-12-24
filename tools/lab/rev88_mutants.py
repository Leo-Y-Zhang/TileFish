"""Lab: which faults do the tests notice?   rev88_mutants.py JOB JOBS     (four at a time; writes out/mutants-JOB.txt)

Every mutant is one wrong line of the new code.  For each: the quick self-test, tools/test_output.py and tools/test_siu.py.
"""
import concurrent.futures, os, re, subprocess, sys

SRC = open("tilefish.cpp", encoding="utf-8").read()
TESTS = os.environ.get("TESTS", "tools")
HINT = "// a hint shows the values of several moves, not only the best one\n      c.sim.wide = c.pre = 0;"
MUTANTS = [
    ("none", "", ""),
    ("no limit on kinds", "if (kinds > 16 || P.opp_n", "if (P.opp_n"),
    ("six scoreless, at once", "win = won(P.spread() - P.rack.face() + S.opp.face());", "win = won(P.spread() + P.rack.face() - S.opp.face());"),
    ("six scoreless, later", "w = won(lead - r[0].face() + r[1].face());", "w = won(lead + r[0].face() - r[1].face());"),
    ("goes out", "w = won(lead + (side ? -2 : 2) * r[1 - side].face());", "w = won(lead + (side ? 2 : -2) * r[1 - side].face());"),
    ("late by six tenths", "end_ = t0 + 0.96 * time_limit;", "end_ = t0 + 1.6 * time_limit;"),
    ("siu points", 'r.win * sets, r.value));', 'r.win, r.value));'),
    ("margins of all deals", "r.value_err = r.win_err = 0;", "r.value_err = r.win_err = 0.5;"),
    ("table never begun anew", "ep.fresh = !h.begun;", "ep.fresh = false;"),
    ("one solver for all threads", "helpers_[i]->eg = solvers[i].get();", "helpers_[i]->eg = solvers[0].get();"),
    ("hint", HINT, HINT.split("\n")[0]),
    ("wide without a clock", "if (left() <= 0) return;", ""),
    ("all deals after half of them", "S.every_deal = n >= there_are;", "S.every_deal = 2 * n >= there_are;"),
    ("win of the late rows", "w.win = std::max(0.0, std::min(1.0, mean[i] - POINT * x.points / x.ns));", "w.win = std::max(0.0, std::min(1.0, mean[i]));"),
    ("spread of the late rows", "w.spread = x.points / x.ns - P.spread();", "w.spread = x.points / x.ns;"),
    ("opponent sees our rack", "Rack unknown = C.kept;  // to the opponent\n    for (u8 L : S.bag) unknown.add(L);", "Rack unknown = C.kept;  // to the opponent\n    for (u8 L : S.bag) unknown.add(L);\n    unknown = P.unseen;"),
]


def sh(cmd, seconds):
    try:
        r = subprocess.run(cmd, shell=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=seconds, encoding="utf-8", errors="replace")
        return r.returncode, r.stdout
    except subprocess.TimeoutExpired as x:
        return 124, "TIME OUT " + str(x)[:100]


def one(k):
    name, a, b = MUTANTS[k]
    if a and SRC.count(a) != 1:
        return "%2d %s: found %d times" % (k, name, SRC.count(a))
    open("m%d.cpp" % k, "w", encoding="utf-8").write(SRC.replace(a, b) if a else SRC)
    code, text = sh("g++ -std=c++17 -O2 -pthread m%d.cpp -o m%d" % (k, k), 900)
    if code:
        return "%2d %s: does not build %s" % (k, name, text[:300])
    said = []
    code, text = sh('./m%d --lexicon ENABLE.txt --threads 2 "selftest quick"' % k, 1200)
    open("out/self-%d.txt" % k, "w", encoding="utf-8").write(text)
    said.append("self-test %s %s" % ("FAILS" if code else "passes", [x[:200] for x in text.split("\n") if "FAIL" in x][:3]))
    code, text = sh("python3 -X utf8 %s/test_output.py ./m%d" % (TESTS, k), 900)
    open("out/output-%d.txt" % k, "w", encoding="utf-8").write(text)
    said.append("test_output %s %s" % ("FAILS" if code else "passes", re.findall(r"^(?:FAIL|ERROR): (\w+)", text, re.M)))
    code, text = sh("TILEFISH=./m%d python3 -m pytest -q %s/test_siu.py" % (k, TESTS), 900)
    open("out/siu-%d.txt" % k, "w", encoding="utf-8").write(text)
    said.append("test_siu %s %s" % ("FAILS" if code else "passes", re.findall(r"^FAILED \S+::(\w+)", text, re.M)))
    return "%2d %s: %s" % (k, name, "; ".join(said))


if __name__ == "__main__":
    job, jobs = int(sys.argv[1]), int(sys.argv[2])
    mine = [k for k in range(len(MUTANTS)) if k % jobs == job or k == 0]
    with concurrent.futures.ThreadPoolExecutor(3) as pool, open("out/mutants-%d.txt" % job, "w") as f:
        for line in pool.map(one, mine):
            print(line, flush=True)
            f.write(line + "\n")
