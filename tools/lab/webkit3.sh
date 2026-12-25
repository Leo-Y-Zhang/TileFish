#!/bin/bash
# webkit3.sh BROWSER GAMES SECS: what is thrown, and at which size of the memory.  Odd jobs start with all the memory there may be (1 GB),
# so that it never has to grow; even ones as the page does (256 MB, grows).
python3 - <<'PY'
s = open("tilefish.cpp", encoding="utf-8", newline="").read().replace("\r\n", "\n")
def sub(a, b):
    global s
    assert s.count(a) == 1, (s.count(a), a); s = s.replace(a, b)
i = s.index("#include "); s = s[:i] + "#ifdef __EMSCRIPTEN__\n#include <emscripten/heap.h>\n#include <emscripten.h>\n#endif\n#include <exception>\n#include <typeinfo>\n#include <atomic>\n" + """
#ifdef __EMSCRIPTEN__
static std::atomic<const char*> g_thrown{nullptr};
static std::atomic<int> g_throws{0}, g_thrown_heap{0};
extern "C" {
[[noreturn]] void __real___cxa_throw(void*, void*, void* (*)(void*));
[[noreturn]] void __wrap___cxa_throw(void* e, void* t, void* (*d)(void*)) {
  g_thrown = ((const std::type_info*)t)->name(); ++g_throws; g_thrown_heap = (int)(emscripten_get_heap_size() / 1048576);
  __real___cxa_throw(e, t, d);
}
}
#endif
""" + s[i:]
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
    const char* const what = g_thrown.load();
    EM_ASM({ console.error("STACK thrown " + UTF8ToString($0) + ", " + $1 + " times, heap then " + $2 + " MB, heap now " + $3 + " MB"); },
           what ? what : "nothing", g_throws.load(), g_thrown_heap.load(), (int)(emscripten_get_heap_size() / 1048576));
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
sed -i 's/ -O3 -std=c++17/ -O3 -sASSERTIONS=1 --profiling-funcs -Wl,--wrap=__cxa_throw -std=c++17/; s/="-O3 -std=c++17/="-O3 -sASSERTIONS=1 --profiling-funcs -Wl,--wrap=__cxa_throw -std=c++17/' web/build.sh; grep -c "ASSERTIONS=1 --profiling-funcs -Wl,--wrap=__cxa_throw" web/build.sh
[ $((JOB % 2)) = 1 ] && sed -i 's/-sINITIAL_MEMORY=256MB/-sINITIAL_MEMORY=1GB/' web/build.sh; grep -o "sINITIAL_MEMORY=[0-9A-Z]*" web/build.sh
sh web/build.sh > /tmp/build.txt 2>&1 || { tail -20 /tmp/build.txt; exit 1; }
npm install --no-save --no-package-lock --silent playwright@1.56.1
npx playwright install --with-deps ${1:-webkit} > /tmp/pw.txt 2>&1 || { tail -5 /tmp/pw.txt; exit 1; }
free -m | head -2; nproc
timeout 1500 node tools/lab/webkit3.js "${1:-webkit}" "${2:-8}" "${3:-1}"
