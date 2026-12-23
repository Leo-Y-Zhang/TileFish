#!/bin/sh
# Lab: where a simulation spends its time, by function and by source line.   profile.sh [speedlab arguments after the lexicon]
set -e
[ $# -gt 0 ] || set -- 12 300
g++ -O3 -march=native -std=c++17 -pthread -g1 tools/lab/speedlab.cpp -o speedlab
(sudo apt-get update -qq; sudo apt-get install -y -qq linux-tools-common "linux-tools-$(uname -r)" || sudo apt-get install -y -qq linux-tools-azure) > /dev/null 2>&1 || true
P=$(command -v perf || ls /usr/lib/linux-tools/*/perf | head -1)
sudo sysctl -q kernel.perf_event_paranoid=-1 kernel.kptr_restrict=0 || true
./speedlab "$LEXFILE" "$@"
$P record -F 2500 -o out/perf.data ./speedlab "$LEXFILE" "$@" > out/run.txt 2> out/record.txt || (cat out/record.txt; exit 1)
$P report -i out/perf.data --stdio --no-children -s symbol 2> /dev/null | grep -v '^#' | grep -v '^$' | head -25
$P script -i out/perf.data -F ip,sym,srcline 2> /dev/null | grep -o 'tilefish.cpp:[0-9]*' > out/all_lines.txt || true
python3 - <<'P'
import collections
c = collections.Counter(int(x.split(":")[1]) for x in open("out/all_lines.txt"))
src = open("tilefish.cpp", encoding="utf-8").read().split("\n")
total = sum(c.values()) or 1
print("lines: %d samples" % total)
for n, k in c.most_common(90):
    print("%5.1f%% %6d  %s" % (100 * k / total, n, src[n - 1].strip()[:130]))
# by function: the nearest line above that starts one
import re
f = collections.Counter()
for n, k in c.items():
    i = n - 1
    while i > 0 and not re.match(r"^(  )?(  )?[A-Za-z_].*[)] (const )?[{]$", src[i]): i -= 1
    f[src[i].strip()[:90]] += k
print("functions, by where their lines are:")
for name, k in f.most_common(30): print("%5.1f%%  %s" % (100 * k / total, name))
P
rm -f out/perf.data out/all_lines.txt
