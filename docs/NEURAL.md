# A neural evaluator for Tilefish: plan and registration (13 December 2026)

This is the plan for Tilefish's next strength step and the rules its tests will follow. The
rules in "Registered evaluation" are fixed now, before any network is trained and before any
game is played with one, and will not be relaxed after seeing data (the house rule in
`experiments/README.md`). Built so far: the training data (stage 0), the network's inputs
and its trainer (stage 1), and the trained net inside the engine (stage 2, off by default). Two
nets passed the offline check on 22 December 2026, and studies on development positions show
that neither improves the choice of moves by enough to matter ("Results" below). No match has
been played with a net.

## Why the evaluation, not the search

- Against Macondo with BestBot's settings, at 60 s a move on four threads, Tilefish is **level
  within the interval**: 48.62% (45.79% to 51.44%) over 416 deal pairs of CSW24 (section 9).
- Every change to the search since then has failed its registered screen: the 4-ply look at
  the finalists (section 10), opponent-rack inference in matches (section 12) and the
  finalists played out to the end of the game (section 14).
- More time and more candidates do not change the middle-game choice. The 2-ply search
  settles within a second or two: the top two candidates take 96% of the iterations at 20 s
  (section 10) and 99.7% at 60 s (section 13), and in 30 test positions the best move ranked
  31st to 60th by static equity was always worse than the best of the top 30 (section 13).
- What is left is the quality of the estimates the search compares: the static player that
  makes every move inside the play-outs, and the win model that judges where they stop. A net
  that reads the whole position gives a second estimate that errs differently.
- Late in the game it is different (in 8 of the 11 late decisions that Macondo's longer search
  rejected, it preferred a move Tilefish ranks 37th to 66th by static equity, outside the cut
  of 30: section 5), but there the play-outs to the end and the endgame solvers decide, and
  nets like `macondo-tf` are at their weakest. This plan leaves the late game alone.

## What others have shown (checked 13 December 2026)

- `macondo-tf`, Macondo's transformer value net ([write-up, 18 October 2026](https://cesardelsolar.com/posts/2026-10-18-transformer-scrabble/)):
  254 tokens (one summary token, 225 squares, 27 tile types, one game-state token) built from
  85 board planes and 72 scalars, through 8 layers of width 192 with 6 heads, about 3.7 million
  parameters. It is trained on the final result (win, draw or loss) with a spread head and
  auxiliary heads, on 54 million games of Macondo's static player, HastyBot, one position
  sampled a game (36 million positions; doubling the games from 27 million had gained nothing
  on its own); the final run reads the games six times, a fresh position each pass. A full
  training run takes about a day on a desktop GPU (an RTX 3070 Ti, later an RTX 5070 Ti). Scoring HastyBot's top 50 plays and playing the best
  wins **57.65%** against HastyBot over 100,000 game pairs (paired 95% interval about ±0.18
  points): a statistical tie with a 2-ply simulation of 100 candidates, at about 6 ms a move
  instead of about 10 CPU-seconds. Fine-tuning on 3 million of its own games made a net that
  beats it head to head (by about four standard errors) but does slightly worse against
  HastyBot (57.07% against 57.56%); fine-tuning on 5-ply simulation labels gained nothing (the
  best of four ways tied). It is weakest with fewer than 30 tiles unseen.
