#!/usr/bin/env bash
# Lab: the solver for tiles in the bag: solved: mutants that its self-test has to find, and the address, undefined and thread checkers.
#   fts_checks.sh mutants | sanitizers      (writes into out/)
build() { g++ -std=c++17 -pthread "$@"; }
mut() {  # number, what, by what
  python3 - "$@" <<'PY'
import sys
n, a, b = sys.argv[1:4]
s = open("tilefish.cpp", encoding="utf-8").read()
if s.count(a) < 1:
    print("mutant %s: NOT FOUND" % n)
open("m%s.cpp" % n, "w", encoding="utf-8").write(s.replace(a, b))
PY
  build -O1 "m$1.cpp" -o "m$1" || { echo "mutant $1 does not build"; return; }
  timeout 900 "./m$1" --lexicon ENABLE.txt --threads 2 "selftest quick" > "out/m$1.txt" 2>&1
  echo "mutant $1 ($3): exit $?, $(grep -c FAIL "out/m$1.txt") failed"
  grep "FAIL\|tiles in the bag: solved" "out/m$1.txt" | cut -c1-460
}
if [ "$1" = mutants ]; then
  (mut 1 "c.pre = LateSolver::MOST;" "c.pre = 0;"
   mut 10 "(P.bag_n < 4 || " "(true || "
   mut 2 "win = 1 - w;" "win = w;"
   mut 3 "== n - b + i) --i;" "== n - b + i - 1) --i;") > out/mutants1.txt 2>&1 &
  (mut 4 "known[h].is = gen.leave_value(kept);" "known[h].is = 0;"
   mut 5 "if (s < least) {" "if (least == 1 << 30) {"
   mut 6 "cfg.opp_has.n == 0 && cfg.sim.time_limit" "cfg.sim.time_limit") > out/mutants2.txt 2>&1 &
  (mut 7 "lead += side ? -points : points;" "lead += points;"
   mut 9 "fill(0, b - C.left);" "fill(0, b);"
   mut 8 "if (!lr.rows.empty()) {" "if (!lr.rows.empty() || g_stopped > 0) {") > out/mutants3.txt 2>&1 &
  wait
  cat out/mutants?.txt
else
  build -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all tilefish.cpp -o ta &
  build -O1 -g -fsanitize=thread tilefish.cpp -o tt &
  wait
  (time ./ta --lexicon ENABLE.txt --threads 2 "selftest quick" > out/asan.txt 2> out/asan.err; echo "address + undefined: exit $?") > out/ta.txt 2>&1 &
  (time ./tt --lexicon ENABLE.txt --threads 3 "selftest quick" > out/thread.txt 2> out/thread.err; echo "thread: exit $?") > out/tt.txt 2>&1 &
  wait
  grep "exit\|real" out/ta.txt out/tt.txt
  for f in asan thread; do echo "$f:"; grep "2 to 7\|tiles in the bag: solved\|FAIL\|All self" out/$f.txt; tail -2 out/$f.txt; head -c 2500 out/$f.err; done
  echo "warnings of the thread checker: $(grep -c "WARNING: ThreadSanitizer" out/thread.err)"
fi
exit 0
