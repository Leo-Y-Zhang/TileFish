// Lab: endgames searched as LateSolver does it (who wins, few nodes, one thread): every result in a line, to compare two versions.
//   egwho LEXICON POSITIONS.tsv EVERY FROM     (results on the standard output, the time on the error output)
#ifndef ENGINE
#define ENGINE "../../tilefish.cpp"
#endif
#define main tilefish_main
#include ENGINE
#undef main
using namespace tf;
int main(int argc, char** argv) {
  if (argc < 5) return 2;
  App app;
  std::streambuf* const cout_buf = std::cout.rdbuf(nullptr);
  if (!app.load_lexicon(argv[1], true)) return 1;
  std::cout.rdbuf(cout_buf);
  const int every = std::atoi(argv[3]), from = std::atoi(argv[4]);
  EndgameSolver eg(&app.lex, 18);
  std::ifstream in(argv[2]);
  struct Effort { int depth; long nodes; double decided; };
  const Effort efforts[] = {{0, 600, 3}, {2, 600, 3}, {10, 3000, 4}, {40, 20000, 1000}, {10, 3000, 0}};
  double secs[5] = {};
  long nodes[5] = {}, n = 0;
  std::vector<Position> all;
  std::string line;
  for (int k = 0; std::getline(in, line); ++k) {
    if (k % every != from) continue;
    Game g;
    std::string err;
    Rng rng(1);
    if (!from_cgp(trim(line.substr(line.find('\t') + 1)), app.lex, g, rng, err)) return 1;
    all.push_back(Position::from_game(g));
  }
  for (int e = 0; e < 5; ++e)
    for (const Position& P : all)
      for (const int shift : {0, 20, -20}) {  // further from a draw or closer to it
        EndgameParams ep;
        ep.max_depth = efforts[e].depth;
        ep.work = efforts[e].nodes;
        ep.time_limit = 1000;
        ep.lead = (P.spread() + shift) % 60;
        ep.fresh = shift == 0;
        if (efforts[e].decided > 0)
          for (size_t d = 0; d < ep.decided.size(); ++d) ep.decided[d] = (int)std::ceil(efforts[e].decided * PreEndgameSolver::blur((int)d) * (d ? 1.0 : 1.5));
        const double t = steady_s();
        const EndgameResult r = eg.solve(P.board, P.rack, P.unseen, P.zeros, ep);
        secs[e] += steady_s() - t;
        nodes[e] += r.nodes;
        ++n;
        std::printf("%d %d %s %d %d %d %ld %zu", e, ep.lead, move_str(P.board, r.best).c_str(), r.value, r.solved ? 1 : 0, r.depth, r.nodes, r.pv.size());
        for (const auto& x : r.root) std::printf(" %d", x.second);
        std::printf("\n");
      }
  for (int e = 0; e < 5; ++e) std::fprintf(stderr, "effort %d: %.3f s, %ld nodes, %.0f nodes/s; ", e, secs[e], nodes[e], nodes[e] / secs[e]);
  std::fprintf(stderr, "%ld solves\n", n);
}
