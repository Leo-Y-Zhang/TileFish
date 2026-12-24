// Lab: how good are the endgame solver's moves within a time limit?
//
//   g++ -O3 -march=native -std=c++17 -pthread [-DENGINE='"/tmp/other.cpp"'] tools/lab/eglab.cpp -o eglab
//   ./eglab LEXICON POSITIONS.tsv VALUES.tsv MS THREADS SECS [EVERY [FROM]]
//
// POSITIONS: i <tab> CGP, with the bag empty.  VALUES: i <tab> move <tab> win <tab> points <tab> 1 if exact; what a move
// is worth if both sides then play perfectly.  Every EVERY-th position from FROM on is solved for MS milliseconds, THREADS
// positions at a time, one thread each; moves whose value is not known are then solved to the end, SECS seconds at most,
// and added to VALUES.  SOLVE_THREADS in the environment gives each timed solve so many threads,
// MAX_NODES a budget in nodes instead of the time.  Prints what the moves lose against the best move known, a position.
#ifndef ENGINE
#define ENGINE "../../tilefish.cpp"
#endif
#define main tilefish_main
#include ENGINE
#undef main
#include <cstdio>

using namespace tf;

struct Known {
  double win = 0, points = 0;
  bool exact = false;
};
struct Job {
  int i = 0;
  std::string cgp, move;
  bool solved = false;
  int depth = 0;
  long nodes = 0;
  double secs = 0, points = 0;
};

