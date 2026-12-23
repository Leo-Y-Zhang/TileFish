// Speed race: Tilefish's part (tools/race/run.sh builds and runs it).
//   positions LEXICON DIR GAMES               the positions of every task, as CGPs for all three engines
//   static    LEXICON FILE ROUNDS             best static play
//   sim       LEXICON FILE ROLLOUTS THREADS   simulation: 15 candidates, two plies, ROLLOUTS of each candidate
//   moves     LEXICON FILE N                  not timed: tiles in the bag, the N best static values of each position
//   endgame   LEXICON FILE MS THREADS         one line an endgame: its number, value, 1 if proven, seconds, depth
// Another version of the engine: -DENGINE='"/path/to/tilefish.cpp"'
#ifndef ENGINE
#define ENGINE "../../tilefish.cpp"
#endif
#define main tilefish_main
#include ENGINE
#undef main
#include <cstdio>
using namespace tf;

static std::string four_fields(const std::string& cgp) {
  std::istringstream in(cgp);
  std::string a, b, c, d;
  in >> a >> b >> c >> d;
  return a + " " + b + " " + c + " " + d;
}

static Position read(const App& app, const std::string& cgp, Game& g) {
  Rng rng(1);
  std::string err;
  if (!from_cgp(cgp, app.lex, g, rng, err)) {
    std::fprintf(stderr, "race_tilefish: %s: %s\n", cgp.c_str(), err.c_str());
    std::exit(1);
  }
  return Position::from_game(g);
}

static void write(const std::string& file, const std::vector<std::string>& lines) {
  std::ofstream out(file, std::ios::binary);
  for (const auto& s : lines) out << s << '\n';
}

// Midgame positions of 60 games of static self-play (7 to 80 tiles in the bag), in the order of
// play and shuffled; 20 positions for the simulations, one a game; and the first position with an
// empty bag of `games` other games.
static void positions(App& app, const std::string& dir, int games) {
  MoveGen gen(&app.lex, &app.leaves);
  gen.set_shadow(false);  // the plain generator, so that every version makes the same games
  std::vector<std::string> mid, sims, ends;
  for (int g = 0; g < 60; ++g) {
    Rng r(777 + g);
    Game G;
    G.reset(r);
    for (int turn = 0; !G.over && G.bag.n > 0; ++turn) {
      const Position P = Position::from_game(G);
      const std::string cgp = four_fields(to_cgp(G, "", true));
      if (P.bag_n >= 7 && P.bag_n <= 80) mid.push_back(cgp);
      if (g < 20 && turn == 2 + g % 9 && P.bag_n >= 20) sims.push_back(cgp);
      G.apply(app.lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), r);
    }
  }
  write(dir + "/static-played.cgp", mid);
  Rng r(4242);
  for (size_t i = mid.size(); i > 1; --i) std::swap(mid[i - 1], mid[r.below((u32)i)]);
  write(dir + "/static-shuffled.cgp", mid);
  write(dir + "/sim.cgp", sims);
  for (int g = 0; g < games; ++g) {
    Rng r2(20261223 + g);
    Game G;
    G.reset(r2);
    while (!G.over && G.bag.n > 0) {
      const Position P = Position::from_game(G);
      G.apply(app.lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), r2);
    }
    if (!G.over) ends.push_back(four_fields(to_cgp(G, "")));
  }
  write(dir + "/endgame.cgp", ends);
  std::printf("positions: %zu static, %zu simulations, %zu endgames\n", mid.size(), sims.size(), ends.size());
}

int main(int argc, char** argv) {
  if (argc < 5) return 2;
  const std::string task = argv[1];
  App app;
  std::streambuf* const cout_buf = std::cout.rdbuf(nullptr);
  if (!app.load_lexicon(argv[2], true)) return 1;
  std::cout.rdbuf(cout_buf);
  if (task == "positions") {
    positions(app, argv[3], std::atoi(argv[4]));
    return 0;
  }
  std::vector<Position> pos;
  std::ifstream in(argv[3]);
  for (std::string line; std::getline(in, line);) {
    Game g;
    pos.push_back(read(app, line, g));
  }
  if (task == "moves") {
    MoveGen gen(&app.lex, &app.leaves);
    const Simulator sim(&app.lex, &app.leaves, &app.wm);
    const int n = std::atoi(argv[4]);
    for (const Position& P : pos) {
      std::printf("%d", P.bag_n);
      if (n == 1) std::printf(" %.3f", (double)gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)).equity);
      else for (const Move& m : sim.candidates(P, n)) std::printf(" %.3f", (double)m.equity);
      std::printf("\n");
    }
    return 0;
  }
  if (task == "static") {
    MoveGen gen(&app.lex, &app.leaves);
    double best = 1e30, sum = 0;
    for (int round = 0; round < std::atoi(argv[4]); ++round) {
      const double t0 = now_s();
      sum = 0;
      for (const Position& P : pos) sum += gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)).equity;
      best = std::min(best, now_s() - t0);
    }
    std::printf("%.2f us/position, %zu positions, equity %.1f\n", 1e6 * best / pos.size(), pos.size(), sum);
    return 0;
  }
  if (argc < 6) return 2;
  if (task == "sim") {
    const Simulator sim(&app.lex, &app.leaves, &app.wm);
    double secs = 0;
    long nodes = 0, rollouts = 0;
    for (const Position& P : pos) {
      SimParams sp;
      sp.plies = 2;
      sp.time_limit = 1e9;
      sp.max_iterations = std::atoi(argv[4]);
      sp.min_iterations = 1 << 30;  // no candidate is dropped
      sp.threads = std::atoi(argv[5]);
      const auto cands = sim.candidates(P, 15);
      const double t0 = now_s();
      const SimResult R = sim.run(P, cands, sp);
      secs += now_s() - t0;
      nodes += R.positions;
      rollouts += (long)R.iterations * (long)cands.size();
    }
    std::printf("%.0f positions/s, %ld rollouts, %ld positions, %.2f s\n", nodes / secs, rollouts, nodes, secs);
    return 0;
  }
  EndgameSolver solver(&app.lex, 20);
  for (size_t i = 0; i < pos.size(); ++i) {
    const Position& P = pos[i];
    EndgameParams ep;
    ep.time_limit = std::atof(argv[4]) / 1000;
    ep.threads = std::atoi(argv[5]);
    const double t0 = now_s();
    const EndgameResult er = solver.solve(P.board, P.rack, P.unseen, P.zeros, ep);
    std::printf("%zu %d %d %.5f %d\n", i, er.value, er.solved ? 1 : 0, now_s() - t0, er.depth);
  }
}
