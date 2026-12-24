#!/bin/bash
# Lab: seed 134 of the stress test: is it the threads or the order?  Trial 3: ALL moves at the root in the wrong order.
mkdir -p out
python3 - <<'P'
s = open("tilefish.cpp", encoding="utf-8", newline="").read().replace("\r\n", "\n")
a = "if (trial_ == 2) std::reverse(idx.begin(), idx.begin() + (long)std::min<size_t>(4, idx.size()));"
assert s.count(a) == 1
open("/tmp/e.cpp", "w").write(s.replace(a, "if (trial_ >= 2) std::reverse(idx.begin(), idx.begin() + (long)std::min<size_t>(trial_ == 3 ? 9999 : 4, idx.size()));"))
P
g++ -O2 -std=c++17 -pthread -DENGINE='"/tmp/e.cpp"' tools/lab/egone.cpp -o egone
lscpu | grep "Model name"
./egone ENABLE.txt 134 "0 2" "1 2 3 4" 5 60 18 > out/a.txt; cat out/a.txt
echo "--- all moves reversed, with the iterations"
./egone ENABLE.txt 134 "3" "1 2 4" 1 300 18 verbose > out/b.txt 2>&1; cat out/b.txt
echo "--- all moves reversed, again"
./egone ENABLE.txt 134 "3" "1 4" 5 120 18 > out/c.txt; cat out/c.txt
