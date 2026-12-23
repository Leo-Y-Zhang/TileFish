#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Speed race: Tilefish, MAGPIE and Macondo at the same tasks on this machine, in turn (tools/race/README.md).
#   bash tools/race/run.sh [all|quick]        (Linux, x86-64; from the root of the repository)
# Needs git, g++, clang 15 or newer with llvm-profdata, make, curl, python3 and 16 GB of memory; everything else is
# fetched, pinned.  Results: race/results.tsv, one line a measurement, and the table that tools/race/table.py makes of them.
set -euo pipefail
MODE=${1:-all}
ROUNDS=3; ROLLOUTS=1000; LIMITS="100 1000"; TRUTH=20000; SHARE=1
if [ "$MODE" = quick ]; then ROUNDS=1; ROLLOUTS=200; TRUTH=2000; SHARE=8; fi # to see that everything runs
MAGPIE_AT=a855897a74b7 MACONDO_AT=47c8c952c477
ENDGAMES_AT=${ENDGAMES_AT:-7ed66e51cf80} # the commit with the study's endgames and the new endgame solver
HERE=$PWD; R=$HERE/race; M=${MAGPIE_DIR:-$HOME/MAGPIE}; Z=${MACONDO_DIR:-$HOME/macondo}; ZD=$HOME/macondo-data
mkdir -p "$R/eg" "$R/check" "$R/same"

