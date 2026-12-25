#!/bin/bash
git clone -q --depth 1 https://github.com/emscripten-core/emsdk.git /tmp/emsdk
(cd /tmp/emsdk && ./emsdk install 6.0.11 && ./emsdk activate 6.0.11) > /dev/null 2>&1
. /tmp/emsdk/emsdk_env.sh > /dev/null 2>&1
sh web/build.sh > /tmp/build.txt 2>&1 || { tail -20 /tmp/build.txt; exit 1; }
PLAYWRIGHT_SKIP_BROWSER_DOWNLOAD=1 npm install --no-save --no-package-lock --silent playwright@1.56.1
timeout 400 node web/ui-test.js first || true
