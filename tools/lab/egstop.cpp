// Lab: solves on 1 to 64 threads that are ended by the clock or by the user at any moment.
//   egstop LEXICON SOLVES SEED     Prints how late they end, and every result that no search may give.
#ifndef ENGINE
#define ENGINE "../../tilefish.cpp"
#endif
#define main tilefish_main
#include ENGINE
#undef main
using namespace tf;
int main(int argc, char** argv) {
  if (argc < 4) return 2;
  App app;
  std::streambuf* const cout_buf = std::cout.rdbuf(nullptr);
  if (!app.load_lexicon(argv[1], true)) return 1;
  std::cout.rdbuf(cout_buf);
  Rng rng((u64)std::atol(argv[3]));
  MoveGen gen(&app.lex, &app.leaves);
  std::vector<Position> all;
  for (int gi = 0; all.size() < 40; ++gi) {
    Rng rr(20000 + gi);
    Game g;
    g.reset(rr);
    while (!g.over && g.bag.n > 0) {
      const Position P = Position::from_game(g);
      g.apply(app.lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), rr);
    }
    if (!g.over) all.push_back(Position::from_game(g));
  }
  EndgameSolver eg(&app.lex, 18);
  std::map<int, std::vector<double>> late[2];
  int bad = 0, solved = 0, depths[4] = {};
  const int solves = std::atoi(argv[2]);
  for (int k = 0; k < solves; ++k) {
    const Position& P = all[rng.below((u32)all.size())];
    const int ts[] = {1, 2, 3, 4, 8, 64};
    const int trials[] = {0, 0, 1, 2};
    EndgameParams ep;
    ep.threads = ts[rng.below(6)];
    ep.tt_bits = rng.below(4) ? 18 : 1 + (int)rng.below(12);
    const bool user = rng.below(2);
    const double after = std::pow(10.0, -5 + 4.5 * rng.uniform());  // 10 microseconds to a third of a second
    ep.time_limit = user ? 100 : rng.below(20) ? after : 0;
    eg.set_trial(trials[rng.below(4)]);
    const double t0 = steady_s();
    std::thread stopper;
    if (user) stopper = std::thread([&]() {
      std::this_thread::sleep_for(std::chrono::duration<double>(after));
      g_stopped = steady_s();
    });
    const EndgameResult r = eg.solve(P.board, P.rack, P.unseen, P.zeros, ep);
    const double t1 = steady_s();
    if (user) {
      stopper.join();
      if (!r.solved) late[1][ep.threads].push_back(t1 - g_stopped);
      g_stopped = 0;
    } else if (!r.solved) {
      late[0][ep.threads].push_back(t1 - t0 - ep.time_limit);
    }
    solved += r.solved;
    ++depths[r.depth < 0 ? 0 : r.depth == 0 ? 1 : r.depth < 4 ? 2 : 3];
    EvalCtx ctx;
    ctx.allow_exchange = ctx.use_leaves = false;
    ctx.add_pass = true;
    std::vector<Move> legal;
    gen.generate_all(P.board, P.rack, ctx, legal);
    bool there = r.best.type != MT_PLACE;
    for (const Move& m : legal) there |= m.same_as(r.best);
    if (!there || std::abs(r.value) > 2000 || r.pv.empty() || !r.pv[0].same_as(r.best) || r.root.empty()) {
      ++bad;
      std::printf("BAD solve %d: threads %d, limit %g, user %d: %s value %d depth %d solved %d\n", k, ep.threads, after, user, move_str(P.board, r.best).c_str(), r.value, r.depth, r.solved);
    }
  }
  std::printf("%d solves, %d bad, %d solved; %d ended without a value, %d with that of depth 0, %d of 1 or 2, %d deeper\n", solves, bad, solved, depths[0], depths[1], depths[2], depths[3]);
  for (int u = 0; u < 2; ++u)
    for (auto& x : late[u]) {
      std::vector<double>& v = x.second;
      std::sort(v.begin(), v.end());
      std::printf("%s, %2d threads: %4zu not finished, late by %.2f ms (half), %.2f ms (95%%), %.2f ms at most\n", u ? "stopped by the user" : "stopped by the clock", x.first, v.size(),
                  1000 * v[v.size() / 2], 1000 * v[(size_t)(.95 * (double)(v.size() - 1))], 1000 * v.back());
    }
  return bad > 0;
}
