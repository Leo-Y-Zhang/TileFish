#!/bin/bash
# Lab: the endgame solver on several threads, one solve at a time on the machine, versions and thread counts in turn.
#   egthreads.sh EVERY "FROM FROM..." "MS MS..." "T T..." SECS NAME=REF[+SED]...     (REF: a commit, branch or "here"; SED: an edit)
# out/: picks-NAMExT-MS-FROM.tsv and values-FROM.tsv, for egscore.py and egthreads.py
set -e
every=$1; froms=$2; limits=$3; ts=$4; secs=$5; shift 5
lscpu | grep -E "Model name|Thread|Core|L1d|L2|L3"
gzip -dc "tools/lab/${POSITIONS:-eg_positions}.tsv.gz" > /tmp/positions.tsv
for v in "$@"; do
  n=${v%%=*}; s=${v#*=}; r=${s%%+*}
  if [ "$r" = here ]; then cp tilefish.cpp /tmp/$n.cpp; else git show "$r:tilefish.cpp" > /tmp/$n.cpp; fi
  if [ "$r" != "$s" ]; then cp /tmp/$n.cpp /tmp/was.cpp; sed -i "${s#*+}" /tmp/$n.cpp; ! cmp -s /tmp/was.cpp /tmp/$n.cpp; fi
  g++ -O3 -march=native -std=c++17 -pthread -DENGINE="\"/tmp/$n.cpp\"" tools/lab/eglab.cpp -o eglab_$n &
done
wait
for from in $froms; do
  if [ -n "$POSITIONS" ]; then : > "out/values-$from.tsv"; else gzip -dc tools/lab/eg_values.tsv.gz > "out/values-$from.tsv"; fi
  for ms in $limits; do for t in $ts; do for v in "$@"; do
    n=${v%%=*}
    [ -n "$ONCE" ] && [ $t = 1 ] && [ "$v" != "$1" ] && continue  # one thread for the first version only
    SOLVE_THREADS=$t PICKS=out/picks-${n}x$t-$ms-$from.tsv ./eglab_$n "$LEXFILE" /tmp/positions.tsv "out/values-$from.tsv" $ms 1 $secs $every $from > /tmp/line.txt
  done; done; done
done
if [ -n "$CEILING" ]; then  # four solves side by side, one thread each: what the machine has to give
  v=$1; n=${v%%=*}; set -- $froms
  for k in 1 2 4; do echo "$k side by side: $(./eglab_$n "$LEXFILE" /tmp/positions.tsv "out/values-$1.tsv" $CEILING $k 0.01 $every $1)"; done
fi
python3 tools/lab/egthreads.py out
