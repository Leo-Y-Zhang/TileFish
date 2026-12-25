#!/bin/bash
# The whole study of 25 December in eight jobs of about SECS seconds (7000): the turns judged before (bank.tsv.gz, mid.tsv.gz) and new ones.
L=tools/lab; END=$(($(date +%s) + ${1:-7000})); SEED=${2:-4201}
left() { echo $((END - $(date +%s))); }
E="champion:time=0.3;champion:time=1;champion:time=3;champion:time=10"
bank() { for ((p = $1; p < 32; p += 2)); do [ $(left) -gt 400 ] || break; JOB=$p JOBS=32 bash $L/late.sh bank "$E"; done; }
mid() { for ((p = $1; p < $2; p += 2)); do [ $(left) -gt 400 ] || break; JOB=$p JOBS=$2 bash $L/late.sh midbank $L/mid.tsv.gz "$3" k1=8 n1=40; mv out/bank-$p.jsonl out/$4-$p.jsonl; done; }
new() { [ $4 -gt 100 ] || return 0; bash $L/lossrun.sh $1 $SEED $2 $3 $4; }
K="champion:time=1;champion:time=10,halve=1,playout=20;champion:time=10,halve=1,playout=20,cands=200"
case $JOB in
  0) bank 0; new 5 0 1 300; new 0 0 2 $(($(left) - 200)) ;;
  1) bank 1; new 0 1 2 $(($(left) - 200)) ;;
  2) new 3 0 1 $(($(left) - 300)) ;;
  3) mid 0 32 "$E" mid; mid 0 48 "$K" kinds ;;
  4) mid 1 32 "$E" mid; mid 1 48 "$K" kinds ;;
  5) new 2 0 1 $(($(left) - 400)) ;;
  6) new 1 0 2 $(($(left) - 200)) ;;
  7) new 1 1 2 3300; new 4 0 1 $(($(left) - 150)) ;;
esac
