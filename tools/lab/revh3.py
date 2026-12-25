"""Lab: the protocol's questions about moves, each in a process of its own, old and new."""
import re, subprocess, sys, time
sys.path.insert(0, "tools/lab")
import revh

pos = [p for p in revh.games(range(21, 40)) if 2 <= p[1] <= 7]
done, tally = {}, {}
for cgp, bag, n, seed in pos:
    if done.get(bag, 0) >= 2:
        continue
    done[bag] = done.get(bag, 0) + 1
    c = cgp.split()
    rack = c[1].split("/")[0]
    for opp in ("", rack[:1]):
        head = ["siu", "setoption name lexicon value ENABLE", "setoption name threads value 2", "isready", "position cgp %s %s/%s %s" % (c[0], rack, opp, " ".join(c[2:4]))]
        gen = []
        for go in ("gen", "sim movetime 400", "sim movetime 400 also X X pass pass", "sim movetime 400 only X X pass pass", "sim movetime 400 only pass", "sim movetime 400 only ALL"):
            for name in ("tf_old", "tf_new"):
                if go != "gen":
                    text = go.replace("ALL", " ".join(gen[:45])).replace("X", gen[-1] if gen[-1] != "pass" else gen[0])
                else:
                    text = go
                p = subprocess.Popen(["./" + name, "siu"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
                t = time.time()
                p.stdin.write("\n".join(head + ["go " + text]) + "\n")
                p.stdin.flush()
                out, first = [], None
                import threading
                dog = threading.Timer(25, lambda: (print("NO ANSWER in 25 s", name, "bag", bag, "opp", opp, text[:70], flush=True),
                    subprocess.run("sudo gdb -p %d -batch -ex 'thread apply all bt 8' 2>/dev/null | grep '^#\\|^Thread' | cut -c1-170 | head -24" % p.pid, shell=True) if name == "tf_new" and tally.get("bt", 0) < 1 else None,
                    tally.__setitem__("bt", 1), p.kill()))
                dog.start()
                for line in p.stdout:
                    out.append(line.rstrip("\n"))
                    if line.startswith("readyok"):
                        t = time.time()
                    if line.startswith(("bestmove", "error")):
                        break
                took = time.time() - t
                dog.cancel()
                p.kill()
                if go == "gen":
                    gen = [x.split()[3] for x in out if x.startswith("info gen move")]
                    continue
                at = max([i for i, x in enumerate(out) if x.startswith("info sim status")] or [0])
                rows = [x for x in out[at + 1:-1] if x.startswith("info sim ")]
                names = [m[1] for m in (re.search(r" move (\S+)", x) for x in rows) if m]
                key = (go[:34], name)
                k = tally.setdefault(key, [0, 0, 0, 0, 0.0])
                k[0] += 1
                k[1] += len(names) != len(set(names))
                k[2] += "also" in go and "pass" not in names
                k[3] += any(not 0 <= float(m[1]) <= 100 for m in (re.search(r" (?:wp|win) (-?[\d.]+|-?nan)", x) for x in out) if m)
                k[4] = max(k[4], took)
                if k[0] == 1:
                    print(key, out[-1][:80], "|", (rows or ["-"])[-1][:150], flush=True)
for key, k in tally.items():
    print("SIU", key, "runs, with a move twice, asked and lost, wp out of range, slowest s:", k)
