#!/usr/bin/env bash
# Lab: the memory of the solvers, bounded by the number of threads.   mem.sh OLD-REF      job 0 to 3: the browser build; 4: the same play; 5: speed
set -e
if [ "$JOB" -lt 4 ]; then
  git clone -q --depth 1 https://github.com/emscripten-core/emsdk.git /tmp/emsdk
  (cd /tmp/emsdk && ./emsdk install 6.0.11 > /dev/null && ./emsdk activate 6.0.11 > /dev/null)
  . /tmp/emsdk/emsdk_env.sh > /dev/null 2>&1
  sh web/build.sh > out/build.txt 2>&1 || { tail -30 out/build.txt; exit 1; }
  s=(11 301 11 401) l=(ENABLE ENABLE CSW24 CSW24)
  export LIST=${l[$JOB]}
  if [ $LIST = CSW24 ]; then sh tools/research-lexicon.sh CSW24 > /dev/null; cp CSW24.kwg web/dist/data/; [ -f web/dist/data/CSW24.klv2 ] || cp CSW24.klv2 web/dist/data/; fi
  echo "word list $LIST"; node tools/lab/heap.js web/dist 10 5 8 ${s[$JOB]} 2>&1 | cut -c1-330
elif [ "$JOB" = 4 ]; then
  THIN=4 SEED=3977 TIMES=1 bash tools/lab/same.sh HEAD "$1" 400 "champion:time=0.1,seed=7;champion:time=0.3,seed=7;champion:time=1,seed=7;champion:time=3,seed=7" CSW24
else
  git show "$1:tilefish.cpp" > /tmp/old.cpp
  g++ -O3 -march=native -std=c++17 -pthread /tmp/old.cpp -o old & g++ -O3 -march=native -std=c++17 -pthread tilefish.cpp -o new & wait
  for t in 1 4 8; do python3 tools/lab/memspeed.py ./old ./new $t 40; done
fi
