# Runs what docs/PLAYERS.md and docs/PROGRAMMERS.md tell a reader to type.
set -u
g++ -O3 -march=native -std=c++17 -pthread tilefish.cpp -o tilefish
run() { echo; echo "### $1"; ./tilefish --threads 4 "$1" 2>&1 | cut -c1-190; }
for s in 1 2 3; do ./tilefish --threads 4 "player sim:time=0.3; new $s; auto 60; savegcg g$s.gcg" > a$s.txt 2>&1; tail -3 a$s.txt; done
cat g1.gcg; cp g*.gcg out/
run "quit"
./tilefish --threads 4 "gcg g1.gcg" | head -40
for s in 1 2 3; do run "review g$s.gcg 1" | tail -40; done
run "gcg g1.gcg 5; go 5; unseen; showcgp"
run "gcg g1.gcg 5; gen 5; sim 5"
run "cgp 15/15/15/15/15/15/15/5CAT7/15/15/15/15/15/15/15 AEINRST/ 5/0 0; go 5"
for n in 18 19 20 21 22 23 24 25 26; do run "gcg g1.gcg $n; go 5"; done
