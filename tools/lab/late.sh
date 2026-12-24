#!/bin/bash
# Lab: the study of the turns with 2 to 7 tiles in the bag (tools/lab/late.cpp).
#   late.sh check | probe SEED GAMES
#   late.sh phases SEED GAMES PIECES SECS [jfrac=3 jdeals=200 roll=10000 only=-1]
#   late.sh bank "SPEC;SPEC..." [SEEDS]      players on the turns judged before, of these studies only (tools/lab/bank.py adds up)
#       BAGS=23: turns with 2 or 3 tiles in the bag only; HALF=0 (1): of games with an even (odd) number only
#   late.sh fit SEED GAMES PIECES SECS [deals=40 each=5]
#   late.sh run SEED GAMES PIECES SECS STRONG [KEY=VALUE...]      job JOB judges piece JOB + FROM
set -e
# The engine as it is, but its endgame solver takes a budget in nodes together with a table shared by the solves of one
# position, and stops early once the winner is beyond doubt.
python3 - <<'PY'
s = open("tilefish.cpp", encoding="utf-8").read()
def sub(a, b):
    global s
    assert s.count(a) == 1, (s.count(a), a)
    s = s.replace(a, b)
sub("const bool fixed = p.max_nodes > 0;", "const bool fixed = p.max_nodes > 0 && !p.pool;")
sub("  const Rack* pool = nullptr;\n", "  const Rack* pool = nullptr;\n  int base = 0, safe = 0;\n")
stop = "      if (now_s() > deadline_ || stop_.load()) break;\n"
sub(stop, "      if (p.safe && depth >= 2 && (depth >= 4 ? 2 : 1) * std::abs(p.base + best_val) >= p.safe) break;\n" + stop)
open("/tmp/engine.cpp", "w", encoding="utf-8").write(s)
PY
g++ -O3 -march=native -std=c++17 -pthread -DENGINE='"/tmp/engine.cpp"' tools/lab/late.cpp -o late
mode=$1; shift
if [ "$mode" = bank ]; then
  # in front of late.sh: HALF=0 the even games only, 1 the odd ones; BAGS=23 with 2 or 3 tiles in the bag only; EVERY=N one in N of the turns on which something can be lost
  gzip -dc tools/lab/bank.tsv.gz | awk -F'\t' -v s="${2:-}" -v b="${BAGS:-}" -v h="${HALF:-}" -v e="${EVERY:-0}" \
    '(s == "" || index(s, $1)) && (b == "" || index(b, $3)) && (h == "" || int($2 / 100) % 2 == h) && (!e || (index($11, "|") && ++n % e == 0))' > bank.tsv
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
