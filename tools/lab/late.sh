#!/bin/bash
# Lab: the study of the turns with 2 to 7 tiles in the bag (tools/lab/late.cpp).
#   late.sh check | probe SEED GAMES
#   late.sh phases SEED GAMES PIECES SECS [jfrac=3 jdeals=200 roll=10000 only=-1]
#   late.sh bank "SPEC;SPEC..." [SEEDS]      players on the turns judged before, of these studies only (tools/lab/bank.py adds up)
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
stop = "      const bool last = all_exact || now_s() > deadline_;\n"
sub(stop, stop[:-2] + " || (p.safe && depth >= 2 && (depth >= 4 ? 2 : 1) * std::abs(p.base + it_val) >= p.safe);\n")
for name in ("class Simulator {", "class LateSolver {"):  # the lab plays single play-outs
    at = s.index(name); end = s.index("\n};\n", at)
    s = s[:at] + s[at:end].replace("\n private:\n", "\n public:\n").replace("class LateSolver {\n", "class LateSolver {\n public:\n") + s[end:]
open("/tmp/engine.cpp", "w", encoding="utf-8").write(s)
PY
[ -x late ] || g++ -O3 -march=native -std=c++17 -pthread -DENGINE='"/tmp/engine.cpp"' tools/lab/late.cpp -o late
mode=$1; shift
if [ "$mode" = bank ]; then
  gzip -dc tools/lab/bank.tsv.gz | awk -F'\t' -v s="${2:-}" -v h="${HALF:-}" '(s == "" || index(s, $1)) && (h == "" || int($2 / 100) % 2 == h)' > bank.tsv
  ./late bank "$LEXFILE" bank.tsv $JOB $JOBS 4 "$1" > out/bank-$JOB.jsonl; wc -l out/bank-$JOB.jsonl; exit
fi
# late.sh few "SPECS": players on the judged turns with 5 to 7 tiles in the bag (bank57.tsv.gz knows more values); HALF=0 or 1
# late.sh inner [KEY=VALUE...]: what better play-outs say of the first moves of `widen` there, deal by deal
if [ "$mode" = few ] || [ "$mode" = inner ]; then
  B=tools/lab/bank57.tsv.gz; [ -f $B ] || B=tools/lab/bank.tsv.gz
  gzip -dc $B | awk -F'\t' -v h="${HALF:-}" -v b="${BAGS:-567}" 'index(b, $3) && (h == "" || int($2 / 100) % 2 == h)' > bank.tsv; wc -l bank.tsv
  if [ $mode = few ]; then ./late bank "$LEXFILE" bank.tsv $JOB $JOBS 4 "$1" > out/bank-$JOB.jsonl
  else ./late inner "$LEXFILE" bank.tsv $JOB $JOBS 4 "champion:time=1" "$@" > out/inner-$JOB.jsonl; fi
  wc out/*; exit
fi
# late.sh mid SEED GAMES SECS "SPECS" [KEY=VALUE...]: a random turn with 8 to 20 tiles in the bag of each game, and players on them
# late.sh midbank FILE.tsv.gz "SPECS" [KEY=VALUE...]: players on such turns that were judged before (tools/lab/mid.py adds up); HALF=0 or 1: even or odd games
if [ "$mode" = mid ]; then
  ./late mid "$LEXFILE" $1 $2 $JOB $JOBS 4 $3 0 ${@:5} > out/mid-$JOB.tsv; wc -l out/mid-$JOB.tsv
  ./late bank "$LEXFILE" out/mid-$JOB.tsv 0 1 4 "$4" ${@:5} > out/bank-$JOB.jsonl; wc -l out/bank-$JOB.jsonl; exit
fi
if [ "$mode" = midbank ]; then
  gzip -dc $1 | awk -F'\t' -v h="${HALF:-}" 'h == "" || $2 % 2 == h' > bank.tsv
  ./late bank "$LEXFILE" bank.tsv $JOB $JOBS 4 "$2" ${@:3} > out/bank-$JOB.jsonl; wc -l out/bank-$JOB.jsonl; exit
fi
# late.sh leaves SEED GAMES SECS [deals=48 cands=30]: play-outs and where they stand on the way, and the fit (leaffit.py)
if [ "$mode" = leaves ]; then
  ./late leaves "$LEXFILE" $1 $2 $JOB $JOBS 4 $3 0 ${@:4}; ls -la leaves.*; pip install -q numpy; python3 tools/lab/leaffit.py wm.txt; exit
fi
# late.sh loss PHASE SEED PIECE PIECES SECS [KEY=VALUE...]: PLAYERS="SPEC;..." on random turns of that phase, valued in blocks
if [ "$mode" = loss ]; then ./late loss "$LEXFILE" $2 1000000 $3 $4 4 $5 0 only=$1 ${@:6} > out/loss-$1-$3.jsonl; wc -l out/loss-$1-$3.jsonl; exit; fi
if [ "$mode" = phases ]; then ./late phases "$LEXFILE" $1 $2 $JOB $3 4 $4 0 ${@:5} > out/phases-$JOB.jsonl; wc -l out/phases-$JOB.jsonl; exit; fi
if [ "$mode" = fit ]; then ./late fit "$LEXFILE" $1 $2 $JOB $3 4 $4 0 ${@:5} > out/fit-$JOB.jsonl; wc -l out/fit-$JOB.jsonl; exit; fi
if [ "$mode" != run ]; then ./late $mode "$LEXFILE" "$@" | tee out/$mode.txt; exit; fi
piece=$((JOB + ${FROM:-0}))
./late run "$LEXFILE" $1 $2 $piece $3 4 $4 $5 ${@:6} > out/late-$piece.jsonl
wc -l out/late-$piece.jsonl
