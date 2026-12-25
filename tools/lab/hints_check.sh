#!/bin/bash
# Lab: the tests of the change, the same tests on an engine with the old hints and reviews, and what stays number for number.
set +e
g++ -O2 -std=c++17 -pthread -Wall -Werror tilefish.cpp -o tilefish || exit 1
git show 5b06f94:tilefish.cpp > /tmp/old.cpp
g++ -O2 -std=c++17 -pthread /tmp/old.cpp -o tf_old &
python3 - <<'PY'
s = open("tilefish.cpp", encoding="utf-8", newline="").read().replace("\r\n", "\n")
a = "      c.endgame_nodes = nodes;\n"
assert s.count(a) == 1
s = s.replace(a, "      c.sim.wide = c.pre = 0;\n" + a)
b = "      if (Engine::tries_all(P, cfg)) {  // the search the champion"
assert s.count(b) == 1
s = s.replace(b, "      if (false && Engine::tries_all(P, cfg)) {  // the search the champion")
open("/tmp/mutant.cpp", "w", encoding="utf-8").write(s)
PY
g++ -O2 -std=c++17 -pthread /tmp/mutant.cpp -o tf_mutant &
wait
echo "== checksum"; ./tilefish --lexicon ENABLE.txt "benchsim 0 1 3000" | grep checksum
echo "== self-test"; ./tilefish --threads 2 "selftest quick" > out/st.txt; grep -i "fail\|2 to 7\|2, 3 and 4\|PASSED" out/st.txt | cut -c1-600
echo "== self-test with the old hints and reviews"; ./tf_mutant --threads 2 "selftest quick" > out/st_old.txt; grep -i "fail\|2 to 7" out/st_old.txt | cut -c1-600
echo "== output"; python3 tools/test_output.py 2>&1 | tail -30
echo "== siu"; pip install -q pytest 2>/dev/null; python3 -m pytest -q tools/test_siu.py 2>&1 | tail -12
echo "== 8 tiles and more, and none or one: hints and reviews as before"
python3 tools/lab/hints_same.py ./tf_old ./tilefish 2>&1 | tail -12
echo "== examples"
./tilefish --lexicon ENABLE.txt --threads 4 "gcg docs/example.gcg 19; ui cgpout; go 10; go 20 include J9 EH; gcg docs/example.gcg 20; go 10; go 10 include 14A FUJ(I)" | grep -v "^ *[0-9]* |\|^   +\|A B C"

true
