// SPDX-License-Identifier: GPL-3.0-or-later
// (Built against MAGPIE, which is GPL-3.0.  Tilefish itself contains no MAGPIE code.)
//
// magpie_bot for MAGPIE 0.2 and later (December 2026): MAGPIE's PlayChooser, the timed
// player of its autoplay (-pc1, -pc2), behind the line protocol of tools/referee.py.
// tools/magpie_bot.c does the same for the October pin 375ad953e20d.
//
// Every setting is MAGPIE's own default for that player, read from its configuration the
// way autoplay reads it: 2-ply simulations of 15 candidates whose rollouts and static
// equity use PAT (a learned term for what a play opens on the board), its pre-endgame
// adjustments, the pre-endgame solver with 1 to 4 tiles in the bag and the endgame solver
// once it is empty.  Only the clock is ours: a flat time a move instead of a game clock.
//
// Build it with tools/build_magpie_bot_02.sh, whose patch (magpie_bot_02.patch) makes the
// chooser's search table small enough for four engines side by side and lets one table
// serve every solve, so that no move pays for clearing one.
//
// Protocol (one command per line on stdin, answers on stdout):
//   position cgp <CGP>     set the position (rack of the player to move first)
//   go movetime <ms>       answer "info <JSON>" and "bestmove <move>"  (8D WORD, D8 WORD,
//                          exch ABC, pass); the time runs from the position's arrival
//   history <GCG>          optional, before "position": the game so far as the mover knows
//                          it, for the setting "infer"
//   describe               the data loaded and the settings, one a line
//   isready                answer "readyok"
//   quit
// Arguments: LEXICON [THREADS [DATA_DIR [MODE [SETTING...]]]]
//   MODE     full     simulation, pre-endgame solver, endgame solver (the default)
//            sim      no pre-endgame solver: simulation until the bag is empty
//            late     best static play until the solvers take over
//            static   best static play, no search at all
//   SETTING  plies=N cands=N   the chooser's plies and candidates (its defaults: 2 and 15)
//            pegbag=N          pre-endgame solver with at most N tiles in the bag, simulation
//                              above that (default 4, its most)
//            book              open with the best play of MAGPIE's opening book, as
//                              autoplay's -book does (data/books/LEXICON.obk)
//            infer             before a simulation, infer from the opponent's last play what
//                              they kept, as autoplay's -sinfer does, without its steering
//                              (too slow for one thread); its time is part of the move's
//            reserve=MS        time held back, as a simulation ends a rollout or two late (default 2)
//            -option value...  any setting of MAGPIE's, for example -patrollout false (not
//                              -poolshift exact: its table takes 0.1 to 0.3 s a move more)
#include "../src/compat/ctime.h"
#include "../src/def/board_defs.h"
#include "../src/def/rack_defs.h"
#include "../src/ent/bag.h"
#include "../src/ent/board.h"
#include "../src/ent/game.h"
#include "../src/ent/move.h"
#include "../src/ent/opening_book.h"
#include "../src/ent/player.h"
#include "../src/ent/players_data.h"
#include "../src/ent/rack.h"
#include "../src/ent/sim_args.h"
#include "../src/ent/validated_move.h"
#include "../src/ent/win_pct.h"
#include "../src/impl/cgp.h"
#include "../src/impl/config.h"
#include "../src/impl/exec.h"
#include "../src/impl/gameplay.h"
#include "../src/impl/play_chooser.h"
#include "../src/str/move_string.h"
#include "../src/util/io_util.h"
#include "../src/util/string_util.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Added to play_chooser.c by magpie_bot_02.patch.
void play_chooser_bot_ready(PlayChooser *play_chooser);
void play_chooser_bot_set_seconds(PlayChooser *play_chooser, double seconds);

static void die_on_error(ErrorStack *es, const char *what) {
  if (!error_stack_is_empty(es)) {
    fprintf(stderr, "magpie_bot: %s failed\n", what);
    printf("error: magpie_bot: %s failed\n", what);  // for the referee, which does not see stderr
    error_stack_print_and_reset(es);
    exit(1);
  }
}

