// Lab: a second look at the search with 2 to 7 tiles in the bag, on ordinary and on awkward positions.
//
//   ./rev88 LEXICON time SPEC THREADS SEED EACH [KINDS] [BAGS]    how long the answers take, and whether they hold
//   ./rev88 LEXICON memory SPEC THREADS SEED EACH [KINDS] [BAGS]    what the process holds after each answer
//   ./rev88 LEXICON list SPEC THREADS SEED EACH [KINDS] [BAGS]    the positions
//   ./rev88 LEXICON stop SPEC THREADS SEED EACH [KINDS] [BAGS]    how long after a stop the answer comes
//
// Prints every answer that breaks a rule or is late, and one line of numbers for each kind of position.
#define main tilefish_main
#include ENGINE
#undef main
#include <chrono>
#include <cstdio>
#include <functional>
using namespace tf;

struct Case {
  Position P;
  std::string kind;
};

static std::string cgp_of(const Position& P) {
  std::string s;
  for (int r = 0; r < N; ++r) {
    int gap = 0;
    if (r) s += '/';
    for (int c = 0; c < N; ++c) {
      const u8 t = P.board.sq[r * N + c];
      if (!t) {
        ++gap;
        continue;
      }
      if (gap) s += std::to_string(gap);
      gap = 0;
      s += (char)((t & BLANK_BIT ? 'a' : 'A') + (t & 31) - 1);
    }
    if (gap) s += std::to_string(gap);
  }
  return s + " " + P.rack.str() + "/ " + std::to_string(P.my_score) + "/" + std::to_string(P.opp_score) + " " + std::to_string(P.zeros);
}

static bool make(const App& app, MoveGen& gen, const std::string& kind, int want, u64 seed, Position& out) {
  Rng rng(mix64(seed * 1000003 + (u64)want * 31 + std::hash<std::string>()(kind)));
  if (kind == "junk" || kind == "kinds") {  // tiles thrown on the board, which no game can reach
    std::vector<u8> t;
    for (int L = 0; L < NLET; ++L)
      for (int j = 0; j < TILE_COUNT[L]; ++j) t.push_back((u8)L);
    for (int i = (int)t.size() - 1; i > 0; --i) std::swap(t[i], t[rng.below((u32)i + 1)]);
    if (kind == "kinds") {  // as many different letters as there can be among those not on the board
      std::vector<u8> one, more;
      std::set<int> had;
      for (u8 L : t) (had.insert(L).second ? one : more).push_back(L);
      one.insert(one.end(), more.begin(), more.end());
      t = one;
    }
    Position P;
    const int mine = kind == "kinds" ? 7 : 1 + (int)rng.below(7);
    size_t at = 0;
    for (int i = 0; i < mine; ++i) P.rack.add(t[at++]);
    at += (size_t)(7 + want);
    std::vector<int> sq;
    if (rng.below(2)) {  // anywhere
      for (int s = 0; s < NSQ; ++s) sq.push_back(s);
      for (int i = NSQ - 1; i > 0; --i) std::swap(sq[i], sq[rng.below((u32)i + 1)]);
    } else {  // full rows
      for (int r = 0; r < N; r += 2)
        for (int c = 0; c < N; ++c) sq.push_back(r * N + c);
    }
    for (size_t k = 0; at < t.size() && k < sq.size(); ++at, ++k)
      P.board.sq[sq[k]] = (u8)(t[at] == 0 ? (1 + (int)rng.below(26)) | BLANK_BIT : t[at]);
    P.board.recompute_all(app.lex);
    P.derive();
    const int e = (int)rng.below(4);
    P.my_score = e == 0 ? 9999 : e == 1 ? -9999 : 300 + (int)rng.below(60);
    P.opp_score = e == 0 ? -9999 : e == 1 ? 9999 : 300 + (int)rng.below(60);
    P.zeros = e == 2 ? 5 : e == 3 ? 4 : (int)rng.below(100);
    out = P;
    return P.bag_n == want;
  }
  Game g;
  g.reset(rng);
  if (kind != "game" && kind != "five") {  // both blanks stay out of the game: nobody has seen them at the end
    for (Rack* r : {&g.rack[0], &g.rack[1]}) {
      const int k = r->c[0];
      r->sub(0, k);
      g.bag.sub(0, g.bag.c[0]);
      fill_rack(*r, g.bag, rng);
    }
    g.bag.sub(0, g.bag.c[0]);
  }
  while (!g.over) {
    Position P = Position::from_game(g);
    if (P.bag_n < want) return false;
    if (P.bag_n == want) {
      if (kind == "blanks_me" || kind == "blank_each")
        for (int k = 0; k < (kind == "blanks_me" ? 2 : 1); ++k) {
          int L;
          do L = 1 + (int)rng.below(26);
          while (!P.rack.c[L]);
          P.rack.sub(L);
          P.rack.add(0);
        }
      if (kind == "five") P.zeros = 5;
      P.derive();
      P.has_opp_last = false;
      const int lead = (int)rng.below(41) - 20;
      P.my_score = 380 + lead;
      P.opp_score = 380;
      out = P;
      return P.bag_n == want;
    }
    g.apply(app.lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), rng);
  }
  return false;
}

