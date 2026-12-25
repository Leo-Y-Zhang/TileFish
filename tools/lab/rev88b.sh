#!/bin/bash
# Lab: second review of the shared memory of the endgame solvers.  Writes into out/.
S=eba9767ebad0a974ff746560480381fbd5b280da
t0=$SECONDS; say() { echo "[$((SECONDS - t0)) s] $*"; }
gzip -dc tools/lab/eg_positions.tsv.gz > /tmp/pos.tsv
git show $S:tilefish.cpp > /tmp/norm.cpp
git show 592defe:tilefish.cpp > /tmp/before.cpp
sed -e 's/MAX_FILLS = (size_t)1 << 17;/MAX_FILLS = (size_t)1 << 7;/' -e 's/MAX_PLAYS = (size_t)1 << 19;/MAX_PLAYS = (size_t)1 << 9;/' /tmp/norm.cpp > /tmp/tiny.cpp
echo "limits changed: $(diff /tmp/norm.cpp /tmp/tiny.cpp | grep -c '^>')"
python3 - <<'PY'
s = open("/tmp/tiny.cpp", encoding="utf-8").read()
a = "        old.clear();\n        fill_.clear();"
assert s.count(a) == 1
open("/tmp/mut.cpp", "w", encoding="utf-8").write(s.replace(a, "        fill_.clear();"))
PY
(git clone -q --depth 1 https://github.com/emscripten-core/emsdk.git /tmp/emsdk && cd /tmp/emsdk && ./emsdk install 6.0.11 > /dev/null 2>&1 && ./emsdk activate 6.0.11 > /dev/null 2>&1) &
em=$!
b() { g++ -std=c++17 -pthread "$@" tools/lab/rev88b.cpp; }
b -O2 -DENGINE='"/tmp/norm.cpp"' -o /tmp/norm & p1=$!
b -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -DENGINE='"/tmp/tiny.cpp"' -o /tmp/tiny & p2=$!
b -O1 -g -fsanitize=thread -DENGINE='"/tmp/tiny.cpp"' -o /tmp/tsan & p3=$!
wait $p1 $p2 $p3
b -O1 -g -fsanitize=address -DENGINE='"/tmp/mut.cpp"' -o /tmp/mut & p1=$!
wait $p1 $em; say built
LIM=100
r() { local n=$1 e=$2; shift 2; timeout $LIM "/tmp/$e" ENABLE.txt /tmp/pos.tsv "$@" > "out/$n.txt" 2> "out/$n.err"; echo "$n: exit $?, $(wc -l < "out/$n.txt") lines, $(grep -c 'ERROR\|runtime error\|WARNING: Thread' "out/$n.err") reports"; }
{ r norm_fixed norm fixed 1 40; r norm_fixed64 norm fixed 64 40; r norm_solve norm solve 1 12; } &  q1=$!
{ r tiny_lists8 tiny lists 8 25; r tiny_lists64 tiny lists 64 25; r mut_lists64 mut lists 64 25; r mut_fixed64 mut fixed 64 40; } & q2=$!
{ r tiny_fixed8 tiny fixed 8 40; r tiny_fixed64 tiny fixed 64 40; } & q3=$!
# the browser builds
. /tmp/emsdk/emsdk_env.sh > /dev/null 2>&1
git show $S:web/build.sh | sed '/EXPORT_NAME=Tilefish /d' > web/build.sh
git show $S:web/memory.js > web/memory.js
sh web/build.sh > out/build.txt 2>&1 || tail -5 out/build.txt
mkdir -p /tmp/old
tar --exclude=.git --exclude=out -cf /tmp/all.tar . && tar -xf /tmp/all.tar -C /tmp/old
(cd /tmp/old && rm -rf web/dist && cp /tmp/before.cpp tilefish.cpp && sh web/build.sh > b.txt 2>&1; tail -1 b.txt; cmp web/dist/tilefish-mt.wasm $OLDPWD/web/dist/tilefish-mt.wasm) & w2=$!
wait $w2 $q1 $q2 $q3; say "browser builds and first checks done"
{ r tiny_solve8 tiny solve 8 12; } & q1=$!
{ r tiny_solve64 tiny solve 64 12; } & q2=$!
{ r tiny_bag8 tiny bag 8 4; r tsan_bag8 tsan bag 8 3; } & q3=$!
{ r tiny_bag64 tiny bag 64 4; r tsan_bag64 tsan bag 64 2; } & q4=$!
wait $q1 $q2 $q3 $q4; say "second checks done"
# speed with the normal limits, by the share: the same nodes, alone on the machine
gzip -dc tools/lab/eg_twoblanks.tsv.gz > /tmp/two.tsv
for f in pos two; do for T in 1 8 16 64 256 1; do
  e=40; [ $f = two ] && e=$(( $(wc -l < /tmp/two.tsv) / 25 + 1 ))
  NODES=1500 timeout 60 /tmp/norm ENABLE.txt /tmp/$f.tsv fixed $T $e > out/speed_${f}_$T.txt 2> out/speed_${f}_$T.err; echo "speed $f, as with $T threads: exit $?, $(tail -1 out/speed_${f}_$T.err), same answers as with 1: $(cmp -s out/speed_${f}_1.txt out/speed_${f}_$T.txt && echo yes || echo no)"
done; done; say "speed done"
for k in 1 2 3 4 5 6; do
  (cd /tmp/old && timeout 170 node web/memory.js 3; echo "exit $?") > out/js_old$k.txt 2>&1; echo "before, run $k: $(tr '\n' ' ' < out/js_old$k.txt | cut -c1-330)"
  [ $k -gt 3 ] && continue
  (timeout 170 node web/memory.js 3; echo "exit $?") > out/js_new$k.txt 2>&1; echo "new, run $k: $(tr '\n' ' ' < out/js_new$k.txt | cut -c1-330)"
done
say end
