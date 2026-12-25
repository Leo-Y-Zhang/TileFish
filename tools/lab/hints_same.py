"""Lab: with a fixed amount of work and a seed, two engines give the same hints, reviews and moves wherever 2 to 7 tiles are not in the bag,
and the same moves to play everywhere.   hints_same.py OLD NEW"""
import json, re, subprocess, sys

def run(exe, commands):
    r = subprocess.run([exe, "--lexicon", "ENABLE.txt", "--threads", "1"], input="\n".join(commands) + "\n", stdout=subprocess.PIPE, text=True, timeout=900)
    return r.stdout

out = {exe: {} for exe in sys.argv[1:3]}
for exe in out:
    for seed in range(1, 7):
        c = ["player champion:iters=300,time=1000,seed=%d,egtime=0.2,pegtime=100" % seed, "ui new first %d" % seed]
        # a game by the static best move; before each move a hint and the engine's own choice, after it the review of both
        for n in range(24):
            c += ["ui seat %d" % (n % 2), "ui state", "ui hint 1000", "go json", "ui moves 7", "ui bot static", "ui seat %d" % (1 - n % 2), "ui bot static", "ui seat %d" % (n % 2)]
            c += ["ui review %d 1000" % n]
        text = run(exe, c)
        kept = []
        bag = None
        for line in text.split("\n"):
            k = line.find("{")
            if k < 0: continue
            try: r = json.loads(line[k:])
            except ValueError: continue
            if "state" in r: bag = r["state"].get("bag"); continue
            r.pop("seconds", None)
            if "hint" in r: r["hint"].pop("seconds", None)
            kind = "hint" if "hint" in r else "review" if "played" in r else "go" if "moves" in r and "best" in r else "moves"
            kept.append((kind, bag, json.dumps(r, sort_keys=True)))
        out[exe][seed] = kept
old, new = (out[e] for e in sys.argv[1:3])
count = {}
for seed in old:
    assert len(old[seed]) == len(new[seed]), (len(old[seed]), len(new[seed]))
    for a, b in zip(old[seed], new[seed]):
        phase = "none" if a[1] == 0 else "one" if a[1] == 1 else "2 to 7" if a[1] is not None and a[1] <= 7 else "8 and more"
        same = a == b
        if a[0] == "go" and not same: same = "other numbers" if json.loads(a[2])["best"] == json.loads(b[2])["best"] else "ANOTHER MOVE"
        key = (a[0], phase, str(same))
        count[key] = count.get(key, 0) + 1
for k in sorted(count): print("%-7s bag %-11s same: %-14s %d" % (k + (count[k],)))
