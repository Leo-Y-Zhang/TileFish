#!/bin/bash
# Lab: solves as LateSolver asks for them, in two versions in turn: the same to the last digit, and as fast?
#   egwho.sh OLD NEW EVERY FROM
set -e
mkdir -p out
gzip -dc tools/lab/eg_positions.tsv.gz > /tmp/positions.tsv
for v in old=$1 new=$2; do
  n=${v%%=*}; r=${v#*=}
  if [ "$r" = here ]; then cp tilefish.cpp /tmp/w_$n.cpp; else git show "$r:tilefish.cpp" > /tmp/w_$n.cpp; fi
  g++ -O3 -march=native -std=c++17 -pthread -DENGINE="\"/tmp/w_$n.cpp\"" tools/lab/egwho.cpp -o egwho_$n &
done
wait
for k in 1 2 3; do for n in old new; do ./egwho_$n "$LEXFILE" /tmp/positions.tsv $3 $4 > out/who_$n.txt 2> /tmp/err.txt; echo "$n $(tail -1 /tmp/err.txt)"; done; done
echo "who: $(wc -l < out/who_new.txt) solves, $(diff out/who_old.txt out/who_new.txt | grep -c '^>') different"
