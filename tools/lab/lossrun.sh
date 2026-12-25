#!/bin/bash
# What the engine loses in one phase of the game, with the players and the judges' settings of the study (tools/lab/late.sh loss).
#   lossrun.sh PHASE SEED PIECE PIECES SECS [KEY=VALUE...]      PHASE 0: 70 tiles or more in the bag, 1: 21 to 69, 2: 8 to 20, 3: 2 to 7, 4: one, 5: none
E="champion:time=0.3;champion:time=1;champion:time=3;champion:time=10"
case $1 in
  0) W="$E"; O="roll=6000 jdeals=200 k1=8 n1=40 jscale=0.06" ;;
  1) W="$E;2/champion:time=1!"; O="roll=6000 jdeals=200 k1=8 n1=40 jscale=0.06" ;;
  2) W="$E;champion:time=1,playout=7;2/champion:time=1!"; O="roll=4000 jdeals=400 k1=8 n1=40 k2=20 n2=240" ;;
  3) W="$E;champion:time=1,wide=0,playout=7;2/champion:time=1!"; O="roll=400 jdeals=400" ;;
  *) W="$E"; O="" ;;
esac
PLAYERS="${PLAYERS:-$W}" bash tools/lab/late.sh loss $1 $2 $3 $4 $5 $O ${@:6}
