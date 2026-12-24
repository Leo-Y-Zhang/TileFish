#!/bin/bash
# Lab: does the self-test notice the one-tile solver as it was, and parts of it alone?  (all but "right" ought to fail)
mkdir -p out
python3 - <<'P'
s = open("tilefish.cpp", encoding="utf-8", newline="").read().replace("\r\n", "\n")
def m(name, *subs):
    t = s
    for a, b in subs:
        assert t.count(a) == 1, (name, t.count(a), a)
        t = t.replace(a, b)
    open("/tmp/m_%s.cpp" % name, "w", encoding="utf-8").write(t)
m("right")
m("sixteen", ("int peg_candidates = 40;", "int peg_candidates = 16;"))
m("narrow", ("(d == 1 ? 3 : d == 2 ? 2 : 1)", "1"))
m("shallow_wins", ("&& jobs[c * nt + t].depth < depth)", ")"))
P
git show 4619537:tilefish.cpp > /tmp/old.cpp
python3 - <<'P'
new = open("tilefish.cpp", encoding="utf-8", newline="").read().replace("\r\n", "\n"); old = open("/tmp/old.cpp", encoding="utf-8", newline="").read().replace("\r\n", "\n")
i = new.index("  // One tile in the bag: moves that are not among the best static plays"); a = "  // 4. CGP round trip + notation\n"; j = new.index(a, i)
assert old.count(a) == 1
open("/tmp/m_as_before.cpp", "w", encoding="utf-8").write(old.replace(a, new[i:j] + a))
P
for f in /tmp/m_*.cpp; do g++ -O2 -std=c++17 -pthread "$f" -o "$(basename "$f" .cpp)" & while [ "$(jobs -rp | wc -l)" -ge 4 ]; do wait -n; done; done; wait
for f in /tmp/m_*.cpp; do n=$(basename "$f" .cpp)
  (timeout 900 ./"$n" --lexicon ENABLE.txt "selftest quick" > "out/$n.txt" 2>&1; echo "$n: $(grep "one tile in the bag" "out/$n.txt")") & while [ "$(jobs -rp | wc -l)" -ge 3 ]; do wait -n; done; done; wait
