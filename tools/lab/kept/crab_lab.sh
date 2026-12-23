#!/bin/bash
# Development only (branch opp-crab-lab): several short matches in one job, after one build.
# LAB = words NAME,A,B,MS,PAIRS,SEED with A and B one of tilefish, static, or a rack model of
# Crab, the last two with @own (the files Crab fetches by itself) or @magpie (MAGPIE's newest
# leave table) for other data than tools/research-lexicon.sh's; or king:BOT[:NAME=VALUE...].
# Each of four referees plays its games on one CPU, both engines on it, so nobody gets more.
set -u
D="$HOME/crab-data"
C="$HOME/crab/crab"
mkdir -p lab
case "$LAB" in *@*)
  for v in own magpie; do mkdir -p "$D-$v/lexica/gaddag"; done
  CRAB_LEXICA_DIR="$HOME/crab-own" "$C" fetch "$LEX" 2>&1 | grep -v '^ *$' | head -8
  cp "$HOME/crab-own/$LEX.kwg" "$HOME/crab-own/$LEX.klv2" "$D-own/lexica/gaddag/"
  cp "$LEX.kwg" "$D-magpie/lexica/gaddag/"
  curl -fsSL -o "$D-magpie/lexica/gaddag/$LEX.klv2" "https://github.com/jvc56/MAGPIE-DATA/raw/ffe84fc180/data/lexica/$LEX.klv2"
  for v in "" -own -magpie; do sha256sum "$D$v/lexica/gaddag/$LEX.kwg" "$D$v/lexica/gaddag/$LEX.klv2"; done
  ./tf_tools --lexicon "$D-own/lexica/gaddag/$LEX.kwg" "savewords own.txt" > /dev/null
  echo "words in only one of the two graphs: $(sort own.txt "$WORDS" | uniq -u | wc -l) of $(wc -l < "$WORDS")"
  rm -f own.txt ;;
esac
case "$LAB" in *king:*)
  git clone -q https://github.com/Tello-P/Kingbble.git "$HOME/kingbble" && git -C "$HOME/kingbble" checkout -q c3c6f2d8e5
  time sh tools/build_kingbble_bot.sh "$HOME/kingbble" || echo "KINGBBLE DID NOT BUILD"
  time printf '%s\n' isready "position cgp 15/15/15/15/15/15/15/15/15/15/15/15/15/15/15 AEINQT?/ 0/0 0" "go movetime 100" quit | "$HOME/kingbble/kingbble_bot" "$WORDS" "$LEX.klv2" 1 ;;
esac
bot() {
  local m=${1%@*} d="$D"
  case "$1" in *@*) d="$D-${1#*@}" ;; esac
  case "$m" in
    tilefish) echo "proto:./tf_a --lexicon $LEXFILE --threads 1 --quiet" ;;
    king:*) m=${m#king:}; echo "proto:$HOME/kingbble/kingbble_bot $WORDS $LEX.klv2 1 ${m//:/ }" ;;
    static) echo "proto:python3 tools/siu_bot.py --lexicon $LEX --data $d --threads 1 --search gen -- env CRAB_OFFLINE=1 $C siu" ;;
    *) echo "proto:python3 tools/siu_bot.py --lexicon $LEX --data $d --threads 1 --set X-Crab-RackModel=$m -- env CRAB_OFFLINE=1 $C siu" ;;
  esac
}
init() { if [ "$1" = tilefish ]; then echo "player $A_SPEC"; fi; }
for job in $LAB; do
  IFS=, read -r name a b ms pairs seed <<< "$job"
  echo "=== $job   $(date -u +%H:%M:%S)"
  if [ "$a" = official ]; then  # as experiment.yml plays it: four games at once, Crab held on one CPU
    h=""; case "$b" in bayesian*) h="--b-history" ;; esac
    x=$(bot "$b")
    python3 tools/referee.py $h --history-lexicon "$LEX" --lexicon "$WORDS" --games "$pairs" --seed "$seed" --movetime "$ms" --parallel 4 \
      --startup-timeout 900 --a "$A_CMD" --a-init "$A_INIT" --a-name A --a-info a.info --b "${x/--threads 1/--threads 1 --one-cpu}" --b-name B --b-info b.info \
      --log "lab/$name.jsonl" 2>&1 | tail -4
    continue
  fi
  h=""
  case "$a" in bayesian*) h="$h --a-history" ;; esac
  case "$b" in bayesian*) h="$h --b-history" ;; esac
  n=$((pairs / 4))
  for k in 0 1 2 3; do
    taskset -c $k python3 tools/referee.py $h --history-lexicon "$LEX" --lexicon "$WORDS" --games $n --first-pair $((k * n)) \
      --seed "$seed" --movetime "$ms" --parallel 1 --startup-timeout 900 --a "$(bot "$a")" --a-init "$(init "$a")" --a-name "$a" \
      --b "$(bot "$b")" --b-init "$(init "$b")" --b-name "$b" --b-info b.info --log "lab/$name-$k.jsonl" > "lab/$name-$k.txt" 2>&1 &
  done
  sleep 20
  ps -eo rss,args --sort=-rss | head -4 | cut -c1-90
  wait
  cat "lab/$name"-?.jsonl > "lab/$name.jsonl" && rm "lab/$name"-?.jsonl
  grep -h '  !' "lab/$name"-?.txt | cut -c1-300 | head -5
  python3 tools/analyze.py "lab/$name.jsonl" | grep -v '^run \|_info\|^ *[ab]: ' | head -20
done
date -u +%H:%M:%S
