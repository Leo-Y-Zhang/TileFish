# Plays sample games (a player without search against a searching one) and keeps one worth reading.
set -u
g++ -O3 -march=native -std=c++17 -pthread tilefish.cpp -o tilefish
for s in $(seq 21 60); do
  c="new $s"; for i in $(seq 16); do c="$c; player static; auto 1; player sim:time=0.2; auto 1"; done
  ./tilefish --threads 4 "$c; savegcg s$s.gcg" > s$s.log 2>&1
  n=$(grep -c '^>.*: [A-Z?]* ' s$s.gcg)
  one=$(grep -c 'Bag: 1 ' s$s.log)
  ./tilefish --threads 4 "review s$s.gcg 1" > s$s.rev 2>&1
  q=$(grep -c '[0-9]  ?$' s$s.rev); qq=$(grep -c '  ??$' s$s.rev)
  fin=$(tail -1 s$s.gcg | awk '{print $NF}'); prev=$(tail -2 s$s.gcg | head -1 | awk '{print $NF}')
  echo "seed $s turns $n bag1 $one mistakes $q blunders $qq end $prev-$fin"
  cp s$s.gcg s$s.rev out/
done
