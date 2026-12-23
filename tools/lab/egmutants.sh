#!/bin/bash
# Lab: does the self-test of endgames with both blanks notice each way of breaking them?  (one line each: all but "right" must fail)
mkdir -p out
python3 - <<'E'
s = open("tilefish.cpp", encoding="utf-8", newline="").read().replace("\r\n", "\n")
def m(name, *subs):
    t = s
    for a, b in subs:
        assert t.count(a) == 1, (name, t.count(a), a)
        t = t.replace(a, b)
    open("/tmp/m_%s.cpp" % name, "w", encoding="utf-8").write(t)
long = ("LONG_LIST = 1000;", "LONG_LIST = 1u << 30;")
m("right")
m("no_groups", long)
m("as_before", ("w.groups[0].of.empty() || !outs", "!outs"), long, ("if (i && out_of_time(w)) {", "if (false) {"))
m("any_order", (" && G.at[i] < best; ++i)", "; ++i)"))
m("no_clock", ("if (i && out_of_time(w)) {", "if (false) {"), ("j < mv.size() && !out_of_time(w); ++j", "j < mv.size(); ++j"))
E
for f in /tmp/m_*.cpp; do
  n=$(basename "$f" .cpp); g++ -O2 -std=c++17 -pthread "$f" -o "$n" &
  while [ "$(jobs -rp | wc -l)" -ge 4 ]; do wait -n; done
done
wait
for f in /tmp/m_*.cpp; do
  n=$(basename "$f" .cpp)
  (timeout 900 ./"$n" --lexicon ENABLE.txt "selftest quick" > "out/$n.txt" 2>&1; echo "$n: $(grep "both blanks" "out/$n.txt")") &
  while [ "$(jobs -rp | wc -l)" -ge 4 ]; do wait -n; done
done
wait
