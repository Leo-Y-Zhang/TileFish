# Handover (state at 25 December 2026)

**Tilefish is finished, and may rest.** Version 2.2.6 is the last one planned: the engine's strength is frozen, and what comes now comes from the
people who use it. The two sections below are all that is needed to keep it running; the rest of this file is for somebody who wants to
change the engine (with `experiments/README.md`).

## How Tilefish looks after itself

There is no server, no account, no database and no key. The page is a set of files on GitHub Pages; everything runs on the player's device,
and the puzzles are worked out there from the date. Nothing expires by itself.

| What runs | When | Red means |
|---|---|---|
| `nightly.yml`: every reader of outside data is fuzzed, games are played with each move checked, the endgame solver is compared with a plain search and put under the thread checker | every night (GitHub may start it hours late) | A real fault, as a rule. The input that broke something is kept with the run (`broken-...`): make a test of it that fails, then repair. If only `macos` lacked a machine, the run says so with a warning and stays green |
| `selftest.yml`, `web.yml`, `secret-scan.yml`, CodeQL | at every pull request, and on `main` | Do not merge. If a job of `selftest.yml` or `nightly.yml` had no machine ("not acquired by Runner"), `again.yml` starts it again by itself, twice at most; the others: `gh run rerun RUN --failed` |
| Dependabot: new versions of GitHub's actions | once a month, one pull request | Merge it when its checks are green; it touches only `.github/` |

What will need a hand one day, and how one notices:

- **GitHub switches the nightly timer off after 60 days without a commit.** Our own daily look switches it on again, as long as that look runs. Without it:
  Actions, nightly, "Enable workflow". A merged pull request counts as activity.
- **GitHub retires a machine image** (`ubuntu-22.04`, `macos-15`, ...): the job fails and names the image. Put the next name into the workflow; for the
  Linux downloads read "Downloads and releases" first, since the image decides on which processors they run.
- **A browser changes its rules**: `web/ui-test.js` drives the page in the Chrome of GitHub's machine, so the next pull request shows it.
- **Somebody reports a problem** (Issues): the form brings the version and the position. `cgp POSITION` in the program sets it up, `go 10` shows what Tilefish thinks.
  A wrong play is a fault only if a long search (`go 60`) or a solved endgame says so too.

## How to make a release

1. A branch with the change. Raise `TILEFISH_VERSION` in `tilefish.cpp`: program, page, SIU and the release workflow take the number from there.
   Say in the README under "What changed" what a player notices.
2. A pull request; all checks green; merge. The page is live a few minutes after `web.yml` on `main` has ended.
3. Rehearse, which publishes nothing: `gh workflow run release.yml --ref main`. It builds the four downloads and tries each on another machine.
4. Publish: `gh workflow run release.yml --ref main -f tag=vX.Y.Z -f publish=true`. If a machine was missing, start only the failed jobs again
   (`gh run rerun RUN --failed`); nothing is published before every trial has passed.

**25 December: the endgame on several threads.** The workers of `EndgameSolver::solve` share out one tree: all are at the same iteration (`deepen`), a move that one of them is at is
left for later by the others (`busy_`, only a hint), and the best move found at the root is known to all (`round_`). Searches that only ask who wins (`EndgameParams::decided`)
or have a budget in nodes run on one thread, and on one thread the search is node for node what it was. In a solve that is not finished the best move can come from the
last, unfinished iteration and need not be the first of the root's list; that is so on one thread as well. The stress tests and comparisons are on the branch `lab-egt2`
(`tools/lab/egmerge.sh`), which is never merged.

