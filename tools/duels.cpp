// SPDX-License-Identifier: GPL-3.0-or-later
//
// duels: which of several engines picks the better move, position by position?  (tools/duels.py asks them.)
//
// Development positions only, no match games: every turn of whole games between two static players.  Each engine
// is asked for its move in the same positions; then every move that any of them chose is valued here on the same deals,
// so that luck cancels and a few thousand positions say what tens of thousands of games would.
//
//   g++ -O3 -std=c++17 -pthread tools/duels.cpp -o duels
//   ./duels positions LEXICON GAMES SEED FIRST > positions.jsonl      i (100 x game + turn), bag, cgp
//   ./duels judge LEXICON MOVES.tsv SEED PLAY SECS THREADS > values.jsonl      MOVES.tsv: i <tab> CGP <tab> move|move|...
//      in: the names given; at: the place of each among the different moves m (-1: not legal); w, s, exact: their values
//
// Values (chance of winning 0 to 1, final spread) of each move:
//   bag empty       the endgame after it solved, at most SECS seconds each (exact: 1 if every one was solved to the end)
//   one tile left   the same for every tile that may be drawn
//   2 to 7 tiles    PLAY play-outs in which each side picks, once the bag is empty, among its 8 best static moves the one
//                   that does best when both then play greedily (SimParams::eg_k); w0, s0: the same by static play alone
//   8 or more       PLAY play-outs to the end of the game by static players
#define main tilefish_main
#include "../tilefish.cpp"
#undef main
#include <cstdio>

using namespace tf;

namespace {

int positions(const App& app, int games, u64 seed, int first) {
  MoveGen gen(&app.lex, &app.leaves);
  for (int k = first; k < first + games; ++k) {
    Rng rng(mix64(seed) ^ mix64(0x6475656C73ULL + (u64)k * 0x9E3779B97F4A7C15ULL));
    Game g;
    g.reset(rng);
    for (int turn = 0; !g.over && turn < 100; ++turn) {
      std::printf("{\"i\":%d,\"bag\":%d,\"cgp\":\"%s\"}\n", 100 * k + turn, g.bag.n, to_cgp(g, "", g.bag.n > 0).c_str());
      const Position P = Position::from_game(g);
      g.apply(app.lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), rng);
    }
  }
  return 0;
}

struct Value {
  double win = 0, points = 0, win0 = 0, points0 = 0;
  bool exact = true;
};

// The final spread and the chance of winning after m if both sides then play the endgame perfectly (bag of 0 or 1).
Value solved(const App& app, EndgameSolver& solver, const Position& P, const Move& m, double secs) {
  Value V;
  Board b = P.board;
  b.place(app.lex, m);
  Rack left = P.rack;
  left.sub_all(m.used());
  const int zeros = m.type == MT_PLACE && m.score != 0 ? 0 : P.zeros + 1;
  EndgameParams ep;
  ep.time_limit = secs;
  const auto add = [&](double share, int spread) {
    V.win += share * (spread > 0 ? 1.0 : spread == 0 ? 0.5 : 0.0);
    V.points += share * spread;
  };
  const auto finish = [&](double share, const Rack& mine, const Rack& theirs) {
    const EndgameResult er = solver.solve(b, theirs, mine, zeros, ep);
    V.exact = V.exact && er.solved;
    add(share, P.spread() + m.score - er.value);
  };
  if (P.bag_n == 0) {
    if (left.n == 0) add(1, P.spread() + m.score + 2 * P.unseen.face());
    else finish(1, left, P.unseen);
  } else {
    for (int L = 0; L < NLET; ++L) {  // the tile drawn
      if (!P.unseen.c[L]) continue;
      Rack mine = left, theirs = P.unseen;
      mine.add(L);
      theirs.sub(L);
      finish((double)P.unseen.c[L] / P.unseen.n, mine, theirs);
    }
  }
  V.win0 = V.win;
  V.points0 = V.points;
  return V;
}

// Means over `play` play-outs of every move on the same deals; the deals depend on the seed alone.
void played_out(const Simulator& sim, const Position& P, const std::vector<Move>& moves, u64 seed, int play, int egk, bool better,
                std::vector<Value>& out) {
  EngineConfig cfg;
  std::string err;
  EngineConfig::parse("champion", cfg, err);
  SimParams sp = cfg.sim;
  sp.threads = 1;
  sp.plies = 1000;
  sp.time_limit = 1e9;
  sp.max_iterations = play;
  sp.min_iterations = 1 << 30;  // nobody is left out
  sp.eg_k = egk;
  sp.seed = seed | 1;
  std::vector<Move> two = moves;
  if (two.size() == 1) two.push_back(two[0]);  // the simulation compares at least two
  const SimResult R = sim.run(P, two, sp);
  for (size_t k = 0; k < moves.size(); ++k)
    for (const SimCandidate& c : R.cands)
      if (c.move.same_as(moves[k])) {
        (better ? out[k].win : out[k].win0) = c.mean_win();
        (better ? out[k].points : out[k].points0) = c.mean_eq() + P.spread();
        break;
      }
}

struct Job {
  int i = 0;
  std::string cgp;
  std::vector<std::string> moves;
};

