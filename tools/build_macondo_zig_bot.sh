#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds Macondo 1.0 or later and lays out its data for tools/macondo_zig_bot.py (Linux, x86-64):
#   tools/build_macondo_zig_bot.sh MACONDO_DIR DATA_DIR LEXICON [MODE [NUMBER [MODEL]]]
# LEXICON.kwg, the word graph the referee's list was made from, must be in the current folder
# (tools/research-lexicon.sh).  Everything else is what Macondo itself plays with, pinned by SHA-256: the
# leave values that it fetches for the word list and, for the mode "net", its value net and ONNX Runtime.
# What was built is written to MACONDO_DIR/bin/macondo-zig.provenance, for the referee's --b-info.
set -e
M=${1:?usage: build_macondo_zig_bot.sh MACONDO_DIR DATA_DIR LEXICON [MODE [NUMBER [MODEL]]]}
D=${2:?data folder}
LEX=${3:?lexicon}
ZIG=0.17.1 # the version zigcore/build.zig.zon asks for
ONNX=1.30.0 # and Macondo's own ONNX Runtime (game/ortfetch.go)
NETS=https://huggingface.co/domino14/macondo-value-nets/resolve/f3748d3c1289b7fa9ab6090c7bddb4063a90c3df
case "$LEX" in
  CSW24) LEAVES=9f3266615444d35bc9fe65f0b456fbbcff96c9dd6018f6361b9d860aaef8290d ;;
  NWL23) LEAVES=c9526d6e2e4bd7735e9542dc257a337064ee776048c81773625c4bbfb18cb02a ;;
  *) echo "no pinned leave values for $LEX" >&2; exit 1 ;;
esac
grep -q "\"$ZIG\"" "$M/zigcore/build.zig.zon" || { echo "this Macondo wants another Zig than $ZIG" >&2; exit 1; }

fetch() { # URL FILE SHA256
  mkdir -p "$(dirname "$2")"
  curl -fsSL --retry 3 -o "$2" "$1"
  echo "$3  $2" | sha256sum --check --quiet
}

T=$(mktemp -d)
fetch "https://ziglang.org/download/$ZIG/zig-x86_64-linux-$ZIG.tar.xz" "$T/zig.tar.xz" \
  3581863e3cbcfd0fce0efc682ce7e9e93da96668a977791d356a26d2a7e9b17a
tar -xJf "$T/zig.tar.xz" -C "$T"
TAG=$(git -C "$M" describe --tags --always)
(cd "$M/zigcore" && "$T/zig-x86_64-linux-$ZIG/zig" build -Doptimize=ReleaseFast -Dversion="$TAG" -p "$T/out")
mkdir -p "$M/bin" && cp "$T/out/bin/macondo-zig" "$T/out/bin/macondo-zig-bench" "$M/bin/"

mkdir -p "$D/lexica/gaddag" && cp -r "$M/data/strategy" "$M/data/letterdistributions" "$D/"
cp "$LEX.kwg" "$D/lexica/gaddag/"
fetch "https://woogles.io/wasm/2026/$LEX.klv2" "$D/lexica/gaddag/$LEX.klv2" $LEAVES
net="none"
if [ "$4" = net ]; then
  case "$LEX" in CSW*) own=macondo-tf-csw ;; *) own=macondo-tf ;; esac
  net=${6:-$own}
  case "$net" in
    macondo-tf-csw) sum=831881a2bd011becb9b35332d7ec29ac985576d0a3608fd557ba1b2ced2bb332 ;;
    macondo-tf) sum=14e9dc41f2f5a245409d8e222569747d5b9db0f7a1dd329b3dfd423aa56cee52 ;;
    macondo-tf-selfplay) sum=8a98f1dfb175d66db3cb43f1e2a1e1f95167178d537cf2614afc959c9c02eacb ;;
    *) echo "no pinned net $net" >&2; exit 1 ;;
  esac
  fetch "$NETS/$net/1/model.onnx" "$D/strategy/default/models/$net/1/model.onnx" $sum
  python3 -m pip download --quiet --no-deps --only-binary :all: --python-version 312 --platform manylinux_2_28_x86_64 \
    -d "$T" "onnxruntime==$ONNX"
  wheel=onnxruntime-$ONNX-cp312-cp312-manylinux_2_28_x86_64.whl
  echo "fa688e7891a6aa206636fe7372e27ee75fd17713289f6b4fc7b190e0a7de9328  $T/$wheel" | sha256sum --check --quiet
  mkdir -p "$D/onnxruntime" && unzip -qoj "$T/$wheel" "onnxruntime/capi/libonnxruntime.so.$ONNX" -d "$D/onnxruntime"
  net="$net/1/model.onnx, SHA-256 $sum, on ONNX Runtime $ONNX"
fi
rm -rf "$T"

# The word map, and the table of what each full rack makes and leaves: both only make the engine faster.
{
  echo "setoption name DataPath value $D"
  echo "wordmap make $LEX"
  echo "setoption name RackTables value true"
  echo "position cgp 15/15/15/15/15/15/15/15/15/15/15/15/15/15/15 AEINRST/ 0/0 0 -lex $LEX"
  echo "go gen"
  echo "quit"
} | "$M/bin/macondo-zig" | grep -v "^info gen"
ls -l "$D/lexica" | tail -n +2

{
  echo "engine: Macondo"
  echo "commit: $(git -C "$M" rev-parse HEAD) ($TAG)"
  echo "toolchain: Zig $ZIG, -Doptimize=ReleaseFast, for this machine's processor"
  echo "leave values: Macondo's own for $LEX, SHA-256 $LEAVES"
  echo "net: $net"
  echo "settings: word map and rack tables on; BestBot's search for each phase (tools/macondo_zig_bot.py), its endgames and pre-endgames deepening step by step"
} > "$M/bin/macondo-zig.provenance"
