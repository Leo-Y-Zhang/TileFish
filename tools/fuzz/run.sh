#!/usr/bin/env bash
# Fuzz every reader of outside data in tilefish.cpp (tools/fuzz/fuzz.cpp) with clang's
# libFuzzer, AddressSanitizer and UndefinedBehaviorSanitizer.  Linux.
#
#   tools/fuzz/run.sh [SECONDS=600] [TARGETS="proto cgp gcg kwg words klv leaves win net"]
#   SRC=other/tilefish.cpp   fuzz that file instead
#   CORPUS=dir               keep the inputs found there, and start from them
#   tools/fuzz/run.sh replay TARGET FILE...   run single inputs and show what they do
#
# First the inputs that broke something once, tools/fuzz/regress/<target>/, are run again.
# Each target gets SECONDS on one core, four targets at a time.  All inputs that break
# something are kept in out/broken/<target>/ and named at the end; the exit code is then 1.
set -euo pipefail
cd "$(dirname "$0")/../.."
SRC=${SRC:-tilefish.cpp}
CXX=${CXX:-clang++}
CORPUS=${CORPUS:-out/corpus}
B=out/fuzz
mkdir -p "$B" "$CORPUS" out/broken

build() {
  # The clock is replaced (see fuzz.cpp); the rest of the engine is the file itself.
  mkdir -p "$B/src"
  sed 's/return duration<double>(steady_clock::now().time_since_epoch()).count();/return ::tf_fuzz_now();/' "$SRC" > "$B/src/tilefish.cpp"
  test "$(grep -c '::tf_fuzz_now()' "$B/src/tilefish.cpp")" = 1 || { echo "the clock of $SRC was not found"; exit 1; }
  $CXX -std=c++17 -O2 -g1 -pthread -fno-omit-frame-pointer -fsanitize=fuzzer,address,undefined,float-cast-overflow \
    -fno-sanitize-recover=all -I "$B/src" tools/fuzz/fuzz.cpp -o "$B/fuzz"
  for t in proto cgp gcg kwg words klv leaves win net; do ln -sf fuzz "$B/fuzz_$t"; done
  $CXX -std=c++17 -O2 -pthread "$SRC" -o "$B/tilefish"
  python3 tools/fuzz/seeds.py "$B/tilefish" ENABLE.txt "$B"
}

export TF_FUZZ_LEX="$PWD/$B/small.txt"
export ASAN_OPTIONS="detect_leaks=1:allocator_may_return_null=0"
export UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=1"
LIMITS="-timeout=60 -report_slow_units=1000 -rss_limit_mb=3500 -malloc_limit_mb=2000"

if [ "${1:-}" = replay ]; then
  test -x "$B/fuzz_$2" || build
  TF_FUZZ_SHOW=1 "$B/fuzz_$2" $LIMITS "${@:3}"
  exit
fi

SECS=${1:-600}
TARGETS=${2:-proto cgp gcg kwg words klv leaves win net}
build

# What has been repaired stays repaired.
again=0
for t in $TARGETS; do
  for f in tools/fuzz/regress/"$t"/*; do
    [ -f "$f" ] || continue
    if timeout 120 "$B/fuzz_$t" $LIMITS "$f" > "$B/last.log" 2>&1; then continue; fi
    again=$((again + 1))
    echo "BROKEN AGAIN $f | $(grep -m1 -E 'runtime error|ROBUSTNESS|ERROR: ' "$B/last.log" | cut -c1-260 || true)"
  done
done

one() {
  t=$1
  case $t in proto) len=1500 ;; cgp) len=400 ;; gcg) len=3000 ;; win | leaves) len=2500 ;; net) len=500 ;; *) len=6000 ;; esac
  mkdir -p "$CORPUS/$t" "out/broken/$t"
  # Fork mode goes on after a failure, so one bug does not hide the next.
  "$B/fuzz_$t" -fork=1 -ignore_crashes=1 -ignore_timeouts=1 -ignore_ooms=1 $LIMITS -max_len=$len -dict="$B/dict.txt" \
    -max_total_time="$SECS" -artifact_prefix="out/broken/$t/" "$CORPUS/$t" "$B/seeds/$t" > "out/fuzz-$t.log" 2>&1 || true
  echo "$t: $(grep -E '^#[0-9]+: cov' "out/fuzz-$t.log" | tail -1)"
  grep -qE '^#[0-9]+: cov' "out/fuzz-$t.log" || { echo "$t: DID NOT RUN"; tail -20 "out/fuzz-$t.log"; touch "out/broken/$t/did-not-run"; }
}
export -f one
export B CORPUS SECS LIMITS
echo "$TARGETS" | tr ' ' '\n' | xargs -P 4 -I{} bash -c 'one {}'

# What broke, one line for each input: the report and where it happened.
bad=0
for t in $TARGETS; do
  here=0
  for f in out/broken/"$t"/*; do
    [ -f "$f" ] || continue
    bad=$((bad + 1))
    here=$((here + 1))
    [ "$here" -le 15 ] || continue
    timeout 60 "$B/fuzz_$t" -timeout=20 -rss_limit_mb=3500 -malloc_limit_mb=2000 "$f" > "$B/last.log" 2>&1 || true
    why=$(grep -m1 -E 'runtime error|ROBUSTNESS|ERROR: ' "$B/last.log" | cut -c1-260 || true)
    at=$(grep -oE 'tilefish.cpp:[0-9]+' "$B/last.log" | uniq | head -4 | tr '\n' ' ' || true)
    echo "BROKEN $f | $why | $at"
  done
done
echo "$bad inputs broke something, $again of the old ones again"
[ "$bad" = 0 ] && [ "$again" = 0 ]
