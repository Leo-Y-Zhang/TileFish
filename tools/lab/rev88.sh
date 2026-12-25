#!/bin/bash
# Lab: runs tools/lab/rev88.cpp and rev88_cli.py.   rev88.sh times | checks | web | mutants
git show af5312b:tilefish.cpp > /tmp/old.cpp
cp tilefish.cpp /tmp/new.cpp
b() { g++ -std=c++17 -pthread "$@"; }
three() {  # NAME BINARY ARGS, in which @ stands for the seed
  local name=$1 bin=$2; shift 2
  for s in 1 2 3; do "./$bin" "$LEXFILE" "${@/@/${s}000}" > "out/$name-$s.txt" 2>&1 & done; wait
  echo "=== $name"; cat out/$name-?.txt | grep -v "^!\|^    " | cut -c1-230
  cat out/$name-?.txt | grep -A1 "^!" | head -${SHOW:-24} | cut -c1-420
}
if [ "$1" = times ]; then
  b -O3 -DENGINE='"/tmp/new.cpp"' tools/lab/rev88.cpp -o new & b -O3 -DENGINE='"/tmp/old.cpp"' tools/lab/rev88.cpp -o old & wait
  three one-second new time champion:time=1 1 @ 4 game,five,blanks_opp,blanks_me,blank_each,junk,kinds 2,3,4,6
  three one-second-old old time champion:time=1 1 @ 3 game,blanks_opp,blanks_me,junk 2,3,4,6
  three three new time champion:time=2.85 1 @ 3 game,blanks_opp,blanks_me,junk 4
  three tenth new time champion:time=0.1 1 @ 8 game,blanks_opp,blanks_me,junk,kinds 2,4,6,7
  three tenth-old old time champion:time=0.1 1 @ 8 game,blanks_opp,blanks_me,junk,kinds 2,4,6,7
  three thousandth new time champion:time=0.001 1 @ 8 game,blanks_opp,blanks_me,junk,kinds 2,4,6,7
  three thousandth-old old time champion:time=0.001 1 @ 8 game,blanks_opp,blanks_me,junk,kinds 2,4,6,7
  three stop new stop champion:time=12 1 @ 10 game,blanks_opp,blanks_me,junk 2,3,4,6
  three stop-old old stop champion:time=12 1 @ 10 game,blanks_opp,blanks_me,junk 2,3,4,6
  for t in 4 256; do
    ./new "$LEXFILE" time champion:time=1 $t 1 5 game,blanks_opp,blanks_me 2,3,4,6 > out/t$t.txt 2>&1; echo "=== $t threads"; cut -c1-300 out/t$t.txt
  done
elif [ "$1" = memory ]; then
  b -O2 /tmp/new.cpp -o tf_new & b -O2 /tmp/old.cpp -o tf_old & b -O2 -DENGINE='"/tmp/new.cpp"' tools/lab/rev88.cpp -o new & wait
  for v in old new; do echo "=== siu, stopped early: $v"; python3 -X utf8 tools/lab/rev88_cli.py ./tf_$v siu 100 | grep -A6 "no iterations\|searches stopped" | cut -c1-200; done
  ./new ENABLE.txt list champion 1 7000 12 blanks_me 4,6 | cut -d' ' -f3- > out/blanks.txt
  for v in old new; do for s in 0.001 0.03 0.1; do
    n=0; k=0; while read -r at; do k=$((k + 1)); ./tf_$v --quiet --lexicon ENABLE.txt "cgp $at; go $s" > out/one.txt 2>&1
      grep -q "on 0 draws\|^simulated 0 " out/one.txt && { n=$((n + 1)); cp out/one.txt out/zero-$v-$s.txt; }; done < out/blanks.txt
    echo "=== $v, go $s, both blanks on the rack: $n of $k with 0 draws"
  done; done
  for f in out/zero-new-*.txt; do echo "$f"; grep -A7 "legal plays" $f | cut -c1-160; done
  b -O3 -DENGINE='"/tmp/new.cpp"' tools/lab/rev88.cpp -o new & b -O3 -DENGINE='"/tmp/old.cpp"' tools/lab/rev88.cpp -o old & wait
  free -m | head -2
  for t in 1 8 32 64 128 256; do
    for v in old new; do for bag in 1 3; do
      echo "=== $v, $t threads, $bag in the bag, 1 s a turn"
      timeout 200 ./$v ENABLE.txt memory champion:time=1 $t 1 10 blanks_me $bag 2>&1 | tail -4
    done; done
  done
  for v in old new; do echo "=== $v, 256 threads, a whole ending: 6, 4, 3, 2, 1"; timeout 300 ./$v ENABLE.txt memory champion:time=1 256 1 5 game,blanks_opp 6,4,3,2,1 2>&1 | grep "turn 5\|STOP"; done
