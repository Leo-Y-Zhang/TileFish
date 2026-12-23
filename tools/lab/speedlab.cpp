// Lab: simulation speed on a fixed set of positions, by tiles in the bag.  ./speedlab LEXICON GAMES ITERATIONS [CANDIDATES] [PLIES]
// Another version of the engine: -DENGINE='"/path/to/tilefish.cpp"'
#ifndef ENGINE
#define ENGINE "../../tilefish.cpp"
#endif
#define main tilefish_main
#include ENGINE
#undef main
#include <cstdio>
using namespace tf;
int main(int argc, char** argv) {
  App app;
  std::cout.setstate(std::ios::failbit);
  if (argc < 4 || !app.load_lexicon(argv[1], true)) return 1;
  const int games = std::atoi(argv[2]), iters = std::atoi(argv[3]), ncand = argc > 4 ? std::atoi(argv[4]) : 4, plies = argc > 5 ? std::atoi(argv[5]) : 2;
  MoveGen ref(&app.lex, &app.leaves);
  ref.set_shadow(false);  // the plain generator, so that every version is timed on the same positions
  const Simulator sim(&app.lex, &app.leaves, &app.wm);
  const int edge[] = {1, 8, 20, 40, 60, 87};
  double secs[5] = {0}, check[5] = {0};
  long plays[5] = {0};
  for (int g = 0; g < games; ++g) {
    Rng r(9000 + g);
    Game G;
    G.reset(r);
    for (int turn = 0; !G.over && G.bag.n > 0; ++turn) {
      const Position P = Position::from_game(G);
      if (turn % 3 == g % 3) {
        SimParams sp;
        sp.plies = plies;
        sp.time_limit = 1e9;
        sp.max_iterations = iters;
        sp.min_iterations = 1 << 30;
        sp.seed = 1000 * g + turn + 1;
        const auto cands = sim.candidates(P, ncand);
        const double t0 = now_s();
        const SimResult R = sim.run(P, cands, sp);
        int b = 0;
        while (P.bag_n >= edge[b + 1]) ++b;
        secs[b] += now_s() - t0;
        plays[b] += R.positions - (long)R.iterations * (long)cands.size();  // moves generated: without the candidates themselves
        for (const auto& c : R.cands) check[b] += c.mean_eq() + 100 * c.mean_win();
      }
      G.apply(app.lex, ref.generate_best(P.board, P.rack, Simulator::ctx_for(P)), r);
    }
  }
  double s = 0, c = 0;
  long n = 0;
  for (int b = 0; b < 5; ++b) {
    std::printf("bag %2d-%2d: %6.1f us a move (%ld moves)\n", edge[b], edge[b + 1] - 1, 1e6 * secs[b] / std::max(1L, plays[b]), plays[b]);
    s += secs[b];
    c += check[b];
    n += plays[b];
  }
  std::printf("all: %.2f us a move, %.2f s, checksum %.4f\n", 1e6 * s / n, s, c);
}
