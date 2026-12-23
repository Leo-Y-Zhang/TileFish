#!/bin/bash
# Lab: the page's first visit, two versions of worker.js in turn.   firstvisit.sh REF OTHER ROUNDS
set -e
git worktree add -q /tmp/page "$1"
git clone -q --depth 1 https://github.com/emscripten-core/emsdk.git /tmp/emsdk
(cd /tmp/emsdk && ./emsdk install 6.0.11 > /dev/null && ./emsdk activate 6.0.11 > /dev/null); . /tmp/emsdk/emsdk_env.sh > /dev/null 2>&1
cp tools/lab/firstvisit.js /tmp/page/web/; cd /tmp/page; sh web/build.sh | tail -1
cp -r web/dist web/other; git show "$2:web/worker.js" > web/other/worker.js
npm install --no-save --no-package-lock --silent playwright@1.56.1
docker run --rm --ipc=host -v /tmp/page:/page -w /page mcr.microsoft.com/playwright:v1.56.1-noble node web/firstvisit.js $3 new=web/dist old=web/other
