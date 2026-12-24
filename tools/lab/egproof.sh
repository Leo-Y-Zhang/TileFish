#!/bin/bash
# Lab: the endgame solver on several threads, in parts so that each run is short.   egproof.sh PART... [REF]
#   one: seed 134 again and again; stress: 200 endgames; stop: ended at any moment; small: tiny tables; mutants; san: sanitizers; web
mkdir -p out
B=${REF:-origin/endgame-threads-2}
git show $B:tilefish.cpp > tilefish.cpp; echo "$B $(git rev-parse --short $B); $(lscpu | grep 'Model name' | cut -d: -f2 | xargs)"
# trial 3: ALL moves at the root in the wrong order in every iteration but the last
python3 - <<'P'
import re
s = open("tilefish.cpp", encoding="utf-8", newline="").read().replace("\r\n", "\n")
a = re.findall(r"if \(trial_ == 2[^\n]*std::reverse[^\n]*\n", s)
assert len(a) == 1, a
open("/tmp/e.cpp", "w").write(s.replace(a[0], a[0].replace("trial_ == 2", "trial_ >= 2").replace("std::min<size_t>(4,", "std::min<size_t>(trial_ == 3 ? 1u << 30 : 4,")))
P
build() { g++ -O2 -std=c++17 -pthread $3 -DENGINE='"/tmp/e.cpp"' tools/lab/$1.cpp -o $2; }
for part in "$@"; do
  echo "=== $part, $(date +%T)"
  case $part in
  one)
    build egone egone
    ./egone ENABLE.txt 134 "0 2" "1 2 3 4 8 64" 20 60 18 > out/one.txt; grep "^trial\|WRONG\|OPEN\|NOT FIRST" out/one.txt;;
  stress)
    build egone egone
    MOST=200 BRIEF=1 ./egone ENABLE.txt 0-9000 "0 2" "1 2 3 4" 1 60 18 > out/stress.txt; tail -40 out/stress.txt;;
  stop)
    build egstop egstop
    ./egstop ENABLE.txt 1500 1;;
  small)
    build egone egone
    MOST=40 BRIEF=1 ./egone ENABLE.txt 0-9000 "0 2" "1 2 4 8" 1 60 1 | tail -20
    MOST=40 BRIEF=1 ./egone ENABLE.txt 0-9000 "0 2" "1 2 4 8" 1 60 8 | tail -20;;
  san)
    build egone egone_t "-g -O1 -fsanitize=thread" & build egstop egstop_t "-g -O1 -fsanitize=thread" &
    build egone egone_a "-g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all" & build egstop egstop_a "-g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all" &
    wait
    for x in "MOST=10 BRIEF=1 ./egone_t ENABLE.txt 0-900 '0 1 2' '2 4 8' 1 100 18" "./egstop_t ENABLE.txt 150 2" "MOST=20 BRIEF=1 ./egone_a ENABLE.txt 0-900 '0 1 2' '1 2 4 8' 1 100 18" "./egstop_a ENABLE.txt 300 3"; do
      e=0; eval "$x" > out/san.txt 2>&1 || e=$?
      echo "$x: exit $e, $(grep -c 'WARNING: ThreadSanitizer' out/san.txt) warnings, $(grep -c 'ERROR: \|runtime error' out/san.txt) errors"; grep "SUMMARY\|runtime error" out/san.txt | sort | uniq -c | head -5; tail -9 out/san.txt | grep "trial\|solves" | cut -c1-200
    done;;
  esac
done
