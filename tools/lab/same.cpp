// Lab: does another version of the engine play the same?   (tools/lab/same.sh builds it once with each and compares)
//
//   ./same LEXICON SEED POSITIONS "SPEC;SPEC..." [THIN] > out.txt      (with 21 tiles and more in the bag only every THIN-th turn)
//
// Static games from SEED; at every turn the engine is asked with every SPEC.  One line for each answer: where, the move, the
// method, and every row with all its numbers, then the time it really took.  The engine's own clock counts work, not time
// (same.sh), so timed searches repeat exactly.
#define main tilefish_main
#include ENGINE
#undef main
#include <chrono>
#include <cstdio>
using namespace tf;

int main(int argc, char** argv) {
  if (argc < 5) return 2;
  App app;
  std::streambuf* const buf = std::cout.rdbuf(nullptr);
  if (!app.load_lexicon(argv[1], true)) return 1;
  std::cout.rdbuf(buf);
  std::vector<EngineConfig> ask;
  std::vector<std::string> names;
  std::istringstream is(argv[4]);
  for (std::string w; std::getline(is, w, ';');) {
    EngineConfig cfg;
    std::string err;
    if (!EngineConfig::parse(w, cfg, err)) {
      std::fprintf(stderr, "%s: %s\n", w.c_str(), err.c_str());
      return 2;
    }
    cfg.threads = cfg.sim.threads = 1;
    ask.push_back(cfg);
    names.push_back(w);
  }
  Engine engine(&app.lex, &app.leaves, &app.wm);
  MoveGen gen(&app.lex, &app.leaves);
  const int want = std::atoi(argv[3]), thin = argc > 5 ? std::max(1, std::atoi(argv[5])) : 1;
  int have = 0;
  for (u64 game = 0; have < want; ++game) {
    Rng rng(mix64(std::strtoull(argv[2], nullptr, 10) + game));
    Game g;
    g.reset(rng);
    for (int turn = 0; !g.over; ++turn) {
      const Position P = Position::from_game(g);
      const bool take = P.bag_n <= 20 || (turn + (int)game) % thin == 0;
      have += take;
      for (size_t q = 0; take && q < ask.size(); ++q) {
        const auto t0 = std::chrono::steady_clock::now();
        const Decision D = engine.choose(P, ask[q]);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        std::printf("%d.%d|%d|%s|%s|%s|d%d n%ld", (int)game, turn, P.bag_n, names[q].c_str(), move_str(P.board, D.move).c_str(),
                    D.method.c_str(), D.depth, D.nodes);
        for (const DecisionRow& r : D.rows)
          std::printf(" %s %.12g %.12g %.12g %d;", move_str(P.board, r.move).c_str(), r.static_eq, r.value, r.win, r.iterations);
        std::printf("|%.3f\n", ms);
      }
      g.apply(app.lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), rng);
    }
  }
  return 0;
}
