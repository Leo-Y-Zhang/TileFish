#!/usr/bin/env bash
# Lab: do two versions of the engine play the same, and are they as fast?   [THIN=n] [TIMES=1] same.sh REF-A REF-B POSITIONS "SPEC;SPEC..." LEXICON...
# Both get a clock that counts work instead of time: 20 microseconds for a best play found, 100 for a list of all plays, 2 for a
# node of the endgame, 1 for each look at the clock.  So searches with a time limit do exactly the same in every run, and any
# difference is one of the engine.
set -e
A=$1 B=$2 N=$3 SPECS=$4; shift 4
mkdir -p out
build() {
  git show "$2:tilefish.cpp" > "/tmp/$1.cpp"
  python3 - "/tmp/$1.cpp" <<'PY'
import sys
s = open(sys.argv[1], encoding="utf-8").read()
def sub(a, b):
    global s
    assert s.count(a) == 1, (s.count(a), a)
    s = s.replace(a, b)
sub("inline double steady_s() {\n  using namespace std::chrono;\n  return duration<double>(steady_clock::now().time_since_epoch()).count();\n",
    "inline long lab_work = 0;\ninline double steady_s() {\n  return 1.0 + 1e-6 * (double)++lab_work;\n")
sub("  return mix64((u64)std::chrono::high_resolution_clock::now().time_since_epoch().count());\n", "  return 12345;\n")
best = "  Move generate_best(const Board& b, const Rack& rack, const EvalCtx& ctx) {\n"
sub(best, best + "    lab_work += 20;\n")
every = "  void generate_all(const Board& b, const Rack& rack, const EvalCtx& ctx, std::vector<Move>& out) {\n"
sub(every, every + "    lab_work += 100;\n")
sub("  bool out_of_time(Worker& w) {\n", "  bool out_of_time(Worker& w) {\n    lab_work += 2;\n")
open(sys.argv[1], "w", encoding="utf-8").write(s)
PY
  g++ -O3 -march=native -std=c++17 -pthread -DENGINE="\"/tmp/$1.cpp\"" tools/lab/same.cpp -o "same_$1"
}
build A "$A" & pa=$!
build B "$B" & pb=$!
wait $pa; wait $pb
for l in "$@"; do
  f=$l.txt
  if [ "$l" = CSW24 ] || [ "$l" = NWL23 ]; then f=$l.kwg; [ -f "$f" ] || sh tools/research-lexicon.sh "$l" > /dev/null; fi
  for k in $(seq "${TIMES:-2}"); do  # both at once, twice
    ./same_A "$f" "${SEED:-77}" "$N" "$SPECS" "${THIN:-1}" > "out/A$k-$l.txt" & pa=$!
    ./same_B "$f" "${SEED:-77}" "$N" "$SPECS" "${THIN:-1}" > "out/B$k-$l.txt" & pb=$!
    wait $pa; wait $pb
  done
  python3 tools/lab/same.py "$l" "out/A1-$l.txt" "out/B1-$l.txt" "out/A$k-$l.txt" "out/B$k-$l.txt"
done
