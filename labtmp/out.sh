# The analysis output: its tests on the old program (must fail) and on the new one, and what the pages quote.
set -u
F="-O2 -std=c++17 -pthread -Wall -Werror"
git show 5f36111:tilefish.cpp > old.cpp
sed 's/const double w = (double)b.n \/ a.n;/const double w = 0;/' tilefish.cpp > bad.cpp; cmp bad.cpp tilefish.cpp
g++ $F old.cpp -o old & g++ $F tilefish.cpp -o new & g++ $F bad.cpp -o bad & g++ -O3 -march=native -std=c++17 -pthread tilefish.cpp -o tilefish & wait
{ echo "=== old"; python3 tools/test_output.py ./old 2>&1 | grep "^FAIL\|^ERROR\|^Ran"
  echo "=== new"; python3 tools/test_output.py ./new; echo "exit $?"
  ./new --lexicon ENABLE.txt "benchsim 0 1 3000" | grep checksum
  echo "=== selftest with margins that ignore the shared draws"; ./bad --threads 4 "selftest quick" | grep -i "fail\|margin of error\|passed"
  echo "=== selftest"; ./new --threads 4 "selftest quick" > st.txt; echo "exit $?"; grep -i "fail\|margin of error\|passed" st.txt; tail -3 st.txt; } > out/test.txt 2>&1
E=docs/example.gcg; cp $E example.gcg
run() { echo; echo "### $1"; ./tilefish --threads 4 "$1" 2>&1; }
{ ./tilefish --threads 4 quit; ./tilefish "gcg example.gcg"
  for n in 9 11 13 17 19; do run "gcg example.gcg $n; go 10"; done
  run "gcg example.gcg 19; go 20 include J9 EH"
  run "gcg example.gcg 19; sim 10"
  run "gcg example.gcg 17; go 30 include 14B FO(I)L"
  run "gcg example.gcg 21; go 10; peg 30"
  run "gcg example.gcg 22; go; endgame 30; showcgp"
  run "review example.gcg 3"
  run "review example.gcg 1"
  sed -n 's/^tilefish> //p' docs/PLAYERS.md | tr -d '\r' > typed.txt; ./tilefish < typed.txt | grep -E "^(tilefish> )*(error|usage|unknown)"
  tr -d '\r' < docs/PROGRAMMERS.md | awk '/^```python/{p=1; next} /^```/{p=0} p' > example.py; python3 example.py
  for i in 1 2; do printf '%s\n' "player champion:iters=2000,time=1000" "cgp 15/15/15/15/15/15/15/5CAT7/15/15/15/15/15/15/15 AEINRST/ 5/0 0" "go json" quit | ./tilefish --quiet --threads 1 --lexicon ENABLE.txt | sed 's/"seconds":[0-9.]*//' | md5sum; done
  printf '%s\n' "cgp 15/15/15/15/15/15/15/5CAT7/15/15/15/15/15/15/15 AEINRST/ 5/0 0" "go 5 json" quit | ./tilefish --quiet --threads 1 --lexicon ENABLE.txt | cut -c1-900
} > out/d.txt 2>&1
