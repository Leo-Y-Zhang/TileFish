// Coverage-guided fuzz targets for everything in tilefish.cpp that reads outside data.
//
// One program, one target for each thing read; the name it is started by picks the target
// (tools/fuzz/run.sh makes a link for each):
//   fuzz_proto   lines of the command line protocol, through App::execute
//   fuzz_cgp     a CGP position: read, written back, every play on it checked, a short search
//   fuzz_gcg     a game record: gcg, ui import, ui review, review, savegcg
//   fuzz_kwg     a compiled word list, then plays and a short search with it
//   fuzz_words   a plain word list, the same
//   fuzz_klv     leave values as .klv2
//   fuzz_leaves  leave values as text
//   fuzz_win     a win model
//   fuzz_net     a neural net: its shape, and weights of any size among ordinary ones
//
// It is compiled with a copy of tilefish.cpp whose clock is tf_fuzz_now() below: the clock
// moves on at every look at it, by more each time, so any finite time limit runs out after
// some two hundred looks and a run does the same work each time.  A search that never looks at
// the clock, or never stops, is reported by libFuzzer's -timeout.
//
// Besides crashes and sanitizer reports it stops on: a move that is illegal by the rules
// (validate_move, the rack), tiles that are not the 100 of the set, values that are not
// finite, and a position that changes when it is written and read again.
#include <atomic>
double tf_fuzz_now();
#define main tilefish_main
#include "tilefish.cpp"
#undef main

#include <unistd.h>

using namespace tf;

static std::atomic<double> clock_at{1000.0}, clock_step{2e-4};
double tf_fuzz_now() {
  const double s = clock_step.load();
  clock_step.store(s * 1.05);
  const double t = clock_at.load() + s;
  clock_at.store(t);
  return t;
}
static void clock_reset() {
  clock_at.store(1000.0);
  clock_step.store(2e-4);
}

