// Lab: review of the shared endgame search.   rev93 MODE LEXICON ...
//   small N SEED               small endgames (blanks, scoreless turns, dead racks) against a plain full search
//   mid POS EVERY FROM N SECS  real endgames: one thread against many, the list of the root's moves, and its bounds
//   time POS EVERY FROM N      the end by the clock with 1 to 64 threads
//   same POS EVERY FROM N      one thread, printed in full, to compare two versions
//   loop POS N THREADS SECS    many solves in one process: memory
//   turns SECS THREADS N       whole turns with 8 to 20 tiles in the bag
#include <atomic>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <map>
#include <set>
#include <thread>
inline void rev_chaos(unsigned p) {
  static std::atomic<uint64_t> seeds{1};
  thread_local uint64_t s = seeds.fetch_add(1) * 0x9E3779B97F4A7C15ull;
  s ^= s << 13;
  s ^= s >> 7;
  s ^= s << 17;
  if ((s >> 20) % p) return;
  const unsigned r = (unsigned)(s >> 40) % 8;
  if (r < 6) std::this_thread::yield();
  else std::this_thread::sleep_for(std::chrono::microseconds(r * 7));
}
#define main tilefish_main
#include ENGINE
#undef main
using namespace tf;
#ifdef NEW
#define TRIAL(e, t) (e).set_trial(t)
#define THREADS_OF(r) (r).threads
#else
#define TRIAL(e, t) (void)(t)
#define THREADS_OF(r) 1
#endif

static std::string key_of(const Move& m) {  // what is laid where: a single tile has one key in both directions
  if (m.type != MT_PLACE) return "pass";
  std::string s;
  for (int i = 0; i < m.len; ++i)
    if (m.tiles[i]) s += fmt("%d:%d ", (int)m.square(i), (int)m.tiles[i]);
  return s;
}
static EvalCtx plain() {
  EvalCtx c;
  c.allow_exchange = c.use_leaves = false;
  c.add_pass = true;
  return c;
}
struct Plain {
  const Lexicon& lex;
  MoveGen gen;
  long nodes = 0, cap = 0;
  explicit Plain(const Lexicon& l) : lex(l), gen(&l, nullptr) {}
  bool over() const { return nodes > cap; }
  int after(const Board& b, const Rack& me, const Rack& opp, const Move& m, int passes, int zeros, int alpha, int beta) {
    if (m.type != MT_PLACE) return -go(b, opp, me, passes + 1, zeros + 1, -beta, -alpha);
    Rack left = me;
    left.sub_all(m.used());
    if (!left.n) return m.score + 2 * opp.face();
    Board n = b;
    n.place(lex, m);
    return m.score - go(n, opp, left, 0, m.score ? 0 : zeros + 1, m.score - beta, m.score - alpha);
  }
  int go(const Board& b, const Rack& me, const Rack& opp, int passes, int zeros, int alpha, int beta) {
    if (++nodes > cap) return 0;
    if (passes >= 2 || zeros >= 6) return opp.face() - me.face();
    std::vector<Move> mv;
    gen.generate_all(b, me, plain(), mv);
    std::stable_sort(mv.begin(), mv.end(), [&](const Move& x, const Move& y) {
      const auto f = [&](const Move& m) { return m.type != MT_PLACE ? -1 : m.score + (m.ntiles == me.n ? 1000 : 0); };
      return f(x) > f(y);
    });
    int best = -1000000;
    for (const Move& m : mv) {
      const int v = after(b, me, opp, m, passes, zeros, std::max(alpha, best), beta);
      if (over()) return 0;
      best = std::max(best, v);
      if (best >= beta) break;
    }
    return best;
  }
};
struct Pos {
  int number = 0;
  Board b;
  Rack me, opp;
  int zeros = 0;
};
static bool read_all(const char* file, const Lexicon& lex, int every, int from, int n, std::vector<Pos>& out) {
  std::ifstream in(file);
  std::string line;
  for (int k = 0; std::getline(in, line) && (int)out.size() < n; ++k) {
    if (k % every != from) continue;
    Game g;
    std::string err;
    Rng rng(1);
    if (!from_cgp(trim(line.substr(line.find('\t') + 1)), lex, g, rng, err)) {
      std::printf("cannot read %s: %s\n", line.c_str(), err.c_str());
      return false;
    }
    const Position P = Position::from_game(g);
    Pos p;
    p.number = std::atoi(line.c_str());
    p.b = P.board;
    p.me = P.rack;
    p.opp = P.unseen;
    p.zeros = P.zeros;
    out.push_back(p);
  }
  return !out.empty();
}
static std::string where(const Pos& p) { return p.me.str() + "/" + p.opp.str() + " zeros " + std::to_string(p.zeros) + " no " + std::to_string(p.number); }

