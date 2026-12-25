#!/bin/bash
# Lab: the review of the shared endgame search.   rev93.sh PART       (JOB: 0..JOBS-1)
OLD=442f3d8
mkdir -p out
W=-fno-strict-aliasing
b() { local o=$1; shift; g++ -std=c++17 -pthread "$@" tools/lab/rev93.cpp -o "/tmp/$o" || echo "BUILD FAILED $o"; }
gzip -dc tools/lab/eg_positions.tsv.gz > /tmp/pos.tsv
gzip -dc tools/lab/eg_twoblanks.tsv.gz > /tmp/two.tsv
git show $OLD:tilefish.cpp > /tmp/v_old.cpp 2> /dev/null || { git fetch -q --depth 1 origin $OLD; git show $OLD:tilefish.cpp > /tmp/v_old.cpp; }
r() { local n=$1 lim=$2 e=0 t0=$SECONDS; shift 2; timeout "$lim" "$@" > "out/$n.txt" 2> "out/$n.err" || e=$?
  echo "== $n: exit $e, $((SECONDS - t0)) s, $(grep -c '^BAD' "out/$n.txt") bad, $(grep -c 'ERROR: \|runtime error\|WARNING: Thread' "out/$n.err") reports"; grep '^BAD' "out/$n.txt" | head -5; grep -v '^BAD' "out/$n.txt" | tail -${TAIL:-3}
  grep "SUMMARY\|runtime error" "out/$n.err" | sort | uniq -c | sort -rn | head -5 | cut -c1-250; }
case "$1" in
small)  # against a plain full search, with every place where threads meet slowed down at random
  python3 tools/lab/rev93.py eager chaos
  b eager -O2 -DNEW -DENGINE='"/tmp/v_eager.cpp"' & b chaos -O2 -DNEW -DENGINE='"/tmp/v_chaos.cpp"' & wait
  r eager_small 1500 /tmp/eager small "$LEXFILE" 3000 $((2100 + JOB)) & r chaos_small 1500 /tmp/chaos small "$LEXFILE" 1500 $((2200 + JOB)) & wait
  r chaos_mid 1300 /tmp/chaos mid "$LEXFILE" /tmp/pos.tsv 7 $((JOB + 3)) 300 1 ;;
san)
  python3 tools/lab/rev93.py eager chaos norm
  b tsan -O1 -g -fsanitize=thread -DNEW -DENGINE='"/tmp/v_chaos.cpp"' & b asan -O1 -g -fsanitize=address,undefined -DNEW -DENGINE='"/tmp/v_eager.cpp"' & wait
  b tsann -O1 -g -fsanitize=thread -DNEW -DENGINE='"/tmp/v_norm.cpp"'
  export TSAN_OPTIONS="halt_on_error=0 exitcode=66 history_size=4"
  r tsan_small 1500 /tmp/tsan small "$LEXFILE" 60 $((350 + JOB)) & r asan_small 1500 /tmp/asan small "$LEXFILE" 120 $((450 + JOB)) & wait
  r tsan_mid 1200 /tmp/tsann mid "$LEXFILE" /tmp/pos.tsv 97 $((JOB + 51)) 14 4
  r tsan_time 900 /tmp/tsann time "$LEXFILE" /tmp/two.tsv 40 $((JOB + 2)) 6
  r asan_mid 900 /tmp/asan mid "$LEXFILE" /tmp/pos.tsv 97 $((JOB + 71)) 14 3
  r asan_time 900 /tmp/asan time "$LEXFILE" /tmp/two.tsv 40 $((JOB + 7)) 6 ;;