**24 December: few tiles in the bag.** Most of what the engine lost, it lost with 2 to 20 tiles in the bag (sections 24 and 25 of `experiments/README.md`). Two parts
are new. `Simulator::widen` chooses among all legal moves with 2 to 7 tiles: static play-outs to the end on even deals, halving, and a bonus for what such play-outs miss.
`LateSolver` (§13b) chooses with 2 or 3 tiles if there is a second for the move, and with 4 if there are three seconds of thread time: all sets of tiles the bag may hold, static
play-outs first, then the endgame solver, which is asked only who wins (`EndgameParams::decided`). Hints, reviews and questions about a named move use
the same two (`EngineConfig::asked`: such a move stays to the end, tried as often as the best); their win% is `SimCandidate::chance`, which the order goes by. Between 1 and 3 s of thread time play-outs go to the end from 20 tiles in the bag
(`EngineConfig::out_from`; section 25, on since 25 December). The endgame solvers
of many threads share what they may remember (`EndgameSolver::share`): with 8 threads the browser build used to reach its 1 GB after a few games; `web/memory.js` checks it.
In Safari that memory must never grow while threads run (22 of 24 reviews stopped with `std::bad_alloc` or a read out of bounds, December 2026): `web/worker.js` gives it
all at the start there, and `web/webkit.js` checks it.

**23 December: the search for the best play rewritten (2.6 to 3.8 times as fast, the same play).**
`MoveGen::generate_best`, which play-outs call all the time, gives bit for bit what it gave
before: the fixed-work checksum is still `349.2837`, `verifybest` finds no difference in 40,000
positions, and simulations on Collins 2024 end in the same sums. Timed in turn on one machine
(`tools/lab/variants.sh`), a simulated move takes 16.2 us instead of 61.5. What it does now:

- *Lines.* A board keeps a number for all that a play along each row and column depends on
  (`Board::look`), and the search remembers a line's spans under it: 92 lines of 100 were seen
  before. A line that keeps coming back loses the spans where no word fits whatever the rack
  (`prune_line`; they are 63% of the spans that hold several tiles).
- *Racks.* `RackTab` holds the choices of tiles to play, with their keys, scores and leave
  values; leave values lie in one plain table, by rank among all multisets of up to six tiles.
- *Replies.* Every candidate hands the opponent the same rack and changes about ten lines of
  thirty, so what a line offers a rack is remembered (`Known`), and the reply to the next
  candidate looks at the new lines only.
- *Look-ups.* A move asks some 800 times whether tiles spell a word with those played through,
  and 30 times they do: a filter of three bits a key (`KeyFilter`) answers first.
- *Ties.* Of plays worth the same, `order_of` names one, so that the search may go in any order.
- *Cross-checks* are looked up by their letters (`Lexicon::fits`).

The self-test checks each of these against the plain way. `set_shadow(false)` is the plain
generator (`benchgen ... plain`).

**23 December: the endgame solver rewritten.** `EndgameSolver` no longer generates moves at a position. `MoveGen::line_plays`
lists the plays of a row or column for the tiles left to a side (`Choices`), under the line's number (`Board::look`), and a
position's moves are thirty such lists; the words that a choice of tiles spells with those played through are remembered too
(`Fills`). `estimate` judges a move by a play-out on the plays listed: near the horizon a move far below what the side has
already is not searched (`MARGIN`, `ROOT_MARGIN`; such a result is not marked exact), and a reply that goes out at once is a
proven bound. Search depths are 1, 2, 4, 6 and so on. With both blanks a side can have 40,000 plays: a long list
(`LONG_LIST`) is searched by groups of the same tiles (`first_play`), and the clock is read after so much work
(`Worker::ticks`), not after so many nodes; `tools/lab/egtwo.sh` measures how late it is on 338 such endgames. Bench: `tools/lab/egrace.sh` (2,294 endgames, exact values kept
in `tools/lab/eg_values.tsv.gz`), profile `tools/lab/egprofile.sh`. The daily endgame's rule has a new number
(`DAILY_EG_VERSION`), since a budget in nodes now finds other things.

