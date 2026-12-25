#!/bin/bash
# webkit4.sh: web/webkit.js on the page as it is (odd jobs) and without the memory from the start (even jobs: has to FAIL)
if [ $((JOB % 2)) = 0 ]; then
  python3 - <<'PY'
s = open("web/worker.js", encoding="utf-8", newline="").read(); a = "if (mt && WEBKIT) options.INITIAL_MEMORY = 1 << 30;"
assert s.count(a) == 1; open("web/worker.js", "w", encoding="utf-8", newline="").write(s.replace(a, ""))
PY
fi
grep -c "options.INITIAL_MEMORY" web/worker.js
E=$(mktemp -d); git clone -q --depth 1 https://github.com/emscripten-core/emsdk.git "$E/emsdk"
(cd "$E/emsdk" && ./emsdk install 6.0.11 && ./emsdk activate 6.0.11) > /dev/null 2>&1
. "$E/emsdk/emsdk_env.sh" > /dev/null 2>&1
sh web/build.sh > "$E/build.txt" 2>&1 || { tail -20 "$E/build.txt"; exit 1; }
npm install --no-save --no-package-lock --silent playwright@1.56.1
npx playwright install --with-deps webkit > "$E/pw.txt" 2>&1 || { tail -5 "$E/pw.txt"; exit 1; }
node web/webkit.js 3; code=$?
[ $((JOB % 2)) = 0 ] && echo "RESULT job $JOB without the repair: exit $code (has to be 1)" || echo "RESULT job $JOB with the repair: exit $code (has to be 0)"
