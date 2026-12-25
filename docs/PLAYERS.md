# Analysing your games with Tilefish

For tournament players: how to get Tilefish, give it your word list, and have it analyse a position
or a whole game. To drive it from another program see [PROGRAMMERS.md](PROGRAMMERS.md).

**Nothing to install:** the [browser version](https://tilefishdev.github.io/TileFish/) reviews a game
record (`.gcg`) too. The download uses every core of your computer and shows more of the analysis.

## Get it

From the [latest release](https://github.com/TilefishDev/TileFish/releases/latest):

| Your computer | File |
|---|---|
| Windows, 64-bit | `...-windows-x86_64.zip` |
| Mac with macOS 11 or later, Apple silicon or Intel | `...-macos.zip` |
| Linux, 64-bit Intel or AMD | `...-linux-x86_64.zip` |
| Linux, 64-bit ARM | `...-linux-arm64.zip` |

### The first start

**What you get is a text window**, not a board with tiles: you type `play`, and then moves such as `8D WORD`. For a board to click on, use the
[browser version](https://tilefishdev.github.io/TileFish/); the engine is the same.

Unzip the whole file, then start `tilefish.exe` (Windows) or `./tilefish` (macOS, Linux). The program
carries no paid signature, so expect a warning:

- **Windows** may say "Windows protected your PC". Choose *More info*, then *Run anyway*. Where Smart
  App Control is on (some Windows 11 machines), it may block the program, and Windows offers no way
  to allow a single one; use the browser version there.
- **macOS** says that Apple could not check it for malicious software. Choose *Done*, open *System
  Settings*, *Privacy & Security*, scroll down and choose *Open Anyway*. Or type
  `xattr -d com.apple.quarantine tilefish` in its folder.

### Check the download

Two checks for those who want to be sure, best done before the first start. The **checksum** shows that the file arrived whole. Download
`SHA256SUMS` as well and, in the folder with both files, run the line for your system; the long
number must be the one next to the file's name in `SHA256SUMS`:

```
Get-FileHash tilefish-*.zip                       # Windows, in PowerShell
shasum -a 256 -c SHA256SUMS --ignore-missing      # macOS: must say OK
sha256sum -c SHA256SUMS --ignore-missing          # Linux: must say OK
```

The **attestation** shows where the file came from: GitHub signs a statement that it built this very
file from Tilefish's public source. It needs the [GitHub CLI](https://cli.github.com):

```
gh attestation verify tilefish-VERSION-windows-x86_64.zip --repo TilefishDev/TileFish
```

Without a GitHub account, download the `.sigstore.json` file of the release too and add
`--bundle` and its name. (v2.2.3 and older have neither
file, so both checks begin with v2.2.4.)

## Your word list

It starts with ENABLE, a free list. Collins and NWL belong to their publishers and are not included.
If you have a copy that you are entitled to use (a text file, one word a line, or a `.kwg`), save it next
to the program as `CSW24.txt` or `NWL2023.txt`, and it is used from then on. Or name it:

```
tilefish --lexicon /path/to/CSW24.txt
```

The first lines must name your list, and leave values and a win model for it; Tilefish brings its own
for both lists. For Collins they end in `CSW24.klv2` and `CSW24.win`. For ENABLE:

```
lexicon ENABLE: 168551 words, 796859 graph nodes, built in 0.9s
leave values: 914624 entries from ENABLE.leaves
win model from ENABLE.win
```

## Analyse a position

Load a game record and go to the position before a move. The examples use `example.gcg`, which comes with
the program, so you can follow them; `gcg example.gcg` alone lists the moves with their numbers.

```
tilefish> gcg example.gcg 19
tilefish> go 10
```

`go 10` thinks for ten seconds:

```
727 of 727 legal plays tried, the best of them on 21724 draws, played out to the end, 10.0s.
win% also counts what such play-outs miss, above all tiles left in the bag; points count a little for the order:
  #  play                      pts  keeps    static    win% (+/-)    vs #1 (+/-)    sim-eq (+/-)   iters
  1  2L SHR(I)                  29  ENQT       19.3     9.6 ( 0.4)                   +12.3 ( 0.6)   21724
  2  A11 (H)ETHS                36  NQR        22.9     8.9 ( 0.4)    -0.7 ( 0.5)    +18.8 ( 0.6)   21724
  3  9E N(A)H                   21  EQRST      19.5     8.6 ( 0.5)    -1.0 ( 0.5)     +7.6 ( 0.7)   21724
  4  10H H(E)N                   8  EQRST       6.5     8.4 ( 0.7)    -1.2 ( 0.7)     +1.1 ( 1.0)   10672  dropped
  5  11I (L)EHR                 14  NQST        8.6     7.2 ( 0.6)    -2.4 ( 0.5)     +2.3 ( 1.0)   10672  dropped
  6  14A SHR(I)                 14  ENQT        4.3     6.2 ( 0.6)    -3.4 ( 0.5)     +8.8 ( 0.9)   10672  dropped
  7  J8 HE                       9  NQRST       2.8     7.3 ( 1.0)    -2.3 ( 1.0)     -3.4 ( 1.3)    5335  dropped
  8  N5 HER                     19  NQST       13.6     6.3 ( 0.8)    -3.3 ( 0.8)     +0.7 ( 1.3)    5335  dropped
(+/-) is the 95% margin of error. dropped = looked weaker early on, so got less of the time.
best: 2L SHR(I)  (29)   [simulation]
```

Would you have played EH for 30? Ask about your own move. Half of the time then goes to it and the best
play alone, and after the same table comes:

```
tilefish> go 20 include J9 EH
```

```
Your move J9 EH against it, 154746 iterations each:
  #  play                      pts  keeps    static    win% (+/-)    vs #1 (+/-)    sim-eq (+/-)   iters
  1  2L SHR(I)                  29  ENQT       19.3     9.5 ( 0.2)                   +12.2 ( 0.2)  154746
  2  J9 EH                      30  NQRST      23.8     0.6 ( 0.1)    -9.0 ( 0.2)     +3.3 ( 0.2)  154746
(+/-) is the 95% margin of error.
```

No game record? Paste a position in CGP form, as Woogles, Macondo and MAGPIE write it, and set the rack:

```
tilefish> cgp 15/15/15/15/15/15/15/5CAT7/15/15/15/15/15/15/15 AEINRST/ 5/0 0
tilefish> rack AEINST?
```

### Reading it

- **win%** is the chance to win the game from here. The plays are ranked by it, not by points, which is why
  29 points can come before 36. With 2 to 7 tiles in the bag, as here, the draws are played
  out to the end of the game with quick moves, which make too little of tiles left in the bag and of tiles played, so
  win% is corrected for both. Among plays that are level in win% the one with more points comes first.
- **vs #1** is the difference in win% from the first play.
- **(+/-)** is how sure the search is: with 95% confidence the true average lies that close to the number before
  it. If "vs #1" is smaller than its own margin, the search has not settled which play is better, and the
  line at the end says so. It covers the luck of the draws only, not what Tilefish may misjudge.
- **static** is the play's points plus the value of the tiles it **keeps** (a table learned from self-play): what a
  quick look says, before any search.
- **sim-eq** is what the search says in points: how much better your lead is expected to be a few turns
  later, tiles kept included.
- **iters** is how often a play was tried. **dropped** plays looked weaker early on and got less of the time, so
  their margins are wide; ask with `include` before you trust them. A play marked *not searched* was too far
  behind in static.
- **Why this play?** Compare the columns. More `static`: it scores more or keeps better tiles. Less `static`
  but more win%, as here: the difference is what comes next, for your rack and for the opponent's reply.
  Tilefish does not say it in words here; the browser version's review does, briefly.

`sim 10` prints the same table for thirty plays. It looks two plies ahead where `go` looks four when it has the time,
so the two can differ a little.

**One tile in the bag.** `go` tries the plays with each tile that may be left. Two moves later in the same game:

```
tilefish> gcg example.gcg 21
tilefish> go 10
```

```
each play tried with each of the 8 tiles the bag may hold (win: with how many it wins; spread: points gained, on average):
  13G Qu(E)RIST            win  50.0%  spread  +38.8
  L1 Qu(OD)S               win   0.0%  spread  +32.1
  G13 Qu(A)                win   0.0%  spread  +26.8
  13G Qu(E)RN              win   0.0%  spread  +23.0
  13H R(E)QuIN             win   0.0%  spread  +19.8
best: 13G Qu(E)RIST  (50)   [pre-endgame]
```

QUERIST for 50 wins with four of the eight tiles, and nothing else shown wins at all. `peg 30` lists more plays; those from
the seventh on are looked at less deeply.

**Two to four tiles in the bag.** With a second or more, or with four tiles three seconds, `go` takes the 36, 120 or 330 sets of tiles
that the bag may hold one after the other, and searches the endgames that follow the leading plays. The last column says with how many of
the sets it did so: a play that soon looked worse got fewer, and its numbers are rougher. A play you ask about with `include` gets as many as the best. All of them are estimates, given without a margin of error.

```
tilefish> gcg example.gcg 20
tilefish> go 10
```

```
170 of 170 legal plays tried, the leaders with up to 330 sets of tiles the bag may hold and a search of the endgames, 6.0s.
win: estimated chance to win; spread: points gained if both then play by static equity, on average.  The first few are
compared once more by deeper searches, and points count a little, so the order is not quite that of win%:
  G12 JAV(A)               win  93.3%  spread   +2.0  330 sets
  13F JIV(E)               win  89.9%  spread   -2.9  330 sets
  14A FUJ(I)               win  88.8%  spread   -2.0  330 sets
  13G AV(E)                win  86.1%  spread  -15.3  316 sets
  A3 JAVA                  win  81.9%  spread   -0.6   62 sets
best: G12 JAV(A)  (15)   [pre-endgame]
```

JAVA for 15 points wins more often than FUJI for 28.

**The end of the game.** With the bag empty, `endgame 30` solves it. `exact` means that the best play is proven;
otherwise it is the best found in the time. A value counts the points gained from here on, yours minus the
opponent's, and for the other plays it is an upper limit:

```
tilefish> gcg example.gcg 22
tilefish> endgame 30
```

```
Solving: AAAIIVZ vs NO (spread 7)
  endgame depth  1: best 6L IZA(R)              value   -9  0.02s
  endgame depth  2: best 6L IZA(R)              value   -9  0.02s
  endgame depth  3: best 6L IZA(R)              value   -9  0.02s
  endgame depth  4: best 6L IZA(R)              value   -9  0.02s
  endgame depth  5: best 6L IZA(R)              value   -9  0.02s  (exact)
best: 6L IZA(R)  value -9  final spread -2  (exact)
principal variation:  6L IZA(R)  [opp] 2L NO
root moves:
  6L IZA(R)                  -9
  M11 ZI(T)I                 -11
  1M ZI(T)                   -11
  M11 ZI(T)                  -11
  14M AVA                    -19
  L11 VA(S)A                 -19
  L11 VI(S)A                 -19
  N8 AVA                     -22
```

## Analyse a whole game

```
tilefish> review example.gcg 3
```

Three seconds a move, and three more to compare your move with its choice where they differ. Woogles and
Quackle save games as `.gcg`; only moves whose rack is in the record are judged.

```
Reviewing example.gcg: 25 lines, 3.0s per move, 4 thread(s)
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

`=` means that you played Tilefish's choice. **win% lost** is what the move cost in winning chance, with its
margin of error: `?` marks 2 to 5%, `??` more, and `(?)` a loss that the margin still covers. **spread lost** is the same
in points. **P1 win%** is player 1's chance before the move, so reading down the column shows where the
game turned.

## How long to think

| For | Time |
|---|---|
| A whole game | `review FILE 3`, about two minutes a game |
| One position | `go 10`. Most middle-game choices settle within seconds, and more time seldom changes them |
| Your move against its choice | `go 20 include MOVE` |
| Two plays that stay close | `go 60 include MOVE`: four times the time halves the margin. Plays within half a point of win% may change places from one run to the next, and it hardly matters which you choose |
| An endgame that is not yet `exact` | `endgame 60` or more |

Tilefish uses every core; `threads 4` limits it to four.

## What it can and cannot do

- It judges with what the player to move could see: the board, the rack, and the tiles unseen.
- It is strong, and not an oracle. In matches of December 2026 with up to a second a move it was
  stronger than Quackle, Wolges and Crab and level with Macondo and MAGPIE
  ([the figures](../README.md#how-strong-is-it)).
- Before the bag is empty every number is an estimate from random draws, and assumes that the
  opponent plays much as Tilefish does.
- It looks at the thirty most promising plays by `static`, so a quiet fishing or blocking play may be
  missing: ask for it with `go 20 include MOVE`. With 2 to 7 tiles in the bag `go` and `review` try every
  legal play, as far as the time allows; the first line of `go` says how many.
- With one tile in the bag it tries the forty most promising plays, and does not consider passing.
- It explains nothing in words on the command line, and offers no word lookup.
- Use it before and after a game, never during one: tournament rules forbid electronic aids.

## Something wrong, or an idea?

Type `report`. It prints the address of the forms on GitHub, the version and the position, to be pasted there. For a wrong play, set the position up
first (`cgp`, or `gcg` with the number of the move) and say which play is better. Reports are public, and you need a free GitHub account.