**13 October, later: no risk (the owner left the decisions to the project).** Tilefish no
longer fetches Collins or NWL from anywhere: a player loads their own copy (the start card's
"Load my copy", kept on the device by `web/worker.js`, or `--lexicon` / `CSW24.txt` beside the
program), and copies earlier versions fetched are deleted from browsers. Tilefish's own leave
values for both lists (`CSW24.klv2`: 800,000 self-play games, `NWL23.klv2`: 400,000, both from
ENABLE's values) come with the site and the downloads. Against MAGPIE's in 40,000-game static
matches: 49.6% and 49.8% (both +/- 0.5), level; registered matches still use MAGPIE's. The
`get-lexicon` scripts and their Windows CI job are gone; the strength tests fetch the lists
and MAGPIE's leave values with `tools/research-lexicon.sh`, so registered matches keep their
conditions. The board's bonus squares have Tilefish's own colours. The default list for new
visitors is ENABLE. The owner then renamed the repository to TileFish and every address was
changed (PR #57); since 21 December 2026 the repository is TilefishDev/TileFish and the site is
at https://tilefishdev.github.io/TileFish/. A lawyer reviews any paid or app-store version first.

**13 October: word lists, trademarks and tournament rules (PRs #54 and #55).** No
registered experiment ran, and **the default search is unchanged** (checksum `349.2837`).

- *Word lists:* CEL, the Common English Lexicon (68,135 everyday words, MIT licence), comes
  with Tilefish as a fourth free list (`CEL.txt` from `tools/make_cel.py`; leave values and
  win model learned from 800,000 self-play games, which beat ENABLE's on CEL: 51.6%, +3.5).
  Collins 2024 and NWL2023 were checked and are the current editions; MAGPIE-DATA has nothing
  newer. Older editions are left out on purpose.
- *Trademarks:* titles call Tilefish a crossword game engine; SCRABBLE® appears only to say
  whom it is for, with the right owners (Hasbro in the USA and Canada, J.W. Spear & Sons, a
  Mattel company, elsewhere). `docs/DISTRIBUTING.md` says what may be shared, what needs
  permission (Collins and NWL: only a licence makes them risk-free) and what an app-store or
  paid version needs. The owner asked for no risk; two open choices are theirs: licences from
  NASPA and HarperCollins, and renaming the repository (its name and the site's address
  contain the mark; renaming moves the site and breaks old links).
- *Tournament rules* (Play and Practice): Casual (words checked, as before), NASPA (double
  challenge with NWL and the free lists, 5 points a word with Collins) and WESPA / ABSP (5 or
  10 points a word, or a free challenge). Words are not marked as they are placed; a phony is
  played with `ui phony` and comes off (Tilefish always challenges, as it knows every word);
  the player's challenge of Tilefish's play uses `ui lastwords`, then `ui bonus N` or a pass
  (double). The record keeps both (`phony MOVE`, `MOVE bonus N`), so take-backs, reloads,
  links and GCG export and import carry them. WESPA overtime: 10 points a minute or part, and
  10 minutes over forfeits with a margin of at least 100. Sources: WESPA rules (via search;
  the association sites are blocked from the cloud environment), Macondo's challenge code.
  Not done: Tilefish never plays phonies, the last play of a game cannot be challenged, and
  Two players keeps words checked.

**11–12 October: work on the browser version and the engine's interfaces (PRs #35–#51).**
No registered experiment ran in this work (section 14's screen came after it, below), and
**the default search is unchanged** (fixed-work checksum `349.2837`, natively and in the
browser build). What changed:

- *Engine, without changing a decision:* word lists load about twice as fast (#37: a leave
  file loads into an empty table instead of over the built-in model, the `.klv2` reader builds
  no strings, the anagram indexes use a radix sort; saved leave tables byte-identical, games
  identical). `ui hint`, `ui review` and `go … json` give a solved endgame's best line
  (`line`, and `playedLine` in a review), and `ui hint`/`ui review` make the values of the five
  moves they show exact (#40: the solver proves only the best move's value; the others were
  upper bounds, 57 of 100 too high). New `ui infer [SECS]` reports what the opponent probably
  kept, by the inference the simulation already uses (#41). None of these paths is used by the
  engine's own choice of move.
- *Browser:* works offline once opened and installs as an app (#36, `web/coi-sw.js` keeps a
  copy of each file; `web/manifest.webmanifest`, `web/icons/`); finished games as links that
  open in the review (#38, `#game=` holds the moves, checked before they reach the engine,
  which takes `;` between commands); endgame puzzles solved by the exact solver, preferring a
  single answer (#39, #43); the best play to the end of a solved endgame in reviews, hints and
  puzzles (#40); "Estimate Tilefish's rack" in Practice (#41); a board editor in Analyse and
  "Analyse from here" in the review (#42, #44); back up and restore of games and stats (#44);
  the last fortnight's daily puzzles and a shareable result (#43, #45); exchange by keyboard
  (#45); the cards (start, end, games, help) take the keyboard focus and keep Tab inside
  (#48); fixes: a Practice game's review now judges both sides (#35), clocks run again after a
  reload in Play and the start screen can be closed (#46), and an endgame puzzle move that goes
  out no longer ends a game (#48: a wrong one locked the puzzle's remaining tries), and an
  imported record's moves are judged only from the racks it gives (#49: a record without
  racks sent the review's search an impossible rack, out of bounds in the engine; such moves
  now say why they are not judged).
- *Tests:* CI now drives the page itself (#47, `web/ui-test.js`: Playwright with the runner's
  Chrome plays a Practice game, reviews it, opens its link, solves both kinds of puzzle and
  analyses a board set up by hand, failing on any page error). The sanitizer job also fuzzes
  the `ui` commands (#50, `tools/fuzz_ui.py`: moves, positions and game records, legal,
  mutated and random), which is how #49's out-of-bounds read was found. The smoke test also
  checks endgame lines, `ui infer` and the review of imported records; the self-test checks
  the radix sort and the leave table's shortcuts.

The daily endgame (#51) is chosen the same way on every device: its seeds are tried in a fixed
order with no clock, and each position is solved with a budget in search nodes, not seconds
(`ui hint 0 nodes=N`: one thread, a table emptied for each solve, a fixed salt; N nodes for
the solve and N more shared by the exact values shown, N = 100,000 in `app.js`), so which
positions are solved, and their values, depend on the position alone. A time limit could not
do this: some 10-tile endgames take over a minute on one thread, so a slow device would pass
over positions a fast one solves. Once chosen, a day's endgame is kept on the device
(`DAILY_EG_VERSION` in its key: change it whenever the rule changes). The self-test and the
smoke test check that such a solve gives the same answer on one thread and several, after
other solves.

Next steps are unchanged (below).

**Added later on 4 October (section 11, no new games):** a reanalysis with the new
`tools/latebias.py` found that Macondo's own late-game estimates run as high as
Tilefish's (+15.9 against +12.9 points), that the "empties the bag" effect was the bag
size, that Tilefish's extra points against Macondo come partly after a game is settled
(games still open late are level, 50.3%), and that section 4's 41–100 conversion gap
shrinks from 10.8 to 3.0 points on fresh games. No late-game deficit against Macondo is
established. README notices were also tightened (not affiliated with Hasbro, Mattel,
HarperCollins, NASPA or Woogles; the stale 55.0% headline replaced by the current
level result; PRs #23 and #24 put those notices and self-hosted web fonts on main).

**Added later still (section 12):** Tilefish now accepts the referee's game history, so its
opponent-rack inference can run in matches for the first time (every earlier match measured
it without inference). Two screens were dispatched; see the table below and section 12.

**Added on 5 October (section 13, no new games):** a replay study (`tools/allocstudy.cpp`)
found that the middle-game search already picks the move a much longer 2-ply search would
pick from about 1.5 s on one thread (ENABLE, 60 positions), that its early pruning dropped no
better move there (1 of 1,053 in the late phase), and that no candidate ranked 31–60 beat the
top 30 (30 positions). So more samples or more candidates cannot improve the middle-game
choice after that; a gain at 20–60 s has to come from spending the time on a different
question (section 13 lists two; none is registered yet). Also fixed:
opponent-rack inference cut short by the clock weighed the first leaves in letter order
(mostly blanks and A's), and now weighs a fair random sample; a self-test checks it. A
complete pass gives the same model as before, and matches without history never infer, so
the default search is unchanged (an always-zero term was also removed from the static
evaluation; the fixed-work checksums are identical).

**Added on 6 October (section 9's result):** the tournament-budget match is complete. Job
36's re-run finished the run, `report.yml` recorded all 416 pairs, and section 9 now has its
results subsection. Tilefish (default, `iters=100000000`) against Macondo `simming 5`, CSW24,
60 s a move, four threads each: **48.62% (45.79% to 51.44%), −10 Elo (−29 to +10), +3.2
points a game (−2.2 to +8.7): level within the interval** under the registered rule. The
descriptive analyses registered in section 11 show no Tilefish advantage after a game is
settled at this budget (−0.5 points), level open games (46.7% of 287), Macondo converting
small late leads a little more often (no interval excludes zero), and both engines' late
estimates running high by similar amounts (+16.0 and +17.2).

**Added on 12 October (section 14):** a registered screen of section 13's first proposal, the
top three finalists played out to the end of the game for the last three quarters of a move
(`champion:deep=3,deepplies=40,deepfrac=0.25`, no code change). It **fails**: 47.88%, −1.8
points a game against frozen `v2.2.1` (needs > 50% and a positive spread); 54.12% against
Macondo on the `fresh-9200` deals (needs ≥ 52.25%: met, +1.88 points over the default on the
same deals, −4.25 to +8.12). The play-outs changed the choice in about 21% of middle-game
moves, but no effect shows either way. The default stays.

## Downloads and releases
**A rehearsal costs nothing and publishes nothing:** `gh workflow run release.yml --ref BRANCH` builds the
four archives, writes `SHA256SUMS` and the software list, and unpacks and runs each archive on other
machines than the one that built it: checksum, self-test, the fixed-work checksum, a player's own list, and
every command of `docs/PLAYERS.md` and the Python example of `docs/PROGRAMMERS.md` as written there. A
release is the same run from `main` with `publish=true` and a tag, and only the owner starts it. It also makes
GitHub's build attestation, which no rehearsal can try, as it goes into a public log; it is made and checked before
the release, so a failure there publishes nothing.

**Why the Linux archives are built on Ubuntu 24.04 with `-march=x86-64`.** `ubuntu-latest` became Ubuntu 26.04, whose
compiler and C library are for processors from 2013 on (x86-64-v3); a static program takes that library
along, so v2.2.3 for Linux stops with an illegal instruction on anything older (Ivy Bridge, 2012). The
rehearsal runs the archive as an AMD Opteron of 2003 and an ARM Cortex-A53, emulated. A build for newer
processors was measured and dropped: x86-64-v3 gives 4% more positions a second (81,510 against 78,480 on
one core, best of six), and one more file to choose wrongly.

**What `go`, `sim` and `review` say** is held by `tools/test_output.py`. The margin of the difference between two plays
(`SimCandidate::se_between`) counts the draws they share, so it is smaller than their own margins suggest. A
play that looks weaker early on gets few tries, which left 4 points of win% of doubt about a move
someone had really played: `go SECS include MOVE` and `review` therefore try that move and the best one alone,
equally often (`App::duel`). The search for a move to play is untouched, as is the browser version's review.
With 2 to 7 tiles in the bag, where the choice is among all legal plays, they go by the search that chooses the engine's move, and so do the page's hints and
reviews and SIU's `go sim movetime` (`ui hint`, `App::review_position`, `App::duel`). A move asked about is a player's question, so the solver answers it in less
time than it needs to choose a move to play: with 2 or 3 tiles always, with 4 from half a second of one thread's time (`LateSolver::FOUR_NAMED`); that and the
win% shown (`SimCandidate::chance`) were fitted to seed 2100. Play-outs with quick moves think too much of emptying the bag; win% is their share of wins, half of it with the
final spread blurred, plus what they miss of the move (`Simulator::unseen_worth`) less what they miss of a usual one (`usual_worth`).

Measured on other positions, seed 5300, 624 turns of 403 games, CSW24, with the judge of section 26 ([run](https://github.com/TilefishDev/TileFish/actions/runs/51787098146) of the final code; "before" is from
[this one](https://github.com/TilefishDev/TileFish/actions/runs/51733119440), which had found the same before the last change; 608 of the positions are the same in both; the
[first look](https://github.com/TilefishDev/TileFish/actions/runs/51710891938) at 648 turns of seed 2100 had found the same before the change; 95% intervals by games):

| | before | now |
|---|---|---|
| A hint names another move than the engine in the same time, 0.75 s and 4 threads (the engine asked twice: 7.7%) | 32.4% (28.5 to 35.9) | 7.5% (5.4 to 9.7) |
| the same, 1 s and 4 threads (by the judge the hint's move loses 0.0 (-0.0 to 0.1) points of win% more) | 38.8% (35.0 to 42.9) | 16.2% (13.7 to 19.1) |
| the same, 4 s and 4 threads | 37.8% (33.9 to 41.5) | 9.8% (7.6 to 12.2) |
| the same, 1.5 s and one thread (asked twice, seed 2100: 20%) | 37.3% (33.3 to 41.5) | 22.0% (18.8 to 24.8) |
| A review (0.5 s, 4 threads) says of the engine's 4 s move that it costs 3% or more | 9.5% (7.1 to 11.8) | 1.3% (0.5 to 2.2) |
| ... 6% or more | 4.0% (2.6 to 5.7) | 0.3% (0.0 to 0.8) |
| A review of the play of highest static equity: 3% or more said, less than 1% by the judge | 5.1% (3.4 to 6.9) | 3.7% (2.3 to 5.3) |
| ... less than 1% said, 3% or more by the judge | 4.2% (2.6 to 5.8) | 1.4% (0.6 to 2.5) |
| ... what it says the play costs is off by (points of win%) | 3.0 (2.5 to 3.5) | 1.7 (1.4 to 1.9) |
| win% of the best move, less the judge's | +3.7 (3.1 to 4.3) | +0.2 (-0.2 to 0.6) |

What is left: the judge finds that the engine's own move costs 3% or more in about 7 of a hundred positions in which a review calls it best, for the review knows no more than the engine does. The cost of
a move that empties the bag is said a little too high (5.5 against 5.0 on average). Reviews still do not guess what the opponent kept, the engine and hints do.

## Defaults
Since 22 December 2026 a search for a move to play that may take up to a second of one thread's
time is shared out by halves (`halve`; section 15: 52.38% at 0.1 s, 51.28% at 0.3 s, 49.99% at 1 s
against the old way, 16,000 games each). Since 23 December 2026 the champion's searches of 3 s and more of one
thread's time are too, four plies deep and played out from 13 tiles in the bag (section 18: 50.76% at 3 s, 50.92% at
10 s). Since 24 December 2026 a search for a move to play with 2 to 7 tiles in the bag
chooses among all legal plays (`wide`; section 26: 50.37% at 0.3 s, 50.28% at 0.1 s); with 2 or 3 tiles and a second or more, and with 4 and
three seconds of thread time, a solver does (`pre`; section 27, both changes together: 50.58% (50.42 to 50.73) at 1 s, 50.78% (50.56 to 51.00) at 3 s). Since 25 December 2026
the champion's searches of 1 s to 3 s of thread time play out to the end from 20 tiles in the bag (`out_from`; section 25: 50.17% (50.06 to 50.28) at 1 s, in games from 20 tiles in the bag). With 2 to 7 tiles in the bag hints and reviews use `wide` and `pre` as well
(`EngineConfig::asked`). With 8 tiles or more, one or none hints are unchanged since v2.2.1 (fixed-work checksum `349.2837`); a review finds the best play as a hint does,
but `App::duel`, which then compares it with the play that was made, follows `deep_from` and `out_from` like the champion's search of that time. The live app (GitHub Pages) plays the default. Options added and tested, all off by default:
`keep` (opponent-rack prior, no effect), `egk` (endgame look-ahead in late play-outs: +1.7
points a game against Macondo, proven, but no extra wins, so not promoted), `deep` (below).

## Registered runs and how they ended
All on `experiment.yml`; `report.yml` recorded each one under "Results recorded automatically"
at the end of `experiments/README.md`, and sections 9, 10, 12 and 14 now carry the prose.

| Run | What | Outcome |
|---|---|---|
| [37208427774](https://github.com/TilefishDev/TileFish/actions/runs/37208427774) `tournament-60s-4t` | default (`iters=100000000`) vs Macondo `simming 5`, 60 s, 4 threads, 416 pairs, seed 9300 | 416 of 416 pairs (job 36 re-run): 48.62% (45.79% to 51.44%), +3.2: **level within the interval** (section 9) |
| [37209468373](https://github.com/TilefishDev/TileFish/actions/runs/37209468373) `deep-screen-frozen` | `deep=3,deepplies=4,deepfrac=0.5` vs frozen `v2.2.1`, 20 s, 200 pairs | 51.38%, +5.3: leg met |
| [37209469683](https://github.com/TilefishDev/TileFish/actions/runs/37209469683) `deep-screen-macondo` | the same vs Macondo, `fresh-9200` deals | 50.12% < 52.25%: **section 10's screen fails** |
| [37219855057](https://github.com/TilefishDev/TileFish/actions/runs/37219855057) `infer-screen-frozen` | inference with the game's history vs frozen `v2.2.1`, 20 s, 200 pairs | 49.12%: leg not met |
| [37219857657](https://github.com/TilefishDev/TileFish/actions/runs/37219857657) `infer-screen-macondo` | the same vs Macondo, `fresh-9200` deals | 49.88% < 52.25%: **section 12's screen fails** |
| [38309759460](https://github.com/TilefishDev/TileFish/actions/runs/38309759460) `playout-screen-frozen` | `deep=3,deepplies=40,deepfrac=0.25` vs frozen `v2.2.1`, 20 s, 200 pairs, seed 9600 (12 October) | 47.88%, −1.8: leg not met |
| [38309764633](https://github.com/TilefishDev/TileFish/actions/runs/38309764633) `playout-screen-macondo` | the same vs Macondo, `fresh-9200` deals | 54.12% ≥ 52.25%: leg met; **section 14's screen fails** |

## Where to go on, if somebody wants to
Nothing is planned. What is known about what the engine still loses (points of winning chance a game and player at 1 s): 0.58 with 2 to 7 tiles in the
bag, somewhere between 0.1 and 0.5 with 8 to 20, 0.15 with one, nothing in the endgame. The branches keep what was begun:

- `inner-search`: with 5 to 7 tiles the last few candidates compared by play-outs with a search inside. Not reviewed, not measured.
- Searches of 3 s and more that play out to the end from 20 tiles in the bag (`halve=1,playout=20`) gained 0.09 (0.02 to 0.17) in a study of 1,016
  positions; a match would need about a million games to show so little.
- `nn-*`: a neural evaluator (`docs/NEURAL.md`). It works and has not gained anything in the search so far.

Rules that stay: never relax a rule after seeing data, and never claim more than the registered matches show.
