#!/bin/sh
# Lab: where a simulation spends its time, by source line and by function.
set -e
g++ -O3 -march=native -std=c++17 -pthread -g1 tools/lab/speedlab.cpp -o speedlab
(sudo apt-get update -qq; sudo apt-get install -y -qq linux-tools-common "linux-tools-$(uname -r)" || sudo apt-get install -y -qq linux-tools-azure) > /dev/null 2>&1 || true
P=$(command -v perf || ls /usr/lib/linux-tools/*/perf | head -1)
sudo sysctl -q kernel.perf_event_paranoid=-1 kernel.kptr_restrict=0 || true
./speedlab "$LEXFILE" 6 200
$P record -F 1500 -o out/perf.data ./speedlab "$LEXFILE" 12 300 > out/run.txt 2> out/record.txt || (cat out/record.txt; exit 1)
cat out/run.txt
$P report -i out/perf.data --stdio --no-children -s symbol 2> /dev/null | grep -v '^#' | grep -v '^$' | head -40
$P script -i out/perf.data -F ip,sym 2> /dev/null | awk '{print $1}' | sort | uniq -c | sort -rn > out/ips.txt
B=$(readelf -lW speedlab | awk '$1=="LOAD" && $7 ~ /E/ {print $3, $2; exit}'); echo "text segment $B"
$P script -i out/perf.data -F ip,sym,srcline 2> /dev/null | grep -o 'tilefish.cpp:[0-9]*' | sort | uniq -c | sort -rn > out/lines.txt || true
head -5 out/lines.txt; wc -l out/lines.txt
rm -f out/perf.data