clock)  # the end by the clock, memory and whole turns, each against the version before
  export TAIL=30
  python3 tools/lab/rev93.py norm
  b new -O3 -march=native -DNEW -DENGINE='"/tmp/v_norm.cpp"' & b old -O3 -march=native -DENGINE='"/tmp/v_old.cpp"' & wait
  r same_new 900 /tmp/new same "$LEXFILE" /tmp/pos.tsv 29 5 60 > /dev/null; r same_old 900 /tmp/old same "$LEXFILE" /tmp/pos.tsv 29 5 60 > /dev/null
  echo "one thread: $(wc -l < out/same_new.txt) results, $(diff out/same_new.txt out/same_old.txt | grep -c '^>') differ from the version before"; diff out/same_new.txt out/same_old.txt | head -6
  r time_new 900 /tmp/new time "$LEXFILE" /tmp/pos.tsv 60 7 35
  r time_old 900 /tmp/old time "$LEXFILE" /tmp/pos.tsv 60 7 35
  r time2_new 900 /tmp/new time "$LEXFILE" /tmp/two.tsv 11 3 30
  r time2_old 900 /tmp/old time "$LEXFILE" /tmp/two.tsv 11 3 30 ;;
fix)  # without the lock for every move at the root
  export TAIL=9
  python3 tools/lab/rev93.py norm; git show 3b161e1:tilefish.cpp > /tmp/v_prev.cpp
  b new -O3 -march=native -DNEW -DENGINE='"/tmp/v_norm.cpp"' & b prev -O3 -march=native -DNEW -DENGINE='"/tmp/v_prev.cpp"' & b old -O3 -march=native -DENGINE='"/tmp/v_old.cpp"' & wait
  for l in 0.02 0.1; do for v in new prev old new prev old; do r longest_$v-$l 600 /tmp/$v longest "$LEXFILE" /tmp/two.tsv 25 $l; done; done ;;
few)  # the system has no more threads
  python3 tools/lab/rev93.py few1 few3 norm
  b few1 -O1 -g -fsanitize=address,undefined -DNEW -DENGINE='"/tmp/v_few1.cpp"' & b few3 -O1 -g -fsanitize=address,undefined -DNEW -DENGINE='"/tmp/v_few3.cpp"' & b norm -O2 -DNEW -DENGINE='"/tmp/v_norm.cpp"' & wait
  r few1_small 400 /tmp/few1 small "$LEXFILE" 120 9 & r few3_small 400 /tmp/few3 small "$LEXFILE" 120 10 & wait
  r few3_mid 400 /tmp/few3 mid "$LEXFILE" /tmp/pos.tsv 61 4 15 2
  # and for real: no more threads than this user has already, and 20 more
  for more in 0 20; do now=$(ps -L -u "$USER" --no-headers | wc -l); (ulimit -u $((now + more + 8)); TAIL=2 r real_$more 300 /tmp/norm mid "$LEXFILE" /tmp/pos.tsv 61 9 15 1); done ;;
key)  # two racks with one number
  python3 tools/lab/rev93.py norm key keyn chaos
  b norm -O2 -DNEW -DENGINE='"/tmp/v_norm.cpp"' & b key -O2 -DNEW -DENGINE='"/tmp/v_key.cpp"' & b keyn -O2 -DNEW -DENGINE='"/tmp/v_keyn.cpp"' & b chaos -O2 -DNEW -DENGINE='"/tmp/v_chaos.cpp"' & wait
  b old -O2 -DENGINE='"/tmp/v_old.cpp"'
  r twins_old 60 /tmp/old twins "$LEXFILE" /tmp/pos.tsv; r twins_new 60 /tmp/norm twins "$LEXFILE" /tmp/pos.tsv; r twins_key 60 /tmp/key twins "$LEXFILE" /tmp/pos.tsv
  r same_new 300 /tmp/norm same "$LEXFILE" /tmp/pos.tsv 29 5 60 > /dev/null; r same_key 300 /tmp/keyn same "$LEXFILE" /tmp/pos.tsv 29 5 60 > /dev/null
  echo "one thread: $(wc -l < out/same_new.txt) results, $(diff out/same_new.txt out/same_key.txt | grep -c '^>') differ with the repair"
 ;;
