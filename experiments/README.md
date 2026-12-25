# Experiments

Every engine change is screened against the frozen Tilefish 2.1 (tag `v2.1`) before it is
kept. Failed experiments stay here with the successful ones. Each entry gives the
hypothesis, the setup, the result and the decision. The raw logs sit next to this file:
one JSON line per game, after a header line per job that names both builds. Recompute any
number with `python3 tools/analyze.py FILE.jsonl --bootstrap 10000`.

Matches run with `.github/workflows/experiment.yml` on GitHub's 4-vCPU runners. Both
engines of a job share one machine, so each deal pair is matched. Development screens use
deal seeds 1000–8999. Seeds from 9000 up are kept for confirmation matches, so no
confirmation deal is ever used for tuning.

## 1. Deeper simulation (3 or 4 plies instead of 2), 3 October 2026

**Hypothesis.** Tilefish's lead shrinks as thinking time grows: about 57% at 1–10 s a move
against MAGPIE, and 54–55% at 20 s. Macondo (BestBot's settings) simulates 5 plies, while
Tilefish simulates 2. Deeper rollouts cost samples but see further, so they may pay off as
the budget grows.

**The setting acts.** On three midgame positions searched for 2 s each, the top candidate
received 22,322 rollouts at 2 plies, 10,502 at 3 plies and 5,992 at 4 plies (browser
build, one thread).

**Setup.** Engine A is `main` at `5555811` with `champion:plies=N`. Engine B is `v2.1` at
`704e9cb` with `champion` (2 plies). Both used ENABLE with the trained leaves, one thread
each, and 10 jobs of 20 deal pairs. Seed 1001 was used at 5 s a move and seed 1002 at 20 s.

| Candidate | Budget | Pairs | A: W–D–L | Score | Elo (Bonferroni-corrected interval: 97.5% for the two 5 s screens, 98.3% over all three) | Spread a game |
|---|---|---|---|---|---|---|
| 3 plies | 5 s | 200 | 201–2–197 | 50.50% | +3 (−31 to +38) | +2.8 (−5.3 to +10.8) |
| 4 plies | 5 s | 200 | 202–2–196 | 50.75% | +5 (−29 to +39) | +1.7 (−6.7 to +10.1) |
| 4 plies | 20 s | 200 | 188–0–212 | 47.00% | −21 (−54 to +12) | −7.5 (−14.3 to −0.8 uncorrected) |

Both engines used 4.45 s of the 5 s a move, and 17.7 s of the 20 s. There were no illegal moves, crashes or slow
moves. Games averaged 24.7 turns, and the SD of pair scores was 0.311. Raw logs:
`plies3-vs-v2.1-5s.jsonl`, `plies4-vs-v2.1-5s.jsonl`, `plies4-vs-v2.1-20s.jsonl`.

**Decision: rejected.** At 5 s a move, deeper rollouts make no measurable difference.
At 20 s, where the hypothesis predicted they would help most, 4 plies scored *lower*: 47%
and 7.5 points a game behind. The spread loss is outside chance before the correction for
three screens, and the win-rate loss is not. Fewer samples at more depth is a bad trade for
Tilefish's rollout policy, so depth does not explain why its lead over other engines shrinks
with time. The default stays at 2 plies. Next in line: the static prior's weight (`tau`) and
the number of candidates (`cands`) at 20 s, then fresh, versioned matches against MAGPIE
and Macondo on CSW24.

**Limits.** These matches used ENABLE, not CSW24, because the referee needed a plain word
list. `savewords` now exports one from any `.kwg`, and `experiment.yml -f lexicon=CSW24` uses
it. The opponent is Tilefish's own baseline, not
MAGPIE or Macondo, and each engine had one thread.

## How long a confirmation match must be

The 5 s screens give a pair-score SD of 0.311. With two-sided α = 0.05 and power 0.8, a
true edge of +30 Elo needs **409 deal pairs**, and +20 Elo needs **916**
(`tools/analyze.py LOG --plan 20 30`). A screened candidate's result must also be corrected
for the number of candidates tried (`--candidates K`).

At 5 s a move a game took 1.9 minutes. At 60 s a move with 4 threads per engine, a game
takes about 25 minutes and fills one 4-vCPU runner, so a 6-hour job holds 6 pairs. 409
pairs would then take 69 jobs, about 345 runner-hours, or roughly 18 hours with 20 jobs
running at once. Only a candidate that passed a screen should get that match:

```sh
gh workflow run experiment.yml -f name=confirm-60s -f a_ref=CANDIDATE -f a_spec=champion \
  -f b_ref=v2.1 -f b_spec=champion -f movetime=60000 -f threads=4 -f shards=69 -f pairs=6 -f seed=9001
```

It can be resumed: each job owns its own range of deal pairs, so "Re-run failed jobs"
replays only the missing ones, with the same deals.

Several matches are started as one list, so that no machine stands idle between them:

```sh
gh workflow run experiment.yml --ref BRANCH -f queue=experiments/queue/NAME.json
```

The file, committed on that branch, is an array of objects with the workflow's inputs as keys. What an
entry leaves out is the workflow's default, but `name`, `seed` and `a_ref` are needed:

```json
[{"name": "wide-1s", "seed": 9890, "a_ref": "COMMIT", "b_ref": "v2.1", "movetime": 1000, "shards": 40, "pairs": 500},
 {"name": "wide-3s", "seed": 9891, "a_ref": "COMMIT", "b_ref": "v2.1", "movetime": 3000, "shards": 40, "pairs": 250}]
```

- The matches are worked off in the file's order, 18 jobs at a time (`-f parallel=N` for another number).
  GitHub allows 256 jobs in one run, the parts and one summary for each match together.
- `tools/match_queue.py` checks the list before any game. An unknown key, a missing seed, a name or seed used
  twice or a commit that does not exist stops the run with a message. Write commits or tags: of the branches only
  the one the run is started on is known there.
- What only the engine knows, such as a misspelt option in `a_spec`, stops that match when its engines start.
- Each match has its own summary and its own pooled log, an artifact with the match's name, as soon as its last part has ended.
- If a part fails, the others are played all the same. Its match has no pooled log and its summary fails until
  "Re-run failed jobs", once the whole run has ended, has played that part. Nor are parts pooled that differ in
  commit, setting, seed, time or word list, or that do not hold both games of each of their pairs once.
- A setting that an engine does not know stops the match before its first game. A wrong value behind a right word
  (`champion:plies=abc`) does not: look at the settings once more before a list is committed.
- A list names the commits and settings of its matches, so once it is committed they are registered. The rule
  that decides still belongs in this file, and so do the results: `report.yml` does not record lists.

## 2. Weight of the static prior, and candidate selection (registered 3 October 2026, before any game)

**How the ranking works (read from the code, §11 `rank`).** Each candidate's simulated
results are compared, rollout by rollout, with the most-sampled candidate's. The mean
paired difference is then combined with a prior centred on the static-equity difference,
whose variance is 2(scale × tau)². The combination is the normal-normal posterior mean,
(m/se² + prior/var) / (1/se² + 1/var). Because se² shrinks as 1/n, the prior's weight
falls as the rollouts accumulate, so it cannot dominate a long search. The static value is
used once, as the prior; the rollouts end in static evaluations of the *resulting*
positions, which is a different quantity, so nothing is counted twice. What is open is
whether tau = 4 (static equity "right to within about 4 points") is the right strength,
and whether 30 candidates pruned at z = 2.4 spend the time well.

**Hypotheses** (each a single change to `champion`, all existing options):

| Candidate | Change | Hypothesis |
|---|---|---|
| `tau=2` | stronger prior | at 5 s, rollouts are still noisy, so trusting the static ranking more helps |
| `tau=8` | weaker prior | the static evaluation misjudges more than 4 points, so the rollouts should count sooner |
| `tau=16` | much weaker prior | as above, more so |
| `cands=15` | half the candidates | moves ranked 16 to 30 by static equity rarely win, and their samples are better spent on the top 15 |
| `z=1.8` | prune sooner | clearly worse moves currently use too much time |
| `z=3.2` | prune later | moves that start badly are dropped before they can recover |

**Protocol.** CSW24 (kwg and klv2 from MAGPIE-DATA at the pinned commit, SHA-256
checked by `get-lexicon.sh`; win model `CSW24.win` from this repository). 5 s a move, one
thread each, engine B is frozen `v2.1` with `champion`. 200 deal pairs per candidate,
10 jobs of 20, seed 1003 for every candidate (the same deals). Selection: the candidate
with the highest score, if its Bonferroni-corrected interval (6 candidates, 99.2%)
excludes 50% on the positive side, or failing that the highest score above 51.5%,
which goes forward only as a lead. **Confirmation of the selected candidate:** fresh
seed 2001, 300 deal pairs at 5 s and 100 pairs at 20 s, both against v2.1. It is
promoted to the default only if the 5 s confirmation's 95% interval lies above 50%
and the 20 s result's point estimate is not below 50%.

**Results** (run 3 October 2026 on `main` at `5555811`, the same search as 2.2; engine B is
`v2.1`; CSW24, 5 s a move, one thread each, 200 deal pairs, seed 1003; intervals are
99.2%, Bonferroni over the six candidates):

| Candidate | A: W–D–L | Score | Elo (99.2%) | Spread a game (99.2%) |
|---|---|---|---|---|
| `tau=2` | 190–2–208 | 47.75% | −16 (−46 to +14) | −4.6 (−12.1 to +2.9) |
| `tau=8` | 202–5–193 | 51.12% | +8 (−22 to +38) | +0.5 (−6.8 to +7.8) |
| `tau=16` | 203–1–196 | 50.88% | +6 (−21 to +33) | −1.0 (−7.9 to +5.9) |
| `cands=15` | 193–0–207 | 48.25% | −12 (−41 to +16) | +2.1 (−5.1 to +9.4) |
| `z=1.8` | 200–1–199 | 50.12% | +1 (−29 to +30) | +1.0 (−6.4 to +8.4) |
| `z=3.2` | 205–2–193 | 51.50% | +10 (−14 to +35) | +1.3 (−5.0 to +7.7) |

Each engine used about 4.5 s of the 5 s a move, with no illegal moves, crashes or slow
moves. Raw logs: `csw-*-vs-v2.1-5s.jsonl`.

**Decision: nothing promoted; the defaults stay.** No interval excludes 50%. The
registered rule sends forward the best candidate scoring *above* 51.5%. The best,
`z=3.2`, scored exactly 51.50%, so under the rule as written none goes to confirmation.
The rule is not relaxed after the fact. The pattern fits small or zero effects:
stronger trust in the static prior (`tau=2`) and fewer candidates (`cands=15`) lean
negative, while weaker trust (`tau=8`, `16`) and later pruning (`z=3.2`) lean positive by
less than 10 Elo. Detecting 10 Elo needs roughly 3,700 deal pairs at this variance, so the
screens rule out large effects (beyond about ±35 Elo) and nothing more. If they are
revisited, the natural single candidate is `tau=8,z=3.2`, registered as a new
hypothesis and run on fresh seeds.
## 3. Fresh, versioned baselines against current MAGPIE and Macondo (registered 3 October 2026, before any game)

The published matches against MAGPIE and Macondo did not record which versions were
played. These matches measure Tilefish 2.2 (`main`, the same search as 2.1) against
**pinned current builds**, made by `experiment.yml` itself:

- MAGPIE `375ad953e20d` (2026-10-01), built with `make magpie BUILD=no_pgo_release`, its own
  data (`download_data.sh`, DATA_VERSION 20260925), a CSW24 word map made with its
  `convert text2wordmap`, and its full PlayChooser (`full`: simulation, pre-endgame,
  endgame).
- Macondo `14c080b57608` (2026-09-22), BestBot's bot type at 5 plies (`simming 5`), and
  separately its inference bot (`infer 5`).

Protocol: CSW24, one thread each on the same 4-vCPU runner, 5 s a move, 200 deal pairs
(10 jobs of 20), fresh seed 3001 for all three. This is a measurement, not a test of a
change. It is reported with 95% intervals and Bonferroni over the three opponents
(98.3%). Tilefish's leave values are the CSW24 `.klv2` from `get-lexicon`, MAGPIE uses
its own data, and Macondo uses its own strategy files with the same `.klv2`.

**Added before any 20 s game (same day):** the same measurement at **20 s a move**
against MAGPIE (`full`) and Macondo with BestBot's settings (`simming 5`): 200 deal
pairs each, one thread, CSW24, fresh seed 3002. These are the conditions of the
published 55.0% against BestBot's settings, now with recorded versions.

**Results at 5 s a move** (CSW24, one thread each, 200 deal pairs, seed 3001; Tilefish
2.2 is engine A; intervals are 98.3%, Bonferroni over the three opponents):

| Opponent (pinned build) | A: W–D–L | Score | Elo (98.3%) | Spread a game (98.3%) |
|---|---|---|---|---|
| MAGPIE `375ad953e20d`, `full` | 223–0–177 | 55.75% | +40 (+4 to +78) | +15.5 (+4.3 to +26.7) |
| Macondo `14c080b57608`, `simming 5` (BestBot's settings) | 239–2–159 | 60.00% | +70 (+31 to +112) | +42.3 (+30.2 to +54.5) |
| Macondo `14c080b57608`, `infer 5` | 251–1–148 | 62.88% | +92 (+53 to +132) | +48.9 (+37.1 to +60.7) |

There were no illegal moves, crashes or forfeits. The engines used about 4.5 s a move on
average; Macondo's longest move took 7.5 s of a 5 s budget. Raw logs:
`base-v2.2-vs-*-5s.jsonl`, each opening with the builds' provenance.

**What this shows.** At 5 s a move on one core, Tilefish 2.2 is ahead of all three pinned
opponents, and every interval excludes zero. **What it does not show:** anything about
longer thinking. Macondo simulates 5 plies deep, so in 5 s it gets few samples per
candidate, and in production BestBot thinks for up to three minutes on three or four
cores. The 20 s matches below are the closer test.

**Results at 20 s a move** (CSW24, one thread each, 200 deal pairs, seed 3002; 98.3%
intervals as above):

| Opponent (pinned build) | A: W–D–L | Score | Elo (98.3%) | Spread a game (98.3%) |
|---|---|---|---|---|
| MAGPIE `375ad953e20d`, `full` | 237–3–160 | 59.62% | +68 (+29 to +108) | +20.9 (+9.8 to +32.0) |
| Macondo `14c080b57608`, `simming 5` (BestBot's settings) | 198–3–199 | 49.88% | −1 (−39 to +38) | +15.4 (+3.8 to +27.0) |

The engines used about 17–18 s of the 20 s a move, with no illegal moves, crashes or
forfeits. Raw logs: `base-v2.2-vs-*-20s.jsonl`.

**What the four matches show together.** Against current MAGPIE, Tilefish 2.2 is ahead at
both 5 s and 20 s a move on one core, and its lead does not shrink with time (55.75% →
59.62%). Against current Macondo with BestBot's settings, it is clearly ahead at 5 s
(60.00%) but **level on wins at 20 s** (49.88%, interval −39 to +38 Elo), while still
winning more points a game. **The earlier 55.0% against BestBot's settings at 20 s does
not reproduce against today's pinned Macondo.** No claim that Tilefish is the strongest
engine follows from this. At tournament-length budgets, with four cores (BestBot's
production setting), the comparison is open, and the deciding match would be the
60–180 s, four-core profile planned above.

## 4. Why level on wins but ahead on points against Macondo at 20 s? (registered 4 October 2026, before any game)

**What the existing logs can and cannot show.** The logs of section 3 record each game's
final score, time and errors, **but not its moves**, so no position from those games can
be reconstructed. What they do show (`python3 tools/margins.py
experiments/base-v2.2-vs-macondo-simming-20s.jsonl`):

| 20 s against Macondo `simming 5` (400 games) | Value |
|---|---|
| Tilefish's wins: count, mean margin, median | 198, +103.4, +84.0 |
| Tilefish's losses: count, mean margin, median | 199, −72.0, −59.0 |
| Games decided by 25 points or less: share, Tilefish's score in them | 19.2%, 39.6% |
| Games decided by 50 points or less: share, Tilefish's score in them (95% bootstrap interval) | 35.2%, 43.6% (36.1% to 51.6%) |
| Games decided by more than 100: share, Tilefish's score in them | 33.8%, 62.2% |

The positive average spread comes from larger wins, not more of them: Tilefish's wins are
bigger than its losses, and it loses more of the close games. Against MAGPIE at 20 s the
same table gives 58.3% in games decided by 25 or less; against Macondo at 5 s, 52.0%.
This locates the question (close games, so probably the late game, where margins are
decided) without answering it. A win-probability error is one explanation, not the only
one: weaker pre-endgame or endgame play, or worse decisions in tight positions, would look
the same.

**Configuration facts checked in the code before running** (Macondo `14c080b57608`):
- Each move, both engines get only a CGP, so neither has the game's history. Macondo's
  inference needs it (`rangefinder/inference.go`, `PrepareFinder` returns `ErrNoEvents`
  for a game without events), and so does Tilefish's (`Position::has_opp_last`). **So
  `infer 5` has played as `simming 5` in every match so far, and Tilefish has never
  inferred either.** The 62.88% against `infer 5` measured the same opponent as the
  60.00% against `simming 5`.
- Macondo's phases (`ai/bot/elite.go`): endgame with the bag empty; pre-endgame solver
  with 1 tile in the bag; with 2 to 7 in the bag, a simulation to the end of the game
  over its top 100 moves; otherwise 5 plies over its top 100 moves, stopping early at 99%
  confidence. Tilefish: endgame; pre-endgame with 1 in the bag; with 2 to 7, simulation
  played out to the end over its top 30 moves; otherwise 2 plies over its top 30.

**New instrumentation** (this branch): the referee now stores each game's full record:
the position each mover saw (CGP, opponent's rack hidden while the bag has tiles), the
move, score, time, CPU seconds used by the engine's processes, engine start-up time, and
an `info` line from each engine. Tilefish's info gives, per move: phase, legal moves
generated, candidates kept, iterations, positions, candidates pruned, the iterations
each candidate received, the top six with static rank, simulated win rate and equity,
posterior, simulated difference and **the share of the posterior precision that comes
from the static prior**, snapshots of the leading move at 1/64 … 1/2 of the search, and
the time spent generating, inferring and simulating. Macondo's info gives set-up and
search time, whether inference ran, and Macondo's own summary of its search. None of
this changes what either engine plays.

**Runs (measurements, not tests of a change).** CSW24, one thread each, Tilefish `main`
search (= 2.2) against Macondo `14c080b57608` `simming 5`:

| Run | Budget | Pairs | Seed | Purpose |
|---|---|---|---|---|
| `audit-20s` | 20 s | 200 (10 × 20) | 3002 | the section 3 match replayed with records: a replication of 49.88%, and the games to audit |
| `profile-5s` | 5 s | 40 (2 × 20) | 3101 | where computation goes at 5 s |
| `profile-60s` | 60 s | 16 (4 × 4) | 3102 | pilot: where computation goes at 60 s |

**Added before any of its games (4 October 2026): an inference-mode pilot.** The referee
can now send an engine the game so far as the mover knows it (`--b-history`: a GCG with
the mover's own racks and only the tiles the opponent played; placeholder tiles from the
mover's unseen pool for the opponent's exchanges and passes). The Macondo wrapper rebuilds
the game from it with Macondo's own `gcgio` and `NewFromHistory`, as Macondo's bot worker
(`bot/bot.go`) does, checks the board, scores and rack against the CGP, and falls back to
the CGP if they differ. In a local test (2 pairs, 1.5 s) all 50 of Macondo's moves used
the history and inference found up to 57,120 possible racks. Tilefish gets no history
here, so it plays exactly as in the runs above; only Macondo's configuration changes.

| Run | Budget | Pairs | Seed | Macondo |
|---|---|---|---|---|
| `infer-20s` | 20 s | 40 (2 × 20) | 3002 (pairs 0–39, the same deals as `audit-20s`) | `infer 5` with history |
| `infer-60s` | 60 s | 16 (4 × 4) | 3102 (the same deals as `profile-60s`) | `infer 5` with history |

This is a pilot for choosing Macondo's configuration for the final comparison, not a
test: 40 pairs measure a score to about ±9 percentage points. Rule, fixed now: the final
comparison uses `infer 5` with history if, at 20 s, Tilefish's score against it is lower
than against `simming 5` on the same 40 deal pairs (the stronger opponent is the one to
measure against), and `simming 5` otherwise.

**Added before any of its games (4 October 2026): a four-thread pilot at 60 s.** To check
the configuration and measure throughput before planning a long match: Tilefish (`main`
search, `champion`) and Macondo (`simming 5`) with **4 threads each**, 60 s a move, one game
at a time on each 4-vCPU runner (`--parallel 1`, so only the engine on move is computing),
4 jobs × 2 deal pairs, seed 3201, CSW24. Recorded: CPU seconds per move for each engine
(cores actually used), Tilefish's iterations, Macondo's own summary, game length in
minutes, and the runner's CPU topology (virtual CPUs, cores, threads per core). It is not
a test and its score is not reported as a result (8 pairs).

The audit itself (positions, decisions, reanalysis) is described with its results.

### Results of section 4 (4 October 2026)

Logs: `audit-v2.2-vs-macondo-simming-20s.jsonl.gz`, `profile-v2.2-vs-macondo-simming-5s.jsonl.gz`,
`profile-v2.2-vs-macondo-simming-60s.jsonl.gz`, `infer-v2.2-vs-macondo-infer-history-20s.jsonl.gz`,
`infer-v2.2-vs-macondo-infer-history-60s.jsonl.gz` (every game with its full record). Tilefish
is engine A, built at `d18fd01` (the 2.2 search plus telemetry); Macondo `14c080b57608`.
Every number below comes from `tools/analyze.py`, `margins.py`, `audit.py` and
`profile.py` on these files. There were no illegal moves, crashes or forfeits in any run.

**The replay reproduces the original 20 s result.**

| 20 s, `simming 5`, seed 3002, 200 pairs | Section 3 (no records) | Replay with records |
|---|---|---|
| Tilefish's score (95%) | 49.88% | 49.75% (45.1% to 54.4%), W–D–L 198–2–200 |
| Spread a game (95%) | +15.4 | +13.8 (+4.1 to +23.4) |
| Score in games decided by ≤ 50 (95%) | 43.6% (36.1% to 51.6%) | 41.0% (33.9% to 48.6%) |
| Mean margin of Tilefish's wins / losses | +103.4 / −72.0 | +101.0 / −72.4 |

**Where the points are won and lost** (`audit.py`; tiles in the bag before the move;
95% intervals by bootstrap over pairs):

| Points Tilefish gains a game | Opening 61+ | Middle 15–60 | Approach 8–14 | Late 2–7 | Last tile | Endgame | Rack adj. | Total |
|---|---|---|---|---|---|---|---|---|
| 5 s, 40 pairs | +11.9 (+3.9 to +20.4) | +21.2 (+7.0 to +36.1) | +6.7 (−4.3 to +16.9) | −0.1 (−6.9 to +7.5) | +4.2 | −0.2 | +0.7 | +44.5 |
| 20 s, 200 pairs | +2.8 (−1.0 to +6.8) | +2.3 (−4.8 to +9.7) | +6.9 (+2.4 to +11.6) | +1.1 (−2.7 to +4.6) | +0.0 | −0.5 | +1.1 | +13.8 |
| 60 s, 16 pairs | −6.9 | +14.7 | −2.1 | +4.9 | +1.5 | +9.4 | +3.4 | +24.9 |

Between 5 s and 20 s, Tilefish's gain in the opening and middle game falls from +33.1 to
+5.1 points a game; the later phases hardly change. (The 5 s figures come from 40 pairs
on other deals, so the comparison is indicative.)

**Converting the late game** (spread when the bag first holds 7 or fewer, 20 s):

| Lead at that point | Tilefish ahead: games, Tilefish wins | Macondo ahead: games, Macondo wins |
|---|---|---|
| 1–40 | 67, 58.2% | 63, 65.1% |
| 41–100 | 65, **83.1%** | 81, **93.8%** |
| 101+ | 78, 98.7% | 46, 97.8% |

For 41–100 the difference is 10.7 points (1.1 to 20.7; not corrected for the several
cuts examined). **In all 11 games that Tilefish lost from a 41–100 lead, Macondo made a
bingo after the bag reached 7 tiles** (for example `.ANGRELS` +83, `.tECHNIC` +104,
`BUNcHED` +105, `sIR.AMED` +140); in 9 of the 11 it had first made a smaller play in
that phase. Where Tilefish had simulated its last move before the bingo (8 games), its
estimate of its winning chance was 0.22 to 1.00, and 0.82 or more in four of them.

**Tilefish's estimated winning chances** (its chosen move's simulated win rate against
the game's result, 20 s): in the 2-ply phase, estimates between 0.1 and 0.9 are 2.3 points
too high on average (−2.2 to +6.9; 2,982 moves), so they are calibrated. **In the late
phase (2–7 in the bag) they are 14.7 points too high (+7.0 to +22.6; 112 moves).** The
late rollouts play both sides greedily to the end of the game. Greedy play never fishes
or sets up a bingo, so the estimates miss exactly how Macondo came back.

**Where the computation goes** (Tilefish, one thread; `profile.py`):

| | 5 s | 20 s | 60 s (pilot) |
|---|---|---|---|
| Moves profiled (2-ply phase / late playout phase) | 769 / 64 | 3,749 / 325 | 307 / 26 |
| Legal moves generated, median; candidates kept | 689; 30 | 673; 30 | 577; 30 |
| Iterations of the most-simulated candidate, median | 13,871 | 55,166 | 196,542 |
| Candidates pruned by the end, mean | 28.0 of 30 | 28.0 of 30 | 28.0 of 30 |
| Share of iterations to the top two candidates | 87.8% | 96.3% | 98.7% |
| Leader at 1/16 of the search ≠ final choice | 12.9% | 6.4% | 5.2% |
| Leader at 1/4 of the search ≠ final choice | 3.5% | 2.3% | 2.3% |
| Leader at 1/2 of the search ≠ final choice | 3.8% | 1.3% | 1.0% |
| Prior's share of the posterior precision, competitive candidates (posterior within 0.02): median, p90, share > 0.5 | 0.027, 0.148, 1.4% | 0.030, 0.180, 2.0% | 0.038, 0.223, 5.2% |
| Same, late playout phase: median, p90, share > 0.5 | 0.019, 0.227, 8.4% | 0.021, 0.876, 18.3% | 0.023, 0.886, 20.5% |
| Chosen move's static rank #1 (2-ply / late) | 66.7% / 35.9% | 65.2% / 24.6% | 62.5% / 19.2% |
| Chosen move from static ranks 20–29 (2-ply / late) | 0.4% / 9.3% | 0.7% / 14.8% | not computed |
| Wall time a move (simulated moves); CPU / wall | 5.00 s; 1.00 | 20.01 s; 1.00 | 60.03 s; 1.00 |
| Time generating / inferring / simulating | 0.001 / 0 / 5.00 s | 0.001 / 0 / 20.01 s | 0.001 / 0 / 60.03 s |
| Endgames solved exactly | 82.2% | 89.9% | 93.3% |
| Pre-endgames (1 in the bag): candidates evaluated, of them exactly | 16, 0 | 16, 0 | 16, 0 |

What this shows: once its 2-ply search has settled, which by 1/8 of a 20 s move it has in
96% of cases, nearly all further work refines the duel between the final two candidates.
That rarely changes the move. The prior is a small part of the posterior for
competitive candidates in the 2-ply phase. In the late phase it dominates for about one
competitive candidate in five, because those candidates are pruned after about 100–150
playouts. Its asymptotic decay does not make it negligible there.

**The opponent's resources and configuration.**

| Macondo `simming 5`, one thread | 5 s | 20 s | 60 s |
|---|---|---|---|
| Wall time a move; CPU / wall | 4.59 s; 0.99 | 17.32 s; 1.00 | 43.16 s; 1.00 |
| Iterations a move (its own summary), bag 15+: median (p10–p90) | not computed | 193 (117–471) | 1,030 (388–5,248) |
| Moves stopped early by its 99% rule, bag 15+ | not computed | 7% (stopped before 18 s) | 43% (before 55 s) |
| Set-up a move (parsing the position, building the bot) | 0.001 s | 0.001 s | 0.001 s |

Engine start-up (process start to `readyok`) is outside the move clocks: Tilefish 1.3–1.4
s; Macondo answers at once and loads its data during its first move, once per worker
process (one move in 40 games). Both engines used one core each throughout (CPU/wall 0.99–1.00).
The runner's 4 virtual CPUs ran 4 games at once, so each engine's thread shared the
machine with three other games' threads.

**Inference pilot** (Macondo `infer 5` with the game's history; Tilefish unchanged).
Macondo rebuilt the game from history on every move (942 at 20 s, 373 at 60 s). Its
inference produced possible racks on 588 of 830 moves with tiles in the bag at 20 s
(median 1,774 racks) and 236 of 329 at 60 s.

| Same deal pairs | Tilefish vs `simming 5` | Tilefish vs `infer 5` + history | Difference (95%) |
|---|---|---|---|
| 20 s, pairs 0–39 of seed 3002 | 45.62% | 52.50% | +6.9 (−8.8 to +22.5) |
| 60 s, pairs 0–15 of seed 3102 | 53.12% | 50.00% | −3.1 (16 pairs; not computed) |

Under the rule fixed beforehand, Tilefish did not score lower against `infer 5` at 20 s,
so **the final comparison uses `simming 5`**. Inference spends a quarter of each move
(`InferenceTimeSecs` = move time / 4 in the wrapper), which is one reason it may not
help at these budgets; the pilot cannot separate that from noise.

## 5. More candidates near the end of the game (registered 4 October 2026, before any game)

**What the audit found first** (section 4's runs; full tables with the results there).
The replayed 20 s match reproduces the original: 49.75% (45.1% to 54.4%), +13.8 points a
game (+4.1 to +23.4). Tilefish scores 41.0% (33.9% to 48.6%) in games decided by 50 or
less. Two things stand out:

- *Where the 5 s lead goes.* Points Tilefish gains in the opening and middle game (bag 15
  or more): +33.1 a game at 5 s (40 pairs), +5.1 at 20 s (200 pairs). Its search barely
  changes its mind with more time: at 20 s the leader after 1/8 of the search is the final
  choice 96.2% of the time, and the top two candidates take 96.3% of all iterations.
  Macondo, at a median 193 iterations of 5 plies a move, is far from that point.
- *The end of the game.* When the bag first holds 7 or fewer, Tilefish 41 to 100 points
  ahead wins 83.1% (65 games); Macondo as far ahead wins 93.8% (81 games); difference
  10.7 points (1.1 to 20.7, bootstrap over pairs, not corrected for the several cuts
  examined). In that phase (2 to 7 in the bag) Tilefish's chosen move is outside its top
  5 by static equity 47.4% of the time, and **14.8% of its choices come from static ranks
  20–29, with more in 25–29 (8.0%) than in 20–24 (6.8%)**: the density is still rising at
  the cut of 30, so good moves are very likely being cut. In the 2-ply phase ranks 20–29
  hold 0.7% of choices. Macondo keeps 100 candidates in this phase.

The opening/middle-game time scaling is the larger effect in points, but its remedy is
not obvious (deeper rollouts lost earlier in section 1). The late-game cut is the
weakness with the most specific evidence and the most specific remedy, so it is tested
first; the time scaling is the next hypothesis.

**Hypothesis.** With 2 to 7 tiles in the bag, keeping 100 candidates instead of 30
(`champion:latecands=100`; everything else unchanged, including the 1-tile pre-endgame
and the endgame) finds better late-game moves.

**Design.** To measure late-game play on its own, both games of a deal pair are played
by a deterministic static Tilefish until the bag holds 7 tiles or fewer
(`prefix_until_bag=7`); the two engines then take over from the same position with
seats swapped. Primary measure: points engine A gains on B from the handover to the end
(per pair, bootstrap over pairs). Secondary: A's score (wins) in those games. CSW24, one
thread each, 20 s a move unless stated.

| Run | A | B | Pairs | Seed | Role |
|---|---|---|---|---|---|
| `late-screen` | `latecands=100` | frozen `v2.2.1` `champion` | 200 | 4001 | screen against frozen Tilefish |
| `late-vs-macondo` | `latecands=100` | Macondo `simming 5` | 200 | 4002 | screen against Macondo |
| `late-vs-macondo-control` | `champion` (default) | Macondo `simming 5` | 200 | 4002 | the same positions with the default |
| `late-confirm` | `latecands=100` | frozen `v2.2.1` | 300 | 9001 | confirmation, fresh seeds |
| `late-confirm-60s` | `latecands=100` vs Macondo, and `champion` vs Macondo | | 100 each | 9002 | longer budget, 60 s |

**Rules, fixed now.** Seeds 4001–4002 are tuning seeds; 9001–9002 are used once, for
confirmation. Every run is played to its full size (no interim looks, no early stop) and
reported whatever the outcome.
- *Screen passes* if in `late-screen` the 95% interval for points gained after the
  handover lies above 0, **or** the point estimate is positive and A scores at least 50%
  after the handover; **and** in the Macondo pair of runs the candidate gains at least as
  many points after the handover as the control (point estimates).
- *Confirmation* is run only if the screen passes. **Promotion to the default** requires
  `late-confirm`'s 95% interval for points after the handover to lie above 0 with A's
  score at least 50%, and the 60 s candidate not to gain fewer points than the 60 s control
  (point estimates). Otherwise the default stays at 30 candidates and the result is
  recorded as failed or inconclusive, with its numbers.

### Screen results (4 October 2026)

Engine A built at `aab79c8`; handover when the bag first holds 7 or fewer (mean 4.9–5.1
tiles); CSW24, 20 s a move, one thread each, 200 pairs a run; `tools/handover.py`.
No illegal moves, crashes or forfeits.

| Run | Points A gains after the handover (95%) | A's score (95%) |
|---|---|---|
| `late-screen`: `latecands=100` vs frozen `v2.2.1` (seed 4001) | +0.93 (−0.37 to +2.26) | 50.50% (50.00% to 51.25%) |
| `late-vs-macondo`: `latecands=100` vs Macondo `simming 5` (seed 4002) | +4.46 (+2.51 to +6.46) | 51.38% (50.12% to 52.75%) |
| `late-vs-macondo-control`: default vs Macondo, same 200 positions | +3.37 (+0.91 to +5.75) | 49.12% (47.38% to 50.75%) |
| Candidate − control, paired by deal (all 200 handovers identical) | +1.09 (−1.46 to +3.67) | +2.25 points (+0.50 to +4.00) |

The change did what it was meant to do mechanically: in `late-screen`, 51 of Tilefish's
304 late-phase choices (16.8%) were moves ranked 31st to 100th by static equity, which
the default can never play. **The screen passes under the registered rule** (positive
point estimate with a score of at least 50% against frozen Tilefish, and at least the
control's points against Macondo). On its own, no interval for points gained excludes
zero, so this is a lead for the confirmation, not a result.

Logs: `late-screen-latecands100-vs-v2.2.1-20s.jsonl.gz`, `late-latecands100-vs-macondo-20s.jsonl.gz`,
`late-control-vs-macondo-20s.jsonl.gz`.

### Confirmation result, 20 s (4 October 2026): fails the promotion rule

Fresh seed 9001, used once; 300 pairs; `latecands=100` (built at `aab79c8`) against frozen
`v2.2.1`; handover at a mean of 5.0 tiles; no illegal moves, crashes or forfeits. Log:
`late-confirm-latecands100-vs-v2.2.1-20s.jsonl.gz`.

| | Points A gains after the handover (95%) | A's score (95%) | Late choices from static ranks 31–100 |
|---|---|---|---|
| `late-screen` (seed 4001, 200 pairs) | +0.93 (−0.37 to +2.26) | 50.50% (50.00% to 51.25%) | 51 of 304 (16.8%) |
| `late-confirm` (seed 9001, 300 pairs) | **−0.52 (−1.86 to +0.75)** | 50.75% (49.83% to 51.75%) | 63 of 468 (13.5%) |

**Decision: not promoted. The default stays at 30 candidates.** Promotion required the
confirmation's interval for points after the handover to lie above zero; it contains
zero and the point estimate is negative.

**What the experiment established.** The change works as intended: one late-game
decision in seven picks a move the default can never play. Against Tilefish's own
late-game play this is worth nothing measurable: screen and confirmation together put it
within about ±1.5 points a game from the handover. The one positive signal was against
Macondo: +2.25 percentage points of score on the same 200 positions (+0.50 to +4.00),
and +1.09 points (−1.46 to +3.67). That is consistent with the reanalysis below, but it
was a screening measurement, and the promotion test was fixed in advance. It is
reported as a lead only (the 60 s runs against Macondo, also registered above, are
reported below).

### Reanalysis of critical decisions (4 October 2026)

`tools/reanalyse.py` and `reanalyse.yml` on the replayed 20 s match: 20 games, 5 from
each stratum (Tilefish lost by 1–50, won by 1–50, lost by 51+, won by 51+; sample seed
1), every decision of both engines, 485 decisions. Each judge saw only the position the
mover saw (the CGP in the record: the opponent's rack hidden while the bag has tiles)
and searched 40 s with 4 threads, 8 times the compute of a 20 s one-thread move. Logs:
`judge-tilefish-4t-40s.jsonl.gz`, `judge-macondo-4t-40s.jsonl.gz`.

A stronger search is not an oracle, and each judge shares one engine's evaluation. The
Tilefish judge agrees with Tilefish's own moves 96.3% of the time (all but endgame) and
with Macondo's 55.8%. That mostly shows that more time rarely changes Tilefish's mind, as
the profile above found; it says little about who is right. The Macondo judge is the
informative one for Tilefish's decisions:

| Macondo's judge agrees with… | Opening 61+ | Middle 15–60 | Approach 8–14 | Late 2–7 | Last tile | Endgame | All but endgame |
|---|---|---|---|---|---|---|---|
| Tilefish's 20 s moves | 77.9% (68) | 75.9% (108) | 63.2% (19) | **38.9% (18)** | 33.3% (3) | 81.5% (27) | 71.8% (216) |
| Macondo's own 20 s moves | 69.1% (68) | 60.6% (109) | 66.7% (15) | **76.5% (17)** | 87.5% (8) | 72.0% (25) | 65.9% (217) |

By Macondo's own longer search, Tilefish's opening and middle-game moves are closer to
right than Macondo's 20 s moves. In the late phase the judge rejected 11 of Tilefish's 18
decisions:
- **In 8 of the 11 it preferred a move that Tilefish ranks 37th to 66th by static
  equity** (ranks 37, 44, 53, 55, 56, 61, 64, 66). Those are outside the cut of 30, so
  Tilefish could not play them.
- The other 3 are the same placement with the blank named differently, or moves the
  judge rates equal.
- By the judge's own estimates most disagreements are small (0.5 to 4 points of winning
  chance). One is large: pair 71, bag 3, `15H (D)EI` 49.0% against the played `M12 HE`
  28.9%, static rank 53 against 7.

This is the clearest evidence for the late-game cut, and it is what `latecands=100`
tested. Against Tilefish itself the wider list did not pay; against Macondo the signal
is positive but unconfirmed.

### Four-thread, 60 s pilot: configuration and throughput (4 October 2026)

Engine A at `dd3dd86` (the 2.2 search), Macondo `simming 5`, both with 4 threads, one game
at a time per runner, 8 pairs (seed 3201). Log: `pilot-4t-v2.2-vs-macondo-simming-60s.jsonl.gz`.
The score (50.00%, 31.5% to 68.5%, 8 pairs) is not a result.

| Measured | Value |
|---|---|
| Runner CPU (`lscpu`) | 4 virtual CPUs = 2 physical cores × 2 hardware threads (AMD EPYC 7763 or 9V74) |
| Cores used while thinking (CPU s / wall s) | Tilefish 3.98, Macondo 3.97 |
| Tilefish time a move: all moves / simulated moves | 50.0 s / 58.6 s (median 60.05 s) |
| Tilefish iterations, most-simulated candidate: median, p90 | 763,611, **1,000,000 (its per-candidate cap in `champion`)** |
| Tilefish share of iterations to the top two candidates | 99.7% |
| Macondo time a move | **22.7 s of 60 s** |
| Macondo iterations a move, bag 15+: median, p90 | 5,250, 5,252 |
| Game length (both engines thinking) | mean 14.8 min (10.8 to 18.7) |

Two configuration facts follow:

- **Macondo with BestBot's settings stops by itself.** Its 99% stopping rule also ends
  every simulation after 2,000 + 625 × plies = 5,125 iterations
  (`montecarlo/stopping_condition.go`, lines 29–30 and 113). With 4 threads it gets
  there in about 20 s in the middle game. **At 60 s or more on 4 threads, these settings
  are at full strength already;** a longer budget changes only Tilefish.
- **Tilefish hits its own cap.** `champion` stops at 1,000,000 iterations per candidate,
  which binds on at least 10% of moves at 60 s with 4 threads. Longer budgets need a
  higher `iters`, though the profile suggests the extra iterations would mostly refine
  the final duel.

**Plan for a larger four-thread match against Macondo**, from these measurements
(pair-score SD 0.311 from section 1, assumed to carry over): one game takes about 15
minutes of a runner's time, so a 340-minute job holds 11 pairs.

| Target (80% power, two-sided 5%) | Pairs | Games | Runner-hours | vCPU-hours | Jobs of 11 pairs | Elapsed at 20 runners |
|---|---|---|---|---|---|---|
| +30 Elo | 409 | 818 | 202 | 808 | 38 | about 10 h |
| +20 Elo | 916 | 1,832 | 452 | 1,808 | 84 | about 23 h |

A runner-hour here is one 4-vCPU machine (2 physical cores) for an hour. The match
should use `simming 5` (inference pilot, above), `iters` raised for Tilefish, and fresh
seeds from 9100.

## 6. More late candidates against Macondo specifically (registered 4 October 2026, before any game, and before the 60 s results of section 5 were seen)

**Why a new test.** Section 5's promotion test (against frozen Tilefish) failed and stays
failed. The evidence that remains points at Macondo specifically: on the same 200
positions, `latecands=100` scored +2.25 percentage points more than the default against
Macondo (+0.50 to +4.00, a screen); and Macondo's judge preferred a move outside
Tilefish's top 30 in 8 of the 11 late decisions it rejected. Against an opponent that plays the late
game like Tilefish's own greedy rollouts, the extra candidates change little. Against
one that fishes and sets up bingos, the moves that are good in reply (often blocks, which
score little) may be exactly the ones ranked low by static equity.

**Hypothesis.** Against Macondo `simming 5`, Tilefish with `latecands=100` wins more
often from the same late-game positions than Tilefish with the default.

**Design.** As in section 5 (static prefix until the bag holds 7 or fewer, 20 s a move,
one thread, CSW24, engine A built at `aab79c8`), with **fresh seed 9003, 300 pairs**, two
runs on identical positions: `late-macondo-confirm` (A = `latecands=100`) and
`late-macondo-confirm-control` (A = `champion`). Primary measure: the difference in A's
score, candidate − control, paired by deal pair (bootstrap over pairs, 10,000
resamples). Secondary: the same for points gained after the handover.

**Rule, fixed now.** Played to full size, no interim looks. `latecands=100` becomes the
default only if the primary measure's 95% interval lies above zero **and** the
secondary's point estimate is not negative. Otherwise the default stays and the result
is reported with its numbers. A pass would support only this claim: better late-game
results against this Macondo configuration, at 20 s.

### Results of sections 5 (60 s) and 6 (4 October 2026): no effect; the default stays

Engine A built at `aab79c8`; Macondo `simming 5`; handover when the bag first holds 7 or
fewer; one thread each; no illegal moves, crashes or forfeits. Candidate and control
played identical handover positions in every pair (checked by `tools/handover.py`); the
candidate used 100 candidates on its late moves (454 in section 6) and the control 30
(468). Logs: `late-confirm-60s-latecands100-vs-macondo.jsonl.gz`,
`late-confirm-60s-control-vs-macondo.jsonl.gz`, `late-macondo-confirm-latecands100.jsonl.gz`,
`late-macondo-confirm-control.jsonl.gz`.

| Run (fresh seeds) | Candidate − control: A's score (95%) | Candidate − control: points after the handover (95%) | Candidate / control: points after the handover |
|---|---|---|---|
| Section 5, 60 s, seed 9002, 100 pairs | −1.00 percentage points (−2.50 to 0.00) | +0.43 (−1.97 to +2.91) | +4.64 / +4.21 |
| **Section 6, 20 s, seed 9003, 300 pairs (primary)** | **+0.00 (−1.17 to +1.17)** | −0.00 (−1.93 to +1.92) | +4.30 / +4.30 |

In section 6 the two runs differ in 202 of 600 games. That the totals agree (303.5 wins
each; 2,579 and 2,581 points) is coincidence; the logs show different settings and
different games.

**Decision: section 6 fails its rule (the interval contains zero), so `latecands=100` is
not adopted, and the +2.25-point screen signal against Macondo did not replicate.** The
60 s condition of section 5 held on its point estimate, but section 5 had already
failed at 20 s.

**What the late-game experiments established, together.**
1. The cut of 30 candidates does bind in the late game. Macondo's judge prefers moves
   ranked 37 to 66 in 8 of 11 rejected decisions, and with 100 candidates Tilefish picks
   a move ranked beyond 30 in about one late decision in seven.
2. Widening the list does not change results, against frozen Tilefish (−0.52, −1.86 to
   +0.75) or against Macondo (±1.2 percentage points of score at 20 s, 300 pairs). The new
   moves are chosen by the same late-game evaluation, which section 4 found 14.7 points
   too optimistic in undecided positions. So the binding constraint is that evaluation
   (greedy play-outs that never fish or set up a bingo), not the candidate list.
3. Against Macondo from the same late positions, Tilefish gains about 4 points a game
   after the handover with either setting (+4.30, 95% +2.4 to +6.2, 300 pairs). The 20 s
   match's late-game conversion deficit (section 4) therefore probably depends on the
   positions real games reach (for example, open boards with bingo lanes) more than on
   late-game skill measured from these static-prefix positions. The prefix positions
   come from a static player and may not be typical.

**Next hypothesis, not yet tested:** late-game evaluation rather than breadth. Either
play-outs in which the side to move may fish (keep a bingo-prone leave with a small
play) when the bag is low, or an exact pre-endgame for 2 tiles in the bag, as Tilefish
already has for 1. Either should be screened first from real-game late positions
(sampled from the 20 s audit records), not from static-prefix positions, since point 3
suggests the two differ.

## 7. Why the late-game estimates run high, and endgame look-ahead in the play-outs (registered 4 October 2026, before any game)

**Diagnosis, from the existing logs** (`tools/latecheck.py`, `tools/keepfit.py` and the scripts
quoted below; "late" means 2 to 7 tiles in the bag before the move, the phase that plays
out to the end; intervals are 95%, bootstrap over deal pairs, since moves of one game share
its result).

| Tilefish's chosen-move estimate minus the result, estimates 0.1–0.9 | Over-estimate (95%) | Moves, pairs |
|---|---|---|
| Real games against Macondo, 20 s (`audit-…-20s`) | +14.7 points (+7.0 to +22.6) | 112, 93 |
| Static-prefix handovers against Macondo, 20 s (seeds 4002, 9003) | +17.5 (+12.0 to +23.1); +10.7 (+5.4 to +15.7) | 88, 64; 159, 119 |
| Static-prefix handovers, **Tilefish against Tilefish**, both sides (seeds 4001, 9001) | +12.8 (+6.0 to +19.5); +13.4 (+7.4 to +19.1) | 95, 75; 157, 119 |
| All five logs: the chosen move empties the bag | **+18.7 (+14.0 to +23.6)** | 212, 210 |
| All five logs: the chosen move leaves tiles in the bag | +10.6 (+6.7 to +14.4) | 399, 343 |
| All five logs, by tiles in the bag: 2 / 3 / 4 / 5 / 6 / 7 | +21.8 / +17.0 / +11.7 / +11.8 / +5.5 / +13.3 | 108 / 101 / 76 / 101 / 120 / 105 |

- **The bias is not specific to Macondo.** Tilefish over-rates its own late moves by the same
  amount against itself, where both sides' estimates cannot be right at once.
- **It is not sampling error.** In the 20 s audit, the chosen late move had a median of 48,171
  play-outs (standard error of its estimate: median 0.0009); only 20 of 325 late choices had
  fewer than 1,000. A move's estimate converges, so more time does not remove the bias, which
  explains most of "search settles early": the leader at 1/16, 1/4 and 1/2 of a late search
  is replaced in 14.8%, 4.3% and 2.8% of moves. Every late search runs to its clock (the
  closest challenger is never pruned); 28 of 30 candidates are pruned after a median of 98
  play-outs, and the prior is a large share of the posterior only for those.
- **It is largest where the play-outs' endgame matters most**: when the move empties the bag
  (the opponent then moves first in a perfect-information endgame) and with 2 or 3 tiles in
  the bag. The play-outs play every endgame with the static evaluator; in real games both
  engines solve endgames exactly. The chosen move is the best of about 30 by a play-out
  model with errors of its own, so its estimate inherits the most favourable error (the
  optimiser's curse); a monotonic correction of all estimates would not change any choice.
- **The opponent's rack is not uniform, but that is not the cause.** At Tilefish's decisions
  with 1–7 tiles in the bag, opponents held blanks 1.13–1.18 times and S 1.06–1.12 times as
  often as a uniform draw from the unseen tiles assumes (more in the middle game: 1.32 and
  1.24 for Macondo). A one-parameter model (each tile's odds exp(0.015 × its one-tile leave
  value); fitted on the development third of the deals, better than uniform on validation:
  −4.3935 against −4.4093 nats a decision; 27 free letter odds overfit) is now the option
  `keep`. On 139 development positions at 20 s it moved the chosen move's estimate by −0.6
  points (−0.9 to −0.3) and chose the control's move in 91.4% of positions, against 87.1%
  between two runs of the control itself. No measurable effect, so it goes no further.

**Candidate.** `champion:egk=6` (new option, off by default; the default is unchanged and
the fixed-work checksum is still 349.2837). In late play-outs, once the bag is empty, each
side plays the best of its 6 best moves by static equity, judged by playing each out
greedily (both sides) to the end, instead of the static best. This sees one move ahead in
the endgame: two-move outs and blocks of the opponent's out. On the same 139 development
positions it chose a different move from the control in 36.7% of positions (control against
itself: 12.9%), with an average estimate change of −0.1 points (−0.8 to +0.4). It costs
samples: the chosen move received a median of 320–1,108 play-outs by bag size instead of
9,527–24,822. Whether better endgames in the play-outs are worth 20 times fewer of them is
what the matches decide.

**Design.** Matches start from the late positions of real games (`tools/positions.py`: the
first decision with 7 or fewer tiles in the bag in each game of the six real-game logs with
move records, with both racks as they were and the bag reshuffled per deal pair by the
referee's seed; the actual draw order is never used). The 640 positions are split by deal
(sha256 of "seed:pair" mod 3) into `positions-late-dev.jsonl` (222), `-val` (222) and
`-test` (196). CSW24, 20 s a move, one thread each, Macondo `14c080b57608` `simming 5`,
frozen Tilefish `v2.2.1`.

| Run | A | B | Positions | Seed | Role |
|---|---|---|---|---|---|
| `egk-screen-macondo` | `champion:egk=6` | Macondo `simming 5` | dev, 222 pairs | 4101 | screen |
| `egk-screen-control` | `champion` | Macondo `simming 5` | dev, 222 pairs | 4101 | the same positions and bags with the default |
| `egk-screen-frozen` | `champion:egk=6` | `v2.2.1` `champion` | dev, 222 pairs | 4102 | screen against frozen Tilefish |
| `egk-confirm-macondo`, `-control`, `-frozen` | as above | as above | test, 196 pairs | 9101, 9101, 9102 | confirmation, only if the screen passes |

**Rules, fixed now.** Every run is played to full size and reported. Primary measure: A's
score from the handover, candidate minus control against Macondo, paired by deal pair
(bootstrap, 10,000 resamples); secondary: points gained after the handover, likewise.
- *The screen passes* if the primary point estimate is above zero, the secondary is not
  negative, and against frozen `v2.2.1` the candidate scores at least 50% and gains points
  after the handover (point estimates).
- *Promotion to the default* requires, in the confirmation, the primary measure's 95%
  interval above zero, the secondary point estimate not negative, and a score of at least
  50% against frozen `v2.2.1`. Otherwise the default stays and the result is reported with
  its numbers. A pass supports only this claim: better results from real late-game positions
  against this Macondo configuration at 20 s on one thread; longer budgets, four threads and
  MAGPIE would follow before any wider claim.

### Screen results (4 October 2026): the screen passes

Engine A built at `9e5154e` (the registered build); CSW24, 20 s a move, one thread each,
222 deal pairs from `positions-late-dev.jsonl` (mean 5.3 tiles in the bag at the handover);
candidate and control played identical handover positions and bags in all 222 pairs
(`tools/handover.py`). No illegal moves, crashes or forfeits in 1,332 games. Logs:
`egk-screen-macondo.jsonl.gz`, `egk-screen-control.jsonl.gz`, `egk-screen-frozen.jsonl.gz`.

| Run | Points A gains after the handover (95%) | A's score (95%) |
|---|---|---|
| `egk=6` vs Macondo `simming 5` (seed 4101) | +4.72 (+2.32 to +7.18) | 49.32% (47.75% to 50.90%) |
| default vs Macondo, same positions and bags | +2.87 (+0.47 to +5.31) | 48.99% (47.52% to 50.45%) |
| **Candidate − control, paired by deal pair** | **+1.84 (−0.64 to +4.34)** | **+0.34 points (−0.68 to +1.46)** |
| `egk=6` vs frozen `v2.2.1` (seed 4102) | +1.43 (+0.08 to +2.90) | 50.45% (49.55% to 51.35%) |

Under the registered rule the screen passes: the primary point estimate is above zero, the
secondary is not negative, and against frozen Tilefish the candidate scores at least 50%
and gains points. No interval for the primary measure excludes zero, so this is a lead for
the confirmation, not a result. (From these real-game positions the default itself gains
points on Macondo but scores slightly under 50%.)

**A defect found before the confirmation.** A second-model review of the candidate found
that the look-ahead's greedy play-out took one more turn when entered after five scoreless
turns plus a scoreless placement; it is fixed in `daaf441`, which the confirmation uses. The
case needs six scoreless turns in a row inside a play-out, so it cannot have affected the
screen materially, but the confirmation is the first test of the corrected build.

### Confirmation result (4 October 2026): not promoted; the default stays

Engine A built at `daaf441` (the candidate with the scoreless-turn fix); 196 deal pairs from
`positions-late-test.jsonl`, used once; seeds 9101 (both Macondo runs) and 9102; mean 5.1
tiles in the bag at the handover; identical handovers in all 196 pairs; no illegal moves,
crashes or forfeits in 1,176 games. Logs: `egk-confirm-macondo.jsonl.gz`,
`egk-confirm-control.jsonl.gz`, `egk-confirm-frozen.jsonl.gz`.

| Run | Points A gains after the handover (95%) | A's score (95%) |
|---|---|---|
| `egk=6` vs Macondo `simming 5` | +5.13 (+2.60 to +7.74) | 50.13% (48.34% to 51.79%) |
| default vs Macondo, same positions and bags | +3.85 (+1.59 to +6.25) | 49.87% (48.34% to 51.40%) |
| **Candidate − control, paired by deal pair** | **+1.28 (−0.56 to +3.14)** | **+0.26 points (−1.28 to +1.79)** |
| `egk=6` vs frozen `v2.2.1` | +2.30 (+0.46 to +4.21) | 52.04% (50.51% to 53.57%) |

**Decision: not promoted.** Promotion required the primary measure's 95% interval to lie above
zero; it contains zero. The secondary measure is positive and the frozen-Tilefish condition
holds, but the rule is not relaxed after the fact. `egk` stays an option, off by default.

**What it established.** In both the screen and the confirmation, on different real-game
positions, the look-ahead pointed the same way: +0.34 and +0.26 points of score and +1.84 and
+1.28 points a game against Macondo relative to the default, and 50.45% and 52.04% with +1.43
and +2.30 points a game against frozen Tilefish (the last interval excludes zero). That is the
most consistent late-game signal so far, but effects of this size (about one or two points a
game, a fraction of a percentage point of score) need roughly 600 deal pairs to resolve; the
pair-level standard deviation of the points difference is about 13. It is a lead, not a
result.

**A near-exact check of the mechanism** (`tools/exactpeg.py`, log `exact-dev-bag2.jsonl.gz`).
With exactly 2 tiles in the bag, a move that places two or more tiles empties the bag, so its
true value is the average over every possible draw of the solved endgame. On the development
positions (3 s per endgame; 45% of draws proven exact, the rest the solver's best line), the
play-outs' estimate for the chosen move exceeded this reference by **+4.1 points (+1.1 to +8.3;
27 positions)** with the default and **+2.8 (+1.0 to +4.7; 23)** with `egk=6`; the chosen move
was the reference's best among the evaluated moves in 25 of 27 and 21 of 23. So the static
endgame in the play-outs is a real but small part of the bias. Against game results the
over-estimate at bag 2 is about +22 points, so most of it comes from elsewhere: candidates are
the actual opponent racks (not uniform; the measured effect of the `keep` prior was small but
was averaged over bags 2–7) and the play after the move in real games, which neither the
play-outs nor this reference model.

**Next step, registered here but not run.** A powered test of `egk=6`: about 600 deal pairs of
real-game late positions never used before (the 222 of `positions-late-val.jsonl` plus about
400 extracted from fresh full games on seeds from 9200), primary measure the paired difference
in points after the handover against Macondo `simming 5` at 20 s (candidate − control), promoted
only if its 95% interval lies above zero and the score difference is not negative; then 60 s,
four threads and MAGPIE before any wider claim.

## 8. A powered test of the endgame look-ahead (registered 4 October 2026, before any game)

The next step of section 7, with its details fixed now. **Positions:** the 222 unused positions
of `positions-late-val.jsonl`, plus the late positions (`tools/positions.py`, first decision
with 7 or fewer in the bag, every game) of a fresh full-game match, `fresh-9200`: Tilefish
`main` at `df845b8` (`champion`, the default) against Macondo `14c080b57608` `simming 5`,
CSW24, 20 s a move, one thread, 200 deal pairs, seed 9200. That match is also reported as a
replication of section 3's 20 s result. The combined file, `positions-late-powered.jsonl`
(val first, then fresh-9200 in file order), is used once.

| Run | A | B | Seed | Role |
|---|---|---|---|---|
| `powered-macondo` | `champion:egk=6` (built at `df845b8`) | Macondo `simming 5` | 9201 | candidate |
| `powered-control` | `champion` (built at `df845b8`) | Macondo `simming 5` | 9201 | control: the same positions and bags |

CSW24, 20 s a move, one thread each, every pair of the file, no interim looks.
**Primary measure:** points A gains after the handover, candidate − control, paired by deal
pair (bootstrap over pairs, 10,000 resamples). **Secondary:** the same for A's score.
**Rule:** `egk=6` becomes the default only if the primary measure's 95% interval lies above
zero **and** the secondary point estimate is not negative; otherwise the default stays and
the result is reported with its numbers. Expected precision from section 7 (pair SD about 13
points): about ±1.0 points a game with 600 pairs.

**Addendum before any position game (same day).** `fresh-9200` played its 400 games with no
illegal moves, crashes or forfeits (log `fresh-9200.jsonl.gz`) and gave 400 positions, so
`positions-late-powered.jsonl` has 622. The workflow gives every job the same number of
pairs, so 620 = 20 jobs × 31 pairs are played: the file's first 620 lines; the last two (from
`fresh-9200`) are not used. Nothing else changes.

### Results of section 8 (4 October 2026): more points, not more wins; not promoted

Engine A built at `df845b8`; 620 deal pairs, identical handover positions and bags in all
620 (mean 5.1 tiles in the bag); no illegal moves, crashes or forfeits in 2,480 games. Logs:
`powered-macondo.jsonl.gz`, `powered-control.jsonl.gz`.

| | Points A gains after the handover (95%) | A's score (95%) |
|---|---|---|
| `egk=6` vs Macondo `simming 5` | +6.58 (+5.19 to +7.99) | 50.73% (49.72% to 51.73%) |
| default vs Macondo, same positions and bags | +4.89 (+3.52 to +6.30) | 50.89% (49.88% to 51.90%) |
| **Candidate − control, paired by deal pair** | **+1.69 (+0.39 to +3.02)** | **−0.16 points (−1.01 to +0.69)** |

**Decision: not promoted; the default stays.** The primary measure's interval lies above
zero, but the rule also required the score difference not to be negative, and its point
estimate is −0.16. **What it shows:** the one-move endgame look-ahead reliably gains about
1.7 points a game from real late-game positions against Macondo at 20 s (consistent with
+1.84 and +1.28 in section 7), but those points do not turn into more wins; the score
interval rules out a gain of more than about 0.7 percentage points. Tilefish ranks moves by
winning chance, so a spread gain alone does not justify changing the default. `egk` remains
an option for analysis.

**Fresh full games (`fresh-9200`, the default against Macondo `simming 5`, 20 s, 200 pairs,
seed 9200):** 52.25% (47.96% to 56.54%), +16 Elo (−14 to +46), +21.8 points a game (+12.8 to
+30.8): level on wins and ahead on points, as in sections 3 and 4.

## 9. The tournament-budget match: four threads, 60 s a move, against BestBot's settings (registered 4 October 2026, before any game)

**Question.** At 20 s a move on one core, Tilefish is level on wins with Macondo using
BestBot's settings (sections 3, 4 and 8). BestBot plays in production with more time and three
or four cores. This match measures the two engines at a budget close to that, as planned in
section 5. It is a measurement, not a test of a change.

**Setup.** Tilefish `main` at `10deb30` with `champion:iters=100000000` (the per-candidate cap
of 1,000,000 bound on at least 10% of moves in the section 5 pilot; the default search is
otherwise unchanged) against Macondo `14c080b57608` `simming 5`. CSW24, **60 s a move, 4
threads each**, one game at a time on each 4-vCPU runner (only the engine on move computes),
seed 9300 (never used), **416 deal pairs** (52 jobs of 8 pairs; the section 5 plan asked for
409, and 8 pairs a job keeps each job inside the runners' time limit). No interim looks: the
match is played to full size and reported whatever the outcome. Recorded as in section 4:
CPU seconds per move for each engine, game length, Tilefish's iterations.

**Primary measure:** Tilefish's score (draws half) with a 95% interval from a bootstrap over
deal pairs, and the Elo difference. **Secondary:** points a game. **What may be claimed:**
"ahead at this budget" only if the score interval lies entirely above 50%, "behind" only if
entirely below, otherwise "level within the interval". Nothing beyond this opponent, this
configuration, CSW24 and this budget follows; no claim of the strongest engine follows from
one match.

### Results of section 9 (6 October 2026): level within the interval

All 416 registered deal pairs were played (832 games; run 37208427774, job 36 completed by
its re-run with the same deals and builds; log `tournament-60s-4t.jsonl.gz`; record under
"Results recorded automatically"; `tools/analyze.py --bootstrap 10000`). The referee rejected
four of Macondo's moves in two games (one misplaced word, and the same phony offered three
times in one endgame), each counted as a pass; Macondo won both games. There were no crashes
and no slow moves.

| 416 deal pairs, CSW24, 60 s a move, 4 threads each | Value |
|---|---|
| Tilefish's wins, draws, losses | 404, 1, 427 |
| **Tilefish's score (95%, bootstrap over pairs)** | **48.62% (45.79% to 51.44%)** |
| Elo difference (95%) | −10 (−29 to +10) |
| Spread a game (95%) | +3.2 (−2.2 to +8.7) |
| Time a move, mean (max) | Tilefish 53.27 s (60.42 s); Macondo 20.00 s (58.59 s) |

**Verdict under the rule registered above: level within the interval** at this budget. The
interval contains 50%, so neither "ahead" nor "behind" may be claimed. Nothing beyond this
opponent, this configuration, CSW24 and this budget follows, and no claim of the strongest
engine follows. The point estimate is a little below 50%, and the spread lead seen at 20 s
(+21.8 points a game in `fresh-9200`) is not there at this budget. As section 5's pilot
predicted, Macondo's settings ended their simulations by their own stopping rule (20 s of the
60 s on average), so they played at full strength, while Tilefish used most of the minute.
This describes how each engine spends the budget; it does not adjust the score.

**Descriptive analyses registered in section 11** (`tools/latebias.py`, 95% intervals by
bootstrap over deal pairs; they do not bear on the verdict).

`decided --by either` (a game is decided at the first decision where either engine's estimate,
read as Tilefish's chance, is 1% or less or 99% or more):

| 832 games, 60 s, 4 threads | Value | At 20 s (section 11, 800 games) |
|---|---|---|
| Tilefish's mean final margin | +3.2 (−2.4 to +8.8) | +17.8 |
| ...the margin when the game was decided (the final margin if never) | +3.7 (−0.6 to +8.3) | +10.2 |
| ...points gained after the game was decided | −0.5 (−3.5 to +2.2) | +7.6 |
| Decided for Tilefish: games, its score, points it gained afterwards | 271, 99.6%, +22.0 a game | 257, 99.2%, +45.0 |
| Decided against Tilefish: games, its score, points it gained afterwards | 274, 0.2%, −23.3 a game | 245, 1.2%, −22.4 |
| Not decided while tiles remained: games, Tilefish's score, margin | 287, 46.7%, −0.3 a game | 298, 50.3%, +2.9 |

At 60 s the points added after a game is settled are symmetric (+22.0 and −23.3 a game), so
the 20 s pattern in which Tilefish piled up more points once a game was won does not appear
here. Tilefish's share of the decisive games by final margin: 54.8% at 1–10 (62 games), 44.4%
at 11–25 (108), 42.1% at 26–50 (126), 44.9% at 51–100 (256), 55.2% above 100 (279).

`convert` (the lead when the bag first holds 7 or fewer; Macondo's conversion minus
Tilefish's, points): lead 1–40, Tilefish 68.0% (103), Macondo 78.2% (124), +10.3 (−1.5 to
+22.0); lead 41–100, 91.6% (178) and 95.2% (155), +3.6 (−1.6 to +8.7); lead above 100, both
100%. Macondo converts more in both lower bands, as in both 20 s matches (section 11), and
again no interval excludes zero.

`calib` (own estimate 0.1–0.9, estimate minus result, points):

| Estimate minus result | Late (2–7 in the bag) | Middle game (8 or more) |
|---|---|---|
| Tilefish | +16.0 (+10.7 to +20.9), 210 decisions | +3.8 (+1.0 to +6.8), 6,168 |
| Macondo, the same games | +17.2 (+11.9 to +22.8), 224 | +0.6 (−2.4 to +3.4), 6,026 |

As at 20 s, both engines' late estimates run high by similar amounts, and each side on move
rates its position better than the other side does: after a late Tilefish move its estimate
plus Macondo's next one exceeds 1 by 21.4 points (16.6 to 26.3; 78), after a late Macondo
move by 21.8 (18.0 to 25.8; 161).

**What this changes.** At four threads and 60 s a move, Tilefish is level with Macondo using
BestBot's settings within an interval of about ±2.8 percentage points, as it is at 20 s on one
core. The README's "not yet measured at tournament length" is replaced by this result. What
section 13 found (the middle-game choice settles early, so the extra time needs a different
use) is consistent with the advantage in points shrinking as the budget grows.

## 10. Deeper simulation of the finalists in the middle game (registered 4 October 2026, before any game)

**Why.** Tilefish's lead over Macondo in the opening and middle game falls from +33 points a
game at 5 s to +5 at 20 s (section 4), and its 2-ply search has settled on its final choice
by about 1/8 of a 20 s move; the rest of the time refines the duel of the top two candidates
(96% of iterations). Section 1 found 4-ply simulation of all 30 candidates worse at 20 s,
because every candidate then gets fewer samples. The candidate spends the settled half of the
time differently: **2-ply simulation of all candidates for half the move, then 4-ply
simulation of the top 3 for the rest**, choosing by the second stage. It targets exactly the
time that more thinking currently wastes.

**Candidate:** `champion:deep=3,deepplies=4,deepfrac=0.5` (new option, off by default; the
fixed-work checksum is unchanged at 349.2837; a self-test checks that the choice is a legal
first-stage finalist). Built at the commit that adds this section.

| Run | A | B | Pairs | Seed | Role |
|---|---|---|---|---|---|
| `deep-screen-frozen` | candidate | frozen `v2.2.1` `champion` | 200 | 9400 | screen against frozen Tilefish |
| `deep-screen-macondo` | candidate | Macondo `14c080b57608` `simming 5` | 200 | 9200 | the same deals as `fresh-9200` (section 8), where the default scored 52.25% |

CSW24, 20 s a move, one thread each, full games, played to full size.
**Screen rule, fixed now:** it passes if against frozen Tilefish the candidate scores above
50% with a positive spread, **and** against Macondo its score on the `fresh-9200` deals is
not below the default's 52.25% (point estimates; the paired difference by deal is also
reported). A pass leads only to a registered confirmation on fresh seeds with more pairs, at
20 s and at 60 s with four threads; nothing becomes the default from a screen.

### Results of section 10 (4 October 2026): the screen fails; the default stays

Both runs played their 200 registered pairs (records under "Results recorded automatically";
logs `deep-screen-frozen.jsonl.gz`, `deep-screen-macondo.jsonl.gz`; `tools/screen.py`).

| Run, 200 deal pairs | Candidate's score (95%) | Spread a game (95%) | Rule |
|---|---|---|---|
| against frozen `v2.2.1` | 51.38% (48.00% to 54.87%) | +5.3 (−1.1 to +11.7) | met (score > 50%, spread > 0) |
| against Macondo, `fresh-9200` deals | 50.12% (45.62% to 54.62%) | +13.1 (+4.8 to +21.4) | **not met** (needs ≥ 52.25%) |
| candidate − default on the same Macondo deals | −2.12 points (−8.12 to +4.00) | −8.7 (−20.6 to +3.1) | |

**Decision: the screen fails and the default stays,** as the rule fixed beforehand requires.
The 4-ply second stage changed the first stage's choice in 12.0% of 2-ply moves against frozen
Tilefish and 12.9% against Macondo, so it acted; against Macondo the changes did not help, and
the paired difference leans the other way on both measures. Section 13 later found why more
2-ply time is wasted; it does not rescue this candidate. `deep` stays an option.

## 11. Late estimates, close games and where the points come from: a reanalysis of the logs (4 October 2026)

No new games. Every number below comes from `tools/latebias.py` on the logs already in this
folder that have move records (95% intervals by bootstrap over deal pairs). It revisits two
explanations given in sections 4 and 7: that Tilefish's late-game estimates run high, and
that it loses more of the close games.

**Macondo's own late estimates run as high as Tilefish's** (`latebias.py calib
experiments/*.jsonl.gz`). Macondo reports a winning chance for the move it plays, so its
estimates can be set against the results of the same games.

| Estimate minus result, own estimate 0.1–0.9 | Late (2–7 in the bag) | Middle game (8 or more) |
|---|---|---|
| Tilefish, the games against Macondo | +12.9 (+11.2 to +14.5), 2,008 decisions | +1.2 (−1.5 to +4.1), 7,744 |
| Macondo, the same games | **+15.9 (+14.4 to +17.6)**, 2,096 | +4.3 (+1.4 to +7.0), 7,604 |

Each side on move rates its position better than the other side does. After a late Tilefish
move, its estimate plus the opponent's next estimate exceeds 1 by 26.0 points (24.5 to 27.6;
932); after a late Macondo move, by 22.5 (21.2 to 24.0; 1,428). The late over-estimate is
therefore a property both simulators share, not a defect of Tilefish's play-outs, and it
cannot explain a difference between the two engines. This section does not identify its
cause.

**The bag-emptying effect was the bag size.** Section 7 found the over-estimate larger when the
chosen move empties the bag (+18.7 against +10.6). Within the same bag sizes the difference
goes away for Tilefish: with 2–3 in the bag, +19.9 (+16.5 to +23.2; 493) for moves that empty
it and +19.9 (+15.6 to +24.2; 291) for moves that do not; with 4–5, +13.9 (+7.5 to +20.3) and
+12.3 (+9.3 to +15.4). Emptying moves are simply most common when the bag is nearly empty,
where both engines over-rate the most. (Macondo: +24.4 and +19.9 with 2–3; +23.6 and +11.9
with 4–5.)

**The opponent's rack explains little of it** (`latebias.py racks`). At Tilefish's late
decisions, the opponent's actual rack ranks at the 54.8th percentile (53.7 to 56.0) of uniform
seven-tile draws from the unseen tiles, scored by the mean six-tile leave value of
`ENABLE.leaves`, +1.29 leave points (+0.96 to +1.61) above the uniform average; at Macondo's,
the 53.9th. By the rack's third among the uniform draws, Tilefish's over-estimate is +1.5,
+9.4 and +23.0 (Macondo's +7.5, +9.9 and +26.7). A calibrated estimate would give thirds
centred on zero; these are all shifted by about +11, and the excess of strong racks (41.5% of
decisions in the top third instead of 33.3%) accounts for only one or two of the 13 points.
This agrees with section 7, where the `keep` prior had no measurable effect.

**Where Tilefish's points come from** (`latebias.py decided --by either` on the two 20 s
full-game matches with move records, `audit-…-20s` and `fresh-9200`, 800 games). A game counts
as decided at the first decision where either engine's estimate, read as Tilefish's chance, is
1% or less or 99% or more.

| 800 games, 20 s, against Macondo `simming 5` | Value |
|---|---|
| Tilefish's mean final margin | +17.8 (+11.2 to +24.5) |
| ...the margin when the game was decided (the final margin if never) | +10.2 (+5.3 to +15.1) |
| ...points gained after the game was decided | **+7.6 (+4.4 to +10.8)** |
| Decided for Tilefish: games, its score, points it gained afterwards | 257, 99.2%, +45.0 a game |
| Decided against Tilefish: games, its score, points it gained afterwards | 245, 1.2%, −22.4 a game |
| Not decided while tiles remained: games, Tilefish's score, margin | 298, **50.3%**, +2.9 a game |

Once a game is settled, the winner keeps adding points, and Tilefish adds about twice as many
as Macondo does (+45.0 against +22.4 a game; a game settled earlier also leaves more moves in
which to add them). That pushes Tilefish's wins out of the moderate margins into the large
ones more than it does its losses, which is the pattern section 4 read as losing more of the
close games: its share of decisive games is 43.0% at margins of 11–25, 37.0% at 26–50 and
62.0% above 100 in these 800 games. In the games still open while tiles remained, the two
engines are level. The split depends on whose estimate decides a game, because each engine's
late estimates run high in its own favour: by Tilefish's estimate alone, +19.4 points come
after the decision and Tilefish scores 40.3% in the open games; by Macondo's alone, −6.3 and
62.5%. Requiring either engine's estimate is the symmetric choice and is the one reported.

**Section 4's late conversion gap does not replicate on fresh games** (`latebias.py convert`;
the lead when the bag first holds 7 or fewer; Macondo's conversion minus Tilefish's, points).

| Lead | `audit-…-20s` (section 4) | `fresh-9200` (section 8, not examined before) | Both, 800 games |
|---|---|---|---|
| 1–40 | +5.4 (−10.8 to +21.6) | +6.3 (−9.9 to +23.3) | +5.9 (−6.2 to +17.5) |
| 41–100 | +10.8 (+1.0 to +20.9) | +3.0 (−6.2 to +12.4) | +6.7 (−0.2 to +13.7) |
| 101+ | −0.9 (−6.0 to +3.5) | 0.0 | −0.5 (−3.4 to +1.9) |

Section 4 marked the 41–100 cut as not corrected for the several cuts examined; on new games
it shrinks from +10.8 to +3.0. Macondo converts a little more in both lower bands in both
matches, so a small late-game difference remains possible, but none of these intervals
excludes zero on the fresh games.

**What this changes.** (1) The late over-estimate is shared with Macondo, so it is not
evidence of a Tilefish weakness; from real late positions Tilefish gains points with a level score (section
8's control: +4.89 points, 50.89%). (2) At 20 s, Tilefish's lead in points a game is not
evidence of an edge in winning: part of it is added after the result is settled, and the
games still open are level. Points a game remain a secondary measure everywhere in this
file; this is why. (3) Section 4's account of the close games is superseded by this section.

**Added to section 9 before any of its results are seen:** the tournament log will also be
reported with `latebias.py decided --by either`, `convert` and `calib`, as descriptive
analyses. Section 9's rule (the score interval) is unchanged and is the only basis for its
claim.

## 12. Opponent-rack inference in matches (registered 4 October 2026, before any game)

**Why.** Tilefish infers the opponent's rack from their last play: each possible leave is
weighted by how close the play was to the best one that leave allowed (`InferenceParams`:
regret scale 4 points, a floor of 0.10 on every leave, at most 1 s or a quarter of the
move). It does this whenever it knows the opponent's last move: in the terminal game, the
review and the browser version, which track the game. **Under the referee it never has.**
Engines receive only a CGP, so every match in this file measured Tilefish without inference
(section 4 noted this for both engines). Macondo's inference was piloted in section 4 and
did not help Macondo at 20 s. Tilefish's has never been measured.

**Change.** The engine protocol now accepts the referee's `history <GCG>` (sent with
`--a-history`) before `position cgp`. Tilefish replays it and uses it only if the replay
reproduces the CGP's board exactly and its last move is the opponent's play; otherwise the
position stands as the CGP alone. No search code changes: the fixed-work checksum is still
349.2837. A self-test checks that a matching history switches inference on, a mismatched
one is ignored, and in a refereed match engine A infers at every decision where it can and
at no other, while engine B (no history) never does.

**Candidate:** Tilefish `champion` built at the commit that adds this section, with the
game's history (`history=a`). Everything else as in sections 8 and 10.

| Run | A | B | Pairs | Seed | Role |
|---|---|---|---|---|---|
| `infer-screen-frozen` | candidate, with history | frozen `v2.2.1` `champion` | 200 | 9500 | screen against frozen Tilefish |
| `infer-screen-macondo` | candidate, with history | Macondo `14c080b57608` `simming 5` | 200 | 9200 | the `fresh-9200` deals (section 8), where the default without history scored 52.25% |

CSW24, 20 s a move, one thread each, full games, played to full size.
**Screen rule, fixed now:** it passes if against frozen Tilefish the candidate scores above
50% with a positive spread, **and** against Macondo its score on the `fresh-9200` deals is
not below the default's 52.25% (point estimates; the paired difference by deal is also
reported). A pass leads only to a registered confirmation on fresh seeds (about 400 pairs
at 20 s, then 60 s with four threads); only then would the strength figures in `README.md`
be re-measured with history. A failure is reported with its numbers, and inference stays as
it is in interactive play.

### Results of section 12 (4 October 2026): the screen fails; matches stay without history

Both runs played their 200 registered pairs (logs `infer-screen-frozen.jsonl.gz`,
`infer-screen-macondo.jsonl.gz`). The history reached the engine: inference ran at 71.3% of
the candidate's simulated decisions in both runs (the rest came after an exchange, a pass or a
bingo by the opponent, which leave nothing to infer, or opened the game), with a median of
0.11 s (frozen) and 0.13 s (Macondo) of the move.

| Run, 200 deal pairs | Candidate's score (95%) | Spread a game (95%) | Rule |
|---|---|---|---|
| against frozen `v2.2.1` | 49.12% (45.75% to 52.50%) | +1.5 (−4.5 to +7.7) | **not met** (needs > 50%) |
| against Macondo, `fresh-9200` deals | 49.88% (45.12% to 54.75%) | +18.0 (+8.5 to +28.0) | **not met** (needs ≥ 52.25%) |
| candidate − default on the same Macondo deals | −2.38 points (−8.38 to +3.75) | −3.8 (−16.8 to +9.2) | |

**Decision: the screen fails.** Inference is not measured to help in matches, so the strength
figures in `README.md` stay as measured without history, and inference stays as it is in
interactive play. Neither leg comes close: no gain against frozen Tilefish, and on the
Macondo deals the score is a little below the default's. This agrees with section 4's pilot of
Macondo's own inference, which did not help Macondo at 20 s. Section 13 later found a defect
in inference cut short by the clock; no move of these runs was affected (the longest inference
took 0.611 s of the 1 s allowed).

## 13. How the simulation spends its time: a replay study (5 October 2026)

No new games, and no change to the default search. Sections 4 and 10 found that the 2-ply
search settles early and that the rest of a move refines the duel of its last two candidates.
This section asks what the match logs cannot answer: does pruning 28 of the 30 candidates after
about 100 iterations drop moves that more iterations would have preferred, and would another
way of sharing out the iterations choose better with the same work?

**What the 60 s tournament log shows** (`python3 tools/profile.py
experiments/tournament-60s-4t.jsonl.gz`; 7,534 2-ply decisions, four threads). By the end,
28.0 of 30 candidates are pruned and the top two have 99.7% of all iterations: the most
simulated a median of 825,933 iterations, the others a median of 104. The leader at 1/64 of
the search differs from the final choice in 3.2% of moves, at 1/16 in 1.6%, at 1/4 in 0.8%.
The last 15/16 of a 60 s move change the move about once in 60 decisions.

**Method** (`tools/allocstudy.cpp`, which includes the engine's source and calls its
simulator). Positions come from self-play by the static player on ENABLE with its trained
leaves and win model; CSW24 could not be downloaded where this ran. In each, the top 30
candidates by static equity were simulated a fixed number of iterations with no pruning, and
every result was kept: 60 middle-game positions (bag 20–70, 2 plies, 20,000 iterations each)
and 40 late ones (bag 2–7, played out to the end, 4,000 each). Iterations use common random
numbers, so iteration k deals every candidate the same tiles. Each policy is replayed on the
first half of the iterations with a budget of candidate-iterations and ranks at the end as
`Simulator::rank` does (prior tau 4; 10 in the play-out phase). Its choice is scored on the
second half, which it has not seen: the objective (win + 0.0008 × equity, the engine's) of the
second half's best candidate minus that of the choice, in win %. On this machine one thread
does about 8,600 candidate-iterations a second in the 2-ply phase (`benchsim`), so 12,000 is
about 1.4 s; a play-out to the end costs more per iteration.

The policies: the engine (one thread's batches, pruning at z 2.4 after each batch from 96
iterations on, keeping the closest challenger); z 3.2; no pruning before 10, 25 or 50% of the
budget; at least four survivors kept; uniform (every candidate the same iterations); sequential
halving (ceil(log2 30) = 5 rounds, the better half by simulated mean going on).

**Middle game** (60 positions; mean loss in win %, and in brackets the share of positions
where the choice is the second half's best):

| Budget (candidate-iterations) | 3,000 | 6,000 | 12,000 | 20,000 |
|---|---|---|---|---|
| About this long on one thread | 0.35 s | 0.7 s | 1.4 s | 2.3 s |
| Engine; no pruning before 10% or 25% (identical) | 0.118 (81.7%) | 0.018 (96.7%) | **0.000 (100%)** | **0.000 (100%)** |
| z 3.2 | 0.132 | 0.022 | 0.000 | 0.000 |
| No pruning before 50% | 0.118 | 0.029 | 0.004 | 0.000 |
| At least four survivors | 0.120 | 0.022 | 0.000 | 0.004 |
| Uniform | 0.154 | 0.081 | 0.058 | 0.005 |
| Sequential halving | **0.040 (90.0%)** | 0.007 | 0.000 | 0.000 |
| Pruned early by the engine, rated above its choice by the second half | none pruned yet | 0 of 1,649 | 0 of 1,671 | 0 of 1,679 |

Paired by position, halving against the engine at 3,000: +0.078 win % (s.e. 0.035); at 6,000:
+0.011 (0.018).

**Late game** (40 positions, play-outs to the end; the dumps hold 2,000 iterations a half, which
limits the budgets):

| Budget (candidate-iterations) | 1,500 | 3,000 | 6,000 |
|---|---|---|---|
| Engine; no pruning before 10% or 25% (identical) | 0.378 (75.0%) | 0.242 (77.5%) | 0.150 (85.0%) |
| z 3.2 | 0.378 | 0.242 | 0.096 (87.5%) |
| At least four survivors | 0.378 | 0.242 | 0.150 (82.5%) |
| No pruning before 50% | 0.378 | 0.242 | 0.241 |
| Uniform | 0.378 | 0.244 | 0.124 |
| Sequential halving | 0.500 | 0.506 | 0.148 |
| Pruned early by the engine, rated above its choice | none pruned yet | none pruned yet | 1 of 1,053 |

Every difference from the engine is within two standard errors (z 3.2 at 6,000: +0.053, s.e.
0.053). The second half's 2,000 iterations are themselves noisy, which lowers every row's share
of best choices; the comparison between rows is still fair.

**Candidates ranked 31 to 60** (`allocstudy gen ... cands 60`, then `allocstudy wide`; 30 more
middle-game positions, 60 candidates, 6,000 iterations each). In each position the best of the
top 30 and the best of ranks 31–60 were picked on the first half and compared on the second.
In **all 30** the best of 31–60 was worse, by 1.0 to 29.5 win % (median 8.9), each time by more
than 2 standard errors (the closest: 0.99, s.e. 0.023). The best of the top 30 was the static
#1 in 23 of the 30 (in the 60 s CSW24 log the chosen move is the static #1 in 65.3% of 2-ply
moves, so these positions are probably easier than real games).

**What this shows.**
1. **The early pruning is safe.** In the middle game no candidate it dropped was better by the
   second half's measure (0 of about 1,670 at each budget); in the late phase, 1 of 1,053.
2. **The middle-game choice is settled within a second or two.** From 12,000
   candidate-iterations (about 1.4 s on one thread here) the engine picks the move a much longer
   2-ply search prefers in all 60 positions. Beyond that no way of sharing out the iterations
   can improve the 2-ply choice, which agrees with the 60 s log. The time Tilefish adds at 20 or
   60 s is not misallocated: it goes to a question that has already been answered, which fits
   its lead shrinking with time (sections 3 and 4).
3. **Only very short searches would gain from another policy.** Below about half a second,
   sequential halving loses less (+0.078 win % a decision at 3,000). The browser's Strong level
   and every match in this file think longer, so no change is proposed.
4. **The late phase is harder** (0.15 win % lost at 6,000), and no policy is clearly better at
   the budgets this data allows.
5. **Thirty middle-game candidates are enough.** No candidate below the static cut came close
   in 30 positions, which agrees with section 2 (`cands=15` leaned negative) and section 5
   (100 late candidates did not help).

**Limits.** ENABLE, not CSW24. Positions from static self-play may be easier than those of real
games; the 60 s log, where 1.6% of CSW24 moves still change after 1/16 of the search, says
real decisions are settled almost but not quite as early. The second half measures the 2-ply
roll-out value, the quantity the search estimates, so this shows whether the search finds what
it is looking for, not whether that is the best move in the game; sections 1 and 10 test that.

**What follows (proposals; none registered).** In the middle game, neither more 2-ply samples
nor more candidates change the choice after the first second or two, so a gain at 20–60 s has to
come from spending the settled time on a different question. Each of these needs a registered
screen as in sections 8–12:
- a different evaluation of the finalists. Section 10's 4-ply second stage was one; it passed
  against frozen Tilefish (51.4%) and failed against Macondo (50.1% against the control's
  52.25%);
- under a game clock (the browser, `play`), stopping once the leader has held for a while and
  keeping the time for harder moves. Fixed-time matches cannot measure this.

**Also fixed on 5 October (no effect on any result here).** Opponent-rack inference enumerates
the possible leaves exactly when there are at most 3,000 of them. It weighed them in letter
order, so a clock that cut it short kept the leaves early in the alphabet: after TRAIN at 8D, at
0.03 s a move, the A was on the opponent's rack 51% of the time instead of 25%. It now weighs
them in a random order and keeps every leave's prior weight; a complete pass gives the same
model as before, and a self-test covers it. Section 12's runs were not affected: in their
5,678 decisions with inference, the longest took 0.611 s of the 1 s it was allowed, so no
enumeration was cut short.

## 14. The finalists played out to the end of the game (registered 12 October 2026, before any game)

**Why.** Section 13 found that the middle-game 2-ply choice is settled early: from about
12,000 candidate-iterations (1.4 s on one thread) the engine picks the move a much longer
2-ply search prefers, and in the 60 s log the leader at a quarter of the search is the final
choice in 99.2% of moves. The rest of a 20 s move answers a question already answered.
Section 10 spent the second half on 4-ply simulation of the top three, which still stops at a
horizon judged by the win model; it passed against frozen Tilefish and failed against Macondo.
This candidate asks the finalists a different question: **how the game ends**. After 2-ply
simulation of all candidates for the first quarter of the move, the top three are played out
by the static player to the end of the game (up to 40 plies, the most the option allows; a
middle-game position rarely needs more), with the same common random numbers, and the choice
is by those results, ranked as the engine ranks (win, then spread). The win model at the
2-ply horizon sees the spread, the bag and the tiles; a play-out also sees what the board does
to the rest of the game (lanes opened or closed, the tiles left to draw).

**Candidate:** `champion:deep=3,deepplies=40,deepfrac=0.25`: the options section 10 added,
with no code change, so the default search and the fixed-work checksum (349.2837) are
untouched. Built at the commit that adds this section. On a local check (ENABLE, one thread,
8 s, one middle-game position) the second stage gave each finalist 619 play-outs and changed
the choice; CSW24's larger word list makes each play-out slower.

| Run | A | B | Pairs | Seed | Role |
|---|---|---|---|---|---|
| `playout-screen-frozen` | candidate | frozen `v2.2.1` `champion` | 200 | 9600 | screen against frozen Tilefish |
| `playout-screen-macondo` | candidate | Macondo `14c080b57608` `simming 5` | 200 | 9200 | the `fresh-9200` deals (section 8), where the default scored 52.25% |

CSW24, 20 s a move, one thread each, full games, played to full size.
**Screen rule, fixed now (as in sections 10 and 12):** it passes if against frozen Tilefish the
candidate scores above 50% with a positive spread, **and** against Macondo its score on the
`fresh-9200` deals is not below the default's 52.25% (point estimates; the paired difference by
deal is also reported). A pass leads only to a registered confirmation on fresh seeds with more
pairs, at 20 s and at 60 s with four threads; nothing becomes the default from a screen. A
failure is reported with its numbers, and the options stay as they are.

### Results of section 14 (12 October 2026): the screen fails; the default stays

Both runs played their 200 registered pairs, 800 games without an error (records under
"Results recorded automatically"; logs `playout-screen-frozen.jsonl.gz`,
`playout-screen-macondo.jsonl.gz`; `tools/screen.py`).

| Run, 200 deal pairs | Candidate's score (95%) | Spread a game (95%) | Rule |
|---|---|---|---|
| against frozen `v2.2.1` | 47.88% (44.12% to 51.75%) | −1.8 (−8.9 to +5.5) | **not met** (needs score > 50% and spread > 0) |
| against Macondo, `fresh-9200` deals | 54.12% (49.38% to 58.88%) | +22.8 (+12.6 to +33.1) | met (score ≥ 52.25%) |
| candidate − default on the same Macondo deals | +1.88 points (−4.25 to +8.12) | +1.0 (−11.6 to +14.0) | |

**Decision: the screen fails and the default stays,** as the rule fixed beforehand requires.
The second stage acted: after 5 s of 2-ply simulation, the play-outs of the last 15 s (a median
of about 4,900 a finalist) changed the first stage's choice in 21.3% of the candidate's
middle-game moves against frozen Tilefish and 20.8% against Macondo, against 12.0% and 12.9%
for section 10's 4-ply stage. The two legs point in opposite directions: 2.1 points of score
below the default's level against frozen Tilefish, 1.9 above the default on the Macondo deals.
Both intervals for the change include no change, so these 400 deal pairs show no effect either
way. `deep` stays an option, off by default. Of section 13's proposals, a different evaluation
of the finalists has now failed two screens (sections 10 and 14); the other, stopping early
under a game clock, is not registered.

## 15. Short searches shared out by halves (registered 22 December 2026, before any game)

**Why.** Section 13 found that sequential halving loses less than the engine's own way of sharing
out a middle-game search of under half a second (+0.078 win % a decision, s.e. 0.035, 60
positions) and proposed nothing, because every search in this file is longer. The page's hints,
reviews and levels are not so far from that, and a fast engine is worth having for itself.
`halve=1` builds it: candidates that static equity alone puts more than 2.4 standard errors behind
the best are left out before the first deal; the time is cut into as many rounds as it takes to
halve the others down to two; after each, the better half goes on, by the ranking the search ends
with (the simulated difference shrunk towards the static one). Off, it leaves the search and
the fixed-work checksum (349.2837) as they are.

**What development positions say** (`docs/NEURAL.md`, Results; `tools/nnstudy.cpp`, seeds 700001
and 700002, no match games). Every plausible move was played out to the end by static players 500
times (10,560 positions with 8 to 86 tiles in the bag) or 1,000 times (4,800 with 2 to 7). What
the engine chooses on one thread, in points of winning chance a move above the best static move,
and `halve=1` less the default on the same positions (95%):

| Time a move | 8 to 86 in the bag: default | `halve=1` less default | 2 to 7 in the bag: default | `halve=1` less default |
|---|---|---|---|---|
| 0.05 s | 0.04 | +0.22 (0.18 to 0.25) | 2.29 | +0.63 (0.48 to 0.77) |
| 0.1 s | 0.18 | +0.17 (0.14 to 0.20) | 3.02 | +0.68 (0.57 to 0.79) |
| 0.3 s | 0.33 | +0.10 (0.07 to 0.12) | 3.92 | +0.37 (0.30 to 0.44) |
| 1 s | 0.44 | +0.03 (0.01 to 0.05) | 4.46 | +0.08 (0.03 to 0.12) |
| 3 s | 0.46 | -0.01 (-0.02 to 0.00) | 4.52 | +0.06 (0.01 to 0.10) |

Its settings hardly matter there (prior 3, 4 or 6 points; 1.6, 2.4 or 3.2 standard errors; 15 or 30
candidates), so it is tested as it was first written.

**Runs.** ENABLE, one thread each, full games, no history, played to full size, no interim looks.
A is built at the commit that adds this section, B is the default search of `main` at `ed16b49`.

| Run | A | B | Time a move | Pairs | Seed |
|---|---|---|---|---|---|
| `halves-0.1s` | `champion:halve=1` | `champion` | 0.1 s | 8,000 | 9801 |
| `halves-0.3s` | `champion:halve=1` | `champion` | 0.3 s | 8,000 | 9802 |
| `halves-1s` | `champion:halve=1` | `champion` | 1 s | 8,000 | 9803 |
| `halves-1s-for-3s` | `champion:halve=1` | `champion` | A 1 s, B 3 s | 6,000 | 9804 |

With the pair-score SD of 0.311 seen before, 8,000 pairs give a 95% interval of ±0.7 points of
score and 6,000 of ±0.8.

**Rules, fixed now** (score with draws as halves, 95% interval from 10,000 bootstrap resamples of
the pairs, `tools/analyze.py`):

1. `halve=1` becomes the default for searches of up to 1 s of one thread's time if the intervals
   of `halves-0.1s` and `halves-0.3s` both lie entirely above 50% and the lower end of `halves-1s`
   is above 49%. If one of the three fails, the default stays.
2. If the lower end of `halves-1s-for-3s` is above 49%, the page may think a third as long as
   before in its timed searches, with `halve=1`. This says "no more than one point worse", not
   "as strong".

Every result is reported whatever it is. Nothing here says anything about searches longer than 3 s
or about other engines.

### Results of section 15 (22 December 2026): rule 1 is met; short searches are shared out by halves

Three of the four runs are finished, each played to its full size: 48,000 games without an illegal
move or a crash. Logs without the moves of the games: `halves-0.1s.jsonl.gz`,
`halves-0.3s.jsonl.gz`, `halves-1s.jsonl.gz` (the moves are in the runs' own artifacts for 90 days).

| Run | Pairs | Score of `halve=1` (95%) | Elo (95%) | Spread a game (95%) | Rule 1 |
|---|---|---|---|---|---|
| [`halves-0.1s`](https://github.com/TilefishDev/TileFish/actions/runs/51138609006) | 8,000 | **52.38%** (51.69% to 53.08%) | +17 (+12 to +21) | +6.2 (+4.9 to +7.5) | met (above 50%) |
| [`halves-0.3s`](https://github.com/TilefishDev/TileFish/actions/runs/51145347615) | 8,000 | **51.28%** (50.62% to 51.96%) | +9 (+4 to +14) | +3.8 (+2.5 to +5.0) | met (above 50%) |
| [`halves-1s`](https://github.com/TilefishDev/TileFish/actions/runs/51160151693) | 8,000 | 49.99% (49.39% to 50.57%) | 0 (−4 to +4) | +0.4 (−0.6 to +1.5) | met (lower end above 49%) |

**Decision: `halve=1` becomes the default for searches of up to 1 s of one thread's time,** as rule 1
fixed beforehand. It applies where the engine looks for a move to play; hints and reviews, which
show the values of several moves, search as before.

The development positions had pointed the same way and to about the same size: 0.17 points of
winning chance a move in the middle game and 0.68 late in the game at 0.1 s are about 2.9 points of
score a game, and the match gave 2.4.

Time a move at 0.1 s, from 1,500 games of the first run: `halve=1` took 101 ms (median; 95% of its
moves within 102 ms, 99% within 104), the old default 104 ms (119, 130), because it planned its
search in one go from the first few iterations. So the winner had the shorter time. Since then no
batch of a timed search is planned to take more than half of the time left.

**Rule 2: met by the smallest step there is, and not used for now.**
[`halves-1s-for-3s`](https://github.com/TilefishDev/TileFish/actions/runs/51192969772) (12,000 games, no illegal move or
crash; log `halves-1s-for-3s.jsonl.gz`): with 1 s a move `halve=1` scored 49.66% against the old default with 3 s, and lost 1.5
points a game (2.7 to 0.4). The registered interval is 49.00% to 50.33%; unrounded its lower end is 49.004%, the
first possible value above 49%, and with other random numbers for the bootstrap it falls on either side (48.99% to 49.03% in
twelve tries). So thinking a third as long costs about a third of a point of score, at most about one. The rule says that the page
*may* think 1 s instead of 3; its levels stay as they are until section 18 has shown what 3 s can give.

## 16. Against the current versions of four other engines at 0.1, 0.3 and 1 second a move (registered 23 December 2026, before any game)

**Question.** Is Tilefish, with the short search that section 15 made its default, stronger than the
other engines people can get, when both have a second or less for a move? The matches of October
(sections 3 to 12) say nothing about it: they were played at 5 to 60 s a move, and since then
MAGPIE has repaired two mistakes in searches cut short by the clock and Macondo 1.0 has a new engine
that is more than twice as fast.

**The engines**, each built from its own source at a pinned commit by `experiment.yml`, on one thread in
every phase of the game, with the settings that the trials of 22 December found strongest at that time a move
(or, where they could not tell, the likeliest by their trend):

| Engine | Commit | 0.1 s | 0.3 s | 1 s |
|---|---|---|---|---|
| Macondo 1.0.8 | `47c8c952c477` | `simming 2 8 leaves=0` | `simming 2 15 leaves=0` | `simming 2 25` |
| MAGPIE, 22 December | `a855897a74b7` | `full pegbag=2 cands=7 -patrollout false` | `sim -patrollout false` | `full` |
| Quackle, 18 December | `1c767ee38227` | `speedy` | `speedy` | `bogowin 45` |
| Wolges, 18 December | `d4c31eff9b3a` | `plan field=15 plies=2 iters=1` | `plan field=30 plies=2 iters=16` | `plan field=60 plies=2 iters=250` |

Tilefish is `9bca82d` with `champion`, its default. How sure the rivals' settings are: MAGPIE's were compared with
others at all three times; Macondo's at 0.1 and 0.3 s, at 1 s they follow the trend; Quackle's at 0.3 s, at 1 s
`bogowin 45` was only ahead of `speedy` within the error; Wolges' at 0.1 s only, at 0.3 and 1 s they are guesses.

**Setup.** CSW24, one thread each, no game history sent to either (so no inference from the opponent's plays). Macondo, MAGPIE
and Quackle play with the leave values their own projects ship today, Tilefish and Wolges with those MAGPIE shipped in October,
which every registered match of Tilefish has used. **2,000 deal pairs a match, twelve matches:** seeds 9805 to 9808
at 0.1 s, 9809 to 9812 at 0.3 s and 9813 to 9816 at 1 s, in the order of the table. With the
pair-score SD of about 0.3 seen before, a match gives a 95% interval of about ±1.3 points of score. No interim
looks; every match is played to full size and reported whatever the outcome. The trials so far (seeds
4000 to 4999, 10 pairs a setting, 100 for a few) only checked that the adapters work; they say nothing about strength.

**Rules, fixed now** (score with draws as halves, 95% interval from 10,000 bootstrap resamples of the pairs,
`tools/analyze.py`):

1. Tilefish is called stronger than an engine at a time a move only if the whole interval lies above 50%, weaker
   only if it lies below, and otherwise level within the interval.
2. "Stronger than every engine tested" at a time a move needs all four intervals above 50%.
3. A match counts if for both engines 95% of the moves are within 105% of the time, and illegal moves, crashes and
   fallbacks to a static move together are fewer than one move in a hundred. One that fails is repaired, played again
   with a fresh seed, and both are reported.
4. Macondo and Wolges stop when their own rule calls the best move settled; in the trials they used 0.55 and 0.59 s
   of a second, Tilefish 0.92. Macondo's rule is a setting (BestBot's own 99%): if Tilefish wins at 0.3 or 1 s, that match is
   played again with `stopcondition=99.9` (seeds 9817 and 9818), and "stronger" stands only if it wins both.
5. Every claim names the version, the setting and the time a move. Wins over settings marked as guesses above are wins
   against those settings, not against the engine at its best.

Nothing here says anything about longer times, several threads, other word lists, or engines not in the table. Crab,
which was first released on 22 December, gets its own section once its adapter is proven.

### Results of section 16 (23 December 2026): stronger than Quackle and Wolges, level with Macondo and MAGPIE

All twelve matches were played to full size, 48,000 games, and pass rule 3. One part of `rivals-wolges-1s` could not fetch
the word list (GitHub answered 504) before its first game and was played again with the same deals and builds. Logs without the moves
of the games: `rivals-ENGINE-TIME.jsonl.gz` (the moves are in the runs' own artifacts for 90 days).

Tilefish's score (95%, bootstrap over 2,000 deal pairs) and points a game:

| Engine | 0.1 s | 0.3 s | 1 s |
|---|---|---|---|
| Macondo 1.0.8 | [50.99%](https://github.com/TilefishDev/TileFish/actions/runs/51213312002) (49.59 to 52.35), +3.0 | [49.68%](https://github.com/TilefishDev/TileFish/actions/runs/51213317685) (48.30 to 51.00), +2.4 | [50.76%](https://github.com/TilefishDev/TileFish/actions/runs/51213323584) (49.54 to 51.94), +4.0 |
| MAGPIE, 22 December | [48.84%](https://github.com/TilefishDev/TileFish/actions/runs/51213329628) (47.46 to 50.21), −1.2 | [49.36%](https://github.com/TilefishDev/TileFish/actions/runs/51213335488) (48.14 to 50.64), −0.3 | [49.28%](https://github.com/TilefishDev/TileFish/actions/runs/51213342768) (48.02 to 50.54), +1.2 |
| Quackle, 18 December | **[56.41%](https://github.com/TilefishDev/TileFish/actions/runs/51206012914)** (55.01 to 57.79), +10.0 | **[57.25%](https://github.com/TilefishDev/TileFish/actions/runs/51206020180)** (55.83 to 58.64), +12.8 | **[54.75%](https://github.com/TilefishDev/TileFish/actions/runs/51206026223)** (53.36 to 56.14), +13.9 |
| Wolges, 18 December | **[52.12%](https://github.com/TilefishDev/TileFish/actions/runs/51206032490)** (50.72 to 53.52), +7.5 | **[52.01%](https://github.com/TilefishDev/TileFish/actions/runs/51206038538)** (50.74 to 53.29), +9.1 | **[51.26%](https://github.com/TilefishDev/TileFish/actions/runs/51206044413)** (50.01 to 52.50), +6.5 |

**Verdict under the rules.** Bold: stronger than that engine with that setting at that time a move. Against **Macondo 1.0.8 and MAGPIE Tilefish is
level within the interval at all three times**; "stronger than every engine tested" may not be said at any of them. Rule 4 did not come
up, because no match against Macondo was won. Wolges' settings at 0.3 and 1 s were guesses, so those are wins against
the setting; the one at 1 s is won by the smallest step there is (the lower end is one step of 0.0125 above 50%), and other random numbers for
the bootstrap could put it on the line.

**Time a move**, mean in ms, of 100, 300 and 1,000: Tilefish 94, 278 and 915; Macondo 86, 231 and 573; MAGPIE 92, 273 and 901; Quackle 8, 10
and 848 (`speedy` hardly searches before the endgame); Wolges 79, 220 and 624. 95% of every engine's moves were within 103% of the time. Fallbacks to a static move: at most 0.32% of an engine's moves; no illegal move.

**Where Tilefish stands against MAGPIE.** At 0.1 s MAGPIE plays 1.5 to 1.7 times as many simulations a second, on the same machine, and visits
twice as many endgame positions. At 1 s it uses its slower evaluation of the board in them, plays about as many as Tilefish, and is
as strong. Tilefish wins 6 to 8 points a game in the turns with 1 to 7 tiles in the bag and loses 6 to 9 once it is
empty; against Macondo it is +5 and −4 to −5. So speed, the endgame and the evaluation at the end of a simulation are where to look next.

## 17. Against Crab at 0.1, 0.3 and 1 second a move (registered 23 December 2026, before any game)

**Question.** The same as in section 16, for a fifth engine: Crab (`52e998af7a`, version 0.1.1, first released on
22 December), its CPU engine, driven over the open protocol SIU by `tools/siu_bot.py`.

**Setup.** As in section 16, with Crab's setting `bayesian:3` at all three times: its authors' default, which weighs the racks
the opponent may hold by what it played. It needs the game so far, so Crab is sent the history; Tilefish, as in every registered
match, is not. In trials that setting beat Crab's other one at 0.1 s (53.9% ± 3.1 over 400 pairs); at 0.3 and 1 s
the two were not told apart. Both engines use MAGPIE's leave values of October. **2,000 deal pairs a match, seeds 9819 (0.1 s),
9820 (0.3 s) and 9821 (1 s)**, no interim looks, everything reported.

**What is known before.** Against the Tilefish of before section 15, at 0.1 s and 100 pairs each, Crab scored
53.2% ± 6.2 with this setting and 48.0% ± 5.9 with the other: too few games to say who is stronger.

**Rules.** Rules 1, 3 and 5 of section 16. "Stronger than every engine tested" at a time a move now needs all
five intervals above 50%.

**Limits.** Crab's formulas for winning chances were fitted on NWL23 and its net for racks does not know CSW24, so it may do
better on that list; its published results are those of its engine for NVIDIA cards, which is not tested here.

### Results of section 17 (23 December 2026): stronger than Crab at all three times

6,000 deal pairs, 12,000 games, none with an illegal move; rule 3 is met (Crab used 85, 254 and 868 ms a move, and fell back to a static move twice).

| Time a move | Tilefish's score (95%) | Points a game (95%) |
|---|---|---|
| 0.1 s | **[51.70%](https://github.com/TilefishDev/TileFish/actions/runs/51228873216)** (50.32 to 53.10) | +13.8 (+10.9 to +16.6) |
| 0.3 s | **[52.29%](https://github.com/TilefishDev/TileFish/actions/runs/51228878506)** (50.88 to 53.69) | +15.1 (+12.3 to +17.9) |
| 1 s | **[51.95%](https://github.com/TilefishDev/TileFish/actions/runs/51228884473)** (50.55 to 53.29) | +18.3 (+15.5 to +21.2) |

Tilefish `9bca82d` is stronger than Crab 0.1.1's CPU engine (`52e998af7a`, `bayesian:3`) on CSW24 at these times. The limits above stand.

## 18. Longer searches: halves, four plies, and playing out from 13 tiles (registered 23 December 2026, before any game)

**Why.** Section 15 changed only searches of up to a second. The page's levels think for 3 and 10 seconds. On
development positions a search of 3 s or more gains from looking four plies ahead instead of two once its
time is shared out by halves, which sections 1 and 10 could not find because they shared it as the default does; and late in
the game from playing out to the end earlier than at 7 tiles in the bag.

**What development positions say**, in points of winning chance a move (95%):

| Comparison on the same positions | Tiles in the bag | Gain |
|---|---|---|
| 3 s: `halve=1,plies=4` less the default | 8 to 86 | +0.08 (0.05 to 0.10) |
| 6 s: the same | 8 to 86 | +0.08; six plies no better than four |
| 3 s, both by halves: played out to the end less four plies | 8 to 9 | +0.23 (0.11 to 0.34) |
| | 10 to 11 | +0.40 (0.24 to 0.56) |
| | 12 to 13 | +0.20 (0.05 to 0.35) |
| | 14 to 16 | +0.05 (-0.03 to 0.14) |

(The last four rows: 3,900 ENABLE positions with 8 to 24 tiles in the bag, seed 700004, run 51142171921, of which 14 of 16 parts were
played.) Over a game that is about one point of score in a hundred.

**Runs.** Tilefish `9bca82d` with `champion:halve=1,plies=4,playout=13` against the same build with `champion`,
CSW24, one thread, no history:

| Run | Time a move | Pairs | Seed |
|---|---|---|---|
| `long-3s` | 3 s | 8,000 | 9822 |
| `long-10s` | 10 s | 3,000 | 9823 |

With a pair-score SD of 0.30 the 95% intervals are ±0.7 and ±1.1 points of score.

**Rules, fixed now** (score with draws as halves, 95% interval from 10,000 bootstrap resamples of the pairs):

1. The setting becomes the default for searches of 3 s and more of one thread's time if the interval of `long-3s` lies entirely
   above 50% and the lower end of `long-10s` is above 49%.
2. If `long-3s` passes and `long-10s` does not, it becomes the default from 3 s to less than 10 s. If `long-3s` fails, nothing changes.

No interim looks; both are played to full size and reported. Nothing here says anything about searches between one and three
seconds, about four threads, or about other engines.

### Results of section 18 (23 December 2026): rule 1 is met; from 3 s a search looks four plies ahead, by halves

Both matches were played to full size, 22,000 games, without an illegal move, a crash or a fallback; no move took more than 105%
of its time. Logs without the moves of the games: `long-3s.jsonl.gz`, `long-10s.jsonl.gz`.

| Run | Games | Score (95%) | Points a game (95%) |
|---|---|---|---|
| [`long-3s`](https://github.com/TilefishDev/TileFish/actions/runs/51229186210) | 16,000 | **50.76%** (50.11 to 51.40) | +0.6 (−0.6 to +1.8) |
| [`long-10s`](https://github.com/TilefishDev/TileFish/actions/runs/51294235238) | 6,000 | 50.92% (49.91 to 51.92) | +0.7 (−1.1 to +2.6) |

The interval of `long-3s` lies above 50% and the lower end of `long-10s` above 49%, so `halve=1,plies=4,playout=13` becomes the default for
searches of 3 s and more of one thread's time. The gain is small, about three quarters of a point of score, and comes from the last third
of the game: with 1 to 7 tiles in the bag it makes 1.6 points a game more, with 8 to 19 it gives up 0.9 of them. At 10 s alone
it is not proven (the interval holds 50%); there the rule asked only that it does no harm.

## 19. What the faster search is worth in games (registered 23 December 2026, before any game)

**Why.** The search for the best play was rewritten in December 2026 (pull request #79): the same plays, found 2.6 to 3.8 times
as fast. With a fixed amount of work nothing changes, so nothing here decides whether it is used; with a fixed time the
engine now sees more deals, and this measures what they are worth.

**What development positions say.** In 19,915 positions of 900 games between static players (`tools/duels.cpp`, seed 720001, no match
games) the moves of both versions were valued on the same deals. If the gains of a game's turns simply add up, the
faster search wins this many points of a hundred more (95%): **+1.45 ± 0.26 at 0.1 s a move, +0.62 ± 0.22 at 0.3 s and
+0.27 ± 0.15 at 1 s.** These are the predictions that the matches test.

**Runs.** A is the engine at the commit that adds this section, B is `main` at `921c24e`, the version before; both `champion`,
CSW24, one thread each, no history, played to full size, no interim looks.

| Run | Time a move | Pairs | Seed |
|---|---|---|---|
| `faster-0.1s` | 0.1 s | 8,000 | 9824 |
| `faster-0.3s` | 0.3 s | 8,000 | 9825 |
| `faster-1s` | 1 s | 4,000 | 9826 |

With a pair-score SD of 0.30 the 95% intervals are ±0.7, ±0.7 and ±0.9 points of score.

**Rule, fixed now** (score with draws as halves, 95% interval from 10,000 bootstrap resamples of the pairs, `tools/analyze.py`):
the faster search is called stronger at a time a move only if the whole interval lies above 50%, and otherwise the result is
"not told apart at this time". At 1 s the predicted gain is smaller than the interval, so that match can hardly
prove it. All three are reported whatever they show.

### Results of section 19 (23 December 2026): stronger at 0.1 and 0.3 s, not told apart at 1 s

All three matches were played to full size, 40,000 games and 914,584 moves, without an illegal move, a crash or a fallback. The longest move
passed 105% of its time in 1,017 games at 0.1 s, 205 at 0.3 s and 12 at 1 s, about as often for either side. Logs without the moves of the games: `faster-0.1s.jsonl.gz`, `faster-0.3s.jsonl.gz`,
`faster-1s.jsonl.gz`. The match at 1 s was started once before and stopped before its first game, to free machines.

| Run | Games | Score (95%) | Predicted | Points a game (95%) |
|---|---|---|---|---|
| [`faster-0.1s`](https://github.com/TilefishDev/TileFish/actions/runs/51407279648) | 16,000 | **51.07%** (50.38 to 51.74) | 51.45 | +1.5 (+0.2 to +2.8) |
| [`faster-0.3s`](https://github.com/TilefishDev/TileFish/actions/runs/51407287713) | 16,000 | **50.71%** (50.07 to 51.35) | 50.62 | +1.4 (+0.2 to +2.6) |
| [`faster-1s`](https://github.com/TilefishDev/TileFish/actions/runs/51410920579) | 8,000 | 49.80% (49.01 to 50.58) | 50.27 | -0.4 (-1.9 to +1.0) |

By the rule fixed beforehand the faster search is stronger at 0.1 and 0.3 s a move, and at 1 s the two are not told apart. Every
prediction lies inside its interval.

## 20. The new endgame solver (registered 23 December 2026, before any game)

**Why.** The endgame solver was rewritten (`docs/HANDOVER.md`). On 2,290 endgames of games between static players, against the
exact best move, it gives away 0.04 points a turn at 0.1 s instead of 0.84, and 0.04% of winning chance instead of 0.42%. With
1.27 turns a player and game after the bag is empty, that predicts **+0.5 points of score in a hundred at 0.1 s, +0.2 at 0.3 s and
+0.1 at 1 s** in whole games.

**Runs.** A is the engine at the commit that adds this section, B is the same engine with the solver before (`9c1702e`, pull
request #79); both `champion`, CSW24, one thread each, no history, no interim looks. So small a gain drowns in the
luck of a whole game, so in three of the four matches a static Tilefish plays both seats until the bag is empty and the engines
play the endgame only, each from both sides.

| Run | From | Time a move | Pairs | Seed |
|---|---|---|---|---|
| `endgame-only-0.1s` | bag empty | 0.1 s | 8,000 | 9827 |
| `endgame-only-0.3s` | bag empty | 0.3 s | 8,000 | 9828 |
| `endgame-only-1s` | bag empty | 1 s | 4,000 | 9829 |
| `endgame-games-0.1s` | the first move | 0.1 s | 16,000 | 9830 |

**Rule, fixed now** (score with draws as halves, 95% interval from 10,000 bootstrap resamples of the pairs, `tools/analyze.py`):
the new solver becomes the default if the intervals of `endgame-only-0.1s` and `endgame-only-0.3s` both lie entirely above 50% and the
lower ends of `endgame-only-1s` and `endgame-games-0.1s` are above 49.5%. Otherwise the old one stays. All four are
reported whatever they show.

### Added at 21:05 on 23 December 2026, before any game of it: `endgame-only-0.1s` again, with the time limit kept

In the first three matches to end, two of the new solver's 40,000 games had a move far over its time, 0.87 and 0.64 s on a limit of
0.1 s. In both the side to move held both blanks and had tens of thousands of plays, and the estimate of each one went through
them all. The solver now finds plays in such a list by their tiles, which gives the same ones, and reads the clock after so much
work instead of after so many steps. On 338 endgames with both blanks from those games it was at most 14 ms late, before up to 1,050 ms.

Without a clock both choose the same moves, so the matches above stand for it. As one more check the first is played again: A is the engine
at the commit that adds this text, B `9c1702e`, 8,000 pairs from an empty bag at 0.1 s, seed 9831. **Rule, fixed now:** the
interval lies entirely above 50%, and no move of A takes more than 0.2 s. If not, the solver does not become the default yet.

### Results of section 20 (23 December 2026): the new solver becomes the default

All five matches were played to full size, 88,000 games, without an illegal move or a crash. Logs without the moves of the games:
`endgame-only-0.1s.jsonl.gz`, `endgame-only-0.3s.jsonl.gz`, `endgame-only-1s.jsonl.gz`, `endgame-games-0.1s.jsonl.gz`, `endgame-again-0.1s.jsonl.gz`.

| Run | Games | Score (95%) | Points a game (95%) | Longest move of A |
|---|---|---|---|---|
| [`endgame-only-0.1s`](https://github.com/TilefishDev/TileFish/actions/runs/51432963100) | 16,000 | **50.35%** (50.26 to 50.45) | +0.9 (+0.8 to +1.0) | 0.87 s |
| [`endgame-only-0.3s`](https://github.com/TilefishDev/TileFish/actions/runs/51432969078) | 16,000 | **50.11%** (50.06 to 50.16) | +0.4 (+0.3 to +0.4) | 0.53 s |
| [`endgame-only-1s`](https://github.com/TilefishDev/TileFish/actions/runs/51432974603) | 8,000 | **50.04%** (50.01 to 50.08) | +0.1 (+0.1 to +0.1) | 1.65 s |
| [`endgame-games-0.1s`](https://github.com/TilefishDev/TileFish/actions/runs/51432979855) | 32,000 | 50.10% (49.63 to 50.56) | +1.0 (+0.2 to +1.9) | 1.04 s |
| [`endgame-again-0.1s`](https://github.com/TilefishDev/TileFish/actions/runs/51437560727), time limit kept | 16,000 | **50.38%** (50.29 to 50.48) | +0.9 (+0.9 to +1.0) | 0.12 s |

The gains in the endgame-only matches are smaller than predicted: +0.35, +0.11 and +0.04 points of score instead of +0.5, +0.2 and +0.1.
Why was not looked into.

Six of the new solver's moves took more than twice their 0.1 s, two in the first match and four in the whole games, all from an empty bag; they are
the fault described above, and the match with the time limit kept has none. Both rules are met.

### Added at 21:50 on 23 December 2026, before any game of them: is the new solver on time everywhere?

"Slow" above means more than half a second over. Counted more strictly, as moves later than 1.2 times the limit and 20 ms more, the new solver
was late in 94 of the 32,000 whole games at 0.1 s and the one before in 6. All 95 late moves had a blank that was not on the board yet: 58 with the
bag empty and 37 with one tile in it, where the pre-endgame solver calls the same endgame solver. So it is one cause in two places, and the
repair is in the shared solver; but whole games, and endgames at 0.3 and 1 s, have not been played with it. They are now, with the engine that is to be merged
(`tilefish.cpp` as at `782f87a`) against `9c1702e`, CSW24, one thread, no history, no interim looks:

| Run | From | Time a move | Pairs | Seed |
|---|---|---|---|---|
| `endgame-ontime-games-0.1s` | the first move | 0.1 s | 8,000 | 9844 |
| `endgame-ontime-0.3s` | bag empty | 0.3 s | 2,000 | 9845 |
| `endgame-ontime-1s` | bag empty | 1 s | 2,000 | 9846 |

**Rule, fixed now:** the solver is merged only if in each of the three it is late, by the stricter count, in no more games than the solver before
plus 3 (a machine can stall under either), and no interval of its score lies entirely below 50%.

**Results (23 December 2026): the rule is met in all three.** 24,000 games, no illegal move or crash. Logs without the moves of the games:
`endgame-ontime-games-0.1s.jsonl.gz`, `endgame-ontime-0.3s.jsonl.gz`, `endgame-ontime-1s.jsonl.gz`.

| Run | Games | Score (95%) | Points a game (95%) | Games with a late move, new and before | Longest move, new and before |
|---|---|---|---|---|---|
| [`endgame-ontime-games-0.1s`](https://github.com/TilefishDev/TileFish/actions/runs/51446149501) | 16,000 | 50.77% (50.11 to 51.42) | +1.4 (+0.2 to +2.6) | 1 and 1 | 0.14 and 0.16 s |
| [`endgame-ontime-0.3s`](https://github.com/TilefishDev/TileFish/actions/runs/51446156607) | 4,000 | 50.24% (50.10 to 50.39) | +0.6 (+0.5 to +0.7) | 0 and 0 | 0.32 and 0.37 s |
| [`endgame-ontime-1s`](https://github.com/TilefishDev/TileFish/actions/runs/51446163767) | 4,000 | 50.02% (50.00 to 50.06) | +0.2 (+0.1 to +0.2) | 0 and 0 | 1.01 and 1.05 s |

The one late move of the new engine was in a simulation with 64 tiles in the bag. The 95 late positions, replayed five times at 0.1, 0.3 and 1 s
([run](https://github.com/TilefishDev/TileFish/actions/runs/51446142797)), had 194 late moves in 1,425 with the solver as it was first played, none with the repaired one and none with the one before.
These matches were made to look at the time, not to prove the score: the 32,000 whole games above gave 50.10%, these 16,000 give 50.77%.

## 21. Settings by time: play-outs from 13 tiles, four plies from 0.6 s (registered 23 December 2026, before any game)

**Why.** Section 18 gave the champion's searches of 3 s and more three settings: shared out by halves, four plies, and play-outs to the
end of the game from 13 tiles in the bag instead of 7. The engine is about three times as fast since then (section 19), so
they may pay earlier. On 14,830 moves of 900 development games (seed 720001, `tools/duels.cpp`) the settings below were valued
on the same deals. If the gains of a game's turns simply add up, they win **+0.05 points of score in a hundred at 0.1 s a move,
+0.34 at 0.3 s and +0.77 at 1 s**, nearly all of it with 8 to 16 tiles in the bag.

**The change.** All of the champion's searches for a move to play are shared out by halves and play out to the end from 13 tiles in the
bag; those of 0.6 s and more of one thread's time look four plies ahead. Hints, reviews and the other players are as before.

**Runs.** A is the engine at the commit that adds this section, B the same engine without the change (`782f87a`, with the endgame solver of
section 20); both `champion`, CSW24, one thread each, no history, no interim looks. As the change works late in the game, in
three of the matches a static Tilefish plays both seats until 20 tiles are left in the bag.

| Run | From | Time a move | Pairs | Seed |
|---|---|---|---|---|
| `settings-late-0.1s` | 20 tiles in the bag | 0.1 s | 8,000 | 9832 |
| `settings-late-0.3s` | 20 tiles in the bag | 0.3 s | 16,000 | 9833 |
| `settings-late-1s` | 20 tiles in the bag | 1 s | 8,000 | 9834 |
| `settings-games-1s` | the first move | 1 s | 6,000 | 9835 |

**Rules, fixed now** (score with draws as halves, 95% interval from 10,000 bootstrap resamples of the pairs, `tools/analyze.py`):

1. The settings become the default for searches of 0.6 s and more of one thread's time if the interval of `settings-late-1s` lies entirely
   above 50% and the lower end of `settings-games-1s` is above 49.3%.
2. For shorter searches the play-outs from 13 tiles become the default if `settings-late-0.3s` scores more than 50% with the
   lower end of its interval above 49.8%, and the lower end of `settings-late-0.1s` is above 49.5%. The gain expected there is no larger
   than the interval, so this rule asks for no harm, not for proof, and the text will say so.
3. Whatever fails keeps the settings before. All four are reported whatever they show.

### Results of section 21 (24 December 2026): both rules fail; the settings before stay

All four matches were played to full size, 76,000 games, without an illegal move or a crash. Logs without the moves of the games:
`settings-late-0.1s.jsonl.gz`, `settings-late-0.3s.jsonl.gz`, `settings-late-1s.jsonl.gz`, `settings-games-1s.jsonl.gz`.

| Run | Games | Score (95%) | Points a game (95%) |
|---|---|---|---|
| [`settings-late-0.1s`](https://github.com/TilefishDev/TileFish/actions/runs/51438106439) | 16,000 | **49.65%** (49.31 to 49.99) | -1.2 (-1.7 to -0.7) |
| [`settings-late-0.3s`](https://github.com/TilefishDev/TileFish/actions/runs/51445152860) | 32,000 | 49.95% (49.74 to 50.16) | -0.6 (-0.9 to -0.3) |
| [`settings-late-1s`](https://github.com/TilefishDev/TileFish/actions/runs/51440395358) | 16,000 | 50.21% (49.89 to 50.53) | -0.3 (-0.8 to +0.2) |
| [`settings-games-1s`](https://github.com/TilefishDev/TileFish/actions/runs/51445159478) | 12,000 | 50.60% (49.87 to 51.33) | +0.9 (-0.5 to +2.2) |

Rule 1 asked for an interval of `settings-late-1s` above 50%: it is not. Rule 2 asked for more than 50% at 0.3 s with a lower end above 49.8%, and for a lower end
above 49.5% at 0.1 s: neither holds, and at 0.1 s the settings are weaker. So nothing is changed.

**What it says about the study.** The gains it had added up from single turns, +0.05, +0.34 and +0.77, did not come: over the part of the game where nearly all of them should have been, the matches
gave -0.35, -0.05 and +0.21, and at 0.3 and 1 s the interval leaves the forecast out; the whole games at 1 s, with their wider one, fit both. In this case it promised too much, so its other forecasts, among them those of section 22, are to be read as upper limits.

## 22. The December version against MAGPIE and Macondo (registered 23 December 2026, 21:40, before any game)

**Question.** Section 16 found Tilefish level with Macondo 1.0.8 and MAGPIE at 0.1, 0.3 and 1 s a move. Since then its search for the
best play is about three times as fast (section 19), its endgame solver is new (section 20), and new settings by time are being played (section 21).
Is it stronger than each of the two now?

**Which build counts.** The matches are registered while those of section 21 are still running, with no result of them seen, so that the machines
have work through the night. Tilefish is the commit that adds this section, with `champion`: its settings by time are switched on. All results are
reported for this build whatever section 21 says. If section 21 keeps the settings before at some of these times, the results at those times
stand for this build only and not for Tilefish's default, and the default is played against both engines again with fresh seeds.

**The engines.** The rivals are those of section 16, the same
commits, builds, leave values and settings:

| Engine | Commit | 0.1 s | 0.3 s | 1 s |
|---|---|---|---|---|
| Macondo 1.0.8 | `47c8c952c477` | `simming 2 8 leaves=0` | `simming 2 15 leaves=0` | `simming 2 25` |
| MAGPIE, 22 December | `a855897a74b7` | `full pegbag=2 cands=7 -patrollout false` | `sim -patrollout false` | `full` |

CSW24, one thread each, no game history sent to either.

**Size: 10,000 deal pairs a match, eight matches, 160,000 games.** On 900 development games (seed 720001) the moves of all three engines were valued on
the same deals, Tilefish with these settings but still with the endgame solver before. If the gains of a game's turns simply add up, which nobody has
tested against these engines, it was ahead by this many points of score in a hundred:

| Less | 0.1 s | 0.3 s | 1 s |
|---|---|---|---|
| Macondo (95%) | +1.5 ± 0.4 | +1.1 ± 0.4 | +1.3 ± 0.4 |
| MAGPIE (difference of two such numbers, about ± 0.5) | +0.4 | +0.7 | +1.1 |

The endgame solver adds up to 0.4 at 0.1 s and 0.1 or less at 0.3 and 1 s (section 20). With a pair-score SD of 0.31 a match's interval is ±0.6, so an edge of
1.0 is proven nine times in ten, and one of 0.7 six times in ten.

| Run | Time a move | Seed |
|---|---|---|
| `dec-magpie-0.1s`, `dec-macondo-0.1s` | 0.1 s | 9836, 9837 |
| `dec-magpie-0.3s`, `dec-macondo-0.3s` | 0.3 s | 9838, 9839 |
| `dec-magpie-1s`, `dec-macondo-1s` | 1 s | 9840, 9841 |
| `dec-macondo-0.3s-full`, `dec-macondo-1s-full` | 0.3 s, 1 s | 9842, 9843 |

**Rules, fixed now** (score with draws as halves, 95% interval from 10,000 bootstrap resamples of the pairs, `tools/analyze.py`):

1. Tilefish is called stronger than an engine at a time a move only if the whole interval lies above 50%, weaker only if it lies below,
   and otherwise level within the interval.
2. "Stronger than MAGPIE and Macondo" at a time a move needs both intervals above 50%; "at 0.1 to 1 s" needs all six.
3. A match counts if for both engines 95% of the moves are within 105% of the time, and illegal moves, crashes and fallbacks to a static move together
   are fewer than one move in a hundred. One that fails is repaired, played again with a fresh seed, and both are reported.
4. Macondo stops when its own rule calls the best move settled. So at 0.3 and 1 s it is played a second time, in any case, with
   `stopcondition=99.9` behind its setting (the last row of the table), and "stronger than Macondo" at those times stands only if Tilefish wins both.
5. Every claim names the version, the setting and the time a move.

No interim looks; every match is played to full size and reported whatever the outcome. Nothing here says anything about longer times, several
threads, other word lists or other engines.

### Section 22 changed at 22:45 on 23 December 2026, before any game of it: at 0.1 and 0.3 s the default plays

`settings-late-0.1s` of section 21 is complete: 49.65% (49.31 to 49.99). Its rule 2 asked for a lower end above 49.5%, so it has failed, whatever `settings-late-0.3s`
shows: for searches shorter than 0.6 s the settings before stay. The text above says that the default is then played with fresh seeds. As no game of
the matches at 0.1 and 0.3 s had been played, they are not played with the rejected build at all, but at once with the default: Tilefish at
`ed41f81` (pull request #80, the settings before, the new endgame solver), `champion`. Engines, settings, size and rules are as registered above.

| Run | Time a move | Seed |
|---|---|---|
| `def-magpie-0.1s`, `def-macondo-0.1s` | 0.1 s | 9847, 9848 |
| `def-magpie-0.3s`, `def-macondo-0.3s`, `def-macondo-0.3s-full` | 0.3 s | 9849, 9850, 9851 |

The matches at 1 s stay as they are, with the build of section 21, whose rule 1 for 0.6 s and more is not decided yet. The numbers expected at 0.1 and 0.3 s without the settings
were, against Macondo, +1.5 and +0.7 before the new endgame solver, and against MAGPIE +0.4 and +0.3; so 0.3 s against MAGPIE will hardly be proven.

### And at 23:05, before any game of it: at 1 s too

`settings-late-1s` is complete as well: 50.21% (49.89 to 50.53). Rule 1 of section 21 asked for an interval entirely above 50%, so it has failed, whatever the whole games at 1 s
show, and the settings before stay at every time below 3 s. No game of the three matches at 1 s had been played, so the default (`ed41f81`) plays them too:
`def-magpie-1s` (seed 9852), `def-macondo-1s` (9853) and `def-macondo-1s-full` (9854), else as registered. The gains expected at 1 s without the settings were
+0.5 points of score in a hundred against Macondo and +0.3 against MAGPIE, before the new endgame solver: with 10,000 pairs neither is likely to be proven.

### Added at 01:30 on 24 December 2026, before any game of it: MAGPIE at 0.1 s once more

`def-magpie-0.1s` is complete: 50.61% (50.02 to 51.21), so by rule 1 Tilefish is stronger there. But the lower end is 0.02 above the line, and section 22 asks six
such questions: if all six engines' matches were level, one of them would still look like this about one time in eight, and by luck in either direction one time in four. So the
sentence "stronger than MAGPIE" is not used anywhere outside this file until a second match says the same.

**Run:** `def-magpie-0.1s-again`, the same engines, builds, settings and time a move (Tilefish `ed41f81`, `champion`; MAGPIE `a855897a74b7`, `full pegbag=2 cands=7 -patrollout false`),
20,000 deal pairs, seed 9855. One look, at the end. **Rule, fixed now:** the sentence "stronger than MAGPIE of 22 December at 0.1 s a move on one thread" stands only if the
interval of this match alone lies entirely above 50% and rule 3 is met; it then names both results and how small the margin is. If not, the two are level within the interval.

**What is changed in MAGPIE.** One file, `src/impl/play_chooser.c`, by `tools/magpie_bot_02.patch`: its table for endgame searches takes 4% of the machine's memory instead of 20%, so that
four engines fit side by side; the pre-endgame solver uses that same table instead of making one of its own at every move, which saves it time; and two small functions are
added with which the referee's adapter makes the table before the first move and gives every move its time. Nothing in its search, evaluation or move generation is changed.

### Results of section 22 (24 December 2026): stronger than both at 0.1 s; level with both at 1 s; at 0.3 s not proven

Six of the nine registered matches are complete: 140,000 games without an illegal move or a crash. Logs without the moves of the games: `def-*.jsonl.gz`.

| Run | Games | Score (95%) | Points a game (95%) | Moves within 105% of the time, Tilefish and the other |
|---|---|---|---|---|
| [`def-macondo-0.1s`](https://github.com/TilefishDev/TileFish/actions/runs/51455918546) | 20,000 | **51.89%** (51.29 to 52.50) | +5.3 (+4.2 to +6.4) | 99.86%, 99.79% |
| [`def-magpie-0.1s`](https://github.com/TilefishDev/TileFish/actions/runs/51455913127) | 20,000 | **50.61%** (50.02 to 51.21) | +2.1 (+0.9 to +3.2) | 99.93%, 99.83% |
| [`def-magpie-0.1s-again`](https://github.com/TilefishDev/TileFish/actions/runs/51512190120) | 40,000 | **50.45%** (50.02 to 50.87) | +1.9 (+1.1 to +2.7) | 99.92%, 99.85% |
| [`def-macondo-0.3s-full`](https://github.com/TilefishDev/TileFish/actions/runs/51465121578), Macondo with `stopcondition=99.9` | 20,000 | 50.33% (49.77 to 50.90) | +3.1 (+2.0 to +4.1) | 99.96%, 99.98% |
| [`def-macondo-1s`](https://github.com/TilefishDev/TileFish/actions/runs/51465132583) | 20,000 | 49.99% (49.47 to 50.51) | +1.8 (+0.9 to +2.7) | 99.99%, 99.99% |
| [`def-magpie-1s`](https://github.com/TilefishDev/TileFish/actions/runs/51465126858) | 20,000 | 49.85% (49.30 to 50.41) | +1.3 (+0.3 to +2.3) | 99.99%, 100.00% |

Rule 3 is met in all six: at most 0.3% of an engine's moves were fallbacks to a static move (Macondo at 0.1 s; Tilefish none), and the referee noted four moves of the others as slow.

**What stands.**

- **At 0.1 s a move Tilefish of 23 December (`ed41f81`), `champion`, is stronger than Macondo 1.0.8 and than MAGPIE of 22 December, on one thread with CSW24.** Against Macondo by almost two points of score in a hundred. Against MAGPIE by
  about half a point: 50.61% and, in the match registered to check it, 50.45%. Both lower ends are 50.02%, so it is proven, and it is small.
- At 1 s it is level with both within half a point. Macondo used 0.59 s of its second on average, because it stops when its own rule calls the best move settled.
- At 0.3 s nothing is claimed. "Stronger than Macondo" needed two matches, and the one with `stopcondition=99.9` has 50% inside its interval.
- *Corrected on 24 December 2026, 20:20:* the two lines above said that Macondo thinks to the end of its time with `stopcondition=99.9`. It does not: that is the strictest value of its rule for stopping, and it still
  stops when even that calls the best move settled. In `def-macondo-0.3s-full` it took 0.242 s a move on average, over all its moves.
- In all six Tilefish gains more points than it loses, by 1.3 to 5.3 a game. Wins decide here, not points.

**What was expected and what came.** The forecasts from single turns were +1.5 against Macondo and +0.4 against MAGPIE at 0.1 s, before the new endgame solver, and the matches gave +1.89 and +0.61 and +0.45. At 1 s they were +0.5 and
+0.3, and the matches gave -0.01 and -0.15, with the forecast against Macondo at the upper end of the interval.

**What is missing.** Three matches were not played to the end, to give the machines to sections 23 and 24. `def-magpie-0.3s` and `def-macondo-0.3s` were withdrawn before their first game. `def-macondo-1s-full` was stopped on 24 December at 01:42
with 9 of its 20 parts half played; none of those games was read, and they count for nothing. No claim above depends on them.

## 23. One tile in the bag: more moves, more widely (registered 24 December 2026, 02:05, before any game)

**Why.** With one tile in the bag the pre-endgame solver looked at the 16 best static plays, ranked them by a play-out for every tile that may be drawn, and
searched the first six deeper. On real positions it then stopped after a third of a second of its one, because those six were solved, while the best move
was often not among them. Seven versions were compared on 1,006 positions of games between static players and seven more on another 1,016 (`tools/lab/pegrace.sh`, seeds 730003 and 730004); the
best of them is now in the engine: 40 plays instead of 16; first ranked by the estimates of all replies, which the endgame solver has at hand; 18 of them searched to one
ply, 12 to two and six deeper; the next ones when those are solved; one table and one set of lists for all these endgames; and a value that is not proven counts as a
chance of winning, not as a game won or lost.

**What positions say.** On 522 fresh positions of the same kind (seed 730005, three of six parts of the run) the version in the engine loses, against the best move any version found:
1.01 points of winning chance a turn at 0.1 s instead of 1.42, 0.34 at 0.3 s instead of 0.84, and 0.10 at 1 s instead of 0.69 (the differences: -0.41, -0.70 to -0.07; -0.50,
-0.90 to -0.18; -0.60, -0.92 to -0.29). In a pair from one of these positions each engine has the turn once, so half of that is expected in score: **+0.2, +0.25 and +0.3 points in a hundred.** These
positions are from static games; those of the matches are from real ones, where more is decided already, so it may be less.

**Runs.** A is the engine at the commit that adds this section, B is `main` at `4619537`, the version on the page; both `champion`, CSW24, one thread each, no history,
no interim looks. The first three start from recorded positions with exactly one tile in the bag, each played from both sides:
`experiments/positions-one-tile.jsonl`, 10,000 positions, one from a deal, from the whole games of section 20 (seeds 9830 and 9844), none of which was looked at for this solver.

| Run | From | Time a move | Pairs | Seed |
|---|---|---|---|---|
| `one-tile-0.1s` | one tile in the bag | 0.1 s | 10,000 | 9856 |
| `one-tile-0.3s` | one tile in the bag | 0.3 s | 10,000 | 9857 |
| `one-tile-1s` | one tile in the bag | 1 s | 10,000 | 9858 |
| `one-tile-games-0.3s` | the first move | 0.3 s | 8,000 | 9859 |

**Rule, fixed now** (score with draws as halves, 95% interval from 10,000 bootstrap resamples of the pairs, `tools/analyze.py`): the new solver becomes the default if

1. the intervals of `one-tile-0.3s` and `one-tile-1s` lie entirely above 50%, and the lower end of `one-tile-0.1s` is above 49.9%;
2. the lower end of `one-tile-games-0.3s` is above 49.3%;
3. in none of the four it is late (a move later than 1.2 times the limit and 20 ms more) in more games than B plus 3.

If only 1 s or only 0.3 s passes, nothing is changed and the reason is looked for first. All four are reported whatever they show. In whole games such a turn comes up in 0.4 of
the games, for one side or the other, so there the gain will be too small to show.

### Results of section 23 (24 December 2026): the rule is met; the new solver becomes the default

All four matches were played to full size, 76,000 games, without an illegal move or a crash. Logs without the moves of the games:
`one-tile-0.1s.jsonl.gz`, `one-tile-0.3s.jsonl.gz`, `one-tile-1s.jsonl.gz`, `one-tile-games-0.3s.jsonl.gz`.

| Run | Games | Score (95%) | Points a game (95%) | Games with a late move, new and before |
|---|---|---|---|---|
| [`one-tile-0.1s`](https://github.com/TilefishDev/TileFish/actions/runs/51488077545) | 20,000 | **50.27%** (50.16 to 50.38) | +0.4 (+0.3 to +0.5) | 0 and 1 |
| [`one-tile-0.3s`](https://github.com/TilefishDev/TileFish/actions/runs/51488082945) | 20,000 | **50.25%** (50.14 to 50.36) | +0.3 (+0.2 to +0.4) | 0 and 0 |
| [`one-tile-1s`](https://github.com/TilefishDev/TileFish/actions/runs/51488088594) | 20,000 | **50.34%** (50.24 to 50.46) | +0.3 (+0.2 to +0.4) | 0 and 0 |
| [`one-tile-games-0.3s`](https://github.com/TilefishDev/TileFish/actions/runs/51488093776), whole games | 16,000 | 50.60% (50.00 to 51.19) | +1.7 (+0.6 to +2.7) | 0 and 0 |

**How much it is.** The positions had promised +0.2, +0.25 and +0.3 points of score in a hundred, and the matches gave +0.27, +0.25 and +0.34. These are games that begin with one tile in the bag. Over whole
games such a turn comes up in 0.4 of them, so there it is worth about a tenth of a point in a hundred, which no match of this size can show. The 50.60% of the whole games is more than that and its interval is ±0.6, so most of it is luck; it says that nothing was broken.

At 1 s the new solver uses 0.34 s a move on average and the one before 0.17 s: the one before stopped when its six leaders were solved, this one goes on to the next plays.

**The self-test** holds three positions of real games with one tile in the bag. The solver before finds the best move in none of them and a version with 16 plays instead of 40 in one, so both are noticed. A version
that searches only six plays to one and two plies, instead of 18 and 12, finds all three: that part of the change is not covered by the self-test, only by the study.

## 24. Few tiles in the bag: what a play leaves in it (registered 24 December 2026, 06:15, before any game)

**Why.** A study asked what the engine loses in the turns with 2 to 7 tiles in the bag (`tools/lab/late.cpp` on the branch `late-moves`): its choice against
the best move that a slow judge finds, both valued on fresh deals, with both sides simulating at every turn and the endgames searched by the solver. At 1 s a
move it loses 1.8 points of winning chance a turn (1.5 to 2.1; 1,307 judged turns, seed 740020), and 1.6 with six times the time and 100 plays. There are about 0.75 such turns a
game for each side. In more than half of the loss the best move was not among the 30 plays the engine looks at, and in nearly half the engine emptied the bag where it should not have.

Static equity, which chooses those 30, is score and leave value. It does not know how many tiles a play leaves in the bag. MAGPIE and Macondo both have a term for that.

**The change.** With 2 to 7 tiles in the bag, the plays to be simulated are ordered by static equity plus a number of points for the tiles left in the bag:

| Left in the bag | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
|---|---|---|---|---|---|---|---|---|
| Points | -11 | 10 | 10.5 | 7 | 1.5 | -2 | -5 | -1 |

They come from 1,150 turns of simulated games (seed 740040), where every play's mean result with exact endgames was compared with its static equity: a least-squares fit with a level of its own
for every turn, between the fit to all plays and that to the plays within 15 points of the best, rounded. Only differences count. The play-outs stay as they are: with the table in them too the engine chose worse moves.

**What the study says.** On 507 judged turns of other games (seed 740030) this version loses 1.28 points of winning chance a turn at 1 s instead of 2.03, a gain of
**0.76 (0.41 to 1.12)**, and gains 1.9 points of score a turn (1.2 to 2.6). It is the best of ten variants tried there, so that number is a little too high. At 0.1 and 0.3 s it has not been judged when this is written.

**Runs.** A is the engine at the commit that adds this section, B the one it is built on (`47b4b95`, pull request #84, with the one-tile solver); both `champion`, CSW24, one
thread each, no history, no interim looks. The first three start from recorded positions with 2 to 7 tiles in the bag, each played from both sides:
`experiments/positions-few-tiles.jsonl`, 10,000 positions, one from a deal, from two matches of section 22 (seeds 9847 and 9851), none of which was looked at for this change.

| Run | From | Time a move | Pairs | Seed |
|---|---|---|---|---|
| `few-tiles-0.1s` | 2 to 7 tiles in the bag | 0.1 s | 10,000 | 9860 |
| `few-tiles-0.3s` | 2 to 7 tiles in the bag | 0.3 s | 10,000 | 9861 |
| `few-tiles-1s` | 2 to 7 tiles in the bag | 1 s | 10,000 | 9862 |
| `few-tiles-games-0.3s` | the first move | 0.3 s | 8,000 | 9863 |

**Rule, fixed now** (score with draws as halves, 95% interval from 10,000 bootstrap resamples of the pairs, `tools/analyze.py`): the table becomes the default if

1. the intervals of `few-tiles-0.3s` and `few-tiles-1s` lie entirely above 50%, and the lower end of `few-tiles-0.1s` is above 49.8%;
2. the lower end of `few-tiles-games-0.3s` is above 49.3%;
3. in none of the four it is late (a move later than 1.2 times the limit and 20 ms more) in more games than B plus 3.

Otherwise nothing is changed now. All four are reported whatever they show. If the study is right, the first three gain half a point to a point of score in a hundred, and whole games about half a point, less than their interval.

### Results of section 24 (24 December 2026): the rule is not met; nothing changes

All four matches were played to full size, 76,000 games, without an illegal move or a crash. Logs without the moves of the games:
`few-tiles-0.1s.jsonl.gz`, `few-tiles-0.3s.jsonl.gz`, `few-tiles-1s.jsonl.gz`, `few-tiles-games-0.3s.jsonl.gz`.

| Run | Games | Score (95%) | Points a game (95%) | Games with a late move, with the table and without |
|---|---|---|---|---|
| [`few-tiles-0.1s`](https://github.com/TilefishDev/TileFish/actions/runs/51524947339) | 20,000 | 50.07% (49.84 to 50.29) | +0.9 (+0.7 to +1.2) | 0 and 0 |
| [`few-tiles-0.3s`](https://github.com/TilefishDev/TileFish/actions/runs/51524935488) | 20,000 | 50.04% (49.84 to 50.25) | +0.7 (+0.4 to +0.9) | 0 and 0 |
| [`few-tiles-1s`](https://github.com/TilefishDev/TileFish/actions/runs/51524941418) | 20,000 | 50.15% (49.96 to 50.34) | +0.7 (+0.5 to +1.0) | 0 and 0 |
| [`few-tiles-games-0.3s`](https://github.com/TilefishDev/TileFish/actions/runs/51524953443), whole games | 16,000 | 50.67% (50.08 to 51.26) | +1.8 (+0.7 to +2.8) | 0 and 0 |

Condition 1 fails: 50% lies inside the intervals at 0.3 s and at 1 s. The table is not in the engine; it stays on the branch `late-bag` (`2202aee`).

**The whole games** gave 50.67%, with 50% just outside the interval, and that does not change the decision, which needed the matches from the recorded positions. The table acts only in turns with 2 to 7 tiles in the bag. Nearly every whole game
passes through them, as the games from the positions do, so about the same gain is to be expected in both. The matches from positions measure it about three times as exactly (0.2 points either way instead of 0.6), and they say about a tenth of a point.
Most of the 0.67 is therefore luck, as most of the 50.60% in section 23 was.

**Why the study promised more.** It had named the best of ten variants on the same 507 turns that chose it: 0.76 points of winning chance a turn. On 641 judged turns of new games (seed 740050)
the same table gained 0.28 (-0.04 to 0.68) a turn. The matches agree with that smaller number, not with the first one. The gain in points of score is real in all three matches
from recorded positions, and it does not turn into wins. A number from the turns that chose a variant is not evidence for it; the next change is to be judged on fresh turns before a match is registered.

**What stays open.** On all fresh turns together (2,800 games) the engine as it is loses 1.42 points of winning chance (1.29 to 1.55) a game and player with 2 to 7 tiles in the bag, at 1 s and at 0.3 s alike.
An order of the plays by what they leave in the bag does not recover it.

## 25. Play-outs from 20 tiles in the bag, for searches of 1 to 3 seconds (registered 24 December 2026, 12:26, before any game)

**Why.** Two studies on positions (`tools/lab/late.cpp` on the branch `late-moves`) looked for the turns in which the engine loses winning chance. With 8 to 20 tiles in the bag it
loses 0.68 points a game and player at 1 s (0.55 to 0.81; 3,552 games, seed 740061), and as much at 0.3 s; its long search (6 s and 100 plays; from 3 s on it looks four plies ahead and plays out
from 13 tiles) loses 0.09. Its choice was compared with that of a slow judge, both valued on 400 fresh deals with both sides simulating at every turn.

Then settings were compared on other games. At 1 s a move, playing out to the end of the game from 20 tiles in the bag instead of 7 gains **0.40 points** of winning chance a game (0.30 to 0.50; 3,592
games, seed 740063) and, on new games again, **0.32** (0.20 to 0.46; 1,976 games, seed 740064). The second number was not used to choose the setting. Four plies on top, 30 tiles instead of 20,
or more plays gain nothing more. At 0.3 s and at 0.1 s nothing gains.

**What speaks against it.** Section 21 tried play-outs from 13 tiles with four plies: 50.21% (49.89 to 50.53) at 1 s where such a study had promised +0.77. The judge here is another one, but the promise is to be read as an upper limit.

**The change.** The champion's searches for a move to play of 1 s and more of one thread's time, up to 3 s, play out to the end from 20 tiles in the bag. Shorter and longer ones, hints, reviews and the other players are as before.

**Runs.** A is the engine at the commit that adds this section, B the one it is built on (`d833117`, on the page since this morning); both `champion`, CSW24, one thread each, no history, no interim looks.
In all but the last a static Tilefish plays both seats until 20 tiles are left in the bag, as in section 21. At 0.3 s nothing is played, because nothing changes there.

| Run | From | Time a move | Pairs | Seed |
|---|---|---|---|---|
| `late-out-1s-a` | 20 tiles in the bag | 1 s | 40,000 | 9864 |
| `late-out-1s-b` | 20 tiles in the bag | 1 s | 40,000 | 9865 |
| `late-out-2s` | 20 tiles in the bag | 2 s | 10,000 | 9866 |
| `late-out-games-1s` | the first move | 1 s | 6,000 | 9867 |

The first two are one match in two halves, so that the machines can be shared with other work: they are counted together, and the first is not looked at before the second has ended.
The other two are played after them, and only if condition 1 is met.

**Rule, fixed now** (score with draws as halves, 95% interval from 10,000 bootstrap resamples of the pairs, `tools/analyze.py`): the change becomes the default if

1. the interval of the two halves of `late-out-1s` together lies entirely above 50%;
2. the lower end of `late-out-2s` is above 49.7%, and the lower end of `late-out-games-1s` is above 49.3%;
3. in none of the matches it is late (a move later than 1.2 times the limit and 20 ms more) in more games than B plus 3.

Condition 2 asks for no harm, not for proof. If only 2 s fails, the change is made for searches of 1 s to less than 2 s, and the text says so. Otherwise nothing is changed. Whatever is played is reported. A gain of 0.2 points in a
hundred shows in the first condition with a chance of about 97 in 100, one of 0.15 with 83 in 100, one of 0.1 with 49 in 100.

### Results of section 25 (25 December 2026): all three conditions are met, and the change is the default

All four matches were played to full size, 192,000 games, without an illegal move or a crash. Logs without the moves of the games: `late-out-*.jsonl.gz`.

| Run | Games | Score (95%) | Points a game (95%) | Games with a late move, new and before |
|---|---|---|---|---|
| `late-out-1s`, both halves ([a](https://github.com/TilefishDev/TileFish/actions/runs/51584686910), [b](https://github.com/TilefishDev/TileFish/actions/runs/51614813554)) | 160,000 | **50.17%** (50.06 to 50.28) | -0.5 (-0.6 to -0.3) | 0 and 0 |
| [`late-out-2s`](https://github.com/TilefishDev/TileFish/actions/runs/51657962100) | 20,000 | 50.18% (49.86 to 50.49) | -0.5 (-0.9 to -0.1) | 0 and 0 |
| [`late-out-games-1s`](https://github.com/TilefishDev/TileFish/actions/runs/51657966344), whole games | 12,000 | 50.17% (49.54 to 50.79) | -0.7 (-1.8 to +0.4) | 0 and 0 |

1. The interval of the two halves together lies above 50%. The first half was not looked at before the second had ended.
2. The lower ends at 2 s and over whole games, 49.86% and 49.54%, are above 49.7% and 49.3%. These two matches show no harm; a gain of their own they do not prove.
3. No move was late on either side.

**What it is worth.** Little, and at 1 s it is proven: 0.17 points in a hundred, where the two studies had promised 0.40 and 0.32. The games are won by a little less, half a point of score: the play-outs to the end
choose for the win, not for the points. It acts only where time times threads lies between 1 s and 3 s, so not at the times the browser version's champion has by default. All matches were played with one thread each;
with several threads and the same product (0.5 s on four, say) it acts too, and that was not measured. Hints are as before. Reviews are not, although the registration says so: `review` and `go SECS include MOVE`
compare two plays as far ahead as a search of that time looks (`App::duel`), so between 1 and 3 s of thread time they play out from 20 tiles, too.

**The engine that has it now is not the one that played.** Between the two came the choice among all moves with 2 to 7 tiles in the bag, the solver and the repair of the memory (sections 26 and 27), which act only
with 7 tiles or fewer. The shared endgame search of section 28, which changes nothing on one thread, came after this comparison. With a clock that counts work instead of time (`tools/lab/same.sh` on the branch `lab-fts`) the two were compared on 307 positions at 1 and at 2 s: the same answer in every number in all 534
with 8 tiles or more, one or none in the bag, other numbers only with 2 to 7. Against the version on the page (`0d8bfb0`), at 0.3, 1 and 3 s, it differs only at 1 s with 8 to 20 tiles, where it chose another move in 39 of 94
positions; one answer among the 100 with more tiles ended one play-out sooner by the rounding of that clock, with the same move ([run](https://github.com/TilefishDev/TileFish/actions/runs/51698719777)).

## 26. Two to seven tiles in the bag: a choice among all legal moves (registered 24 December 2026, 18:20, before any game)

**Why.** With 2 to 7 tiles in the bag the engine loses 1.42 points of winning chance a game and player, at 1 s and at 0.3 s alike (section 24). It simulates the 30 plays of highest static equity,
and static equity wants the bag emptied: in half of what is lost the best move is not among the 30. The table of section 24, which only reorders them, brought nothing.

**The change** (`Simulator::widen`, the option `wide`, on by default). With 2 to 7 tiles in the bag every legal move is played out to the end of the game, all on the same few deals; the better half
goes on to more deals, and so on until three or four are left for the last round, each round with the same share of the time. When there are too many moves for the time, static equity and the number of tiles left in the bag say which
begin. The deals are even: every unseen tile is equally often in every place of the bag, and with 2 or 3 tiles in the bag all deals there are come once before any comes again.
A move is judged by its share of wins, half of it with the final spread taken as uncertain by 12 points, and by a bonus for what play-outs with static moves miss: up to 0.24 of a win in a level
game for tiles left in the bag and 0.044 for each tile played. The bonus was fitted to 2,300 moves which play-outs with a search on every turn had valued, and halved, which did better on others.
It serves the champion's searches for a move to play; hints, reviews and searches of named moves are as before, and so are positions with 8 tiles or more, 1 or none.

**What the bench says.** 3,068 judged turns of 2,800 games (seeds 740010 to 740050, the turns of section 24), the choices among all moves valued on the same deals. The method was made on one half of the games
and then asked on the other: **+0.58** points of winning chance a game at 1 s (0.44 to 0.73) and **+0.60** at 0.3 s (0.45 to 0.74). Points of winning chance lost a turn on both halves, by tiles in the bag:

| | 2 | 3 | 4 | 5 | 6 | 7 | all | a game |
|---|---|---|---|---|---|---|---|---|
| 0.3 s, as before | 2.84 | 2.42 | 2.22 | 1.55 | 1.13 | 0.97 | 1.90 | 1.42 |
| 0.3 s, all moves | 1.49 | 1.43 | 1.12 | 1.15 | 0.75 | 0.86 | 1.15 | 0.86 |
| 1 s, as before | 2.77 | 2.45 | 2.18 | 1.54 | 1.15 | 0.96 | 1.89 | 1.41 |
| 1 s, all moves | 1.51 | 1.36 | 1.05 | 1.05 | 0.79 | 0.73 | 1.10 | 0.82 |

That was the version on the lab's branch (`f222487`). The engine registered here differs in small things: it measures how long a play-out takes instead of assuming it, and a review changed what happens with many threads,
coarse clocks and fixed numbers of iterations. Its own run on the bench has not ended when this is written; it is reported with the results.

In 20,000 trial games at 0.3 s from positions with 2 to 7 tiles in the bag (`experiments/positions-few-tiles.jsonl`, trial seed 8601) the version on the lab's branch scored 50.41% (50.20 to 50.63),
and on the same positions without the bonus 50.08% (49.88 to 50.29): most of the gain comes from the bonus, 0.33 (0.09 to 0.56), and not from looking at more moves.
Those games are not counted here.

**Which searches this section decides.** Those of less than a second of one thread's time. For a second and more a solver for 2 and 3 tiles in the bag is to join the choice (both together scored 50.62%, 50.41 to 50.83,
in 20,000 trial games at 1 s); that version gets a section and matches of its own. Until they are decided, longer searches stay as they are, although the engine registered here makes the choice at every time.

**Runs.** A is the engine at the commit that adds this section, B the one it is built on (`2b52c09`, whose engine is that of v2.2.4); both `champion`, CSW24, one thread each, no interim looks.
The positions are new: `experiments/positions-2-to-7.jsonl`, 19,958 of them, one from a deal, from the match `def-magpie-0.1s-again` of section 22 (seed 9855), which was not used for the change or its trials.
Each is played from both sides, without history. In the whole games both engines are told the moves before and guess from them what the opponent kept, as on the page;
the deals of the play-outs are then drawn from that guess and are not even, which no trial has tried.

| Run | From | History | Time a move | Pairs | Seed |
|---|---|---|---|---|---|
| `wide-0.1s` | 2 to 7 tiles in the bag | no | 0.1 s | 19,952 | 9868 |
| `wide-0.3s` | 2 to 7 tiles in the bag | no | 0.3 s | 19,952 | 9869 |
| `wide-games-0.3s` | the first move | yes, both | 0.3 s | 6,000 | 9872 |

**Rule, fixed now** (score with draws as halves, 95% interval from 10,000 bootstrap resamples of the pairs, `tools/analyze.py`): the choice among all moves becomes the default for these searches if

1. the interval of `wide-0.3s` lies entirely above 50%;
2. the lower end of `wide-0.1s` is above 49.8%, and that of `wide-games-0.3s` is above 49.2%;
3. in none of the three it is late (a move later than 1.2 times the limit and 20 ms more) in more games than B plus 3.

If only 0.1 s fails, the change is made for searches of 0.3 s and more, and the text says so. Otherwise nothing is changed. All three are reported whatever they show.
Condition 2 asks for no harm, not for proof. A gain of 0.3 points in a hundred shows in condition 1 with a chance of about 97 in 100, one of 0.2 with 75 in 100.

### Results of section 26 (24 December 2026): the rule is met; the choice among all moves is the default below a second

All three matches were played to full size, 91,808 games, without an illegal move or a crash. Logs without the moves of the games: `wide-0.1s.jsonl.gz`, `wide-0.3s.jsonl.gz`, `wide-games-0.3s.jsonl.gz`.

| Run | Games | Score (95%) | Points a game (95%) | Games with a late move, new and before |
|---|---|---|---|---|
| [`wide-0.1s`](https://github.com/TilefishDev/TileFish/actions/runs/51642789694) | 39,904 | **50.28%** (50.13 to 50.42) | +0.9 (+0.7 to +1.1) | 1 and 0 |
| [`wide-0.3s`](https://github.com/TilefishDev/TileFish/actions/runs/51642784768) | 39,904 | **50.37%** (50.23 to 50.51) | +0.9 (+0.7 to +1.1) | 0 and 0 |
| [`wide-games-0.3s`](https://github.com/TilefishDev/TileFish/actions/runs/51642794636), whole games with history | 12,000 | 50.23% (49.56 to 50.92) | +0.9 (-0.4 to +2.1) | 0 and 0 |

Condition 1 is met at 0.3 s, and so are conditions 2 and 3: the lower end of the whole games, 49.56%, is above 49.2%. At 0.1 s, where no harm was asked for, the gain is proven too. At 0.3 s it shows with every number of tiles: 50.35% from positions with 2, 50.51% with 3, 50.27, 50.33,
50.37 and 50.40% with 4 to 7.

**The bench, with the engine as registered** ([run](https://github.com/TilefishDev/TileFish/actions/runs/51635695786)), on the 3,068 judged turns, points of winning chance:

| | lost a turn, before | lost a turn, all moves | gained a game (95%) |
|---|---|---|---|
| 0.1 s | 1.97 | 1.31 | 0.50, by the difference of the two |
| 0.3 s | 1.90 | 1.14 | 0.57 (0.46 to 0.68) |
| 1 s | 1.89 | 1.09 | 0.60 (0.49 to 0.71) |
| 3 s | 1.89 | 1.07 | 0.61 (0.50 to 0.72) |

**What the matches make of it.** The bench promised 0.57 at 0.3 s for each player's turns in a game; the match gave 0.37. That is two thirds, more than any forecast before it (section 24: a tenth to a half), as these turns had not chosen the method.

**What it does not say.** Nothing about searches of a second and more, which section 27 decides, and nothing about other engines. Hints and reviews still look at the 30 plays of highest static equity,
so with 2 to 7 tiles in the bag they can call a move a mistake that the engine itself would play.

## 27. Two to seven tiles in the bag at 1 s and more: with a solver (registered 24 December 2026, 21:26, before any game)

**Why.** Section 26 tries a choice among all legal moves with 2 to 7 tiles in the bag, and decides it for searches of less than a second. With more time there is a better way for the smallest bags. With 2, 3 or 4 tiles in the bag
there are only 36, 120 or 330 sets of tiles that it can hold, few enough to ask the endgame solver who wins after each. At 1 s a lab version of both, the solver with 2 and 3 tiles, scored **50.62%** (50.41 to 50.83) against the engine of
today in 20,000 trial games (seed 8603); on the same positions the choice among all moves alone scored 50.31% (50.11 to 50.51), so the solver adds 0.31 (0.11 to 0.50). At 0.3 s the solver added nothing (50.38%, 50.15 to 50.61, against
50.41%, 50.20 to 50.63, without it).

**The change** (`LateSolver`, the option `pre`). In a search for a move to play of a second or more, with 2 or 3 tiles in the bag, and with 4 if there are 3 seconds of one thread's time: every legal move is played out by static play for a few
of the sets of tiles that the bag can hold, the better half for more, down to 24. For these the endgame solver says who wins once the bag is empty; after a move that leaves tiles in the bag the opponent first replies, seeing neither our rack
nor the bag, with the best of up to ten plays by play-outs over the tiles it does not see. The next set always goes to a move for which the choice is still open, and the best few are searched deeper in the end. With more tiles, up to 7, the
choice is that of section 26, and so it is where the solver has nothing to say. Hints, reviews, named moves, searches with a fixed number of iterations and positions with 8 tiles or more are as in section 26.

**What the bench says.** The judged turns of section 26 with 2 to 4 tiles in the bag, points of winning chance lost a turn, one thread:

| | 2 | 3 | 4 |
|---|---|---|---|
| 1 s, v2.2.4 | 2.77 | 2.45 | 2.18 |
| 1 s, all moves (section 26) | 1.50 | 1.32 | 1.03 |
| 1 s, the solver with 2 and 3 tiles | 0.42 | 0.72 | |
| 3 s, v2.2.4 | 2.77 | 2.49 | 2.15 |
| 3 s, all moves (section 26) | 1.50 | 1.35 | 0.92 |
| 3 s, the solver with 2, 3 and 4 tiles | 0.36 | 0.44 | 0.51 |

([run](https://github.com/TilefishDev/TileFish/actions/runs/51664668753), and [that of section 26](https://github.com/TilefishDev/TileFish/actions/runs/51635695786); with 2 and 3 tiles the solver was asked twice, the mean is given.) With 4 tiles the solver was set against the choice among all moves on the same turns, in
[two](https://github.com/TilefishDev/TileFish/actions/runs/51657865890) [runs](https://github.com/TilefishDev/TileFish/actions/runs/51664668753): at 3 s it loses 0.45 less a turn (0.18 to 0.74) in the one and 0.49 (0.25 to 0.78) in the other, at 1 s 0.20 (-0.05 to 0.46) and 0.18 (-0.05 to 0.43). So with 4 tiles it waits for 3 seconds.
All these turns also served to make the solver, so the numbers are hopes, not proof; the matches decide.
The choice with 5 to 7 tiles is that of section 26, whose bench stands there.

**Runs.** A is the engine at the commit that adds this section, B the one before both sections (`2b52c09`, whose engine is that of v2.2.4), so these matches measure the solver and the choice among all moves together. The play-outs from 20
tiles of section 25 are in A too, but act only with 8 tiles or more in the bag, which no position here has. `champion`, CSW24, one thread each, no history, no interim looks. The positions are those of section 26,
`experiments/positions-2-to-7.jsonl`; nothing about this change was chosen from games that begin there.

| Run | From | Time a move | Pairs | Seed |
|---|---|---|---|---|
| `solver-1s` | 2 to 7 tiles in the bag | 1 s | 19,952 | 9870 |
| `solver-3s` | 2 to 7 tiles in the bag | 3 s | 10,000 | 9871 |

**Rule, fixed now** (score with draws as halves, 95% interval from 10,000 bootstrap resamples of the pairs, `tools/analyze.py`): the solver and the choice among all moves become the default for searches of a second and more if

1. the interval of `solver-1s` lies entirely above 50%;
2. the lower end of `solver-3s` is above 49.8%;
3. in neither of the two it is late (a move later than 1.2 times the limit and 20 ms more) in more games than B plus 3.

If only 3 s fails, the change is made for searches from 1 s to less than 3 s, and the text says so. Otherwise nothing is changed for searches of a second and more. Both are reported whatever they show.
Condition 2 asks for no harm, not for proof. A gain of 0.3 points in a hundred shows in condition 1 with a chance of about 97 in 100.

### Results of section 27 (25 December 2026): the rule is met; the solver and the choice among all moves are the default for a second and more

Both matches were played to full size, 59,904 games, without an illegal move or a crash. Logs without the moves of the games: `solver-1s.jsonl.gz`, `solver-3s.jsonl.gz`. (The heading of the section says 21:26; the commit that registers it, `88bcecc`, is of 21:23, and the first game was played after it.)

| Run | Games | Score (95%) | Points a game (95%) | Games with a late move, new and before |
|---|---|---|---|---|
| [`solver-1s`](https://github.com/TilefishDev/TileFish/actions/runs/51669397799) | 39,904 | **50.58%** (50.42 to 50.73) | +0.8 (+0.6 to +1.0) | 0 and 0 |
| [`solver-3s`](https://github.com/TilefishDev/TileFish/actions/runs/51669401875) | 20,000 | **50.78%** (50.56 to 51.00) | +0.9 (+0.7 to +1.2) | 0 and 0 |

At 1 s it shows with every number of tiles: 51.22% from positions with 2, 50.55% with 3, 50.49, 50.62, 50.52 and 50.50% with 4 to 7. The trial games had said 50.62%. At 3 s it is 51.35, 50.48, 50.91, 50.40, 50.82 and 50.93%
with 2 to 7. All three conditions are met.

**What is the default now.** The engine that played has the play-outs of section 25 switched on, the default had them off until that section was decided; since 25 December they are on. They act only with 8 tiles or more in the bag, which no position of these matches has: with a clock that counts
work instead of time (`tools/lab/same.sh` on the branch `lab-fts`) both versions gave the same answer in every number in each of the 111 positions with 2 to 7 tiles, 18 with one and 181 with none that were tried, at 1 and at 3 s ([run](https://github.com/TilefishDev/TileFish/actions/runs/51672038148)).
In the same way the engine was compared with the one that won section 26, at 0.1, 0.3 and 0.9 s and with fixed work: 12,652 answers to 3,163 positions, the same in every number ([run](https://github.com/TilefishDev/TileFish/actions/runs/51671584247)).

## 28. The endgame solver on several threads (registered 25 December 2026, 04:55, before any game)

**Why.** With several threads every thread used to search the whole endgame, and four were slower than one. Now they share out one search (`docs/HANDOVER.md`). On 1,147 endgames with four threads 82.8% are proven in 0.1 s
instead of 77.0%, and 91.0% in 1 s instead of 87.4%; those that both versions prove take 0.49 and 0.36 of the time. On one thread the search is the same, node for node. On 2,294 endgames with up to eight threads every proven value was
that of one thread. With four threads 2.0% of the moves in endgames are other ones at 0.1 s and 2.4% at 1 s, against 0.0 to 0.2% when the version before is compared with itself. The moves are played, so a match decides.

**What can be expected.** Very little in games won. The whole new solver of section 20 brought 0.35 points in a hundred at 0.1 s in games of nothing but endgames; what is left to win is a small part of that. The matches are there to
show that nothing is lost, in the choice of moves or in time.

**Runs.** A is the engine at the commit that adds this section, B the one on the page (`7aa9a44`); both `champion`, CSW24, four threads each on machines with four processors, no history, no interim looks. A static Tilefish plays both
seats until the bag is empty, and the engines play the endgame only, each from both sides, as in section 20. With 1 tile or more in the bag, and with one thread, nothing is changed, so whole games are not played.

| Run | From | Time a move | Threads | Pairs | Seed |
|---|---|---|---|---|---|
| `endgame-threads-0.1s` | bag empty | 0.1 s | 4 | 40,000 | 9873 |
| `endgame-threads-1s` | bag empty | 1 s | 4 | 20,000 | 9874 |

**Rule, fixed now** (score with draws as halves, 95% interval from 10,000 bootstrap resamples of the pairs, `tools/analyze.py`): the shared search becomes the default if

1. in both matches the lower end of the interval is above 49.95%;
2. in both matches the lower end of the interval of the points a game is above -0.05;
3. in neither is it late (a move later than 1.2 times the limit and 20 ms more) in more games than B plus 3.

If one of them fails, every thread searches for itself as before. Condition 1 asks for no harm, not for a gain; an interval that lies entirely above 50% will be reported as a gain, nothing else will. Both are reported whatever they show.

### Results of section 28 (25 December 2026): all three conditions are met, and the shared search becomes the default

Both matches were played to full size, 120,000 games, without an illegal move or a crash. Logs without the moves of the games: `endgame-threads-0.1s.jsonl.gz`, `endgame-threads-1s.jsonl.gz`.

| Run | Games | Score (95%) | Points a game (95%) | Games with a late move, new and before | Games with another move | Pairs with another winner or a draw |
|---|---|---|---|---|---|---|
| [`endgame-threads-0.1s`](https://github.com/TilefishDev/TileFish/actions/runs/51728092939) | 80,000 | **50.013%** (50.005 to 50.022) | +0.030 (+0.026 to +0.034) | 0 and 0 | 4,854 (6.1%) | 16 of 40,000: 14 for the new one, 2 for the old |
| [`endgame-threads-1s`](https://github.com/TilefishDev/TileFish/actions/runs/51728095968) | 40,000 | 50.005% (50.000 to 50.012) | +0.008 (+0.006 to +0.010) | 0 and 0 | 1,992 (5.0%) | 2 of 20,000, both for the new one |

Nothing is lost, in the choice of moves or in time. At 0.1 s the interval lies above 50%, at 1 s it begins at 50%, because only 2 of the 20,000 pairs were decided at all, and neither would be noticed in play: the endgame was played nearly without a mistake before. What several threads
gain is an endgame that is proven more often and sooner. The two games of a pair start from the same position with sides changed, so a game counts as one with another move when the two did not run the same way; the clock
does that now and then with one and the same engine, too. To the 2,294 endgames named above: 2,119 of them were proven in 5 s on one thread as well, and only for these could the values be compared.

### Added at 08:24 on 25 December 2026, before any game of it: `endgame-threads-0.1s` again, with the lock repaired

After these matches one thing in the search on several threads was changed (`9bd31f2`): a thread asks for the lock at the root only when there is news. With both blanks the list there has up to 60,000 moves, nearly all of them skipped,
and the threads queued for the lock at each; at 0.02 s four of them came to 35 to 38 nodes where the version before made 1,800 to 1,900. What is proven is the same (a review compared solves with a plain full search again), but which moves
are played when the time is short can change, and that version has played no match. So the first match is played again: A is the engine at the commit that adds this text, B `7aa9a44`, 40,000 pairs from an empty bag at 0.1 s, four
threads each, CSW24, seed 9875, everything else as above. **Rule, fixed now:** the same three conditions. If one of them fails, the repair is taken back or the shared search does not become the default.

**Result:** all three conditions are met. [`endgame-threads-again-0.1s`](https://github.com/TilefishDev/TileFish/actions/runs/51754871616), 80,000 games: **50.014%** (50.006 to 50.022), +0.031 points a game (+0.027 to +0.035), no late move on either side, another move in 4,646 games (5.8%),
another winner or a draw in 15 of 40,000 pairs. Log: `endgame-threads-again-0.1s.jsonl.gz`. (The commit that registered it, `a831e74`, says 08:35 by mistake; it is of 08:24:44, and the run began at 08:24:51.)

After this match one more line was changed (`26b99c1`): the number under which the solver remembers the choices of tiles was the same for two As as for one blank when there are no other tiles, so that one process that had solved an
endgame with only blanks could call a play proven that is not legal in one with only As. That fault is as old as the solver of section 20. It takes two such endgames in one process, and in 780 other results nothing changed.

## Results recorded automatically

Each run below was recorded by .github/workflows/report.yml when it finished: its pooled
log and the verdict of the rule registered for it before any game. Prose comes later, by hand.

### Recorded automatically: `deep-screen-frozen` (section 10)

Run 37209468373, recorded 2026-10-04 by `tools/report.py`; log `experiments/deep-screen-frozen.jsonl.gz`; 200 of 200 registered deal pairs; run conclusion: success.

```text
experiments/deep-screen-frozen.jsonl.gz: seed 9400, 200 deal pairs
  A's score   51.38% (48.00% to 54.87%)
  A's spread    +5.3 a game (-1.1 to +11.7)
  rule: score > 50.00%: met
  rule: spread > +0.0: met
  decision: PASSES (point estimates, as registered)
```

This leg's condition under section 10's screen rule: **met**. The screen's decision needs the other leg too; it is added when that run is recorded.


### Recorded automatically: `deep-screen-macondo` (section 10)

Run 37209469683, recorded 2026-10-04 by `tools/report.py`; log `experiments/deep-screen-macondo.jsonl.gz`; 200 of 200 registered deal pairs; run conclusion: success.

```text
experiments/deep-screen-macondo.jsonl.gz: seed 9200, 200 deal pairs
  A's score   50.12% (45.62% to 54.62%)
  A's spread   +13.1 a game (+4.8 to +21.4)
  control on the same 200 deal pairs (400 first positions checked identical): score 52.25%
  paired difference, candidate - control: score -2.12 points (-8.12 to +4.00); spread -8.7 (-20.6 to +3.1)
  rule: score >= 52.25%: NOT met
  decision: FAILS (point estimates, as registered)
```

This leg's condition under section 10's screen rule: **not met**. The other leg (`deep-screen-frozen`, recorded earlier) was met, so **the screen FAILS**. The default stays.


### Recorded automatically: `tournament-60s-4t` (section 9)

Run 37208427774, recorded 2026-10-04 by `tools/report.py`; log `experiments/tournament-60s-4t.jsonl.gz`; 408 of 416 registered deal pairs; run conclusion: failure.

```text
experiments/tournament-60s-4t.jsonl.gz: seed 9300, 408 deal pairs
  A's score   48.71% (45.89% to 51.59%)
  A's spread    +3.4 a game (-2.1 to +8.9)
```

```text
run 2026-10-04T14:14:37Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x INTEL(R) XEON(R) PLATINUM 8573C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:36Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x INTEL(R) XEON(R) PLATINUM 8573C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:15:00Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:59Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:15:45Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:15:44Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:14Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x Intel(R) Xeon(R) 6973P-C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:13Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x Intel(R) Xeon(R) 6973P-C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T17:16:59Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T17:16:58Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:08:32Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x Intel(R) Xeon(R) Platinum 8370C CPU @ 2.80GHz; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:08:31Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x Intel(R) Xeon(R) Platinum 8370C CPU @ 2.80GHz; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T17:17:38Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x Intel(R) Xeon(R) Platinum 8370C CPU @ 2.80GHz; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T17:17:37Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x Intel(R) Xeon(R) Platinum 8370C CPU @ 2.80GHz; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T17:19:30Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T17:19:29Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T17:18:57Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T17:18:56Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:37Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:36Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:19Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x Intel(R) Xeon(R) 6973P-C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:18Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x Intel(R) Xeon(R) 6973P-C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:08:51Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:08:50Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:37Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:36Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:08:12Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:08:11Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:07:46Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:07:46Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:52Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:51Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T17:18:01Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T17:18:00Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:08:01Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:08:00Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:07:29Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:07:28Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T17:19:09Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T17:19:08Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:16:22Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:16:21Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:07:37Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x INTEL(R) XEON(R) PLATINUM 8573C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:07:36Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x INTEL(R) XEON(R) PLATINUM 8573C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T17:19:08Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T17:19:07Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:09:27Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:09:26Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:08:30Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:08:29Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:07:13Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:07:11Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:07:54Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:07:53Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:07:05Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:07:04Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:38Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:37Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:08:58Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:08:57Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T17:17:12Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T17:17:10Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:07:48Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:07:47Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:08:59Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:08:58Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:40Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:39Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:26Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:25Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:39Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:38Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:08Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:07Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:52Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:51Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T17:18:38Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T17:18:37Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T17:19:34Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T17:19:33Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T17:17:24Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T17:17:23Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T17:20:06Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T17:20:05Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:08:26Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:08:25Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:07:08Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:07:07Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:34Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:33Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:08:51Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:08:51Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:07:46Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x Intel(R) Xeon(R) 6973P-C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:07:45Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x Intel(R) Xeon(R) 6973P-C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:41Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x INTEL(R) XEON(R) PLATINUM 8573C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:40Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x INTEL(R) XEON(R) PLATINUM 8573C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:14Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x Intel(R) Xeon(R) 6973P-C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:13Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x Intel(R) Xeon(R) 6973P-C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:08:36Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:08:35Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:39Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:38Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
A: 816 games in 408 units (pairs)   W 397  D 1  L 418   match score 397.5 / 816
A's score 48.71%, 95.0% interval 45.89% to 51.54%
standard Elo -9, 95.0% interval -29 to +11
bootstrap over pairs (10000 resamples): score 45.96% to 51.47%, Elo -28 to +10
spread +3.4 points a game, 95.0% interval -2.2 to +8.9
one-sided p (A no better than even) = 0.8140
time a move: A 53.31s (max 60.42s), B 19.94s (max 58.59s); illegal/crash/slow events: 4
```

```text
816 games; decided (A's chance by either's estimate <= 0.01 or >= 0.99) before the end: 535
  A's mean final margin                                +3.4 (  -2.1 to   +8.7)  n= 816  pairs=408
    margin when decided (the final margin if never)    +3.6 (  -0.8 to   +8.1)  n= 816  pairs=408
    points gained after the game was decided           -0.2 (  -3.1 to   +2.5)  n= 816  pairs=408
  decided for A: 267 games, A's score 0.996, points A gained afterwards +22.2 a game
  decided against A: 268 games, A's score 0.002, points A gained afterwards -22.8 a game
  never decided: 281 games, A's score 0.466, mean margin -0.4
A's share of the decisive games by final margin:
  margin   1-10   games   62  A wins   34  B wins   28  A's share 0.548
  margin  11-25   games  103  A wins   46  B wins   57  A's share 0.447
  margin  26-50   games  124  A wins   52  B wins   72  A's share 0.419
  margin  51-100  games  250  A wins  112  B wins  138  A's share 0.448
  margin 101-9999 games  276  A wins  153  B wins  123  A's share 0.554
```

```text
816 games; A's lead when the bag first holds 7 or fewer; the leader's score
  lead 1-40: A converts  67.3% (n=101), B  77.5% (n=120); B minus A +10.2 ( -1.2 to +22.2)
  lead 41-100: A converts  91.4% (n=174), B  95.1% (n=153); B minus A  +3.7 ( -1.4 to  +8.9)
  lead 101-9999: A converts 100.0% (n=134), B 100.0% (n=130); B minus A  +0.0 ( +0.0 to  +0.0)
```

**Incomplete run: not a result under the registered rule** (the rule requires the registered number of deal pairs, played to full size). Shown for the record only.


### Recorded automatically: `infer-screen-frozen` (section 12)

Run 37219855057, recorded 2026-10-04 by `tools/report.py`; log `experiments/infer-screen-frozen.jsonl.gz`; 200 of 200 registered deal pairs; run conclusion: success.

```text
experiments/infer-screen-frozen.jsonl.gz: seed 9500, 200 deal pairs
  A's score   49.12% (45.75% to 52.50%)
  A's spread    +1.5 a game (-4.5 to +7.7)
  rule: score > 50.00%: NOT met
  rule: spread > +0.0: met
  decision: FAILS (point estimates, as registered)
```

This leg's condition under section 12's screen rule: **not met**. The screen's decision needs the other leg too; it is added when that run is recorded.


### Recorded automatically: `infer-screen-macondo` (section 12)

Run 37219857657, recorded 2026-10-04 by `tools/report.py`; log `experiments/infer-screen-macondo.jsonl.gz`; 200 of 200 registered deal pairs; run conclusion: success.

```text
experiments/infer-screen-macondo.jsonl.gz: seed 9200, 200 deal pairs
  A's score   49.88% (45.12% to 54.75%)
  A's spread   +18.0 a game (+8.5 to +28.0)
  control on the same 200 deal pairs (400 first positions checked identical): score 52.25%
  paired difference, candidate - control: score -2.38 points (-8.38 to +3.75); spread -3.8 (-16.8 to +9.2)
  rule: score >= 52.25%: NOT met
  decision: FAILS (point estimates, as registered)
```

This leg's condition under section 12's screen rule: **not met**. The other leg (`infer-screen-frozen`, recorded earlier) was not met, so **the screen FAILS**. The default stays.


### Recorded automatically: `tournament-60s-4t` (section 9)

Run 37208427774, recorded 2026-10-06 by `tools/report.py`; log `experiments/tournament-60s-4t.jsonl.gz`; 416 of 416 registered deal pairs; run conclusion: success.

```text
experiments/tournament-60s-4t.jsonl.gz: seed 9300, 416 deal pairs
  A's score   48.62% (45.79% to 51.44%)
  A's spread    +3.2 a game (-2.3 to +8.7)
```

```text
run 2026-10-04T14:14:37Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x INTEL(R) XEON(R) PLATINUM 8573C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:36Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x INTEL(R) XEON(R) PLATINUM 8573C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:15:00Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:59Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:15:45Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:15:44Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:14Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x Intel(R) Xeon(R) 6973P-C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:13Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x Intel(R) Xeon(R) 6973P-C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T17:16:59Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T17:16:58Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:08:32Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x Intel(R) Xeon(R) Platinum 8370C CPU @ 2.80GHz; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:08:31Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x Intel(R) Xeon(R) Platinum 8370C CPU @ 2.80GHz; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T17:17:38Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x Intel(R) Xeon(R) Platinum 8370C CPU @ 2.80GHz; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T17:17:37Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x Intel(R) Xeon(R) Platinum 8370C CPU @ 2.80GHz; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T17:19:30Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T17:19:29Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T17:18:57Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T17:18:56Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:37Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:36Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:19Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x Intel(R) Xeon(R) 6973P-C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:18Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x Intel(R) Xeon(R) 6973P-C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:08:51Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:08:50Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:37Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:36Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:08:12Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:08:11Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:07:46Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:07:46Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:52Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:51Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T17:18:01Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T17:18:00Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:08:01Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:08:00Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:07:29Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:07:28Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T17:19:09Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T17:19:08Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:16:22Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:16:21Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:07:37Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x INTEL(R) XEON(R) PLATINUM 8573C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:07:36Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x INTEL(R) XEON(R) PLATINUM 8573C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T17:19:08Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T17:19:07Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:09:27Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:09:26Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:08:30Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:08:29Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:07:13Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:07:11Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:07:54Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:07:53Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:07:05Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:07:04Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:38Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:37Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:08:58Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:08:57Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-05T21:17:57Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-05T21:17:56Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T17:17:12Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T17:17:10Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:07:48Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:07:47Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:08:59Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:08:58Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:40Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:39Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:26Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:25Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:39Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:38Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:08Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:07Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:52Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:51Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T17:18:38Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T17:18:37Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T17:19:34Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T17:19:33Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T17:17:24Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T17:17:23Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T17:20:06Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T17:20:05Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:08:26Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:08:25Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:07:08Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:07:07Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:34Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:33Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V74 80-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:08:51Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:08:51Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 9V45 96-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:07:46Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x Intel(R) Xeon(R) 6973P-C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:07:45Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x Intel(R) Xeon(R) 6973P-C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:41Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x INTEL(R) XEON(R) PLATINUM 8573C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:40Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x INTEL(R) XEON(R) PLATINUM 8573C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:14Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x Intel(R) Xeon(R) 6973P-C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:13Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x Intel(R) Xeon(R) 6973P-C; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T16:08:36Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T16:08:35Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
run 2026-10-04T14:14:39Z: A (proto:./tf_a --lexicon CSW24.kwg --threads 4 --quiet) vs B (proto:~/macondo/bin/macondo_bot ~/macondo-data CSW24 4 simming 5), 60000 ms/move, seed 9300, CSW24.txt sha256 4200a40a888042ac
  a_info: engine: Tilefish | commit: 10deb30dd0a81d98836c7447d7c23dd0d99de54d (10deb30) | setting: champion:iters=100000000 | toolchain: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0, -O3 -march=native | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
  b_info: engine: Macondo | commit: 14c080b576080ab38d090bfd238a83092f7f59d3 | tracked files changed: 1 (threads.patch) | toolchain: go version go1.26.1 linux/amd64 | built: 2026-10-04T14:14:38Z | settings: BestBot settings from cmd/lambda (bot type and MinSimPlies 5; bot and plies can be overridden on the command line); endgame table 4% of RAM | bot and plies: simming 5 | data: Macondo's strategy and letterdistributions; CSW24.kwg/.klv2 from get-lexicon | cpu: 4 x AMD EPYC 7763 64-Core Processor; Thread(s) per core: 2;Core(s) per socket: 2;Socket(s): 1
A: 832 games in 416 units (pairs)   W 404  D 1  L 427   match score 404.5 / 832
A's score 48.62%, 95.0% interval 45.82% to 51.42%
standard Elo -10, 95.0% interval -29 to +10
bootstrap over pairs (10000 resamples): score 45.79% to 51.44%, Elo -29 to +10
spread +3.2 points a game, 95.0% interval -2.2 to +8.7
one-sided p (A no better than even) = 0.8334
time a move: A 53.27s (max 60.42s), B 20.00s (max 58.59s); illegal/crash/slow events: 4
```

```text
832 games; decided (A's chance by either's estimate <= 0.01 or >= 0.99) before the end: 545
  A's mean final margin                                +3.2 (  -2.4 to   +8.8)  n= 832  pairs=416
    margin when decided (the final margin if never)    +3.7 (  -0.6 to   +8.3)  n= 832  pairs=416
    points gained after the game was decided           -0.5 (  -3.5 to   +2.2)  n= 832  pairs=416
  decided for A: 271 games, A's score 0.996, points A gained afterwards +22.0 a game
  decided against A: 274 games, A's score 0.002, points A gained afterwards -23.3 a game
  never decided: 287 games, A's score 0.467, mean margin -0.3
A's share of the decisive games by final margin:
  margin   1-10   games   62  A wins   34  B wins   28  A's share 0.548
  margin  11-25   games  108  A wins   48  B wins   60  A's share 0.444
  margin  26-50   games  126  A wins   53  B wins   73  A's share 0.421
  margin  51-100  games  256  A wins  115  B wins  141  A's share 0.449
  margin 101-9999 games  279  A wins  154  B wins  125  A's share 0.552
```

```text
832 games; A's lead when the bag first holds 7 or fewer; the leader's score
  lead 1-40: A converts  68.0% (n=103), B  78.2% (n=124); B minus A +10.3 ( -1.5 to +22.0)
  lead 41-100: A converts  91.6% (n=178), B  95.2% (n=155); B minus A  +3.6 ( -1.6 to  +8.7)
  lead 101-9999: A converts 100.0% (n=135), B 100.0% (n=133); B minus A  +0.0 ( +0.0 to  +0.0)
```

Under the rule registered in section 9: **level within the interval** at this budget (Tilefish's score 48.62%, 95% interval 45.79% to 51.44%). Nothing beyond this opponent, this configuration, CSW24 and this budget follows.


### Recorded automatically: `playout-screen-frozen` (section 14)

Run 38309759460, recorded 2026-10-12 by `tools/report.py`; log `experiments/playout-screen-frozen.jsonl.gz`; 200 of 200 registered deal pairs; run conclusion: success.

```text
experiments/playout-screen-frozen.jsonl.gz: seed 9600, 200 deal pairs
  A's score   47.88% (44.12% to 51.75%)
  A's spread    -1.8 a game (-8.9 to +5.5)
  rule: score > 50.00%: NOT met
  rule: spread > +0.0: NOT met
  decision: FAILS (point estimates, as registered)
```

This leg's condition under section 14's screen rule: **not met**. The screen's decision needs the other leg too; it is added when that run is recorded.


### Recorded automatically: `playout-screen-macondo` (section 14)

Run 38309764633, recorded 2026-10-12 by `tools/report.py`; log `experiments/playout-screen-macondo.jsonl.gz`; 200 of 200 registered deal pairs; run conclusion: success.

```text
experiments/playout-screen-macondo.jsonl.gz: seed 9200, 200 deal pairs
  A's score   54.12% (49.38% to 58.88%)
  A's spread   +22.8 a game (+12.6 to +33.1)
  control on the same 200 deal pairs (400 first positions checked identical): score 52.25%
  paired difference, candidate - control: score +1.88 points (-4.25 to +8.12); spread +1.0 (-11.6 to +14.0)
  rule: score >= 52.25%: met
  decision: PASSES (point estimates, as registered)
```

This leg's condition under section 14's screen rule: **met**. The other leg (`playout-screen-frozen`, recorded earlier) was not met, so **the screen FAILS**. The default stays.

