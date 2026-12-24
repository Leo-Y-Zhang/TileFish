#!/bin/bash
# Lab: is the endgame solver on one thread, bit for bit, what it is in REF?  Moves, values, depths and node counts of
# whole solves and of solves with a budget in nodes (that one with three threads asked for), then the checksum.
#   egsame.sh REF EVERY FROM
set -e
gzip -dc tools/lab/eg_positions.tsv.gz > /tmp/positions.tsv
git show "$1:tilefish.cpp" > /tmp/was.cpp; cp tilefish.cpp /tmp/now.cpp
for n in was now; do g++ -O3 -march=native -std=c++17 -pthread -DENGINE="\"/tmp/$n.cpp\"" tools/lab/eglab.cpp -o eglab_$n & done
g++ -O2 -std=c++17 -pthread -Wall -Werror tilefish.cpp -o tilefish
wait
for b in 0 10 3000 100000; do
  for n in was now; do
    gzip -dc tools/lab/eg_values.tsv.gz > /tmp/values-$n.tsv
    if [ $b = 0 ]; then PICKS=out/same-$n-$b.tsv ./eglab_$n "$LEXFILE" /tmp/positions.tsv /tmp/values-$n.tsv 20000 4 0.01 $2 $3
    else SOLVE_THREADS=3 MAX_NODES=$b PICKS=out/same-$n-$b.tsv ./eglab_$n "$LEXFILE" /tmp/positions.tsv /tmp/values-$n.tsv 1000 4 0.01 $2 $3; fi
    cut -f1-5,7 out/same-$n-$b.tsv | { [ $b = 0 ] && grep -P '^\d+\t[^\t]*\t1' || cat; } > /tmp/$n.tsv  # what ran out of time says nothing
  done
  echo "budget $b: $(wc -l < /tmp/now.tsv) endgames, $(cut -f3 /tmp/now.tsv | grep -c 1) solved, $(awk -F'\t' '{s+=$5} END{print s}' /tmp/now.tsv) nodes, $(diff /tmp/was.tsv /tmp/now.tsv | grep -c '^>') different"
done
./tilefish --lexicon ENABLE.txt "benchsim 0 1 3000" | tail -1 | grep -o "checksum [0-9.]*"