// The list of the root's moves: every legal one once, nothing else; the best one first.
static std::string list_fault(const Pos& p, const EndgameResult& r, MoveGen& gen) {
  std::vector<Move> legal;
  gen.generate_all(p.b, p.me, plain(), legal);
  std::set<std::string> want, got;
  for (const Move& m : legal) want.insert(key_of(m));
  for (const auto& x : r.root) got.insert(key_of(x.first));
  if (want != got) return fmt("the list has %d moves, %d are legal", (int)got.size(), (int)want.size());
  if (!want.count(key_of(r.best))) return "the best move is not legal";
  if (r.pv.empty() || !r.pv[0].same_as(r.best)) return "the line begins with another move";
  if (r.solved) {
    if (!r.root[0].first.same_as(r.best) || r.root[0].second != r.value) return "another move is first in the list";
    for (size_t i = 1; i < r.root.size(); ++i)
      if (r.root[i].second > r.root[i - 1].second) return "the list is not in order";
  }
  return "";
}

static int small(App& app, int n, u64 seed) {
  Plain search(app.lex);
  MoveGen gen(&app.lex, &app.leaves);
  Rng rng(seed);
  std::map<int, std::unique_ptr<EndgameSolver>> solvers;
  for (int bits : {2, 7, 18}) solvers[bits].reset(new EndgameSolver(&app.lex, bits));
  int done = 0, skipped = 0, bad = 0, open = 0, solves = 0, bounds = 0, shared = 0, onlypass = 0, one = 0, blanks = 0, dead = 0;
  for (int gi = 0; done < n; ++gi) {
    Rng rr(seed * 1000003 + (u64)gi);
    Game g;
    g.reset(rr);
    const int upto = 3 + (int)rng.below(6);
    while (!g.over && (g.bag.n > 0 || g.rack[0].n + g.rack[1].n > upto)) {
      const Position P = Position::from_game(g);
      g.apply(app.lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), rr);
    }
    if (g.over) continue;
    const Position P = Position::from_game(g);
    Pos p;
    p.b = P.board;
    p.me = P.rack;
    p.opp = P.unseen;
    p.number = gi;
    const int zs[] = {0, 0, 0, 1, 2, 3, 4, 5};
    p.zeros = zs[rng.below(8)];
    if (rng.below(3) == 0) {  // a dead rack or two
      for (Rack* r : {&p.me, &p.opp})
        if (rng.below(2)) {
          const int k = std::min(r->n, 2);
          r->clear();
          const char* hard = "QVCJ";
          for (int i = 0; i < k; ++i) r->add(hard[rng.below(4)] - 'A' + 1);
        }
      ++dead;
    }
    if (rng.below(3) == 0) {  // both blanks
      for (int b = p.me.c[0] + p.opp.c[0]; b < 2; ++b) {  // there are no more than two
        Rack& r = rng.below(2) ? p.me : p.opp;
        for (int L = 1; L < NLET; ++L)
          if (r.c[L]) {
            r.sub(L);
            r.add(0);
            break;
          }
      }
      ++blanks;
    }
    std::vector<Move> legal;
    gen.generate_all(p.b, p.me, plain(), legal);
    search.nodes = 0;
    search.cap = 30000;
    const int truth = search.go(p.b, p.me, p.opp, 0, p.zeros, -100000, 100000);
    if (search.over()) {
      ++skipped;
      continue;
    }
    ++done;
    onlypass += legal.size() == 1;
    one += legal.size() == 2;
    bool checked = false;
    for (int k = 0; k < 6; ++k) {
      const int ts[] = {1, 2, 3, 4, 8, 16, 64}, bs[] = {2, 7, 18};
      const int threads = ts[rng.below(7)], trial = (int)rng.below(3), bits = bs[rng.below(3)];
      EndgameSolver& eg = *solvers[bits];
      TRIAL(eg, trial);
      EndgameParams ep;
      ep.threads = threads;
      ep.tt_bits = bits;
      ep.time_limit = 30;
      const EndgameResult r = eg.solve(p.b, p.me, p.opp, p.zeros, ep);
      ++solves;
      shared += THREADS_OF(r) > 1;
      open += !r.solved;
      if (!r.solved) std::printf("OPEN %s, threads %d trial %d bits %d depth %d nodes %ld\n", where(p).c_str(), threads, trial, bits, r.depth, r.nodes);
      std::string why = list_fault(p, r, gen);
      if (why.empty() && r.solved && r.value != truth) why = fmt("value %d is not %d", r.value, truth);
      if (why.empty() && r.solved) {
        search.nodes = 0;
        search.cap = 30000;
        const int worth = search.after(p.b, p.me, p.opp, r.best, 0, p.zeros, -100000, 100000);
        if (!search.over() && worth != r.value) why = fmt("the move is worth %d, not %d", worth, r.value);
        if (why.empty() && !checked) {  // every other value of the list is a bound from above
          checked = true;
          search.nodes = 0;
          search.cap = 60000;
          for (const auto& x : r.root) {
            const int v = search.after(p.b, p.me, p.opp, x.first, 0, p.zeros, x.second, x.second + 1);
            if (search.over()) break;
            ++bounds;
            if (v > x.second) {
              why = fmt("%s is worth more than the %d of the list", move_str(p.b, x.first).c_str(), x.second);
              break;
            }
          }
        }
      }
      if (!why.empty()) {
        ++bad;
        std::printf("BAD %s, threads %d trial %d bits %d: %s\n", where(p).c_str(), threads, trial, bits, why.c_str());
        std::fflush(stdout);
      }
    }
  }
  std::printf("small: %d endgames (%d too long left out; %d with only a pass, %d with one play, %d with blanks put in, %d with dead racks), %d solves, %d shared, %d not finished, %d bounds checked, %d bad\n",
              done, skipped, onlypass, one, blanks, dead, solves, shared, open, bounds, bad);
  return bad > 0;
}

