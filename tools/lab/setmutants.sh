#!/bin/bash
# Lab: does the self-test notice the settings by time as they were, and one of them alone?  (all but "right" must fail)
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
m("as_before", ("c.deep_from = 0.6;", "c.deep_from = 3.0;"), ("if (cfg.deep_from > 0 && cfg.include.empty()) {", "if (cfg.deep_from > 0 && cfg.include.empty() && thread_time >= cfg.deep_from - 1e-9) {"))
m("no_playouts", ("sp.playout_bag = 13;", ";"))
m("late_plies", ("c.deep_from = 0.6;", "c.deep_from = 0.7;"))
P
for f in /tmp/m_*.cpp; do g++ -O2 -std=c++17 -pthread "$f" -o "$(basename "$f" .cpp)" & done; wait
for f in /tmp/m_*.cpp; do n=$(basename "$f" .cpp)
  (timeout 900 ./"$n" --lexicon ENABLE.txt "selftest quick" > "out/$n.txt" 2>&1; echo "$n: $(grep "shared out by halves" "out/$n.txt")") & done; wait
