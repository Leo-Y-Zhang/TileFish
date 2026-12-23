#!/bin/bash
# Lab: the page of commit REF in a browser without vector instructions: the engine alone, then the whole page test.   oldbrowser.sh REF
set -e
git worktree add -q /tmp/page "$1"
git clone -q --depth 1 https://github.com/emscripten-core/emsdk.git /tmp/emsdk
(cd /tmp/emsdk && ./emsdk install 6.0.11 > /dev/null && ./emsdk activate 6.0.11 > /dev/null)
. /tmp/emsdk/emsdk_env.sh > /dev/null 2>&1
cp tools/lab/oldbrowser.js /tmp/page/web/
cd /tmp/page
sh web/build.sh | tail -1 & b=$!
npm install --no-save --no-package-lock --silent playwright@1.56.1 && npx playwright install --with-deps chromium firefox > /tmp/pw.txt 2>&1 || tail -5 /tmp/pw.txt
wait $b
node web/oldbrowser.js web/dist || echo "RESULT: engine check not clean"
sed -i 's/return await chromium.launch();/return await chromium.launch({ args: ["--js-flags=--no-enable-sse4-1"] });/' web/ui-test.js
grep -c "no-enable-sse4-1" web/ui-test.js
timeout 1500 node web/ui-test.js > /tmp/ui.txt 2>&1 && echo "RESULT: page test passes" || echo "RESULT: page test fails"
grep -E "FAIL|rror" /tmp/ui.txt | head -12 | cut -c1-220; tail -3 /tmp/ui.txt | cut -c1-220