namespace {

std::string g_target = "proto";
std::string g_tmp;  // files go here, on a file system in memory
std::ostringstream g_out;

[[noreturn]] void fail(const std::string& what) {
  std::fprintf(stderr, "ROBUSTNESS: %s\n", what.c_str());
  std::abort();
}

App& app() {
  static App* a = nullptr;
  if (!a) {
    a = new App();
    a->threads = a->cfg.threads = 1;
    if (!a->load_lexicon("out/fuzz/small.txt", false)) {  // run.sh makes it, and starts this from the top folder
      std::fprintf(stderr, "no word list: tools/fuzz/run.sh makes out/fuzz/small.txt\n%s", g_out.str().c_str());
      std::exit(1);
    }
  }
  return *a;
}

void fresh(App& a) {
  clock_reset();
  a.cfg = EngineConfig();
  std::string e;
  EngineConfig::parse("champion", a.cfg, e);
  a.threads = a.cfg.threads = 1;
  a.rng.seed_with(1);
  a.game.reset(a.rng);
  a.color = false;
  a.quiet = true;
  a.pending_history.clear();
  a.engine.reset();
  a.ui_human = 0;
  a.ui_win = -1;
  a.ui_before.clear();
  a.ui_rng.clear();
}

// The tiles on the board, the racks and the bag are the 100 of the set.
void check_tiles(const Game& g, const std::string& after) {
  int all[NLET] = {0}, n = g.bag.n;
  for (int L = 0; L < NLET; ++L) {
    if (g.bag.c[L] < 0 || g.rack[0].c[L] < 0 || g.rack[1].c[L] < 0) fail("a negative number of a tile after: " + after);
    all[L] = g.bag.c[L] + g.rack[0].c[L] + g.rack[1].c[L];
  }
  for (int p = 0; p < 2; ++p) {
    n += g.rack[p].n;
    if (g.rack[p].n < 0 || g.rack[p].n > RACK_SIZE) fail("a rack of " + std::to_string(g.rack[p].n) + " tiles after: " + after);
  }
  for (int s = 0; s < NSQ; ++s)
    if (g.board.sq[s]) {
      ++all[tile_rack_code(g.board.sq[s])];
      ++n;
    }
  for (int L = 0; L < NLET; ++L)
    if (all[L] != TILE_COUNT[L]) fail("the tiles are not those of the set after: " + after);
  if (n != TOTAL_TILES) fail("the number of tiles is wrong after: " + after);
}

// A move the engine answered, as text, on the position it was asked about.
void check_answer(App& a, const std::string& text, const std::string& after) {
  Move m;
  std::string err;
  if (a.game.over || text == "pass") return;
  if (!a.human_move_ok(text, m, err)) fail("illegal move '" + text + "' (" + err + ") after: " + after);
}

// Commands that read or write files, wait for the keyboard, or run for as long as a developer asks.
bool blocked(const std::vector<std::string>& w) {
  static const std::set<std::string> files{"lexicon", "lex", "leaves", "win", "gcg", "savegcg"};
  static const std::set<std::string> never{"savewords", "savekwg", "saveleaves", "savewin", "review", "play", "autoplay", "match",
      "train", "selftest", "bench", "benchendgame", "benchsim", "verifyendgame", "verifybest", "benchgen"};
  if (w.empty()) return false;
  const std::string c = to_lower(w[0]);
  if (never.count(c) || (w.size() > 1 && files.count(c))) return true;
  if (w.size() > 1 && c == "ui" && w[1] == "import") return true;  // the gcg target's
  if (w.size() > 1 && c == "nn" && w[1] == "load") return true;
  if (c == "player" || c == "engine")
    for (const auto& x : w)
      if (x.find("leaves") != std::string::npos || x.find("winmodel") != std::string::npos) return true;
  return false;
}

void run(App& a, const std::string& line) {
  static const bool show = std::getenv("TF_FUZZ_SHOW") != nullptr;
  if (show) std::fprintf(stderr, "> %s\n", line.substr(0, 400).c_str());
  clock_reset();
  g_out.str("");
  g_out.clear();
  a.execute(line);
  if (a.threads > 2 || a.cfg.threads > 2) a.threads = a.cfg.threads = 2;
  const std::string out = g_out.str();
  if (show) std::fprintf(stderr, "%s\n", out.substr(0, 1000).c_str());
  check_tiles(a.game, line);
  const size_t b = out.rfind("bestmove ");
  if (b != std::string::npos && (b == 0 || out[b - 1] == '\n')) check_answer(a, trim(out.substr(b + 9)), line);
}

// Every play the generator finds is legal by validate_move and has the score of score_move.
void check_plays(App& a, const std::string& after) {
  const Position P = Position::from_game(a.game);
  MoveGen gen(&a.lex, &a.leaves);
  std::vector<Move> mv;
  gen.generate_all(P.board, P.rack, Simulator::ctx_for(P), mv);
  std::string err;
  for (const Move& m : mv) {
    if (m.type == MT_PASS) continue;
    if (!P.rack.contains(m.used())) fail("a play with tiles not held after: " + after);
    if (m.type != MT_PLACE) continue;
    if (!validate_move(a.lex, P.board, m, err)) fail("generated " + move_str(P.board, m) + ": " + err + " after: " + after);
    if (m.score != score_move(P.board, m)) fail("generated " + move_str(P.board, m) + " with a wrong score after: " + after);
  }
}

std::string put_file(const std::string& ext, const uint8_t* data, size_t size) {
  const std::string path = g_tmp + ext;
  std::ofstream f(path, std::ios::binary);
  f.write((const char*)data, (std::streamsize)size);
  return path;
}

void fuzz_proto(const uint8_t* data, size_t size) {
  App& a = app();
  fresh(a);
  std::istringstream in(std::string((const char*)data, size));
  std::string line;
  for (int k = 0; k < 16 && std::getline(in, line); ++k)
    if (!blocked(split_ws(line))) run(a, line);
}

void fuzz_cgp(const uint8_t* data, size_t size) {
  App& a = app();
  fresh(a);
  const std::string text((const char*)data, size);
  std::string err;
  if (!from_cgp(text, a.lex, a.game, a.rng, err)) return;
  check_tiles(a.game, text);
  const std::string once = to_cgp(a.game, a.lex.name);
  Game g;
  if (!from_cgp(once, a.lex, g, a.rng, err)) fail("its own CGP is refused (" + err + "): " + once);
  if (to_cgp(g, a.lex.name) != once) fail("another CGP when read again: " + once);
  check_plays(a, once);
  run(a, "go movetime 20");
  if (size & 1) run(a, "endgame 0.05");
}

void fuzz_gcg(const uint8_t* data, size_t size) {
  if (size < 2) return;
  App& a = app();
  fresh(a);
  const std::string n = std::to_string(data[0] % 64);
  const std::string path = put_file(".gcg", data + 2, size - 2);
  run(a, "gcg " + path);
  run(a, "gcg " + path + " " + n);
  run(a, "gen 3");
  if (data[1] & 1) run(a, "go movetime 10");
  run(a, "savegcg " + g_tmp + "-out.gcg");
  if (data[1] & 2) run(a, "review " + path + " 0.1");
  run(a, "ui import " + path);
  run(a, "ui record");
  run(a, "ui gcg");
  run(a, "ui review " + n + " 0.1");
  run(a, "ui at " + n);
  run(a, "ui rewind " + n);
  run(a, "ui moves 5");
}

void fuzz_lexicon(const std::string& ext, const uint8_t* data, size_t size) {
  App& a = app();
  fresh(a);
  const std::string path = put_file(ext, data, size);
  Lexicon keep = std::move(a.lex);
  if (a.load_lexicon(path, false)) {
    static const char* const boards[] = {
        "15/15/15/15/15/15/15/15/15/15/15/15/15/15/15 AEINRS?/ 0/0 0",
        "15/15/15/15/15/15/15/7CAT5/7A7/7T7/15/15/15/15/15 ABDEOST/ 10/12 0"};
    for (const char* cgp : boards) {
      run(a, std::string("cgp ") + cgp);
      check_plays(a, cgp);
      run(a, "go movetime 10");
    }
    // Written and read again it holds the same words.
    if (a.lex.save_kwg(g_tmp + "-out.kwg")) {
      Lexicon two;
      std::string err;
      if (!two.load_kwg(g_tmp + "-out.kwg", err)) fail("its own .kwg is refused: " + err);
      if (two.nwords != a.lex.nwords) fail("another number of words when read again");
    }
  }
  a.lex = std::move(keep);
  a.engine.reset();
}

void fuzz_leaves(const std::string& ext, const uint8_t* data, size_t size) {
  static LeaveTable* t = new LeaveTable(LeaveTable::Empty{});
  std::string err;
  if (!t->load(put_file(ext, data, size), err)) return;
  bool ok = true;
  t->for_each([&](u32, float v) { ok = ok && std::fabs(v) <= 1000.f; });
  if (!ok) fail("a leave value that is not a number of points");
}

void fuzz_win(const uint8_t* data, size_t size) {
  WinModel w;
  std::string err;
  if (!w.load(put_file(".win", data, size), err)) return;
  for (int t = 0; t <= MAX_UNSEEN; ++t)
    for (int s = -1500; s <= 1500; s += 50) {
      const float p = w.win((float)s, t);
      if (!(p >= 0.f && p <= 1.f)) fail("a winning chance that is not between 0 and 1");
    }
}

// Byte 0 to 2 choose the shape of a small net with ordinary weights; the rest changes some of them, seven bytes
// each (which one, its new value).  An input that starts as a net's file does is read as one.
void fuzz_net(const uint8_t* data, size_t size) {
  if (size < 3) return;
  App& a = app();
  fresh(a);
  NeuralNet n;
  std::string bytes((const char*)data, size), err;
  const bool after = data[0] & 2;
  if (data[0] != 't') {
    const int width = 16 * (1 + data[1] % 3), heads = 1 + data[2] / 4 % width;
    bytes = std::string("tilefish-nn v1 tokens=") + (data[0] & 1 ? "lines" : "squares") + " view=" + (after ? "after" : "move") +
            (after && (data[0] & 4) ? " base=static" : "") + " layers=" + std::to_string(1 + data[1] / 3 % 2) + " width=" +
            std::to_string(width) + " heads=" + std::to_string(width % heads ? 1 : heads) + " ff=" + std::to_string(1 + data[2] % 4) +
            " lexicon=small sha256=0\n";
    n.parse(bytes, err);
    const size_t at = err.find("not the "), need = at == std::string::npos ? 0 : (size_t)std::atol(err.c_str() + at + 8) / 4;
    if (!need) fail("a small net's shape is refused: " + err);
    std::vector<float> w(need);
    u32 x = 1;
    for (size_t i = 0; i < need; ++i) w[i] = i < 9 ? 1.f : (float)((x = x * 1664525u + 1013904223u) >> 16) / 327680.f - 0.1f;
    for (size_t i = 3; i + 7 <= size; i += 7)
      std::memcpy(&w[((size_t)data[i] | (size_t)data[i + 1] << 8 | (size_t)data[i + 2] << 16) % need], data + i + 3, 4);
    bytes.append((const char*)w.data(), 4 * need);
  }
  if (!n.parse(bytes, err)) return;
  a.nn = std::move(n);
  a.nn.lexicon = a.lex.name;
  static const char* const boards[] = {
      "15/15/15/15/15/15/15/15/15/15/15/15/15/15/15 AEINRS?/ 0/0 0",
      "15/15/15/15/15/15/15/7CAT5/7A7/7T7/15/15/15/15/15 ABDEOST/ 10/12 0"};
  for (const char* cgp : boards) {
    run(a, std::string("cgp ") + cgp);
    const Position P = Position::from_game(a.game);
    NeuralNet::Workspace ws;
    const NetEval e = a.nn.eval(P.board, P.rack, P.unseen, P.my_score, P.opp_score, P.bag_n, P.opp_n, P.zeros, ws);
    for (float p : {e.win, e.draw, e.loss})
      if (!(p >= 0.f && p <= 1.f)) fail("a net's chance that is not between 0 and 1");
    if (!std::isfinite(e.spread)) fail("a net's margin that is not a number");
    run(a, a.nn.after ? "nn moves 3" : "nn eval");
    if (data[0] != 't' && !(data[0] & 8)) continue;  // half of the inputs play, which takes far longer
    run(a, "player champion:nnblend=0.5");
    run(a, "go movetime 10");
    if (a.nn.after) {
      run(a, "player champion:nnprior=1");
      run(a, "go movetime 10");
    }
  }
  a.engine.reset();
  a.nn = NeuralNet();
}

}  // namespace

extern "C" int LLVMFuzzerInitialize(int* argc, char*** argv) {
  (void)argc;
  const std::string me = (*argv)[0];
  const size_t at = me.rfind("fuzz_");
  if (at != std::string::npos) g_target = me.substr(at + 5);
  g_tmp = std::string(access("/dev/shm", W_OK) == 0 ? "/dev/shm" : "/tmp") + "/tf-fuzz-" + std::to_string(getpid());
  std::cout.rdbuf(g_out.rdbuf());
  std::cerr.setstate(std::ios::failbit);
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  if (g_target == "proto") fuzz_proto(data, size);
  else if (g_target == "cgp") fuzz_cgp(data, size);
  else if (g_target == "gcg") fuzz_gcg(data, size);
  else if (g_target == "kwg") fuzz_lexicon(".kwg", data, size);
  else if (g_target == "words") fuzz_lexicon(".txt", data, size);
  else if (g_target == "klv") fuzz_leaves(".klv2", data, size);
  else if (g_target == "leaves") fuzz_leaves(".leaves", data, size);
  else if (g_target == "win") fuzz_win(data, size);
  else if (g_target == "net") fuzz_net(data, size);
  else fail("unknown target " + g_target);
  return 0;
}