int main(int argc, char** argv) {
  if (argc < 7) return 2;
  const std::string values = argv[3];
  const double limit = std::atof(argv[4]) / 1000, secs = std::atof(argv[6]);
  const int threads = std::atoi(argv[5]), every = argc > 7 ? std::atoi(argv[7]) : 1, from = argc > 8 ? std::atoi(argv[8]) : 0;
  const int solve_threads = std::getenv("SOLVE_THREADS") ? std::atoi(std::getenv("SOLVE_THREADS")) : 1;  // for each solve
  App app;
  std::streambuf* const cout_buf = std::cout.rdbuf(nullptr);
  if (!app.load_lexicon(argv[1], true)) return 1;
  std::cout.rdbuf(cout_buf);
  std::vector<Job> jobs;
  {
    std::ifstream in(argv[2]);
    int n = 0;
    for (std::string line; std::getline(in, line);) {
      const size_t t = line.find('\t');
      if (t == std::string::npos || n++ % every != from) continue;
      Job j;
      j.i = std::atoi(line.c_str());
      j.cgp = trim(line.substr(t + 1));
      jobs.push_back(j);
    }
  }
  std::map<std::pair<int, std::string>, Known> known;
  {
    std::ifstream in(values);
    for (std::string line; std::getline(in, line);) {
      std::vector<std::string> f;
      std::istringstream is(line);
      for (std::string x; std::getline(is, x, '\t');) f.push_back(x);
      if (f.size() < 5) continue;
      Known k;
      k.win = std::atof(f[2].c_str());
      k.points = std::atof(f[3].c_str());
      k.exact = f[4][0] == '1';
      known[{std::atoi(f[0].c_str()), f[1]}] = k;
    }
  }
  const auto position = [&](const Job& j) {
    Game g;
    std::string err;
    Rng rng(1);
    if (!from_cgp(j.cgp, app.lex, g, rng, err)) {
      std::fprintf(stderr, "eglab: position %d: %s\n", j.i, err.c_str());
      std::exit(1);
    }
    return Position::from_game(g);
  };
  const auto in_parallel = [&](size_t n, const std::function<void(size_t, EndgameSolver&)>& work) {
    std::atomic<size_t> next{0};
    std::vector<std::thread> pool;
    for (int t = 0; t < threads; ++t)
      pool.emplace_back([&]() {
        EndgameSolver solver(&app.lex, 20);
        for (size_t k = next.fetch_add(1); k < n; k = next.fetch_add(1)) work(k, solver);
      });
    for (auto& t : pool) t.join();
  };
  in_parallel(jobs.size(), [&](size_t k, EndgameSolver& solver) {
    Job& j = jobs[k];
    const Position P = position(j);
    EndgameParams ep;
    ep.time_limit = limit;
    ep.threads = solve_threads;
    if (const char* nodes = std::getenv("MAX_NODES")) ep.max_nodes = std::atol(nodes);
    const EndgameResult er = solver.solve(P.board, P.rack, P.unseen, P.zeros, ep);
    j.move = move_str(P.board, er.best);
    j.solved = er.solved;
    j.depth = er.depth;
    j.nodes = er.nodes;
    j.secs = er.seconds;
    j.points = P.spread() + er.value;
  });
  std::vector<size_t> ask;
  for (size_t k = 0; k < jobs.size(); ++k)
    if (!known.count({jobs[k].i, jobs[k].move})) ask.push_back(k);
  std::vector<Known> found(ask.size());
  in_parallel(ask.size(), [&](size_t a, EndgameSolver& solver) {
    const Job& j = jobs[ask[a]];
    const Position P = position(j);
    Known& K = found[a];
    if (j.solved) {
      K.points = j.points;
      K.exact = true;
    } else {
      Move m;
      std::string err;
      if (!parse_move(P.board, j.move, m, err)) {
        std::fprintf(stderr, "eglab: position %d: move %s: %s\n", j.i, j.move.c_str(), err.c_str());
        std::exit(1);
      }
      if (m.type == MT_PLACE) m.score = (i16)score_move(P.board, m);
      Board b = P.board;
      b.place(app.lex, m);
      Rack left = P.rack;
      left.sub_all(m.used());
      if (!left.n) {
        K.points = P.spread() + m.score + 2 * P.unseen.face();
        K.exact = true;
      } else {
        EndgameParams ep;
        ep.time_limit = secs;
        const EndgameResult er = solver.solve(b, P.unseen, left, m.type == MT_PLACE && m.score != 0 ? 0 : P.zeros + 1, ep);
        K.points = P.spread() + m.score - er.value;
        K.exact = er.solved;
      }
    }
    K.win = K.points > 0 ? 1.0 : K.points == 0 ? 0.5 : 0.0;
  });
  {
    std::ofstream out(values, std::ios::app | std::ios::binary);
    for (size_t a = 0; a < ask.size(); ++a) {
      const Job& j = jobs[ask[a]];
      known[{j.i, j.move}] = found[a];
      out << j.i << '\t' << j.move << '\t' << fmt("%.1f\t%.0f\t%d\n", found[a].win, found[a].points, found[a].exact ? 1 : 0);
    }
  }
  if (const char* picks = std::getenv("PICKS")) {  // every position's move, to be scored together with other runs
    std::ofstream out(picks, std::ios::binary);
    for (const Job& j : jobs) out << j.i << '\t' << j.move << '\t' << fmt("%d\t%d\t%ld\t%.6f\t%.0f\n", j.solved ? 1 : 0, j.depth, j.nodes, j.secs, j.points);
  }
  std::map<int, Known> best;
  for (const auto& k : known) {
    auto it = best.find(k.first.first);
    if (it == best.end() || k.second.points > it->second.points) best[k.first.first] = k.second;
  }
  double win = 0, points = 0, win2 = 0, nodes = 0, time = 0, depth = 0;
  int solved = 0, open = 0, worse = 0;
  for (const Job& j : jobs) {
    const Known &a = known[{j.i, j.move}], &b = best[j.i];
    const double d = 100 * (b.win - a.win);
    win += d;
    win2 += d * d;
    points += b.points - a.points;
    worse += b.points > a.points;
    open += !a.exact;
    solved += j.solved;
    nodes += (double)j.nodes;
    time += j.secs;
    depth += std::min(j.depth, 20);
  }
  const double n = (double)jobs.size();
  std::printf("%.0f positions, %.0f ms: loses %.3f +- %.3f of winning chance and %.3f points a position (%d moves not the best); solved %.1f%%, "
              "depth %.2f, %.0f nodes/s, %.1f ms a position; %zu new values, %d not exact\n",
              n, 1000 * limit, win / n, 1.96 * std::sqrt(std::max(0.0, win2 / n - win / n * (win / n)) / n), points / n, worse, 100 * solved / n,
              depth / n, nodes / std::max(1e-9, time), 1000 * time / n, ask.size(), open);
  return 0;
}
