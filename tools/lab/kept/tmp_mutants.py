"""Temporary: the sound code passes the self-test; each broken copy must make check 7g fail."""
import os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

RULE = ("        if (cfg.halve_up_to > 0 && cfg.include.empty() && cfg.sim.time_limit * sp.threads <= cfg.halve_up_to + 1e-9) "
        "sp.halve = true;\n")
FIT = "0.5 * std::max(0.0, left) / std::max(1e-7, per_iter)"
MUTANTS = [
    ("sound", "", ""),
    ("all-by-halves", RULE, "        sp.halve = true;\n"),
    ("none-by-halves", RULE, ""),
    ("threads-forgotten", "cfg.sim.time_limit * sp.threads <=", "cfg.sim.time_limit <="),
    ("include-forgotten", "cfg.halve_up_to > 0 && cfg.include.empty() &&", "cfg.halve_up_to > 0 &&"),
    ("halve=0-ignored", "        c.halve_up_to = 0;\n", ""),
    ("whole-time-in-one-batch", FIT, FIT.replace("0.5 *", "1.0 *")),
    ("tiny-batches", "std::min(std::max(least, iters / 16), fit + 1)", "1"),
]
SOURCE = open("tilefish.cpp", encoding="utf-8", newline="").read().replace("\r\n", "\n")


def run(m):
    name, old, new = m
    assert not old or SOURCE.count(old) == 1, (name, SOURCE.count(old))
    os.makedirs(f"m/{name}")
    with open(f"m/{name}/tilefish.cpp", "w", encoding="utf-8", newline="") as f:
        f.write(SOURCE.replace(old, new) if old else SOURCE)
    for data in ("ENABLE.txt", "ENABLE.leaves", "ENABLE.win"):
        os.symlink(os.path.abspath(data), f"m/{name}/{data}")
    # A broken copy may leave a parameter unused: no -Werror here.
    subprocess.run(["g++", "-O2", "-std=c++17", "-pthread", "tilefish.cpp", "-o", "tilefish"], cwd=f"m/{name}", check=True)
    r = subprocess.run(["./tilefish", "--threads", "2", "selftest quick"], cwd=f"m/{name}", capture_output=True, text=True)
    fails = [l.strip() for l in r.stdout.splitlines() if "FAIL" in l]
    mine = any("which searches are shared out by halves" in l for l in fails)
    return name, r.returncode, mine, fails, [l.strip() for l in r.stdout.splitlines() if "which searches are shared" in l]


bad = 0
with ThreadPoolExecutor(2) as pool:
    for name, code, mine, fails, line in pool.map(run, MUTANTS):
        good = (code == 0 and not fails) if name == "sound" else mine
        bad += not good
        print(("SOUND " if name == "sound" else "SEEN  ") if good else "MISSED", name, "exit", code, flush=True)
        for l in dict.fromkeys(line + fails):
            print("        ", l[:230])
sys.exit(bad > 0)
