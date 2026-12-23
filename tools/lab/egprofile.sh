#!/bin/bash
# Lab: where the endgame solver's time goes, by function and by line.   egprofile.sh MS EVERY
set -e
(sudo apt-get update -qq; sudo apt-get install -y -qq linux-tools-common "linux-tools-$(uname -r)" || sudo apt-get install -y -qq linux-tools-azure) > /dev/null 2>&1 || true
P=$(command -v perf || ls /usr/lib/linux-tools/*/perf | head -1)
sudo sysctl -q kernel.perf_event_paranoid=-1 kernel.kptr_restrict=0 || true
gzip -dc tools/lab/eg_positions.tsv.gz > /tmp/positions.tsv; gzip -dc tools/lab/eg_values.tsv.gz > /tmp/values.tsv
g++ -O3 -g -march=native -std=c++17 -pthread tools/lab/eglab.cpp -o eglab
$P record -F 2500 -o out/perf.data ./eglab "$LEXFILE" /tmp/positions.tsv /tmp/values.tsv $1 1 0.01 $2 > out/run.txt 2> out/record.txt || (cat out/record.txt; exit 1)
cat out/run.txt
$P report -i out/perf.data --stdio --no-children -s symbol 2> /dev/null | grep -v '^#' | grep -v '^$' | cut -c1-150 | head -${3:-22}
$P script -i out/perf.data -F ip,sym,srcline 2> /dev/null | grep -o 'tilefish.cpp:[0-9]*' > out/all_lines.txt || true
python3 - <<'Y'
import collections
src = open("tilefish.cpp", encoding="utf-8").read().split("\n")
c = collections.Counter(int(x.split(":")[1]) for x in open("out/all_lines.txt"))
n = sum(c.values())
for l, k in c.most_common(70): print("%5.1f%% %6d  %s" % (100 * k / n, l, src[l - 1].strip()[:150]))
Y
rm -f out/perf.data out/all_lines.txt
