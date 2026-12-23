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

### Check the download

Two checks, before you start it. The **checksum** shows that the file arrived whole. Download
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
gh attestation verify tilefish-v2.2.4-windows-x86_64.zip --repo TilefishDev/TileFish
```

Without a GitHub account, download the `.sigstore.json` file of the release too and add
`--bundle` and its name. (Both checks work for releases after v2.2.3, the first to have these files.)

### The first start

Unzip the whole file, then start `tilefish.exe` (Windows) or `./tilefish` (macOS, Linux). The program
carries no paid signature, so expect a warning:

- **Windows** may say "Windows protected your PC". Choose *More info*, then *Run anyway*. Where Smart
  App Control is on (some Windows 11 machines), it may block the program, and Windows offers no way
  to allow a single one; use the browser version there.
- **macOS** says that Apple could not check it for malicious software. Choose *Done*, open *System
  Settings*, *Privacy & Security*, scroll down and choose *Open Anyway*. Or type
  `xattr -d com.apple.quarantine tilefish` in its folder.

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
@@START@@
```

## Analyse a position

Load a game record and go to the position before a move. The examples use `example.gcg`, which comes with
the program, so you can follow them; `gcg example.gcg` alone lists the moves with their numbers.

```
tilefish> gcg example.gcg @@N@@
tilefish> go 10
```

```
@@GO@@
```

No game record? Paste a position in CGP form, as Woogles, Macondo and MAGPIE write it, and set the rack:

```
tilefish> cgp 15/15/15/15/15/15/15/5CAT7/15/15/15/15/15/15/15 AEINRST/ 5/0 0
tilefish> rack AEINST?
```

### Reading it

```
tilefish> sim 10
```

```
@@SIM@@
```

- **win%** is the chance to win the game from here, and the plays are ranked by it, not by points. That is why
  a lower score can come first when you are ahead or behind.
- **static** is the play's points plus the value of the tiles you keep (a table learned from
  self-play). It is what a quick look says, before any search.
- **sim-eq** (`sim` in `go`) is what the search says in points: how much better your lead
  is expected to be a few turns later, tiles kept included.
- **(+/-)** is how sure the search is: with 95% confidence the true average lies that close. If two
  plays are nearer than that, treat them as equal and choose by taste. It covers the luck of
  the draws only, not what Tilefish may misjudge.
- **iters** is how often a play was tried. `x` or `pruned` marks plays dropped early as clearly worse, so their
  numbers are rough. In `go`, a play with `0 it` was never searched: ignore its `sim` and `win`.
- **Why this play?** Compare the columns. More `static`: it scores more or keeps better tiles
  (`gen 10` lists points and tiles kept). Equal `static` but more `win%`: the difference is what the
  opponent can do next, or what the board leaves you. Tilefish does not say it in words here; the
  browser version's review does, briefly.

**The end of the game.** With the bag empty, `go` or `endgame 30` solves it. `exact` means proven;
otherwise it is the best found in the time:

```
@@END@@
```

With one tile in the bag, `peg 30` tries every play against each tile that may be left:

```
@@PEG@@
```

## Analyse a whole game

```
tilefish> review example.gcg 3
```

Three seconds a move. Woogles and Quackle save games as `.gcg`; only moves whose rack is in the record
are judged.

```
@@REVIEW@@
```

`=` means that you played Tilefish's choice. **win% lost** is what the move cost in winning chance, `?` marks 2 to
5% and `??` more, and **spread lost** is the same in points. **P1 win%** is player 1's chance before
the move, so reading down the column shows where the game turned. A loss of a few tenths of a per cent is
within the error of a short search: look again at that position with `gcg FILE N` and `sim 30` before you
believe it.

## How long to think

| For | Time |
|---|---|
| A whole game | `review FILE 3`, about a minute or two a game |
| One position | `go 10`. Most middle-game choices settle within seconds, and more time seldom changes them |
| Two plays that stay close | `sim 60`: four times the time halves the (+/-) |
| An endgame that is not yet `exact` | `endgame 60` or more |

Tilefish uses every core; `threads 4` limits it to four.

## What it can and cannot do

- It judges with what the player to move could see: the board, the rack, and the tiles unseen.
- It is strong, and not an oracle. In matches of December 2026 with up to a second a move it was
  stronger than Quackle, Wolges and Crab and level with Macondo and MAGPIE
  ([the figures](../README.md#how-strong-is-it)).
- Before the bag is empty every number is an estimate from random draws, and assumes that the
  opponent plays much as Tilefish does.
- It looks at the thirty most promising plays by `static`; a play outside them is not searched. A quiet
  fishing or blocking play may be missing.
- With one tile in the bag it does not consider passing.
- It explains nothing in words on the command line, and offers no word lookup.
- Use it before and after a game, never during one: tournament rules forbid electronic aids.
