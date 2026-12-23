#!/usr/bin/env bash
# The tests of tools/test_robust.py on this tilefish.cpp, plain and with the sanitizers, and on an
# older one, where they must fail:  tools/fuzz/check.sh [OLDER_COMMIT]
set -uo pipefail
cd "$(dirname "$0")/../.."
python3 -m venv /tmp/venv && /tmp/venv/bin/pip install --quiet pytest
SAN="-O1 -g -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all -fno-omit-frame-pointer"
mkdir -p out
if [ -n "${1:-}" ]; then
  git show "$1:tilefish.cpp" > out/old.cpp
  g++ -std=c++17 -pthread -O2 out/old.cpp -o out/old &
  g++ -std=c++17 -pthread $SAN out/old.cpp -o out/old_san &
fi
g++ -std=c++17 -pthread -O2 -Wall -Werror tilefish.cpp -o tilefish &
g++ -std=c++17 -pthread $SAN tilefish.cpp -o tilefish_san &
wait
for b in ${1:+out/old out/old_san} ./tilefish ./tilefish_san; do
  echo "=== $b"
  # Some inputs once asked for all the memory there is.
  (case $b in *_san) export ASAN_OPTIONS=hard_rss_limit_mb=6000 ;; *) ulimit -v 8000000 ;; esac
   TILEFISH=$b /tmp/venv/bin/python -m pytest -q --tb=line tools/test_robust.py) > out/pytest.txt 2>&1
  code=$?
  grep -E '^(FAILED|ERROR)|passed|failed' out/pytest.txt | cut -c1-230
done
[ "$code" = 0 ] || { sed -n 1,60p out/pytest.txt; exit 1; }
./tilefish --lexicon ENABLE.txt "benchsim 0 1 3000" | grep checksum
./tilefish --lexicon ENABLE.txt "savekwg out/e.kwg"
for k in 1 2 3; do ./tilefish --lexicon out/e.kwg quit | grep '^lexicon'; [ -z "${1:-}" ] || out/old --lexicon out/e.kwg quit | grep '^lexicon' | sed 's/^/old: /'; done
./tilefish --threads 2 "selftest quick" | tail -2
python3 tools/longrun.py ./tilefish ENABLE.txt --seconds 60 --workers 4
