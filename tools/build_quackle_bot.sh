#!/bin/sh
# Builds quackle_bot inside a Quackle checkout, with Quackle's own files for a word list:
#   tools/build_quackle_bot.sh /path/to/quackle CSW24.txt
# Quackle (github.com/quackle/quackle) keeps its engine in a library without Qt; only its
# tools that turn a word list (one word a line) into its .dawg and .gaddag files need Qt
# (Debian and Ubuntu: qt6-base-dev).  Also needs cmake and a C++17 compiler.
set -e
usage="usage: build_quackle_bot.sh QUACKLE_DIR WORDLIST.txt"
Q=$(cd "${1:?$usage}" && pwd)
W=${2:?$usage}
W=$(cd "$(dirname "$W")" && pwd)/$(basename "$W")
HERE=$(cd "$(dirname "$0")" && pwd)
LEX=$(basename "$W" .txt | tr '[:upper:]' '[:lower:]')  # csw24, as Quackle names its files
FLAGS="-O3 -march=native -DNDEBUG"

cmake -S "$Q/quacker" -B "$Q/build" -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE=$FLAGS" \
  -DCMAKE_INTERPROCEDURAL_OPTIMIZATION=ON > "$Q/build.log" 2>&1 &&
  cmake --build "$Q/build" -j4 --target libquackle makeminidawg makegaddag >> "$Q/build.log" 2>&1 ||
  { tail -40 "$Q/build.log"; exit 1; }
mkdir -p "$Q/bin"
c++ -std=c++17 $FLAGS -flto=auto -Wall -I"$Q" "$HERE/quackle_bot.cpp" "$Q/test/trademarkedboards.cpp" \
  "$Q/build/libquackle/libquackle.a" -pthread -o "$Q/bin/quackle_bot"

# The word list.  The tools read ../data/alphabets, and makeminidawg takes its files by name:
# the words, those that a second, smaller list also has, and playability values (none here).
mkdir -p "$Q/botdata/lexica"
cd "$Q/botdata"
cp "$W" dawginput.raw
: > smaller.raw
: > playabilities.raw
"$Q/build/makeminidawg/makeminidawg" > makedawg.log
"$Q/build/makegaddag/makegaddag" -f dawginput.raw -o output.gaddag > makegaddag.log
mv output.dawg "lexica/$LEX.dawg"
mv output.gaddag "lexica/$LEX.gaddag"
rm dawginput.raw smaller.raw playabilities.raw
words=$(sed -n 's/^encodable words: \(.*\), unencodable words: 0$/\1/p' makedawg.log)
[ "$words" = "$(wc -l < "$W" | tr -d ' ')" ] || { echo "words left out of $LEX.dawg"; cat makedawg.log; exit 1; }
# A .dawg carries a hash of its words after one byte, so the list can be compared with
# the one Quackle ships under the same name.
list_hash() { od -An -tx1 -j1 -N16 "$1" | tr -d ' \n'; }
if [ ! -f "$Q/data/lexica/$LEX.dawg" ]; then same="Quackle ships none of this name"
elif [ "$(list_hash "$Q/data/lexica/$LEX.dawg")" = "$(list_hash "lexica/$LEX.dawg")" ]; then same="the same words as the $LEX.dawg Quackle ships"
else same="NOT the same words as the $LEX.dawg Quackle ships"; fi
echo "built $Q/bin/quackle_bot"

# Record exactly what was built, so every match can name its opponent (pass this file
# to tools/referee.py with --a-info or --b-info).
{
  echo "engine: Quackle"
  echo "commit: $(git -C "$Q" rev-parse HEAD 2>/dev/null || echo unknown)"
  echo "tracked files changed: $(git -C "$Q" status --porcelain --untracked-files=no 2>/dev/null | wc -l | tr -d ' ')"
  echo "toolchain: $(c++ --version 2>&1 | head -n 1), $FLAGS -flto"
  echo "built: $(date -u +%Y-%m-%dT%H:%M:%SZ)"
  echo "word list: $words words, hash $(list_hash "lexica/$LEX.dawg" | cut -c1-8), $same; .dawg and .gaddag made by its makeminidawg and makegaddag"
  echo files | "$Q/bin/quackle_bot" "$Q" "$LEX" 1
} > "$Q/bin/quackle_bot.provenance"
cat "$Q/bin/quackle_bot.provenance"
