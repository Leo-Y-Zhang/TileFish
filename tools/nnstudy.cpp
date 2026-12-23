// SPDX-License-Identifier: GPL-3.0-or-later
//
// nnstudy: does the net's second opinion pick better moves?  (docs/NEURAL.md, stage 2)
//
// Development positions only, no match games.  For each position a simulation like the
// engine's picks the finalists; the net then judges the positions where their play-outs stop
// (Simulator::look, with nobody left out); and last, every finalist is played out to the end
// of the game many times by static players, on deals of its own.  tools/nnstudy.py replays
// any rule for combining the first two and scores its choices on the third.
//
//   g++ -O3 -std=c++17 -pthread tools/nnstudy.cpp -o nnstudy
//   ./nnstudy LEXICON NET.nn NPOS SEED [first F] [sim SECONDS] [deals D] [play N] [finalists K]
//             [margin M] [root R] [quick T,T,...] [tries "PLAYER;PLAYER;..."] [lo BAG] [hi BAG] [threads T] > study.jsonl
//
// Late positions too (`lo 2 hi 7`), where the search plays out to the end of the game and no net is asked by it.
//
// Position number i depends only on SEED and i, so jobs with different `first` add up to one
// study.  Each thread works on a position of its own.  One JSON object a line:
//   i, bag, spread     the position's number, tiles in the bag, spread for the side to move
//   m, post, n, st     the finalists, best first; the simulation's value of each, its iterations, static equity
//   q                  with `quick`: {seconds: the finalist that a simulation of that length picks, -1: none},
//                      with `tries` {PLAYER: the finalist that the whole engine with these settings picks}
//   d                  [finalist][deal]: the net's estimate less the win model's, 0 to 1
//   a                  the net's estimate of the chance of winning after each finalist: one look each if the
//                      net judges positions after a move, else the mean over R racks dealt to the opponent
//   as                 the final spread it expects after each, in points (nets of the view after a move only)
//   ms                 thousandths of a second a net pass took
//   t, tse             chance of winning when played out, less the first finalist's, and its error
//   e                  the same for the final spread, in points;  t0: the first one's own chance
#define main tilefish_main
#include "../tilefish.cpp"
#undef main
#include <cstdio>

using namespace tf;

