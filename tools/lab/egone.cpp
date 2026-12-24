// Lab: single endgames of the self-test, solved again and again.
//   egone LEXICON "SEED..." "TRIAL..." "THREADS..." TIMES LIMIT TT_BITS [verbose]
// One line a solve: seed, trial, threads, solved, value, depth, nodes, seconds.  First the budget solve of the self-test.
#ifndef ENGINE
#define ENGINE "../../tilefish.cpp"
#endif
#define main tilefish_main
#include ENGINE
#undef main
using namespace tf;
#ifdef NO_SHARED  // an engine from before the threads were counted
#define SHARED(er) 0
#else
#define SHARED(er) (er).threads
#endif
static std::vector<int> ints(const char* s) {
  std::vector<int> v;
  std::istringstream in(s);
  for (std::string x; in >> x;) {
    const size_t d = x.find('-');
    if (d != std::string::npos && d) for (int i = std::atoi(x.c_str()); i <= std::atoi(x.c_str() + d + 1); ++i) v.push_back(i);
    else v.push_back(std::atoi(x.c_str()));
  }
  return v;
}
int main(int argc, char** argv) {
  if (argc < 8) return 2;
  App app;
  std::streambuf* const cout_buf = std::cout.rdbuf(nullptr);
  if (!app.load_lexicon(argv[1], true)) return 1;
  std::cout.rdbuf(cout_buf);
  const auto seeds = ints(argv[2]), trials = ints(argv[3]), threads = ints(argv[4]);
  const int times = std::atoi(argv[5]);
  MoveGen gen(&app.lex, &app.leaves);
  struct Sum { int n = 0, open = 0, wrong = 0, first = 0; double secs = 0, most = 0; long nodes = 0; };
  std::map<std::pair<int, int>, Sum> sums;
  const bool brief = std::getenv("BRIEF") != nullptr;  // only what went wrong or took long
  EndgameSolver one(&app.lex, 18), several(&app.lex, 18);
  int left = std::getenv("MOST") ? std::atoi(std::getenv("MOST")) : 1 << 30;  // endgames
  for (const int gi : seeds) {
    Rng rr(9000 + gi);
    Game g;
    g.reset(rr);
    while (!g.over && (g.bag.n > 0 || g.rack[0].n + g.rack[1].n > 11)) {
      const Position P = Position::from_game(g);
      g.apply(app.lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), rr);
    }
    if (g.over) continue;
    const Position P = Position::from_game(g);
    EndgameParams ep;
    ep.tt_bits = 18;
    ep.max_nodes = 10000;
    const EndgameResult alone = one.solve(P.board, P.rack, P.unseen, P.zeros, ep);
    if (!alone.solved || alone.nodes < 1000) continue;
    if (left-- <= 0) break;
    if (!brief) std::printf("seed %d alone: value %d depth %d nodes %ld %.4f s, %zu moves, %d and %d tiles\n", gi, alone.value, alone.depth, alone.nodes, alone.seconds,
                alone.root.size(), P.rack.n, P.unseen.n);
    ep.max_nodes = 0;
    ep.time_limit = std::atof(argv[6]);
    ep.tt_bits = std::atoi(argv[7]);
    ep.verbose = argc > 8;
    for (int k = 0; k < times; ++k)
      for (const int trial : trials)
        for (const int t : threads) {
          several.set_trial(trial);
          ep.threads = t;
          const EndgameResult er = several.solve(P.board, P.rack, P.unseen, P.zeros, ep);
          Sum& S = sums[{trial, t}];
          const bool first = !er.root.empty() && !er.root[0].first.same_as(er.best);
          ++S.n;
          S.open += !er.solved;
          S.wrong += er.solved && er.value != alone.value;
          S.first += er.solved && first;
          S.secs += er.seconds;
          S.most = std::max(S.most, er.seconds);
          S.nodes += er.nodes;
          if (brief && er.solved && er.value == alone.value && !first && er.seconds < 20) continue;
          if (first) std::printf("NOT FIRST ");
          std::printf("%s seed %d trial %d threads %d: solved %d value %d depth %d nodes %ld %.4f s, %d worked\n",
                      er.solved && er.value == alone.value ? "ok  " : er.solved ? "WRONG" : "OPEN", gi, trial, t, er.solved ? 1 : 0, er.value, er.depth,
                      er.nodes, er.seconds, SHARED(er));
          std::fflush(stdout);
        }
  }
  for (const auto& x : sums)
    std::printf("trial %d threads %2d: %4d solves, %d open, %d wrong, %d with another move first; %.2f s together, longest %.3f s, %ld nodes\n", x.first.first, x.first.second,
                x.second.n, x.second.open, x.second.wrong, x.second.first, x.second.secs, x.second.most, x.second.nodes);
}
