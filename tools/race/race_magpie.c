// SPDX-License-Identifier: GPL-3.0-or-later
// (Built against MAGPIE, which is GPL-3.0.  Tilefish itself contains no MAGPIE code.)
//
// Speed race: MAGPIE's part (tools/race/run.sh builds and runs it, in MAGPIE's folder).  Its own library calls:
// get_top_equity_move, its `sim` command and endgame_solve, with its own defaults but for what is said here.
//   race_magpie static  FILE ROUNDS           [MAGPIE options]   best static play
//   race_magpie sim     FILE ROLLOUTS THREADS [MAGPIE options]   15 candidates, two plies, ROLLOUTS of each
//   race_magpie moves   FILE N 1              [MAGPIE options]   not timed: the N best static values of each position
//   race_magpie endgame FILE MS THREADS       [MAGPIE options]   a line an endgame: number, value, 1 if proven,
//                                                                seconds, depth
// A value is proven where MAGPIE's own play_chooser.c takes it as exact: the depth it reports is the whole depth asked
// for, which is also what it reports once a search has met no estimate.  Results go to stderr: `sim` prints to stdout.
#include "../src/compat/ctime.h"
#include "../src/ent/endgame_results.h"
#include "../src/ent/equity.h"
#include "../src/ent/game.h"
#include "../src/ent/move.h"
#include "../src/ent/player.h"
#include "../src/ent/players_data.h"
#include "../src/ent/rack.h"
#include "../src/ent/sim_results.h"
#include "../src/ent/thread_control.h"
#include "../src/impl/cgp.h"
#include "../src/impl/config.h"
#include "../src/impl/endgame.h"
#include "../src/impl/exec.h"
#include "../src/impl/gameplay.h"
#include "../src/util/io_util.h"
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_POSITIONS = 4096 };
static char lines[MAX_POSITIONS][512];

static void check(ErrorStack *es) {
  if (error_stack_is_empty(es)) return;
  error_stack_print_and_reset(es);
  exit(1);
}

static void run(Config *config, ErrorStack *es, const char *cmd) {
  thread_control_set_status(config_get_thread_control(config), THREAD_CONTROL_STATUS_STARTED);
  config_load_command(config, cmd, es);
  check(es);
  config_execute_command(config, es);
  check(es);
}

static double now(void) { return (double)ctimer_monotonic_ns() / 1e9; }

static char cmd[2048];  // the settings, one after the other
static void add(const char *format, ...) {
  static size_t len = 0;
  va_list args;
  va_start(args, format);
  const int n = vsnprintf(cmd + len, sizeof cmd - len, format, args);
  va_end(args);
  if (n < 0 || (size_t)n >= sizeof cmd - len) {
    fprintf(stderr, "too many settings\n");
    exit(2);
  }
  len += (size_t)n;
}

