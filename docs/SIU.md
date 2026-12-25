# Tilefish in other programs (SIU)

Tilefish speaks [SIU](https://github.com/woogles-io/open-protocols/tree/master/siu) (draft 0.3), the open protocol
between crossword-game programs and engines, as UCI is for chess. A program that speaks it can use Tilefish as its engine.

## Macondo

Macondo has one engine setting, the path of the program. In its shell:

    setconfig zig-engine /path/to/tilefish

or, for one session, `MACONDO_ZIG_ENGINE=/path/to/tilefish macondo`. Keep Tilefish's data files (`CSW24.klv2`, `NWL23.win`
and so on) in the folder of the program: they hold its own leave values. Macondo tells the engine where its word lists are.
To go back to Macondo's own engine, set the path of `macondo-zig` again.

What Macondo asks in the protocol's terms works: lists of moves (`gen`), a bot's move (`go auto`), simulations (`sim`),
endgames and readings of the last move (`infer`). What it does not have in Tilefish: pre-endgame tables, heat maps and other
results after a search, and its own additions to the protocol (`autoplay`, `go turn`), so its `autoplay` command needs its
own engine.

## Any other program

Start `tilefish` without arguments, or as `tilefish siu`, and send lines:

    siu
    setoption name Lexicon value ENABLE
    isready
    position cgp 15/15/15/15/15/15/15/15/15/15/15/15/15/15/15 AEINRST/ 0/0 0 -lex ENABLE
    go auto movetime 5000

The answer ends with `bestmove 8G.RETAINS`, or whatever it prefers. Everything on standard output is protocol; messages
for people go to standard error. With `tools/siu_bot.py -- ./tilefish siu` it plays under the project's referee.

| Option | Values | Meaning |
| --- | --- | --- |
| `Lexicon` | a name such as `ENABLE`, `CSW24`, or a file | word list for positions without `-lex`, loaded by the next `isready` |
| `DataPath` | folders, separated by `;` | where `NAME.kwg` or `NAME.txt` is looked for first (also in `lexica/gaddag` below them), then the program's folder |
| `Threads` | 1 to 256; default: all cores | search threads |
| `EndgameHash` | 24 to 192 MB; default 24 | table of the endgame search |
| `Strength` | `champion` (default), `sim`, `static+`, `static` | how `go auto` thinks |

- `go auto` picks the search for the position: simulation, one to four tiles in the bag, or endgame. `movetime` is a maximum. Without
  it the clocks in the position decide (CGP's `-tmr 600000/540000 -ti 5000`, milliseconds; the protocol itself has no
  clocks), and without those the level's own time, 12 seconds.
- Of `movetime` 3% and 3 ms are kept back. What the engine does only with a second or with three of one thread's time (play-outs
  to the end from 20 tiles in the bag; four plies ahead) therefore begins, with one thread, at `movetime 1035` and `3100`.
- `go sim` takes `depth`, `iterations`, `candidates`, `top`, `movetime`, `only`, `also`, `useinference`, `seed` and
  `threads`; without a limit it runs until `stop`. With 2 to 7 tiles in the bag and a `movetime` it tries every legal move, or those of
  `only`, to the end of the game, as `go auto` does there, and those of `also` as often as the best; `wp` then counts what such play-outs miss.
  With `depth`, `iterations`, `candidates` or no `movetime` it is the usual simulation there, too.
- A word list is loaded before the position that needs it is answered, not during a search: `movetime` starts at `go`.
- `go gen top 10` lists moves by static equity, `go endgame` solves with an empty bag (as deep as `depth` says), `go infer` reads the last move, given
  as `-lm 8G.S(CAT)TER 10` or in `moves`.
- Tiles the opponent is known to hold are used: a simulation deals them. Only the classic board and English tiles are known.

## What is missing

- `go peg`: `go auto` solves the pre-endgame with one tile in the bag, with two or three if there is a second for the move and with four
  if there are three, but not with counts of wins, draws and losses. Its `info peg move` lines give `points` and `spread` only: points
  of the 8, 36, 120 or 330 sets of tiles that the bag may hold, an estimate but for one tile.
- Endgames report their final line, not one for each depth, and only the best move; `top`, `only`, `also` and `firstwin`
  are answered with `info string ignored`. So is `stopcondition`.
- `result` queries are answered with `unsupported-result`. There is no `ponder`: the protocol has none.

## Checks

`tools/test_siu.py` drives sessions line by line. `tools/siu_macondo/run.sh` runs the protocol's conformance tool and then
Macondo's own SIU client, which loads Tilefish, plays whole games and checks every move.
