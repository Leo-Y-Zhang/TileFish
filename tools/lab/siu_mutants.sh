#!/bin/sh
# Each rule of tools/test_siu.py seen failing: the engine without it.   (lab only)
m() {  # name, sed expression, tests
  sed "$2" tilefish.cpp > /tmp/m.cpp
  cmp -s /tmp/m.cpp tilefish.cpp && echo "$1: NOT CHANGED"
  g++ -O2 -std=c++17 -pthread /tmp/m.cpp -o tilefish-m || return 0
  echo "$1: $(TILEFISH=./tilefish-m timeout 400 /tmp/v/bin/python -m pytest -q tools/test_siu.py -k "$3" 2>&1 | tail -1)"
}
m "stop is not obeyed" 's/if (busy_ \&\& g_stopped == 0) g_stopped = steady_s();/;/' "stop"
m "isready loads nothing" 's/if (preload_ \&\& /if (false \&\& /' "word_list"
m "lower case word lists" 's/{code, to_upper(code)}/{code}/' "word_list"
m "the table is made in the search" 's/app_.eng().endgame().resize_tt(hash_bits_);/app_.eng();/' "large_table"
m "depth of an endgame" 's/ep.max_depth = cfg.endgame_depth;/;/' "macondos_own"
m "busy is not said" 's/} else if (busy_) {/} else if (false) {/' "busy"
m "through tiles unmarked" 's/(m.tiles\[i++\] != 0) == through/false/' "wrong"
m "a refused position is kept" 's/^    ready_ = false;/    ;/' "wrong"
m "clocks not read" 's/clock_ >= 0) {/false) {/' "clocks"
m "nothing told during a search" 's/if (watch \&\& el >= next_watch)/if (false)/' "stop or fixed"