seeds)  # the seeds of the six bad cases and of the solve that was not finished
  python3 tools/lab/rev93.py key chaos
  b key -O2 -DNEW -DENGINE='"/tmp/v_key.cpp"' & b chaos -O2 -DNEW -DENGINE='"/tmp/v_chaos.cpp"' & wait
  r key_small 900 /tmp/key small "$LEXFILE" 3000 2101 & r chaos_small 900 /tmp/chaos small "$LEXFILE" 1500 2202 & wait; r chaos_small2 900 /tmp/chaos small "$LEXFILE" 1500 2202; grep -h ^OPEN out/*_small*.txt ;;
longest)
  export TAIL=9
  python3 tools/lab/rev93.py norm
  b new -O3 -march=native -DNEW -DENGINE='"/tmp/v_norm.cpp"' & b old -O3 -march=native -DENGINE='"/tmp/v_old.cpp"' & wait
  for l in 0.02 0.1 0.5; do for v in new old new old; do r longest_$v-$l 600 /tmp/$v longest "$LEXFILE" /tmp/two.tsv 25 $l; done; done ;;
memory)
  export TAIL=9
  python3 tools/lab/rev93.py norm
  b new -O3 -march=native -DNEW -DENGINE='"/tmp/v_norm.cpp"' & b old -O3 -march=native -DENGINE='"/tmp/v_old.cpp"' & wait
  for t in 8 64; do for v in new old; do r loop_two_$v$t 600 /tmp/$v loop "$LEXFILE" /tmp/two.tsv 338 $t 0.3; r loop_$v$t 600 /tmp/$v loop "$LEXFILE" /tmp/pos.tsv 1600 $t 0.05; done; done ;;
turns)
  python3 tools/lab/rev93.py norm
  b new -O3 -march=native -DNEW -DENGINE='"/tmp/v_norm.cpp"' & b old -O3 -march=native -DENGINE='"/tmp/v_old.cpp"' & wait
  for v in new old; do r turns_$v-1-1 900 /tmp/$v turns "$LEXFILE" 1 1 100; r turns_$v-2.9-1 900 /tmp/$v turns "$LEXFILE" 2.9 1 60; r turns_$v-0.25-4 900 /tmp/$v turns "$LEXFILE" 0.25 4 200
    r turns_$v-0.7-4 900 /tmp/$v turns "$LEXFILE" 0.7 4 120; r turns_$v-0.02-64 900 /tmp/$v turns "$LEXFILE" 0.02 64 200; done ;;
busy)  # more threads than processors
  python3 tools/lab/rev93.py norm
  b new -O3 -march=native -DNEW -DENGINE='"/tmp/v_norm.cpp"' & b old -O3 -march=native -DENGINE='"/tmp/v_old.cpp"' & wait
  for x in "0.125 8" "0.2 8" "0.0625 16" "0.1 16" "0.375 8"; do for v in new old; do r turns_$v-${x/ /-} 600 /tmp/$v turns "$LEXFILE" $x 300; done; done ;;
mutants)  # what does the self-test notice?  Every JOBS-th fault here, one after the other
  python3 tools/lab/rev93.py
  k=0; mine=()
  for f in /tmp/v_norm.cpp /tmp/v_m*.cpp; do [ $((k++ % JOBS)) = "$JOB" ] && mine+=("$(basename "$f" .cpp)"); done
  for n in "${mine[@]}"; do g++ -O2 -std=c++17 -pthread /tmp/$n.cpp -o /tmp/$n & done; wait
  for n in "${mine[@]}"; do
    e=0; t0=$SECONDS; timeout 500 /tmp/$n --lexicon ENABLE.txt --threads 2 "selftest quick" > out/$n.txt 2>&1 || e=$?
    echo "== $n: exit $e, $((SECONDS - t0)) s, $(grep -c FAIL out/$n.txt) failed"; grep FAIL out/$n.txt | cut -c1-260; grep "2, 3 and 4 threads\|cut off by the clock" out/$n.txt | cut -c1-200
  done ;;
notice)  # do my own tests notice the faults?  Every JOBS-th of them here
  CHAOS=1 python3 tools/lab/rev93.py
  k=0; mine=()
  for f in /tmp/v_chaos.cpp /tmp/v_m0*.cpp /tmp/v_m1[0-5]*.cpp; do [ $((k++ % JOBS)) = "$JOB" ] && mine+=("$(basename "$f" .cpp)"); done
  for n in "${mine[@]}"; do b $n -O2 -DNEW -DENGINE="\"/tmp/$n.cpp\"" & while [ "$(jobs -rp | wc -l)" -ge 4 ]; do wait -n; done; done; wait
  export TAIL=1
  for n in "${mine[@]}"; do echo; echo "######## $n"
    r ${n}_small 200 /tmp/$n small "$LEXFILE" 250 77; r ${n}_mid 200 /tmp/$n mid "$LEXFILE" /tmp/pos.tsv 37 5 25 1; r ${n}_cut 200 /tmp/$n cut "$LEXFILE" /tmp/pos.tsv 23 6 60 40; done 2>&1 | cut -c1-230 ;;
guard)  # the same faults, with a self-test that cuts solves off
  GUARD=1 python3 tools/lab/rev93.py
  k=0; mine=()
  for f in ${FAULTS:-/tmp/v_norm.cpp /tmp/v_m0*.cpp /tmp/v_m1[0-5]*.cpp}; do [ $((k++ % JOBS)) = "$JOB" ] && mine+=("$(basename "$f" .cpp)"); done
  for n in "${mine[@]}"; do g++ -O2 -std=c++17 -pthread -Wall -Werror /tmp/$n.cpp -o /tmp/$n & done; wait
  for n in "${mine[@]}"; do
    e=0; t0=$SECONDS; timeout 500 /tmp/$n --lexicon ENABLE.txt --threads 2 "selftest quick" > out/$n.txt 2>&1 || e=$?
    echo "== $n: exit $e, $((SECONDS - t0)) s"; grep "FAIL \|cut off by the clock" out/$n.txt | cut -c1-200
  done ;;
cut)
  python3 tools/lab/rev93.py norm chaos eager
  for v in norm chaos eager; do b $v -O2 -DNEW -DENGINE="\"/tmp/v_$v.cpp\"" & done; wait
  for v in norm chaos eager; do r cut_$v 700 /tmp/$v cut "$LEXFILE" /tmp/pos.tsv 7 $((JOB + 4)) 320 60 200; done
  r cut_two 700 /tmp/norm cut "$LEXFILE" /tmp/two.tsv 3 $((JOB % 3)) 110 60 150 ;;
web)  # job 0 and 1: ENABLE and CSW24 with eight threads, whole ends of games; and many solves in one process
  git clone -q --depth 1 https://github.com/emscripten-core/emsdk.git /tmp/emsdk
  (cd /tmp/emsdk && ./emsdk install 6.0.11 > /dev/null 2>&1 && ./emsdk activate 6.0.11 > /dev/null 2>&1)
  . /tmp/emsdk/emsdk_env.sh > /dev/null 2>&1
  sh web/build.sh > out/build.txt 2>&1 || { tail -30 out/build.txt; exit 1; }
  l=(ENABLE CSW24); export LIST=${l[$JOB]}
  if [ $LIST = CSW24 ]; then sh tools/research-lexicon.sh CSW24 > /dev/null; cp CSW24.kwg web/dist/data/; fi
  timeout 1500 node tools/lab/rev93_web.js web/dist /tmp/two.tsv /tmp/pos.tsv 8 2>&1 | cut -c1-300
  timeout 1500 node tools/lab/heap.js web/dist 6 2 8 $((501 + 100 * JOB)) 2>&1 | cut -c1-330 ;;
esac
true