int judge(const App& app, const std::string& file, u64 seed, int play, double secs, int threads) {
  std::vector<Job> jobs;
  std::ifstream in(file);
  for (std::string line; std::getline(in, line);) {
    const size_t a = line.find('\t'), b = line.find('\t', a + 1);
    if (a == std::string::npos || b == std::string::npos) continue;
    Job j;
    j.i = std::atoi(line.substr(0, a).c_str());
    j.cgp = line.substr(a + 1, b - a - 1);
    std::istringstream names(trim(line.substr(b + 1)));
    for (std::string m; std::getline(names, m, '|');) j.moves.push_back(m);
    jobs.push_back(j);
  }
  const Simulator sim(&app.lex, &app.leaves, &app.wm);
  std::atomic<size_t> next{0};
  std::mutex print;
  std::vector<std::thread> pool;
  for (int t = 0; t < threads; ++t)
    pool.emplace_back([&]() {
      EndgameSolver solver(&app.lex, 20);
      for (size_t k = next.fetch_add(1); k < jobs.size(); k = next.fetch_add(1)) {
        const Job& j = jobs[k];
        const double t0 = now_s();
        Game g;
        std::string err, out = fmt("{\"i\":%d,", j.i);
        Rng rng(1);
        if (!from_cgp(j.cgp, app.lex, g, rng, err)) {
          std::fprintf(stderr, "duels: position %d: %s\n", j.i, err.c_str());
          continue;
        }
        const Position P = Position::from_game(g);
        out += fmt("\"bag\":%d,\"in\":[", P.bag_n);
        for (size_t q = 0; q < j.moves.size(); ++q) out += (q ? ",\"" : "\"") + j.moves[q] + "\"";
        out += "],\"m\":[";
        std::vector<Move> moves;
        std::vector<int> at;  // each name's place among the different moves; -1: not a legal move
        for (const std::string& name : j.moves) {
          Move m;
          err.clear();
          const bool legal = parse_move(P.board, name, m, err) && P.rack.contains(m.used()) && validate_move(app.lex, P.board, m, err) &&
                             !(m.type == MT_EXCHANGE && P.bag_n < RACK_SIZE);
          if (legal && m.type == MT_PLACE) m.score = (i16)score_move(P.board, m);
          int found = -1;
          for (size_t q = 0; legal && q < moves.size(); ++q)
            if (moves[q].same_as(m)) found = (int)q;
          if (legal && found < 0) {
            found = (int)moves.size();
            moves.push_back(m);
          }
          at.push_back(found);
        }
        std::vector<Value> V(moves.size());
        const u64 s = mix64(mix64(seed) ^ (u64)j.i * 0x9E3779B97F4A7C15ULL);
        bool solvable = P.bag_n <= 1;
        for (const Move& m : moves) solvable = solvable && (P.bag_n == 0 || m.type == MT_PLACE);  // a pass keeps the last tile in the bag
        if (moves.size() > 1 && solvable)
          for (size_t q = 0; q < moves.size(); ++q) V[q] = solved(app, solver, P, moves[q], secs);
        else if (moves.size() > 1) {
          played_out(sim, P, moves, s, play, 0, false, V);
          if (P.bag_n <= 7) played_out(sim, P, moves, s, play, 8, true, V);
          else
            for (Value& v : V) {
              v.win = v.win0;
              v.points = v.points0;
            }
        }
        std::string w, p, w0, p0, exact, where;
        for (size_t q = 0; q < moves.size(); ++q) {
          const char* c = q ? "," : "";
          out += fmt("%s\"%s\"", c, move_str(P.board, moves[q]).c_str());
          w += fmt("%s%.5f", c, V[q].win);
          p += fmt("%s%.2f", c, V[q].points);
          w0 += fmt("%s%.5f", c, V[q].win0);
          p0 += fmt("%s%.2f", c, V[q].points0);
          exact += fmt("%s%d", c, solvable && V[q].exact ? 1 : 0);
        }
        for (size_t q = 0; q < at.size(); ++q) where += fmt("%s%d", q ? "," : "", at[q]);
        out += "],\"at\":[" + where + "]";
        if (moves.size() > 1) out += ",\"w\":[" + w + "],\"s\":[" + p + "],\"w0\":[" + w0 + "],\"s0\":[" + p0 + "],\"exact\":[" + exact + "]";
        out += fmt(",\"secs\":%.2f}", now_s() - t0);
        const std::lock_guard<std::mutex> hold(print);
        std::printf("%s\n", out.c_str());
        std::fflush(stdout);
      }
    });
  for (auto& t : pool) t.join();
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  const std::string mode = argc > 1 ? argv[1] : "";
  if (!((mode == "positions" && argc == 6) || (mode == "judge" && argc == 8))) {
    std::fprintf(stderr, "usage: duels positions LEXICON GAMES SEED FIRST\n       duels judge LEXICON MOVES.tsv SEED PLAY SECS THREADS\n");
    return 2;
  }
  App app;
  std::cout.setstate(std::ios::failbit);  // the engine's own messages stay out of the output
  if (!app.load_lexicon(argv[2], true)) return 1;
  if (mode == "positions") return positions(app, std::atoi(argv[3]), std::strtoull(argv[4], nullptr, 10), std::atoi(argv[5]));
  return judge(app, argv[3], std::strtoull(argv[4], nullptr, 10), std::atoi(argv[5]), std::atof(argv[6]), std::atoi(argv[7]));
}
