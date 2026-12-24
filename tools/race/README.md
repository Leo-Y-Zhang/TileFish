# Speed race

How fast Tilefish, MAGPIE and Macondo are at the same tasks, on one machine, one after the other. The results are in the
[README](../../README.md#speed-next-to-magpie-and-macondo-csw24-december-2026).

## Run it

On Linux (x86-64, 16 GB of memory, 25 GB of disk) with git, g++, clang 15 or newer and its `llvm-profdata`, make, curl
and python3:

```sh
git clone https://github.com/TilefishDev/TileFish.git && cd TileFish
bash tools/race/run.sh          # about 4 hours; "run.sh quick" takes 25 minutes and only shows that everything runs
cat race/table.md               # the tables; every measurement is in race/results.tsv, race/eg/ and race/check/
```

It fetches and builds everything itself, pinned: MAGPIE `a855897a74b7` (0.2.0, its `make release`, guided by a profile,
with its own data), Macondo `47c8c952c477` (1.0.8, Zig, `ReleaseFast`, with its word map and rack tables) and the CSW24
word graph. Tilefish is built as `build.sh` builds it, without a profile.

By hand, from the folder `race/` that the script leaves (M and Z are the two checkouts, D is Macondo's data; `D-same` and
`same/CSW24.kwg` have MAGPIE's leave values instead of their own):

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

Static play and simulation are timed in two set-ups:

* **As they ship**: each engine with its own leave values, and MAGPIE with **PAT**, its learned term for what a play
  opens on the board. PAT is on by default and costs time that the other two do not spend.
* **The same values**: MAGPIE's leave values for all three, and MAGPIE without PAT. Then all three look for the same
  plays, which the script checks: with 14 or more tiles in the bag, so that no play leaves fewer than 7, the best play of
  every position, and the 15 candidates of every simulation, must have the same values in all three. (Below that, each
  engine adjusts for a bag that is nearly empty in its own way.)

The tasks:

* **Best static play.** The best move by score and leave value in midgame positions (7 to 80 tiles in the bag) of 60
  games that Tilefish played against itself. All positions are done 10 times over and the fastest time counts. In
  random order each position is new; in the order of play Tilefish still knows the lines that the last move left
  alone, as it does in a game. (It forgets all lines after 2,000, about 67 new positions, so a position done again is
  new to it.) The cross-checks of a board are worked out when it is loaded, before the clock starts,
  in all three.
* **Simulation.** 20 midgame positions, the 15 best candidates by static value, two plies, and 1,000 or 10,000
  play-outs of every candidate with none dropped. A *position* is one move made on the board: the candidate and the plies after
  it. All three engines count just that in their own code (`R.positions` in Tilefish, `node_count` in MAGPIE's
  `random_variable.c`, `nodes` in Macondo's `sim.zig`), so a play-out of two plies is three positions, and the numbers of
  play-outs printed must be the same (MAGPIE overshoots by a few). All three remember the best plays of earlier play-outs
  and use them when a rack comes up again; that counts for them, as in a real search.
  MAGPIE also makes a table of the position (its census) at the start of a simulation, inside the clock, where it
  expects that to pay; the table of results says in how many of the 20 simulations it did.
* **Endgames.** The first position with an empty bag of 300 other games of the same kind; no engine was developed on
  them. *Proven*: the engine says within the time that its value is exact (`solved` in Tilefish, `exact` in Macondo; in MAGPIE the depth that its own
  play chooser takes as exact). *Right*: the value it had when the time was over is the exact one, proven or not. The
  exact values are the proven ones of any run, and each engine first gets 20 seconds an endgame on 4 threads to prove
  what it can; no two engines may prove different values. Macondo is timed both
  deepening step by step (`id`, which gives it an answer whenever it is stopped) and searching to the end at once, its
  default. It is asked through its own protocol and empties its table (16 MB for 0.1 s, 64 MB for 1 s) inside the clock, as
  it does in a game: about 3 and 10 ms. MAGPIE's is emptied outside it, as in its own benchmark.
