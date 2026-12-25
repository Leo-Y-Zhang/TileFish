# Tilefish for programmers

How to build Tilefish, drive it from another program, and test a change. For analysing games by
hand see [PLAYERS.md](PLAYERS.md); the full manual is the [README](../README.md).

## Build

One C++17 file, no dependencies:

```sh
g++ -O3 -march=native -std=c++17 -pthread tilefish.cpp -o tilefish      # Linux, macOS (clang++), MinGW
cl /O2 /std:c++17 /EHsc tilefish.cpp                                    # Windows, x64 Native Tools prompt
```

`build.sh` and `build.bat` do the same. The downloads leave out `-march=native`, so that they start
on every 64-bit processor; `BUILD.txt` in each names its source commit, compiler and options. The browser version
is built with Emscripten (`sh web/build.sh`).

The program looks for its data (`ENABLE.txt`, `ENABLE.leaves`, `ENABLE.win`, ...) in the current
folder and in its own. `--lexicon FILE` takes a word list, one word a line, or a `.kwg`, which loads
faster (`savekwg FILE` writes one). `--threads N` sets the threads, `--quiet` leaves out the banner,
the prompt and the board.

## The command protocol

Commands go in on standard input, one a line; answers come out on standard output. With `--quiet`
the program says `ready` once its word list is loaded.

| You send | It answers |
|---|---|
| `cgp <CGP>` or `position cgp <CGP>` | nothing, or a line that starts `error:` |
| `go 5 json` | after 5 seconds, one line of JSON (below) |
| `go 5 json include 8D WORD` | the same, with a comparison of that move with the best one, for which half of the time is kept (with one to four tiles in the bag, where a solver chooses, it solves both together) |
| `go movetime 1000` | perhaps a line `info {...}`, then `bestmove 8D WORD` |
| `history <GCG>`, before `position` | nothing; the game so far, GCG lines joined by ` \| `, so that it can judge from the opponent's last play what they kept |
| `player champion:plies=4,threads=2` | `player: ...`; settings as in the [README](../README.md#command-reference) |
| `isready` | `readyok` |
| `quit` | the program ends |

A **CGP** is one line: fifteen rows separated by `/` (digits are empty squares, lower case is a
blank), the racks `MOVER/OPPONENT` (either may be left out), the scores `MOVER/OPPONENT`, and the
number of scoreless turns so far. Macondo and MAGPIE read the same format. **Moves** are `8D WORD`
(across), `D8 WORD` (down), with letters already on the board in brackets, `exch ABC`, or `pass`.

`go ... json` gives `method` (`simulation`, `pre-endgame`, `endgame ...`, `static`, `only move`),
`exact` (true when the best play is proven: every endgame after it was solved to its end), `best`, and `moves`, best first:

| Field | Meaning |
|---|---|
| `move`, `score`, `leave` | the play, its points, the tiles kept |
| `static` | points plus the value of the tiles kept, before any search |
| `value` | what the mover's lead is expected to gain, in points, after search; `null` if the play was not searched |
| `win` | the mover's chance to win, 0 to 1, or `null`. With 2 to 7 tiles in the bag it is the share of play-outs won, corrected by what play-outs with quick moves miss there |
| `iterations` | in a simulation, how many times the play was tried (0: not searched); otherwise -1. With 2 to 4 tiles in the bag `pre-endgame` gives estimates |
| `pruned` | dropped before the end, as it looked weaker, so its numbers are rougher |
| `valueMargin`, `winMargin` | simulations: the 95% margins of error of `value` and `win` |
| `gapMargin` | simulations, and the solver with 2 to 4 tiles in the bag: the margin of the difference in `win` from the first play. It is smaller than `winMargin` suggests, as the plays are tried on the same draws |

`include`, if a move was asked about, holds two such rows: the best play and that move. In a simulation both
were tried equally often, on the same draws. A solved endgame adds `line`, the best play to the end; there only the best move's `value` is proven.

For a whole game with a person in it there are the `ui` commands (`ui new`, `ui move`, `ui hint`, `ui review`,
...), also JSON, which the browser version uses.

## A worked example in Python

```python
import json
import subprocess


class Tilefish:
    def __init__(self, *command):
        self.p = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)
        if self.p.stdout.readline().strip() != "ready":
            raise RuntimeError("Tilefish found no word list")

    def analyse(self, cgp, seconds):
        self.p.stdin.write(f"cgp {cgp}\ngo {seconds} json\n")
        line = self.p.stdout.readline()
        if not line.startswith("{"):
            raise ValueError(line.strip())
        return json.loads(line)


engine = Tilefish("./tilefish", "--quiet", "--threads", "4", "--lexicon", "ENABLE.txt")
result = engine.analyse("15/15/15/15/15/15/15/5CAT7/15/15/15/15/15/15/15 AEINRST/ 5/0 0", 3)
print(result["method"], "best:", result["best"])
for m in result["moves"][:4]:
    if m["win"] is not None:
        print(f"{m['move']:<16} {m['score']:>3} points  win {100 * m['win']:.1f}%  value {m['value']:+.1f}")
```

It prints (yours will differ in the last digits, as a timed search is not repeatable):

```
simulation best: E5 ANTSIER
E5 ANTSIER        84 points  win 76.7%  value +85.4
E5 ANESTRI        84 points  win 76.7%  value +85.3
E5 RETSINA        84 points  win 76.7%  value +85.5
H8 (T)ERTIANS     77 points  win 75.3%  value +80.7
```

On Windows the program is `tilefish.exe`. For the same answer every time use one thread and a fixed
amount of work, with a seed, instead of a time: `--threads 1`, `player champion:iters=2000,time=1000,seed=7`,
then `go json`.

## Tests

| What | Where |
|---|---|
| Built-in checks: generator against brute force, endgames against minimax, every fast path against the plain one | `./tilefish "selftest quick"` (a minute or so) or `selftest`; §20 of `tilefish.cpp` |
| Every build plays alike | `./tilefish --lexicon ENABLE.txt "benchsim 0 1 3000"` prints `checksum 349.2837` |
| Linux, macOS and Windows, sanitizers, a fuzzer, short refereed matches | `.github/workflows/selftest.yml`, on every push |
| The browser version | `web/smoke.js`, `web/ui-test.js` |
| The downloads | `.github/workflows/release.yml`; run by hand it is a rehearsal and publishes nothing |
| What `go`, `sim` and `review` say | `python3 tools/test_output.py ./tilefish` |
| Strength | `tools/referee.py` plays two engines against each other; [experiments/](../experiments/README.md) has the rules and every result |

A change that alters the checksum alters the search, and needs a registered experiment first.
How the code is laid out: [README](../README.md#how-the-code-is-organised); what has been tried and
why: [HANDOVER.md](HANDOVER.md).

## Licence

GPL-3.0 or later ([LICENSE](../LICENSE)). You may use, change and share Tilefish; if you pass on a
program that contains its code, that program must come with its source under the same licence. A program that only starts
`tilefish` and talks to it over standard input and output is usually a separate work, as chess
programs and Stockfish are; this is not legal advice. The word lists have licences of their
own ([LEXICONS.md](../LEXICONS.md)), and Collins and NWL are not included.
