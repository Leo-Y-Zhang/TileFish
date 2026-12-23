#!/bin/bash
# Lab: times versions of the engine against each other on this machine, in turn.
#   variants.sh "SPEEDLAB ARGUMENTS" NAME=REF[+FLAGS]...     (REF: a commit, branch or "here")
set -e
args=$1; shift
for v in "$@"; do
  n=${v%%=*}; s=${v#*=}; fl=${s#*+}; [ "$fl" = "$s" ] && fl=; r=${s%%+*}
  if [ "$r" = here ]; then cp tilefish.cpp /tmp/$n.cpp; else git show "$r:tilefish.cpp" > /tmp/$n.cpp; fi
  g++ -O3 -march=native -std=c++17 -pthread $fl -DENGINE="\"/tmp/$n.cpp\"" tools/lab/speedlab.cpp -o speed_$n &
  while [ "$(jobs -rp | wc -l)" -ge 4 ]; do wait -n; done
done
wait
for i in $(seq ${REPS:-5}); do for v in "$@"; do n=${v%%=*}; echo "$n $(./speed_$n "$LEXFILE" $args | tail -1)"; done; done | sort -s -k1,1 |
  awk '{n=$1; t[n]=t[n]" "$3; if (!(n in m) || $3+0<m[n]) m[n]=$3+0; c[n]=$NF; if (!(n in o)) {o[n]=++k; name[k]=n}}
       END {for (i=1;i<=k;i++) printf "%-10s best %6.2f us a move  (%s)  checksum %s\n", name[i], m[name[i]], t[name[i]], c[name[i]]}'
