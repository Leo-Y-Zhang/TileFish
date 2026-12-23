// Lab: how good are the engine's moves with one tile in the bag, within a time limit?
//
//   g++ -O3 -march=native -std=c++17 -pthread [-DENGINE='"/tmp/other.cpp"'] tools/lab/peglab.cpp -o peglab
//   ./peglab positions LEXICON GAMES SEED > POSITIONS.tsv        positions of games between static players: number, CGP
//   ./peglab ask LEXICON POSITIONS.tsv MS THREADS EVERY FROM > PICKS.tsv
//   ./peglab value LEXICON POSITIONS.tsv SECS THREADS PICKS.tsv... >> VALUES.tsv
//       what each move picked is worth: for every tile that may be drawn the endgame after it is solved, SECS seconds at most;
//       number, move, chance of winning, points, how much of the weight was solved to the end
#ifndef ENGINE
#define ENGINE "../../tilefish.cpp"
#endif
#define main tilefish_main
#include ENGINE
#undef main
#include <cstdio>
#include <set>

using namespace tf;

static void parallel(size_t n, int threads, const std::function<void(size_t, int)>& work) {
  std::atomic<size_t> next{0};
  std::vector<std::thread> pool;
  for (int t = 0; t < threads; ++t)
    pool.emplace_back([&, t]() {
      for (size_t k = next.fetch_add(1); k < n; k = next.fetch_add(1)) work(k, t);
    });
  for (auto& t : pool) t.join();
}

int main(int argc, char** argv) {
  const std::string mode = argc > 1 ? argv[1] : "";
  if (argc < 5) return 2;
  App app;
  std::streambuf* const buf = std::cout.rdbuf(nullptr);
  if (!app.load_lexicon(argv[2], true)) return 1;
  std::cout.rdbuf(buf);
  if (mode == "positions") {
    MoveGen gen(&app.lex, &app.leaves);
    const int games = std::atoi(argv[3]);
    const u64 seed = std::strtoull(argv[4], nullptr, 10);
    for (int k = 0; k < games; ++k) {
      Rng rng(mix64(seed) ^ mix64(0x706567ULL + (u64)k * 0x9E3779B97F4A7C15ULL));
      Game g;
      g.reset(rng);
      for (int turn = 0; !g.over && turn < 100; ++turn) {
        if (g.bag.n == 1) std::printf("%d\t%s\n", 100 * k + turn, to_cgp(g, "", true).c_str());
        const Position P = Position::from_game(g);
        g.apply(app.lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), rng);
      }
    }
    return 0;
  }
  std::vector<std::pair<int, std::string>> all;
  {
    std::ifstream in(argv[3]);
    for (std::string line; std::getline(in, line);) {
      const size_t t = line.find('\t');
      if (t != std::string::npos) all.push_back({std::atoi(line.c_str()), trim(line.substr(t + 1))});
    }
  }
  const auto position = [&](const std::string& cgp) {
    Game g;
    std::string err;
    Rng rng(1);
    if (!from_cgp(cgp, app.lex, g, rng, err)) {
      std::fprintf(stderr, "peglab: %s\n", err.c_str());
      std::exit(1);
    }
    return Position::from_game(g);
  };
  std::mutex print;
  if (mode == "ask") {
    const double limit = std::atof(argv[4]) / 1000;
    const int threads = std::atoi(argv[5]), every = std::atoi(argv[6]), from = std::atoi(argv[7]);
    std::vector<std::pair<int, std::string>> mine;
    for (size_t k = 0; k < all.size(); ++k)
      if ((int)(k % (size_t)every) == from) mine.push_back(all[k]);
    EngineConfig cfg;
    std::string err;
    EngineConfig::parse("champion", cfg, err);
    std::vector<std::unique_ptr<PreEndgameSolver>> solver;
    for (int t = 0; t < threads; ++t) solver.emplace_back(new PreEndgameSolver(&app.lex, &app.leaves));
    parallel(mine.size(), threads, [&](size_t k, int t) {
      const Position P = position(mine[k].second);
      const PegResult R = solver[(size_t)t]->solve(P, cfg.peg_candidates, limit, 1);
      const std::string move = R.rows.empty() ? "?" : move_str(P.board, R.rows[0].move);
      const std::lock_guard<std::mutex> hold(print);
      std::printf("%d\t%s\t%.4f\t%.2f\t%d\t%.4f\n", mine[k].first, move.c_str(), R.rows.empty() ? 0 : R.rows[0].win, R.rows.empty() ? 0 : R.rows[0].spread,
                  !R.rows.empty() && R.rows[0].exact ? 1 : 0, R.seconds);
    });
    return 0;
  }
  // value
  const double secs = std::atof(argv[4]);
  const int threads = std::atoi(argv[5]);
  std::map<int, std::string> cgp(all.begin(), all.end());
  std::set<std::pair<int, std::string>> ask;
  for (int a = 6; a < argc; ++a) {
    std::ifstream in(argv[a]);
    for (std::string line; std::getline(in, line);) {
      const size_t t = line.find('\t'), u = line.find('\t', t + 1);
      if (u != std::string::npos && line.substr(t + 1, u - t - 1) != "?") ask.insert({std::atoi(line.c_str()), line.substr(t + 1, u - t - 1)});
    }
  }
  const std::vector<std::pair<int, std::string>> jobs(ask.begin(), ask.end());
  std::vector<std::unique_ptr<EndgameSolver>> solver;
  for (int t = 0; t < threads; ++t) solver.emplace_back(new EndgameSolver(&app.lex, 20));
  parallel(jobs.size(), threads, [&](size_t k, int t) {
    const Position P = position(cgp[jobs[k].first]);
    Move m;
    std::string err;
    if (!parse_move(P.board, jobs[k].second, m, err) || m.type != MT_PLACE) return;
    m.score = (i16)score_move(P.board, m);
    Board b = P.board;
    b.place(app.lex, m);
    double win = 0, points = 0, exact = 0;
    for (int L = 0; L < NLET; ++L) {
      if (!P.unseen.c[L]) continue;
      Rack mine = P.rack, theirs = P.unseen;
      mine.sub_all(m.used());
      mine.add(L);
      theirs.sub(L);
      EndgameParams ep;
      ep.time_limit = secs;
      const EndgameResult er = solver[(size_t)t]->solve(b, theirs, mine, m.score ? 0 : P.zeros + 1, ep);
      const double w = (double)P.unseen.c[L] / P.unseen.n;
      const int spread = P.spread() + m.score - er.value;
      win += w * (spread > 0 ? 1.0 : spread == 0 ? 0.5 : 0.0);
      points += w * spread;
      exact += er.solved ? w : 0;
    }
    const std::lock_guard<std::mutex> hold(print);
    std::printf("%d\t%s\t%.5f\t%.2f\t%.3f\n", jobs[k].first, jobs[k].second.c_str(), win, points, exact);
    std::fflush(stdout);
  });
  return 0;
}