static int mid(App& app, const char* file, int every, int from, int n, double limit) {
  std::vector<Pos> all;
  if (!read_all(file, app.lex, every, from, n, all)) return 2;
  MoveGen gen(&app.lex, &app.leaves);
  EndgameSolver one(&app.lex, 20), many(&app.lex, 20), rest(&app.lex, 20);
  int bad = 0, solves = 0, both = 0, bounds = 0, open = 0, shared = 0;
  Rng rng(7 + (u64)from);
  for (const Pos& p : all) {
    EndgameParams ep;
    ep.time_limit = limit;
    TRIAL(one, 0);
    const EndgameResult alone = one.solve(p.b, p.me, p.opp, p.zeros, ep);
    if (!alone.solved) {
      ++open;
      continue;
    }
    for (int k = 0; k < 4; ++k) {
      const int ts[] = {2, 4, 8, 32}, bs[] = {6, 12, 16, 20};
      const int threads = ts[k], trial = rng.below(2) ? 0 : 1 + (int)rng.below(2), bits = bs[rng.below(4)];
      ep.threads = threads;
      ep.tt_bits = bits;
      ep.time_limit = 3 * limit;
      TRIAL(many, trial);
      const EndgameResult r = many.solve(p.b, p.me, p.opp, p.zeros, ep);
      ++solves;
      shared += THREADS_OF(r) > 1;
      std::string why = list_fault(p, r, gen);
      both += r.solved;
      if (why.empty() && r.solved && r.value != alone.value) why = fmt("value %d, one thread %d", r.value, alone.value);
      if (why.empty() && r.solved)
        for (size_t i = 0; i < std::min<size_t>(6, r.root.size()); ++i) {
          const Move& m = r.root[i].first;
          int v;
          if (m.type != MT_PLACE) continue;
          Board b = p.b;
          b.place(app.lex, m);
          Rack left = p.me;
          left.sub_all(m.used());
          if (!left.n) {
            v = m.score + 2 * p.opp.face();
          } else {
            EndgameParams q;
            q.time_limit = limit;
            const EndgameResult a = rest.solve(b, p.opp, left, m.score ? 0 : p.zeros + 1, q);
            if (!a.solved) continue;
            v = m.score - a.value;
          }
          ++bounds;
          if (i == 0 ? v != r.value : v > r.root[i].second) {
            why = fmt("%s (place %d) is worth %d, the list says %d", move_str(p.b, m).c_str(), (int)i, v, r.root[i].second);
            break;
          }
        }
      if (!why.empty()) {
        ++bad;
        std::printf("BAD %s, threads %d trial %d bits %d: %s\n", where(p).c_str(), threads, trial, bits, why.c_str());
        std::fflush(stdout);
      }
    }
  }
  std::printf("mid: %d endgames (%d open on one thread), %d solves, %d shared, %d proven, %d values of the list checked, %d bad\n", (int)all.size(), open, solves, shared, both, bounds, bad);
  return bad > 0;
}

