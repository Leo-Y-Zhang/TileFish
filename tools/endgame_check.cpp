// SPDX-License-Identifier: GPL-3.0-or-later
//
// endgame_check: does the endgame solver say what a plain full search says?
//
// Small endgames from self-play, many with both blanks, with racks that cannot be played or after
// scoreless turns, are each solved six times: on 1 to 64 threads, with small and large tables, and
// with the root's moves in other orders (set_trial).  A plain alpha-beta search over all legal
// moves, which shares nothing with the solver but the move generator, gives the true value.
// Checked: the value, the best move, that the list of the root's moves holds every legal move and
// nothing else, and that no move is worth more than the list says.  Three more solves are cut off by the clock at
// some moment: what one of them calls proven has to be true all the same.
//
//   g++ -O2 -std=c++17 -pthread tools/endgame_check.cpp -o endgame_check
//   ./endgame_check LEXICON SECONDS SEED
//
// Every fault is one line that begins with BAD, and the program ends with 1.  It runs at each change
// of the code (selftest.yml) and longer every night, there also under the thread checker (nightly.yml).
#define main tilefish_main
#include "../tilefish.cpp"
#undef main
#include <map>
#include <memory>
#include <set>
using namespace tf;

namespace {

std::string key_of(const Move& m) {  // what is laid where: a single tile has one key in both directions
  if (m.type != MT_PLACE) return "pass";
  std::string s;
  for (int i = 0; i < m.len; ++i)
    if (m.tiles[i]) s += fmt("%d:%d ", (int)m.square(i), (int)m.tiles[i]);
  return s;
}

EvalCtx all_moves() {
  EvalCtx c;
  c.allow_exchange = c.use_leaves = false;
  c.add_pass = true;
  return c;
}

// The plain search.  It gives up after `cap` positions.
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
    gen.generate_all(b, me, all_moves(), mv);
    const auto first = [&](const Move& m) { return m.type != MT_PLACE ? -1 : m.score + (m.ntiles == me.n ? 1000 : 0); };
    std::stable_sort(mv.begin(), mv.end(), [&](const Move& x, const Move& y) { return first(x) > first(y); });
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

struct Endgame {
  Board b;
  Rack me, opp;
  int zeros = 0, game = 0;
  std::string str() const { return me.str() + "/" + opp.str() + fmt(" after %d scoreless turns, game %d", zeros, game); }
};

// The end of a self-played game with 3 to 8 tiles left, a third of them with racks that are hard to
// play and a third with both blanks.  False: the game was over before.
bool make(const App& app, MoveGen& gen, Rng& rng, u64 seed, Endgame& e) {
  Rng deal(seed * 1000003 + (u64)e.game);
  Game g;
  g.reset(deal);
  const int upto = 3 + (int)rng.below(6);
  while (!g.over && (g.bag.n > 0 || g.rack[0].n + g.rack[1].n > upto)) {
    const Position P = Position::from_game(g);
    g.apply(app.lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), deal);
  }
  if (g.over) return false;
  const Position P = Position::from_game(g);
  e.b = P.board;
  e.me = P.rack;
  e.opp = P.unseen;
  const int zeros[] = {0, 0, 0, 1, 2, 3, 4, 5};
  e.zeros = zeros[rng.below(8)];
  if (rng.below(3) == 0)
    for (Rack* r : {&e.me, &e.opp})
      if (rng.below(2)) {
        const int k = std::min(r->n, 2);
        r->clear();
        for (int i = 0; i < k; ++i) r->add("QVCJ"[rng.below(4)] - 'A' + 1);
      }
  if (rng.below(3) == 0)
    for (int n = e.me.c[BLANK] + e.opp.c[BLANK]; n < 2; ++n) {
      Rack& r = rng.below(2) ? e.me : e.opp;
      for (int L = 1; L < NLET; ++L)
        if (r.c[L]) {
          r.sub(L);
          r.add(BLANK);
          break;
        }
    }
  return true;
}

