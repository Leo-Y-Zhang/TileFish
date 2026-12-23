# Speed race

How fast Tilefish, MAGPIE and Macondo are at the same tasks, on one machine, one after the other. The results are in the
Speed section of the [README](../../README.md#speed-csw24-one-thread-same-machine).

## Run it

On Linux (x86-64, 16 GB of memory) with git, g++, clang 15 or newer and its `llvm-profdata`, make, curl and python3:

```sh
git clone https://github.com/TilefishDev/TileFish.git && cd TileFish
bash tools/race/run.sh          # about 2 hours; "run.sh quick" takes 15 minutes and only shows that everything runs
cat race/table.md               # the table; every measurement is in race/results.tsv and race/eg/
```

It fetches and builds everything itself, pinned: MAGPIE `a855897a74b7` (its `make release`, guided by a profile, with
its own data), Macondo `47c8c952c477` (1.0.8, Zig, `ReleaseFast`, with its own leave values, word map and rack
tables) and the CSW24 word graph. Tilefish is built as `build.sh` builds it and uses its own leave values.

By hand, from the folder `race/` that the script leaves (M and Z are the two checkouts, D is Macondo's data):

```sh
./tilefish static ../CSW24.kwg static-shuffled.cgp 10            # microseconds a position, the best of 10 rounds
(cd $M && bin/magpie_bot static $OLDPWD/static-shuffled.cgp 10)  # the same; add "-pat none" to switch PAT off
BENCH_MODE=wmp BENCH_RIT=1 $Z/bin/macondo-zig-bench static-shuffled.macondo 10 $D
./tilefish sim ../CSW24.kwg sim.cgp 1000 4                       # 1,000 play-outs a candidate, 4 threads
(cd $M && bin/magpie_bot sim $OLDPWD/sim.cgp 1000 4)
BENCH_MODE=sim BENCH_RIT=1 BENCH_PLIES=2 BENCH_THREADS=4 $Z/bin/macondo-zig-bench sim.macondo 1000 $D
./tilefish endgame ../CSW24.kwg endgame.cgp 1000 1               # 1,000 ms an endgame, 1 thread
(cd $M && bin/magpie_bot endgame $OLDPWD/endgame.cgp 1000 1)
python3 ../tools/race/race_macondo.py $Z/bin/macondo-zig $D endgame.cgp 1000 1
```

## What is measured

Every engine is asked through its own library or its own benchmark program, reads the same files of positions, and has
loaded everything before the clock starts. All three count by the clock on the wall.

* **Best static play.** The best move by score and leave value in midgame positions (7 to 80 tiles in the bag) of 60
  games that Tilefish played against itself. All positions are done 10 times over and the fastest time counts. In
  random order each position is new; in the order of play Tilefish still knows the lines that the last move left
  alone, as it does in a game. MAGPIE and Macondo have worked out the cross-checks of a board when they load it, before
  the clock starts; Tilefish does that inside the clock.
* **Simulation.** 20 midgame positions, 15 candidates by each engine's own static value, two plies, and 1,000 play-outs
  of every candidate with none dropped. A *position* is one move made on the board: the candidate and the plies after
  it. All three engines count just that in their own code (`R.positions` in Tilefish, `node_count` in MAGPIE's
  `random_variable.c`, `nodes` in Macondo's `sim.zig`), so a play-out of two plies is three positions, and the totals
  printed must be the same. What an engine remembers from one play-out to the next counts for it, as in a real search.
* **Endgames.** Every eighth of 2,294 endgames with an empty bag from the study's games. *Proven*: the engine says
  within the time that its value is exact. MAGPIE does not say so: it searches deeper until the time is over. *Right*:
  the value it had when the time was over is the exact one. This can be counted for all three. The exact
  values are the proven ones, and no two engines may prove different values.
  Macondo is asked through its own protocol and empties its table (16 MB for 0.1 s, 64 MB for 1 s) inside the clock, as it
  does in a game; MAGPIE's is emptied outside it, as in its own benchmark.

**PAT** is a learned term of MAGPIE's for what a play opens on the board. It is on by default and costs time that the
other two do not spend, so MAGPIE is timed with and without it.