elif [ "$1" = lists ]; then  # the other word lists, with every check of the compiler, and random stops
  b -O1 -g -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all -DENGINE='"/tmp/new.cpp"' tools/lab/rev88.cpp -o asan
  for l in "$LEXFILE" OXENDICT.txt CEL.txt; do
    (timeout 420 ./asan $l time champion:time=1 3 31 3 game,five,blanks_opp,blanks_me,junk,kinds 2,3,4,5,7 > out/list-$(basename $l).txt 2>&1; echo "$l exit $?" >> out/list-$(basename $l).txt) &
  done; wait
  for f in out/list-*.txt; do echo "== $f"; grep "exit\|broke\|ERROR\|runtime error" $f; grep "^!" $f | cut -c1-200 | head -5; done
  for l in "$LEXFILE" OXENDICT.txt CEL.txt; do
    (timeout 300 ./asan $l stop champion:time=12 2 41 6 game,blanks_me,junk,kinds 2,3,4,7 > out/stop-$(basename $l).txt 2>&1; echo "$l exit $?" >> out/stop-$(basename $l).txt) &
  done; wait
  for f in out/stop-*.txt; do echo "== $f"; grep "exit\|broke\|ERROR\|runtime error" $f; grep "^!" $f | cut -c1-200 | head -5; done
elif [ "$1" = again ]; then
  b -O2 -DENGINE='"/tmp/new.cpp"' tools/lab/rev88.cpp -o new
  b -O3 -march=native /tmp/new.cpp -o tf_new & b -O3 -march=native /tmp/old.cpp -o tf_old & wait
  for kind in game blanks_me; do
    at=$(./new ENABLE.txt list champion 1 9000 1 $kind 6 | cut -d' ' -f3-)
    for s in 20 80; do for v in old new; do
      /usr/bin/time -f "memory $v $kind go $s with 4 threads: %M KB, %e s" ./tf_$v --lexicon ENABLE.txt --threads 4 "cgp $at; go $s" 2>&1 | grep "memory\|legal plays\|simulated"
    done; done
  done
  ./new ENABLE.txt list champion 1 7000 12 blanks_me 4,6 | cut -d' ' -f3- > out/blanks.txt
  for v in old new; do for s in 0.001 0.03 0.1; do
    n=0; k=0; while read -r at; do k=$((k + 1)); ./tf_$v --quiet --lexicon ENABLE.txt "cgp $at; go $s" > out/one.txt 2>&1
      grep -q "on 0 draws\|^simulated 0 " out/one.txt && { n=$((n + 1)); cp out/one.txt out/zero-$v-$s.txt; }; done < out/blanks.txt
    echo "=== $v, go $s, both blanks on the rack: $n of $k with 0 draws"
  done; done
  for f in out/zero-new-*.txt; do echo "$f"; grep -A7 "legal plays" $f | cut -c1-160; done
  b -O3 -DENGINE='"/tmp/new.cpp"' tools/lab/rev88.cpp -o new & b -O3 -DENGINE='"/tmp/old.cpp"' tools/lab/rev88.cpp -o old & wait
