set -euo pipefail
grep -m1 'model name' /proc/cpuinfo; nproc
python3 -m venv /tmp/venv && /tmp/venv/bin/pip install --quiet pytest
git show origin/main:tilefish.cpp > out/main.cpp
git show 9ea3ebf:tilefish.cpp > out/before.cpp
cp tilefish.cpp out/now.cpp
echo "=== the new test on the branch as it was: 1 must fail"
g++ -std=c++17 -pthread -O2 out/before.cpp -o out/before
TILEFISH=out/before /tmp/venv/bin/python -m pytest -q --tb=no tools/test_robust.py -k no_look_ahead || true
echo "=== now"
SAN="-O1 -g -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all -fno-omit-frame-pointer"
g++ -std=c++17 -pthread -O2 -Wall -Werror tilefish.cpp -o tilefish &
g++ -std=c++17 -pthread $SAN tilefish.cpp -o tilefish_san &
g++ -std=c++17 -pthread -O1 -g -fsanitize=thread tilefish.cpp -o tilefish_tsan &
wait
for b in ./tilefish ./tilefish_san; do echo "== $b"; TILEFISH=$b /tmp/venv/bin/python -m pytest -q --tb=short tools/test_robust.py | tail -15; done
echo "== thread sanitizer, the tests of compiled lists"; TSAN_OPTIONS=exitcode=66 TILEFISH=./tilefish_tsan setarch -R /tmp/venv/bin/python -m pytest -q --tb=short tools/test_robust.py -k "kwg or files" | tail -30 || true
./tilefish --lexicon ENABLE.txt "benchsim 0 1 3000" | grep -o "checksum.*"
sh tools/research-lexicon.sh CSW24; sh tools/research-lexicon.sh NWL23
./tilefish --lexicon ENABLE.txt "savekwg ENABLE.kwg" > /dev/null
for v in main before now; do g++ -std=c++17 -pthread -O2 "-DTF=\"../out/$v.cpp\"" labtmp/loadlab.cpp -o out/load_$v; done
for r in 1 2 3; do for v in main before now; do echo "LOAD $v"; out/load_$v CSW24.kwg NWL23.kwg ENABLE.kwg; done; done
for v in main before now; do g++ -std=c++17 -pthread -O2 out/$v.cpp -o out/x_$v; done
for r in 1 2 3 4 5 6 7; do for v in main before now; do s=$(date +%s%N); out/x_$v --lexicon CSW24.kwg quit > /dev/null; e=$(date +%s%N); echo "PROGRAM $v $(( (e-s)/1000000 )) ms"; done; done | sort | uniq -c
echo "=== the browser's engine"
git clone -q --depth 1 https://github.com/emscripten-core/emsdk.git /tmp/emsdk
(cd /tmp/emsdk && ./emsdk install 6.0.11 > /dev/null && ./emsdk activate 6.0.11 > /dev/null)
. /tmp/emsdk/emsdk_env.sh > /dev/null 2>&1
cat > /tmp/run.js <<'J'
const fs = require("fs"), T = require(process.argv[2]);
T().then(m => {
  const r = c => m.ccall("tf_run", "string", ["string"], [c]);
  m.FS.mkdir("/d");
  for (const l of ["ENABLE", "CSW24"]) {
    m.FS.writeFile("/d/" + l + ".kwg", fs.readFileSync(l + ".kwg"));
    let t = [];
    for (let k = 0; k < 9; ++k) { const a = performance.now(); r("lexicon /d/" + l + ".kwg"); t.push(performance.now() - a); }
    console.log(process.argv[3], l, "first", t[0].toFixed(0), "ms, best of the others", Math.min(...t.slice(1)).toFixed(0), "ms, memory", (m.HEAPU8 || new Uint8Array(m.wasmMemory ? m.wasmMemory.buffer : 0)).length / 1048576, "MB");
  }
});
J
for v in main before now; do
  mkdir -p /tmp/w_$v
  em++ -O3 -std=c++17 -fwasm-exceptions out/$v.cpp -sMODULARIZE=1 -sENVIRONMENT=node -sALLOW_MEMORY_GROWTH=1 \
    -sSTACK_SIZE=8MB -sEXPORTED_FUNCTIONS=_tf_run -sEXPORTED_RUNTIME_METHODS=ccall,FS,HEAPU8 --no-entry -sEXPORT_NAME=Tilefish \
    -sMAXIMUM_MEMORY=2GB -o /tmp/w_$v/t.js
done
for r in 1 2 3; do for v in main before now; do node /tmp/run.js /tmp/w_$v/t.js $v; done; done
echo "=== fuzz of the compiled lists, 200 s, and the old broken inputs"
tools/fuzz/run.sh 200 kwg
