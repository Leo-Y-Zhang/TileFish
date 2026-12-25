#!/bin/bash
# Lab: hints and reviews with 2 to 7 tiles in the bag against the champion's move and a slow judge.
#   hints.sh SEED GAMES SECS COMMIT...     job JOB of JOBS; each commit's engine is asked, the judge is always that of 5b06f94
set -e
git show 5b06f94:tilefish.cpp > /tmp/base.cpp
python3 - <<'PY'
s = open("/tmp/base.cpp", encoding="utf-8").read()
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
g++ -O3 -march=native -std=c++17 -pthread -DENGINE='"/tmp/engine.cpp"' tools/lab/late.cpp -o late &
judge=$!
seed=$1; games=$2; secs=$3; shift 3
exes=""
for b in "$@"; do
  n="${b//\//_}"
  git show "$b:tilefish.cpp" > "/tmp/e_$n.cpp"
  g++ -O2 -std=c++17 -pthread "/tmp/e_$n.cpp" -o "tf_$n"
  exes="$exes ./tf_$n"
done
wait $judge
./late positions "$LEXFILE" "$seed" "$games" "$JOB" "$JOBS" | awk -F'\t' -v b="${BAGS:-234567}" 'index(b, $2)' > positions.tsv
wc -l positions.tsv
python3 tools/lab/hints.py "$LEXFILE" "$secs" $exes
