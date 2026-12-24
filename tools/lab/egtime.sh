#!/bin/bash
# Lab: time to proof of the first version of the branch and of the last, then solves with a budget in nodes against main.
set -e
bash tools/lab/egthreads.sh 64 "1 17 33 49" "10000" "1 2 3 4" 0.01 was=origin/endgame-threads new=origin/endgame-threads-2
git show origin/endgame-threads-2:tilefish.cpp > tilefish.cpp
bash tools/lab/egsame.sh origin/main 32 3
