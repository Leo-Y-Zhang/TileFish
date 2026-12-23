#!/bin/sh
# Builds kingbble_bot inside a Kingbble checkout:   tools/build_kingbble_bot.sh /path/to/Kingbble
# Kingbble (github.com/Tello-P/Kingbble) is GPL-3.0.  Needs CMake and a C++20 compiler.
set -e
K=${1:?usage: build_kingbble_bot.sh KINGBBLE_DIR}
HERE=$(cd "$(dirname "$0")" && pwd)
cp "$HERE/kingbble_bot.cpp" "$K/engine/apps/kingbble_bot.cpp"
cd "$K"
grep -q kingbble_bot engine/CMakeLists.txt || cat >> engine/CMakeLists.txt <<'EOF'
add_executable(kingbble_bot apps/kingbble_bot.cpp)
target_link_libraries(kingbble_bot PRIVATE kingbble_engine)
EOF
# Its own release build (-O3, link-time optimisation), but for this machine's CPU.
{
  cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DKINGBBLE_ARCH=native -DKINGBBLE_BUILD_TESTS=OFF -DKINGBBLE_TOOLS=OFF &&
    cmake --build build -j"$(nproc)" --target kingbble_bot
} > build.log 2>&1 || { tail -40 build.log; exit 1; }
cp build/engine/kingbble_bot kingbble_bot
echo "built $K/kingbble_bot"

# Record exactly what was built, so every match can name its opponent (pass this file
# to tools/referee.py with --a-info or --b-info).
{
  echo "engine: Kingbble $(git describe --tags 2>/dev/null || echo '(no tag)')"
  echo "commit: $(git rev-parse HEAD 2>/dev/null || echo unknown)"
  echo "tracked files changed: $(git status --porcelain --untracked-files=no 2>/dev/null | wc -l | tr -d ' ') (engine/CMakeLists.txt, two lines that add kingbble_bot)"
  echo "toolchain: $(c++ --version | head -n 1), its CMake release build (-O3, LTO) with -march=native"
  echo "built: $(date -u +%Y-%m-%dT%H:%M:%SZ)"
  echo "settings: the parts and settings of its author's matches (tools/kingbble_bot.cpp), one clock for all of them"
} > kingbble_bot.provenance
cat kingbble_bot.provenance