static int by_clock(App& app, const char* file, int every, int from, int n) {
  std::vector<Pos> all;
  if (!read_all(file, app.lex, every, from, n, all)) return 2;
  MoveGen gen(&app.lex, &app.leaves);
  int bad = 0;
  for (double limit : {0.0, 0.0001, 0.001, 0.01, 0.1})
    for (int threads : {1, 2, 4, 8, 64}) {
      EndgameSolver eg(&app.lex, 20);
      std::vector<double> late;
      int solved = 0;
      for (const Pos& p : all) {
        EndgameParams ep;
        ep.threads = threads;
        ep.time_limit = limit;
        const double t0 = steady_s();
        const EndgameResult r = eg.solve(p.b, p.me, p.opp, p.zeros, ep);
        const double t = steady_s() - t0;
        solved += r.solved;
        if (&p != &all[0]) late.push_back(t - limit);
        const std::string why = list_fault(p, r, gen);
        if (!why.empty()) {
          ++bad;
          std::printf("BAD %s, threads %d limit %g: %s\n", where(p).c_str(), threads, limit, why.c_str());
        }
      }
      std::sort(late.begin(), late.end());
      const double most = late.back(), p95 = late[(size_t)(.95 * (double)(late.size() - 1))];
      std::printf("limit %6.1f ms, %2d threads: %3d of %3d solved; past the limit by %6.2f ms (95%%), %6.2f ms at most%s\n", 1000 * limit, threads, solved, (int)all.size(), 1000 * p95, 1000 * most,
                  most > 0.2 * limit + 0.020 ? "   OVER 1.2 x + 20 ms" : "");
      std::fflush(stdout);
    }
  std::printf("time: %d bad\n", bad);
  return bad > 0;
}