std::string fault(const Endgame& e, const EndgameResult& r, int truth, Plain& plain, MoveGen& gen, bool cut, bool bounds) {
  std::vector<Move> legal;
  gen.generate_all(e.b, e.me, all_moves(), legal);
  std::set<std::string> want, got;
  for (const Move& m : legal) want.insert(key_of(m));
  for (const auto& x : r.root) got.insert(key_of(x.first));
  if (want != got) return fmt("the list has %d moves, %d are legal", (int)got.size(), (int)want.size());
  if (!want.count(key_of(r.best))) return "the best move is not legal";
  if (r.pv.empty() || !r.pv[0].same_as(r.best)) return "the line begins with another move";
  if (!r.solved) return cut ? "" : "not solved in a minute";
  if (r.value != truth) return fmt("value %d is not %d", r.value, truth);
  if (!r.root[0].first.same_as(r.best) || r.root[0].second != r.value) return "another move is first in the list";
  plain.nodes = 0;
  plain.cap = 30000;
  const int worth = plain.after(e.b, e.me, e.opp, r.best, 0, e.zeros, -100000, 100000);
  if (!plain.over() && worth != r.value) return fmt("the best move is worth %d, not %d", worth, r.value);
  if (!bounds) return "";
  plain.nodes = 0;
  plain.cap = 60000;
  for (const auto& x : r.root) {
    const int v = plain.after(e.b, e.me, e.opp, x.first, 0, e.zeros, x.second, x.second + 1);
    if (plain.over()) break;
    if (v > x.second) return fmt("%s is worth more than the %d of the list", move_str(e.b, x.first).c_str(), x.second);
  }
  return "";
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 4) {
    std::fprintf(stderr, "usage: endgame_check LEXICON SECONDS SEED\n");
    return 2;
  }
  App app;
  if (!app.load_lexicon(argv[1], true)) return 2;
  const double seconds = std::atof(argv[2]), start = now_s();
  const u64 seed = std::strtoull(argv[3], nullptr, 10);
  MoveGen gen(&app.lex, &app.leaves);
  Plain plain(app.lex);
  Rng rng(seed);
  std::map<int, std::unique_ptr<EndgameSolver>> solver;  // by the size of its table: 4 entries, 128, 262,144
  for (int bits : {2, 7, 18}) solver[bits].reset(new EndgameSolver(&app.lex, bits));
  int done = 0, too_long = 0, solves = 0, shared = 0, early = 0, bad = 0;
  Endgame e;
  for (; now_s() - start < seconds || done == 0; ++e.game) {
    if (!make(app, gen, rng, seed, e)) continue;
    plain.nodes = 0;
    plain.cap = 30000;
    const int truth = plain.go(e.b, e.me, e.opp, 0, e.zeros, -100000, 100000);
    if (plain.over()) {
      ++too_long;
      continue;
    }
    ++done;
    double usual = 0;  // seconds of the last solve that was not cut off
    for (int k = 0; k < 9; ++k) {
      const bool cut = k >= 6;
      const int some[] = {1, 2, 3, 4, 8, 16, 64}, sizes[] = {2, 7, 18};
      const int threads = some[rng.below(7)], trial = (int)rng.below(3), bits = sizes[rng.below(3)];
      EndgameSolver& eg = *solver[bits];
      eg.set_trial(trial);
      EndgameParams ep;
      ep.threads = threads;
      ep.tt_bits = bits;
      ep.time_limit = cut ? usual * (double)rng.below(100) / 100 : 60;
      const EndgameResult r = eg.solve(e.b, e.me, e.opp, e.zeros, ep);
      if (!cut) usual = r.seconds;
      ++solves;
      shared += r.threads > 1;
      early += !r.solved;
      const std::string why = fault(e, r, truth, plain, gen, cut, k == 0 || (cut && r.solved));
      if (why.empty()) continue;
      ++bad;
      std::printf("BAD %s, %d threads, order %d, table of 2^%d%s: %s\n", e.str().c_str(), threads, trial, bits, cut ? ", cut off" : "", why.c_str());
      std::fflush(stdout);
    }
  }
  std::printf("%d endgames (%d more were too long for the plain search), %d solves, %d of them by several threads, %d ended by the clock, seed %s: %d wrong\n", done, too_long, solves,
              shared, early, argv[3], bad);
  return bad || !shared || !early ? 1 : 0;
}
