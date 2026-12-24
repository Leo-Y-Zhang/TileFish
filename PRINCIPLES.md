# Principles
Checked: 2026-12-25

## Product principles
- Tilefish finds strong plays in crossword games for club and tournament players, and says how sure it is: every estimate has its margin, and "exact" is said only of what is proven.
- It is free and runs on the player's own device: no account, no server, no tracker. The page works without a network once it has been opened.
- It claims only what a registered match has shown, and says against which version, at what time a move and with which word list.
- It never brings or fetches a word list it has no right to. Collins and NWL are the player's own copy.
- It does not help anybody to cheat in a game: the page looks up no words while a game is on.

## Design principles
- One file of standard C++ holds the whole engine, so that anybody can build it with one command: `tilefish.cpp`.
- A faster way has to give the same as the slow way, and the slow way stays in the program to be compared with: `tilefish.cpp`, `cmd_selftest`.
- The default search changes only after a match whose rule, seed and size were written down before its first game: `experiments/README.md`.
- Everything that comes from outside (game records, positions, word lists, commands) is checked where it enters: `tools/test_robust.py`, `tools/fuzz/run.sh`.
- The page asks nobody but its own site for anything, and the browser is told to enforce that: `web/index.html`.

## Threat model
Worth protecting: that a move, a number or a claim of strength is right, that the word list is the one named, and that a download is ours.
Nobody gains much by attacking Tilefish; most rows are ways to be wrong without anybody noticing. Strangers do write the game records
and links that a player opens. Left out on purpose: a player who changes the program on the own machine, and cheating with it elsewhere.

| What could go wrong | What stops it | Proof |
| :-- | :-- | :-- |
| It plays a move that is not legal, or counts it wrongly | The generator is compared with trying every square on random racks; long games every night are checked by the referee's own rules | `tilefish.cpp::2. Positions from self-play: cross-checks, move generation, scoring`, `tools/longrun.py`, `.github/workflows/nightly.yml` |
| A speed-up quietly changes what is played | The sum of a fixed piece of work has to stay the same, in the program and in the browser | `.github/workflows/web.yml::Native and browser builds agree on fixed work` |
| "exact" is said of an endgame that is not solved | Small endgames are compared with plain minimax | `tilefish.cpp::3. Endgames vs brute-force minimax` |
| A play looks better than another only by luck of the draws | The margin of the difference is compared with what repeated searches show | `tilefish.cpp::7a. The margin of error between two plays`, `tools/test_output.py::test_plays_never_searched_have_no_numbers` |
| A hint or a review calls the engine's own best play a mistake, with 2 to 7 tiles in the bag | Nothing yet: hints and reviews choose among the 30 plays of highest static equity there | OPEN: let them use the same choice as the search for a move |
| A word list comes with the program damaged or cut short | The number of its words is checked for the bundled British list, and a list with a changed letter gives no plays that are not words | `.github/workflows/selftest.yml::188980 words`, `tools/test_robust.py::test_kwg_with_a_changed_letter_gives_no_plays_that_are_not_words` |
| A player's own Collins or NWL file is an older edition or not complete | The program only says how many words it has read | OPEN: say how many the edition ought to have, and warn if they differ |
| A strength match is run with another word list than the one named | The lists for matches are compared with fixed checksums | `tools/research-lexicon.sh::expected` |
| A match is won by luck | Rule, seed and size are fixed before the first game; both games of a deal count as one; the interval comes from the pairs | `experiments/README.md::registered`, `tools/test_screen.py::test_pair_values_count_draws_half_and_need_both_games` |
| One side of a match has the better tiles, the first move, more time or a look at the other rack | Each deal is played twice with sides changed on one machine; the referee keeps time and gives each engine only what a player sees | `tools/test_positions.py::test_play_pair_handover_history_and_summary`, `tools/test_positions.py::test_game_reproduces_position_and_hides_opponent` |
| A rival plays below its strength because of our adapter | Its version is pinned and its settings are chosen by a study before the match | OPEN: measure Macondo with its reading of the opponent's rack and with full endgame depths before the next match |
| Somebody offers a changed download | Checksums and GitHub's signed statement of where the file was built, checked at every release as a user would | `.github/workflows/release.yml::gh attestation verify`, `docs/PLAYERS.md::SHA256SUMS` |
| A game record, a position or a word list made to do harm breaks out of the program | Every reader is fuzzed each night with the memory checkers on; what was found stays as a test | `tools/test_robust.py::test_fuzz_regressions_read_as_game_records`, `tools/fuzz/run.sh` |
| The page sends a player's games somewhere | The browser may connect to nothing but the page's own site | `web/index.html::connect-src 'self'` |
| A key or a password gets into the public repository | The whole history is searched at every pull request | `.github/workflows/secret-scan.yml` |
