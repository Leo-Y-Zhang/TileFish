#!/bin/bash
# Lab: the self-test of the endgame solver on several threads: repeated, on broken copies, and with the thread sanitizer,
# there also with all moves at the root in the wrong order, which failed once: was a value wrong, or the time up?
mkdir -p out
python3 - <<'E'
s = open("tilefish.cpp", encoding="utf-8", newline="").read().replace("\r\n", "\n")
def m(name, *subs):
    t = s
    for a, b in subs:
        assert t.count(a) == 1, (name, t.count(a), a)
        t = t.replace(a, b)
    open("/tmp/%s.cpp" % name, "w", encoding="utf-8").write(t)
m("right")
m("m_later_forgotten", ("i < later.size() && !cut", "i < 0 * later.size() && !cut"))
m("m_root_forgotten", ("k < root.size() + later.size(); ++k", "k < root.size(); ++k"))
m("m_found_too_high", ("alpha = round_.found_value;", "alpha = round_.found_value + 1;"))
m("m_busy_is_done", ("          later.push_back(m);\n          return;", "          ++searched;\n          return;"))
m("all_wrong_order", ("std::min<size_t>(4, idx.size())", "idx.size()"))
E
for n in right m_later_forgotten m_root_forgotten m_found_too_high m_busy_is_done; do g++ -O2 -std=c++17 -pthread -Wall /tmp/$n.cpp -o $n & done
for n in right all_wrong_order; do g++ -O1 -g -std=c++17 -pthread -fsanitize=thread /tmp/$n.cpp -o ts_$n & done
wait
one() { local t0=$SECONDS e=0; timeout 1500 ./$1 --lexicon ENABLE.txt --threads 2 "selftest quick" > out/$2.txt 2>&1 || e=$?
  echo "$2: exit $e, $((SECONDS - t0)) s, $(grep -c 'WARNING: ThreadSanitizer' out/$2.txt) warnings; $(grep '2, 3 and 4 threads' out/$2.txt)"; }
for k in 1 2 3; do one right right_$k; done
for n in m_later_forgotten m_root_forgotten m_found_too_high m_busy_is_done; do one $n $n; done
one ts_right ts_right
one ts_all_wrong_order ts_all_wrong_order