namespace {

struct Args {
  std::string lexicon, net;
  int npos = 0, first = 0, deals = 128, play = 1000, finalists = 6, root = 16, lo = 8, hi = 86, threads = 4;
  std::vector<std::string> quick, tries;
  u64 seed = 0;
  double sim = 4, margin = 0.05;
};

// A position of a game between two static players, stopped at a bag size drawn from [lo, hi].
Position make_position(const App& app, MoveGen& gen, const Args& a, int i) {
  for (Rng rng(mix64(a.seed) ^ mix64(0x5D0D1ULL + (u64)i * 0x9E3779B97F4A7C15ULL));;) {
    Game g;
    g.reset(rng);
    const int target = a.lo + (int)rng.below((u32)(a.hi - a.lo + 1));
    while (!g.over && g.bag.n > target) {
      const Position Q = Position::from_game(g);
      g.apply(app.lex, gen.generate_best(Q.board, Q.rack, Simulator::ctx_for(Q)), rng);
    }
    if (g.over || g.bag.n < a.lo) continue;
    Position P = Position::from_game(g);
    P.has_opp_last = false;  // no inference: the opponent's rack is a uniform draw
    return P;
  }
}

std::string list(const std::vector<double>& v, const char* format) {
  std::string s = "[";
  for (size_t i = 0; i < v.size(); ++i) s += (i ? "," : "") + fmt(format, v[i]);
  return s + "]";
}

std::string study(const App& app, const Simulator& sim, Engine& engine, MoveGen& gen, NeuralNet::Workspace& ws, const Args& a, int i) {
  const Position P = make_position(app, gen, a, i);
  EngineConfig cfg;
  std::string err;
  if (!EngineConfig::parse("champion", cfg, err)) return "";
  SimParams sp = cfg.sim;
  sp.threads = 1;
  sp.time_limit = a.sim;
  sp.seed = mix64(a.seed * 1000003 + (u64)i) | 1;
  const SimResult R = sim.run(P, sim.candidates(P, sp.max_candidates), sp);
  int n = 0;
  while (n < (int)R.cands.size() && n < a.finalists && R.cands[n].n >= 2 && R.cands[0].post - R.cands[n].post <= a.margin) ++n;
  std::string out = fmt("{\"i\":%d,\"bag\":%d,\"spread\":%d,\"m\":[", i, P.bag_n, P.my_score - P.opp_score);
  std::vector<double> post, iterations, equity;
  std::vector<Move> moves;
  for (int c = 0; c < n; ++c) {
    moves.push_back(R.cands[c].move);
    post.push_back(R.cands[c].post);
    iterations.push_back(R.cands[c].n);
    equity.push_back(R.cands[c].static_eq);
    out += std::string(c ? "," : "") + "\"" + move_str(P.board, moves.back()) + "\"";
  }
  out += "],\"post\":" + list(post, "%.5f") + ",\"n\":" + list(iterations, "%.0f") + ",\"st\":" + list(equity, "%.2f");
  const size_t picks = a.quick.size() + a.tries.size();
  for (size_t q = 0; q < picks; ++q) {
    const u64 seed = mix64(sp.seed ^ (0x717569636BULL + q)) | 1;
    const std::string& name = q < a.quick.size() ? a.quick[q] : a.tries[q - a.quick.size()];
    Move best;
    if (q < a.quick.size()) {
      SimParams brief = sp;
      brief.time_limit = std::atof(name.c_str());
      brief.seed = seed;
      best = sim.run(P, sim.candidates(P, sp.max_candidates), brief).cands[0].move;
    } else {
      EngineConfig player;
      if (!EngineConfig::parse(name, player, err)) return "";
      player.sim.seed = seed;
      best = engine.choose(P, player).move;
    }
    int at = -1;
    for (int c = 0; c < n; ++c)
      if (moves[(size_t)c].same_as(best)) at = c;
    out += (q ? ",\"" : ",\"q\":{\"") + name + "\":" + std::to_string(at) + (q + 1 == picks ? "}" : "");
  }
  if (n < 2) return out + "}";
  {
    std::vector<double> first((size_t)n, 0.0), points;
    int asked = 0;
    SimParams stop = sp;  // play-outs that stop right after our move
    stop.plies = 0;
    stop.nn_weight = 1;
    stop.nn_k = n;
    stop.nn_margin = 1;
    stop.nn_tau = 0;
    stop.nn_deals = app.nn.after ? 1 : a.root;
    stop.prune_z = 1e9;
    SimResult copy = R;
    const auto once = [&](const Simulator::Leaf& l, int) {
      const float s = net_opinion(app.nn, l, app.leaves, app.wm, ws);
      first[(size_t)(asked++ % n)] += (1.0 - s) / stop.nn_deals;
      return s;
    };
    sim.look(P, copy, stop, once, 1e9);
    if (asked == n * stop.nn_deals) out += ",\"a\":" + list(first, "%.5f");
    for (int c = 0; app.nn.after && c < n; ++c) {
      const Position A = P.after(app.lex, moves[(size_t)c]);
      points.push_back(app.nn.eval_after(A.board, A.rack, A.unseen, A.my_score, A.opp_score, A.bag_n, A.opp_n, A.zeros,
                                         app.leaves, app.wm, ws).spread);
    }
    if (!points.empty()) out += ",\"as\":" + list(points, "%.3f");
  }

  // The net's look: on one thread it asks about deal 0 for every finalist, then deal 1, and so on.
  std::vector<double> gaps;
  double spent = 0;
  SimParams lp = sp;
  lp.nn_weight = 1;
  lp.nn_k = n;
  lp.nn_margin = 1;
  lp.nn_tau = 0;
  lp.nn_deals = a.deals;
  lp.prune_z = 1e9;  // nobody is left out
  SimResult copy = R;
  const auto judge = [&](const Simulator::Leaf& l, int) {
    const double t0 = now_s();
    const float s = net_opinion(app.nn, l, app.leaves, app.wm, ws);
    spent += now_s() - t0;
    gaps.push_back(l.side == 0 ? (double)s - l.win : (double)l.win - s);
    return s;
  };
  sim.look(P, copy, lp, judge, 1e9);
  if (gaps.size() == (size_t)n * (size_t)a.deals) {  // else a play-out ended its game and the order is lost
    out += ",\"d\":[";
    for (int c = 0; c < n; ++c) {
      std::vector<double> row;
      for (int k = 0; k < a.deals; ++k) row.push_back(gaps[(size_t)(k * n + c)]);
      out += (c ? "," : "") + list(row, "%.4f");
    }
    out += fmt("],\"ms\":%.2f", 1e3 * spent / (double)gaps.size());
  }

  SimParams full = sp;  // to the end of the game, every finalist on the same new deals, nobody left out
  full.plies = 1000;
  full.time_limit = 1e9;
  full.max_iterations = a.play;
  full.min_iterations = 1 << 30;
  full.seed = mix64(sp.seed ^ 0x7472757468ULL) | 1;
  const SimResult T = sim.run(P, moves, full);
  std::vector<const SimCandidate*> at;
  for (const Move& m : moves)
    for (const auto& c : T.cands)
      if (c.move.same_as(m)) {
        at.push_back(&c);
        break;
      }
  if ((int)at.size() != n) return "";
  std::vector<double> t, tse, e;
  double t0 = 0;
  for (float w : at[0]->win) t0 += w;
  for (const SimCandidate* c : at) {
    const size_t N = std::min(c->win.size(), at[0]->win.size());
    double s = 0, s2 = 0, q = 0;
    for (size_t k = 0; k < N; ++k) {
      const double x = (double)c->win[k] - at[0]->win[k];
      s += x;
      s2 += x * x;
      q += (double)c->eq[k] - at[0]->eq[k];
    }
    const double mean = s / (double)N;
    t.push_back(mean);
    tse.push_back(std::sqrt(std::max(0.0, s2 / (double)N - mean * mean) / (double)(N - 1)));
    e.push_back(q / (double)N);
  }
  return out + ",\"t\":" + list(t, "%.5f") + ",\"tse\":" + list(tse, "%.5f") + ",\"e\":" + list(e, "%.2f") +
         fmt(",\"t0\":%.4f}", t0 / (double)at[0]->win.size());
}

}  // namespace