elif [ "$1" = heap ]; then
  git clone -q --depth 1 https://github.com/emscripten-core/emsdk.git /tmp/emsdk
  (cd /tmp/emsdk && ./emsdk install 6.0.11 > /dev/null && ./emsdk activate 6.0.11 > /dev/null)
  . /tmp/emsdk/emsdk_env.sh > /dev/null 2>&1
  git worktree add -q /tmp/oldtree af5312b
  (cd /tmp/oldtree && sh web/build.sh > /tmp/build-old.txt 2>&1) & sh web/build.sh > out/build.txt 2>&1; wait
  for v in new old; do
    d=web/dist; [ $v = old ] && d=/tmp/oldtree/web/dist
    echo "=== $v: 8 threads, 5 s a turn, as the page's champion"; timeout 900 node tools/lab/rev88_heap.js $d 7 5 8 11 2>&1 | tee out/heap-$v.txt | cut -c1-420
  done
elif [ "$1" = heap2 ]; then
  git clone -q --depth 1 https://github.com/emscripten-core/emsdk.git /tmp/emsdk
  (cd /tmp/emsdk && ./emsdk install 6.0.11 > /dev/null && ./emsdk activate 6.0.11 > /dev/null)
  . /tmp/emsdk/emsdk_env.sh > /dev/null 2>&1
  git worktree add -q /tmp/oldtree af5312b
  git worktree add -q /tmp/lesstree HEAD
  sed -i 's/MAX_PLAYS = (size_t)1 << 19;/MAX_PLAYS = (size_t)1 << 17;/' /tmp/lesstree/tilefish.cpp; grep -c "MAX_PLAYS = (size_t)1 << 17" /tmp/lesstree/tilefish.cpp
  (cd /tmp/lesstree && sh web/build.sh > /tmp/build-less.txt 2>&1) &
  (cd /tmp/oldtree && sh web/build.sh > /tmp/build-old.txt 2>&1) & sh web/build.sh > out/build.txt 2>&1; wait
  for v in new old less; do
    d=web/dist; [ $v = old ] && d=/tmp/oldtree/web/dist; [ $v = less ] && d=/tmp/lesstree/web/dist
    echo "=== $v: 8 threads, 5 s a turn, as the page's champion"; timeout 900 node tools/lab/rev88_heap.js $d 9 5 8 ${SEED:-101} 2>&1 | tee out/heap-$v.txt | cut -c1-420
  done
elif [ "$1" = repair ]; then  # two repairs tried: the engine made anew for each game (job 0), twice the memory (job 1)
  git clone -q --depth 1 https://github.com/emscripten-core/emsdk.git /tmp/emsdk
  (cd /tmp/emsdk && ./emsdk install 6.0.11 > /dev/null && ./emsdk activate 6.0.11 > /dev/null)
  . /tmp/emsdk/emsdk_env.sh > /dev/null 2>&1
  if [ "$JOB" = 0 ]; then
    python3 - <<'PY'
s = open("tilefish.cpp", encoding="utf-8").read()
a = """      if (!args.empty()) rng.seed_with(std::strtoull(args[0].c_str(), nullptr, 10));\n      game.reset(rng);\n"""
assert s.count(a) == 1
open("tilefish.cpp", "w", encoding="utf-8").write(s.replace(a, a.replace("      game.reset(rng);", "      engine.reset();\n      game.reset(rng);")))
PY
  else sed -i 's/MAXIMUM_MEMORY=1GB/MAXIMUM_MEMORY=2GB/' web/build.sh; fi
  git diff --stat
  sh web/build.sh > out/build.txt 2>&1 || { tail -30 out/build.txt; exit 1; }
  for s in 101 11; do echo "=== repair $JOB, games from $s"; timeout 420 node tools/lab/rev88_heap.js web/dist 8 5 8 $s 2>&1 | tee out/heap-$s.txt | cut -c1-420; done
