#!/bin/sh
# Lab: does this version play as BASE (default: the branch opponents) does, and how fast is each?   check.sh [quick]
set -e
BASE=${BASE:-origin/opponents}
g++ -O2 -std=c++17 -pthread -Wall -Werror tilefish.cpp -o tilefish
./tilefish --lexicon ENABLE.txt "benchsim 0 1 3000" | tail -1   # must end in 349.2837
if [ "$1" != quick ]; then
  ./tilefish --lexicon ENABLE.txt --threads 2 "selftest quick" > out/selftest.txt 2>&1 || true
  grep -E "FAIL|SELF-TEST|terminate|rror" out/selftest.txt | head -20 || true
  tail -1 out/selftest.txt
  ./tilefish --lexicon ENABLE.txt "verifybest 40000" | tail -12
fi
git show "$BASE:tilefish.cpp" > /tmp/base.cpp
g++ -O3 -march=native -std=c++17 -pthread -DENGINE='"/tmp/base.cpp"' tools/lab/speedlab.cpp -o speed_old &
g++ -O3 -march=native -std=c++17 -pthread tools/lab/speedlab.cpp -o speed_new
wait
for i in 1 2; do
  for v in old new; do echo "== $v"; ./speed_$v "$LEXFILE" 6 200; done
done
echo "== four plies, 12 candidates"
for v in old new; do echo "== $v"; ./speed_$v "$LEXFILE" 3 100 12 4 | tail -1; done
