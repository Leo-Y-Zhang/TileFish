#!/bin/bash
# Lab: endgames in which one side holds both blanks: how long over its limit does a version take, and what does it lose?
#   egtwo.sh "MS MS..." SECS NAME=REF...     (REF: a commit, branch or "here"; the last one says what is best)
# Job JOB of JOBS takes every JOBS-th position.  out/: picks-NAME-MS-JOB.tsv and values-JOB.tsv, for egscore.py
set -e
limits=$1; secs=$2; shift 2
gzip -dc tools/lab/eg_twoblanks.tsv.gz > /tmp/twoblanks.tsv
: > "out/values-$JOB.tsv"
for v in "$@"; do
  n=${v%%=*}; r=${v#*=}
  if [ "$r" = here ]; then cp tilefish.cpp /tmp/$n.cpp; else git show "$r:tilefish.cpp" > /tmp/$n.cpp; fi
  g++ -O3 -march=native -std=c++17 -pthread -DENGINE="\"/tmp/$n.cpp\"" tools/lab/eglab.cpp -o eglab_$n &
done
wait
for ms in $limits; do for v in "$@"; do
  n=${v%%=*}
  echo "$n $(PICKS=out/picks-$n-$ms-$JOB.tsv ./eglab_$n "$LEXFILE" /tmp/twoblanks.tsv "out/values-$JOB.tsv" $ms 3 $secs $JOBS $JOB)"
  cut -f6 out/picks-$n-$ms-$JOB.tsv | sort -n | awk -v n=$n -v ms=$ms '{t[NR]=1000*$1; if (1000*$1>ms+20) o++} END{printf "TIME %s %d ms: half %.0f, 95%% %.0f, 99%% %.0f, longest %.0f ms; %d of %d more than 20 ms over\n", n, ms, t[int((NR+1)/2)], t[int(.95*NR)], t[int(.99*NR)], t[NR], o, NR}'
done; done
