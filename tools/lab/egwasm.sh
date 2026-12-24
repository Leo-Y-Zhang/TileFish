#!/bin/bash
# Lab: the endgames of `benchendgame` and the checksum in the browser's engine with several threads, under Node.
#   egwasm.sh COUNT "T T..." NAME=REF...     (REF: a commit, branch or "here")
set -e
count=$1; ts=$2; shift 2
if ! command -v em++ > /dev/null; then
  git clone -q --depth 1 https://github.com/emscripten-core/emsdk.git /tmp/emsdk
  (cd /tmp/emsdk && ./emsdk install 6.0.11 > /dev/null && ./emsdk activate 6.0.11 > /dev/null)
  . /tmp/emsdk/emsdk_env.sh > /dev/null 2>&1
fi
cat > /tmp/runmt.js <<'J'
const fs = require("fs"), [, , file, ...cmds] = process.argv, T = require(file);
T().then(m => {
  m.FS.mkdir("/d");
  for (const f of ["ENABLE.txt", "ENABLE.leaves", "ENABLE.win"]) m.FS.writeFile("/d/" + f, fs.readFileSync(f));
  const r = c => m.ccall("tf_run", "string", ["string"], [c]);
  r("lexicon /d/ENABLE.txt");
  for (const c of cmds) process.stdout.write(r(c));
  process.exit(0);
});
J
for v in "$@"; do
  n=${v%%=*}; r=${v#*=}
  mkdir -p "/tmp/w_$n"
  if [ "$r" = here ]; then cp tilefish.cpp "/tmp/w_$n/t.cpp"; else git show "$r:tilefish.cpp" > "/tmp/w_$n/t.cpp"; fi
  em++ -O3 -std=c++17 -fwasm-exceptions -msimd128 -msse2 -pthread "/tmp/w_$n/t.cpp" -sMODULARIZE=1 -sENVIRONMENT=node,worker -sINITIAL_MEMORY=512MB \
    -sSTACK_SIZE=8MB -sDEFAULT_PTHREAD_STACK_SIZE=8MB -sPTHREAD_POOL_SIZE=8 -sEXPORTED_FUNCTIONS=_tf_run -sEXPORTED_RUNTIME_METHODS=ccall,FS --no-entry \
    -sEXPORT_NAME=Tilefish -o "/tmp/w_$n/t.js" &
done
wait
for v in "$@"; do n=${v%%=*}; echo "wasm $n $(node /tmp/runmt.js "/tmp/w_$n/t.js" "benchsim 0 1 3000" | tail -1 | grep -o 'checksum [0-9.]*')"; done
for t in $ts; do for v in "$@"; do n=${v%%=*}; echo "wasm $n, $t threads: $(node /tmp/runmt.js "/tmp/w_$n/t.js" "threads $t" "benchendgame $count 5" | tail -1)"; done; done