static void show(const char* what, const Pos& p, const EndgameResult& r) {
  u64 h = 0;
  for (const auto& x : r.root) h = mix64(h ^ (u64)(x.second + 100000)) ^ mix64(std::hash<std::string>()(move_str(p.b, x.first)));
  std::printf("%s %d: %s %d depth %d solved %d nodes %ld pv %d list %d %016llx\n", what, p.number, move_str(p.b, r.best).c_str(), r.value, r.depth, r.solved ? 1 : 0, r.nodes, (int)r.pv.size(), (int)r.root.size(),
              (unsigned long long)h);
}
static int same_as_before(App& app, const char* file, int every, int from, int n) {
  std::vector<Pos> all;
  if (!read_all(file, app.lex, every, from, n, all)) return 2;
  EndgameSolver eg(&app.lex, 18), who(&app.lex, 18);
  Rng rng(3);
  for (const Pos& p : all) {
    EndgameParams a;
    a.tt_bits = 18;
    for (long nodes : {1L, 200L, 5000L, 60000L}) {
      a.max_nodes = nodes;
      a.threads = 1 + (int)rng.below(4);
      show("nodes", p, eg.solve(p.b, p.me, p.opp, p.zeros, a));
    }
    EndgameParams d;
    d.tt_bits = 18;
    d.time_limit = 1e6;
    for (int depth : {0, 1, 2, 4, 5}) {
      d.max_depth = depth;
      show("depth", p, eg.solve(p.b, p.me, p.opp, p.zeros, d));
    }
    EndgameParams w;
    w.tt_bits = 18;
    w.time_limit = 1e6;
    Rack pool = p.me;
    pool.add_all(p.opp);
    w.pool = &pool;
    for (int k = 0; k < 4; ++k) {
      w.lead = (int)rng.below(121) - 60;
      for (size_t i = 0; i < w.decided.size(); ++i) w.decided[i] = std::max(3, 40 - 5 * (int)i);
      w.work = 100 + (long)rng.below(20000);
      w.max_depth = 2 + (int)rng.below(8);
      w.fresh = k == 0;
      show("who", p, who.solve(p.b, p.me, p.opp, p.zeros, w));
    }
  }
  return 0;
}
static long peak_mb() {
  std::ifstream in("/proc/self/status");
  std::string line;
  while (std::getline(in, line))
    if (line.compare(0, 6, "VmHWM:") == 0) return std::atol(line.c_str() + 6) / 1024;
  return -1;
}
static int loop(App& app, const char* file, int n, int threads, double secs) {
  std::vector<Pos> all;
  if (!read_all(file, app.lex, 1, 0, n, all)) return 2;
  std::printf("loop: %ld MB before\n", peak_mb());
  EndgameSolver eg(&app.lex, 20);
  int solved = 0;
  for (size_t k = 0; k < all.size(); ++k) {
    const Pos& p = all[k];
    EndgameParams ep;
    ep.threads = threads;
    ep.time_limit = secs;
    solved += eg.solve(p.b, p.me, p.opp, p.zeros, ep).solved;
    if ((k + 1) % (all.size() / 4) == 0) std::printf("loop: %d threads, %d solves of %g s, %d solved, peak %ld MB\n", threads, (int)k + 1, secs, solved, peak_mb());
    std::fflush(stdout);
  }
  return 0;
}
static int turns(App& app, double secs, int threads, int n) {
  EngineConfig c;
  std::string err;
  if (!EngineConfig::parse(fmt("champion:time=%g", secs), c, err)) return 2;
  c.threads = c.sim.threads = threads;
  MoveGen gen(&app.lex, &app.leaves);
  std::vector<double> late;
  std::map<std::string, int> phases;
  double worst = 0;
  std::string worst_at;
  for (int gi = 0; (int)late.size() < n; ++gi) {
    Rng rr(4400 + (u64)gi);
    Game g;
    g.reset(rr);
    while (!g.over && g.bag.n > 20) {
      const Position P = Position::from_game(g);
      g.apply(app.lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), rr);
    }
    while (!g.over && g.bag.n > 7 && (int)late.size() < n) {
      Position P = Position::from_game(g);
      if (gi % 3 == 0)  // the blanks that are not on the board yet come into the hand: the longest lists
        for (int k = 0; k < 2 && P.unseen.c[0]; ++k)
          for (int L = 1; L < NLET; ++L)
            if (P.rack.c[L]) {
              P.rack.sub(L);
              P.rack.add(0);
              P.unseen.add(L);
              P.unseen.sub(0);
              break;
            }
      const double t0 = steady_s();
      const Decision D = app.eng().choose(P, c);
      const double t = steady_s() - t0;
      late.push_back(t / secs);
      if (t / secs > worst) worst = t / secs, worst_at = fmt("%d in the bag, %s", P.bag_n, P.rack.str().c_str());
      ++phases[D.info.substr(0, D.info.find(','))];
      const Position now = Position::from_game(g);
      g.apply(app.lex, gen.generate_best(now.board, now.rack, Simulator::ctx_for(now)), rr);
    }
  }
  std::sort(late.begin(), late.end());
  std::string how;
  for (const auto& x : phases) how += x.first + " " + std::to_string(x.second) + " ";
  std::printf("turns of %g s on %d threads: %d, %s; %.4f of the limit (half), %.4f (95%%), %.4f at most (%s), peak %ld MB\n", secs, threads, (int)late.size(), how.c_str(), late[late.size() / 2],
              late[(size_t)(.95 * (double)(late.size() - 1))], late.back(), worst_at.c_str(), peak_mb());
  return 0;
}

