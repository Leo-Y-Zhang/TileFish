#!/bin/bash
# Lab: the study of the turns with 2 to 7 tiles in the bag (tools/lab/late.cpp).
#   late.sh check | probe SEED GAMES
#   late.sh phases SEED GAMES PIECES SECS [jfrac=3 jdeals=200 roll=10000 only=-1]
#   late.sh bank "SPEC;SPEC..." [SEEDS]      players on the turns judged before, of these studies only (tools/lab/bank.py adds up)
#       BAGS=23: turns with 2 or 3 tiles in the bag only; HALF=0 (1): of games with an even (odd) number only
#   late.sh fit SEED GAMES PIECES SECS [deals=40 each=5]
#   late.sh run SEED GAMES PIECES SECS STRONG [KEY=VALUE...]      job JOB judges piece JOB + FROM
set -e
cp tilefish.cpp /tmp/engine.cpp  # its endgame solver has the judge's budget and early stop (EndgameParams::base, safe)
g++ -O3 -march=native -std=c++17 -pthread -DENGINE='"/tmp/engine.cpp"' tools/lab/late.cpp -o late
mode=$1; shift
if [ "$mode" = bank ]; then
  # in front of late.sh: HALF=0 the even games only, 1 the odd ones; BAGS=23 with 2 or 3 tiles in the bag only; EVERY=N one in N of the turns on which something can be lost;
  # HOT=1 only turns that are neither won nor lost with every move judged
  gzip -dc tools/lab/bank.tsv.gz | awk -F'\t' -v s="${2:-}" -v b="${BAGS:-}" -v h="${HALF:-}" -v e="${EVERY:-0}" -v hot="${HOT:-0}" \
    '(s == "" || index(s, $1)) && (b == "" || index(b, $3)) && (h == "" || int($2 / 100) % 2 == h) && (!e || (index($11, "|") && ++n % e == 0)) && (!hot || open($11))
    function open(l,   k, m, a, b, x) { m = split(l, a, "|"); if (m < 2) return 0; lo = 1; hi = 0; for (k = 1; k <= m; ++k) { split(a[k], b, ":"); x = b[2] + 0; if (x < lo) lo = x; if (x > hi) hi = x } return hi > 0.01 && lo < 0.99 }' > bank.tsv
  # DEALS=64: "OPTIONS;OPTIONS...", what every deal says of the judged moves
  if [ -n "${DEALS:-}" ]; then ./late deals "$LEXFILE" bank.tsv $JOB $JOBS 4 "$1" $DEALS | gzip -1 > out/deals-$JOB.gz; ls -l out; exit; fi
  if [ "$1" = dump ]; then ./late bank "$LEXFILE" bank.tsv $JOB $JOBS 4 dump | gzip -1 > out/dump-$JOB.gz; ls -l out; exit; fi
  if [ -n "${REPLIES:-}" ]; then ./late replies "$LEXFILE" bank.tsv x; fi
  if [ -n "${PERF:-}" ]; then . tools/lab/perf_late.sh; exit; fi
  ./late bank "$LEXFILE" bank.tsv $JOB $JOBS 4 "$1" > out/bank-$JOB.jsonl; wc -l out/bank-$JOB.jsonl; exit
fi
if [ "$mode" = phases ]; then ./late phases "$LEXFILE" $1 $2 $JOB $3 4 $4 0 ${@:5} > out/phases-$JOB.jsonl; wc -l out/phases-$JOB.jsonl; exit; fi
if [ "$mode" = fit ]; then ./late fit "$LEXFILE" $1 $2 $JOB $3 4 $4 0 ${@:5} > out/fit-$JOB.jsonl; wc -l out/fit-$JOB.jsonl; exit; fi
if [ "$mode" != run ]; then ./late $mode "$LEXFILE" "$@" | tee out/$mode.txt; exit; fi
piece=$((JOB + ${FROM:-0}))
./late run "$LEXFILE" $1 $2 $piece $3 4 $4 $5 ${@:6} > out/late-$piece.jsonl
wc -l out/late-$piece.jsonl
