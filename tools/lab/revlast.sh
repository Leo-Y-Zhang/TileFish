#!/bin/bash
# Lab: a review of the last version.  JOB 0: every search with threads that the system "refuses"; 1: the system really
# refuses; 2: do the new checks fail when they should; 3: what report, version and the reading of lists say
mkdir -p out; set +e
F="-O2 -std=c++17 -pthread"
FEW="15/3Q7U3/3U2TAURINE2/1CHANSONS2W3/2AI6JO3/DIRL1PO3IN3/E1D2EF3V4/F1I2p1TRAIK3/O1L2T4E4/ABy1PIT2BRIG2/ME1MOZELLE5/1GRADE1O1NOH3/WE3R1V7/AT5E7/G14"
OPEN="15/15/15/15/15/15/15/5CAT7/15/15/15/15/15/15/15 AEINRST/ 5/0 0"
case "$JOB" in
0)
  python3 - <<'PY'
s = open("tilefish.cpp", encoding="utf-8").read()
a = "inline int g_most_threads = 1 << 30;"; b = "    g_most_threads = 1 << 30;\n"
assert s.count(a) == 1 and s.count(b) == 1
s = s.replace(a, 'inline const int g_most_env = std::getenv("TF_MOST") ? std::atoi(std::getenv("TF_MOST")) : 1 << 30;\ninline int g_most_threads = g_most_env;')
s = s.replace(b, "    g_most_threads = g_most_env;\n")
open("tilefish.cpp", "w", encoding="utf-8").write(s)
PY
  g++ $F tilefish.cpp -o tilefish || exit 1; g++ $F tools/endgame_check.cpp -o ec
  for most in 0 1 2; do
    export TF_MOST=$most
    ./tilefish --threads 4 "selftest quick" > out/st$most.txt 2>&1; echo "== most $most: self-test on 4 threads: exit $?"; grep -i "fail" out/st$most.txt | head -5; tail -1 out/st$most.txt
    ./ec ENABLE.txt 20 3 > out/ec$most.txt 2>&1; echo "== most $most: endgame_check: exit $?"; tail -1 out/ec$most.txt
    python3 tools/test_output.py ./tilefish > out/to$most.txt 2>&1; echo "== most $most: test_output: exit $?"; tail -1 out/to$most.txt
  done
  # the same work with a fixed seed and number of iterations on 4 threads: all given, none, one, two
  for most in 1000 1001 0 1 2; do
    printf '%s\n' "player champion:iters=600,time=100000,seed=7,inf=0" "cgp $OPEN" "go json" "cgp $FEW ENOSTXY/ 356/378 0" "go json" \
      "player champion:iters=600,time=100000,seed=7,inf=0,wide=0" "go json" "player champion:iters=600,time=100000,seed=7,inf=0,halve=1" "cgp $OPEN" "go json" quit |
      TF_MOST=$most ./tilefish --quiet --threads 4 --lexicon ENABLE.txt | grep '^{' | sed -E 's/"(seconds|nps)":[0-9.e+-]*//g; s/"t":\{[^}]*\}//g' > out/same$most.txt
    echo "most $most: $(wc -l < out/same$most.txt) answers, $(md5sum < out/same$most.txt)"
  done
  diff out/same1000.txt out/same0.txt | cut -c1-600 | head -6
  ;;
1)
  g++ $F tilefish.cpp -o tilefish || exit 1
  ./tilefish "savekwg e.kwg" > /dev/null
  cat > n.cpp <<'C'
#include <pthread.h>
#include <cstdio>
#include <unistd.h>
static void* f(void*) { pause(); return nullptr; }
int main() { int n = 0; pthread_t t; while (n < 100 && !pthread_create(&t, nullptr, f, nullptr)) ++n; printf("%d\n", n); fflush(stdout); _exit(0); }
C
  g++ -O1 -pthread n.cpp -o nthreads
  me=$(id -un)
  for extra in 2 3 4 6; do
    lim=$(($(ps -L -u "$me" --no-headers | wc -l) + extra))
    echo "== limit $lim: a program gets $(bash -c "ulimit -u $lim; exec ./nthreads") more threads"
    one() { bash -c "ulimit -u $lim; exec ./tilefish --threads $1 --lexicon $2 \"$3\"" > a.txt 2>&1; e=$?; echo "exit $e  $1 threads, $2, ${3:0:40}, $(grep -c . a.txt) lines"; [ $e = 0 ] || tail -3 a.txt; }
    one 8 ENABLE.txt "player champion:time=2;cgp $OPEN;go"
    one 8 ENABLE.txt "player champion:time=3;cgp $FEW ENOSTXY/ 356/378 0;go"
    one 8 e.kwg "player champion:time=2;cgp $OPEN;go"
    one 1 e.kwg "cgp $OPEN;gen 1"
    { printf 'siu\nposition cgp %s\ngo movetime 1000\n' "$OPEN"; sleep 3; echo quit; } > siu.txt
    bash -c "ulimit -u $lim; exec ./tilefish --threads 8 siu < siu.txt" > a.txt 2>&1; echo "exit $?  siu"; tail -2 a.txt | cut -c1-200
  done
  ;;
2)
  python3 -m venv /tmp/venv && /tmp/venv/bin/pip install --quiet pytest pyyaml
  /tmp/venv/bin/python tools/lab/revlast.py
  ;;
3)
  g++ $F tilefish.cpp -o tilefish || exit 1
  here=$PWD; D="/tmp/Jane Doe/private folder"; mkdir -p "$D"; cp ENABLE.txt "$D/my list.v2.txt"; cp ENABLE.txt "$D/NWL2023.txt"; cp ENABLE.txt '/tmp/C:\Users\jane\words.txt'
  for l in "$D/my list.v2.txt" "$D/NWL2023.txt" '/tmp/C:\Users\jane\words.txt'; do echo "== $l"; ./tilefish --quiet --threads 2 --lexicon "$l" "report"; done
  echo "== a position, then report"; printf '%s\n' "cgp $OPEN" "report" "version" quit | ./tilefish --quiet
  echo "== no list"; mkdir -p /tmp/e2; cp tilefish /tmp/e2/; (cd /tmp/e2 && ./tilefish "report"; ./tilefish --version; ./tilefish -V; ./tilefish version; echo "exit $?")
  printf '\xef\xbb\xbf# a comment\nAA\nAB\n' > /tmp/b1.txt; printf '\xef\xbb\xbf\r\nAA\r\nAB\r\n' > /tmp/b2.txt; printf '\xef\xbb\xbf' > /tmp/b3.txt; printf '\xef\xbb\xbfAA\nAB\nAD\n' > /tmp/b4.txt
  python3 -c "open('/tmp/b5.txt', 'wb').write('AA\nAB\nAD\n'.encode('utf-16'))"
  for b in 1 2 3 4 5; do ./tilefish --lexicon /tmp/b$b.txt "lexicon" | tail -2 | tr '\n' ' '; echo; done
  for x in CSW24 NWL23; do
    sh tools/research-lexicon.sh $x > /dev/null 2>&1; ./tilefish --threads 2 --lexicon $x.kwg quit | grep -E "^lexicon|^note|leave|win model"
    y=${x%??}20${x#???}; cp $x.kwg /tmp/$y.kwg; ./tilefish --threads 2 --lexicon /tmp/$y.kwg quit | grep -E "^lexicon|^note|leave|win model"
  done
  ./tilefish --lexicon ENABLE.txt "benchsim 0 1 3000" | grep -o "checksum.*"
  ;;
esac
true
