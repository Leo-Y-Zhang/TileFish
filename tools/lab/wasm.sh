#!/bin/bash
# Lab: the browser's engine, version against version, in turn under Node.   wasm.sh NAME=REF[+FLAGS]...
#   (REF: a commit, branch or "here"; FLAGS, with commas for spaces, go to em++, e.g. -msimd128,-msse2)
set -e
if ! command -v em++ > /dev/null; then
  git clone -q --depth 1 https://github.com/emscripten-core/emsdk.git /tmp/emsdk
  (cd /tmp/emsdk && ./emsdk install 6.0.11 > /dev/null && ./emsdk activate 6.0.11 > /dev/null)
  . /tmp/emsdk/emsdk_env.sh > /dev/null 2>&1
fi
cat > /tmp/run.js <<'J'
const fs = require("fs"), [, , file, cmd] = process.argv, T = require(file);
T().then(m => {
  m.FS.mkdir("/d");
  for (const f of ["ENABLE.txt", "ENABLE.leaves", "ENABLE.win"]) m.FS.writeFile("/d/" + f, fs.readFileSync(f));
  const r = c => m.ccall("tf_run", "string", ["string"], [c]);
  r("lexicon /d/ENABLE.txt");
  process.stdout.write(r(cmd));
});
J
for v in "$@"; do
  n=${v%%=*}; s=${v#*=}; fl=${s#*+}; [ "$fl" = "$s" ] && fl=; r=${s%%+*}
  mkdir -p "/tmp/w_$n"
  if [ "$r" = here ]; then cp tilefish.cpp "/tmp/w_$n/t.cpp"; else git show "$r:tilefish.cpp" > "/tmp/w_$n/t.cpp"; fi
  em++ -O3 -std=c++17 -fwasm-exceptions ${fl//,/ } "/tmp/w_$n/t.cpp" -sMODULARIZE=1 -sENVIRONMENT=node -sALLOW_MEMORY_GROWTH=1 \
    -sSTACK_SIZE=8MB -sEXPORTED_FUNCTIONS=_tf_run -sEXPORTED_RUNTIME_METHODS=ccall,FS --no-entry -sEXPORT_NAME=Tilefish \
    -sMAXIMUM_MEMORY=2GB -o "/tmp/w_$n/t.js" &
  while [ "$(jobs -rp | wc -l)" -ge 2 ]; do wait -n; done
done
wait
for i in 1 2 3; do for v in "$@"; do n=${v%%=*}; echo "$n $(node "/tmp/w_$n/t.js" 2> /dev/null; node /tmp/run.js "/tmp/w_$n/t.js" "benchsim 0 1 3000" | tail -1)"; done; done | sort -s -k1,1
ls -la /tmp/w_*/t.wasm
