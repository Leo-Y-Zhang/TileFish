#!/bin/bash
# Lab: whole solves on one thread, main against the new branch, node for node: by ONE solver, so that each solve has the same
# salt in both.  Then main against itself with four solvers side by side: what chance alone does to the counts.
set -e
gzip -dc tools/lab/eg_positions.tsv.gz > /tmp/positions.tsv; gzip -dc tools/lab/eg_values.tsv.gz > /tmp/values.tsv
git show origin/main:tilefish.cpp > /tmp/was.cpp; git show origin/endgame-threads-2:tilefish.cpp > /tmp/now.cpp
for n in was now; do g++ -O3 -march=native -std=c++17 -pthread -DENGINE="\"/tmp/$n.cpp\"" tools/lab/eglab.cpp -o eglab_$n & done; wait
one() { cp /tmp/values.tsv /tmp/v.tsv; PICKS=out/$2.tsv ./eglab_$1 "$LEXFILE" /tmp/positions.tsv /tmp/v.tsv 30000 $3 0.01 $4 3 > /dev/null; cut -f1-5,7 out/$2.tsv | grep -P '^\d+\t[^\t]*\t1' > /tmp/$2; }
one was a1 1 48; one now b1 1 48; one was a4 4 32; one was c4 4 32
echo "one solver, main against new: $(wc -l < /tmp/a1) and $(wc -l < /tmp/b1) solved, $(awk -F'\t' '{s+=$5} END{print s}' /tmp/b1) nodes, $(diff /tmp/a1 /tmp/b1 | grep -c '^>') different"
echo "four solvers, main against main: $(wc -l < /tmp/a4) solved, $(diff /tmp/a4 /tmp/c4 | grep -c '^>') different"
