// SPDX-License-Identifier: GPL-3.0-or-later
//
// endstudy: what do short searches give away in the last moves of a game?
//
// Development positions only, no match games: static players play until the bag holds exactly BAG tiles (0 or 1).
// Each setting named in `tries` chooses a move; every move that any of them chose is then valued exactly, by solving
// the endgame that follows it to the end (with one tile in the bag, once for every tile that may be drawn).
//
//   g++ -O3 -std=c++17 -pthread tools/endstudy.cpp -o endstudy
//   ./endstudy LEXICON BAG NPOS SEED first F secs S threads T "PLAYER;PLAYER;..." > study.jsonl
//
// secs S: the longest an exact solution may take, a draw.  One JSON object a line:
//   i, bag, spread, n    the position's number, tiles in the bag, spread for the side to move, tiles unseen
//   q                    {PLAYER: [the move's index in m, seconds it took]}
//   m, win, points       the moves chosen, the chance of winning and the final spread after each with best play
//   exact                1 if every endgame behind that value was solved
//   secs                 how long the valuing took
#define main tilefish_main
#include "../tilefish.cpp"
#undef main
#include <cstdio>

using namespace tf;

namespace {

Position make_position(const App& app, MoveGen& gen, u64 seed, int bag, int i) {
  for (Rng rng(mix64(seed) ^ mix64(0x656E64ULL + (u64)i * 0x9E3779B97F4A7C15ULL));;) {
    Game g;
    g.reset(rng);
    while (!g.over && g.bag.n > bag) {
      const Position Q = Position::from_game(g);
      g.apply(app.lex, gen.generate_best(Q.board, Q.rack, Simulator::ctx_for(Q)), rng);
    }
    if (g.over || g.bag.n != bag) continue;
    Position P = Position::from_game(g);
    P.has_opp_last = false;  // no inference: the opponent's rack is a uniform draw
    return P;
  }
}

struct Value {
  double win = 0, points = 0;
  bool exact = true;
};

// The final spread and the chance of winning after move m if both sides then play the endgame perfectly.
Value value_of(const App& app, EndgameSolver& solver, const Position& P, const Move& m, double secs) {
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
    return V;
  }
  for (int L = 0; L < NLET; ++L) {  // the tile drawn
    if (!P.unseen.c[L]) continue;
    Rack mine = left, theirs = P.unseen;
    mine.add(L);
    theirs.sub(L);
    finish((double)P.unseen.c[L] / P.unseen.n, mine, theirs);
  }
  return V;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 12) {
    std::fprintf(stderr, "usage: endstudy LEXICON BAG NPOS SEED first F secs S threads T \"PLAYER;PLAYER;...\"\n");
    return 2;
  }
  const int bag = std::atoi(argv[2]), npos = std::atoi(argv[3]), first = std::atoi(argv[6]), threads = std::atoi(argv[10]);
  const u64 seed = std::strtoull(argv[4], nullptr, 10);
  const double secs = std::atof(argv[8]);
  std::vector<std::string> tries;
  std::istringstream in(argv[11]);
  for (std::string t; std::getline(in, t, ';');) tries.push_back(t);
  App app;
  std::string err;
  std::cout.setstate(std::ios::failbit);  // the engine's own messages stay out of the study
  if (bag < 0 || bag > 1 || !app.load_lexicon(argv[1], true)) return 1;
  for (const std::string& t : tries) {
    EngineConfig c;
    if (!EngineConfig::parse(t, c, err)) {
      std::fprintf(stderr, "endstudy: %s: %s\n", t.c_str(), err.c_str());
      return 2;
    }
  }
  std::atomic<int> next{first};
  std::mutex print;
  std::vector<std::thread> pool;
  for (int t = 0; t < threads; ++t)
    pool.emplace_back([&]() {
      MoveGen gen(&app.lex, &app.leaves);
      Engine engine(&app.lex, &app.leaves, &app.wm);
      EndgameSolver solver(&app.lex, 20);
      {  // its tables made before any clock runs, as in a game after its first endgame
        const Position P = make_position(app, gen, seed ^ 0x77, 0, t);
        EngineConfig c;
        std::string e;
        EngineConfig::parse("champion:time=0.2", c, e);
        engine.choose(P, c);
      }
      for (int i = next.fetch_add(1); i < first + npos; i = next.fetch_add(1)) {
        const Position P = make_position(app, gen, seed, bag, i);
        std::vector<Move> moves;
        std::string out = fmt("{\"i\":%d,\"bag\":%d,\"spread\":%d,\"n\":%d,\"q\":{", i, P.bag_n, P.spread(), P.unseen.n);
        for (size_t q = 0; q < tries.size(); ++q) {
          EngineConfig c;
          std::string e;
          EngineConfig::parse(tries[q], c, e);
          c.sim.seed = mix64(seed * 1000003 + (u64)i * 64 + q) | 1;
          const double t0 = now_s();
          const Move best = engine.choose(P, c).move;
          const double took = now_s() - t0;
          size_t at = 0;
          while (at < moves.size() && !moves[at].same_as(best)) ++at;
          if (at == moves.size()) moves.push_back(best);
          out += fmt("%s\"%s\":[%d,%.3f]", q ? "," : "", tries[q].c_str(), (int)at, took);
        }
        const double t0 = now_s();
        std::string names, wins, points, exact;
        for (size_t k = 0; k < moves.size(); ++k) {
          Value v;
          const bool solvable = bag == 0 || moves[k].type == MT_PLACE;  // a pass keeps the last tile in the bag
          if (solvable) v = value_of(app, solver, P, moves[k], secs);
          const char* comma = k ? "," : "";
          names += fmt("%s\"%s\"", comma, move_str(P.board, moves[k]).c_str());
          wins += solvable ? fmt("%s%.5f", comma, v.win) : fmt("%snull", comma);
          points += solvable ? fmt("%s%.3f", comma, v.points) : fmt("%snull", comma);
          exact += fmt("%s%d", comma, solvable && v.exact ? 1 : 0);
        }
        out += "},\"m\":[" + names + "],\"win\":[" + wins + "],\"points\":[" + points + "],\"exact\":[" + exact + "]" +
               fmt(",\"secs\":%.2f}", now_s() - t0);
        const std::lock_guard<std::mutex> hold(print);
        std::printf("%s\n", out.c_str());
        std::fflush(stdout);
      }
    });
  for (auto& t : pool) t.join();
  return 0;
}
