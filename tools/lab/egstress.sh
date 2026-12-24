#!/bin/bash
# Lab: the self-test of the endgame solver on several threads, then the same on 200 endgames with ALL moves at the root in
# the wrong order, and that with the thread sanitizer on the usual 12 three times: each bad or slow solve in full.
# NOTE (24 December, late): with ALL moves in the wrong order one thread needs 204 s for seed 134, too, so that a solve that
# is not finished here says nothing about the threads.  Use `egproof.sh stress order`: it asks one thread the same question.
#   Clean: "right" exits 0, "stress" and "ts_stress" have no line BAD with solved 1.
mkdir -p out
python3 - <<'E'
s = open("tilefish.cpp", encoding="utf-8", newline="").read().replace("\r\n", "\n")
def m(name, *subs):
    t = s
    for a, b in subs:
        assert t.count(a) == 1, (name, t.count(a), a)
        t = t.replace(a, b)
    open("/tmp/%s.cpp" % name, "w", encoding="utf-8").write(t)
say = ("        open += !er.solved;\n", """        open += !er.solved;
        if (!er.solved || er.value != alone.value || worth != alone.value || er.seconds > 20)
          std::cout << fmt("%s trial %d seed %d threads %d solved %d value %d alone %d worth %d, %.1f s\\n",
                           er.solved && er.value == alone.value && worth == alone.value ? "SLOW" : "BAD", trial, gi, er.threads, er.solved ? 1 : 0,
                           er.value, alone.value, worth, er.seconds);
""")
order = ("std::min<size_t>(4, idx.size())", "idx.size()")
m("right")
m("m_no_help", ("get_help && now_s() - t0 > SHARE_AFTER", "false && get_help"))
m("stress", say, order, ("gi < 400 && n < (quick ? 12 : 60)", "gi < 9000 && n < 200"))
m("ts_stress", say, order)
E
for n in right m_no_help stress; do g++ -O2 -std=c++17 -pthread -Wall -Werror /tmp/$n.cpp -o $n & done
g++ -O1 -g -std=c++17 -pthread -fsanitize=thread /tmp/ts_stress.cpp -o ts_stress &
wait
one() { local t0=$SECONDS e=0; timeout 2400 ./$1 --lexicon ENABLE.txt --threads 2 "selftest quick" > out/$2.txt 2>&1 || e=$?
  echo "$2: exit $e, $((SECONDS - t0)) s, $(grep -c 'WARNING: ThreadSanitizer' out/$2.txt) warnings; $(grep '2, 3 and 4 threads' out/$2.txt)"; grep "^BAD\|^SLOW" out/$2.txt | head -20 || true; }
for k in 1 2 3; do one right right_$k; done
one m_no_help m_no_help
one stress stress
for k in 1 2 3; do one ts_stress ts_stress_$k; done
