#!/bin/bash
# Lab: the endgame solver on several threads: the self-test, broken copies that it must notice, and the thread sanitizer.
#   egsan.sh [REF]     (REF: a version to run the thread sanitizer on for comparison)
mkdir -p out
python3 - <<'E'
s = open("tilefish.cpp", encoding="utf-8", newline="").read().replace("\r\n", "\n")
def m(name, *subs):
    t = s
    for a, b in subs:
        assert t.count(a) == 1, (name, t.count(a), a)
        t = t.replace(a, b)
    open("/tmp/m_%s.cpp" % name, "w", encoding="utf-8").write(t)
m("right")
m("later_forgotten", ("i < later.size() && !cut", "i < 0 * later.size() && !cut"))  # moves left for later are never searched
m("root_forgotten", ("k < root.size() + later.size(); ++k", "k < root.size(); ++k"))
m("found_too_high", ("alpha = round_.found_value;", "alpha = round_.found_value + 1;"))  # a wrong value from another worker
m("stale_table", ("if (e.depth >= depth) {", "if (e.depth >= depth - 2) {"))  # wrong on one thread too: another test must see it
m("busy_is_done", ("          later.push_back(m);\n          return;", "          ++searched;\n          return;"))
m("no_help", ("get_help && now_s() - t0 > SHARE_AFTER", "false && get_help"))
m("old_iteration", ("if (round_.found_depth == depth && round_.found_value > alpha) {", "if (round_.found_depth && round_.found_value > alpha) {"))
E
for f in /tmp/m_*.cpp; do
  n=$(basename "$f" .cpp); g++ -O2 -std=c++17 -pthread -Wall "$f" -o "$n" &
  while [ "$(jobs -rp | wc -l)" -ge 4 ]; do wait -n; done
done
g++ -O1 -g -std=c++17 -pthread -fsanitize=thread tilefish.cpp -o tilefish_tsan &
g++ -O1 -g -std=c++17 -pthread -fsanitize=thread tools/lab/eglab.cpp -o eglab_tsan &
if [ -n "$1" ] && [ "$1" != quick ]; then git show "$1:tilefish.cpp" > /tmp/was.cpp; g++ -O1 -g -std=c++17 -pthread -fsanitize=thread -DENGINE='"/tmp/was.cpp"' tools/lab/eglab.cpp -o eglab_tsan_was & fi
clang++ -O2 -std=c++17 -pthread -Wall -Werror tilefish.cpp -o tilefish_clang && echo "clang: no warnings"
wait
for f in /tmp/m_*.cpp; do
  n=$(basename "$f" .cpp)
  timeout 900 ./"$n" --lexicon ENABLE.txt --threads 2 "selftest quick" > "out/$n.txt" 2>&1; echo "$n: exit $? $(grep -c FAIL "out/$n.txt") failed; $(grep "2, 3 and 4 threads" "out/$n.txt")"; grep FAIL "out/$n.txt" | grep -v "2, 3 and 4 threads" | cut -c1-120
done
gzip -dc tools/lab/eg_positions.tsv.gz > /tmp/positions.tsv; gzip -dc tools/lab/eg_values.tsv.gz > /tmp/values.tsv
export TSAN_OPTIONS="halt_on_error=0 exitcode=66 history_size=4"
for n in eglab_tsan eglab_tsan_was; do
  [ -x $n ] || continue
  e=0; SOLVE_THREADS=4 timeout 900 ./$n "$LEXFILE" /tmp/positions.tsv /tmp/values.tsv 2000 1 0.01 48 7 > out/$n.txt 2>&1 || e=$?
  echo "$n: exit $e, $(grep -c "WARNING: ThreadSanitizer" out/$n.txt) warnings; $(tail -1 out/$n.txt | cut -c1-160)"
  grep "SUMMARY: ThreadSanitizer" out/$n.txt | sort | uniq -c | sort -rn | cut -c1-220 | head -5
done
[ "$1" = quick ] && exit 0
e=0; timeout 3000 ./tilefish_tsan --lexicon ENABLE.txt --threads 2 "selftest quick" > out/tsan.txt 2>&1 || e=$?
echo "self-test with the thread sanitizer: exit $e, $(grep -c "WARNING: ThreadSanitizer" out/tsan.txt) warnings"; grep "SUMMARY: ThreadSanitizer" out/tsan.txt | sort | uniq -c | sort -rn | cut -c1-220 | head
grep -E "FAIL|endgame" out/tsan.txt | grep -v "^ *#" | head; tail -1 out/tsan.txt | cut -c1-200
