#!/bin/sh
# Lab: does this version play as BASE (default: the branch opponents) does, and how fast is each?   check.sh [quick]
# The checks run side by side; the timings then have the machine to themselves.
set -e
BASE=${BASE:-origin/opponents}
git show "$BASE:tilefish.cpp" > /tmp/base.cpp
g++ -O2 -std=c++17 -pthread -Wall -Werror tilefish.cpp -o tilefish & main=$!
g++ -O3 -march=native -std=c++17 -pthread -DENGINE='"/tmp/base.cpp"' tools/lab/speedlab.cpp -o speed_old & old=$!
g++ -O3 -march=native -std=c++17 -pthread tools/lab/speedlab.cpp -o speed_new & new=$!
if [ "$1" != quick ]; then
  g++ -O1 -g -std=c++17 -pthread -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer tilefish.cpp -o tilefish_san & san=$!
fi
wait $main; wait $old; wait $new
./tilefish --lexicon ENABLE.txt "benchsim 0 1 3000" | tail -1   # must end in 349.2837
if [ "$1" != quick ]; then
  ./tilefish --lexicon ENABLE.txt --threads 2 "selftest quick" > out/selftest.txt 2>&1 & self=$!
  ./tilefish --lexicon ENABLE.txt "verifybest 40000" > out/verifybest.txt 2>&1 & best=$!
  wait $san
  ./tilefish_san --lexicon ENABLE.txt "verifybest 1500" > out/sanitizers.txt 2>&1 || echo "SANITIZERS FAIL"
  ./tilefish_san --lexicon ENABLE.txt "benchsim 0 1 60" >> out/sanitizers.txt 2>&1 || echo "SANITIZERS FAIL"
  wait $self || echo "SELF-TEST FAILS"
  wait $best || true
  grep -E "FAIL|SELF-TEST|terminate|rror|replies found" out/selftest.txt | head -20 || true
  tail -1 out/selftest.txt; tail -12 out/verifybest.txt; tail -3 out/sanitizers.txt
fi
for i in 1 2; do
  for v in old new; do echo "== $v"; ./speed_$v "$LEXFILE" 6 200; done
done
echo "== four plies, 12 candidates"
for v in old new; do echo "== $v"; ./speed_$v "$LEXFILE" 3 100 12 4 | tail -1; done
echo "== two plies, 20 candidates"
for v in old new; do echo "== $v"; ./speed_$v "$LEXFILE" 3 60 20 2 | tail -1; done
