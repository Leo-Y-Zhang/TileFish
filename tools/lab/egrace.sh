#!/bin/bash
# Lab: versions of the endgame solver against each other on the study's endgames, in turn on one machine.
#   egrace.sh "MS MS..." SECS NAME=REF[+FLAGS]...     (REF: a commit, branch or "here")
# Job JOB of JOBS takes every JOBS-th position.  out/: picks-NAME-MS-JOB.tsv and values-JOB.tsv, for egscore.py
set -e
limits=$1; secs=$2; shift 2
gzip -dc tools/lab/eg_positions.tsv.gz > /tmp/positions.tsv
gzip -dc tools/lab/eg_values.tsv.gz > "out/values-$JOB.tsv"
for v in "$@"; do
  n=${v%%=*}; s=${v#*=}; fl=${s#*+}; [ "$fl" = "$s" ] && fl=; r=${s%%+*}
  if [ "$r" = here ]; then cp tilefish.cpp /tmp/$n.cpp; else git show "$r:tilefish.cpp" > /tmp/$n.cpp; fi
  g++ -O3 -march=native -std=c++17 -pthread ${fl//,/ } -DENGINE="\"/tmp/$n.cpp\"" tools/lab/eglab.cpp -o eglab_$n &
  while [ "$(jobs -rp | wc -l)" -ge 4 ]; do wait -n; done
done
wait
for ms in $limits; do for v in "$@"; do
  n=${v%%=*}; echo "$n $(PICKS=out/picks-$n-$ms-$JOB.tsv ./eglab_$n "$LEXFILE" /tmp/positions.tsv "out/values-$JOB.tsv" $ms 4 $secs $JOBS $JOB)"
done; done