// The player autoplay's -pc1 makes, with another evaluation before the endgame if asked.
static PlayChooser *chooser_create(Config *config, int threads, int plies, int cands, bool infer,
                                   play_chooser_eval_t pre, play_chooser_eval_t end, bool sims) {
  SimArgs sim_args;
  config_fill_autoplay_player_sim_args(config, 0, &sim_args);
  PlayChooserStrategy st;
  memset(&st, 0, sizeof st);
  st.pre_endgame_eval = pre;
  st.endgame_eval = end;
  st.sim_plies = plies;
  st.sim_max_candidates = cands;
  st.fixed_seconds_per_move = 1;  // set before every move
  st.win_pcts = sims ? config_get_win_pcts(config) : NULL;  // without them it plays statically outside the solvers
  st.num_threads = threads;
  st.utility_w_winpct = sim_args.utility_w_winpct;
  st.utility_w_spread = sim_args.utility_w_spread;
  st.utility_spread_scale = sim_args.utility_spread_scale;
  st.pat_rollout_disabled = sim_args.pat_rollout_disabled;
  st.pat_rollout_disabled_classes_mask = sim_args.pat_rollout_disabled_classes_mask;
  st.pat_rollout_exact = sim_args.pat_rollout_exact;
  st.sim_bag_cycle = sim_args.bag_cycle;
  st.sim_finish_endgame = sim_args.finish_endgame;
  st.sim_lamc_args = sim_args.lamc_args;
  st.sim_rlamc_args = sim_args.rlamc_args;
  if (infer) {
    st.sim_use_inference = sim_args.use_inference;
    st.sim_inference_carry = config_get_inference_carry(config);
    st.sim_inference_args = sim_args.inference_args;
  }
  st.seed = 12345;
  return play_chooser_create(&st);
}

// Whether the opening book has the position: the game's first move, as in autoplay.
static bool is_opening(const Game *game) {
  return board_get_tiles_played(game_get_board(game)) == 0 && game_get_consecutive_scoreless_turns(game) == 0 &&
         player_get_score(game_get_player(game, 0)) == 0 && player_get_score(game_get_player(game, 1)) == 0;
}

static bool book_move(const OpeningBook *book, const Game *game, Move *m) {
  const Rack *rack = player_get_rack(game_get_player(game, game_get_player_on_turn_index(game)));
  if (!book || !is_opening(game) || rack_get_total_letters(rack) != RACK_SIZE) return false;
  const OpeningBookRecord *rec = opening_book_lookup(book, game_get_ld(game), rack);
  return rec && opening_book_move_decode(opening_book_record_get_move(rec, 0), rack, m);
}

// Writes the length of a run of empty squares, 0 to BOARD_DIM (nothing for 0), and returns how
// many digits it took: at most two.
static int put_run(char *s, int run) {
  int n = 0;
  if (run >= 10) s[n++] = (char)('0' + run / 10);
  if (run > 0) s[n++] = (char)('0' + run % 10);
  return n;
}

// The opponent's last play, from the history's last event: the move, and in `before` the
// position it was made in, which is the CGP's board without its tiles.  Player 0 is the
// mover of the CGP in both.  False where the game has no play yet.
static bool last_play(const char *history, const char *cgp, Game *before, Move *m, ErrorStack *es) {
  char rack[64], coord[64], word[64] = "", rows[512], racks[64], text[160], out[1024];
  char board[BOARD_DIM][BOARD_DIM];
  int score = 0, mine, theirs, r = 0, c = 0, n = 0;
  const char *event = strrchr(history, '>');
  if (!event || sscanf(event, ">%*[^:]: %63s %63s %63s %d", rack, coord, word, &score) < 2) return false;
  if (sscanf(cgp, "%511s %63s %d/%d", rows, racks, &mine, &theirs) != 4) return false;
  racks[strcspn(racks, "/")] = 0;
  memset(board, ' ', sizeof board);
  for (char *p = rows; *p && r < BOARD_DIM;) {
    if (*p >= '0' && *p <= '9') {
      c += (int)strtol(p, &p, 10);
      continue;
    }
    if (*p == '/') {
      r++;
      c = 0;
    } else if (c < BOARD_DIM) {
      board[r][c++] = *p;
    }
    p++;
  }
  if (coord[0] == '-') {
    score = 0;
    snprintf(text, sizeof text, coord[1] ? "ex %s" : "pass", coord + 1);
  } else {
    const bool across = coord[0] >= '0' && coord[0] <= '9';
    char *end;
    r = (int)strtol(across ? coord : coord + 1, &end, 10) - 1;
    c = (across ? *end : coord[0]) - 'A';
    for (const char *p = word; *p; p++) {
      if (r < 0 || c < 0 || r >= BOARD_DIM || c >= BOARD_DIM) return false;
      if (*p != '.') board[r][c] = ' ';
      if (across) {
        c++;
      } else {
        r++;
      }
    }
    snprintf(text, sizeof text, "%s %s", coord, word);
  }
  for (r = 0; r < BOARD_DIM; r++) {
    int run = 0;
    for (c = 0; c < BOARD_DIM; c++) {
      if (board[r][c] == ' ') {
        run++;
        continue;
      }
      n += put_run(out + n, run);
      run = 0;
      out[n++] = board[r][c];
    }
    n += put_run(out + n, run);
    out[n++] = r + 1 < BOARD_DIM ? '/' : ' ';
  }
  snprintf(out + n, sizeof out - n, "%s/%s %d/%d 0", racks, rack, mine, theirs - score);
  game_load_cgp(before, out, es);
  bool ok = error_stack_is_empty(es);
  if (ok) {
    game_set_player_on_turn_index(before, 1);
    ValidatedMoves *v = validated_moves_create(before, 1, text, true, true, es);
    ok = error_stack_is_empty(es) && validated_moves_get_number_of_moves(v) == 1;
    if (ok) move_copy(m, validated_moves_get_move(v, 0));
    validated_moves_destroy(v);
  }
  if (!ok) error_stack_print_and_reset(es);
  return ok;
}

