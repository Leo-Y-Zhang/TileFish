#!/bin/bash
# Lab: the page of commit REF in a browser without vector instructions: the engine alone, then the whole page test.   oldbrowser.sh REF [on|off [REF of another worker.js]]
#   (on: leave them on, to see what the test says of the same version in the same place)
set -e
git worktree add -q /tmp/page "$1"
export MODE=${2:-off}
if [ -n "$3" ]; then git show "$3:web/worker.js" > /tmp/page/web/worker.js; echo "with the worker.js of $3"; fi
git clone -q --depth 1 https://github.com/emscripten-core/emsdk.git /tmp/emsdk
(cd /tmp/emsdk && ./emsdk install 6.0.11 > /dev/null && ./emsdk activate 6.0.11 > /dev/null)
. /tmp/emsdk/emsdk_env.sh > /dev/null 2>&1
cp tools/lab/oldbrowser.js /tmp/page/web/
cd /tmp/page
sh web/build.sh | tail -1 & b=$!
npm install --no-save --no-package-lock --silent playwright@1.56.1
wait $b
# Playwright's own container has its browsers; the machine's image is too new for them.
in_box() { docker run --rm --ipc=host -v /tmp/page:/page -w /page mcr.microsoft.com/playwright:v1.56.1-noble "$@"; }
docker pull -q mcr.microsoft.com/playwright:v1.56.1-noble > /dev/null
in_box node web/oldbrowser.js web/dist && echo "RESULT: engine check passes" || echo "RESULT: engine check FAILS"
# The whole page test, with that browser and no other: no falling back to one that has them.
python3 - <<'Y'
import os
s = open("web/ui-test.js").read()
a = s.index("async function launch() {"); b = s.index("\n}\n", a)
s = s[:a] + """async function launch() {
  const browser = await chromium.launch({ args: ["--js-flags=--no-enable-sse4-1"] });
  const p = await browser.newPage();
  const on = await p.evaluate(() => WebAssembly.validate(new Uint8Array([0, 97, 115, 109, 1, 0, 0, 0, 1, 5, 1, 96, 0, 1, 123, 3, 2, 1, 0, 10, 10, 1, 8, 0, 65, 0, 253, 15, 253, 98, 11])));
  await p.close();
  console.log("LAUNCH: vector instructions " + (on ? "on" : "off"));
  if (on) throw new Error("vector instructions are on");
  return browser;""" + s[b:]
if os.environ["MODE"] == "on":
    s = s.replace('chromium.launch({ args: ["--js-flags=--no-enable-sse4-1"] })', "chromium.launch()").replace('if (on) throw new Error("vector instructions are on");', "")
open("web/ui-test.js", "w").write(s)
Y
timeout 1500 docker run --rm --ipc=host -v /tmp/page:/page -w /page mcr.microsoft.com/playwright:v1.56.1-noble node web/ui-test.js > /tmp/ui.txt 2>&1 && echo "RESULT: page test passes" || echo "RESULT: page test FAILS"
echo "$1 $MODE: $(grep "LAUNCH" /tmp/ui.txt | sort | uniq -c | tr '\n' ' ')"
grep -nE "FAIL|rror|imeout" /tmp/ui.txt | cut -c1-300 | head -30
echo "lines: $(wc -l < /tmp/ui.txt)"; tail -4 /tmp/ui.txt | cut -c1-300
mkdir -p "$GITHUB_WORKSPACE/out"; cp /tmp/ui.txt "$GITHUB_WORKSPACE/out/ui-$1-$MODE.txt"
