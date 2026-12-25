// Lab: the endgame solvers with less to remember.   rev88b LEXICON POSITIONS MODE THREADS EVERY
#define main tilefish_main
#include ENGINE
#undef main
using namespace tf;
int main(int argc, char** argv) {
  if (argc < 6) return 2;
  const std::string mode = argv[3];
  const int T = std::atoi(argv[4]), every = std::atoi(argv[5]);
  App app;
  std::streambuf* const cb = std::cout.rdbuf(nullptr);
  if (!app.load_lexicon(argv[1], true)) return 1;
  std::cout.rdbuf(cb);
  Rng rng(1);
  if (mode == "bag") {
    PreEndgameSolver one(&app.lex, &app.leaves);
    Simulator sim(&app.lex, &app.leaves, &app.wm);
    LateSolver late(&app.lex, &app.leaves, &sim, &one);
    EndgameSolver es(&app.lex, 18);
    es.beside(T);
    MoveGen gen(&app.lex, &app.leaves);
    Rng r(4242);
    for (int g = 0; g < every; ++g) {
      Game G;
      G.reset(r);
      while (!G.over) {
        const Position P = Position::from_game(G);
        if (P.bag_n >= 1 && P.bag_n <= 4) {
          std::vector<Move> legal, best;
          gen.generate_all(P.board, P.rack, Simulator::ctx_for(P), legal);
          sort_by_equity(legal);
          Rack pool = P.rack;
          pool.add_all(P.unseen);
          es.best_plays(P.board, P.rack, pool, gen, P.bag_n, 10, best);
          int bad = 0;  // best_plays lists no exchanges
          std::vector<Move> places;
          for (const Move& m : legal)
            if (m.type != MT_EXCHANGE) places.push_back(m);
          for (size_t i = 0; i < best.size() && i < places.size(); ++i) bad += std::fabs(best[i].equity - places[i].equity) > 0.01f;
          std::string said;
          if (P.bag_n == 1) {
            const PegResult R = one.solve(P, 12, 1.0, T);
            said = fmt("peg rows %d %s", (int)R.rows.size(), R.rows.empty() ? "" : move_str(P.board, R.rows[0].move).c_str());
          } else {
            const LateResult R = late.solve(P, 1.5, T, 5);
            said = fmt("late rows %d endgames %ld %s", (int)R.rows.size(), R.endgames, R.rows.empty() ? "" : move_str(P.board, R.rows[0].move).c_str());
          }
          std::printf("game %d bag %d best_plays_bad %d of %d  %s\n", g, P.bag_n, bad, (int)best.size(), said.c_str());
          std::fflush(stdout);
        }
        G.apply(app.lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), r);
      }
    }
    return 0;
  }
  std::ifstream in(argv[2]);
  EndgameSolver es(&app.lex, 18);
  if (mode != "solve") es.beside(T);
  int n = 0, bad = 0, done = 0;
  double spent = 0;
  long total = 0;
  for (std::string line; std::getline(in, line);) {
    const size_t t = line.find('\t');
    if (t == std::string::npos || n++ % every) continue;
    Game g;
    std::string err;
    if (!from_cgp(trim(line.substr(t + 1)), app.lex, g, rng, err)) return 3;
    const Position P = Position::from_game(g);
    const int i = std::atoi(line.c_str());
    if (mode == "lists") {
      Rng r(77 + i);
      const int b = es.check_move_source(P.board, P.rack, P.unseen, r, 2);
      bad += b;
      ++done;
      if (b) std::printf("%d MISMATCHES %d\n", i, b);
      continue;
    }
    EndgameParams ep;
    if (mode == "fixed") {  // the same work whatever is remembered: value, nodes and move have to be the same
      ep.max_nodes = std::getenv("NODES") ? std::atoi(std::getenv("NODES")) : 60;
    } else {
      if (P.rack.n + P.unseen.n > 9) continue;
      ep.time_limit = 8;
      ep.threads = T;
    }
    const EndgameResult er = es.solve(P.board, P.rack, P.unseen, P.zeros, ep);
    spent += er.seconds;
    total += er.nodes;
    if (mode == "fixed") std::printf("%d %d %d %d %ld %s\n", i, (int)er.solved, er.value, er.depth, er.nodes, move_str(P.board, er.best).c_str());
    else std::printf("%d %d %d\n", i, (int)er.solved, er.value);
    std::fflush(stdout);
  }
  if (mode == "fixed") std::fprintf(stderr, "seconds %.2f nodes %ld\n", spent, total);
  if (mode == "lists") std::printf("lists: %d positions, %d mismatches\n", done, bad);
  return 0;
}
