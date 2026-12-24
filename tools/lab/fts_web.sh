#!/bin/bash
# Lab: the browser build and its smoke test
set -e
git clone -q --depth 1 https://github.com/emscripten-core/emsdk.git /tmp/emsdk
(cd /tmp/emsdk && ./emsdk install 6.0.11 > /dev/null && ./emsdk activate 6.0.11 > /dev/null)
. /tmp/emsdk/emsdk_env.sh > /dev/null 2>&1
sh web/build.sh > out/build.txt 2>&1 || { tail -30 out/build.txt; exit 1; }
node web/smoke.js 2 2>&1 | tail -30
