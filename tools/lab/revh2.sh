#!/bin/bash
# Lab: single questions of the review.
git show 77a2712:tilefish.cpp > /tmp/a.cpp
python3 - <<'P'
t = open("/tmp/a.cpp", encoding="utf-8").read()
a = "open * (worth - usual_worth(P))"
assert t.count(a) == 1
open("/tmp/b.cpp", "w", encoding="utf-8").write(t.replace(a, "open * worth"))
P
for x in a b; do g++ -O3 -march=native -std=c++17 -pthread /tmp/$x.cpp -o tf_$x & done; wait
q() { local b=$1; shift; printf '%s\n' "$@" quit | ./$b --quiet --threads 2 --lexicon ENABLE.txt; }
echo "Q1 a pass asked about, 4 tiles in the bag"; q tf_a "gcg docs/example.gcg 20" "go 3 include pass" | cut -c1-150 | sed 's/^/Q1 /'
q tf_a "gcg docs/example.gcg 20" "go 3 json include pass" | grep '^{' | python3 -c "
import json, sys
d = json.loads(sys.stdin.read()); print('Q1 json', d['method'], [m['move'] for m in d['moves']])"
echo "Q2 another move asked about"; q tf_a "gcg docs/example.gcg 20" "go 3 json include 13G AV(E)" | grep '^{' | python3 -c "
import json, sys
d = json.loads(sys.stdin.read()); print('Q2 json', d['method'], [m['move'] for m in d['moves']])"
for b in tf_a tf_b; do for n in 18 19; do q $b "gcg docs/example.gcg $n" "go 0.9 json" | grep '^{' | python3 -c "
import json, sys
d = json.loads(sys.stdin.read()); print('Q3 win% shown', '$b', 'before move $n', d['method'], [(m['move'], round(100 * m['win'], 1)) for m in d['moves'][:3]])"; done; done
for sec in 0.02 0.05 0.1 0.3; do for i in 1 2 3; do q tf_a "gcg docs/example.gcg 20" "go $sec json include 13G AV(E)" "go $sec json include pass" | grep '^{' | python3 -c "
import json, sys
for l in sys.stdin:
    d = json.loads(l); print('Q4', '$sec', d['seconds'], d['method'], len(d['moves']), d['include'][1]['move'], d['include'][1]['win'], d['include'][1]['iterations'])"; done; done
