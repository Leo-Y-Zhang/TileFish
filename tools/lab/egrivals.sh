#!/bin/bash
# Lab: only the endgames of the speed race (tools/race/run.sh), and Tilefish twice: as on main, and the branch (25 December 2026).
#   egrivals.sh [quick]
set -eo pipefail
git checkout -q origin/endgame-threads-2 -- tilefish.cpp tools/race; git log -1 --format='branch %h' origin/endgame-threads-2
git worktree add -q /tmp/before origin/main; git -C /tmp/before log -1 --format='before %h'
g++ -O3 -march=native -std=c++17 -pthread /tmp/before/tools/race/race_tilefish.cpp -o /tmp/tilefish_before
python3 - <<'P'
import re
s = open("tools/race/run.sh", encoding="utf-8").read()
def cut(a, b):  # everything from a up to b
    global s
    i = s.index(a); j = s.index(b, i); s = s[:i] + s[j:]
cut('if [ ! -f "$ZD-same/lexica/CSW24.CSW24.zrit" ]; then', 'echo "== positions"')
cut('echo "== the same leave values', 'echo "== endgames: their exact values')
s = s.replace('echo "== positions"', '\necho "== positions"', 1)
a = '    "$R/tilefish" endgame CSW24.kwg "$R/endgame.cgp" $ms $t > "$R/eg/Tilefish-$o"\n'
assert s.count(a) == 1
s = s.replace(a, a + '    /tmp/tilefish_before endgame CSW24.kwg "$R/endgame.cgp" $ms $t > "$R/eg/Tilefish before-$o"\n')
open("tools/race/run_endgames.sh", "w").write(s)
t = open("tools/race/table.py", encoding="utf-8").read()
i = t.index("# With the same leave values the three must find"); j = t.index("runs = collections.defaultdict(list)")
t = t[:i] + t[j:]
t = t.replace('SOLVERS = ["Tilefish", ', 'SOLVERS = ["Tilefish before", "Tilefish", ')
open("tools/race/table.py", "w").write(t)
P
bash -n tools/race/run_endgames.sh
bash tools/race/run_endgames.sh "${1:-all}" 2>&1 | tail -60
mkdir -p out && cp -r race/eg race/results.tsv race/table.md race/endgame.cgp out/
