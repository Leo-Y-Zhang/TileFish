#!/bin/bash
# Lab: the engine of origin/endgame-threads-2: self-test, checksums, one thread as in main, and the solves of LateSolver.
set -e
mkdir -p out
B=${1:-origin/endgame-threads-2}
git show $B:tilefish.cpp > tilefish.cpp; git rev-parse $B
g++ -O2 -std=c++17 -pthread -Wall -Werror tilefish.cpp -o tilefish
echo "benchsim: $(./tilefish --lexicon ENABLE.txt "benchsim 0 1 3000" | tail -1 | grep -o "checksum.*")"
for r in origin/few-tiles-engine; do git show $r:tilefish.cpp > /tmp/r.cpp; g++ -O2 -std=c++17 -pthread /tmp/r.cpp -o ref; done
for t in 1; do for n in ref tilefish; do echo "$n benchendgame, $t thread: $(./$n --lexicon ENABLE.txt --threads $t "benchendgame 30 20" | tail -1)"; done; done
LEX0=$LEXFILE
bash tools/lab/egsame.sh origin/main 48 3
bash tools/lab/egwho.sh origin/few-tiles-engine here 48 5
e=0; timeout 1500 ./tilefish --lexicon ENABLE.txt --threads 2 "selftest quick" > out/selftest.txt 2>&1 || e=$?
echo "self-test: exit $e, $(tail -1 out/selftest.txt)"; grep "FAIL\|endgame" out/selftest.txt | cut -c1-260