static void print_move(const Game *game, const Move *m) {
  StringBuilder *sb = string_builder_create();
  string_builder_add_move(sb, game_get_board(game), m, game_get_ld(game), false);
  const char *s = string_builder_peek(sb);
  if (!strncmp(s, "(exch ", 6)) {
    char tiles[64];
    snprintf(tiles, sizeof tiles, "%s", s + 6);
    tiles[strcspn(tiles, ")")] = 0;
    printf("bestmove exch %s\n", tiles);
  } else {
    printf("bestmove %s\n", s);
  }
  string_builder_destroy(sb);
}

// The number of KEY=NUMBER.  A setting that is not understood must not be played as another.
static double number(const char *word) {
  const char *digits = strchr(word, '=') + 1;
  char *end;
  const double value = strtod(digits, &end);
  if (end == digits || *end || !(value >= 0 && value < 1e6)) {
    printf("error: magpie_bot: no number in %s\n", word);
    exit(2);
  }
  return value;
}

int main(int argc, char **argv) {
  const char *lexicon = argc > 1 ? argv[1] : "CSW24";
  const int threads = argc > 2 ? atoi(argv[2]) : 1;
  const char *data = argc > 3 ? argv[3] : "./data";
  const char *mode = argc > 4 ? argv[4] : "full";
  int plies = 0, cands = 0, pegbag = 4;  // 0: the chooser's defaults
  double reserve_ms = 2;
  bool use_book = false, infer = false;
  char set[2048], settings[1024] = "";
  for (int i = 5; i < argc; i++) {
    if (!strncmp(argv[i], "plies=", 6)) {
      plies = (int)number(argv[i]);
    } else if (!strncmp(argv[i], "cands=", 6)) {
      cands = (int)number(argv[i]);
    } else if (!strncmp(argv[i], "pegbag=", 7)) {
      pegbag = (int)number(argv[i]);
    } else if (!strncmp(argv[i], "reserve=", 8)) {
      reserve_ms = number(argv[i]);
    } else if (!strcmp(argv[i], "book")) {
      use_book = true;
    } else if (!strcmp(argv[i], "infer")) {
      infer = true;
    } else {
      strncat(settings, " ", sizeof settings - strlen(settings) - 1);
      strncat(settings, argv[i], sizeof settings - strlen(settings) - 1);
    }
  }
  snprintf(set, sizeof set, "set -lex %s -wmp true -threads %d -savesettings false%s%s", lexicon, threads,
           infer ? " -isteer false" : "", settings);

  ErrorStack *es = error_stack_create();
  // auto_tables, as the magpie program and its library: each lexicon's own pre-endgame
  // adjustments and inference temperatures are used where the data has them (PAT always is).
  const ConfigArgs args = {.data_paths = data, .settings_filename = NULL, .use_wmp = true, .auto_tables = true};
  Config *config = config_create(&args, es);
  die_on_error(es, "config_create");
  char *out = NULL;
  run_str_api_command(config, es, set, &out);
  free(out);
  die_on_error(es, set);
  config_load_win_pcts(config, es);
  die_on_error(es, "win_pcts");
  Game *game = config_game_create(config), *before = config_game_create(config);
  MoveList *static_list = move_list_create(1);

  const play_chooser_eval_t peg = PLAY_CHOOSER_EVAL_PEG, sim = PLAY_CHOOSER_EVAL_SIM;
  const play_chooser_eval_t none = PLAY_CHOOSER_EVAL_STATIC, solve = PLAY_CHOOSER_EVAL_ENDGAME;
  PlayChooser *pc = NULL, *above = NULL;  // above: with more than pegbag of the last 4 tiles in the bag
  if (!strcmp(mode, "full")) {
    pc = chooser_create(config, threads, plies, cands, infer, peg, solve, true);
    if (pegbag < 4) above = chooser_create(config, threads, plies, cands, false, sim, none, true);
  } else if (!strcmp(mode, "sim")) {
    pc = chooser_create(config, threads, plies, cands, infer, sim, solve, true);
  } else if (!strcmp(mode, "late")) {
    pc = chooser_create(config, threads, plies, cands, false, peg, solve, false);
    if (pegbag < 4) above = chooser_create(config, threads, plies, cands, false, none, none, false);
  } else if (!strcmp(mode, "static")) {
    pc = chooser_create(config, threads, plies, cands, false, none, none, false);
  } else {
    printf("error: magpie_bot: unknown mode %s\n", mode);
    return 2;
  }
  if (strcmp(mode, "static")) play_chooser_bot_ready(pc);

  OpeningBook *book = NULL;
  if (use_book) {
    book = opening_book_create(data, lexicon, es);
    die_on_error(es, "opening book");
    if (!opening_book_matches_game(book, game, 0)) {
      fprintf(stderr, "magpie_bot: the opening book is not for %s\n", lexicon);
      return 1;
    }
  }

  static char line[65536], history[65536];
  int64_t arrived = 0;  // when the position came, in nanoseconds; 0 once it has been answered
  bool loaded = false, told = false;
  Move theirs;  // the opponent's last play, once told
  setvbuf(stdout, NULL, _IOLBF, 0);
  while (fgets(line, sizeof line, stdin)) {
    const int64_t now = ctimer_monotonic_ns();
    line[strcspn(line, "\r\n")] = 0;
    if (!strncmp(line, "quit", 4)) break;
    if (!strcmp(line, "isready")) {
      printf("readyok\n");
      continue;
    }
    if (!strcmp(line, "describe")) {
      const PlayersData *pd = config_get_players_data(config);
      const char *names[] = {"word list", "leaves", "word map", "PAT", "pre-endgame adjustments"};
      const players_data_t types[] = {PLAYERS_DATA_TYPE_KWG, PLAYERS_DATA_TYPE_KLV, PLAYERS_DATA_TYPE_WMP,
                                      PLAYERS_DATA_TYPE_PAT, PLAYERS_DATA_TYPE_PEG_ADJUST};
      for (int i = 0; i < 5; i++) {
        const char *name = players_data_get_data_name(pd, types[i], 0);
        printf("%s: %s\n", names[i], name ? name : "none");
      }
      printf("win percentages: %s\n", win_pct_get_name(config_get_win_pcts(config)));
      printf("opening book: %s\n", book ? opening_book_get_name(book) : "none");
      printf("mode: %s, plies %d, candidates %d, solver up to %d in the bag, %s, reserve %g ms, settings:%s\n", mode,
             plies ? plies : 2, cands ? cands : 15, pegbag, infer ? "inference" : "no inference", reserve_ms,
             settings[0] ? settings : " MAGPIE's defaults");
      printf("described\n");
      continue;
    }
    if (!strncmp(line, "history ", 8)) {
      strcpy(history, line + 8);
      continue;
    }
    if (!strncmp(line, "position cgp ", 13)) {
      arrived = now;
      told = false;
      if (infer && history[0]) {
        const char *me = strstr(history, "#rack");  // "#rack1 ...": the mover is p1
        char mine[8];
        snprintf(mine, sizeof mine, ">p%c:", me ? me[5] : '?');
        if (!strstr(history, mine)) play_chooser_start_new_game(pc);  // their first turn of a game
        told = last_play(history, line + 13, before, &theirs, es);
        history[0] = 0;
      }
      game_load_cgp(game, line + 13, es);
      loaded = error_stack_is_empty(es);
      if (!loaded) {
        printf("error bad cgp\n");
        error_stack_print_and_reset(es);
        continue;
      }
      // A CGP from the referee hides the opponent's rack, so those tiles would count as
      // still in the bag.  Deal the opponent a random rack from the unseen tiles: MAGPIE's
      // searches deal that rack anew and never look at it (as in its autoplay), and the
      // bag then has its real size.
      const int opp = 1 - game_get_player_on_turn_index(game);
      if (rack_is_empty(player_get_rack(game_get_player(game, opp)))) draw_to_full_rack(game, opp);
      continue;
    }
    if (strncmp(line, "go", 2)) continue;

    double ms = 1000;
    const char *p = strstr(line, "movetime");
    if (p) ms = atof(p + 8);
    if (!arrived) arrived = now;
    if (!loaded) {
      printf("bestmove pass\n");
      continue;
    }
    const int bag = bag_get_letters(game_get_bag(game));
    const int unseen = bag + rack_get_total_letters(player_get_rack(
                                 game_get_player(game, 1 - game_get_player_on_turn_index(game))));
    Move m;
    if (book_move(book, game, &m)) {
      printf("info {\"by\":\"book\",\"bag\":%d}\n", bag);
      print_move(game, &m);
      arrived = 0;
      continue;
    }
    PlayChooser *use = above && bag > pegbag && bag <= 4 ? above : pc;
    const double setup = (double)(ctimer_monotonic_ns() - arrived) / 1e6;
    double left = ms - reserve_ms - setup;
    if (left < 1) left = 1;
    play_chooser_bot_set_seconds(use, left / 1000);
    if (told) play_chooser_set_previous_move(use, before, &theirs);
    play_chooser_benchmark_reset();
    play_chooser_choose_move(use, game, &m, es);
    bool failed = false;
    if (!error_stack_is_empty(es)) {  // its best static play then
      error_stack_print_and_reset(es);
      move_copy(&m, get_top_equity_move(game, static_list));
      failed = true;
    }
    const double used = (double)(ctimer_monotonic_ns() - arrived) / 1e6;
    PlayChooserBenchmarkStats s;
    play_chooser_benchmark_get(&s);
    const char *by = s.sim_calls ? "sim" : s.peg_calls ? "peg" : s.endgame_calls ? "endgame" : "static";
    printf("info {\"by\":\"%s\",\"bag\":%d,\"ms\":%.2f,\"setup\":%.2f", by, bag, used, setup);
    if (s.sim_calls) {
      // A simulation cut off before every candidate had a sample plays the best static play.
      const int cycle = unseen > RACK_SIZE ? (unseen + RACK_SIZE - 1) / RACK_SIZE : 1;
      const int n = cands ? cands : 15;
      printf(",\"rollouts\":%llu,\"nodes\":%llu,\"starved\":%s", (unsigned long long)s.sim_iterations,
             (unsigned long long)s.sim_nodes, s.sim_iterations < (uint64_t)n * cycle ? "true" : "false");
      if (infer) printf(",\"inferred\":%s", s.sim_inferences ? "true" : "false");
    }
    if (s.peg_calls) {
      printf(",\"stages\":%llu,\"cands\":%llu,\"scenarios\":%llu,\"partial\":%llu,\"done\":%llu",
             (unsigned long long)s.peg_completed_stages, (unsigned long long)s.peg_final_candidates,
             (unsigned long long)s.peg_final_scenarios, (unsigned long long)s.peg_partial_calls,
             (unsigned long long)s.peg_candidate_completions);
    }
    if (s.endgame_calls) {
      printf(",\"depth\":%llu,\"nodes\":%llu", (unsigned long long)s.endgame_depth,
             (unsigned long long)s.endgame_nodes);
    }
    if (s.fallback_moves || failed) printf(",\"fallback\":\"%s\"", failed ? "error" : "static");
    printf("}\n");
    print_move(game, &m);
    arrived = 0;
  }
  opening_book_destroy(book);
  play_chooser_destroy(above);
  play_chooser_destroy(pc);
  move_list_destroy(static_list);
  game_destroy(before);
  game_destroy(game);
  config_destroy(config);
  error_stack_destroy(es);
  return 0;
}
