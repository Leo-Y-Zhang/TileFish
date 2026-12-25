#!/bin/bash
# Lab: one job of the review (tools/lab/revh.py); job 7 is the page.
build() { git show "$1:tilefish.cpp" > "/tmp/$2.cpp"; g++ -O3 -march=native -std=c++17 -pthread "/tmp/$2.cpp" -o "$2"; }
case "${JOB}" in
0) build 346744e tf_old; build 77a2712 tf_new
   for b in tf_old tf_new; do ./$b --lexicon ENABLE.txt "benchsim 0 1 3000" | grep checksum; done
   timeout 1100 python3 -u -X utf8 tools/lab/revh.py same 2>&1 | tee out/same.txt ;;
8) build 346744e tf_old; build 77a2712 tf_new; timeout 1100 python3 -u -X utf8 tools/lab/revh3.py 2>&1 | sed 's/^/SIU /' ;;
1) build 77a2712 tf_new; timeout 1100 python3 -u -X utf8 tools/lab/revh.py ask 2>&1 | tee out/ask.txt ;;
[2-6]) python3 -X utf8 tools/lab/revh.py mutant $((JOB - 2)) 2>&1 | tee out/mutant.txt ;;
7) git clone -q --depth 1 https://github.com/emscripten-core/emsdk.git /tmp/emsdk
   (cd /tmp/emsdk && ./emsdk install 6.0.11 > /dev/null && ./emsdk activate 6.0.11 > /dev/null); . /tmp/emsdk/emsdk_env.sh > /dev/null 2>&1
   sh web/build.sh > /dev/null; export PLAYWRIGHT_SKIP_BROWSER_DOWNLOAD=1
   npm install --no-save --no-package-lock --silent playwright@1.56.1
   cp web/dist/app.js /tmp/app.js
   cat > /tmp/plant.py <<'P'
import sys
t = open("/tmp/app.js", encoding="utf-8").read()
assert t.count(sys.argv[1]) == 1, sys.argv[1]
open("web/dist/app.js", "w", encoding="utf-8").write(t.replace(sys.argv[1], sys.argv[2]))
P
   try() { python3 /tmp/plant.py "$2" "$3"; s=0; node web/ui-test.js > /tmp/ui.txt 2>&1 || s=$?
     echo "PAGE $1 | exit $s | $(grep -i -E 'fail|error|not ok' /tmp/ui.txt | head -3 | cut -c1-300)" | tee -a out/page.txt; }
   try "unchanged" "Math.max(1, secsFor(sec))" "Math.max(1, secsFor(sec))"
   try "moves within the margin are not marked" "Math.max(0.01, +m.gapMargin || 0)" "0.01"
   try "no whole second with few tiles" "Math.max(1, secsFor(sec))" "secsFor(sec)" ;;
esac