// Two endgames in one process: only a blank on each side, then only As (and the other way round).
static int twins(App& app, const char* file, int n) {
  std::vector<Pos> all;
  if (!read_all(file, app.lex, 50, 3, n, all)) return 2;
  MoveGen gen(&app.lex, &app.leaves);
  int bad = 0, wrong = 0, solves = 0;
  for (Pos p : all) {
    EndgameSolver eg(&app.lex, 16);
    for (int k = 0; k < 4; ++k) {
      p.me.clear();
      p.opp.clear();
      p.me.add(k % 2 ? 1 : 0, k % 2 ? 2 : 1);
      p.opp.add(k % 2 ? 1 : 0);
      EndgameParams ep;
      ep.time_limit = 10;
      EndgameSolver alone(&app.lex, 16);
      const EndgameResult truth = alone.solve(p.b, p.me, p.opp, p.zeros, ep), r = eg.solve(p.b, p.me, p.opp, p.zeros, ep);
      ++solves;
      const std::string why = list_fault(p, r, gen);
      wrong += r.solved && truth.solved && r.value != truth.value;
      if (why.empty() && r.value == truth.value) continue;
      if (++bad <= 4) std::printf("BAD %s, solve %d: %s; %s %d solved %d, a solver of its own says %s %d\n", where(p).c_str(), k + 1, why.c_str(), move_str(p.b, r.best).c_str(), r.value, r.solved ? 1 : 0, move_str(p.b, truth.best).c_str(), truth.value);
    }
  }
  std::printf("twins: %d solves, %d bad, %d of them called proven with a wrong value\n", solves, bad, wrong);
  return bad > 0;
}

// Solves that the clock ends at any moment: what they call proven has to be so.
static int cut(App& app, const char* file, int every, int from, int n, int times, double argc_secs) {
  std::vector<Pos> all;
  if (!read_all(file, app.lex, every, from, n, all)) return 2;
  MoveGen gen(&app.lex, &app.leaves);
  EndgameSolver one(&app.lex, 18), eg(&app.lex, 16);
  Rng rng(77 + (u64)from);
  int bad = 0, claims[2] = {}, solves = 0, used = 0;
  const double end = steady_s() + (argc_secs > 0 ? argc_secs : 1e9);
  for (const Pos& p : all) {
    if (steady_s() > end) break;
    EndgameParams a;
    a.tt_bits = 18;
    a.max_nodes = 150000;
    TRIAL(one, 0);
    const EndgameResult truth = one.solve(p.b, p.me, p.opp, p.zeros, a);
    if (!truth.solved || truth.nodes < 100) continue;
    ++used;
    for (int k = 0; k < times; ++k) {
      EndgameParams ep;
      const int ts[] = {1, 2, 3, 4, 8};
      ep.threads = ts[rng.below(5)];
      ep.tt_bits = 16;
      ep.time_limit = truth.seconds * std::pow(10.0, -1.7 + 2.0 * rng.uniform());  // a fiftieth of what one thread needs, to twice that
      const int trial = (int)rng.below(3);
      TRIAL(eg, trial);
      const EndgameResult r = eg.solve(p.b, p.me, p.opp, p.zeros, ep);
      ++solves;
      claims[r.solved]++;
      std::string why = list_fault(p, r, gen);
      if (why.empty() && r.solved && r.value != truth.value) why = fmt("called proven: %d, but it is %d", r.value, truth.value);
      if (why.empty()) continue;
      ++bad;
      std::printf("BAD %s, threads %d trial %d limit %g s: %s\n", where(p).c_str(), ep.threads, trial, ep.time_limit, why.c_str());
    }
  }
  std::printf("cut: %d endgames, %d solves, %d called proven, %d not, %d bad\n", used, solves, claims[1], claims[0], bad);
  return bad > 0;
}