int main(int argc, char** argv) {
  Args a;
  bool ok = argc >= 5 && argc % 2 == 1;
  if (ok) {
    a.lexicon = argv[1];
    a.net = argv[2];
    a.npos = std::atoi(argv[3]);
    a.seed = std::strtoull(argv[4], nullptr, 10);
  }
  for (int i = 5; ok && i + 1 < argc; i += 2) {
    const std::string k = argv[i];
    const double v = std::atof(argv[i + 1]);
    if (k == "quick" || k == "tries") {
      std::istringstream in(argv[i + 1]);
      for (std::string t; std::getline(in, t, k == "quick" ? ',' : ';');) (k == "quick" ? a.quick : a.tries).push_back(t);
      continue;
    }
    if (k == "first") a.first = (int)v;
    else if (k == "sim") a.sim = v;
    else if (k == "deals") a.deals = (int)v;
    else if (k == "play") a.play = (int)v;
    else if (k == "finalists") a.finalists = (int)v;
    else if (k == "margin") a.margin = v;
    else if (k == "root") a.root = (int)v;
    else if (k == "lo") a.lo = (int)v;
    else if (k == "hi") a.hi = (int)v;
    else if (k == "threads") a.threads = (int)v;
    else ok = false;
  }
  if (!ok || a.npos < 1 || a.lo < 1 || a.hi < a.lo || a.hi > 86 || a.deals < 2 || a.play < 2 || a.root < 1 || a.threads < 1) {
    std::fprintf(stderr, "usage: nnstudy LEXICON NET.nn NPOS SEED [first F] [sim SECONDS] [deals D] [play N] [finalists K]\n"
                         "               [margin M] [root R] [quick T,T,...] [tries \"PLAYER;PLAYER;...\"] [lo BAG] [hi BAG]\n"
                         "               [threads T]\n");
    return 2;
  }
  App app;
  std::string err;
  std::cout.setstate(std::ios::failbit);  // the engine's own messages stay out of the study
  if (!app.load_lexicon(a.lexicon, true)) return 1;
  if (!app.nn.load(a.net, err) || app.nn.lexicon != app.lex.name) {
    std::fprintf(stderr, "nnstudy: %s\n", err.empty() ? "the net was trained with another word list" : err.c_str());
    return 1;
  }
  for (const std::string& player : a.tries) {
    EngineConfig c;
    if (!EngineConfig::parse(player, c, err) || (c.sim.nn_prior > 0 && !app.nn.after)) {
      std::fprintf(stderr, "nnstudy: %s: %s\n", player.c_str(), err.empty() ? "this net does not judge positions after a move" : err.c_str());
      return 2;
    }
  }
  const Simulator sim(&app.lex, &app.leaves, &app.wm);
  std::atomic<int> next{a.first};
  std::atomic<bool> failed{false};
  std::mutex print;
  std::vector<std::thread> pool;
  for (int t = 0; t < a.threads; ++t)
    pool.emplace_back([&]() {
      MoveGen gen(&app.lex, &app.leaves);
      NeuralNet::Workspace ws;
      Engine engine(&app.lex, &app.leaves, &app.wm);
      engine.set_net(&app.nn);
      for (int i = next.fetch_add(1); i < a.first + a.npos; i = next.fetch_add(1)) {
        const std::string line = study(app, sim, engine, gen, ws, a, i);
        const std::lock_guard<std::mutex> hold(print);
        if (line.empty()) failed = true;
        else std::printf("%s\n", line.c_str());
        std::fflush(stdout);
      }
    });
  for (auto& t : pool) t.join();
  return failed ? 1 : 0;
}
