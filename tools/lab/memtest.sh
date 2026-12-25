#!/usr/bin/env bash
# Lab: does web/memory.js of commit $1 pass with its engine, and fail with the engine of $2 and without a search?
set -e
git clone -q --depth 1 https://github.com/emscripten-core/emsdk.git /tmp/emsdk
(cd /tmp/emsdk && ./emsdk install 6.0.11 > /dev/null && ./emsdk activate 6.0.11 > /dev/null)
. /tmp/emsdk/emsdk_env.sh > /dev/null 2>&1
git worktree add -q /tmp/new "$1"; git worktree add -q /tmp/old "$2"
(cd /tmp/new && sh web/build.sh > /tmp/new.txt 2>&1) & (cd /tmp/old && sh web/build.sh > /tmp/old.txt 2>&1) & wait
cp /tmp/new/web/memory.js /tmp/old/web/memory.js
sed 's/champion:time=5/champion:tme=5/' /tmp/new/web/memory.js > /tmp/new/web/m1.js; sed 's/player champion:time=5/player static/' /tmp/new/web/memory.js > /tmp/new/web/m2.js
for k in 1 2 3; do echo "new engine, run $k"; node /tmp/new/web/memory.js && echo "exit 0" || echo "exit $?"; done
echo "misspelt player"; node /tmp/new/web/m1.js && echo "exit 0" || echo "exit $?"
echo "player without a search"; node /tmp/new/web/m2.js && echo "exit 0" || echo "exit $?"
for k in 1 2 3 4; do echo "old engine, run $k"; node /tmp/old/web/memory.js && echo "exit 0" || echo "exit $?"; done