- Macondo v0.14.0 (18 November 2026) replaced its CNN with transformer nets, one for each
  lexicon (against HastyBot: 58.42% NWL23, 58.55% CSW24), and v1.0 (December 2026) runs them
  inside the engine, on the CPU through ONNX Runtime or on a Triton server; the newest release
  is v1.0.3 ([changelog](https://macondo.xword.club/changelog.html)). In the write-up BestBot's
  simulations still use HastyBot's static evaluator for every move of every play-out, and no
  changelog entry says the nets have moved into the simulation.
- `scrabble-lexmem` ([repository](https://github.com/Gelato1337/scrabble-lexmem), September to
  November 2026), a policy-and-value network distilled from Macondo's simulating bot: 53.2%
  ± 0.8 against HastyBot on its own (4,000 games), 58.1% with Macondo's solvers for the last 7
  tiles in the bag, 60.1% with a search over its top 8 moves; its self-play rounds gave no gain.
- None of these measures what a net adds to a simulating engine at a tournament budget. That
  is the question here.

## Stage 0: training positions (this change)

`tools/selfplay.cpp` plays games between two static players (Tilefish's own move generator
and leave values, the same kind of player that made `macondo-tf`'s data) and writes one line
per position: the game number, the ply, the tiles left in the bag, the position as the side to
move sees it (CGP, the opponent's rack left out), and that side's final spread and result. The
first four plies pick uniformly from the top five static moves so that games do not all open
alike. Game g depends only on the seed and g: shards add up to one run, the thread count does
not change the file, and a stopped run carries on when restarted with the same command.
`tools/selfplay_check.py` checks a shard and summarises it; `tools/test_selfplay.py` tests both
(CI, `selftest.yml`).

`.github/workflows/selfplay-data.yml` plays shards on GitHub's runners (free for a public
repository), by hand from the Actions tab, up to 20 jobs at once, and keeps each checked shard
as an artifact for one to seven days. It offers only the word lists that come with Tilefish
(ENABLE, OXENDICT, CEL), so a shard never contains a list Tilefish has no right to publish.
Training uses base seeds 100000 to 899999 and held-out positions use 900000 and above; the
workflow refuses seeds below 100000, so they never overlap the match seeds (all below 10000).

**Speed and reproducibility (measured 13 December 2026).** Static players are fast. On two
cores of a laptop (GCC 12, `-O3`, ENABLE, one position kept a game) the generator plays about
100 games a second on one thread and 180 to 250 on two, about 24 positions a game; on a GitHub
runner the 200-game check shard took 0.2 s on four threads (914 games a second, a short run).
That shard, made on the runner with GCC 13 and four threads, is byte for byte the file the
laptop made with GCC 12 and two threads. At a few hundred games a second a job, 10 million
games are 20 jobs of 500,000, each well under an hour and about 40 MB compressed: the data is
cheap, and training is the real cost.

## Stage 1: the network

**Inputs**, from the side to move, in `macondo-tf`'s layout, which is known to work: one token
per square (the tile, or empty; whether it is a blank; the premium square; for an empty square
the letters that fit across and down, from the move generator's cross-sets), one token per tile
type (how many the side to move holds, how many are unseen, the chance of drawing one), one
game-state token (both scores, the spread, tiles in the bag, the opponent's rack size,
scoreless turns) and one summary token. The CGP in the data holds everything except the
cross-sets, which depend on the lexicon; the generator's `features` mode (below) writes the
inputs directly, so training never recomputes them.

**The inputs, built (14 December 2026).** `./selfplay features LEXICON shard.tsv shard.feat`
turns every position of a shard into one record of 2,099 bytes (the layout is at the top of
`tools/selfplay.cpp`): the board, both cross-sets of every square from the engine's own move
generator, the side to move's rack, the unseen tiles, the scores, the bag, the opponent's rack
size, scoreless turns and the labels. A shard made with another word list is refused, since
its cross-sets would be wrong. `tools/features.py` reads the file and makes the tensors:
85 features for each of the 225 squares (the tile, 27 classes with empty; blank; the premium
square, 5 classes; the 26 letters that fit across and the 26 that fit down), 3 for each of the
27 tile types (held, unseen, the chance that a tile drawn from the unseen ones is of that type)
and 6 for the game state, as raw counts and points (scaling is the trainer's choice).
`tools/test_features.py` checks every record against its shard and every cross-set against the
word list itself, independently of the move generator (CI, `selftest.yml`). The self-play
workflow still keeps only the shards; the features are made from them where the training runs.

**Target:** the final result for the side to move (win, draw, loss; cross-entropy) with the
final spread as an auxiliary target at weight 0.15. The labels come from static players' games,
so they describe how static players convert positions. `macondo-tf`'s experience (above) is
that fine-tuning on its own games helps head to head but not against the static player, so the
first net is trained on static players' games only.

**Size and compute, on a free GPU.** Kaggle's free notebooks give about 30 GPU-hours a week
on two T4s, in sessions of up to 12 hours, to a phone-verified account (the quota is shown in
the account's settings). A 6-layer, width-128 transformer over 254 tokens (about 1.3 million
parameters) costs roughly 2.4 GFLOP a position for a training step; at an effective 8 TFLOPS
that is about 3,000 positions a second, so 10 million positions for three passes take about
three hours. `macondo-tf`'s size (8 layers, width 192) costs about 2.8 times as much, about
seven hours, still inside one session. These were estimates; the measurements follow.

**Measured on Kaggle's two T4s (21 and 22 December 2026).** The first net trained at about 455
positions a second, a seventh of the estimate: its inputs were made on the CPU, in full
precision, for one GPU. The trainer now sends the raw records to the GPUs and makes the inputs
there, trains in half precision and uses both. To choose the shape of the second net, three nets
were trained on the same 1,800,000 positions (300,000 games, six positions a game, base seed
200000, two passes, batch 1024, learning rate 5e-4) and measured on the same 50,000 held-out
positions (base seed 900000; the offline check's positions were not touched):

| net | parameters | held-out loss, pass 1 | pass 2 | positions a second |
| --- | ---: | ---: | ---: | ---: |
| a token a square, width 128 | 1,235,460 | 0.5547 | 0.5486 | 2,594 |
| a token a row and a column, width 128 | 1,312,900 | 0.5510 | 0.5474 | 11,820 |
| a token a row and a column, width 256 | 4,985,092 | 0.5507 | 0.5473 | 6,522 |

A token a line is both better and faster, so the second net has that form. The two widths are
level here (one run each, so 0.0001 means nothing); both are being trained on 126 million
positions (21 million games, six positions a game), where the wider one has more to gain.

**Data:** 10 to 20 million positions, one per game, so 10 to 20 million games, first for
ENABLE. A net for CSW24 (the lexicon of section 9's match, and the only way to compare with
Macondo there) needs games played with Collins, which Tilefish has no right to publish:
CSW24 positions are made only in the owner's own environment from the player's own copy of the
list (for example a private Kaggle notebook), never as a public artifact, and a net trained
on them stays private too (the owner's decision of 14 December 2026, below).

**The trainer, built (14 December 2026; two GPUs, half precision and `--tokens lines` added on
21 December).** `tools/train.py` builds the network above (`--tokens squares`) or the same with
a token for each row and each column in place of the squares (`--tokens lines`: 59 tokens, each
line's holding its 15 squares and the letters that fit along it). The first form has 254
tokens (225 squares, 27 tile types, the game state and a summary token), each projected to the
model width and given a learned embedding for its place, then a 6-layer pre-norm transformer
encoder (width 128, 8 heads, feed-forward 512, no dropout), 1,235,460 parameters in all. From
the summary token it predicts win, draw or loss (cross-entropy) and the final spread in hundreds
of points (squared error, weight 0.15). It trains with AdamW (learning rate 3e-4, weight decay
0.01), a linear warm-up over the first 2% of steps and a cosine decay to a tenth over the run.
Shards are memory-mapped
and turned into inputs a batch at a time, so the data need not fit in memory; positions are
split into training and validation by game unless held-out shards (seeds 900000 and above) are
named. It accepts only ENABLE shards unless another word list is named, and never mixes lists.
The same data, seed and thread count give the same losses and weights. Each pass rewrites
`model.pt` and `train.json` (settings, each shard's SHA-256, the losses before training and
after every pass). `tools/train_kaggle.ipynb` makes ENABLE positions and trains on Kaggle's
two GPUs; an earlier version of it trained the first net.
`tools/test_train.py` (CI, `selftest.yml`) trains tiny nets on a few hundred positions made in
the job: the loss falls, the same seed repeats a run exactly, and other word lists are refused
unless named.

## Stage 2: how the net plugs into the search

Inside the play-outs a transformer is far too slow on a CPU: one forward pass takes the engine
about 5 ms (a token a line, width 256) or 8 ms (a token a square, width 128) on one core of a
GitHub runner with AVX2, and 14 or 21 ms without, where a play-out takes microseconds.
So the first uses touch only the candidates, a few dozen passes a move. Every option is off by
default, and with them off the fixed-work checksum (`349.2837`) is unchanged.

1. **Blend (`nnblend`), the option registered below.** With 7 or more tiles in the bag, each
   candidate still in the simulation when it stops gets the net's win estimate for the position
   after it (at most 30 passes a move), and the move is chosen by the plain average (weight
   0.5, fixed now) of that estimate and the simulation's. The reason: `macondo-tf` alone ties
   a 2-ply simulation, and two estimates of about equal strength that err differently should
   average better than either.
   *Note, 21 December 2026 (while the first net was training, before any net had been
   evaluated).* As written this cannot be done in one pass: the net's inputs hold the rack of
   the side to move, and after our move that is the opponent's, which we cannot see. What the
   net can judge is the position where a play-out stops, because the play-out has dealt both
   racks. So `nnblend` will put the net's judgement of those positions beside the win model's
   judgement of the same ones, and average the two as above. The exact rule (which
   candidates, how many positions, how much of the move's time) will be written here before the
   first match game, from speed measurements and development positions only.
   *Note, 22 December 2026 (before any match).* Two findings from development positions
   ("The first study" under Results). The first net's opinion does not improve the choice, so it
   plays no match; and since even a perfect judge of the finalists would add only about 0.3 points
   of winning chance a move, the net has to be a good one to be worth its time. The nets that
   follow are therefore trained to judge the position **right after a move** (`--view after`: the
   board with the move on it and the tiles its player kept, before drawing). Nothing in that view
   is hidden, so one pass a candidate is enough, as this option was first written; and where a
   play-out stops such a net is asked as the player who moved last, which takes the luck of the
   last draw out of the answer. Which of the two uses becomes `nnblend` in the registered screen
   will be decided by the same study on development positions and written here first.
2. **Prior (`nnprior`).** The net's estimate replaces static equity as the prior the
   simulation shrinks towards. It matters most in short searches (the page's levels and
   hints); at 60 s the simulation's own samples swamp it. It needs its own registered section.
   *Built on 22 December 2026, off by default:* `nnprior=W` asks a net of the view after a move
   about every candidate before the first deal and takes the static evaluation there plus W times
   the net's correction as the prior, `nnptau` points being how far off that usually is. `halve=1`
   shares a short search out by halves (section 13 found that only very short searches gain from
   that): candidates that the prior alone puts far behind are left out, and after each round of
   the time the better half goes on. Settings are chosen on development positions only.
3. **Later, each separately registered:** a net distilled small enough for the play-outs
   (microseconds a position), and net-ranked candidates late in the game (section 5's cut),
   only if a late-game net proves good enough.

## Registered evaluation

Fixed on 13 December 2026, before any game. Seeds **9700, 9701 and 9702** have never been used
(the seeds in `experiments/README.md` end at 9600). No interim looks: each match is played to
its full size and reported whatever the outcome. Screens never promote an option on their own.

1. **Offline check, no games.** On positions from games with base seeds 900000 and above,
   never used for training, the net's log-loss for the result must beat the current win
   model's (95% bootstrap interval of the difference, over games, entirely below 0). If it
   does not, stop: no matches.
   *Details fixed on 21 December 2026, while the first net was still training and before its
   weights had been seen:* 20,000 games, base seed 910000, one position a game (`sample 1`),
   which the net has neither trained on nor been watched on (its held-out losses during
   training use base seed 900000). Both estimates are expected scores, a draw counting half:
   the net's P(win) + P(draw)/2 and the win model's probability for the spread and the unseen
   tiles. The interval comes from 10,000 resamples of the games. `tools/offline_check.py` does
   all of this and refuses any shard the net has seen; `tools/test_offline_check.py` tests it.
   *For a net that judges positions after a move (fixed on 22 December 2026, before any such net
   had been trained):* the same 20,000 positions, each right after the static player's move there.
   Positions from the first four plies are left out, because the game did not go on with that
   move, and so are positions where the move ended the game. The win model is asked as the search
   asks it where a play-out stops: the opponent is to move, and the tiles kept count with their
   leave value. Everything else stands.
2. **Screen (does not promote).** `nnblend` against the frozen default (`main` at the commit
   that adds the option), in the net's lexicon, 200 deal pairs, 20 s a move, one thread each,
   seed 9701. It passes if the candidate scores above 50% with a positive spread (the
   frozen-Tilefish half of the rule in sections 10, 12 and 14; the Macondo half needs a CSW24
   net and is step 4).
3. **Confirmation against the default (decides promotion).** The same pair of engines, 416
   deal pairs, 60 s a move, four threads each, seed 9702. Primary measure: score (draws half)
   with a 95% interval from a bootstrap over deal pairs, as in section 9. The option becomes
   the default only if the interval lies entirely above 50%.
4. **Against Macondo (decides the claim), CSW24 net only.** The new default against Macondo
   with BestBot's settings (`simming 5`), CSW24, 60 s a move, four threads each, 416 deal
   pairs, seed 9700, section 9's set-up otherwise. "Ahead at this budget" may be claimed only if
   the score interval lies entirely above 50%, "behind" only if entirely below, otherwise "level
   within the interval". Nothing beyond that opponent, configuration, lexicon and budget follows,
   and no claim of the strongest engine follows from one match.

## Results

**The first net, `nets/ENABLE-1` (offline check, 22 December 2026): passes.** A token a square,
width 128, six layers, trained for three passes on 2,000,000 positions, one a game. Held-out loss
during training 0.5491, 0.5484 and 0.5469 after the three passes. On the 20,000 positions of
the registered check (base seed 910000) its log-loss for the result is **0.4548 against 0.4755**
for the win model the search uses: a difference of -0.0207, 95% interval -0.0235 to -0.0179,
entirely below 0. By tiles left in the bag (a description, not a test):

| tiles in the bag | positions | net | win model |
| --- | ---: | ---: | ---: |
| 0 | 2,357 | 0.1311 | 0.1741 |
| 1 to 6 | 1,307 | 0.2668 | 0.3002 |
| 7 to 40 | 7,049 | 0.4055 | 0.4245 |
| 41 to 86 | 9,287 | 0.6009 | 0.6155 |

This says that the net predicts how static players' games end better than the win model does. It
does not say that a search using it plays better: that is what the matches are for.
`.github/workflows/offline-check.yml` repeats the check from the weights in the repository, then
works it out a second time with the engine's own forward pass and separate code.

**The first study (22 December 2026): the first net does not choose better moves.** 480 positions
of games between static players (`tools/nnstudy.cpp`, base seed 700001, kept for development;
383 had more than one finalist within 5 points of winning chance). For each finalist of a
4-second simulation the study holds the net's estimate less the win model's where 128 of its
play-outs stopped, and its winning chance when static players play the position out to the end
1,000 times, on deals no rule has seen. Least squares gives the simulation's differences between
moves a weight of 0.75 (95% interval 0.64 to 0.85) and the net's 0.23 (0.05 to 0.45): there is a
signal, but a weak one. At the registered weight of 0.5 the net changed 32 of those 383 choices
for a gain of **-0.04 points of winning chance a move** (-0.09 to 0.01), and no weight or shrinking
tried gains anything. The first 240 positions also say what there is to gain: the finalists' true
values stray by about 1 point from what the simulation says, and a judge without error would add
about 0.3 points a move. A lower log-loss, then, is not enough: most of what the net knows
better than the win model is the same for every move in a position.

**A net's first look, and nets that start from the static evaluation (22 December 2026).** What is
a net worth without any search? For 960 development positions all 30 candidate moves were played
out to the end 500 times by static players (`experiments/nnstudy-quick-dev.jsonl.gz`), so any
way of choosing can be scored at once: the winning chance of its choice less that of the best
static move, in points a move. On the first 240 of them (less five
where a play-out ended its game before the net was asked):

| choice | gain a move | 95% interval |
| --- | ---: | ---: |
| search of 0.1 s, one thread | 0.23 | 0.02 to 0.45 |
| search of 0.3 s | 0.31 | 0.09 to 0.54 |
| search of 1 s | 0.51 | 0.28 to 0.76 |
| the first net, mean over 16 racks dealt to the opponent | **-0.85** | -1.20 to -0.53 |

The first net compares moves worse than the static evaluation does. It had to learn from noisy
results what the engine knows exactly, the score and the value of the tiles kept, and an error of
a point or two there hides everything else it learned. So a net can now start from the static
evaluation: with `--base static` its output is added to the win model's log-odds and to the
spread with the tiles kept at their leave value, and it only learns what they miss. Small nets of
that kind (a token a line, width 64, 361,540 parameters, judging positions right after a move, one
pass on a GitHub runner's processor), the same 235 positions:

| net | training positions | held-out loss | first look, points a move | 95% interval |
| --- | ---: | ---: | ---: | ---: |
| from nothing | 995,615 | 0.4769 | -1.03 | -1.38 to -0.68 |
| from the static evaluation, untrained | 0 | 0.4746 | | |
| from the static evaluation | 248,673 | 0.4664 | -0.03 | -0.10 to 0.04 |
| from the static evaluation | 995,615 | 0.4661 | -0.04 | -0.11 to 0.03 |

(These losses are of positions right after a move and cannot be compared with the first net's.)
The static start removes the harm; at this size a net does not yet add anything, and four times
the positions did not change that.

**The second net, `nets/ENABLE-2` (22 December 2026).** A token a line, width 128, six layers,
1,312,900 parameters, from the static evaluation, judging positions right after a move: one
pass over 104,559,887 positions of 21 million games. On the 41,433 held-out positions the loss
fell from 0.4816 (untrained: the static evaluation) to 0.4587. A net of width 256 trained the same
way ended at 0.4592, so width is not what is missing, and the narrower net, which takes the
engine about 2 ms a pass, went on.

- **Offline check: passes.** Of the 20,000 registered positions 15,825 remain (the opening plies
  and finished games are left out, as fixed above). Log-loss **0.4099 against 0.4220** for the win
  model with the tiles kept at their leave value, a difference of -0.0120, 95% interval -0.0147 to
  -0.0094. The second computation, by the engine and separate code, gives the same numbers.
- **First look** at the moves of 938 development positions: +0.06 points a move against the best
  static move (-0.05 to 0.17). Better than every net before it, not clearly above zero, and less
  than a search of 0.1 s gives on the same positions (0.18, 0.06 to 0.29; 0.3 s 0.26; 1 s 0.41).
- **Second opinion**, the first study's 480 positions and method: least squares now gives the
  net's differences the same weight as the simulation's (0.75, 0.53 to 1.15, and 0.75), so what
  it says is sound. But there is little to say: at the registered weight it changed 23 of 382
  choices for **+0.04 points a move** (-0.01 to 0.09), about a seventh of what a judge without
  error would add. Over a game that is a few tenths of a percentage point, far below what a match
  of 416 deal pairs can show, so this net plays no registered match either.

**Why it goes slowly.** Between moves within 12 points of the best static one, the true winning
chance strays about 2.3 points from what the static evaluation says. How much of that do nets
learn from the results of games? (Corrections of the net to the static evaluation, against 500
play-outs to the end of each move; 823 of the 960 positions have such moves.)

| net | positions | corrections stray by | of which real (weight in least squares) |
| --- | ---: | ---: | ---: |
| width 64 | 995,615 | 0.2 points | no signal to be seen |
| width 128 | 2,988,180 | 0.8 | 0.89 (0.55 to 1.16) |
| width 64 | 9,959,468 | 1.2 | 0.69 (0.46 to 0.93) |
| `ENABLE-2` | 104,559,887 | 1.6 | 0.85 (0.60 to 1.08) |

A game's result is a very noisy label for a difference of two points: it carries the luck of
every draw to the end. What the static evaluation says two plies later, which is what the search
averages, carries far less. `selfplay features ... after deals K` adds that label and `train.py
--deals K --ahead A` learns from it.

**Learning from a look ahead (22 December 2026).** Is that label the right one? On the same
positions the simulation's own values after 4 seconds say nearly all there is to know: the truth
strays 1.2 points from them, against 3.0 from the best straight line through the static equities.
Small nets again (width 64 but for the last, on a runner's processor):

| net | positions | steps | corrections stray by | of which real |
| --- | ---: | ---: | ---: | ---: |
| results alone | 995,615 | 3,890 | 0.70 points | 0.21 (-0.21 to 0.62) |
| look ahead, 2 deals, its points counted like a result's | 3,984,033 | 3,891 | 0.63 | 1.23 (0.88 to 1.57) |
| look ahead, 2 deals, its points counted fully | 995,615 | 3,890 | 0.60 | 1.15 (0.62 to 1.64) |
| the same, four passes | 995,615 | 15,560 | 0.75 | 0.98 (0.64 to 1.39) |
| the same, width 128 | 1,991,896 | 7,781 | 0.73 | 1.29 (0.87 to 1.62) |

With the results of a million games' positions a net learns nothing that holds up; with a look
ahead at the same positions everything it learns does. (Three first trials of the label, with a
quarter of the steps, moved the choices too little to measure.) Their first looks, -0.04 to
-0.01 points a move, are all within 0.09 of nothing: 938 positions are too few to see such small gains.

**Moves judged on the same deals (22 December 2026).** What a net has to know is which of several
moves in one position is better, and most of a label's luck, a good rack for the opponent, is the
same for all of them. `selfplay ... candidates M deals D` therefore judges M moves of each
position on the same D deals: the best static move and others drawn from the 15 behind it. Their
labels share 57% of their luck (8% if each has deals of its own, because the static evaluation's
errors are alike). `train.py --deals D --ahead 1` learns the differences between a position's
moves and their mean apart, each in units of the static evaluation's own squared error. Held-out
positions with all 16 moves judged on 16 deals (base seed 900000) then show at once how much better
a net chooses than the static evaluation, with a standard error of 0.03 points. The same trick
says how much luck is left: the deals that a short look has not seen judge its choice
(`tools/judged_luck.py`, 5,000 positions, 16 moves each).

| chosen by | gain on the static choice | standard error |
| --- | ---: | ---: |
| the mean of 8 deals, and nothing else | -0.49 points | 0.05 |
| 16 deals | -0.04 | 0.05 |
| 32 deals | 0.26 | 0.04 |
| a net's first look, trained on 1,008,000 judged records (width 64) | 0.12 | 0.03 |
| the same with 2 deals a label instead of 8 | 0.07 | 0.03 |
| the same with 8 moves a position and 4 deals | 0.09 | 0.03 |

One look of a small net is worth between 16 and 32 deals of every move, and its corrections are
real and too small (weight 1.82, 1.43 to 2.16, on the played-out positions; they stray 0.58 points).
Yet it has learned only a little of what is there: with 16 deals a label 56% of the static
evaluation's squared error in the differences between moves is real and not luck, and this net
removed 3% of it.

**What a large run should look like (22 December 2026).** One change to that net at a time, on the
same positions; `left` is the share of the static evaluation's squared error in the differences
between moves that remains on the held-out positions (luck alone leaves 0.44; two runs that differ
only in their seed gave 0.968 and 0.970). Gains have a standard error of 0.03 to 0.04 points.

| change | left | gain |
| --- | ---: | ---: |
| none (width 64, batch 256, rate 1e-3, 8 deals, one pass) | 0.968 | 0.12 |
| rate 5e-4; 2e-3 | 0.974; 0.977 | 0.13; 0.08 |
| batch 128; 512 with rate 2e-3 | 0.972; 0.969 | 0.10; 0.11 |
| 16 deals a label | 0.969 | 0.14 |
| four layers instead of six | 0.968 | 0.13 |
| a rate that ends at a hundredth, not a tenth | 0.971 | 0.14 |
| a convolution along each line first | 0.966 | 0.11 |
| told how likely tiles fit each square | 0.969 | 0.10 |
| told the static evaluation's numbers | 0.971 | 0.13 |
| width 128; with rate 5e-4 | 0.981; 0.976 | 0.10; 0.08 |
| two passes | 0.956 | 0.13 |
| four times the positions (4,032,000 records) | 0.919 | 0.16 |
| **width 128, on from `ENABLE-2`**, rate 3e-4; 1e-3 | **0.901**; 0.909 | **0.20**; 0.19 |

No setting and no design matters much; what a net has seen does. `ENABLE-2` had learned the board
from the results of 105 million positions. By itself it leaves 0.987 of the differences, but it needs a
quarter of the new positions to get further than a net that starts from nothing, and it is the
first whose first look gains on the moves played out to the end as well: +0.13 points a move (0.05
to 0.23, 960 positions). So the large run goes on from it.

**A finer yardstick, and the search in it (22 December 2026).** 9,600 more development positions
had all their moves played out (`experiments/nnstudy-dev-960.jsonl.gz`), which brings the
uncertainty of a gain from 0.08 to 0.04 points a move and that of a difference between two ways of
searching to 0.03. What whole settings of the engine choose on one thread (`tools/nnstudy.cpp`,
`tries`), with the net of width 64 trained on 4 million records (one look 0.06, 0.03 to 0.09):

| time a move | default search | by halves (`halve=1`) | halves less default | halves and the net (`nnprior=1.3`) |
| ---: | ---: | ---: | ---: | ---: |
| 0.05 s | 0.04 | 0.26 | **0.22** (0.18 to 0.25) | 0.24 |
| 0.1 s | 0.18 | 0.35 | **0.17** (0.14 to 0.20) | 0.36 |
| 0.3 s | 0.33 | 0.43 | **0.10** (0.07 to 0.12) | 0.43 |
| 1 s | 0.44 | 0.47 | **0.03** (0.01 to 0.05) | 0.45 |
| 3 s | 0.46 | | | |

Sharing a short search out by halves is worth about three times its time, needs no net, and
depends little on its settings (a prior that is right to within 3, 4 or 6 points; candidates left
out at 1.6, 2.4 or 3.2 standard errors; 15 or 30 candidates: all within 0.02). Such a small
net adds nothing measurable to it. Late in the game (4,800 positions with 2 to 7 tiles in the bag,
`experiments/nnstudy-dev-late.jsonl.gz`) it gains more still: 0.68 points a move at 0.1 s, 0.37 at
0.3 s, 0.08 at 1 s. `experiments/README.md`, section 15, registers its matches.

**Deeper searches.** With the time shared out by halves, looking four plies ahead instead of two
pays from 3 s a move: 0.54 against 0.46 (difference 0.08, 0.05 to 0.10), at 6 s 0.55 against 0.47, and
six plies are no better than four (0.55). Sections 1 and 10 of `experiments/README.md` had found
nothing in a deeper search that shared its time as the default does.

**In the browser.** One look of a net of width 128 takes the page's engine 27 ms as it is built now
and 6.4 ms with WebAssembly's vector instructions (`-msimd128`; width 64: 8.1 and 2.1 ms), measured on
a GitHub machine where the native engine takes 1.7 ms. They change neither the fixed checksum
nor the speed of the search.

## Risks

- Static players' games teach a net how static players convert positions; stronger play may
  convert differently.
- Inference cost: 30 passes a move are affordable at 60 s on four threads, less so at short
  time controls, and the browser build runs on visitors' CPUs, so the option may have to stay
  off on the page or wait for a distilled net.
- Lexicons: a net is specific to its word list; Collins and NWL nets raise the publishing
  question above.
- Overfitting the training games: the offline check uses separate seeds, and the screen and
  confirmation use fresh deals.

## What needs the owner

Decided on 14 December 2026:

1. **Kaggle: yes.** The owner will make a free, phone-verified Kaggle account to run the stage 1
   training notebook on its free GPUs. Nothing here signs up for anything.
2. **CSW24: private only.** Collins positions, and any net trained on them, are made only in
   the owner's own environment (for example a private Kaggle notebook) from the owner's own copy
   of the list, and are never published.
3. **Merging this change**, which also redeploys the page (unchanged).