int main(int argc, char **argv) {
  if (argc < 4) return 2;
  const char *task = argv[1];
  const bool is_static = !strcmp(task, "static");
  if (!is_static && argc < 5) return 2;
  const int amount = atoi(argv[3]), threads = is_static ? 1 : atoi(argv[4]);
  ErrorStack *es = error_stack_create();
  const ConfigArgs args = {.data_paths = "./data", .settings_filename = NULL, .use_wmp = true, .auto_tables = true};
  Config *config = config_create(&args, es);
  check(es);
  add("set -lex CSW24 -wmp true -threads %d -savesettings false", threads);
  const bool is_moves = !strcmp(task, "moves");
  if (is_moves) add(" -numplays %d -printboards false", amount);
  if (!strcmp(task, "sim")) {
    add(" -numplays 15 -plies 2 -sr rr -threshold none -iterations %d -minplayiterations 1 -pfrequency 0 -printboards false",
        15 * amount);
  }
  for (int i = is_static ? 4 : 5; i < argc; i++) add(" %s", argv[i]);
  run(config, es, cmd);

  FILE *f = fopen(argv[2], "r");
  if (!f) return 1;
  int n = 0;
  while (n < MAX_POSITIONS && fgets(lines[n], sizeof lines[n], f)) {
    lines[n][strcspn(lines[n], "\r\n")] = 0;
    n++;
  }
  fclose(f);
  const char *pat = players_data_get_data_name(config_get_players_data(config), PLAYERS_DATA_TYPE_PAT, 0);
  if (!pat) pat = "none";

  if (is_moves) {
    for (int i = 0; i < n; i++) {
      if (amount == 1) {  // the call that is timed below
        Game *game = config_game_create(config);
        game_load_cgp(game, lines[i], es);
        check(es);
        draw_to_full_rack(game, 1 - game_get_player_on_turn_index(game));
        MoveList *list = move_list_create(1);
        fprintf(stderr, " %.3f\n", equity_to_double(move_get_equity(get_top_equity_move(game, list))));
        move_list_destroy(list);
        game_destroy(game);
        continue;
      }
      snprintf(cmd, sizeof cmd, "cgp %s", lines[i]);
      run(config, es, cmd);
      run(config, es, "gen");
      const MoveList *list = config_get_move_list(config);
      for (int k = 0; k < move_list_get_count(list); k++) {
        fprintf(stderr, " %.3f", equity_to_double(move_get_equity(move_list_get_move(list, k))));
      }
      fprintf(stderr, "\n");
    }
    return 0;
  }
  if (is_static) {
    Game **games = malloc(sizeof(Game *) * (size_t)n);
    for (int i = 0; i < n; i++) {
      games[i] = config_game_create(config);
      game_load_cgp(games[i], lines[i], es);
      check(es);
      draw_to_full_rack(games[i], 1 - game_get_player_on_turn_index(games[i]));  // so that the bag has its real size
    }
    MoveList *list = move_list_create(1);
    double best = 1e30, sum = 0;
    for (int round = 0; round < amount; round++) {
      const double t0 = now();
      sum = 0;
      for (int i = 0; i < n; i++) sum += equity_to_double(move_get_equity(get_top_equity_move(games[i], list)));
      const double t = now() - t0;
      if (t < best) best = t;
    }
    fprintf(stderr, "%.2f us/position, %d positions, equity %.1f, PAT %s\n", 1e6 * best / n, n, sum, pat);
    return 0;
  }
  if (!strcmp(task, "sim")) {
    double secs = 0;
    uint64_t nodes = 0, rollouts = 0;
    int census = 0;
    for (int i = 0; i < n; i++) {
      snprintf(cmd, sizeof cmd, "cgp %s", lines[i]);
      run(config, es, cmd);
      run(config, es, "gen");
      const double t0 = now();
      run(config, es, "sim");
      secs += now() - t0;
      const SimResults *r = config_get_sim_results(config);
      nodes += sim_results_get_node_count(r);
      rollouts += sim_results_get_iteration_count(r);
      census += sim_results_get_census_rollout(r);
    }
    fprintf(stderr, "%.0f positions/s, %llu rollouts, %llu positions, %.2f s, PAT %s, census in %d of %d\n",
            (double)nodes / secs, (unsigned long long)rollouts, (unsigned long long)nodes, secs, pat, census, n);
    return 0;
  }
  Game *game = config_game_create(config);
  EndgameResults *results = endgame_results_create();
  EndgameCtx *ctx = NULL;
  for (int i = -1; i < n; i++) {  // -1: one ply of the first, which makes the table, outside the clock
    game_load_cgp(game, lines[i < 0 ? 0 : i], es);
    check(es);
    ThreadControl *tc = config_get_thread_control(config);
    thread_control_set_status(tc, THREAD_CONTROL_STATUS_STARTED);
    if (ctx) endgame_ctx_clear_transposition_table(ctx);  // outside the clock, as in MAGPIE's own benchmark
    endgame_results_reset(results);
    EndgameArgs ea = {0};
    ea.thread_control = tc;
    ea.game = game;
    ea.tt_fraction_of_mem = 0.05;  // as in its own benchmark
    ea.plies = i < 0 ? 1 : MAX_SEARCH_DEPTH;
    ea.initial_small_move_arena_size = DEFAULT_INITIAL_SMALL_MOVE_ARENA_SIZE;
    ea.num_threads = threads;
    ea.use_heuristics = true;
    ea.num_top_moves = 1;
    ea.dual_lexicon_mode = DUAL_LEXICON_MODE_IGNORANT;
    ea.forced_pass_bypass = true;
    ea.incremental_movegen = true;
    ea.seed = 42;
    const int64_t t0 = ctimer_monotonic_ns();
    if (i >= 0) ea.external_deadline_ns = t0 + (int64_t)amount * 1000000;
    endgame_solve(&ctx, &ea, results, es);
    const double secs = (double)(ctimer_monotonic_ns() - t0) / 1e9;
    check(es);
    if (i < 0) continue;
    const int depth = endgame_results_get_depth(results, ENDGAME_RESULT_BEST);
    fprintf(stderr, "%d %d %d %.5f %d\n", i, endgame_results_get_value(results, ENDGAME_RESULT_BEST),
            depth >= MAX_SEARCH_DEPTH, secs, depth);
  }
  return 0;
}
