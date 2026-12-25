#!/bin/bash
# webkit.sh BROWSER GAMES SECS
python3 - <<'PY'
s = open("tilefish.cpp", encoding="utf-8", newline="").read().replace("\r\n", "\n")
def sub(a, b):
    global s
    assert s.count(a) == 1, (s.count(a), a); s = s.replace(a, b)
i = s.index("#include "); s = s[:i] + "#ifdef __EMSCRIPTEN__\n#include <emscripten/heap.h>\n#include <emscripten.h>\n#endif\n#include <exception>\n" + s[i:]
sub('    else if (cmd == "version") std::cout', '''    else if (cmd == "heap") {
#ifdef __EMSCRIPTEN__
      std::cout << emscripten_get_heap_size() / 1048576 << "\\n";
#endif
    }
    else if (cmd == "version") std::cout''')
i = s.index("tf_run("); j = s.index("{", i) + 1
s = s[:j] + '''
  static const bool told = (std::set_terminate([] {
    try { if (std::current_exception()) std::rethrow_exception(std::current_exception()); std::fprintf(stderr, "terminate: no exception\\n"); }
    catch (const std::exception& e) { std::fprintf(stderr, "terminate: %s\\n", e.what()); }
    catch (...) { std::fprintf(stderr, "terminate: something else\\n"); }
    std::fflush(stderr);
#ifdef __EMSCRIPTEN__
    EM_ASM({ console.error("STACK " + new Error().stack); });
#endif
    std::abort();
  }), true);
  (void)told;
''' + s[j:]
open("tilefish.cpp", "w", encoding="utf-8", newline="").write(s)
PY
git clone -q --depth 1 https://github.com/emscripten-core/emsdk.git /tmp/emsdk
(cd /tmp/emsdk && ./emsdk install 6.0.11 && ./emsdk activate 6.0.11) > /dev/null 2>&1
. /tmp/emsdk/emsdk_env.sh > /dev/null 2>&1
sed -i 's/ -O3 -std=c++17/ -O3 -sASSERTIONS=1 --profiling-funcs -std=c++17/; s/="-O3 -std=c++17/="-O3 -sASSERTIONS=1 --profiling-funcs -std=c++17/' web/build.sh; grep -c "ASSERTIONS=1 --profiling-funcs" web/build.sh
sh web/build.sh > /tmp/build.txt 2>&1 || { tail -20 /tmp/build.txt; exit 1; }
npm install --no-save --no-package-lock --silent playwright@1.56.1
npx playwright install --with-deps ${1:-webkit} > /tmp/pw.txt 2>&1 || { tail -5 /tmp/pw.txt; exit 1; }
free -m | head -2; nproc
timeout 1500 node tools/lab/webkit2.js "${1:-webkit}" "${2:-8}" "${3:-1}"