elif [ "$1" = web ]; then
  git clone -q --depth 1 https://github.com/emscripten-core/emsdk.git /tmp/emsdk
  (cd /tmp/emsdk && ./emsdk install 6.0.11 > /dev/null && ./emsdk activate 6.0.11 > /dev/null)
  . /tmp/emsdk/emsdk_env.sh > /dev/null 2>&1
  b -O2 -DENGINE='"/tmp/new.cpp"' tools/lab/rev88.cpp -o new &
  sh web/build.sh > out/build.txt 2>&1 || { tail -30 out/build.txt; exit 1; }
  wait
  ./new ENABLE.txt list champion 1 5000 4 game,blanks_opp,blanks_me,junk,kinds 2,3,4,6 > out/positions.txt; wc -l out/positions.txt
  node tools/lab/rev88_web.js out/positions.txt 2>&1 | tee out/web.txt | tail -90
  b -O3 -march=native /tmp/new.cpp -o tf_new & b -O3 -march=native /tmp/old.cpp -o tf_old & wait
  for kind in game blanks_me; do
    at=$(./new ENABLE.txt list champion 1 9000 1 $kind 6 | cut -d' ' -f3-)
    for s in 20 100; do for v in old new; do
      /usr/bin/time -f "memory $v $kind go $s with 4 threads: %M KB, %e s" ./tf_$v --lexicon ENABLE.txt --threads 4 "cgp $at; go $s" 2>&1 | grep "memory\|legal plays\|simulated"
    done; done
  done
elif [ "$1" = mutants ]; then
  python3 -m venv /tmp/venv > /dev/null; /tmp/venv/bin/pip install -q pytest; export PATH=/tmp/venv/bin:$PATH
  mkdir -p /tmp/tests
  if [ "$JOB" = 0 ]; then
    for f in tools/selfplay.cpp tools/nnstudy.cpp tools/allocstudy.cpp; do
      (b -O2 -Wall -Werror $f -o /tmp/$(basename $f .cpp) > out/build-$(basename $f .cpp).txt 2>&1; echo "build $f: exit $?") &
    done; wait
  fi
  for f in test_output test_siu; do git show origin/few-tiles-engine:tools/$f.py > /tmp/tests/$f.py; done
  TESTS=/tmp/tests python3 -X utf8 tools/lab/rev88_mutants.py $JOB $JOBS
else
  b -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -DENGINE='"/tmp/new.cpp"' tools/lab/rev88.cpp -o asan &
  b -O1 -g -fsanitize=thread -DENGINE='"/tmp/new.cpp"' tools/lab/rev88.cpp -o tsan &
  b -O2 tilefish.cpp -o tilefish &
  b -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all tilefish.cpp -o tilefish-asan &
  wait
  python3 -X utf8 tools/lab/rev88_cli.py ./tilefish table > out/table.txt 2>&1; cat out/table.txt
  python3 -X utf8 tools/lab/rev88_cli.py ./tilefish siu 120 > out/siu.txt 2>&1; cat out/siu.txt
  python3 -X utf8 tools/lab/rev88_cli.py ./tilefish-asan siu 60 > out/siu-asan.txt 2>&1; tail -25 out/siu-asan.txt
  (timeout 900 ./asan "$LEXFILE" time champion:time=1.5 2 7 4 game,five,blanks_opp,blanks_me,junk,kinds 2,3,4,5,6,7 > out/asan.txt 2>&1; echo "asan exit $?" >> out/asan.txt) &
  (timeout 900 ./tsan "$LEXFILE" time champion:time=1.5 4 9 3 game,blanks_opp,junk,kinds 2,3,4,6 > out/tsan.txt 2>&1; echo "tsan exit $?" >> out/tsan.txt) &
  wait
  for f in asan tsan; do echo "=== $f"; grep -v "^!\|^    /\|^   *15\|TOOK" out/$f.txt | tail -40 | cut -c1-300; grep -c "WARNING: ThreadSan" out/$f.txt; done
  timeout 600 ./asan "$LEXFILE" stop champion:time=12 3 77 5 game,blanks_me,junk 2,3,4,6 > out/asan-stop.txt 2>&1; echo "asan stop exit $?"; tail -3 out/asan-stop.txt | cut -c1-300
fi
exit 0
