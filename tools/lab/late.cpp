// Lab: what does the engine lose with 2 to 7 tiles in the bag?   (tools/lab/late.sh builds and runs it, late.py adds up)
//
//   ./late run LEXICON SEED GAMES PIECE PIECES THREADS SECS STRONG [KEY=VALUE...] > out/late-PIECE.jsonl
//       games PIECE, PIECE + PIECES, ... of GAMES between two players with a short search; every turn with 2 to 7 in the bag;
//       every STRONG-th game is judged by the strongest judge too; 14 games at a time, until SECS seconds are over
//   ./late check LEXICON SEED GAMES                 the play-outs of this file against the engine's own
//   ./late probe LEXICON SEED GAMES                 time and mistakes of the endgame solver by its budget
//
// A judge plays the rest of the game after a move, on deals of the unseen tiles that are all equally likely: the turns with
// tiles in the bag by a policy that sees only what the player sees, the endgame by the solver.
//   judge 0  static play while there are tiles in the bag
//   judge 1  a simulation at every such turn (k1 candidates, n1 deals)
//   judge 2  a long one (k2, n2), and the one-tile solver with one tile in the bag; more nodes for the solver
//   judge 3  static play to the end, no solver (for `check` only)
// Moves are chosen on one set of deals (A) and valued on another (B); with 2 tiles in the bag both are all 72 deals there are.
#define main tilefish_main
#include ENGINE
#undef main
#include <cstdio>
#include <mutex>
#include <unordered_map>

using namespace tf;

namespace {

std::map<std::string, double> opt = {{"k1", 10}, {"n1", 90}, {"k2", 30}, {"n2", 600}, {"peg2", 0.15}, {"nodes", 1500}, {"nodes2", 15000},
                                     {"safe", 40}, {"long", 6}, {"b", 500}, {"b2", 150}, {"decided", 5}, {"scale", 1}, {"batch", 14}, {"deals", 40}, {"each", 5}, {"table", 0}, {"jfrac", 3}, {"jdeals", 200}, {"roll", 10000}, {"only", -1}, {"lot", 16}, {"jscale", 0.03}, {"jp", 1}, {"s2", 4}, {"s2deals", 100}, {"cands", 30}, {"note", 0}, {"more", 0}, {"inner", 0}, {"wide", 0.5}, {"lead", 6}, {"statics", 336}};

SimParams champion(int deals, u64 seed) {
  EngineConfig cfg;
  std::string err;
  EngineConfig::parse("champion", cfg, err);
  SimParams sp = cfg.sim;
  sp.threads = 1;
  sp.time_limit = 1e9;
  sp.max_iterations = deals;
  sp.seed = seed | 1;
  sp.halve = true;
  return sp;
}

u64 rack_hash(const Rack& r) {
  u64 h = 0x9E37;
  for (int L = 0; L < NLET; ++L) h = mix64(h ^ (u64)(r.c[L] + 7 * L + 1));
  return h;
}

double won(int spread) { return spread > 0 ? 1.0 : spread == 0 ? 0.5 : 0.0; }

struct Tools {  // of one thread
  const App& app;
  Simulator sim;
  MoveGen gen;
  EndgameSolver eg;
  PreEndgameSolver peg;
  double t_eg = 0, t_plan = 0;
  long n_eg = 0, n_solved = 0, n_plan = 0;
  explicit Tools(const App& a) : app(a), sim(&a.lex, &a.leaves, &a.wm), gen(&a.lex, &a.leaves), eg(&a.lex, 18), peg(&a.lex, &a.leaves) {}
};

struct Deal {
  Rack opp;
  std::vector<u8> bag;  // drawn from the end
};

constexpr int B0 = 1 << 20;  // the first deal of set B

struct Table {  // one position
  Tools& T;
  const Position P;
  const u64 seed;
  const Rack* told = nullptr;  // the opponent's rack, if it is to be the same in every deal
  std::vector<Move> C;
  std::vector<u8> pool;
  Rack all;
  int kinds = 0;  // different letters among them: the solver has room for 16
  bool begun = false;
  std::unordered_map<u64, int> solved;
  std::unordered_map<u64, Move> plans;
  std::map<std::pair<int, int>, std::unordered_map<int, int>> known;  // (judge, move) -> deal -> final spread

  Table(Tools& t, const Position& p, u64 s) : T(t), P(p), seed(s) {
    all = P.rack;
    for (int L = 0; L < NLET; ++L)
      for (int j = 0; j < P.unseen.c[L]; ++j) {
        pool.push_back((u8)L);
        all.add(L);
      }
    for (int L = 0; L < NLET; ++L) kinds += all.c[L] > 0;
  }

  int add(const Move& m) {
    for (size_t i = 0; i < C.size(); ++i)
      if (C[i].same_as(m)) return (int)i;
    C.push_back(m);
    return (int)C.size() - 1;
  }

  int deals(int n) const { return P.bag_n == 2 ? 72 : P.bag_n == 1 ? 8 : P.bag_n == 0 ? 1 : n; }

  Deal deal(int k) const {
    if (told) {
      Rack rest = P.unseen;
      rest.sub_all(*told);
      Deal D;
      D.opp = *told;
      for (int L = 0; L < NLET; ++L)
        for (int j = 0; j < rest.c[L]; ++j) D.bag.push_back((u8)L);
      Rng rng(mix64(seed) ^ mix64((u64)k * 0x9E3779B97F4A7C15ULL + 78));
      for (size_t i = D.bag.size() - 1; i > 0; --i) std::swap(D.bag[i], D.bag[rng.below((u32)i + 1)]);
      return D;
    }
    std::vector<u8> t = pool;
    if (P.bag_n == 2) {  // all of them: which of the 9 is drawn first, which of the other 8 second
      k = (k >= B0 ? k - B0 : k) % 72;
      std::swap(t[8], t[(size_t)(k / 8)]);
      std::swap(t[7], t[(size_t)(k % 8)]);
    } else if (P.bag_n == 1) {
      std::swap(t[7], t[(size_t)(k % 8)]);
    } else if (P.bag_n > 2) {
      Rng rng(mix64(seed) ^ mix64((u64)k * 0x9E3779B97F4A7C15ULL + 77));
      for (size_t i = t.size() - 1; i > 0; --i) std::swap(t[i], t[rng.below((u32)i + 1)]);
    }
    Deal D;
    for (int i = 0; i < P.opp_n; ++i) D.opp.add(t[(size_t)i]);
    D.bag.assign(t.begin() + P.opp_n, t.end());
    return D;
  }

  int endgame(const Board& b, const Rack& me, const Rack& opp, int zeros, int base, long nodes) {
    EndgameParams ep;
    ep.time_limit = 1e9;
    ep.max_nodes = nodes;
    ep.tt_bits = 18;
    Rack two = me;  // too many letters for one table: each solve has its own
    for (int L = 0; L < NLET; ++L) two.add(L, opp.c[L]);
    ep.pool = kinds <= 16 ? &all : &two;
    ep.fresh = !begun || kinds > 16;
    ep.base = base;
    ep.safe = (int)opt["safe"];
    begun = true;
    const double t0 = now_s();
    const EndgameResult R = T.eg.solve(b, me, opp, zeros, ep);
    T.t_eg += now_s() - t0;
    ++T.n_eg;
    T.n_solved += R.solved;
    return R.value;
  }

  Move plan(int judge, const Board& b, const Rack& me, int mine, int theirs, int zeros, u64 h) {
    Position Q;
    Q.board = b;
    Q.rack = me;
    Q.my_score = mine;
    Q.opp_score = theirs;
    Q.zeros = zeros;
    Q.derive();
    if (judge == 0 || judge == 3) {
      EvalCtx ctx = Simulator::ctx_for(Q);
      if (opt["table"] > 0) std::exit(9);  // this engine has no such table
      return T.gen.generate_best(b, me, ctx);
    }
    const u64 key = mix64(h ^ rack_hash(me) ^ (u64)judge);
    const auto it = plans.find(key);
    if (it != plans.end()) return it->second;
    const double t0 = now_s();
    Move m;
    bool have = false;
    if (judge == 2 && Q.bag_n == 1) {
      const PegResult R = T.peg.solve(Q, 16, opt["peg2"], 1);
      if (!R.rows.empty()) {
        m = R.rows[0].move;
        have = true;
      }
    }
    if (!have) {
      const std::vector<Move> c = T.sim.candidates(Q, (int)opt[judge == 2 ? "k2" : "k1"]);
      if (!c.empty()) m = T.sim.run(Q, c, champion((int)opt[judge == 2 ? "n2" : "n1"], key)).cands[0].move;
    }
    T.t_plan += now_s() - t0;
    ++T.n_plan;
    plans[key] = m;
    return m;
  }

  // The final spread after C[c] on deal k.
  int spread(int judge, int c, int k) {
    if (P.bag_n <= 2 && k >= B0) k -= B0;
    auto& mem = known[{judge, c}];
    const auto it = mem.find(k);
    if (it != mem.end()) return it->second;
    Deal D = deal(k);
    Board b = P.board;
    Rack rk[2] = {P.rack, D.opp};
    int sc[2] = {P.my_score, P.opp_score}, zeros = P.zeros, side = 0, out = 0;
    u64 h = 1;
    Move m = C[(size_t)c];
    const auto fill = [&](Rack& r) {
      while (r.n < RACK_SIZE && !D.bag.empty()) {
        r.add(D.bag.back());
        D.bag.pop_back();
      }
    };
    while (true) {
      if (m.type == MT_PLACE) {
        b.place(T.app.lex, m);
        rk[side].sub_all(m.used());
        sc[side] += m.score;
        fill(rk[side]);
      } else if (m.type == MT_EXCHANGE) {
        const Rack back = m.used();
        rk[side].sub_all(back);
        fill(rk[side]);
        Rng rng(mix64(h ^ (u64)k * 0x9E3779B97F4A7C15ULL));
        for (int L = 0; L < NLET; ++L)
          for (int j = 0; j < back.c[L]; ++j) {
            D.bag.push_back((u8)L);
            std::swap(D.bag.back(), D.bag[rng.below((u32)D.bag.size())]);
          }
      }
      zeros = m.type == MT_PLACE && m.score != 0 ? 0 : zeros + 1;
      h = mix64(h ^ m.hash());
      if (rk[side].n == 0 && D.bag.empty()) {
        const int v = rk[1 - side].face();
        sc[side] += v;
        sc[1 - side] -= v;
        out = sc[0] - sc[1];
        break;
      }
      if (zeros >= 6) {
        out = sc[0] - rk[0].face() - sc[1] + rk[1].face();
        break;
      }
      side = 1 - side;
      if (!D.bag.empty()) {
        m = plan(judge, b, rk[side], sc[side], sc[1 - side], zeros, h);
        continue;
      }
      if (judge == 3) {
        EvalCtx ctx;
        ctx.bag = 0;
        ctx.opp_face = rk[1 - side].face();
        ctx.allow_exchange = false;
        m = T.gen.generate_best(b, rk[side], ctx);
        continue;
      }
      const u64 key = mix64(mix64(h ^ rack_hash(rk[0])) ^ rack_hash(rk[1]) ^ (u64)(judge == 2));
      const int base = sc[side] - sc[1 - side];
      const auto e = solved.find(key);
      int v;
      if (e != solved.end()) v = e->second;
      else {
        v = endgame(b, rk[side], rk[1 - side], zeros, base, (long)opt[judge == 2 ? "nodes2" : "nodes"]);
        solved[key] = v;
      }
      out = side == 0 ? base + v : -base - v;
      break;
    }
    mem[k] = out;
    return out;
  }