// The endgames with the longest lists of moves: how deep, and how late, on 1 to 64 threads?
static int longest(App& app, const char* file, int n, double limit) {
  std::vector<Pos> all;
  if (!read_all(file, app.lex, 1, 0, 100000, all)) return 2;
  MoveGen gen(&app.lex, &app.leaves);
  std::vector<std::pair<int, size_t>> by;
  for (size_t i = 0; i < all.size(); ++i) {
    std::vector<Move> legal;
    gen.generate_all(all[i].b, all[i].me, plain(), legal);
    by.push_back({-(int)legal.size(), i});
  }
  std::sort(by.begin(), by.end());
  by.resize(std::min(by.size(), (size_t)n));
  std::printf("longest: %d to %d moves\n", -by.back().first, -by[0].first);
  for (int threads : {1, 2, 4, 8, 64}) {
    EndgameSolver eg(&app.lex, 20);
    std::vector<double> late;
    double depth = 0;
    long nodes = 0;
    int solved = 0;
    for (int round = 0; round < 3; ++round)
      for (const auto& x : by) {
        const Pos& p = all[x.second];
        EndgameParams ep;
        ep.threads = threads;
        ep.time_limit = limit;
        const double t0 = steady_s();
        const EndgameResult r = eg.solve(p.b, p.me, p.opp, p.zeros, ep);
        const double t = steady_s() - t0;
        if (!round) continue;
        late.push_back(1000 * (t - limit));
        solved += r.solved;
        depth += r.depth;
        nodes += r.nodes;
      }
    std::sort(late.begin(), late.end());
    std::printf("longest, limit %g ms, %2d threads: %d solved, mean depth %.2f, %ld nodes; past the limit by %.2f ms (half), %.2f (95%%), %.2f at most\n", 1000 * limit, threads, solved,
                depth / (double)late.size(), nodes / (long)late.size(), late[late.size() / 2], late[(size_t)(.95 * (double)(late.size() - 1))], late.back());
    std::fflush(stdout);
  }
  return 0;
}

int main(int argc, char** argv) {
  if (argc < 4) return 2;
  App app;
  std::streambuf* const was = std::cout.rdbuf(nullptr);
  if (!app.load_lexicon(argv[2], true)) return 3;
  std::cout.rdbuf(was);
  const std::string mode = argv[1];
  const auto num = [&](int i, double or_else) { return argc > i ? std::atof(argv[i]) : or_else; };
  if (mode == "small") return small(app, (int)num(3, 10), (u64)num(4, 1));
  if (mode == "mid") return mid(app, argv[3], (int)num(4, 1), (int)num(5, 0), (int)num(6, 10), num(7, 2));
  if (mode == "time") return by_clock(app, argv[3], (int)num(4, 1), (int)num(5, 0), (int)num(6, 10));
  if (mode == "same") return same_as_before(app, argv[3], (int)num(4, 1), (int)num(5, 0), (int)num(6, 10));
  if (mode == "loop") return loop(app, argv[3], (int)num(4, 100), (int)num(5, 8), num(6, 0.05));
  if (mode == "longest") return longest(app, argv[3], (int)num(4, 20), num(5, 0.1));
  if (mode == "twins") return twins(app, argv[3], (int)num(4, 30));
  if (mode == "cut") return cut(app, argv[3], (int)num(4, 1), (int)num(5, 0), (int)num(6, 20), (int)num(7, 40), num(8, 0));
  if (mode == "turns") return turns(app, num(3, 1), (int)num(4, 1), (int)num(5, 20));
  return 2;
}
