#!/bin/bash
# rev.sh: the tests of aa59e1b on the code as it is (job 0) and with one fault each (jobs 1 to 3: have to FAIL)
python3 - <<'PY'
import os
s = open("tilefish.cpp", encoding="utf-8", newline="").read().replace("\r\n", "\n")
f = {"0": None, "1": ('engine=Tilefish/" TILEFISH_VERSION " leaves=', "engine=Tilefish/2.2 leaves="),
     "2": ('std::cout << "Position: " << to_cgp(game, lex.name, game.bag.n > 0)', 'std::cout << "Position: " << to_cgp(game, lex.name, false)'),
     "3": ("i < nthreads && i <= g_most_threads; ++i", "i < nthreads; ++i")}[os.environ["JOB"]]
if f:
    assert s.count(f[0]) == 1, f; s = s.replace(*f)
open("tilefish.cpp", "w", encoding="utf-8", newline="").write(s)
PY
g++ -O2 -std=c++17 -pthread tilefish.cpp -o tilefish || exit 1
pip install -q pytest 2>/dev/null || pip install -q --break-system-packages pytest
./tilefish --threads 2 "selftest quick" > st.txt 2>&1; a=$?; grep -E "FAIL|brute-force" st.txt | head -5
python3 -m pytest -q tools/test_siu.py -k fixed_time 2>&1 | tail -3; b=${PIPESTATUS[0]}
python3 -m pytest -q tools/test_output.py -k report 2>&1 | tail -3; c=${PIPESTATUS[0]}
echo "RESULT job $JOB: selftest $a, SIU $b, report $c (0 is good; job 1 has to fail SIU, job 2 report, job 3 the self-test)"
