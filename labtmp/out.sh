# The analysis output: its tests on the old program (must fail) and on the new one, and what the pages quote.
set -u
F="-O2 -std=c++17 -pthread -Wall -Werror"
git show 5f36111:tilefish.cpp > old.cpp
sed 's/const double w = (double)b.n \/ a.n;/const double w = 0;/' tilefish.cpp > bad.cpp; cmp bad.cpp tilefish.cpp
g++ $F old.cpp -o old & g++ $F tilefish.cpp -o new & g++ $F bad.cpp -o bad & g++ -O3 -march=native -std=c++17 -pthread tilefish.cpp -o tilefish & wait
{ echo "=== old"; python3 tools/test_output.py ./old; echo "exit $?"
  echo "=== new"; python3 tools/test_output.py ./new; echo "exit $?"
  ./new --lexicon ENABLE.txt "benchsim 0 1 3000" | grep checksum
  echo "=== selftest with margins that ignore the shared draws"; ./bad --threads 4 "selftest quick" | grep -i "fail\|margin of error\|passed"
  echo "=== selftest"; ./new --threads 4 "selftest quick" > st.txt; echo "exit $?"; grep -i "fail\|margin of error\|passed" st.txt; tail -3 st.txt; } > out/test.txt 2>&1
E=docs/example.gcg; cp $E example.gcg
run() { echo; echo "### $1"; ./tilefish --threads 4 "$1" 2>&1; }
{ ./tilefish --threads 4 quit; ./tilefish "gcg example.gcg"
  for n in 5 8 12 15 16 17 18 19; do run "gcg example.gcg $n; go 10"; done
  run "gcg example.gcg 16; sim 10"
  run "gcg example.gcg 19; go 10; go 10 include J9 EH"
  run "gcg example.gcg 20; go 10 include 14A FUJ(I)"
  run "gcg example.gcg 21; go 10; peg 30"
  run "gcg example.gcg 22; go; endgame 30; showcgp"
  run "review example.gcg 3"
  run "gcg example.gcg 19; showcgp; showcgp all"
} > out/d.txt 2>&1