  struct Mean {
    double win = 0, points = 0, soft = 0;  // soft: the win, as if the final spread were off by 15 points
    double all() const { return win + 0.0008 * points; }  // what the engine goes by
  };
  Mean mean(int judge, int c, int from, int n) {
    Mean V;
    for (int k = from; k < from + n; ++k) {
      const int s = spread(judge, c, k);
      V.win += won(s) / n;
      V.points += (double)s / n;
      V.soft += 0.5 * std::erfc(-s / (15 * std::sqrt(2.0))) / n;
    }
    return V;
  }

  // The moves of the list, best first, on set A: after so many deals in all, so many go on.
  std::vector<int> choose(int judge, std::vector<int> in, const std::vector<std::pair<int, int>>& steps) {
    std::vector<int> rest;
    for (const auto& s : steps) {
      const int n = deals((int)(s.first * opt["scale"]));
      std::vector<std::pair<double, int>> v;
      for (int c : in) v.push_back({-mean(judge, c, 0, n).all(), c});
      std::stable_sort(v.begin(), v.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
      in.clear();
      std::vector<int> out;
      for (size_t i = 0; i < v.size(); ++i) ((int)i < s.second ? in : out).push_back(v[i].second);
      rest.insert(rest.begin(), out.begin(), out.end());
    }
    in.insert(in.end(), rest.begin(), rest.end());
    return in;
  }
};

struct Turn {
  int id = 0;  // 100 x game + turn
  Position P;
  std::string cgp;
  std::vector<Move> picks;  // 1 s, 1 s again, 0.3 s, the long search, then the variants
};

std::vector<Turn> turns(const App& app, u64 seed, int first, int end, int step) {
  std::vector<Turn> out;
  const Simulator sim(&app.lex, &app.leaves, &app.wm);
  for (int k = first; k < end; k += step) {
    Rng rng(mix64(seed) ^ mix64(0x6C617465ULL + (u64)k * 0x9E3779B97F4A7C15ULL));
    Game g;
    g.reset(rng);
    for (int turn = 0; !g.over && turn < 100 && g.bag.n >= 2; ++turn) {
      Position P = Position::from_game(g);
      P.has_opp_last = false;  // no inference: the judges' deals are all equally likely
      if (g.bag.n <= 7) {
        Turn t;
        t.id = 100 * k + turn;
        t.P = P;
        t.cgp = to_cgp(g, "", true);
        out.push_back(t);
      }
      const std::vector<Move> c = sim.candidates(P, 10);
      g.apply(app.lex, c.empty() ? Move() : sim.run(P, c, champion(60, mix64(seed ^ (u64)(100 * k + turn)))).cands[0].move, rng);
    }
  }
  return out;
}

void parallel(size_t n, int threads, const std::function<void(size_t, int)>& work) {
  std::atomic<size_t> next{0};
  std::vector<std::thread> pool;
  for (int t = 0; t < threads; ++t)
    pool.emplace_back([&, t]() {
      for (size_t k = next.fetch_add(1); k < n; k = next.fetch_add(1)) work(k, t);
    });
  for (auto& t : pool) t.join();
}

std::string judge_turn(Tools& T, const Turn& t, u64 seed, bool strong) {
  const double t0 = now_s();
  const Position& P = t.P;
  Table G(T, P, mix64(seed ^ (u64)t.id * 0x9E3779B97F4A7C15ULL));
  std::vector<Move> legal = T.sim.candidates(P, 1000000);
  bool pass = false;
  for (const Move& m : legal) pass |= m.type == MT_PASS;
  if (!pass) legal.push_back(Move());
  const auto rank = [&](const Move& m) {
    for (size_t i = 0; i < legal.size(); ++i)
      if (legal[i].same_as(m)) return (int)i;
    return -1;
  };
  // Every legal move by static play to the end on a few deals; the better ones on more.
  SimParams sp = champion(48, G.seed);
  sp.halve = false;
  sp.min_iterations = 1 << 30;
  sp.plies = 1000;
  std::vector<Move> first = legal, second;
  if (first.size() > 1500) first.resize(1500);
  SimResult S = T.sim.run(P, first, sp);
  for (size_t i = 0; i < S.cands.size() && i < 40; ++i) second.push_back(S.cands[i].move);
  for (const Move& m : t.picks) {
    bool in = false;
    for (const Move& x : second) in |= x.same_as(m);
    if (!in) second.push_back(m);
  }
  if (second.size() == 1) second.push_back(second[0]);
  sp.max_iterations = 400;
  sp.seed += 1000;
  S = T.sim.run(P, second, sp);
  double hi = 0, lo = 1;
  for (const auto& c : S.cands) hi = std::max(hi, c.mean_win());
  for (const Move& m : t.picks)
    for (const auto& c : S.cands)
      if (c.move.same_as(m)) lo = std::min(lo, c.mean_win());
  const bool decided = lo >= 0.995 || hi <= 0.005;
  std::string out = fmt("{\"i\":%d,\"bag\":%d,\"spread\":%d,\"legal\":%d,\"decided\":%d,\"sim\":[%.4f,%.4f],\"cgp\":\"%s\"", t.id, P.bag_n, P.spread(),
                        (int)legal.size(), decided ? 1 : 0, lo, hi, t.cgp.c_str());
  if (!decided || mix64((u64)t.id) % (u64)opt["decided"] == 0) {  // of the decided ones, one in five
    const auto want = [](std::vector<int>& v, int c) {
      if (std::find(v.begin(), v.end(), c) == v.end()) v.push_back(c);
    };
    std::vector<int> picks, l0, l1, value;
    for (const Move& m : t.picks) picks.push_back(G.add(m));
    for (size_t i = 0; i < S.cands.size() && i < 20; ++i) G.add(S.cands[i].move);
    for (size_t i = 0; i < legal.size() && i < 10; ++i) G.add(legal[i]);
    G.add(Move());
    for (size_t i = 0; i < G.C.size(); ++i) l0.push_back((int)i);
    const std::vector<int> r0 = G.choose(0, l0, {{40, 12}, {120, 6}, {300, 3}});
    const double t1 = now_s();
    for (int c : picks) want(l1, c);
    for (size_t i = 0; i < r0.size() && i < 8; ++i) want(l1, r0[i]);
    for (size_t i = 0; i < S.cands.size() && i < 4; ++i) want(l1, G.add(S.cands[i].move));
    for (size_t i = 0; i < legal.size() && i < 2; ++i) want(l1, G.add(legal[i]));
    const std::vector<int> r1 = G.choose(1, l1, {{60, 6}, {180, 3}, {450, 1}});
    const double t2 = now_s();
    want(value, r1[0]);
    want(value, r0[0]);
    for (int c : picks) want(value, c);
    const int nb = G.deals((int)(opt["b"] * opt["scale"])), nb2 = G.deals((int)(opt["b2"] * opt["scale"]));
    int best2 = -1;
    if (strong) {
      std::vector<int> l2;
      for (int c : picks) want(l2, c);
      want(l2, r0[0]);
      for (size_t i = 0; i < r1.size() && i < 3; ++i) want(l2, r1[i]);
      best2 = G.choose(2, l2, {{60, 3}, {150, 1}})[0];
      want(value, best2);
    }
    const double t3 = now_s();
    std::string cs, v0, v1, v1s, v2, sd;
    for (size_t i = 0; i < value.size(); ++i) {
      const int c = value[i], r = rank(G.C[(size_t)c]);
      const char* sep = i ? "," : "";
      cs += fmt("%s[\"%s\",%d,%.1f,%d,%d]", sep, move_str(P.board, G.C[(size_t)c]).c_str(), r, r < 0 ? 0.0 : (double)(legal[0].equity - legal[(size_t)r].equity),
                (int)G.C[(size_t)c].type, (int)G.C[(size_t)c].ntiles);
      if (value.size() == 1) break;  // all agree: nothing lost
      const Table::Mean a = G.mean(0, c, B0, nb), b = G.mean(1, c, B0, nb);
      v0 += fmt("%s[%.5f,%.2f]", sep, a.win, a.points);
      v1 += fmt("%s[%.5f,%.2f]", sep, b.win, b.points);
      double s = 0, s2 = 0;  // how much worse than the first, deal by deal
      for (int k = B0; k < B0 + nb; ++k) {
        const double d = won(G.spread(1, value[0], k)) - won(G.spread(1, c, k));
        s += d / nb;
        s2 += d * d / nb;
      }
      sd += fmt("%s%.5f", sep, P.bag_n == 2 ? 0.0 : std::sqrt(std::max(0.0, s2 - s * s) / nb));
      if (strong) {
        const Table::Mean x = G.mean(2, c, B0, nb2), y = G.mean(1, c, B0, nb2);
        v2 += fmt("%s[%.5f,%.2f]", sep, x.win, x.points);
        v1s += fmt("%s[%.5f,%.2f]", sep, y.win, y.points);
      }
    }
    const auto place = [&](int c) { return (int)(std::find(value.begin(), value.end(), c) - value.begin()); };
    out += fmt(",\"moves\":[%s],\"best1\":%d,\"best0\":%d,\"best2\":%d,\"picks\":[", cs.c_str(), place(r1[0]), place(r0[0]), best2 < 0 ? -1 : place(best2));
    for (size_t i = 0; i < picks.size(); ++i) out += fmt("%s%d", i ? "," : "", place(picks[i]));
    out += "],\"j0\":[" + v0 + "],\"j1\":[" + v1 + "],\"se\":[" + sd + "],\"j1s\":[" + v1s + "],\"j2\":[" + v2 + "]";
    out += fmt(",\"n\":[%d,%d],\"t\":[%.1f,%.1f,%.1f,%.1f]", nb, nb2, t1 - t0, t2 - t1, t3 - t2, now_s() - t3);
  }
  return out + fmt(",\"secs\":%.1f}", now_s() - t0);
}

int check(const App& app, u64 seed, int games) {  // judge 3 is the engine's own play-out: the means must agree
  Tools T(app);
  double chi = 0;
  int n = 0;
  for (const Turn& t : turns(app, seed, 0, games, 1)) {
    Table G(T, t.P, 5 + (u64)t.id);
    std::vector<Move> c = T.sim.candidates(t.P, 4);
    if (c.size() < 2) continue;
    if (t.P.bag_n >= 7) c.push_back(Move());
    SimParams sp = champion(3000, 9);
    sp.halve = false;
    sp.min_iterations = 1 << 30;
    sp.plies = 1000;
    const SimResult R = T.sim.run(t.P, c, sp);
    for (const auto& x : R.cands) {
      const int i = G.add(x.move), d = G.deals(3000);
      double s = 0, s2 = 0;
      for (int k = 0; k < d; ++k) {
        const double v = G.spread(3, i, k) - t.P.spread();
        s += v / d;
        s2 += v * v / d;
      }
      const double se = std::sqrt((d == 72 ? 0 : (s2 - s * s) / d) + x.se_eq() * x.se_eq()), z = se > 0 ? (s - x.mean_eq()) / se : 0;
      chi += z * z;
      ++n;
      if (std::fabs(z) > 3) std::printf("bag %d %s: here %.2f, engine %.2f, z %.1f\n", t.P.bag_n, move_str(t.P.board, x.move).c_str(), s, x.mean_eq(), z);
    }
  }
  std::printf("check: %d means, mean square of z %.2f (1 is right)\n", n, chi / n);
  return 0;
}

int probe(const App& app, u64 seed, int games) {
  Tools T(app);
  struct Sum {
    double secs = 0, solves = 0, proven = 0, off = 0, wrong = 0, games = 0;
  };
  const std::vector<int> budgets = {200000, 300, 700, 1500, 4000, 15000};
  std::vector<Sum> sums(budgets.size());
  for (const Turn& t : turns(app, seed, 0, games, 1)) {
    const std::vector<Move> c = T.sim.candidates(t.P, 6);
    std::vector<int> truth;
    for (size_t q = 0; q < budgets.size(); ++q) {
      Table G(T, t.P, 5 + (u64)t.id);
      opt["nodes"] = budgets[q];
      opt["safe"] = q ? 40 : 0;
      const double t0 = T.t_eg;
      const long s0 = T.n_solved, e0 = T.n_eg;
      Sum& S = sums[q];
      size_t at = 0;
      for (const Move& m : c)
        for (int k = 0, i = G.add(m); k < 6; ++k, ++at) {
          const int x = G.spread(0, i, k);
          if (!q) truth.push_back(x);
          S.off += std::abs(x - truth[at]);
          S.wrong += won(x) != won(truth[at]);
          ++S.games;
        }
      S.secs += T.t_eg - t0;
      S.proven += (double)(T.n_solved - s0);
      S.solves += (double)(T.n_eg - e0);
    }
  }
  for (size_t q = 0; q < budgets.size(); ++q) {
    const Sum& S = sums[q];
    std::printf("nodes %6d: %.2f ms a solve, %.1f%% proven, off by %.3f points, winner wrong %.2f%% (%.0f games, %.0f solves)\n", budgets[q],
                1000 * S.secs / S.solves, 100 * S.proven / S.solves, S.off / S.games, 100 * S.wrong / S.games, S.games, S.solves);
  }
  return 0;
}

// What static equity misses, by the tiles a play leaves in the bag: every turn's better moves by static play to the end of
// the bag and exact endgames, all on the same deals.  One line a turn: bag, spread, then [tiles played (0: exchange or
// pass), static equity, points, share won] for every move.
void fit(const App& app, u64 seed, int first, int games, int step, int threads, double secs) {
  std::vector<std::unique_ptr<Tools>> tools;
  for (int t = 0; t < threads; ++t) tools.emplace_back(new Tools(app));
  std::mutex mu;
  const double t0 = now_s();
  std::atomic<int> next{0};
  std::vector<std::thread> pool;
  for (int t = 0; t < threads; ++t)
    pool.emplace_back([&, t]() {
      for (int k = next.fetch_add(1); first + k * step < games && now_s() - t0 < secs; k = next.fetch_add(1))
        for (const Turn& T : turns(app, seed, first + k * step, first + k * step + 1, 1)) {
          if (T.P.has_opp_last || std::abs(T.P.spread()) > 150) continue;
          Table G(*tools[(size_t)t], T.P, mix64(seed ^ (u64)T.id * 0x9E3779B97F4A7C15ULL));
          std::vector<Move> c = tools[(size_t)t]->sim.candidates(T.P, 1000000);
          const int n = (int)opt["deals"];
          std::string out = fmt("{\"i\":%d,\"bag\":%d,\"spread\":%d,\"moves\":[", T.id, T.P.bag_n, T.P.spread());
          std::map<int, int> with;  // the best few of every number of tiles, for all numbers must be seen
          int put = 0;
          for (size_t i = 0; i < c.size(); ++i) {
            const int tiles = c[i].type == MT_PLACE ? c[i].ntiles : 0;
            if (with[tiles]++ >= (int)opt["each"] || c[0].equity - c[i].equity > 40) continue;
            const Table::Mean m = G.mean(0, G.add(c[i]), 0, n);
            out += fmt("%s[%d,%.2f,%.2f,%.4f]", put++ ? "," : "", tiles, c[i].equity, m.points - T.P.spread(), m.win);
          }
          std::lock_guard<std::mutex> lock(mu);
          std::printf("%s]}\n", out.c_str());
          std::fflush(stdout);
        }
    });
  for (auto& x : pool) x.join();
}

// --- Where winning chance is lost, by phase: one random turn of every phase of a game ---------------------------------
//  0: 70 tiles or more in the bag   1: 21 to 69   2: 8 to 20   (3: 2 to 7, `run` above)   4: one   5: none      (only=2: that one alone)
// The engine's move at 1 s and at 0.3 s, a search of `long` seconds with 100 plays, and a judge's choice.  With 8 tiles or more
// the judge plays static moves to the end: 200 plays, the better ones on more and more deals; all four are then valued on
// `roll` fresh deals, and in one turn of `jfrac` also on `jdeals` deals with both sides simulating (judge 1).  With one tile or
// none every play is solved for every draw.
int phase_of(int bag) { return bag >= 70 ? 0 : bag >= 21 ? 1 : bag >= 8 ? 2 : bag >= 2 ? 3 : bag == 1 ? 4 : 5; }

struct Pick {
  int game = 0, phase = 0;
  double turns = 0;  // of this phase in the game, for each player
  Position P;
  std::string cgp;
  std::vector<Move> moves;  // 1 s, 0.3 s, long, then the variants
  Rack opp;                 // what the opponent holds
  std::vector<double> ms;   // `loss`: the time of every move, -1: not asked
};

std::vector<Pick> picks_of(Tools& T, u64 seed, int k, bool every = false) {  // every: all the turns with 8 to 20 tiles in the bag
  Rng rng(mix64(seed) ^ mix64(0x70686173ULL + (u64)k * 0x9E3779B97F4A7C15ULL));
  Game g;
  g.reset(rng);
  std::vector<Pick> all[6];
  for (int turn = 0; !g.over && turn < 100; ++turn) {
    Position P = Position::from_game(g);
    P.has_opp_last = false;
    Pick x;
    x.game = k;
    x.phase = phase_of(P.bag_n);
    x.P = P;
    x.opp = g.rack[1 - g.turn];
    x.cgp = to_cgp(g, "", true);
    all[x.phase].push_back(x);
    Move m;
    if (P.bag_n == 0) {
      EndgameParams ep;
      ep.time_limit = 1e9;
      ep.max_nodes = 3000;
      ep.tt_bits = 18;
      m = T.eg.solve(P.board, P.rack, P.unseen, P.zeros, ep).best;
    } else if (P.bag_n == 1) {
      const PegResult R = T.peg.solve(P, 16, 0.2, 1);
      if (!R.rows.empty()) m = R.rows[0].move;
    } else {
      const std::vector<Move> c = T.sim.candidates(P, 10);
      if (!c.empty()) m = T.sim.run(P, c, champion(60, mix64(seed ^ (u64)(100 * k + turn)))).cands[0].move;
    }
    g.apply(T.app.lex, m, rng);
  }
  if (every) return all[2];
  std::vector<Pick> out;
  for (int f = 0; f < 6; ++f)
    if ((f != 3 || (int)opt["only"] == 3) && !all[f].empty() && (opt["only"] < 0 || f == (int)opt["only"])) {
      Pick x = all[f][rng.below((u32)all[f].size())];
      x.turns = all[f].size() / 2.0;
      out.push_back(x);
    }
  return out;
}

std::string judge_pick(Tools& T, const Pick& x, u64 seed) {
  const Position& P = x.P;
  const double t0 = now_s();
  Table G(T, P, mix64(seed ^ (u64)(10 * x.game + x.phase) * 0x9E3779B97F4A7C15ULL));
  const auto put = [](std::vector<Move>& v, const Move& m) {
    for (const Move& y : v)
      if (y.same_as(m)) return;
    v.push_back(m);
  };
  const auto static_ends = [&](std::vector<Move> v, int deals, int part) {  // both sides static to the end, on the same deals
    if (v.size() == 1) v.push_back(v[0]);
    SimParams sp = champion(deals, G.seed + 1000 * (u64)part);
    sp.halve = false;
    sp.min_iterations = 1 << 30;
    sp.plies = 1000;
    return T.sim.run(P, v, sp).cands;
  };
  const auto value = [](const SimCandidate& c) { return c.mean_win() + 0.0008 * c.mean_eq(); };
  std::string v, j;
  if (P.bag_n >= 8) {
    std::vector<Move> list = T.sim.candidates(P, 200);
    for (const Move& m : x.moves) put(list, m);
    const int steps[3][2] = {{64, 40}, {300, 10}, {2500, 1}};
    for (int q = 0; q < 3; ++q) {
      std::vector<SimCandidate> r = static_ends(list, steps[q][0], q + 1);
      std::stable_sort(r.begin(), r.end(), [&](const SimCandidate& a, const SimCandidate& b) { return value(a) > value(b); });
      list.clear();
      for (int i = 0; i < steps[q][1] && i < (int)r.size(); ++i) list.push_back(r[(size_t)i].move);
      if (q < 2)
        for (const Move& m : x.moves) put(list, m);
    }
    std::vector<Move> four = x.moves, once;
    four.push_back(list[0]);
    for (const Move& m : four) put(once, m);
    const std::vector<SimCandidate> r = static_ends(once, (int)opt["roll"], 9);
    const bool deep = once.size() > 1 && mix64((u64)x.game * 7 + (u64)x.phase) % (u64)opt["jfrac"] == 0;
    for (const Move& m : four) {
      for (const auto& c : r)
        if (c.move.same_as(m)) {
          v += fmt("%s[%.5f,%.2f]", v.empty() ? "" : ",", c.mean_win(), c.mean_eq());
          break;
        }
      if (deep) {
        const Table::Mean a = G.mean(1, G.add(m), B0, (int)opt["jdeals"]);
        j += fmt("%s[%.5f,%.2f]", j.empty() ? "" : ",", a.win, a.points - P.spread());
      }
    }
    if (once.size() == 1) j = "\"same\"";
  } else {
    std::vector<Move> list = T.sim.candidates(P, 1500);
    if (P.bag_n == 1) {  // the better ones by static play to the end, and those the solver likes with ten seconds
      std::vector<SimCandidate> r = static_ends(list, 64, 1);
      std::stable_sort(r.begin(), r.end(), [&](const SimCandidate& a, const SimCandidate& b) { return value(a) > value(b); });
      list.clear();
      for (size_t i = 0; i < r.size() && i < 25; ++i) list.push_back(r[i].move);
      const PegResult R = T.peg.solve(P, 200, 10, 1);
      for (size_t i = 0; i < R.rows.size() && i < 8; ++i) put(list, R.rows[i].move);
    } else {
      EndgameParams ep;  // the solver's own best with a hundred times the nodes
      ep.time_limit = 1e9;
      ep.max_nodes = 400000;
      ep.tt_bits = 18;
      list = {T.eg.solve(P.board, P.rack, P.unseen, P.zeros, ep).best};
    }
    for (const Move& m : x.moves) put(list, m);
    std::vector<Table::Mean> w;
    int best = 0;
    opt["nodes2"];  // (15000)
    for (size_t i = 0; i < list.size(); ++i) {
      w.push_back(G.mean(2, G.add(list[i]), 0, G.deals(1)));
      if (w[i].all() > w[(size_t)best].all()) best = (int)i;
    }
    for (size_t q = 0; q <= x.moves.size(); ++q)
      for (size_t i = 0; i < list.size(); ++i)
        if (q < x.moves.size() ? list[i].same_as(x.moves[q]) : (int)i == best) {
          v += fmt("%s[%.5f,%.2f]", v.empty() ? "" : ",", w[i].win, w[i].points - P.spread());
          break;
        }
  }
  return fmt("{\"g\":%d,\"phase\":%d,\"turns\":%.1f,\"bag\":%d,\"spread\":%d,\"cgp\":\"%s\",\"v\":[%s],\"j1\":[%s],\"secs\":%.1f}", x.game, x.phase, x.turns,
             P.bag_n, P.spread(), x.cgp.c_str(), v.c_str(), j.c_str(), now_s() - t0);
}

void phases(const App& app, u64 seed, int first, int games, int step, int threads, double secs, const std::vector<EngineConfig>& ask) {
  std::vector<std::unique_ptr<Engine>> engine;
  std::vector<std::unique_ptr<Tools>> tools;
  for (int t = 0; t < threads; ++t) {
    engine.emplace_back(new Engine(&app.lex, &app.leaves, &app.wm));
    tools.emplace_back(new Tools(app));
  }
  const double t0 = now_s();
  for (int from = first; from < games && now_s() - t0 < secs; from += 8 * step) {
    std::vector<std::vector<Pick>> by(8);
    parallel(8, threads, [&](size_t i, int t) { by[i] = picks_of(*tools[(size_t)t], seed, from + (int)i * step); });
    std::vector<Pick> all;
    for (auto& v : by) all.insert(all.end(), v.begin(), v.end());
    for (int q = 0; q < 2; ++q)  // its own moves on a quiet machine, a thread a core; then the long search on all
      parallel(all.size(), q ? threads : std::max(1, threads / 2), [&](size_t i, int t) {
        all[i].moves.resize(ask.size());
        for (size_t a = 0; a < ask.size(); ++a)
          if ((ask[a].sim.time_limit > 1.5) == (q == 1)) all[i].moves[a] = engine[(size_t)t]->choose(all[i].P, ask[a]).move;
      });
    std::stable_sort(all.begin(), all.end(), [](const Pick& a, const Pick& b) { return a.phase < b.phase; });
    std::vector<std::string> out(all.size());
    parallel(all.size(), threads, [&](size_t i, int t) { out[i] = judge_pick(*tools[(size_t)t], all[i], seed); });
    for (const std::string& x : out) std::printf("%s\n", x.c_str());
    std::fflush(stdout);
    std::fprintf(stderr, "games from %d done after %.0f s\n", from, now_s() - t0);
  }
}

// --- 8 to 20 tiles in the bag --------------------------------------------------------------------------------------------------
// `mid`: a random such turn of each game as a line of the bench's file, its moves without values: what the engine plays at 1 s
// and at 0.3 s, and the best by static play to the end.
void mid(const App& app, u64 seed, int first, int games, int step, int threads, double secs) {
  std::vector<std::unique_ptr<Engine>> engine;
  std::vector<std::unique_ptr<Tools>> tools;
  for (int t = 0; t < threads; ++t) {
    engine.emplace_back(new Engine(&app.lex, &app.leaves, &app.wm));
    tools.emplace_back(new Tools(app));
  }
  opt["only"] = 2;
  std::vector<EngineConfig> ask(2);
  std::string err;
  EngineConfig::parse("champion:time=1", ask[0], err);
  EngineConfig::parse("champion:time=0.3", ask[1], err);
  const double t0 = now_s();
  for (int from = first; from < games && now_s() - t0 < secs; from += 32 * step) {
    std::vector<std::vector<Pick>> all(32);
    parallel(32, threads, [&](size_t i, int t) {
      if (from + (int)i * step < games) all[i] = picks_of(*tools[(size_t)t], seed, from + (int)i * step);
    });
    parallel(32, std::max(1, threads / 2), [&](size_t i, int t) {
      for (Pick& x : all[i])
        for (const auto& a : ask) x.moves.push_back(engine[(size_t)t]->choose(x.P, a).move);
    });
    std::vector<std::string> out(32);
    parallel(32, threads, [&](size_t i, int t) {
      for (const Pick& x : all[i]) {
        const auto value = [](const SimCandidate& c) { return c.mean_win() + 0.0008 * c.mean_eq(); };
        std::vector<Move> list = tools[(size_t)t]->sim.candidates(x.P, 100);
        const int steps[3][2] = {{64, 24}, {300, 6}, {1500, 1}};
        for (int q = 0; q < 3 && list.size() > 1; ++q) {
          SimParams sp = champion(steps[q][0], mix64(seed ^ (u64)(10 * x.game + q)));
          sp.halve = false;
          sp.min_iterations = 1 << 30;
          sp.plies = 1000;
          std::vector<SimCandidate> r = tools[(size_t)t]->sim.run(x.P, list, sp).cands;
          std::stable_sort(r.begin(), r.end(), [&](const SimCandidate& a, const SimCandidate& b) { return value(a) > value(b); });
          list.clear();
          for (int k = 0; k < steps[q][1] && k < (int)r.size(); ++k) list.push_back(r[(size_t)k].move);
        }
        std::vector<Move> v;
        int at[3];
        const Move three[3] = {list[0], x.moves[0], x.moves[1]};
        for (int q = 0; q < 3; ++q) {
          at[q] = -1;
          for (size_t k = 0; k < v.size(); ++k)
            if (v[k].same_as(three[q])) at[q] = (int)k;
          if (at[q] < 0) {
            at[q] = (int)v.size();
            v.push_back(three[q]);
          }
        }
        std::string text;
        for (const Move& m : v) text += (text.empty() ? "" : "|") + move_str(x.P.board, m) + ":-:-:-";
        out[i] = fmt("%d\t%d\t%d\t%d\t%.2f\t%s\t%d\t%d\t%d\t%d\t%s", (int)seed, x.game, x.P.bag_n, x.P.spread(), x.turns, x.cgp.c_str(), at[0], at[1],
                     at[2], (int)opt["jdeals"], text.c_str());
      }
    });
    for (const std::string& x : out)
      if (!x.empty()) std::printf("%s\n", x.c_str());
    std::fflush(stdout);
  }
}

// `leaves`: for the turns with 8 to 20 tiles in the bag, the engine's candidates on the same deals: where a play-out stands
// after 2, 3 and 4 more turns, and how it ends (tools/lab/leaffit.py reads the notes).
#pragma pack(push, 1)
struct LeafNote {
  u8 over, bag, n[2], face[2], tiles[2];  // the player to move, then the other; tiles: blanks, 4 * S, 32 * Q
  int16_t spread, leave[2];
};
struct PlayNote {
  int32_t pos;
  u8 cand, deal;
  int16_t end;
  LeafNote at[3];
};
#pragma pack(pop)
void leaves(const App& app, u64 seed, int first, int games, int step, int threads, double secs) {
  std::vector<std::unique_ptr<Tools>> tools;
  for (int t = 0; t < threads; ++t) tools.emplace_back(new Tools(app));
  FILE* f = std::fopen("leaves.bin", "wb");
  FILE* g = std::fopen("leaves.txt", "w");
  std::mutex mu;
  int pos = 0;
  const double t0 = now_s();
  const int K = (int)opt["deals"], C = (int)opt["cands"];
  double spent[4] = {0, 0, 0, 0};
  parallel((size_t)((games - first + step - 1) / step), threads, [&](size_t i, int t) {
    if (now_s() - t0 > secs) return;
    Tools& T = *tools[(size_t)t];
    for (const Pick& x : picks_of(T, seed, first + (int)i * step, true)) {
      const std::vector<Move> c = T.sim.candidates(x.P, C);
      if (c.size() < 2) continue;
      std::vector<PlayNote> notes;
      std::vector<std::string> text;
      double sp[4] = {0, 0, 0, 0};
      const u64 s = mix64(seed ^ (u64)(100 * x.game + x.P.bag_n));
      for (size_t q = 0; q < c.size(); ++q) {
        Board b = x.P.board;
        if (c[q].type == MT_PLACE) b.place(app.lex, c[q]);
        Rack kept = x.P.rack;
        kept.sub_all(c[q].used());
        text.push_back(fmt("%d %d %d %d %d %d %.2f %.2f %d", x.game, (int)q, x.P.bag_n, x.P.spread(), (int)c[q].type,
                           c[q].type == MT_PLACE ? (int)c[q].ntiles : 0, c[q].equity, app.leaves.value(kept), (int)c[q].score));
        for (int k = 0; k < K; ++k) {
          Simulator::Deal D;
          Simulator::make_deal(x.P, s, k, nullptr, nullptr, D);
          PlayNote N;
          std::memset(&N, 0, sizeof N);
          N.cand = (u8)q;
          N.deal = (u8)k;
          float e, w;
          for (int h = 0; h < 4; ++h) {
            Simulator::Leaf l;
            const double t1 = now_s();
            T.sim.simulate(x.P, b, D, c[q], T.gen, h == 3 ? 1000 : 2 + h, s ^ (u64)k, e, w, 0, h == 3 ? nullptr : &l);
            sp[h] += now_s() - t1;
            if (h == 3) {
              N.end = (int16_t)(e + x.P.spread());
              continue;
            }
            LeafNote& L = N.at[h];
            L.over = l.over;
            if (l.over) continue;
            L.bag = (u8)l.bag;
            L.n[0] = (u8)l.rack.n;
            L.n[1] = (u8)l.opp_n;
            const auto kinds = [](const Rack& r) {
              return (u8)(std::min<int>(3, r.c[BLANK]) + 4 * std::min<int>(7, r.c['S' - 'A' + 1]) + 32 * std::min<int>(1, r.c['Q' - 'A' + 1]));
            };
            L.face[0] = (u8)l.rack.face();
            L.tiles[0] = kinds(l.rack);
            L.face[1] = (u8)(l.bag == 0 ? l.unseen.face() : 0);
            L.tiles[1] = l.bag == 0 ? kinds(l.unseen) : 0;
            L.spread = (int16_t)(l.score[0] - l.score[1]);
            L.leave[0] = L.leave[1] = 0;  // (this engine does not note them: the fit of `leaves` needs the branch lab-mid)
          }
          notes.push_back(N);
        }
      }
      std::lock_guard<std::mutex> lock(mu);
      for (PlayNote& N : notes) N.pos = pos;
      std::fwrite(notes.data(), sizeof(PlayNote), notes.size(), f);
      for (const std::string& l : text) std::fprintf(g, "%d %s\n", pos, l.c_str());
      for (int h = 0; h < 4; ++h) spent[h] += sp[h] / (double)notes.size();
      ++pos;
    }
  });
  std::fclose(f);
  std::fclose(g);
  app.wm.save("wm.txt");
  std::fprintf(stderr, "%d positions in %.0f s; microseconds a play-out: 2 plies %.1f, 3 %.1f, 4 %.1f, to the end %.1f\n", pos, now_s() - t0,
               1e6 * spent[0] / pos, 1e6 * spent[1] / pos, 1e6 * spent[2] / pos, 1e6 * spent[3] / pos);
}

// --- `loss`: what is lost in one phase (only=0 to 5), by many players on the same turns -----------------------------------------
// Of every game one random turn of the phase.  All the players' moves and the best few of the judges' own searches make a pool, and
// every move of the pool is valued on the same deals, in blocks, so that the reader can choose on some blocks and value on others:
//   S   static moves to the end of the game (roll deals; with 2 to 7 tiles in the bag to see what is decided)
//   J0  the same with exact endgames, J1 a search of k1 plays and n1 deals at every turn (jdeals), J2 one of k2 and n2 (a share of the turns)
// With 21 tiles or more J1 is asked the likelier the more the choice matters by S (`p`).  With one tile or none every draw is solved (J2).
// PLAYERS="SPEC;SPEC...": 0.3 s, 1 s, 3 s, 10 s, then others; "2/SPEC" on one turn of two only; "SPEC!" is told the opponent's rack.
struct Player {
  std::string name;
  EngineConfig cfg;
  int share = 1;
  bool told = false;
};

std::string judge_loss(Tools& T, const Pick& x, u64 seed, const std::vector<Player>& who) {
  const Position& P = x.P;
  const double t0 = now_s();
  const u64 id = (u64)(10 * x.game + x.phase);
  Table G(T, P, mix64(seed ^ id * 0x9E3779B97F4A7C15ULL));
  const auto put = [](std::vector<Move>& v, const Move& m) {
    for (size_t i = 0; i < v.size(); ++i)
      if (v[i].same_as(m)) return (int)i;
    v.push_back(m);
    return (int)v.size() - 1;
  };
  const auto ends = [&](std::vector<Move> v, int deals, int part, const OppModel* opp) {  // both sides static to the end, on the same deals
    if (v.size() == 1) v.push_back(v[0]);
    SimParams sp = champion(deals, G.seed + 1000 * (u64)part);
    sp.halve = false;
    sp.min_iterations = 1 << 30;
    sp.plies = 1000;
    return T.sim.run(P, v, sp, opp).cands;
  };
  const auto top = [&](std::vector<SimCandidate> r, size_t n) {
    std::stable_sort(r.begin(), r.end(), [](const SimCandidate& a, const SimCandidate& b) {
      return a.mean_win() + 0.0008 * a.mean_eq() > b.mean_win() + 0.0008 * b.mean_eq();
    });
    std::vector<Move> v;
    for (size_t i = 0; i < r.size() && i < n; ++i) v.push_back(r[i].move);
    return v;
  };
  const auto cut = [&](const std::vector<SimCandidate>& r, const Move& m, int blocks) {
    std::string s;
    for (const auto& c : r)
      if (c.move.same_as(m)) {
        const int n = c.n / blocks;
        for (int b = 0; b < blocks; ++b) {
          double w = 0, e = 0;
          for (int i = b * n; i < (b + 1) * n; ++i) {
            w += c.win[(size_t)i] / n;
            e += c.eq[(size_t)i] / n;
          }
          s += fmt("%s[%.5f,%.2f]", b ? "," : "", w, e);
        }
        break;
      }
    return "[" + s + "]";
  };
  const auto table = [&](Table& t, int judge, const Move& m, int deals, int blocks) {
    const int all = t.deals(deals);
    if (all != deals) blocks = 1;
    std::string s;
    for (int b = 0; b < blocks; ++b) {
      const Table::Mean a = t.mean(judge, t.add(m), B0 + b * (all / blocks), all / blocks);
      s += fmt("%s[%.5f,%.2f,%.5f]", b ? "," : "", a.win, a.points - P.spread(), a.soft);
    }
    return "[" + s + "]";
  };
  const auto coin = [&](double p, u64 salt) { return (double)(mix64(id * 0x9E3779B97F4A7C15ULL + salt) >> 11) / 9007199254740992.0 < p; };
  std::vector<Move> pool;
  std::vector<int> at;
  std::string told;
  for (size_t a = 0; a < who.size(); ++a) at.push_back(x.ms[a] >= 0 && !who[a].told ? put(pool, x.moves[a]) : -1);
  std::vector<Move> legal = T.sim.candidates(P, 1000000);
  int best = -1, decided = 0;
  double p1 = 1;
  std::vector<std::string> S, J0, J1, J2;
  if (P.bag_n <= 1) {
    std::vector<Move> list = pool;
    if (P.bag_n == 1) {  // the better ones by static play to the end, and those the solver likes with ten seconds
      if (legal.size() > 1500) legal.resize(1500);
      for (const Move& m : top(ends(legal, 64, 1, nullptr), 25)) put(list, m);
      const PegResult R = T.peg.solve(P, 200, 10, 1);
      for (size_t i = 0; i < R.rows.size() && i < 8; ++i) put(list, R.rows[i].move);
    } else {
      EndgameParams ep;
      ep.time_limit = 1e9;
      ep.max_nodes = 400000;
      ep.tt_bits = 18;
      put(list, T.eg.solve(P.board, P.rack, P.unseen, P.zeros, ep).best);
    }
    double hi = -1e9;
    Move m = list[0];
    for (const Move& c : list) {
      const double v = G.mean(2, G.add(c), 0, G.deals(1)).all();
      if (v > hi + 1e-12) {
        hi = v;
        m = c;
      }
    }
    best = put(pool, m);
    if (pool.size() > 1)
      for (const Move& c : pool) J2.push_back(table(G, 2, c, G.deals(1), 1));
  } else {
    if (P.bag_n >= 8) {
      std::vector<Move> list = legal;
      if (list.size() > 150) list.resize(150);
      for (const Move& m : pool) put(list, m);
      const int steps[3][2] = {{48, 24}, {300, 6}, {1500, 3}};
      for (int q = 0; q < 3; ++q) {
        list = top(ends(list, steps[q][0], q + 1, nullptr), (size_t)steps[q][1]);
        if (q < 2)
          for (const Move& m : pool) put(list, m);
      }
      best = put(pool, list[0]);
      for (size_t i = 0; i < list.size() && i < 2; ++i) put(pool, list[i]);
    } else {
      bool pass = false;
      for (const Move& m : legal) pass |= m.type == MT_PASS;
      std::vector<Move> first = legal;
      if (first.size() > 1500) first.resize(1500);
      if (!pass) first.push_back(Move());
      const std::vector<Move> s = top(ends(first, 48, 1, nullptr), 20);
      std::vector<int> l0, l1;
      const auto want = [&](std::vector<int>& v, const Move& m) {
        const int c = G.add(m);
        if (std::find(v.begin(), v.end(), c) == v.end()) v.push_back(c);
      };
      for (const Move& m : pool) {
        want(l0, m);
        want(l1, m);
      }
      for (const Move& m : s) want(l0, m);
      for (size_t i = 0; i < legal.size() && i < 4; ++i) want(l0, legal[i]);
      const std::vector<int> r0 = G.choose(0, l0, {{40, 8}, {160, 3}});
      for (size_t i = 0; i < r0.size() && i < 8; ++i) want(l1, Move(G.C[(size_t)r0[i]]));
      for (size_t i = 0; i < s.size() && i < 4; ++i) want(l1, s[i]);
      for (size_t i = 0; i < legal.size() && i < 2; ++i) want(l1, legal[i]);
      const std::vector<int> r1 = G.choose(1, l1, {{60, 4}});
      best = put(pool, G.C[(size_t)r0[0]]);
      for (size_t i = 0; i < r1.size() && i < 4; ++i) put(pool, G.C[(size_t)r1[i]]);
    }
    if (pool.size() > 1) {
      const std::vector<SimCandidate> r = ends(pool, (int)opt.at("roll"), 9, nullptr);
      const auto worth = [&](const Move& m) {
        for (const auto& c : r)
          if (c.move.same_as(m)) return c.mean_win();
        return 0.0;
      };
      const double base = worth(pool[(size_t)at[1]]);
      double lo = 1, hi = 0, far = 0;
      int sbest = 0;
      for (size_t i = 0; i < pool.size(); ++i) {
        S.push_back(cut(r, pool[i], 10));
        const double w = worth(pool[i]);
        lo = std::min(lo, w);
        hi = std::max(hi, w);
        far = std::max(far, std::fabs(w - base));
        if (w > worth(pool[(size_t)sbest])) sbest = (int)i;
      }
      decided = lo >= 0.995 || hi <= 0.005;
      p1 = decided ? 0 : P.bag_n >= 21 ? opt.at("jp") * std::min(1.0, far / opt.at("jscale")) : opt.at("jp");
      const bool deep = coin(p1, 1), deeper = deep && P.bag_n < 21 && coin(1 / opt.at("s2"), 2);
      if (deep) {
        const int n = (int)opt.at("jdeals");
        double most = -2;
        int b1 = 0;
        for (size_t i = 0; i < pool.size(); ++i) {
          const bool in = P.bag_n < 21 || (int)i == at[1] || (int)i == at[3] || (int)i == sbest;
          J1.push_back(in ? table(G, 1, pool[i], n, 4) : "[]");
          if (P.bag_n < 8) J0.push_back(table(G, 0, pool[i], n, 4));
          const double w = in ? G.mean(1, G.add(pool[i]), B0, G.deals(n)).all() : -1;
          if (w > most) {
            most = w;
            b1 = (int)i;
          }
        }
        if (deeper)
          for (size_t i = 0; i < pool.size(); ++i)
            J2.push_back((int)i == at[1] || (int)i == b1 || (int)i == best || (at.size() > 4 && (int)i == at[4]) ? table(G, 2, pool[i], (int)opt.at("s2deals"), 1) : "[]");
      }
    }
  }
  for (size_t a = 0; a < who.size(); ++a) {
    if (!who[a].told || x.ms[a] < 0) continue;
    if (x.moves[a].same_as(x.moves[1])) {
      told += fmt("%s[%d]", told.empty() ? "" : ",", (int)a);
      continue;
    }
    OppModel o;
    o.leaves.push_back(x.opp);
    o.cum.push_back(1);
    const std::vector<SimCandidate> r = ends({x.moves[1], x.moves[a]}, (int)opt.at("roll"), 19, &o);
    told += fmt("%s[%d,%s,%s", told.empty() ? "" : ",", (int)a, cut(r, x.moves[1], 1).c_str(), cut(r, x.moves[a], 1).c_str());
    if (P.bag_n < 21) {
      Table W(T, P, G.seed + 5);
      W.told = &x.opp;
      told += "," + table(W, 1, x.moves[1], (int)opt.at("jdeals"), 1) + "," + table(W, 1, x.moves[a], (int)opt.at("jdeals"), 1);
    }
    told += "]";
  }
  const auto join = [](const std::vector<std::string>& v) {
    std::string s;
    for (const auto& y : v) s += (s.empty() ? "" : ",") + y;
    return "[" + s + "]";
  };
  std::string picks, ms, moves;
  for (size_t a = 0; a < who.size(); ++a) {
    picks += fmt("%s%d", a ? "," : "", at[a]);
    ms += fmt("%s%.0f", a ? "," : "", x.ms[a]);
  }
  for (size_t i = 0; i < pool.size(); ++i) {
    int r = -1;
    for (size_t k = 0; k < legal.size() && r < 0; ++k)
      if (legal[k].same_as(pool[i])) r = (int)k;
    moves += fmt("%s[\"%s\",%d,%d,%d,%.1f]", i ? "," : "", move_str(P.board, pool[i]).c_str(), (int)pool[i].type, (int)pool[i].ntiles, r,
                 r < 0 ? 99.0 : (double)(legal[0].equity - legal[(size_t)r].equity));
  }
  return fmt("{\"g\":%d,\"phase\":%d,\"turns\":%.1f,\"bag\":%d,\"spread\":%d,\"cgp\":\"%s\",\"picks\":[%s],\"ms\":[%s],", x.game, x.phase, x.turns, P.bag_n,
             P.spread(), x.cgp.c_str(), picks.c_str(), ms.c_str()) +
         "\"moves\":[" + moves + fmt("],\"best\":%d,\"dec\":%d,\"p\":%.4f", best, decided, p1) + ",\"S\":" + join(S) + ",\"J0\":" + join(J0) + ",\"J1\":" + join(J1) +
         ",\"J2\":" + join(J2) + ",\"told\":[" + told + "]" + fmt(",\"secs\":%.1f}", now_s() - t0);
}

void loss(const App& app, u64 seed, int first, int games, int step, int threads, double secs, const std::vector<Player>& who) {
  std::vector<std::unique_ptr<Engine>> engine;
  std::vector<std::unique_ptr<Tools>> tools;
  for (int t = 0; t < threads; ++t) {
    engine.emplace_back(new Engine(&app.lex, &app.leaves, &app.wm));
    tools.emplace_back(new Tools(app));
  }
  std::printf("{\"names\":[");
  for (size_t a = 0; a < who.size(); ++a) std::printf("%s\"%s\"", a ? "," : "", who[a].name.c_str());
  std::printf("]}\n");
  const double t0 = now_s();
  int from = first;
  while (from < games && now_s() - t0 < secs) {
    const double t1 = now_s();
    std::vector<Pick> all;
    int made = 0;
    for (; from < games && all.size() < (size_t)opt["lot"]; from += 8 * step) {
      std::vector<std::vector<Pick>> by(8);
      parallel(8, threads, [&](size_t i, int t) { by[i] = picks_of(*tools[(size_t)t], seed, from + (int)i * step); });
      for (auto& v : by) all.insert(all.end(), v.begin(), v.end());
      made += 8;
    }
    const double t2 = now_s();
    for (int q = 0; q < 2; ++q)  // up to 3 s a move on a quiet machine, a thread a core; longer searches on all
      parallel(all.size(), q ? threads : std::max(1, threads / 2), [&](size_t i, int t) {
        Pick& x = all[i];
        x.moves.resize(who.size());
        x.ms.resize(who.size(), -1);
        for (size_t a = 0; a < who.size(); ++a) {
          if ((who[a].cfg.sim.time_limit > 3.5) != (q == 1) || mix64((u64)x.game * 77 + (u64)x.phase) % (u64)who[a].share) continue;
          EngineConfig c = who[a].cfg;
          if (who[a].told) c.opp_has = x.opp;
          const double t3 = now_s();
          x.moves[a] = engine[(size_t)t]->choose(x.P, c).move;
          x.ms[a] = 1000 * (now_s() - t3);
        }
      });
    const double t4 = now_s();
    std::vector<std::string> out(all.size());
    parallel(all.size(), threads, [&](size_t i, int t) { out[i] = judge_loss(*tools[(size_t)t], all[i], seed, who); });
    for (const std::string& x : out) std::printf("%s\n", x.c_str());
    std::printf("{\"games\":%d}\n", made);
    std::fflush(stdout);
    std::fprintf(stderr, "%d turns of %d games: made in %.0f s, asked in %.0f s, judged in %.0f s; %.0f s so far\n", (int)all.size(), made, t2 - t1, t4 - t2,
                 now_s() - t4, now_s() - t0);
  }
}

// --- The bench: players on turns that were judged before (tools/lab/bank.tsv.gz, from the studies 740010 to 740050) -----------
// Each player is asked for its move; a move the judge has valued before costs nothing, a new one is valued by judge 1 on the
// same deals.  One turn in 25 a known value is worked out again (`check`), which must agree.
struct Banked {
  u64 seed = 0;
  int id = 0, bag = 0, best = 0, base = 0, base3 = 0, n = 0;
  double weight = 1;
  Position P;
  struct Value {
    Move m;
    std::string text;
    bool known = false;
    double win = 0, points = 0, soft = 0;
  };
  std::vector<Value> v;
  std::vector<Move> picks;
  std::vector<double> ms;
};

// What better play-outs say of the first moves of `widen` and of the judged ones, deal by deal, and what they cost.
void inner(const App& app, const std::vector<Banked>& all, int threads) {
  using Effort = LateSolver::Effort;
  const int K = (int)opt.at("deals");
  // depth, nodes, decided, turns, nested, replies, draws
  const std::vector<std::pair<const char*, Effort>> style = {
      {"eg", {2, 600, 3, 1, 0, 10, 8}},      {"egdeep", {4, 3000, 4, 1, 0, 10, 8}},   {"first", {2, 600, 3, 1, 1, 10, 8}},
      {"full", {2, 600, 3, 1, 1000, 10, 8}}, {"small", {2, 600, 3, 1, 1000, 5, 4}},   {"turns", {2, 600, 3, 7, 1000, 10, 8}},
      {"wide", {2, 600, 3, 1, 1000, 20, 16}}, {"quick", {0, 200, 3, 1, 1000, 10, 8}}};
  std::vector<std::unique_ptr<Engine>> engine;
  for (int t = 0; t < threads; ++t) engine.emplace_back(new Engine(&app.lex, &app.leaves, &app.wm));
  std::mutex mu;
  std::printf("{\"styles\":[");
  for (size_t a = 0; a < style.size(); ++a) std::printf("%s\"%s\"", a ? "," : "", style[a].first);
  std::printf("]}\n");
  const double t0 = now_s();
  parallel(all.size(), threads, [&](size_t i, int t) {
    const Banked& B = all[i];
    LateSolver& L = engine[(size_t)t]->late();
    const Simulator& S = *L.sim_;
    EngineConfig cfg;
    std::string err;
    EngineConfig::parse("champion", cfg, err);
    SimParams sp = cfg.sim;
    sp.threads = 1;
    sp.time_limit = opt.at("wide");
    sp.seed = mix64(B.seed * 77 ^ (u64)B.id) | 1;
    const SimResult R = S.widen(B.P, sp, nullptr, 1000);
    int kinds = 0;
    for (int l = 0; l < NLET; ++l) kinds += B.P.rack.c[l] + B.P.unseen.c[l] > 0;
    if (kinds > 16 || R.cands.empty()) return;
    std::vector<size_t> pick;  // the first few, and all that were judged
    for (size_t c = 0; c < R.cands.size(); ++c) {
      bool have = c < (size_t)opt.at("lead");
      for (const auto& v : B.v) have |= v.known && v.m.same_as(R.cands[c].move);
      if (have) pick.push_back(c);
    }
    L.P_ = &B.P;
    L.end_ = 1e18;
    L.pool_ = B.P.rack;
    L.pool_.add_all(B.P.unseen);
    L.get_helpers(1);
    auto& h = *L.helpers_[0];
    std::vector<double> ms(style.size() + 1, 0);
    std::string out;
    float top = -1e9f;
    for (const auto& c : R.cands) top = std::max(top, c.static_eq);
    for (size_t c : pick) {
      const SimCandidate& x = R.cands[c];
      const auto C = L.as_cand(B.P, x.move);
      out += fmt("%s{\"m\":\"%s\",\"r\":%d,\"left\":%d,\"nt\":%d,\"type\":%d,\"sc\":%d,\"eq\":%.2f,\"n\":%d,\"w\":%.5f,\"e\":%.2f,\"post\":%.5f,\"uw\":%.5f", c == pick[0] ? "" : ",",
                 move_str(B.P.board, x.move).c_str(), (int)c, C.left, x.move.type == MT_PLACE ? (int)x.move.ntiles : 0, (int)x.move.type, (int)x.move.score, x.static_eq - top, x.n,
                 x.mean_win(), x.mean_eq(), x.post, Simulator::unseen_worth(B.P, x.move, top));
      for (const auto& v : B.v)
        if (v.known && v.m.same_as(x.move)) out += fmt(",\"judge\":[%.5f,%.2f,%.5f]", v.win, v.points, v.soft);
      out += ",\"s\":[";
      const double t1 = now_s();
      const int more = (int)opt.at("statics");
      for (int k = 0; k < more; ++k) {  // static play-outs, by the final spread
        const int e = L.play_out(h, C, LateSolver::deal_set(B.P, sp.seed, k, nullptr));
        out += fmt("%s%d", k ? "," : "", e);
      }
      ms[0] += now_s() - t1;
      out += "],\"v\":[";
      for (size_t a = 0; a < style.size(); ++a) {
        out += a ? ",[" : "[";
        for (int k = 0; k < K; ++k) {
          const double t2 = now_s();
          double w = 0;
          bool sure = false;
          L.verdict(h, C, LateSolver::deal_set(B.P, sp.seed, k, nullptr), style[a].second, w, sure);
          ms[a + 1] += now_s() - t2;
          out += fmt("%s%d", k ? "," : "", (int)std::lround(100 * w));
        }
        out += "]";
      }
      out += "]}";
    }
    std::string cost;
    for (size_t a = 0; a < ms.size(); ++a) cost += fmt("%s%.4f", a ? "," : "", 1000 * ms[a] / (double)pick.size() / (a ? K : opt.at("statics")));
    out = fmt("{\"s\":%d,\"i\":%d,\"bag\":%d,\"w\":%.4f,\"spread\":%d,\"jd\":%d,\"best\":\"%s\",\"ms\":[%s],\"c\":[", (int)B.seed, B.id, B.bag, B.weight, B.P.spread(), B.n,
              B.v[(size_t)B.best].text.c_str(), cost.c_str()) + out + "]}\n";
    std::lock_guard<std::mutex> lock(mu);
    std::fputs(out.c_str(), stdout);
    std::fflush(stdout);
  });
  std::fprintf(stderr, "done after %.0f s\n", now_s() - t0);
}

int bank(const App& app, const char* file, int piece, int pieces, int threads, const std::vector<std::string>& names,
         const std::vector<EngineConfig>& ask) {
  std::vector<Banked> all;
  std::ifstream in(file);
  Rng rng(1);
  int line = 0, bad = 0;
  for (std::string l; std::getline(in, l); ++line) {
    if (line % pieces != piece) continue;
    std::vector<std::string> f;
    std::istringstream is(l);
    for (std::string x; std::getline(is, x, '\t');) f.push_back(x);
    Banked B;
    std::string err;
    Game g;
    if (f.size() != 11 || !from_cgp(f[5], app.lex, g, rng, err)) {
      std::fprintf(stderr, "line %d: %s\n", line, err.c_str());
      ++bad;
      continue;
    }
    B.seed = std::strtoull(f[0].c_str(), nullptr, 10);
    B.id = std::atoi(f[1].c_str());
    B.bag = std::atoi(f[2].c_str());
    B.weight = std::atof(f[4].c_str());
    B.best = std::atoi(f[6].c_str());
    B.base = std::atoi(f[7].c_str());
    B.base3 = std::atoi(f[8].c_str());
    B.n = std::atoi(f[9].c_str());
    B.P = Position::from_game(g);
    B.P.has_opp_last = false;
    std::istringstream ms(f[10]);
    bool fine = B.P.bag_n == B.bag;
    for (std::string x; std::getline(ms, x, '|');) {
      Banked::Value v;
      const size_t c1 = x.find(':'), c2 = x.find(':', c1 + 1), c3 = x.find(':', c2 + 1);
      v.text = x.substr(0, c1);
      fine &= parse_move(B.P.board, v.text, v.m, err);
      if (v.m.type == MT_PLACE) v.m.score = score_move(B.P.board, v.m);
      v.known = x[c1 + 1] != '-';
      v.win = std::atof(x.c_str() + c1 + 1);
      v.points = std::atof(x.c_str() + c2 + 1);
      if (c3 != std::string::npos) v.soft = std::atof(x.c_str() + c3 + 1);
      B.v.push_back(v);
    }
    if (!fine) {
      std::fprintf(stderr, "line %d: bag %d of %d, %s\n", line, B.P.bag_n, B.bag, err.c_str());
      ++bad;
      continue;
    }
    all.push_back(B);
  }
  std::fprintf(stderr, "%d turns, %d not read\n", (int)all.size(), bad);
  if (opt.at("inner") > 0) {
    inner(app, all, threads);
    return 0;
  }
  std::vector<std::unique_ptr<Engine>> engine;
  std::vector<std::unique_ptr<Tools>> tools;
  for (int t = 0; t < threads; ++t) {
    engine.emplace_back(new Engine(&app.lex, &app.leaves, &app.wm));
    tools.emplace_back(new Tools(app));
  }
  const double t0 = now_s();
  for (int q = 0; q < 2; ++q)  // up to 1.5 s a move on a quiet machine, a thread a core; longer searches on all
    parallel(all.size(), q ? threads : std::max(1, threads / 2), [&](size_t i, int t) {
      all[i].picks.resize(ask.size());
      all[i].ms.resize(ask.size());
      for (size_t a = 0; a < ask.size(); ++a)
        if ((ask[a].sim.time_limit > 1.5) == (q == 1)) {
          const double t1 = now_s();
          all[i].picks[a] = engine[(size_t)t]->choose(all[i].P, ask[a]).move;
          all[i].ms[a] = 1000 * (now_s() - t1);
        }
    });
  std::fprintf(stderr, "asked in %.0f s\n", now_s() - t0);
  std::atomic<int> fresh{0};
  std::mutex mu;
  parallel(all.size(), threads, [&](size_t i, int t) {
    Banked& B = all[i];
    Table G(*tools[(size_t)t], B.P, mix64(B.seed ^ (u64)B.id * 0x9E3779B97F4A7C15ULL));
    const auto value = [&](const Move& m) {
      ++fresh;
      return G.mean(1, G.add(m), B0, G.deals(B.n));
    };
    std::vector<int> at;
    for (const Move& m : B.picks) {
      int k = -1;
      for (size_t j = 0; j < B.v.size() && k < 0; ++j)
        if (B.v[j].m.same_as(m)) k = (int)j;
      if (k < 0) {
        Banked::Value v;
        v.m = m;
        v.text = move_str(B.P.board, m);
        k = (int)B.v.size();
        B.v.push_back(v);
      }
      at.push_back(k);
    }
    if (opt.at("note") > 0) {  // the best of the engine's candidates by its own two plies are to be valued as well
      SimParams sp = champion(600, mix64(B.seed ^ (u64)B.id * 0x6E6F7465ULL));
      sp.halve = false;
      sp.min_iterations = 1 << 30;
      const std::vector<Move> c = tools[(size_t)t]->sim.candidates(B.P, 30);
      std::vector<SimCandidate> r;
      if (c.size() > 1) r = tools[(size_t)t]->sim.run(B.P, c, sp).cands;
      std::stable_sort(r.begin(), r.end(), [](const SimCandidate& x, const SimCandidate& y) {
        return x.mean_win() + 0.0008 * x.mean_eq() > y.mean_win() + 0.0008 * y.mean_eq();
      });
      for (size_t q = 0; q < r.size() && q < (size_t)opt.at("note"); ++q) {
        bool have = false;
        for (const auto& v : B.v) have |= v.m.same_as(r[q].move);
        if (have) continue;
        Banked::Value v;
        v.m = r[q].move;
        v.text = move_str(B.P.board, v.m);
        B.v.push_back(v);
      }
    }
    if (B.v.size() > 1)  // with one move only nothing is lost and nothing needs a value
      for (auto& v : B.v)
        if (!v.known) {
          const Table::Mean x = value(v.m);
          v.win = x.win;
          v.points = x.points;
          v.soft = x.soft;
          v.known = true;
        }
    if (B.v.size() > 1 && opt.at("more") > 0) {  // all the moves on so many more deals
      const int m = (int)opt.at("more");
      const double part = m / (double)(m + B.n);
      for (auto& v : B.v) {
        const Table::Mean x = G.mean(1, G.add(v.m), B0 + B.n, m);
        v.win += part * (x.win - v.win);
        v.points += part * (x.points - v.points);
        v.soft += part * (x.soft - v.soft);
      }
      B.n += m;
    }
    const auto show = [&](int k) { return fmt("[\"%s\",%.5f,%.2f,%.5f]", B.v[(size_t)k].text.c_str(), B.v[(size_t)k].win, B.v[(size_t)k].points, B.v[(size_t)k].soft); };
    std::string list;
    for (size_t a = 0; a < at.size(); ++a) list += fmt("%s[%s,%.0f]", a ? "," : "", show(at[a]).c_str(), B.ms[a]);
    std::string out = fmt("{\"s\":%d,\"i\":%d,\"bag\":%d,\"w\":%.4f", (int)B.seed, B.id, B.bag, B.weight);
    out += ",\"best\":" + show(B.best) + ",\"base\":" + show(B.base) + ",\"base3\":" + show(B.base3) + ",\"picks\":[" + list + "]";
    if (B.v.size() > 1 && mix64((u64)B.id) % 25 == 0) {
      const Table::Mean x = value(B.v[(size_t)B.best].m);
      out += fmt(",\"check\":[%.5f,%.2f]", x.win, x.points);
    }
    if (B.bag > 7) {
      out += fmt(",\"n\":%d,\"all\":[", B.n);
      for (size_t k = 0; k < B.v.size(); ++k) out += (k ? "," : "") + show((int)k);
      out += "]";
      if (opt.at("note") > 0) {  // each move: type, tiles, equity, leave, score; two plies: win, points, share with an empty bag, tiles in it;
        out += ",\"note\":[";      // to the end: win, soft, points
        Tools& T = *tools[(size_t)t];
        const u64 s = mix64(B.seed * 31 ^ (u64)B.id);
        for (size_t q = 0; q < B.v.size(); ++q) {
          const Move& m = B.v[q].m;
          Move full = m;
          for (const Move& c : T.sim.candidates(B.P, 1 << 30))
            if (c.same_as(m)) full = c;  // with its equity
          Board b = B.P.board;
          if (m.type == MT_PLACE) b.place(app.lex, m);
          Rack kept = B.P.rack;
          kept.sub_all(m.used());
          double a[7] = {0, 0, 0, 0, 0, 0, 0};
          const int K = 1000;
          for (int k = 0; k < K; ++k) {
            Simulator::Deal D;
            Simulator::make_deal(B.P, s, k, nullptr, nullptr, D);
            float e, w;
            Simulator::Leaf l;
            T.sim.simulate(B.P, b, D, m, T.gen, 2, s ^ (u64)k, e, w, 0, &l);
            a[0] += w / (double)K;
            a[1] += e / (double)K;
            a[2] += (l.over || l.bag == 0) / (double)K;
            a[3] += (l.over ? 0 : l.bag) / (double)K;
            T.sim.simulate(B.P, b, D, m, T.gen, 1000, s ^ (u64)k, e, w);
            a[4] += w / (double)K;
            a[5] += 0.5 * std::erfc(-(e + B.P.spread()) / (15 * std::sqrt(2.0))) / K;
            a[6] += e / (double)K;
          }
          out += fmt("%s[%d,%d,%.2f,%.2f,%d,%.5f,%.2f,%.3f,%.2f,%.5f,%.5f,%.2f]", q ? "," : "", (int)m.type, m.type == MT_PLACE ? (int)m.ntiles : 0, full.equity,
                     app.leaves.value(kept), (int)m.score, a[0], a[1], a[2], a[3], a[4], a[5], a[6]);
        }
        out += "]";
      }
    }
    out += "}\n";
    std::lock_guard<std::mutex> lock(mu);
    std::fputs(out.c_str(), stdout);
    std::fflush(stdout);
  });
  std::printf("{\"names\":[");
  for (size_t a = 0; a < names.size(); ++a) std::printf("%s\"%s\"", a ? "," : "", names[a].c_str());
  std::printf("]}\n");
  std::fprintf(stderr, "%d moves valued; done after %.0f s\n", (int)fresh, now_s() - t0);
  return bad ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
  const std::string mode = argc > 1 ? argv[1] : "";
  if (argc < 5) return 2;
  App app;
  std::streambuf* const buf = std::cout.rdbuf(nullptr);
  if (!app.load_lexicon(argv[2], true)) return 1;
  std::cout.rdbuf(buf);
  if (mode == "inner") opt["inner"] = 1;
  if (mode == "bank" || mode == "inner") {  // LEXICON FILE PIECE PIECES THREADS "SPEC;SPEC..."
    if (argc < 8) return 2;
    std::vector<std::string> names;
    std::vector<EngineConfig> ask;
    std::istringstream is(argv[7]);
    for (std::string w; std::getline(is, w, ';');) {
      EngineConfig cfg;
      std::string err;
      if (!EngineConfig::parse(w, cfg, err)) {
        std::fprintf(stderr, "%s: %s\n", w.c_str(), err.c_str());
        return 2;
      }
      names.push_back(w);
      ask.push_back(cfg);
    }
    for (int a = 8; a < argc; ++a) {
      const std::string s = argv[a];
      opt[s.substr(0, s.find('='))] = std::atof(s.c_str() + s.find('=') + 1);
    }
    return bank(app, argv[3], std::atoi(argv[4]), std::atoi(argv[5]), std::atoi(argv[6]), names, ask);
  }
  const u64 seed = std::strtoull(argv[3], nullptr, 10);
  const int games = std::atoi(argv[4]);
  if (mode == "check") return check(app, seed, games);
  if (mode == "probe") return probe(app, seed, games);
  if (argc < 10) return 2;
  const int piece = std::atoi(argv[5]), pieces = std::atoi(argv[6]), threads = std::atoi(argv[7]), strong = std::atoi(argv[9]);
  const double secs = std::atof(argv[8]);
  for (int a = 10; a < argc; ++a) {
    const std::string s = argv[a];
    opt[s.substr(0, s.find('='))] = std::atof(s.c_str() + s.find('=') + 1);
  }
  if (mode == "mid") {
    mid(app, seed, piece, games, pieces, threads, secs);
    return 0;
  }
  if (mode == "leaves") {
    leaves(app, seed, piece, games, pieces, threads, secs);
    return 0;
  }
  if (mode == "fit") {
    fit(app, seed, piece, games, pieces, threads, secs);
    return 0;
  }
  const auto config = [](const std::string& spec) {
    EngineConfig cfg;
    std::string err;
    if (!EngineConfig::parse(spec, cfg, err)) {
      std::fprintf(stderr, "%s: %s\n", spec.c_str(), err.c_str());
      std::exit(2);
    }
    return cfg;
  };
  if (mode == "loss") {
    std::vector<Player> who;
    const char* v = std::getenv("PLAYERS");
    std::istringstream is(v ? v : "");
    for (std::string w; std::getline(is, w, ';');) {
      Player p;
      if (w.size() > 2 && w[1] == '/') {
        p.share = w[0] - '0';
        w = w.substr(2);
      }
      if (w.back() == '!') {
        p.told = true;
        w.pop_back();
      }
      p.cfg = config(w);
      p.name = w + (p.told ? "!" : "");
      who.push_back(p);
    }
    if (who.size() < 4) return 2;
    loss(app, seed, piece, games, pieces, threads, secs, who);
    return 0;
  }
  if (mode == "phases") {
    std::vector<EngineConfig> who = {config("champion:time=1"), config("champion:time=0.3"),
                                     config("champion:cands=100,time=" + std::to_string(opt["long"]))};
    if (const char* v = std::getenv("VARIANTS")) {  // more players, by their settings, with ";" between
      std::istringstream is(v);
      for (std::string w; std::getline(is, w, ';');) who.push_back(config(w));
    }
    phases(app, seed, piece, games, pieces, threads, secs, who);
    return 0;
  }
  std::vector<EngineConfig> ask = {config("champion:time=1"), config("champion:time=1"), config("champion:time=0.3"),
                               config("champion:cands=100,time=" + std::to_string(opt["long"]))};
  if (const char* v = std::getenv("VARIANTS")) {  // more players, by their settings, with ";" between
    std::istringstream is(v);
    for (std::string x; std::getline(is, x, ';');) ask.push_back(config(x));
  }
  std::vector<std::unique_ptr<Engine>> engine;
  std::vector<std::unique_ptr<Tools>> tools;
  for (int t = 0; t < threads; ++t) {
    engine.emplace_back(new Engine(&app.lex, &app.leaves, &app.wm));
    tools.emplace_back(new Tools(app));
  }
  const double t0 = now_s();
  const int batch = (int)opt["batch"];
  int done = 0;
  for (int from = piece; from < games && now_s() - t0 < secs; from += batch * pieces) {
    const int end = std::min(games, from + batch * pieces), n = (end - from + pieces - 1) / pieces;
    const double t1 = now_s();
    std::vector<Turn> all = turns(app, seed, from, end, pieces);
    const double t2 = now_s();
    for (int step = 0; step < 2; ++step)  // the engine's own moves on a quiet machine, a thread a core; the long search on all
      parallel(all.size(), step ? threads : std::max(1, threads / 2), [&](size_t k, int t) {
        for (int q = 0; q < (int)ask.size(); ++q)
          if ((q == 3) == (step == 1)) all[k].picks.push_back(engine[(size_t)t]->choose(all[k].P, ask[(size_t)q]).move);
        if (step) std::rotate(all[k].picks.begin() + 3, all[k].picks.end() - 1, all[k].picks.end());
      });
    const double t3 = now_s();
    std::stable_sort(all.begin(), all.end(), [](const Turn& x, const Turn& y) { return x.P.bag_n > y.P.bag_n; });  // the long ones first
    std::vector<std::string> out(all.size());
    parallel(all.size(), threads, [&](size_t k, int t) {
      out[k] = judge_turn(*tools[(size_t)t], all[k], seed, strong > 0 && all[k].id / 100 / pieces % strong == 0);
    });
    done += n;
    for (const std::string& x : out) std::printf("%s\n", x.c_str());
    std::printf("{\"games\":%d,\"first\":%d}\n", n, from);
    std::fflush(stdout);
    std::fprintf(stderr, "games from %d: %d turns; made in %.0f s, asked in %.0f s, judged in %.0f s\n", from, (int)all.size(), t2 - t1, t3 - t2, now_s() - t3);
  }
  double te = 0, tp = 0;
  long ne = 0, ns = 0, np = 0;
  for (const auto& x : tools) {
    te += x->t_eg;
    tp += x->t_plan;
    ne += x->n_eg;
    ns += x->n_solved;
    np += x->n_plan;
  }
  std::fprintf(stderr, "%d games in %.0f s; %ld endgames, %.2f ms each, %.1f%% proven; %ld plans, %.1f ms each\n", done, now_s() - t0, ne,
               1000 * te / (double)std::max(1L, ne), 100.0 * (double)ns / (double)std::max(1L, ne), np, 1000 * tp / (double)std::max(1L, np));
  return 0;
}
