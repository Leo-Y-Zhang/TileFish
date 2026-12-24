#!/bin/bash
# Lab: the study of the turns with 2 to 7 tiles in the bag (tools/lab/late.cpp).
#   late.sh check | probe SEED GAMES
#   late.sh phases SEED GAMES PIECES SECS [jfrac=3 jdeals=200 roll=10000 only=-1]
#   late.sh bank "SPEC;SPEC..." [SEEDS]      players on the turns judged before, of these studies only (tools/lab/bank.py adds up)
#   late.sh fit SEED GAMES PIECES SECS [deals=40 each=5]
#   late.sh run SEED GAMES PIECES SECS STRONG [KEY=VALUE...]      job JOB judges piece JOB + FROM
set -e
cp tilefish.cpp /tmp/engine.cpp  # its endgame solver has the judge's budget and early stop (EndgameParams::base, safe)
g++ -O3 -march=native -std=c++17 -pthread -DENGINE='"/tmp/engine.cpp"' tools/lab/late.cpp -o late
mode=$1; shift
if [ "$mode" = bank ]; then
  gzip -dc tools/lab/bank.tsv.gz | awk -F'\t' -v s="${2:-}" 's == "" || index(s, $1)' > bank.tsv
  case "${HALF:-}" in  # of the games
    even) awk -F'\t' 'int($2 / 100) % 2 == 0' bank.tsv > half.tsv; mv half.tsv bank.tsv;;
    odd) awk -F'\t' 'int($2 / 100) % 2 == 1' bank.tsv > half.tsv; mv half.tsv bank.tsv;;
  esac
  ./late bank "$LEXFILE" bank.tsv $JOB $JOBS 4 "$1" > out/bank-$JOB.jsonl; wc -l out/bank-$JOB.jsonl; exit
fi
if [ "$mode" = pol ]; then  # "xopt=3,xlook=4;..." DEALS [SEEDS]: ways to play out, on the judged moves of the even half
  gzip -dc tools/lab/bank.tsv.gz | awk -F'\t' -v s="${3:-}" '(s == "" || index(s, $1)) && int($2 / 100) % 2 == 0' > bank.tsv
  ./late pol "$LEXFILE" bank.tsv $JOB $JOBS 4 "$1" $2 > out/pol-$JOB.jsonl; wc -l out/pol-$JOB.jsonl; exit
fi
if [ "$mode" = phases ]; then ./late phases "$LEXFILE" $1 $2 $JOB $3 4 $4 0 ${@:5} > out/phases-$JOB.jsonl; wc -l out/phases-$JOB.jsonl; exit; fi
if [ "$mode" = fit ]; then ./late fit "$LEXFILE" $1 $2 $JOB $3 4 $4 0 ${@:5} > out/fit-$JOB.jsonl; wc -l out/fit-$JOB.jsonl; exit; fi
if [ "$mode" != run ]; then ./late $mode "$LEXFILE" "$@" | tee out/$mode.txt; exit; fi
piece=$((JOB + ${FROM:-0}))
./late run "$LEXFILE" $1 $2 $piece $3 4 $4 $5 ${@:6} > out/late-$piece.jsonl
wc -l out/late-$piece.jsonl
