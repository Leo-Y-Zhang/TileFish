#!/bin/bash
# Lab: versions of the engine with one tile in the bag against each other, in turn on one machine.
#   pegrace.sh GAMES SEED "MS MS..." SECS NAME=REF[+FLAGS]...     (REF: a commit, branch or "here")
# Job JOB of JOBS takes every JOBS-th position.  The moves are valued by the solver of "here".  out/: for pegscore.py
set -e
games=$1; seed=$2; limits=$3; secs=$4; shift 4
g++ -O3 -march=native -std=c++17 -pthread tools/lab/peglab.cpp -o peglab_judge &
for v in "$@"; do
  n=${v%%=*}; s=${v#*=}; fl=${s#*+}; [ "$fl" = "$s" ] && fl=; r=${s%%+*}
  if [ "$r" = here ]; then cp tilefish.cpp /tmp/$n.cpp; else git show "$r:tilefish.cpp" > /tmp/$n.cpp; fi
  g++ -O3 -march=native -std=c++17 -pthread ${fl//,/ } -DENGINE="\"/tmp/$n.cpp\"" tools/lab/peglab.cpp -o peglab_$n &
  while [ "$(jobs -rp | wc -l)" -ge 4 ]; do wait -n; done
done
wait
./peglab_judge positions "$LEXFILE" $games $seed > /tmp/positions.tsv
echo "$(wc -l < /tmp/positions.tsv) positions"
for ms in $limits; do for v in "$@"; do
  n=${v%%=*}; ./peglab_$n ask "$LEXFILE" /tmp/positions.tsv $ms 4 $JOBS $JOB > out/pegpicks-$n-$ms-$JOB.tsv
done; done
time ./peglab_judge value "$LEXFILE" /tmp/positions.tsv $secs 4 out/pegpicks-*.tsv > out/pegvalues-$JOB.tsv
wc -l out/*.tsv | tail -1
