#!/bin/bash
# Lab: the step of selftest.yml for a player's own list, with the old program and the new one; then the real editions
pip install -q pyyaml 2> /dev/null || true
git show origin/own-list-note:.github/workflows/selftest.yml > /tmp/s.yml
python3 -c "
import yaml
print(next(s for s in yaml.safe_load(open('/tmp/s.yml'))['jobs']['build-and-test']['steps'] if 'kept anywhere' in s.get('name', ''))['run'])" > /tmp/step.sh
sh tools/research-lexicon.sh NWL23 > /dev/null; sh tools/research-lexicon.sh CSW24 > /dev/null; mkdir -p real; mv NWL23.kwg CSW24.kwg real/; git checkout -q -- NWL23.klv2 CSW24.klv2
for b in open-rows own-list-note; do
  git show origin/$b:tilefish.cpp > /tmp/$b.cpp; g++ -O2 -std=c++17 -pthread -Wall -Werror /tmp/$b.cpp -o tilefish
  e=0; bash -eo pipefail /tmp/step.sh > /tmp/$b.txt 2>&1 || e=$?; echo "== $b: the step ends with $e; $(grep -c '^note:' /tmp/$b.txt) notes"; grep '^note:' /tmp/$b.txt || true
done
for l in NWL23 CSW24; do ./tilefish --threads 1 --lexicon real/$l.kwg "savewords real/$l.txt" "quit" | grep '^lexicon\|^note\|leave values'; done
for l in NWL23 CSW24; do cp real/$l.txt real/${l/L2/L202}.txt 2> /dev/null || true; ./tilefish --threads 1 --lexicon real/$l.txt "quit" | grep '^lexicon\|^note\|leave values'; done
rm -rf real