echo "== build"
sh tools/research-lexicon.sh CSW24
git checkout -q -- CSW24.klv2 # Tilefish's own leave values again, not MAGPIE's
git show "$ENDGAMES_AT:tilefish.cpp" > "$R/tilefish-endgame.cpp"
F="-O3 -march=native -std=c++17 -pthread" # as in build.sh
g++ $F tools/race/race_tilefish.cpp -o "$R/tilefish" &
g++ $F -DENGINE="\"$R/tilefish-endgame.cpp\"" tools/race/race_tilefish.cpp -o "$R/tilefish-endgame" &
wait
[ -d "$M" ] || { git clone -q https://github.com/jvc56/MAGPIE.git "$M"; git -C "$M" checkout -q $MAGPIE_AT; }
if [ ! -x "$M/bin/magpie_bot" ]; then
  V=$(clang --version | sed -n '1s/.*version \([0-9]*\).*/\1/p')
  command -v llvm-profdata "llvm-profdata-$V" > /dev/null || { sudo apt-get update -qq; sudo apt-get install -y -qq "llvm-$V" > /dev/null; }
  BOT=$HERE/tools/race/race_magpie.c sh tools/build_magpie_bot_02.sh "$M" CSW24 # its `make release`, with our driver on top
fi
[ -d "$Z" ] || { git clone -q https://github.com/domino14/macondo.git "$Z"; git -C "$Z" checkout -q $MACONDO_AT; }
[ -x "$Z/bin/macondo-zig-bench" ] || sh tools/build_macondo_zig_bot.sh "$Z" "$ZD" CSW24 static
# The second set-up: MAGPIE's leave values for all three, so that all look for the same plays.
cp CSW24.kwg "$M/data/lexica/CSW24.klv2" "$R/same/"
if [ ! -f "$ZD-same/lexica/CSW24.CSW24.zrit" ]; then
  cp -rl "$ZD" "$ZD-same"
  rm "$ZD-same/lexica/CSW24.CSW24.zrit" "$ZD-same/lexica/gaddag/CSW24.klv2"
  cp "$M/data/lexica/CSW24.klv2" "$ZD-same/lexica/gaddag/"
  printf '%s\n' "setoption name DataPath value $ZD-same" "setoption name RackTables value true" \
    "position cgp 15/15/15/15/15/15/15/15/15/15/15/15/15/15/15 AEINRST/ 0/0 0 -lex CSW24" "go gen" quit | "$Z/bin/macondo-zig"
  ls -l "$ZD-same/lexica/CSW24.CSW24.zrit"
fi

echo "== positions"
if [ -f tools/lab/eg_positions.tsv.gz ]; then cat tools/lab/eg_positions.tsv.gz; else git show "$ENDGAMES_AT:tools/lab/eg_positions.tsv.gz"; fi |
  gzip -dc > "$R/eg_positions.tsv"
"$R/tilefish" positions CSW24.kwg "$R/eg_positions.tsv" "$R"
if [ $SHARE -gt 1 ]; then awk "NR % $SHARE == 1" "$R/endgame.cgp" > "$R/e" && mv "$R/e" "$R/endgame.cgp"; fi
for f in static-played static-shuffled sim; do sed 's/$/ -lex CSW24/' "$R/$f.cgp" > "$R/$f.macondo"; done
CPU="$(grep -m1 'model name' /proc/cpuinfo | cut -d: -f2 | xargs), $(nproc) threads on $(lscpu | sed -n 's/^Core(s) per socket: *//p') cores"
echo "machine: $CPU"
printf 'machine\t%s\n' "$CPU" > "$R/results.tsv"
printf 'endgames\t%s\n' "$(wc -l < "$R/endgame.cgp")" >> "$R/results.tsv"

# One measurement: task, set-up, engine, threads, then the command; the first word of its last line is the number.
one() {
  local task=$1 setup=$2 engine=$3 threads=$4 line; shift 4
  line=$("$@" 2>&1 | tail -n 1)
  printf '%s\t%s\t%s\t%s\t%s\n' "$task" "$setup" "$engine" "$threads" "$line" | tee -a "$R/results.tsv"
}
magpie() { (cd "$M" && ./bin/magpie_bot "$@" 2>&1 > /dev/null); }
macondo_static() { BENCH_MODE=wmp BENCH_RIT=1 "$Z/bin/macondo-zig-bench" "$R/$1.macondo" 10 "$2" 2>&1 | sed -n 's/.*rounds: //p'; }
macondo_sim() { # its count of nodes a second first
  BENCH_MODE=sim BENCH_RIT=1 BENCH_PLIES=2 BENCH_THREADS=$2 "$Z/bin/macondo-zig-bench" "$R/sim.macondo" "$1" "$3" 2>&1 |
    sed -n 's/^sim .* \([0-9]*\) rollouts, \([0-9.]*\) us.rollout, \([0-9]*\) nodes.s/\3 positions\/s, \1 rollouts, \2 us\/rollout/p'
}

echo "== the same leave values: do all three find plays of the same value? (not timed)"
for x in "static-played 1" "sim 15"; do
  set -- $x
  "$R/tilefish" moves "$R/same/CSW24.kwg" "$R/$1.cgp" "$2" > "$R/check/$1-Tilefish.txt"
  magpie moves "$R/$1.cgp" "$2" 1 -pat none > "$R/check/$1-MAGPIE.txt"
  python3 tools/race/race_macondo.py "$Z/bin/macondo-zig" "$ZD-same" "$R/$1.cgp" moves "$2" > "$R/check/$1-Macondo.txt"
done

for i in $(seq $ROUNDS); do
  echo "== round $i: static play and simulation"
  for setup in own same; do # each engine as it ships; the same leave values, and MAGPIE without its PAT
    if [ $setup = own ]; then kwg=CSW24.kwg pat="" zd=$ZD; else kwg=$R/same/CSW24.kwg pat="-pat none" zd=$ZD-same; fi
    for f in static-shuffled static-played; do
      one $f $setup Tilefish 1 "$R/tilefish" static "$kwg" "$R/$f.cgp" 10
      one $f $setup MAGPIE 1 magpie static "$R/$f.cgp" 10 $pat
      one $f $setup Macondo 1 macondo_static $f "$zd"
    done
    for t in 1 4; do
      one sim $setup Tilefish $t "$R/tilefish" sim "$kwg" "$R/sim.cgp" $ROLLOUTS $t
      one sim $setup MAGPIE $t magpie sim "$R/sim.cgp" $ROLLOUTS $t $pat
      one sim $setup Macondo $t macondo_sim $ROLLOUTS $t "$zd"
    done
  done
done

echo "== endgames: their exact values, by Tilefish's new solver on 4 threads, $((TRUTH / 1000)) s each at most"
"$R/tilefish-endgame" endgame CSW24.kwg "$R/endgame.cgp" $TRUTH 4 > "$R/eg/truth.txt"
for i in $(seq $ROUNDS); do
  for ms in $LIMITS; do for t in 1 4; do
    o=$ms-$t-$i.txt
    "$R/tilefish" endgame CSW24.kwg "$R/endgame.cgp" $ms $t > "$R/eg/Tilefish-$o"
    "$R/tilefish-endgame" endgame CSW24.kwg "$R/endgame.cgp" $ms $t > "$R/eg/Tilefish (new solver)-$o"
    magpie endgame "$R/endgame.cgp" $ms $t > "$R/eg/MAGPIE-$o"
    python3 tools/race/race_macondo.py "$Z/bin/macondo-zig" "$ZD" "$R/endgame.cgp" $ms $t > "$R/eg/Macondo-$o"
    python3 tools/race/race_macondo.py "$Z/bin/macondo-zig" "$ZD" "$R/endgame.cgp" $ms $t "" > "$R/eg/Macondo (at once)-$o"
  done; done
  echo "endgames: round $i done"
done
python3 tools/race/table.py "$R" | tee "$R/table.md"
