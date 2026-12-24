#!/bin/bash
# Lab: the last measurement of the endgame solver on several threads: two jobs, the half of the endgames not looked at before.
set -e
F=("1 17 33 49" "9 25 41 57")
bash tools/lab/egthreads.sh 64 "${F[$JOB]}" "10000 100 300 1000" "1 2 3 4" 60 old=origin/main new=here
mkdir -p keep; mv out keep/half; mkdir out
if [ "$JOB" = 0 ]; then
  bash tools/lab/egsame.sh origin/main 32 3
  POSITIONS=eg_twoblanks bash tools/lab/egthreads.sh 8 "0" "100 1000" "1 4" 0.01 old=origin/main new=here; mv out keep/blanks; mkdir out
  bash tools/lab/egwasm.sh 30 "1 2 4" old=origin/main new=here
else
  bash tools/lab/egsan.sh origin/main
fi
mv keep/* out/
