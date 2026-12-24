# Lab: PERF=1 late.sh bank ...: where the time goes, by function
(sudo apt-get update -qq; sudo apt-get install -y -qq linux-tools-common "linux-tools-$(uname -r)" || sudo apt-get install -y -qq linux-tools-azure) > /dev/null 2>&1 || true
P=$(command -v perf || ls /usr/lib/linux-tools/*/perf | head -1)
sudo sysctl -q kernel.perf_event_paranoid=-1 kernel.kptr_restrict=0 || true
g++ -O3 -g1 -fno-inline-functions-called-once -march=native -std=c++17 -pthread -DENGINE='"/tmp/engine.cpp"' tools/lab/late.cpp -o late
$P record -F 1500 -g -o out/perf.data ./late bank "$LEXFILE" bank.tsv $JOB $JOBS 2 "$1" > out/bank-$JOB.jsonl 2> out/record.txt || (cat out/record.txt; exit 1)
$P report -i out/perf.data --stdio --no-children -g none -s symbol 2> /dev/null | grep -v '^#' | grep -v '^$' | cut -c1-150 | head -40
echo; echo "with what they call:"
$P report -i out/perf.data --stdio --children -g none -s symbol 2> /dev/null | grep -v '^#' | grep -v '^$' | cut -c1-150 | head -60
rm -f out/perf.data
