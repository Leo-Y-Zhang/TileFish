#!/bin/bash
# Lab: fresh first visits of several versions of the page, and the page test as it is, with vector instructions on.
#   firststarts.sh ROUNDS PAGE_TEST_REF OTHER_WORKER_REF REF...
set -e
rounds=$1; tested=$2; other=$3; shift 3
root=$PWD
git clone -q --depth 1 https://github.com/emscripten-core/emsdk.git /tmp/emsdk
(cd /tmp/emsdk && ./emsdk install 6.0.11 > /dev/null && ./emsdk activate 6.0.11 > /dev/null)
. /tmp/emsdk/emsdk_env.sh > /dev/null 2>&1
mkdir -p /tmp/v /tmp/v/web; args=()
for c in "$@"; do git worktree add -q "/tmp/v/$c" "$c"; args+=("$c=$c/web/dist"); done
# One first, so that the compiler's own libraries are built once; then the others side by side.
(cd "/tmp/v/$1" && sh web/build.sh > /tmp/b-$1.txt 2>&1) || { tail -20 "/tmp/b-$1.txt"; exit 1; }
for c in "${@:2}"; do (cd "/tmp/v/$c" && sh web/build.sh > "/tmp/b-$c.txt" 2>&1) & done; wait
for c in "$@"; do ls "/tmp/v/$c/web/dist/tilefish.wasm" "/tmp/v/$c/web/dist/tilefish-mt.wasm" > /dev/null || { tail -20 "/tmp/b-$c.txt"; exit 1; }; done
cp tools/lab/firststarts.js /tmp/v/; cd /tmp/v
npm install --no-save --no-package-lock --silent playwright@1.56.1
box() { docker run --rm --ipc=host -v /tmp/v:/v -w "$1" mcr.microsoft.com/playwright:v1.56.1-noble "${@:2}"; }
docker pull -q mcr.microsoft.com/playwright:v1.56.1-noble > /dev/null
echo "=== Playwright's Chromium"
box /v node firststarts.js "$rounds" 0 0 "${args[@]}"
box /v node firststarts.js "$rounds" 0 1 "${args[@]}"
echo "=== the system's Chrome"
CHANNEL=chrome node firststarts.js "$rounds" 0 0 "${args[@]}"
CHANNEL=chrome node firststarts.js "$rounds" 40 0 "${args[@]}"
echo "=== the page test of $tested as it is, vector instructions on"
mkdir -p "$root/out"
test_page() { box "/v/$tested" node web/ui-test.js > "$root/out/ui-$1.txt" 2>&1 && echo "PAGE TEST $1: passes" || echo "PAGE TEST $1: FAILS"; grep -nE "FAIL|rror" "$root/out/ui-$1.txt" | cut -c1-250 | head -20; echo "   $(grep -c "  ok  " "$root/out/ui-$1.txt") checks ok"; }
ln -sfn ../node_modules "/tmp/v/$tested/node_modules" 2>/dev/null || true
test_page own-worker
git -C "$root" show "$other:web/worker.js" > "/tmp/v/$tested/web/dist/worker.js"
test_page "worker-of-$other"