// What the process holds, in MB.
static long resident() {
  std::ifstream f("/proc/self/status");
  for (std::string w; f >> w;)
    if (w == "VmRSS:") {
      long kb = 0;
      f >> kb;
      return kb / 1024;
    }
  return 0;
}

int main(int argc, char** argv) {
  if (argc < 7) return 2;
  App app;
  std::streambuf* const buf = std::cout.rdbuf(nullptr);
  if (!app.load_lexicon(argv[1], true)) return 1;
  std::cout.rdbuf(buf);
  const bool stops = std::string(argv[2]) == "stop";
  EngineConfig cfg;
  std::string err;
  if (!EngineConfig::parse(argv[3], cfg, err)) {
    std::printf("%s\n", err.c_str());
    return 2;
  }
  cfg.threads = cfg.sim.threads = std::atoi(argv[4]);
  cfg.margins = true;
  const u64 seed = std::strtoull(argv[5], nullptr, 10);
  const int each = std::atoi(argv[6]);
  const std::string kinds = argc > 7 ? argv[7] : "game,five,blanks_opp,blanks_me,blank_each,junk,kinds", bags = argc > 8 ? argv[8] : "2,3,4,5,6,7";
  const double limit = cfg.sim.time_limit;
  Engine engine(&app.lex, &app.leaves, &app.wm);
  MoveGen gen(&app.lex, &app.leaves);
  Rng rng(seed);
  int broken = 0;
  std::atomic<long> peak{0};
  std::atomic<int> turn{0};
  if (std::string(argv[2]) == "memory")
    std::thread([&]() {  // looks fifty times a second, and ends it all before the machine is full
      for (;; std::this_thread::sleep_for(std::chrono::milliseconds(20))) {
        const long now = resident();
        if (now > peak) peak = now;
        if (now > 12000) {
          std::printf("  STOPPED: more than 12 GB at turn %d\n", turn.load());
          std::fflush(stdout);
          std::_Exit(3);
        }
      }
    }).detach();
  std::istringstream ks(kinds);
  for (std::string kind; std::getline(ks, kind, ',');) {
    std::istringstream bs(bags);
    for (std::string b; std::getline(bs, b, ',');) {
      const int want = std::atoi(b.c_str());
      std::vector<double> took;
      std::map<std::string, int> how;
      int have = 0, late = 0, none = 0;
      for (u64 k = 0; have < each && k < (u64)each * 40; ++k) {
        Position P;
        if (!make(app, gen, kind, want, seed + k, P)) continue;
        ++have;
        if (std::string(argv[2]) == "list") {
          std::printf("%s %d %s\n", kind.c_str(), want, cgp_of(P).c_str());
          continue;
        }
        std::vector<Move> legal;
        gen.generate_all(P.board, P.rack, Simulator::ctx_for(P), legal);
        std::thread stopper;
        double at = 0;
        const double t = steady_s();
        if (stops) {
          at = rng.uniform() * std::min(limit, 1.6);
          stopper = std::thread([at]() {
            std::this_thread::sleep_for(std::chrono::microseconds((long)(at * 1e6)));
            g_stopped = steady_s();
          });
        }
        const Decision D = engine.choose(P, cfg);
        const double end = steady_s();
        if (std::string(argv[2]) == "memory") {
          ++turn;
          if (have == 1 || have % 5 == 0) std::printf("  %s bag %d, turn %d: %ld MB now, %ld MB at most so far, %.2f s\n", kind.c_str(), want, have, resident(), peak.load(), end - t);
          std::fflush(stdout);
          continue;
        }
        if (stops) {
          stopper.join();
          took.push_back(end - std::min(end, g_stopped.load()));
          g_stopped = 0;
        } else {
          took.push_back(end - t);
        }
        std::string wrong;
        if (std::none_of(legal.begin(), legal.end(), [&](const Move& m) { return m.same_as(D.move); })) wrong += " ILLEGAL " + move_str(P.board, D.move);
        if (D.rows.empty() || !D.rows[0].move.same_as(D.move)) wrong += " first row is another move";
        for (const DecisionRow& r : D.rows) {
          if (std::isfinite(r.win) && (r.win < 0 || r.win > 1)) wrong += fmt(" win %g", r.win);
          if (!std::isfinite(r.win) && r.iterations != 0 && D.method.find("static") == std::string::npos) wrong += fmt(" win %g of %d", r.win, r.iterations);
          if (std::isfinite(r.win) && r.iterations == 0) wrong += " a number for a move not tried";
          if (std::isfinite(r.value) && std::fabs(r.value) > 2000) wrong += fmt(" value %g", r.value);
          if (std::none_of(legal.begin(), legal.end(), [&](const Move& m) { return m.same_as(r.move); })) wrong += " ILLEGAL ROW " + move_str(P.board, r.move);
        }
        if (D.exact) wrong += " exact";
        if (!D.rows.empty() && !std::isfinite(D.rows[0].win)) ++none;
        std::string word = D.method;
        if (D.info.find("\"wide\"") != std::string::npos) word += "+wide";
        ++how[word];
        const double over = took.back() - (stops ? 0 : limit);
        const bool slow = stops ? over > 0.15 : over > 0.2 * limit + 0.02;
        late += slow;
        if (slow) wrong += stops ? fmt(" ANSWER %.3f s after the stop at %.3f", over, at) : fmt(" TOOK %.3f of %.3f s", took.back(), limit);
        if (!wrong.empty() && broken++ < 60)
          std::printf("! %s bag %d (%d legal, %s):%s\n    %s\n", kind.c_str(), want, (int)legal.size(), word.c_str(), wrong.substr(0, 300).c_str(), cgp_of(P).c_str());
        std::fflush(stdout);
      }
      if (took.empty()) continue;
      std::sort(took.begin(), took.end());
      std::string said;
      for (const auto& h : how) said += fmt(" %s:%d", h.first.c_str(), h.second);
      std::printf("%-10s bag %d: %3d answers, median %.3f, 95%% %.3f, most %.3f s; %d late, %d without a number;%s\n", kind.c_str(), want, have,
                  took[took.size() / 2], took[(size_t)(0.95 * (double)(took.size() - 1))], took.back(), late, none, said.c_str());
      std::fflush(stdout);
    }
  }
  if (std::string(argv[2]) != "list") std::printf("%d answers broke a rule\n", broken);
  return 0;
}
