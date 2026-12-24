#!/bin/bash
# Lab: runs tools/lab/rev88.cpp and rev88_cli.py.   rev88.sh times | checks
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
