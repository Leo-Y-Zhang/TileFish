#!/bin/sh
# Lab: how many spans, word lookups and repeated lines a simulated move takes (build with the counters).
set -e
sed 's/std::printf("all: /{ const double n1 = (double)GS.gens; std::printf("a move: new racks %.2f, frontier %.0f, lines %.1f (seen before in this position %.1f), spans %.0f (above the best %.0f, searched %.1f), masks made %.1f (subsets looked up %.0f), subsets %.0f, promising %.1f, words tried %.1f\\n", GS.racks \/ n1, GS.frontier \/ (double)GS.racks, GS.lines \/ n1, GS.line_hit \/ n1, GS.spans \/ n1, GS.above \/ n1, GS.popped \/ n1, GS.masks \/ n1, GS.looked \/ n1, GS.subs \/ n1, GS.promising \/ n1, GS.tried \/ n1); }\n  std::printf("all: /; s/        const auto cands = sim.candidates(P, ncand);/        LINE_SEEN.clear(); const auto cands = sim.candidates(P, ncand);/' tools/lab/speedlab.cpp > tools/lab/stats.cpp
g++ -O2 -std=c++17 -pthread tools/lab/stats.cpp -o stats
(./stats "$LEXFILE" 6 60 4 2 > out/a.txt; echo "4 candidates, 60 deals, 2 plies"; cat out/a.txt) & (./stats "$LEXFILE" 6 600 2 2 > out/b.txt) & (./stats "$LEXFILE" 6 300 2 4 > out/c.txt) & wait
echo "2 candidates, 600 deals, 2 plies"; cat out/b.txt; echo "2 candidates, 300 deals, 4 plies"; cat out/c.txt
