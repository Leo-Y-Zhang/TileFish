# Tilefish

*Play it, practise with it, and have your games reviewed: a crossword game engine for SCRABBLE® players. Stockfish, but for tiles.*

### ▶ **[Play it in your browser: tilefishdev.github.io/TileFish](https://tilefishdev.github.io/TileFish/)**, nothing to install

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/media/tilefish-dark.webp">
  <img alt="Tilefish in the browser: a board mid-game, the rack, scores and the move list" src="docs/media/tilefish-light.webp" width="100%">
</picture>

<sub>The daily puzzle in the browser version.</sub>

**Free, no account, nothing to install, no advertising.** Everything runs on your own device, and once opened it works offline.

- **Play** against five strengths, from Beginner to Champion, or with somebody at the same screen.
- **Practise** with hints that come in steps and a rating of each of your moves, or solve the **daily puzzle** and the **daily endgame**.
- **Review** a game, played here or loaded as a `.gcg` file: Tilefish judges every move, shows the better one on the board and says why.
- **Word lists:** ENABLE, Oxford spelling and Common English come with it; Collins 2024 and NWL 2023 you load from your own copy.

**How strong is it?** In matches of December 2026 under a neutral referee, one core each, it beat Quackle, Wolges and Crab at 0.1, 0.3 and 1 second a
move, and at 0.1 seconds Macondo, the engine behind Woogles' BestBot, and MAGPIE too. At 1 second it is level with those two. What each match
shows and does not show is [set out below](#how-strong-is-it); the raw games are in [experiments/](experiments/README.md).

**Something wrong, or an idea?** *Report a problem* stands at the foot of the page; in the program type `report`. [CONTRIBUTING.md](CONTRIBUTING.md) says more.

## Quick start

**In your browser:** open **[tilefishdev.github.io/TileFish](https://tilefishdev.github.io/TileFish/)**.
Nothing to install. Choose a mode, a word list (Common English, ENABLE, Oxford: British
English in Oxford spelling, or Collins 2024 or NWL 2023 from your own copy, which stays on
your device) and a clock:

- **Play** against Tilefish (five levels, from Beginner to Champion) with no help.
- **Practice** with hints (Tilefish's best moves, with what each keeps and an estimated winning
  chance), take-backs and a pause button. The game is marked as assisted if you use them.
- **Two players** at one screen, with the rack hidden between turns.
- **Analyse** a pasted position (CGP), a game record (`.gcg`, or a Tilefish game file), or a
  board you set up by hand (click a square and type, or tap the letters; then the racks and scores).

<details>
<summary><b>Everything the browser version does</b></summary>

Five strengths, from Beginner and Easy (which pick weaker moves on purpose, for learning) to
Casual, Strong and Champion; a **daily puzzle** (find the best move) and a **daily endgame**,
the same for everyone on the day, more puzzles of the first kind and **endgame puzzles** (the
bag empty, the opponent's tiles known, only the best play solves it, as found by the endgame
solver, which is exact within the searched depth, with greedy estimates at the depth
limit); and your **stats** over time. Click a square and type, drag tiles, or tap a tile and then a square; Enter plays. As
you place tiles, every word the move makes is listed with its points and bonus squares, and
(under Friendly rules) a word not in the list turns red on the board. Practice rates each move once Tilefish has
answered and gives hints in steps (a nudge, then where, then the moves), and can estimate what
Tilefish kept from its last play (which tiles that play makes likelier than a plain draw). Clocks are
total time per player: 5, 10, 15 or 25 minutes or your own figure, with the NASPA overtime
penalty (rules of 1 December 2016), WESPA's (which the ABSP uses) or loss on time. For
**tournament practice**, Play and Practice offer **NASPA** or **WESPA / ABSP rules**: words are
not marked as you place them, you may play a phony (Tilefish, which knows every word,
challenges it off and the turn scores nothing), and you may challenge Tilefish's plays at the
association's price: your turn (NASPA with NWL, double challenge), 5 points a word (NASPA with
Collins, and WESPA's preferred penalty), 10 points a word, or nothing (a free challenge, as in
many ABSP divisions). They start with 25-minute clocks and that body's overtime rule. Under
*Friendly* rules words are checked as you place them, as before. While Tilefish thinks you can already set
out your next word. After a game, the **game review** works like a chess site's: Tilefish
judges every move with only what its player could see and classes it (brilliant, great, best,
excellent, good, inaccuracy, mistake, blunder) by the winning chance it gave up, draws the
better move on the board where it should have gone (with its coordinate and direction), says
why in Scrabble terms (a missed bingo, points, the tiles kept), and shows each player's
accuracy, a graph of the winning chances and a bar beside the board. Point at any
alternative to see it on the board, set out your own move in any position and have it judged,
jump between key moves, or retry a position with the same tiles to come. Games save themselves in the
browser and resume after a reload, and they export as GCG, as a Tilefish file, or as a link
that opens the finished game in the review for whoever you send it to (the link holds the moves;
nothing is stored anywhere else). The
browser version thinks on every core (up to eight) in browsers that allow it, and on one
core elsewhere; the download below uses every core and has the full command-line analysis. Once
opened, the page also works **offline**, with every word list you have played with on that
device, and browsers that offer it can install it as an app. Which word lists are used, and on what terms: [LEXICONS.md](LEXICONS.md).

</details>

**On your computer:**

1. **Download** the zip for your computer from the
   [latest release](https://github.com/TilefishDev/TileFish/releases/latest)
   (Windows, macOS or Linux) and unzip it. How to check that it is the one GitHub built from
   this source: [docs/PLAYERS.md](docs/PLAYERS.md#check-the-download).
2. **Start** `tilefish` (double-click `tilefish.exe` on Windows, `./tilefish` elsewhere)
   and type `play` to play it at full strength, or `help`.
3. **Tournament lists** are their publishers' copyright, so Tilefish neither includes nor
   downloads them. If you have a copy of Collins Scrabble Words 2024 or the NASPA Word List
   2023 that you are entitled to use, save it next to the program as `CSW24.txt` or
   `NWL2023.txt` (or `.kwg`), or start `tilefish --lexicon /path/to/your/list`; Tilefish's
   own leave values and win model for it come with the download.

It prints the word list it loaded when it starts: your Collins or NWL copy when it is next to
it, otherwise ENABLE, a free list that comes with it. For British English in Oxford spelling, start
`tilefish --lexicon OXENDICT.txt` or type `lexicon OXENDICT.txt` at the prompt; that list
comes with Tilefish ([below](#british-english-in-oxford-spelling-oxendict)), and so does the
Common English Lexicon (`--lexicon CEL.txt`, [below](#common-english-cel)). The ready-made
programs run on any 64-bit processor (v2.2.3 for Linux needs one from 2013 or later).

**One page each:** [for players](docs/PLAYERS.md) (your word list, analysing a position or a whole
game, reading the output) and [for programmers](docs/PROGRAMMERS.md) (building, the command
protocol, an example in Python).

**Unsigned programs.** The downloads carry no paid signature, so Windows and macOS warn about them.
SmartScreen's warning has a "Run anyway" button (under "More info"); on a Mac, "Open Anyway" is in
System Settings, Privacy & Security. **Smart App Control** (Windows 11, on some new installations)
may block the program outright, with no override; whether it does is decided file by file. On one
such laptop the v2.2 program ran and v2.2.1, built from the same source, was blocked. If that
happens, use the browser version above, which needs no download. From v2.2.4
on, GitHub's build attestation stands in for a signature: it shows that GitHub built the file from this source
([how to check it](docs/PLAYERS.md#check-the-download); on signing: [docs/windows.md](docs/windows.md)).

## What's in this folder

Everything is in **`tilefish.cpp`**: the lexicon compiler, move generator, evaluation,
Monte-Carlo simulation, endgame and pre-endgame solvers, opponent-rack inference,
self-play training, engine-vs-engine matches, game-record import/export and a terminal
UI. It uses only the C++ standard library.

| File | What it is |
|---|---|
| `tilefish.cpp` | The whole engine (C++17, no dependencies). |
| `ENABLE.txt` | ENABLE, a free public-domain English word list (~173k words), so the engine runs out of the box. |
| `ENABLE.leaves` | Leave values Tilefish learned for ENABLE by playing itself (400,000 self-play games). |
| `ENABLE.win` | Win-probability model learned from the same games. |
| `CSW24.win`, `NWL23.win` | Win-probability models for CSW24 and NWL23, each fitted on 100,000 self-play games (the word lists themselves are not included). |
| `OXENDICT.txt` | British English in Oxford spelling (188,980 words), a free list built from the English Speller Database by `tools/make_oxendict.py`. |
| `OXENDICT.klv2`, `OXENDICT.win` | Leave values and win model Tilefish learned for it by playing itself (800,000 self-play games). |
| `CEL.txt` | The Common English Lexicon (68,135 everyday words), a free list (MIT licence) built by `tools/make_cel.py`. |
| `CEL.klv2`, `CEL.win` | Leave values and win model Tilefish learned for it by playing itself (800,000 self-play games). |
| `build.sh`, `build.bat` | One-line builds for Linux/macOS and Windows. |
| `CSW24.klv2`, `NWL23.klv2` | Leave values Tilefish learned by self-play for Collins 2024 and NWL 2023 (numbers only: the lists are not included). |
| `tools/research-lexicon.sh` | For the project's strength tests on GitHub's machines only: fetches a tournament list and MAGPIE's leave values for a job. |
| `LICENSE` | The GNU General Public License, version 3. |
| `web/` | The browser version: the page, the worker that runs the engine (compiled to WebAssembly), `build.sh` and a test that plays whole games through it. |
| `experiments/` | Every engine change screened against the frozen 2.1: hypothesis, setup, result, decision and raw logs, failures included. |
| `tools/make_oxendict.py` | Rebuilds `OXENDICT.txt` from a pinned version of the English Speller Database. |
| `tools/make_cel.py` | Rebuilds `CEL.txt` from a pinned version of the Common English Lexicon. |
| `docs/PLAYERS.md`, `docs/PROGRAMMERS.md` | One page each: analysing games with Tilefish, and driving it from another program. `docs/example.gcg` is the game they use. |
| `docs/SIU.md` | Tilefish as the engine of Macondo and of other programs that speak SIU. |
| `docs/DISTRIBUTING.md` | What may be shared freely, what needs permission, and how to obtain it. |
| `tools/referee.py` | Neutral referee for engine-vs-engine matches (its own rules code, paired games, parallel play). |
| `tools/analyze.py` | Statistics for the referee's raw logs: wins, draws, losses, Elo and spread with intervals over deal pairs, and match lengths. |
| `tools/magpie_bot.c`, `tools/build_magpie_bot.sh` | Lets MAGPIE play through the same protocol, for head-to-head matches. |
| `tools/macondo_bot/`, `tools/build_macondo_bot.sh` | The same for Macondo with Woogles' BestBot settings. |
| `.github/workflows/selftest.yml` | Builds with g++, clang and Visual Studio and runs the quick self-test on every push. |
| `.github/workflows/release.yml` | Builds the Windows, macOS and Linux downloads and tries each on its own system; publishes a release only when asked to. |
| `tools/release/` | What goes with a release: the short instructions in the downloads, the release's text, and the script that writes its software list. |
| `README.md` | This file. |

## Build

**Linux / macOS / WSL / MinGW**

```sh
g++ -O3 -march=native -std=c++17 -pthread tilefish.cpp -o tilefish
```

(`clang++` works the same way. On macOS install the command-line tools first with
`xcode-select --install`. If your compiler rejects `-march=native`, leave it out; it is
only a speed-up.)

**Windows (Visual Studio)**: open the *x64 Native Tools Command Prompt* and run

```bat
cl /O2 /std:c++17 /EHsc tilefish.cpp
```

or just run `build.sh` / `build.bat`.

Then run `./tilefish` (or `tilefish.exe`). It finds its word list and trained data in
the current folder or in its own. Type `help` to list the commands.

**Browser version**: `sh web/build.sh` (needs [Emscripten](https://emscripten.org)) builds
`web/dist`; `python3 -m http.server -d web/dist` serves it at http://localhost:8000.
`node web/smoke.js` plays whole games through the build, and `node web/ui-test.js` drives
the page itself in a browser (Playwright) through a game, its review and link, the puzzles
and the board editor. The free word lists are served
compiled to `.kwg` (`savekwg FILE`), which the browser loads several times faster than it
builds them from text, and every file the page loads carries a version, so a browser never
mixes files from two releases. `web/coi-sw.js` keeps a copy of each file as it is fetched
(the latest version only), so the page opens without a connection; `web/worker.js` keeps
the word lists. The page drives the engine with
the `ui` commands (`ui new`, `ui move 8D WORD`, `ui bot`, `ui hint`, `ui state`), which
answer in JSON, so any other front-end can use them too.

## Play against it

```
tilefish> play
```

Enter moves in standard notation:

| You type | Meaning |
|---|---|
| `8D WORD` | row 8, column D, **across** (number first = across) |
| `D8 WORD` | column D, row 8, **down** (letter first = down) |
| `8D WO(R)D` or `8D WO.D` | play through a tile already on the board |
| `8D WoRD` | lower case = blank |
| `exch QVU` / `-QVU` | exchange |
| `pass` | pass |

Other commands during a game: `hint`, `unseen` (tile tracking), `resign`.
After the game, `savegcg mygame.gcg` saves it.

Engine strengths: `play static` (instant), `play sim` (up to 2 s a move),
`play champion` (full strength, about 12 s a move). You can fine-tune:
`play champion:time=30` or `play sim:plies=3`.

## Analyse positions

```
tilefish> gcg mygame.gcg 14        # the position before move 14 of a game record
tilefish> cgp 15/15/15/15/15/15/15/5CAT7/15/15/15/15/15/15/15 AEINRST/ 5/0 0
tilefish> rack AEINST?             # change the rack of the player to move
tilefish> gen 20                   # top 20 moves by static equity
tilefish> sim 20                   # simulate for 20 seconds
tilefish> go                       # what the engine would play, with win chances and margins of error
tilefish> go 20 include 8D WORD    # the same, and that move of yours compared with it
tilefish> endgame                  # bag empty: exact within the searched depth, with greedy estimates at the depth limit
tilefish> peg                      # pre-endgame: exactly one tile in the bag
```

## Game review (like chess.com's)

```
tilefish> review example.gcg 3
  #  P  rack      played                     score  engine prefers              win% lost (+/-)  spread lost  P1 win%
  1  1  AELLRSU   8B ALLURES                   66   8D LAURELS                    1.1 ( 0.1)        2.7     68.4
  2  2  AGNNPRY   F6 PY(R)AN                   18   E7 G(U)NNY                    0.0 ( 0.1)        0.1     74.2
  3  1  EIINTTU   C2 INTITU(L)E                70   =                             0.0               0.0     85.0
  ...
 16  2  AEGIRRS   15D (C)IGAR                  24   =                             0.0               0.0     49.9
 17  1  EFLNORT   2F FO(A)L                    19   =                             0.0               0.0     47.8
 18  2  BEELRS?   I9 BELtERS                   71   I9 BELiERS                    0.0 ( 0.3)        0.0     18.4
 19  1  EHNQRST   J9 EH                        30   A11 (H)ETHS                   7.7 ( 0.4)       14.9      9.1  ??
 20  2  AAFIJUV   14A FUJ(I)                   28   G12 JAV(A)                    4.2 ( 0.1)        0.0      7.0  ?
 21  1  INQRST?   13G Qu(E)RIST                50   =                             0.0               0.0     50.0
 22  2  AAAIIVZ   6L IZA(R)                    15   =                             0.0               0.0    100.0
 23  1  NO        2L NO                        10   =                             0.0               0.0    100.0
Player 1: 12 moves, engine's choice 10 times, total win% lost 8.7, spread lost 17.5 (1.5 per move)
Player 2: 11 moves, engine's choice 8 times, total win% lost 4.2, spread lost 0.1 (0.0 per move)
(? = cost 2-5% win probability, ?? = more than 5%, (?) = that much, but within the margin of error)

The moves that cost most:
 19  player 1 with EHNQRST played J9 EH for 30: 1.4% to win. Stronger:
       A11 (H)ETHS                  36     9.1%   +18.7 points
       2L SHR(I)                    29     9.5%   +12.4 points
       10H H(E)N                     8     8.6%   +1.8 points
 20  player 2 with AAFIJUV played 14A FUJ(I) for 28: 88.8% to win. Stronger:
       G12 JAV(A)                   15    93.0%   +1.8 points
       13F JIV(E)                   15    89.7%   -5.6 points
To look at one again: gcg example.gcg N, then go 30 include MOVE.
```

(Above: a game between two quick settings of Tilefish, which comes with the downloads and is in `docs/`
here, at three seconds a move and three more to compare a move with the engine's choice where
they differ.) For every move whose
rack is recorded in the `.gcg` file, Tilefish analyses the position (simulation in the
midgame, the pre-endgame solver with one tile in the bag, the endgame solver, exact
within the searched depth, with greedy estimates at the depth limit) and reports how much
win probability and spread the move cost, with the 95% margin of error where the numbers come
from simulation.
`?` marks a 2-5% mistake, `??` more than 5%, `(?)` one that the margin still covers. The last column is player 1's winning chance
with best play from that position, which is the data behind a broadcast win graph.
Games from Woogles and Quackle can be downloaded as `.gcg`; games you play against
Tilefish can be saved with `savegcg`.

CGP (Crossword Game Position) is the "FEN" of Scrabble:
`<15 rows> <rack to move>/<opponent rack> <score to move>/<opponent score> <zero-score turns>`,
digits are runs of empty squares, lower case letters are blanks. The same format is used
by Macondo, Magpie and Woogles, so you can paste positions between engines.

## Driving Tilefish from other programs (GUIs, broadcasts, scripts)

Start it with `--quiet` and talk to it over stdin/stdout, the way chess GUIs talk to
Stockfish:

```
$ ./tilefish --quiet --threads 1
ready
cgp 15/15/15/15/15/15/15/5CAT7/15/15/15/15/15/15/15 AEINRST/ 5/0 0
go 5 json
{"position":"15/15/15/15/15/15/15/5CAT7/15/15/15/15/15/15/15 AEINRST/ 5/0 0 lex ENABLE;","method":"simulation","exact":false,"seconds":5.00,"best":"E5 ANTSIER",
 "moves":[{"move":"E5 ANTSIER","score":84,"leave":"","static":84.00,"value":85.39,"win":0.7673,"iterations":53173,"pruned":false,"valueMargin":0.35,"winMargin":0.0011},
  {"move":"E5 ANESTRI","score":84,"leave":"","static":84.00,"value":85.14,"win":0.7665,"iterations":53173,"pruned":false,"valueMargin":0.35,"winMargin":0.0011,"gapMargin":0.0007}, ...]}
isready
readyok
```

Each `go ... json` answer is one line of JSON: the method used (simulation, pre-endgame,
endgame), whether the result is proven exact, and for every candidate its score,
leave, static equity, simulated/solved value and win probability (`null` for a play that was not
searched), and for simulations their margins of error. `go 5 json include 8D WORD` adds a
comparison of that move with the best one. A solved endgame also gives
`line`, the best play to the end; there only the best move's value is proven, and the
others' are upper bounds (`ui hint` and `ui review`, which the browser version uses, solve
the five shown within the searched depth, with greedy estimates at the depth limit,
and give the line after the move played as `playedLine`). This is
enough to drive a live win-probability bar for a broadcast, or a web front-end.

For engine-vs-engine play there is a UCI-style exchange:

```
position cgp 15/15/15/15/15/15/15/5CAT7/15/15/15/15/15/15/15 AEINRST/ 5/0 0
go movetime 1000
bestmove E5 ANESTRI
```

Before `position`, an engine may also be sent `history <GCG>`: the game so far as the
mover knows it (GCG lines joined by ` | `; the referee sends it with `--a-history`). Tilefish
replays it and, if the replay reproduces the position's board, infers the opponent's rack
from their last play, as it does in its own games.

`tools/referee.py` uses it to run matches between any two engines that speak it. The
referee deals the tiles, checks every move against the word list, scores it itself and
plays each deal twice with the seats swapped. With `--prefix`, a deterministic engine
(for example Tilefish with `player static`) plays both seats until the bag is down to
`--prefix-until-bag` tiles. The two engines then take over from identical positions,
which measures pre-endgame or endgame play on its own. For example, Tilefish against
MAGPIE:

```sh
tools/build_magpie_bot.sh ~/MAGPIE     # once, after building MAGPIE (make magpie BUILD=no_pgo_release)
python3 tools/referee.py --lexicon CSW24.txt --games 50 --movetime 1000 --parallel 4 \
    --a "proto:./tilefish --lexicon CSW24.kwg --threads 1 --quiet" --a-name tilefish \
    --b "proto:cd ~/MAGPIE && ./bin/magpie_bot CSW24 1" --b-name magpie
```

Macondo, the engine behind Woogles' BestBot, plays through `tools/macondo_bot` with
BestBot's settings. Its data folder needs `lexica/gaddag/CSW24.kwg` and `CSW24.klv2`
next to Macondo's own `strategy` and `letterdistributions` folders:

```sh
tools/build_macondo_bot.sh ~/macondo   # once; needs Go
python3 tools/referee.py --lexicon CSW24.txt --games 25 --movetime 20000 --parallel 4 \
    --a "proto:./tilefish --lexicon CSW24.kwg --threads 1 --quiet" --a-name tilefish \
    --b "proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 1" --b-name bestbot
```

The two bots are built against MAGPIE and Macondo, which are GPL-3.0, so their sources
here are GPL-3.0 too. The engine itself contains no code from either.

**Record every match so it can be checked.** Both build scripts write a provenance file
next to the bot (`bin/magpie_bot.provenance`, `bin/macondo_bot.provenance`) with the
engine's commit, whether its checkout was changed, the compiler and the settings. Pass
it to the referee with `--a-info`/`--b-info`, and add `--log match.jsonl`. The log then
starts with one line naming both engines, their builds, the settings, the seed and the
SHA-256 of the word list, followed by one line per game (scores, time used, any illegal
move or crash). The home folder is written as `~`, so a log can be shared as it is.
`tools/analyze.py` turns one or more logs into wins, draws and losses, the match score,
the standard-Elo difference and the spread, each with a 95% interval over deal pairs:

```sh
python3 tools/referee.py ... --b-info ~/MAGPIE/bin/magpie_bot.provenance --log match.jsonl
python3 tools/analyze.py match.jsonl                  # the result, with intervals
python3 tools/analyze.py match.jsonl --bootstrap 10000  # plus a bootstrap over deal pairs
python3 tools/analyze.py pilot.jsonl --plan 20 30     # deal pairs needed to show +20 or +30 Elo
python3 tools/analyze.py screen.jsonl --candidates 4  # corrected when 4 versions were screened
```

`--plan` uses the variance between deal pairs in a pilot match to say how long a
confirmation match must be. `--candidates` widens the intervals (Bonferroni), so the
best of several screened versions is not mistaken for a real improvement. CI plays a
short refereed match on every push and checks its log and analysis.

## Use a tournament dictionary (important)

ENABLE is only a stand-in. Real play uses **CSW** (Collins; WESPA and the World
Championship, which is what Nigel Richards plays) or **NWL** (NASPA, North America).
Those lists are their publishers' copyright, so Tilefish neither includes nor downloads
them: load your own copy (in the browser, on the start card; on a computer, as below).
Tilefish's own leave values for both come with it (below). The matches above were played on
GitHub's test machines with the MAGPIE project's copy of each list and MAGPIE's leave values
for both engines, fetched there by `tools/research-lexicon.sh` for the length of a job.

Tilefish reads a word list either as a text file (one word per line) or as a **`.kwg`**
file, the binary lexicon used by wolges, MAGPIE and Macondo, which loads in well under a
second. Leave values next to the lexicon (`CSW24.klv2` or `CSW24.leaves`) and a win
model (`CSW24.win`) are picked up automatically, from next to the list or else from
Tilefish's own folder, and a `CSW24.kwg`, `CSW24.txt`, `NWL23.kwg` or `NWL2023.txt` in the
folder is preferred over ENABLE.

Tilefish's own leave values for the two lists were learned by self-play from ENABLE's (CSW24:
800,000 games; NWL23: 400,000). Against MAGPIE's, which the matches above used, in matches of
the static player (95% intervals):

| Leave values, A vs B | Games | A's win rate | A's spread per game |
|---|---|---|---|
| Tilefish's CSW24 vs MAGPIE's, on CSW24 | 40,000 | 49.6% ± 0.5 | -0.6 ± 1.0 |
| Tilefish's NWL23 vs MAGPIE's, on NWL23 | 40,000 | 49.8% ± 0.5 | -0.7 ± 1.0 |
| Tilefish's CSW24 vs ENABLE's, on CSW24 | 40,000 | 50.1% ± 0.5 | +0.4 ± 1.0 |

Both are level with MAGPIE's within the intervals; the strength figures above were measured with
MAGPIE's and have not been re-run with Tilefish's own.

```sh
./tilefish --lexicon ~/lists/CSW24.txt   # your copy; Tilefish's CSW24.klv2 / CSW24.win are found
tilefish> train games=100000 gens=8   # or learn your own leave values
tilefish> train games=100000 gens=1 leaves=0   # refit only the win model
```

Training plays hundreds of thousands of games against itself and writes
`CSW24.leaves` and `CSW24.win`, which are loaded automatically next time. On a 4-core
laptop that is roughly an hour; more games give better values for rare leaves, so
leaving it overnight with `games=500000` is worthwhile.

Leave files are plain text (`LEAVE value` per line), and Tilefish also reads and writes
the binary **KLV/KLV2** format used by wolges and Macondo (`leaves CSW21.klv2`,
`saveleaves mine.klv2`). So if you already have leave values from those programs you can
load them directly, and settle which set is stronger with a match:
`autoplay 4000 static:leaves=CSW24.leaves static:leaves=CSW21.klv2`.

Why training matters: tile *face values are badly priced*. On ENABLE, self-play found
these leave values (points you should be willing to give up to keep the tiles):

| Tile | Face | Worth | Tile | Face | Worth | Tile | Face | Worth |
|---|---|---|---|---|---|---|---|---|
| **?** | 0 | +25.0 | **H** | 4 | +0.8 | **K** | 5 | -2.0 |
| **S** | 1 | +7.4 | **C** | 3 | +0.7 | **B** | 3 | -3.0 |
| **Z** | 10 | +2.5 | **M** | 3 | +0.4 | **G** | 2 | -3.0 |
| **E** | 1 | +2.2 | **I** | 1 | +0.3 | **F** | 4 | -3.2 |
| **X** | 8 | +2.2 | **D** | 2 | +0.2 | **J** | 8 | -3.4 |
| **R** | 1 | +2.0 | **L** | 1 | -0.5 | **U** | 1 | -3.8 |
| **A** | 1 | +1.3 | **P** | 3 | -0.6 | **W** | 4 | -4.6 |
| **T** | 1 | +1.1 | **O** | 1 | -1.4 | **V** | 4 | -6.0 |
| **N** | 1 | +1.0 | **Y** | 4 | -1.5 | **Q** | 10 | -10.6 |

Some combinations (synergy and duplication matter as much as the tiles themselves):

| Leave | ?S | ?? | AEINST | EINRST | ERS | QU | QI | EEE | UU | VV | OOO | IIII |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Worth | +31.7 | +38.3 | +29.9 | +28.7 | +15.3 | +2.8 | -10.2 | -9.1 | -16.2 | -16.6 | -18.5 | -32.8 |

Note how Z and X (10 and 8 points on their face) are worth only about +2 to keep, the
Q costs over 10 points (in ENABLE `QI` is not a word; in CSW/NWL it is, which is exactly
why you must retrain for your lexicon), and a blank is worth 25 points.

### British English in Oxford spelling (OXENDICT)

`OXENDICT.txt` comes with Tilefish: British English in Oxford spelling (realize, colour,
analyse), with the -ise forms and other accepted variants too, so REALISE and REALIZE are
both good. It is built from size 80 of Kevin Atkinson's English Speller Database (ESDB,
formerly SCOWL), the size that holds "the strange and unusual words people like to use in
word games", keeping plain words of 2 to 15 letters and leaving out proper nouns,
abbreviations, contractions and racial slurs. `tools/make_oxendict.py` rebuilds it from a
pinned ESDB version. It has 188,980 words (ENABLE has 168,551 playable ones, CSW24 about
280,000) and 98 two-letter words, QI, ZA, XI and JO among them. It follows the Oxford
English Dictionary's spelling but is not that dictionary's word list, and Oxford University
Press has nothing to do with it. ESDB's licence lets anyone use and share it;
[LEXICONS.md](LEXICONS.md) has the terms.

```sh
./tilefish --lexicon OXENDICT.txt     # loads OXENDICT.klv2 / OXENDICT.win from the same folder
```

Its leave values and win model were learned for this list by self-play: starting from
ENABLE's leave values, `train games=100000 gens=8`, 800,000 games. Measured in matches of
the static player on this list (95% intervals):

| Leave values, A vs B | Games | A's win rate | A's spread per game |
|---|---|---|---|
| OXENDICT's vs the built-in values (what a list without its own gets) | 40,000 | 51.9% ± 0.5 | +4.5 ± 1.0 |
| OXENDICT's vs ENABLE's | 40,000 | 50.1% ± 0.5 | +0.4 ± 1.0 |
| OXENDICT's vs the same training started from nothing | 80,000 | 50.0% ± 0.3 | -0.1 ± 0.7 |

Training from ENABLE's values and from nothing ended level, so 800,000 games are enough
for this list; ENABLE's leaves turn out to be as good here, being an English list of
much the same words.

### Common English (CEL)

`CEL.txt` comes with Tilefish: the Common English Lexicon by Eric Smith and Kenji Matsumoto,
68,135 everyday words of 2 to 15 letters, chosen by how often they are used in books,
articles and on the web, and only words that are also valid in tournament play. It leaves out
the obscure words tournament lists allow (QI and XI are in, but not AA or ZA) and expletives
and slurs, so it suits friendly games and new players. It is published under the MIT
licence; `tools/make_cel.py` rebuilds it from a pinned commit, and [LEXICONS.md](LEXICONS.md)
has the terms.

```sh
./tilefish --lexicon CEL.txt          # loads CEL.klv2 / CEL.win from the same folder
```

Its leave values and win model were learned for this list by self-play: starting from
ENABLE's leave values, `train games=100000 gens=8`, 800,000 games. Measured in matches of
the static player on this list (95% intervals):

| Leave values, A vs B | Games | A's win rate | A's spread per game |
|---|---|---|---|
| CEL's vs the built-in values (what a list without its own gets) | 40,000 | 52.6% ± 0.5 | +5.5 ± 0.9 |
| CEL's vs ENABLE's | 40,000 | 51.6% ± 0.5 | +3.5 ± 0.9 |

Unlike OXENDICT, a list about a third the size of ENABLE plays differently enough that
ENABLE's values are measurably worse on it: with fewer hooks and plurals, an S is worth less
(+5.7 against +7.4) and a Q costs less (-4.7 against -10.6).

## How strong is it?

**Tilefish 2.2** plays tournament lexicons (CSW24, NWL23) straight from `.kwg` files.
Since December 2026 its simulation runs at about 70,000 positions a second on one server core,
2.6 times as fast as before and with exactly the same moves ([speed](#speed-csw24-one-thread-same-machine));
differential tests compare optimized searches with brute force or full generation on sampled
positions, but are not proofs.
In December 2026 it met the current versions of five other engines under a neutral referee, with
0.1, 0.3 and 1 second a move on one core. It was **stronger than Quackle, Wolges and Crab** at all three times.
The version of 23 December is also **stronger than Macondo 1.0.8 and MAGPIE at 0.1 seconds a move**, by almost two points of
score in a hundred and by about half a point; at 1 second it is **level with both**, and at 0.3 seconds nothing is proven
([the tables](#24-december-2026-against-macondo-and-magpie-140000-games)).
Longer times were last played in October, against older versions of both: against Macondo with the settings of
BestBot, which Woogles calls the best crossword-game engine it knows of, it was level on wins at 20 seconds a move
(49.9% of 400 games, then 52.3% of 400 more on fresh deals) and, with **four threads each and 60 seconds a move**,
level within the interval (48.6% of 832 games, 45.8% to 51.4%). The first matches of all, against MAGPIE,
came out higher, but their engine versions and game logs were not recorded, so no claim rests on them. What each match
does and does not prove is set out in [How strong is it?](#how-strong-is-it).

**Fresh matches against pinned current versions** (October 2026, CSW24, one thread each,
200 deal pairs per match, versions recorded in every log): against MAGPIE `375ad95`,
Tilefish 2.2 scored 55.8% at 5 s a move and 59.6% at 20 s. Against Macondo `14c080b`
with BestBot's settings it scored 60.0% at 5 s and **49.9% at 20 s, level on wins**, while
still ahead on points. So the earlier 55.0% against BestBot's settings at 20 s did not
reproduce against today's Macondo. Details and raw games:
[experiments/](experiments/README.md#3-fresh-versioned-baselines-against-current-magpie-and-macondo-registered-3-october-2026-before-any-game).

**Why level on wins at 20 s** (audit of the 20 s Macondo match replayed with every move
recorded, 4 October 2026): the replay reproduced it (49.75%, +13.8 points a game).
Tilefish's lead in the opening and middle game shrinks with more time because its
search settles early. It seemed to lose more of the close games, mainly late, but a
reanalysis of every logged game (section 11) found otherwise: its extra points come partly
after a game is already settled, games still open late are level (50.3% of 298), Macondo's
own late-game estimates run as high as Tilefish's, and the 41–100 conversion gap shrank
from 10.8 to 3.0 points on fresh games. Before that, a first fix, keeping 100 late-game candidates instead of 30, was
screened, then failed its registered confirmation, so the defaults are unchanged.
A second diagnosis found the late estimates run about as high against Tilefish itself, most
when few tiles remain, and are not a sampling effect. A one-move endgame
look-ahead inside the play-outs (`egk=6`) then passed its screen and pointed the same way in
its confirmation, and a 620-pair test then confirmed it gains about 1.7 points a game
against Macondo from real late positions, but not more wins, so it stays an option, off by default.
Two more ideas then failed their 20 s screens: a 4-ply second look at the three finalists, and
inferring the opponent's rack from the game's history. A replay study (5 October) found why
more time adds little: the middle-game choice is settled within a second or two of one core,
and neither more samples nor more candidates change it, so the time beyond that needs a
different use. The registered 60 s, four-thread match (6 October, 416 deal pairs) then came
out level within its interval, 48.6% (45.8% to 51.4%), with Tilefish's lead in points gone
(+3.2, −2.2 to +8.7). A different use of the settled time, playing the three finalists out
to the end of the game, then failed its 20 s screen too (12 October). Everything, including
the failures, is in
[experiments/](experiments/README.md#4-why-level-on-wins-but-ahead-on-points-against-macondo-at-20-s-registered-4-october-2026-before-any-game).

### 24 December 2026: against Macondo and MAGPIE, 140,000 games

Tilefish as it was on 23 December (`ed41f81`: the faster search and the new endgame solver, not yet the one-tile solver) against
Macondo 1.0.8 and MAGPIE of 22 December: CSW24, one thread each, every deal played twice with the seats swapped, rules, seeds and
sizes fixed before any game. Tilefish's score, with its 95% interval:

| Engine | 0.1 s a move | 0.3 s | 1 s |
|---|---|---|---|
| Macondo 1.0.8 | **51.89%** (51.29 to 52.50) | 50.33% (49.77 to 50.90), Macondo stopping early only by its strictest rule | 49.99% (49.47 to 50.51) |
| MAGPIE, 22 December | **50.61%** (50.02 to 51.21), and in a second match **50.45%** (50.02 to 50.87) | not played | 49.85% (49.30 to 50.41) |

At 0.1 s a move Tilefish is **stronger than both**: than Macondo by almost two points in a hundred, than MAGPIE by
about half a point, which is proven but small. At 1 s it is **level with both**, and at 0.3 s nothing is proven. Longer times, more
threads and other word lists were not played with these versions. Settings, commits, logs and what is missing:
[section 22](experiments/README.md#22-the-december-version-against-magpie-and-macondo-registered-23-december-2026-2140-before-any-game).

### 22 December 2026: five engines, at 0.1 to 1 second a move

Tilefish as it was on 22 December, before the faster search, against the versions current that day, each with its own
strongest settings for the time as far as trials could tell: CSW24, one thread each, 2,000 deals played twice
with the seats swapped for every cell, and rules, seeds and sizes fixed before any game. Tilefish's score, with its 95% interval:

| Engine | 0.1 s a move | 0.3 s | 1 s |
|---|---|---|---|
| Macondo 1.0.8 | 51.0% (49.6 to 52.4) | 49.7% (48.3 to 51.0) | 50.8% (49.5 to 51.9) |
| MAGPIE, 22 December | 48.8% (47.5 to 50.2) | 49.4% (48.1 to 50.6) | 49.3% (48.0 to 50.5) |
| Quackle, 18 December | **56.4%** (55.0 to 57.8) | **57.3%** (55.8 to 58.6) | **54.8%** (53.4 to 56.1) |
| Wolges, 18 December | **52.1%** (50.7 to 53.5) | **52.0%** (50.7 to 53.3) | **51.3%** (50.0 to 52.5) |
| Crab 0.1.1, its CPU engine | **51.7%** (50.3 to 53.1) | **52.3%** (50.9 to 53.7) | **52.0%** (50.6 to 53.3) |

Bold: stronger, the whole interval above 50%. Against Macondo and MAGPIE that version was **level within the interval**, no more. At 0.1 s
MAGPIE runs 1.5 to 1.7 times as many simulations a second. No engine could infer the other's rack: the
referee sends positions, not the game. Longer times were not played against these versions, nor engines that need
a graphics card. Settings, commits and logs:
[sections 16 and 17](experiments/README.md#16-against-the-current-versions-of-four-other-engines-at-01-03-and-1-second-a-move-registered-23-december-2026-before-any-game).

The matches below are older, against older versions; where they differ, the two tables above are the current ones.

### Against MAGPIE

MAGPIE (an open-source C engine that started as a rewrite of Macondo) was built from
source and played through `tools/magpie_bot.c`. That wrapper calls MAGPIE's own
PlayChooser, its full-strength move picker: simulation in the midgame, its pre-endgame
solver when the bag is low, and its endgame solver when the bag is empty.

The exact MAGPIE and Macondo commits used for the matches below were not recorded, and
neither were the raw game logs; only the summaries are here. Matches played from now on
record both (see [Record every match](#driving-tilefish-from-other-programs-guis-broadcasts-scripts)).
Tilefish had not played Quackle then.

Both engines used the CSW24 lexicon (NWL23 where stated) and **the same leave values**
(MAGPIE's `.klv2` files), one thread each unless stated otherwise, and the same fixed
time per move. `tools/referee.py` refereed the games, with each deal played twice and
the seats swapped.

| Match (A vs B) | Games | A's win rate | A's spread per game |
|---|---|---|---|
| Tilefish 1.0 (as uploaded) vs MAGPIE, 1 s a move | 100 | 59.0% ± 9.2 | +26.9 ± 18.0 |
| Tilefish 2.0 in progress (fast move generation) vs MAGPIE, 1 s a move | 100 | 59.0% ± 9.2 | +21.4 ± 17.5 |
| Tilefish 2.0 in progress (fast move generation) vs MAGPIE, 5 s a move | 60 | 61.7% ± 11.2 | +21.4 ± 24.9 |
| Tilefish 2.0 before the review fixes vs MAGPIE, 1 s a move | 100 | 58.5% ± 8.8 | +16.8 ± 17.9 |
| Tilefish 2.0 vs MAGPIE, 1 s a move | 100 | 51.5% ± 8.4 | +11.9 ± 14.6 |
| Tilefish 2.1 vs MAGPIE, 1 s a move | 100 | 57.0% ± 8.4 | +21.6 ± 16.4 |
| **All six one-thread CSW24 matches at 1–5 s pooled** | **560** | **57.5% ± 3.7** | **+19.9 ± 7.2** |
| Tilefish 2.1 vs MAGPIE, 10 s a move | 100 | 58.0% ± 7.6 | +9.5 ± 16.9 |
| Tilefish 2.1 vs MAGPIE, 20 s a move | 100 | 54.0% ± 8.3 | +20.8 ± 15.7 |
| **Tilefish 2.1 at 10 and 20 s pooled** | **200** | **56.0% ± 5.6** | **+15.2 ± 11.5** |
| Tilefish 2.1 vs MAGPIE, **NWL23**, 1 s a move | 100 | **68.5% ± 8.9** | **+27.1 ± 16.0** |
| Tilefish 2.0 before the time fix vs MAGPIE, 5 s a move, 4 threads each | 50 | 51.0% ± 14.6 | +10.8 ± 28.5 |
| Tilefish 2.0 vs MAGPIE, 5 s a move, 4 threads each | 50 | 55.0% ± 13.3 | +19.2 ± 21.5 |
| Tilefish 2.1 before the iteration-cap fix vs MAGPIE, 5 s a move, 4 threads each | 50 | 50.0% ± 12.7 | +19.9 ± 19.3 |
| Tilefish 2.1 vs MAGPIE, 5 s a move, 4 threads each | 50 | 50.0% ± 11.3 | +16.7 ± 23.3 |
| **All four four-thread matches pooled** | **200** | **51.5% ± 6.4** | **+16.7 ± 11.5** |
| Self-play: Tilefish 2.1 vs 2.0, 1 s a move | 400 | 54.1% ± 4.2 | +8.1 ± 8.1 |
| Control: Tilefish static vs MAGPIE static (no search at all) | 400 | 49.9% ± 3.2 | +1.9 ± 5.8 |
| Diagnostic: MAGPIE's search vs MAGPIE static, 1 s a move | 60 | 48.3% ± 11.0 | −11.3 ± 24.1 |
| Diagnostic: Tilefish 1.0's search vs Tilefish static, 1 s a move | 60 | 60.0% ± 12.8 | +27.9 ± 26.6 |

(± = 95% confidence interval, computed over game pairs.)

**Pre-endgame and endgame on their own.** A static Tilefish played both seats until
the bag held 7 tiles (or 1, or none); then the two engines took over, 1 s a move, and
each position was played twice with the seats swapped. The table shows what each
engine gained from that point on:

| Phase, CSW24, 1 s a move | Games | Tilefish's gain per game | Tilefish win rate |
|---|---|---|---|
| From 7 tiles in the bag (pre-endgame, then endgame) | 200 | **+15.4 ± 4.3** | 56.5% ± 4.1 |
| From 1 tile in the bag (one-tile pre-endgame, then endgame) | 200 | +1.3 ± 0.9 | 50.0% |
| From an empty bag (endgame only) | 200 | +0.3 ± 0.3 | 50.0% |

On the same positions, the build before the review fixes gained +12.3 ± 4.6 from
7 tiles and +0.8 ± 1.4 from 1 tile. The endgame results are nearly even between them,
as are the results with one tile in the bag; Tilefish's endgame search is exact within
the searched depth, with greedy estimates at the depth limit. The pre-endgame from 2
to 7 tiles is where Tilefish pulls ahead: its simulations
play every line out to the end. That is worth about 15 points a game here, against
MAGPIE's dedicated pre-endgame solver at the same time per move.

What this shows, and what it does not:

* **The comparison is fair.** With search switched off, the two engines are dead even
  (49.9%). Same leaves, same tiles, same rules, and the referee checked every move.
  The referee sends positions, not game histories, so Tilefish never infers the
  opponent's rack from their last play in these matches (MAGPIE's move picker has no
  such inference).
* **On one core Tilefish of that time was ahead of MAGPIE of that time, up to 20 s a move** (unlogged matches, see above).
  Each match on its own is
  borderline, with intervals of ±8–11%. Pooled over the six CSW24 matches at 1–5 s
  (560 games), Tilefish won 57.5% ± 3.7 and averaged +19.9 ± 7.2 points a game. At
  10 and 20 s a move it won 56.0% ± 5.6 of 200 games (+15.2 ± 11.5 points), and over
  all eight one-thread matches 57.1% ± 3.1 of 760 games (+18.7 ± 6.1). On NWL23, the
  first match (100 games) gave 68.5% ± 8.9.
* **With four threads each it is close.** At 5 s a move the build before the time fix
  scored 51.0% ± 14.6 over 50 games while thinking only 1.06 s a move against
  MAGPIE's 4.4 s: its simulation stopped as soon as one candidate was statistically
  ahead, which four threads reach early. It now keeps the closest challenger in play
  to continue sampling while time and iteration limits allow. On the same deals it
  then scored 55.0% ± 13.3 (+19.2 ± 21.5 points a game), thinking 3.9 s a move against
  MAGPIE's 4.4 s.
  2.1, three and a half times as fast, then ran into a leftover cap of 20,000
  iterations per candidate after about 2 s and stopped there (1.8 s a move against
  MAGPIE's 4.5 s). With the cap lifted it scored 50.0% ± 11.3 (+16.7 ± 23.3 points a
  game) on the same deals, thinking 4.5 s a move against MAGPIE's 4.4 s. Pooled, the
  four four-thread matches (200 games) give 51.5% ± 6.4 in wins and +16.7 ± 11.5
  points a game: level on wins, ahead on spread.
* **More thinking time narrows the lead in wins, not in points.** One thread at 20 s
  a move is as much computing as four threads at 5 s, and it gave the same picture:
  54.0% ± 8.3 in wins, +20.8 ± 15.7 points a game. All 300 games at that budget
  together: 52.3% ± 5.1 and +18.1 ± 9.3. It is not the threads: both engines run
  four threads about four times as fast as one (MAGPIE 4.2 times, Tilefish 3.7 to 4.1
  times on the same position). Tilefish's wins are larger than its losses (at 20 s it
  won by 97 points on average and lost by 69), which fits the two objectives: MAGPIE
  ranks moves by winning chances alone, and Tilefish also counts the margin. In a
  tournament the margin is the tie-break.
* **2.0 is not measurably stronger than 1.0 at 1 s a move.** 1.0 scored 59.0%, the 2.0
  builds 59.0%, 58.5% and 51.5%, all inside each other's noise; 100 games cannot
  resolve a few percent. The difference is in how they get there. 1.0 overran its
  clock (1.10 s a move against MAGPIE's 0.93 s, from the one-tile pre-endgame solver).
  2.0 keeps to it (0.92 s on average, never more than 1.27 s) and does twice the
  simulation work in that time. Played directly against the build before the review
  fixes, 2.0 scored 50.6% ± 4.6 over 400 games at 1 s a move (+4.1 ± 8.2
  points a game): the fixes cost nothing there, and gain nothing measurable either.
  Where they should matter, from 7 tiles in the bag and with four threads, the
  numbers above point the same way but are not yet significant: on identical
  positions from 7 tiles the gain rose by 3.1 ± 3.6 points a game.
* **The one-core lead was not about speed.** Until 2.1, MAGPIE simulated about three
  times as fast as Tilefish. On the same three midgame positions (one thread, 10
  candidates, 2 plies), MAGPIE ran about 21,000 positions a second, 2.0 about 7,100 and
  2.1 about 23,900. The difference was how a short search is used. With about 40
  samples per candidate, MAGPIE ranks moves by noisy win percentages and ends up no
  better than its own static player (48.3%). Tilefish blends the static evaluation into
  the simulation result as a prior, so a short search refines the static choice
  instead of overriding it on noise (60.0%).
* **2.1's faster simulation is worth something.** Against 2.0 at 1 s a move it scored
  54.1% ± 4.2 over 400 games (+8.1 ± 8.1 points a game), at the edge of significance.
  More simulation should count for more with longer thinking time.
* **It does not prove Tilefish is the strongest engine at tournament length.**
  The lead in wins shrinks as thinking time grows: about 57% at 1–10 s on one core,
  54–55% at 20 s against MAGPIE, 51.5% with four threads at 5 s, and level against
  BestBot's settings at 20 s. At four threads and 60 s a move against BestBot's settings
  (416 deal pairs, October 2026) Tilefish scored 48.6% (45.8% to 51.4%): level within
  the interval, neither ahead nor behind. MAGPIE has not been measured at that budget.

### Against Macondo (Woogles' BestBot)

Woogles.io calls its BestBot the best crossword-game engine it knows of. BestBot runs
Macondo, the Go engine that MAGPIE was rewritten from. It simulates 100 candidate moves
5 plies deep, and uses a pre-endgame solver with one tile in the bag and an exact
endgame solver. `tools/macondo_bot` runs Macondo's own bot code with BestBot's settings
(the bot type and simulation depth of its production entry point), under the same
referee, word list and leave values as the MAGPIE matches.

| Match (A vs B), CSW24 | Games | A's win rate | A's spread per game |
|---|---|---|---|
| Tilefish 2.1 vs Macondo with BestBot's settings, 20 s a move, one thread each | 100 | 55.0% ± 8.0 | +14.8 ± 15.6 |
| Tilefish 2.1 vs MAGPIE and BestBot's settings together, 20 s a move | 200 | 54.5% ± 5.8 | **+17.8 ± 11.0** |

Tilefish is ahead, but 100 games cannot prove a margin of this size. **Superseded:** in
October 2026, against Macondo pinned at `14c080b` with the same settings, Tilefish scored
49.9% of 400 games at 20 s and then 52.3% of 400 more on fresh deals, level on wins (see
[experiments/](experiments/README.md), sections 3 and 8). As against MAGPIE,
its wins were larger than its losses (82 against 68 points on average). Against both
engines together at 20 s a move the lead in points is significant and the lead in wins
is not.

* **Macondo is the slower program.** With 5-ply simulations it evaluates about 6,000
  positions a second on one core, against Tilefish's 24,000 with 2 plies, so at 20 s
  a move each of its 100 candidates gets about 200 samples. That is part of what an
  engine match at equal time and hardware measures.
* **BestBot's own budget is larger.** In production it divides its clock by the turns
  it expects to have left, up to three minutes a move, on a cloud function with three
  to four cores. The closest test so far: four threads each at 60 s a move (416 deal
  pairs, October 2026), where Tilefish scored 48.6% (45.8% to 51.4%), level within the
  interval ([experiments/](experiments/README.md), section 9). With these settings
  Macondo's own stopping rule ends each simulation after about 20 s on four threads, so
  a longer budget changes only Tilefish.
* **Two changes let it run in parallel matches.** Its endgame hash table was cut from
  20% to 4% of memory, as for MAGPIE. Its endgame and pre-endgame solvers use the
  thread count they are given instead of every core of the machine.
* **A crash is caught.** Macondo's endgame solver can return an empty line when it is
  stopped very early, and the bot then crashes. The wrapper searches again, so no move
  is forfeited. At 20 s a move this never happened.

### Speed (CSW24, one thread, same machine)

| | Tilefish 1.0 | Tilefish 2.0 | Tilefish 2.1 |
|---|---|---|---|
| Best static play (`benchgen`, 590 midgame positions) | about 480 µs | about 185 µs | about 85 µs |
| Simulation (`benchsim`) | about 3,250 positions/s | about 7,300 positions/s | about 26,000 positions/s |
| Endgame solver (`benchendgame 20 10`, the same 20 endgames) | 131k nodes/s, 14 solved in 10 s | 190k nodes/s, 15 solved | 191k nodes/s, 15 solved |

All three were built with the same compiler and flags and run back to back; 1.0 got the
two benchmark commands it lacked, and its simulation figure comes from its `bench`
command, which runs the same position and settings. Timings on this machine vary by
about ±10% from run to run. 2.1 did not change the endgame solver. Simulation gains
more than a single best-play search because it also shares work between candidates:
with common random numbers every candidate hands the opponent the same rack, and each
candidate's board is set up once per simulation.

**December 2026: the search for the best play rewritten.** Two builds run in turn on one
GitHub machine (AMD EPYC 9V74), the best of three runs each; the browser figures are from Node on
such a machine, with ENABLE:

| | Before | After | Times as fast |
|---|---|---|---|
| Best static play (`benchgen`, about 590 midgame positions) | 89 µs | 31 µs | 2.9 |
| Simulation, one thread (`benchsim 6 1`) | 27,200 positions/s | 70,900 positions/s | 2.6 |
| Simulation, four threads (`benchsim 6 4`) | 79,600 positions/s | 210,600 positions/s | 2.6 |
| A play-out move in many midgame positions (`tools/lab/speedlab.cpp`) | 61.5 µs | 16.2 µs | 3.8 |
| Simulation in the browser, one thread | 22,500 positions/s | 56,300 positions/s | 2.5 |

It finds the same plays as before: with a fixed amount of work the simulations end in the same
sums, and `verifybest` finds no difference from full generation in 40,000 positions.

### Speed next to MAGPIE and Macondo (CSW24, December 2026)

The same tasks for three engines, one after the other on one GitHub machine (AMD EPYC 9V45, four threads on
two cores), 24 December 2026: Tilefish as on main on 23 December (`4619537`), MAGPIE `a855897a74b7` (0.2.0) and Macondo
`47c8c952c477` (1.0.8, the engine in Zig). Best of three rounds. The rounds differ by up to 15%, MAGPIE's
longer simulations with PAT by up to 23%, so small leads mean nothing here.

| | Threads | Tilefish | MAGPIE, as it ships (with PAT) | MAGPIE without PAT | Macondo |
|---|---|---|---|---|---|
| Best static play, positions in random order | 1 | 23.2 µs | 52.8 µs | 24.1 µs | 25.8 µs |
| Best static play, positions in the order of play | 1 | 17.6 µs | 52.6 µs | 24.3 µs | 22.9 µs |
| Simulation, 1,000 play-outs a play, positions/s | 1 | 135,000 | 36,100 | 76,800 | 96,700 |
| Simulation, 1,000 play-outs a play, positions/s | 4 | 391,000 | 95,000 | 184,000 | 274,000 |
| Simulation, 10,000 play-outs a play, positions/s | 1 | 140,000 | 45,300 | 84,400 | 97,000 |
| Simulation, 10,000 play-outs a play, positions/s | 4 | 407,000 | 119,000 | 230,000 | 276,000 |

Static play: 978 midgame positions. Simulation: 20 midgame positions, the 15 best static plays of each, two
plies, none dropped. A *position* is one move made on the board, the candidate or a
reply, and all three count it so in their own code; a play-out of two plies is three positions, and each engine
made 300,000 and 3,000,000 play-outs (MAGPIE 22 and 40 more). MAGPIE's census, a table of the position that it makes when
it expects that to pay, worked in 3 of the 20 shorter simulations and in all of the longer ones.

300 endgames, each the first position of a game with an empty bag. *Proven*: the engine says in time that its
value is exact. *Right*: the value it had when the time was over is the exact one, which is known for 285.
This table was measured again on 25 December 2026, when Tilefish's threads had begun to share out one search: all engines
in turn on another GitHub machine (AMD EPYC 7763, four threads on two cores, slower than the one above), best of three rounds.
MAGPIE and Macondo are those named above, *Tilefish* is `38b9d94`, and *before* is `5b06f94`, whose threads searched the whole tree each.

| Time an endgame | Threads | | Tilefish | Tilefish before | MAGPIE | Macondo, deepening | Macondo, to the end at once (its default) |
|---|---|---|---|---|---|---|---|
| 0.1 s | 1 | proven / right | 147 / 271 | 149 / 271 | 94 / 232 | 93 / 149 | 115 / 115 |
| 0.1 s | 4 | proven / right | 166 / 273 | 132 / 269 | 117 / 239 | 113 / 179 | 143 / 144 |
| 1 s | 1 | proven / right | 204 / 279 | 203 / 279 | 171 / 276 | 173 / 249 | 191 / 191 |
| 1 s | 4 | proven / right | 226 / 281 | 189 / 278 | 193 / 276 | 199 / 268 | 218 / 218 |

On one thread both versions of Tilefish do the same work, and one or two endgames more or less are the clock.
What more threads are worth was measured on 1,147 other endgames of 826 games (every second one in `tools/lab/eg_positions.tsv.gz`,
CSW24), both versions in turn on the same machine, on eight GitHub machines of five kinds with four threads on two cores.
One thread proves 79.2% of them in 0.1 s, 88.5% in 1 s and 93.7% in 10 s.

| Time an endgame | Threads | Proven before | Proven now | More, of 100 endgames | Time now, of the time before | Time now, of that of one thread |
|---|---|---|---|---|---|---|
| 0.1 s | 2 | 78.9% | 81.5% | +2.6 (1.8 to 3.5) | 0.710 (0.700 to 0.721) | 0.699 (0.689 to 0.710) |
| 0.1 s | 4 | 77.0% | 82.8% | +5.8 (4.6 to 7.2) | 0.492 (0.481 to 0.504) | 0.623 (0.609 to 0.637) |
| 1 s | 2 | 88.5% | 90.5% | +2.0 (1.2 to 2.8) | 0.621 (0.607 to 0.634) | 0.610 (0.597 to 0.622) |
| 1 s | 4 | 87.4% | 91.0% | +3.6 (2.6 to 4.7) | 0.364 (0.355 to 0.374) | 0.513 (0.501 to 0.525) |
| 10 s | 2 | 93.9% | 94.6% | +0.7 (0.3 to 1.2) | 0.565 (0.556 to 0.576) | 0.549 (0.542 to 0.556) |
| 10 s | 4 | 92.9% | 94.8% | +1.8 (1.1 to 2.6) | 0.307 (0.301 to 0.316) | 0.450 (0.441 to 0.461) |

The times are those of all endgames that both sides of a comparison prove, added up; the intervals (95%) come from drawing the games again.

**Where Tilefish is not ahead.** With 1 s on four threads Macondo, searching to the end at once, is as good as level: of the
endgames that only one of the two proves in most rounds, 20 are Tilefish's and 12 Macondo's. With 20 s on four threads Macondo is ahead: it proved 279 of the 300, MAGPIE 269
and Tilefish 267. Macondo proved 17 that Tilefish did not, Tilefish 5 that Macondo did not. No two proven values differed. For a new position on one thread the three are as good as level (23.2, 24.1 and 25.8 µs): the lead in the
order of play comes from remembering the lines that the last move left alone.

**What is the same, and what is not.**

* PAT is MAGPIE's learned term for what a play opens on the board. It is on by default and makes its play
  different, not only slower, so the column with PAT is MAGPIE as its users run it, and the other three columns
  compare like with like: there, all three have MAGPIE's leave values and look for the same plays.
  That was checked: the best play has the same value in all three in all 874 positions with 14 or more tiles in the bag,
  and so have the 15 candidates of every simulation. In the 104 positions with fewer tiles in the bag, the engines
  adjust for a nearly empty bag in ways of their own.
* MAGPIE is built as its authors recommend, with clang and guided by a profile (`make release`), Macondo with
  `ReleaseFast`, its word map and its rack tables. Tilefish is built by `build.sh`, with g++ and without a profile.
* The positions come from games that Tilefish played against itself by static value, so they are of the kind that
  Tilefish meets. No engine was developed on the endgames.
* Nobody disagrees on an exact value. Macondo empties its
  table inside the clock (about 3 ms of 0.1 s), as it does in a game.
* A first full run on another machine (AMD EPYC 9V74) the evening before gave the same picture: Tilefish simulated 1.8 times as fast as MAGPIE
  without PAT and 1.5 times as fast as Macondo on one thread, here 1.8 and 1.4 times. Both machines have processors of one maker.
  Speed is not strength: the matches are [above](#24-december-2026-against-macondo-and-magpie-140000-games).

To repeat it on Linux: `bash tools/race/run.sh`, which fetches and builds the pinned versions and writes every
measurement to `race/`. What is timed, and the commands one by one, are in [tools/race](tools/race/README.md).

### Self-play on ENABLE (from 1.0)

Measured with engine-vs-engine matches on this machine (ENABLE lexicon, games played
in pairs with the same tiles and the players swapped, which removes a lot of luck):

| Match (A vs B) | Games | A's win rate | A's spread per game |
|---|---|---|---|
| Trained leaves vs **no leave values** (pure score maximiser), both static | 4,000 | **66.0% ± 1.5** | **+38.9 ± 3.0** |
| Trained leaves vs the built-in hand-made leave model, both static | 6,000 | 51.7% ± 1.3 | +3.7 ± 2.5 |
| static+ (endgame + pre-endgame solvers, 0.5 s) vs static | 800 | 51.9% ± 3.5 | +5.5 ± 7.1 |
| Short simulation (≈100 iterations per candidate) vs static+ | 300 | 51.3% ± 5.7 | −2.2 ± 10.3 |
| Simulation, 6 candidates × 300 iterations, vs static+ | 240 | 53.1% ± 6.3 | +12.1 ± 11.6 |

(± = 95% confidence interval. Every game is played twice with the same tiles and the
players swapped.)

What these numbers do and do not show:

* **Leave knowledge is the big win**: +39 points a game over a pure score maximiser, with
  roughly twice as many bingos. Self-training then beats a sensible hand-written model by
  a small but statistically clear margin.
* **The solvers help where they apply**: the endgame / one-tile pre-endgame solvers
  gained +5.5 points a game in these fast settings. That is not yet statistically
  significant because endgames decide only part of the games.
* **Simulation needs samples.** At about 100 iterations per candidate it was no better
  than the static evaluator (noise cancels its insight). At 300 iterations per candidate
  it gained +12 points a game (just significant on spread). Since then the ranking also
  blends the static evaluation in as a Bayesian prior, so short searches fall back on it
  instead of on noise. The `champion` setting runs thousands of iterations per candidate
  on all cores. It is too slow to measure with hundreds of games here.
* These self-play numbers say nothing about other engines; see
  [Against MAGPIE](#against-magpie) for that. Scrabble also has a lot of luck: even a
  perfect engine loses a good share of games to a world-class human, so the measure is
  always win rate over many games.

## What a championship needs from an engine

Chess championships broadcast Stockfish's evaluation because it is (1) the strongest,
(2) trusted, (3) easy to plug into anything. For Scrabble, today's reference engines are
**Macondo** (behind Woogles' BestBot), its faster successor **MAGPIE** and, historically,
**Quackle**.
Here is where Tilefish stands on each requirement:

| Requirement | Tilefish today |
|---|---|
| Official lexicons (CSW for WESPA/world championship, NWL for NASPA) | Any word list or `.kwg` file, with `.klv2` leaves; `train` learns leave values for it. You supply the licensed list. |
| Correct rules and scoring | Differential tests on sampled positions compare the move generator against brute force (every word at every position), the fast best-play search against full generation, and the endgame solver against plain minimax; `selftest` re-runs these checks, which are not proofs. Known limitation: the endgame search and its minimax reference treat two consecutive passes as game over (and also stop after six consecutive scoreless turns), while the game runner uses six consecutive scoreless turns rather than two passes. An independent referee checked every move of the MAGPIE matches. |
| Standard formats | GCG game records (read, write, review), CGP positions, KLV/KLV2 leave files. |
| Machine interface for broadcasts and GUIs | `--quiet` mode with one-line JSON analyses (win %, spread, every candidate). |
| Post-game analysis | `review`: every move vs the engine, with win % lost and a win-probability timeline. |
| Proven playing strength | **Partly.** December 2026, one thread, CSW24, every game logged: stronger than Macondo 1.0.8 (51.89%, 51.29 to 52.50) and than MAGPIE (50.61% and 50.45%, both intervals above 50%) at 0.1 s a move, level with both at 1 s, nothing proven at 0.3 s; stronger than Quackle, Wolges and Crab at all three times. October 2026: level with Macondo at BestBot's settings at 20 s (800 games) and, with four threads each, at 60 s a move (832 games). Older matches against MAGPIE were won by more, but were not logged. |

The threads of an endgame search share one transposition table without a lock, through
atomic reads and writes; an entry that two of them wrote in part fails its checksum and is
not used.

The last row is the whole job. The plan, in order of expected payoff:

1. **Measure at tournament length.** Against BestBot's settings this is done: at four
   threads and 60 s a move, 416 deal pairs, Tilefish is level within the interval
   (48.6%, 45.8% to 51.4%), so no "strongest" claim follows. Against MAGPIE it is not
   yet measured at that length. Deeper simulations (BestBot uses
   5 plies, Tilefish 2) are the first thing to try at that length.
2. **Pre-endgame.** Measured against MAGPIE from 7 tiles in the bag, Tilefish already
   gains 15 points a game at 1 s a move. With one tile in the bag it values every
   candidate against each possible last tile, and it plays simulations out to the end
   below 8 tiles. Missing: passing with one tile in the
   bag. Valuing a pass needs a nested solve from the opponent's side, because they
   don't know which tile is in the bag. Assuming they do makes a pass look never better
   than the best play, so that shortcut was left out.
3. **Speed = strength for simulation.** 2.1 made simulation 3.5 times as fast, and the search of
   December 2026 2.6 to 3.8 times as fast again, by remembering what a row or column offers instead
   of working it out for every position (how: [docs/HANDOVER.md](docs/HANDOVER.md)). Where its
   time now goes: looking up words for the choices of tiles, about a third; bounding the
   spans of a line, a fifth; listing the spans of lines not seen before, a twelfth.
4. **Endgame.** Rewritten in December 2026: plays are listed once for a row or column and the tiles
   left, and hopeless moves are ruled out by a play-out on the plays listed. On 2,290 endgames of
   games between static players, one core, against the exact best move:

   | Time | Points lost a turn, before | now | MAGPIE (22 December) | Winning chance lost a turn, before | now | MAGPIE |
   |---|---|---|---|---|---|---|
   | 0.1 s | 0.84 | 0.04 | 0.24 | 0.42% | 0.04% | 0.04% |
   | 0.3 s | 0.26 | 0.02 | 0.10 | 0.22% | 0.04% | 0.04% |
   | 1 s | 0.07 | 0.003 | 0.04 | 0.09% | 0.00% | 0.00% |

   (`tools/lab/egrace.sh`; one of the 2,290 positions is 0.04% of winning chance. Both solvers prove 2,001 of them
   within 8 s and agree on every one. MAGPIE's moves were made
   on another machine of the same kind.) Next: stuck tiles, and starting from a lexicon pruned to the words
   the remaining tiles can make.
5. **Train on the real lexicon.** For CSW24, MAGPIE's leave values are used as is. For
   other lexicons, `train` with at least 500,000 games. On ENABLE, learned leaves were
   worth +39 points a game over no leave knowledge.
6. **A learned evaluation (the AlphaZero/NNUE idea).** Top Scrabble engines still rely
   on leave tables plus simulation. A small neural network over board + rack + unseen
   tiles, trained on self-play outcomes, could judge board openness, hot spots and
   defence directly, and would make every simulation iteration smarter.
7. **Opponent modelling.** Inference assumes the opponent evaluates like Tilefish.
   Against humans, fit `InferenceParams` (tau, floor) to real tournament games.

## Your notes, and where they ended up

| Note | In the engine |
|---|---|
| "Deviance is poorly priced points of letters that can be filtered from noise" | Learned leave values (§7, §17): self-play measures what tiles are really worth. |
| "There are only endgames - no Scholar's Mate" | Endgame solver (§12), exact within the searched depth, with greedy estimates at the depth limit, plus the pre-endgame solver (§13). |
| "Use Set Dictionary for English lexicon" | Any word list compiles to a DAWG + GADDAG at start-up (§3). |
| "Use Stockfish for positional analysis" | Stockfish-style search tools: iterative deepening, transposition table, PVS, threads that share out one tree (§12). |
| "Search only needs to search through possible ones" | The GADDAG only ever builds legal words, and shadow bounds skip anchors that can't matter (§9). |
| "255 square board with bias" | The 15x15 = 225-square board with premium squares (§2). |
| "Roster is like captured pieces in Crazyhouse" | Racks as multisets (`Rack`), exchanges and passes are real moves (§9). |
| "Play for win vs best move" | Simulation ranks by win probability, with spread as a tie-breaker; `win=0` switches to pure spread (§11). |
| "Randomness of the pot can be minimised" | Tile tracking, common random numbers across candidates, inference of the opponent's rack (§11, §14). |
| "Game score and score need + number of tiles" | The win model is a function of spread and unseen tiles (§8). |
| "Win percentage + (potential for win percent)" | Each candidate gets a simulated win % (§11). |
| "Torch + Lila + AlphaZero" | Self-play training loop (§17); the neural-net step is roadmap item 6. |
| "4 person engine" | Tournament Scrabble is two players, which is what the search assumes. A multiplayer mode would need a different (non-zero-sum) search. |
| "Starting gets starting letterpoint until end" / first-move advantage | Measured by the win model: the player to move at the start wins about 55% of self-play games. |

## How the code is organised

`tilefish.cpp` is split into numbered sections:

| § | Section |
|---|---|
| 1-2 | utilities, tiles, board layout, racks |
| 3 | lexicon: DAWG + GADDAG builder (Daciuk's minimisation) or KWG loader, anagram word maps and letter-multiset filters |
| 4-6 | moves, board with incremental cross-checks, notation, scoring, validation |
| 7-8 | leave table (~915k leaves), win-probability model |
| 9 | move generator (GADDAG), static equity, best-play search (span bounds searched best first, word-spelling bounds, word maps, cached rack tables) |
| 10 | game rules and state |
| 11 | Monte-Carlo simulation |
| 12-13 | endgame and pre-endgame solvers |
| 14-15 | inference and the engine front-end |
| 16-17 | autoplay matches and self-play training |
| 18-19 | CGP/GCG and the command-line interface |
| 20-21 | self-tests, benchmarks, `main` |

Run `selftest` after changing the move generator. It runs differential tests on
sampled positions, comparing the generator against a brute-force generator that
tries every word everywhere, the fast best-play search against full generation
(`verifybest`), the endgame solver against plain minimax and its move lists against
full generation (`verifyendgame`); these checks are not proofs. `benchgen`, `benchsim`
and `benchendgame` measure speed on fixed positions.

## What changed from 2.2.5 to 2.2.6

The move Tilefish plays is the same as in 2.2.5.

* **Safari:** the engine no longer stops there with few tiles left in the bag. In a test with Safari's engine (WebKit 26, four threads) it had stopped
  in 22 of 24 game reviews, when the memory that its threads share grew; since it has all its memory from the start, in none of 24.
* **The first visit:** *Start game* is always in sight, the free word lists come first, a new visitor meets the level Easy, a tapped tile waits for
  its square, and the help begins with four lines.
* **Hints and reviews with 2 to 7 tiles in the bag go by the searches that choose Tilefish's own move.** They used to look at the 30 plays of highest static equity only, so with 2 to 7 tiles
  in the bag a hint could name another play than Tilefish would make, and a review could call Tilefish's own play a mistake.
  In 624 such positions a hint of 0.75 s named another play than Tilefish in the same time in 32% before and in 8% now, as often as Tilefish
  asked twice differs from itself (8%). With a second it was 39% before and is 16% now (with 2 to 4 tiles, where the page takes about that long, 49% and 21%),
  and by a slow judge the hint's play then loses nothing against Tilefish's. A review of half a second said of Tilefish's own play that it costs 3% or more
  in 9.5% before and in 1.3% now.
* **Report a problem**, at the foot of the page, in Help, and as the command `report` in the program: it shows the position and the version.
  The page opens a form on GitHub with them filled in, the program gives its address and the lines to paste. Nothing is sent before you send it. The program now also says which release it is (`version`).
* **Your own Collins or NWL file:** Tilefish says so if the edition has another number of words than the file. A file saved with a byte order mark
  no longer loses its first word, and a file that was refused is no longer played with in the next game. On the page, a list loaded in the middle
  of a game no longer spoils that game.
* **More is checked at every change and every night:** the word lists letter for letter, the endgame solver against a plain full search and under a
  thread checker, and that the page opens without a network.

## What changed from 2.2.4 to 2.2.5

The first two points and the last are about the setting `champion`, which is the program's own default and the level Champion in the browser. The browser's level
Strong is the setting `sim`, which has none of the three. The points on the browser's memory and on endgames hold for both.

* **With few tiles in the bag every legal play is looked at.** With 2 to 7 tiles in the bag Tilefish used to simulate the 30 plays
  of highest static equity, and in half of what it lost there the best play was not among them. Now all of them are played out to the
  end of the game on the same few draws, the better half on more, and so on. From positions with 2 to 7 tiles in the bag that scored 50.37%
  (50.23 to 50.51) at 0.3 s a move and 50.28% (50.13 to 50.42) at 0.1 s against the engine before it, 39,904 games each
  ([section 26](experiments/README.md)).
* **With two to four tiles in the bag a solver chooses, if there is time for it:** a second for the move with two or three, three seconds with
  four. It asks the endgame search who wins after each of the leading plays, for the 36, 120 or 330 sets of tiles that the bag may hold.
  Together with the choice among all plays it scored 50.58% (50.42 to 50.73) at 1 s and 50.78% (50.56 to 51.00) at 3 s
  against the engine before both, from positions with 2 to 7 tiles in the bag ([section 27](experiments/README.md)).
* **The browser version no longer runs out of memory on eight cores.** Every search thread remembered up to 95 MB of plays, twice over, and after the
  ends of a few games the engine reached the browser's limit and had to be started again. More than two threads now share what two may remember.
* **More threads now help with the endgame.** Each of them used to search the whole tree, and four were slower than one. Now they share out one
  tree: with a second on four threads 91.0% of 1,147 endgames are proven instead of 87.4%, and those that both versions prove take 0.36 of the time
  ([measurements](#speed-next-to-magpie-and-macondo-csw24-december-2026)). On one thread nothing changes.
  In games won that is next to nothing, because endgames were played nearly without a mistake before: 50.013% (50.005 to 50.022)
  over 80,000 games of nothing but endgames at 0.1 s a move ([section 28](experiments/README.md)).
* **Searches of 1 to 3 seconds of one thread's time play out to the end from 20 tiles in the bag** instead of 7. In games that start with 20 tiles in
  the bag that scored 50.17% (50.06 to 50.28) against 2.2.4, over 160,000 games at 1 s a move on one thread; over 12,000 whole games it was 50.17%, too, which
  proves nothing there (49.54 to 50.79). It wins by half a point a game less ([section 25](experiments/README.md)). With several threads the time of all of them counts,
  and that was not measured. Hints are as before; `review` and `go SECS include MOVE`, which compare two plays, look as far ahead as a search of that time does.

## What changed from 2.2 to 2.2.4

* **Short searches are stronger.** When Tilefish looks for a move to play and has up to a
  second of one thread's time, it now shares that time out by halves: after each round the
  better half of the candidates goes on, until two are left. Against the old search, 16,000
  games each, it scored 52.4% (51.7 to 53.1) at 0.1 s a move, 51.3% (50.6 to 52.0) at 0.3 s
  and 50.0% (49.4 to 50.6) at 1 s ([section 15](experiments/README.md)). Hints and reviews are as
  before; `halve=0` and `halve=1` decide it for searches of any length.
* **Long searches look deeper.** With 3 s or more of one thread's time the champion also shares it out by
  halves, looks four plies ahead instead of two, and plays out to the end of the game from 13 tiles in the
  bag instead of 7. Against the search before it, it scored 50.8% (50.1 to 51.4) at 3 s a move over 16,000
  games and 50.9% (49.9 to 51.9) at 10 s over 6,000 ([section 18](experiments/README.md)).
* **The endgame is played nearly without a mistake.** With the bag empty Tilefish now loses 0.04 points a turn at
  0.1 s instead of 0.84. In matches of nothing but endgames it beats the solver before it: 50.35% (50.26 to 50.45) at
  0.1 s a move, 50.11% (50.06 to 50.16) at 0.3 s and 50.04% (50.01 to 50.08) at 1 s. Over whole games that is one point
  of score more a game, close to the limit of what shows in games won: 50.10% (49.63 to 50.56) over 32,000 and 50.77%
  (50.11 to 51.42) over another 16,000 ([section 20](experiments/README.md)). It also keeps its time better than before.
* **Timed searches keep to their time.** At 0.1 s a move the old search took 19 ms too long, or
  more, on one move in twenty. No batch is now planned to take more than half of the time left.
* **Windows builds have 8 MB of stack**, as on Linux and macOS. The self-test, which has grown,
  needed more than Visual Studio's 1 MB.

## What changed in 2.2

* **The browser version** ([tilefishdev.github.io/TileFish](https://tilefishdev.github.io/TileFish/)),
  with Play, Practice, Two-player and Analyse modes, game clocks with the NASPA overtime
  rule, take-backs, saving and resuming, game review, and GCG import and export.
  Screenshots before and after: `docs/ui/`.
* **`ui` commands** for graphical front-ends (JSON): new game, moves, the engine's move,
  hints, exact take-back (the draws repeat), replay of a saved game, review of any move
  from its player's point of view, GCG import and export, positions in and out.
* **`savewords FILE`** exports any lexicon, a `.kwg` included, as a plain word list. The
  strength tests can now run on CSW24 and NWL23.
* **Measurement:** `tools/analyze.py` (intervals over deal pairs, bootstrap, multiple
  comparisons, match-length planning), build provenance in every match log, and
  `.github/workflows/experiment.yml`, which runs paired matches on GitHub's runners.
* **No change to the search.** Nine candidates were screened against 2.1: 3 and 4 plies on
  ENABLE, and the prior weight, candidate count and pruning threshold on CSW24. None
  passed, so 2.2 plays as 2.1 did. Every result, with its raw games, is in
  [`experiments/`](experiments/README.md).

## What changed in 2.1

* **Simulation 3.5 times as fast** (about 7,300 to about 26,000 positions a second on
  one thread), with the best-play search still exact. Each step was checked against
  full generation (`verifybest`) and a checksum of the simulation results:
  * rack tables (subset frontiers, bounds, the best exchange) are kept for the last four
    racks, since in a simulation every candidate hands the opponent the same rack;
  * every span's bound is computed once, in the bound pass, and spans are searched best
    first across the whole board from one-point buckets;
  * for each span shape, the rack subsets that spell any word are memoized, so the
    search only visits those;
  * span multipliers are updated as a span grows, square score caps come from per-rack
    score classes, anagram-map misses stop early, and each candidate's board is set up
    once per simulation.
* **Time use with several threads**: the `champion` setting stopped at 20,000
  iterations per candidate, which 2.1 reached after about 2 s on four threads. The cap
  is now 1,000,000, and batches and pruning checks grow with the iterations done, so
  their overhead stays small.
* **Passing**: the fast search now passes when a pass has the best equity, as the full
  move list does (verifybest found a lone blank kept with 40 tiles in the bag).
* **Easy to run**: ready-made downloads for Windows, macOS and Linux (built by
  `.github/workflows/release.yml`), `get-lexicon` scripts that fetched CSW24 or NWL23 (removed
  on 13 October 2026: players now load their own copy), and
  the word list is also looked for next to the program, so double-clicking it works.
  CI builds with g++, clang and Visual Studio. Tilefish is now GPL-3.0 licensed.
* **Match tools**: `tools/macondo_bot` plays Macondo with Woogles' BestBot settings
  through the referee. It and `tools/magpie_bot.c` are built against GPL-3.0 engines
  and carry GPL-3.0 notices.
* **Benchmarks**: `benchsim [SECS [THREADS [ITERS]]]` runs a fixed number of iterations
  for profiling and prints a checksum of the results. `benchendgame` plays its games
  with the plain generator, so every version is timed on the same endgames.

## What changed in 2.0

* **Lexicons**: `.kwg` files load directly; `.klv2` leaves and `.win` models next to the
  lexicon are found automatically.
* **Best-play search** (the inner loop of simulation), each step checked against full
  generation on thousands of positions:
  * Upper bounds per anchor couple the tiles played with the leave they keep.
  * A letter-multiset filter asks whether any subset of the rack spells a word with
    the tiles a span plays through, which cuts the anchors searched per position
    from 29 to 8.
  * Words then come straight from anagram maps instead of a GADDAG walk (two blanks
    included).
* **Endgame solver**: each side's plays are generated once. At every node they are
  filtered by the squares they depend on, and only plays touching new tiles are
  generated afresh. At the depth limit both sides play greedily to the end instead of
  counting rack values.
* **Engine protocol and match tools**: `position cgp` / `go movetime` / `bestmove`,
  `tools/referee.py`, and `tools/magpie_bot.c` for head-to-head matches.
* **Time control**: searches aim for the time budget, but candidate generation cannot
  be interrupted and simulation finishes its current batch before checking the clock,
  so moves can exceed the budget; iteration limits can also stop a search early.
  * The one-tile pre-endgame solver first values every candidate with both sides
    playing greedily to the end, then searches the leaders one ply deeper at a time,
    all to the same depth, while time allows. Positions with a blank on the rack used
    to take up to 11 s for a 1 s budget.
  * With two or three tiles in the bag and a second or more for the move, or four and three
    seconds, as many legal moves as there is time for are played out by static play with a few of
    the 36, 120 or 330 sets of tiles the bag may hold; for the leaders the endgame solver says who
    wins, on more and more of the sets, after a reply of the opponent where the move leaves tiles
    in the bag.
  * The simulation keeps the closest challenger in play instead of stopping once one
    candidate is ahead, continuing until the time or iteration limit is reached
    (or only one candidate remains). Inference of the opponent's
    rack counts against the same budget.
* **Training**: `train leaves=0` refits only the win model; `CSW24.win` and
  `NWL23.win` ship with it.

## Command reference

Type `help` inside the program. Command-line use:
`./tilefish --lexicon FILE(.txt|.kwg) [--leaves FILE] [--win FILE] [--threads N] [--color] [--quiet] [command; command...]`,
for example `./tilefish "autoplay 1000 sim static threads=8"`. Engine settings are written
`NAME:option=value,...` where NAME is `static`, `static+`, `sim` or `champion` and the
options are `time`, `iters`, `plies`, `cands`, `threads`, `win` (0 = rank by spread),
`tau` (trust in the static evaluation), `playout`, `wide` (0 = with 2 to 7 tiles in the bag, too, only the
plays of highest static equity are looked at, as `cands`, `latecands`, `egk`, `keep` and `win=0` ask as well), `pre` (0 = no solver with 2 to 4 tiles in the bag, 3 = none with 4;
`iters`, `playout`, `wide=0`, `cands`, `latecands`, `egk`, `keep` and `win=0` turn it off, too), `eg`, `egtime`, `peg`, `pegtime`,
`inf`, `leaves=FILE`, `winmodel=FILE`.

## License

Tilefish is free software: you can redistribute it and/or modify it under the terms of
the GNU General Public License as published by the Free Software Foundation, version 3
or (at your option) any later version. See `LICENSE`. It is the license Stockfish uses,
and MAGPIE and Macondo too. Collins Scrabble Words (HarperCollins) and the NASPA Word List
(NASPA) belong to their publishers and are not part of Tilefish. `OXENDICT.txt` is made from the English Speller Database, copyright 2000-2026 by
Kevin Atkinson, under its permissive licence (the notice is at the top of the file and in
[LEXICONS.md](LEXICONS.md)).

---
SCRABBLE® is a registered trademark of Hasbro, Inc. in the USA and Canada and of J.W. Spear &
Sons Ltd, a subsidiary of Mattel, Inc., elsewhere. Tilefish is an independent project. It is
not affiliated with, sponsored or endorsed by Hasbro, Mattel, HarperCollins, NASPA, WESPA, the
ABSP, Oxford University Press or Woogles.
ENABLE (Enhanced North American Benchmark Lexicon) is in the public domain.
