# The analysis output: its tests on the old program (must fail), on the new one and under the sanitizers, and what the pages quote.
set -u
F="-std=c++17 -pthread -Wall -Werror"
git show 5f36111:tilefish.cpp > old.cpp
g++ -O2 $F old.cpp -o old & g++ -O2 $F tilefish.cpp -o new & g++ -O3 -march=native -std=c++17 -pthread tilefish.cpp -o tilefish & wait
g++ -O1 -g $F -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer tilefish.cpp -o san
{ echo "=== old"; python3 tools/test_output.py ./old 2>&1 | grep "^FAIL\|^ERROR\|^Ran"
  echo "=== new"; python3 tools/test_output.py ./new > t.txt 2>&1; echo "exit $?"; grep -v "endgame depth\|  peg " t.txt
  echo "=== sanitizers"; python3 tools/test_output.py ./san > t.txt 2>&1; echo "exit $?"; grep -v "endgame depth\|  peg " t.txt
  ./new --lexicon ENABLE.txt "benchsim 0 1 3000" | grep checksum
  ./new --threads 4 "selftest quick" > st.txt; echo "selftest exit $?"; grep -i "fail\|margin of error\|passed" st.txt; } > out/test.txt 2>&1
# As in an unpacked archive.
mkdir pkg; cp tilefish ENABLE.* CSW24.klv2 CSW24.win docs/example.gcg pkg/; cd pkg
run() { echo; echo "### $1"; ./tilefish "$1" 2>&1; }
{ ./tilefish quit
  run "gcg example.gcg 19; go 10; go 20 include J9 EH"
  for n in 9 13 17; do run "gcg example.gcg $n; go 10"; done
  run "gcg example.gcg 21; go 10"
  run "gcg example.gcg 22; endgame 30"
  run "review example.gcg 3"
} > ../out/d.txt 2>&1
{ echo "=== every command of PLAYERS.md"
  sed -n 's/^tilefish> //p' ../docs/PLAYERS.md | tr -d '\r' | tee typed.txt
  ./tilefish < typed.txt > said.txt; echo "exit $?"
  if grep -E "^(tilefish> )*(error|usage|unknown)" said.txt; then echo "a command failed"; else echo "all accepted"; fi
  echo "=== the Python example"
  tr -d '\r' < ../docs/PROGRAMMERS.md | awk '/^```python/{p=1; next} /^```/{p=0} p' > example.py; python3 example.py
  echo "=== one thread, fixed work: the same twice"
  for i in 1 2; do printf '%s\n' "player champion:iters=2000,time=1000" "cgp 15/15/15/15/15/15/15/5CAT7/15/15/15/15/15/15/15 AEINRST/ 5/0 0" "go json" quit | ./tilefish --quiet --threads 1 --lexicon ENABLE.txt | sed 's/"seconds":[0-9.]*//' | tee last.txt | md5sum; done; cut -c1-300 last.txt
  echo "=== README"
  printf '%s\n' "cgp 15/15/15/15/15/15/15/5CAT7/15/15/15/15/15/15/15 AEINRST/ 5/0 0" "go 5 json" quit | ./tilefish --quiet --threads 1 | cut -c1-700
  echo "=== build lines of PROGRAMMERS.md"
  cd ..; mkdir b; cp tilefish.cpp build.sh b/; cd b; g++ -O3 -march=native -std=c++17 -pthread tilefish.cpp -o tilefish; echo "exit $?"
  cd ..; ./tilefish --lexicon ENABLE.txt "benchsim 0 1 3000"; ./tilefish "selftest quick" | tail -1
  mkdir mine; cp ENABLE.txt mine/CSW24.txt; ./tilefish --lexicon mine/CSW24.txt quit; cp ENABLE.txt CSW24.txt; ./tilefish quit; rm CSW24.txt
} > out/e.txt 2>&1
