# Principles
Checked: 2026-12-25

## Product principles
- Tilefish finds strong plays in crossword games for club and tournament players, and says how sure it is: in the program what a simulation estimates has its margin, on the page win chances are called estimates and plays within 1% of the best are marked, what the solver with 2 to 4 tiles in the bag says is called an estimate without one, and "exact" is said only of what is proven.
- It is free and runs on the player's own device: no account, no server, no tracker. The page works without a network once it has been opened, with the word lists it has loaded by then.
- It claims only what a registered match has shown, and says against which version, at what time a move and with which word list.
- It never brings or fetches a word list it has no right to. Collins and NWL are the player's own copy.
- It does not help anybody to cheat in a game: in Play under tournament rules the page gives no hints and does not show whether a word is in the list.

## Design principles
- One file of standard C++ holds the whole engine, so that anybody can build it with one command: `tilefish.cpp`.
- A faster way has to give the same as the slow way, and the slow way stays in the program to be compared with: `tilefish.cpp`, `cmd_selftest`.
- The default search changes only after a match whose rule, seed and size were written down before its first game: `experiments/README.md`.
- Everything that comes from outside (game records, positions, word lists, commands) is checked where it enters: `tools/test_robust.py`, `tools/fuzz/run.sh`.
- The page asks nobody but its own site for anything: the browser is told to enforce that for the page itself (`web/index.html`), and its workers take only files of the site (`web/worker.js`).

## Threat model
Worth protecting: that a move, a number or a claim of strength is right, that the word list is the one named, and that a download is ours.
Nobody gains much by attacking Tilefish; most rows are ways to be wrong without anybody noticing. Strangers do write the game records
and links that a player opens. Left out on purpose: a player who changes the program on the own machine, and cheating with it elsewhere.

| What could go wrong | What stops it | Proof |
| :-- | :-- | :-- |
| It plays a move that is not legal, or counts it wrongly | The generator is compared with trying every square on random racks; a nightly job plays long games and checks each move by the referee's own rules | `tilefish.cpp::2. Positions from self-play: cross-checks, move generation, scoring`, `tools/longrun.py::import referee`, `.github/workflows/nightly.yml::tools/longrun.py` |
| A speed-up quietly changes what is played | The sum of a fixed piece of work has to be the same in the program and in the browser in every pull request that changes code, and the number itself is compared at every release; it covers the simulation with many tiles in the bag | `.github/workflows/web.yml::Native and browser builds agree on fixed work`, `.github/workflows/release.yml::checksum 349.2837` |
| "exact" is said of what is not solved | Small endgames are compared with plain minimax; the solver with 2 to 4 tiles in the bag must not say it | `tilefish.cpp::3. Endgames vs brute-force minimax`, `tools/test_output.py::test_two_tiles_in_the_bag` |
| With 2 to 7 tiles in the bag the best play is not looked at, or the solver judges it wrongly | All legal plays begin, as far as the time allows; with 2 tiles in the bag the solver's verdict on a few plays is compared with a plain calculation of every draw | `tilefish.cpp::7h. With 2 to 7 tiles in the bag the choice is among all legal moves`, `tilefish.cpp::7i. With 2 or 3 tiles in the bag and a second for the move` |
| A play looks better than another only by luck of the draws | The margin of the difference is compared with how far 3,000 repeats with random numbers of known size really scatter | `tilefish.cpp::7a. The margin of error between two plays`, `tools/test_output.py::test_plays_never_searched_have_no_numbers` |
| A hint or a review calls the engine's own best play a mistake, with 2 to 7 tiles in the bag | Nothing yet: hints and reviews still choose among the 30 plays of highest static equity there, the engine for its own move among all | OPEN: let them use the same choice as the search for a move |
| A word list comes with the program cut short, or a packed one (`.kwg`) is damaged | The number of words of each of the three lists is checked, and a packed list with a changed letter gives no plays that are not words | `.github/workflows/selftest.yml::188980 words`, `.github/workflows/selftest.yml::68135 words`, `.github/workflows/selftest.yml::168551 words`, `tools/test_robust.py::test_kwg_with_a_changed_letter_gives_no_plays_that_are_not_words` |
| One letter is wrong in one of the three text lists that come with the program | Nothing yet: the number of words stays right | OPEN: compare each list with a fixed checksum in `.github/workflows/selftest.yml` |
| A player's own Collins or NWL file is an older edition or not complete | The program only says how many words it has read | OPEN: say how many the edition ought to have, and warn if they differ |
| A strength match is run with another word list than the one named | The lists for matches are compared with fixed checksums | `tools/research-lexicon.sh::expected` |
| A match is won by luck | Rule, seed and size are fixed before the first game; both games of a deal count as one; the interval comes from the pairs | `experiments/README.md::registered`, `tools/test_screen.py::test_pair_values_count_draws_half_and_need_both_games` |
| One side of a match has the better tiles, the first move, more time or a look at the other rack | Each deal is played twice with sides changed on one machine; the referee keeps time and gives each engine only what a player sees | `tools/test_positions.py::test_play_pair_handover_history_and_summary`, `tools/test_positions.py::test_game_reproduces_position_and_hides_opponent` |
| A rival plays below its strength because of our adapter | Its version is pinned and its settings are chosen by a study before the match | OPEN: measure Macondo with its reading of the opponent's rack and with full endgame depths before the next match |
| Somebody offers a changed download | Checksums and GitHub's signed statement of where the file was built, checked at every release as a user would | `.github/workflows/release.yml::gh attestation verify`, `docs/PLAYERS.md::SHA256SUMS` |
| A game record, a position or a word list made to do harm breaks out of the program, or runs as part of the page | A nightly job fuzzes every reader with the memory checkers on, and what was found stays as a test at every change of code; the page is given records and links with scripts in them | `tools/fuzz/run.sh`, `.github/workflows/nightly.yml::tools/fuzz/run.sh`, `tools/test_robust.py::test_fuzz_regressions_read_as_game_records`, `web/ui-test.js::untrustedInput` |
| The nightly job does not run, and nobody notices | Nothing yet: it is on main since 24 December 2026, and its timer did not start it on the first night (25 December, looked at two hours after the time); started by hand it runs | OPEN: see it started by its timer, and be told when it was not |
| The browser version uses up its memory in the middle of a game | The threads share what two may remember; the ends of three games with eight threads have to stay below 700 MB of the 1 GB there is | `web/memory.js::MOST = 700`, `.github/workflows/web.yml::node web/memory.js 3` |
| The page no longer opens without a network | It keeps a copy of each of its files (`web/coi-sw.js`), but no test opens it that way | OPEN: open it in `web/ui-test.js` with the network switched off |
| The page sends a player's games somewhere | The browser lets the page connect to nothing but its own site; that rule does not bind the page's workers, so a test watches every address asked for while a player's own list is loaded and a game begins | `web/index.html::connect-src 'self'`, `web/ui-test.js::nothing is fetched from another site` |
| A key or a password gets into the public repository | The whole history is searched at every pull request and on main | `.github/workflows/secret-scan.yml::Scan the whole history` |
| A change of the program is taken for a change of texts and gets no checks | Only `.md` files and the logs of experiments (`.jsonl`, `.jsonl.gz`) count as texts, a renamed file counts under both names, a pull request onto another branch than main is always checked, and so is main itself (of several quick pushes the page's checks may leave out one in the middle, never the last) | `.github/workflows/selftest.yml::--no-renames`, `.github/workflows/web.yml::--no-renames` |
