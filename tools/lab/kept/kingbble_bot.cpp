// SPDX-License-Identifier: GPL-3.0-or-later
// (Built against Kingbble, which is GPL-3.0.  Tilefish itself contains no Kingbble code.)
//
// kingbble_bot: Kingbble's player behind the line protocol of Tilefish's tools/referee.py, so
// the two can play each other under a neutral referee.  Build it with tools/build_kingbble_bot.sh.
//
// The player is Kingbble's own "sim+peg+eg", the one its author plays against Macondo and
// Quackle, with the settings of those matches (scripts/combo_chain.sh): a simulation, its
// pre-endgame solver with one tile in the bag, its endgame solver with none.  Its parts take
// the limits they are given but each has a clock of its own, and all of them run a little past
// it; here they share one, the move's: every part gets what is left of the time, less what
// parts like it have lately run over.
//
// Protocol (one command per line on stdin, answers on stdout):
//   position cgp <CGP>     set the position (rack of the player to move first)
//   go movetime <ms>       answer "bestmove <move>"  (8D WO.D, D8 WORD, exch ABC, pass),
//                          after an "info <JSON>" line: which part chose the move and its work
//   isready                answer "readyok"
//   quit
// The time runs from the "position" line to the answer.
//
// Arguments: WORDS.txt LEAVES.klv2 THREADS [BOT [NAME=VALUE...]]
// BOT, as Kingbble names its bots: sim+peg+eg (the default), sim+eg, riskwin+peg+eg (between 7
// and 25 tiles in the bag the most wins, not points), equity (no search) ...
// Settings, with the defaults of the author's matches:
//   cands=10 plies=2       candidates simulated, and moves played after each
//   late=30 keep=5         candidates with 14 tiles unseen or fewer, and extra ones that leave
//                          tiles in the bag
//   min=32 batch=16        rounds before the clock and the pruning count, rounds between looks
//   halving=0              1: spend the time by halving the field, not by pruning
//   pegbag=1 pegcands=10   most tiles in the bag for the pre-endgame solver, its candidates
//   pegshare=70            % of the time it gets; the simulation has the rest if it finishes no play
#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <map>
#include <memory>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include "kingbble/anagram_index.hpp"
#include "kingbble/endgame.hpp"
#include "kingbble/equity.hpp"
#include "kingbble/equity_bot.hpp"
#include "kingbble/gaddag.hpp"
#include "kingbble/game.hpp"
#include "kingbble/leaves.hpp"
#include "kingbble/preendgame.hpp"
#include "kingbble/risk_bot.hpp"
#include "kingbble/sim_bot.hpp"

using namespace kingbble;

namespace {

double Now() {
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct Settings {
  std::string bot = "sim+peg+eg";
  std::map<std::string, int> v = {{"cands", 10}, {"plies", 2},   {"late", 30},   {"keep", 5},      {"min", 32},     {"batch", 16},
                                  {"halving", 0}, {"pegbag", 1}, {"pegcands", 10}, {"pegshare", 70}};
  bool Has(const std::string& part) const { return ("+" + bot + "+").find("+" + part + "+") != std::string::npos; }
};

// A CGP as a game with the player to move in seat 0.  While the bag has tiles the opponent's
// rack is unknown: any seven unseen tiles stand in for it, and no part of Kingbble looks at
// them (its simulation deals racks of its own, its pre-endgame solver tries every one).
Game ParseCgp(const std::string& cgp, std::uint64_t seed) {
  std::istringstream in(cgp);
  std::string rows, racks, scores;
  int zeros = 0;
  in >> rows >> racks >> scores >> zeros;
  Board board;
  int r = 0, c = 0;
  for (std::size_t i = 0; i < rows.size(); ++i) {
    const char ch = rows[i];
    if (ch == '/') {
      ++r, c = 0;
    } else if (std::isdigit(static_cast<unsigned char>(ch))) {
      int run = ch - '0';
      while (i + 1 < rows.size() && std::isdigit(static_cast<unsigned char>(rows[i + 1]))) run = 10 * run + rows[++i] - '0';
      c += run;
    } else {
      const bool blank = std::islower(static_cast<unsigned char>(ch));
      board.Place(r, c++, *TileFromChar(static_cast<char>(std::toupper(static_cast<unsigned char>(ch)))), blank);
    }
  }
  const Rack own = *Rack::FromString(racks.substr(0, racks.find('/')));
  const Rack unseen = UnseenTiles(board, own);
  std::vector<Tile> pool;
  for (int t = 0; t < kNumTileTypes; ++t) pool.insert(pool.end(), unseen.Count(Tile(t)), Tile(t));
  std::mt19937_64 rng(seed);
  std::shuffle(pool.begin(), pool.end(), rng);
  Rack other, bag;
  for (std::size_t i = 0; i < pool.size(); ++i) (i < kRackSize ? other : bag).Add(pool[i]);
  const std::size_t slash = scores.find('/');
  return Game::FromPosition(board, {own, other}, {std::stoi(scores.substr(0, slash)), std::stoi(scores.substr(slash + 1))}, 0, bag,
                            zeros, seed);
}

std::string Notation(const Move& m) {
  if (m.kind == Move::Kind::kPass) return "pass";
  if (m.kind == Move::Kind::kExchange) return "exch " + m.tiles;
  const std::string row = std::to_string(m.row + 1), col(1, static_cast<char>('A' + m.col));
  return (m.dir == Direction::kHorizontal ? row + col : col + row) + " " + m.tiles;
}

class Player {
 public:
  Player(const Gaddag& gaddag, const Leaves& leaves, const AnagramIndex& index, const Settings& s, int threads)
      : gaddag_(gaddag), leaves_(leaves), index_(index), s_(s), threads_(threads), still_(gaddag, leaves), peg_(gaddag, leaves), endgame_(gaddag) {
    still_.set_late_bag(kLateBag);
    still_.set_anagram_index(&index);
    endgame_.set_threads(threads);
  }

  // The move for the player to move by `until`; `info` says how it was found, as JSON.
  Move Choose(const Game& game, double until, std::string& info) {
    const double start = Now();
    std::ostringstream note;
    const int bag = game.bag_size();
    const Rack& rack = game.rack(game.to_move());
    const int unseen = UnseenTiles(game.board(), rack).Size();
    const int blanks = std::min(2, rack.Count(kBlank));
    Move move;
    std::string by;
    if (bag == 0 && s_.Has("eg")) {
      const EndgameResult r = Timed(kEndgame + blanks, until, 1, [&](double limit) { return endgame_.Solve(game, 25, limit); });
      by = "endgame", move = r.move;
      note << ",\"depth\":" << r.depth << ",\"exact\":" << (r.exact ? "true" : "false") << ",\"nodes\":" << r.nodes << ",\"value\":" << r.value;
    }
    if (by.empty() && bag >= 1 && bag <= s_.v.at("pegbag") && s_.Has("peg") && rack.Size() == kRackSize) {
      PreEndgameParams p;
      p.candidates = s_.v.at("pegcands");
      p.threads = threads_;
      const PreEndgameResult r = Timed(kPeg + blanks, until, s_.v.at("pegshare") / 100.0, [&](double limit) {
        p.time_limit_s = limit;
        return peg_.Solve(game, p);
      });
      int finished = 0;
      for (const PreEndgamePlay& play : r.plays) finished += !play.skipped && !play.cut;
      note << ",\"peg\":{\"complete\":" << (r.complete ? "true" : "false") << ",\"finished\":" << finished << ",\"endgames\":" << r.endgames
           << ",\"ms\":" << 1000 * (Now() - start) << "}";
      if (finished) by = "peg", move = r.plays[0].move;
    }
    if (by.empty() && !s_.Has("equity")) {
      const int kind = (unseen <= kEndUnseen ? kLateSim : kSim) + blanks;
      if (until - Now() - over_[kind] > 0.002) {
        const std::vector<SimResult> rs = Timed(kind, until, 1, [&](double limit) { return Simulate(game, limit); });
        const SimResult& best = rs.front();
        by = "sim", move = best.move;
        note << ",\"rounds\":" << best.iterations << ",\"field\":" << rs.size()
             << ",\"left\":" << std::count_if(rs.begin(), rs.end(), [](const SimResult& x) { return !x.pruned; }) << ",\"mean\":" << best.mean;
      }
    }
    if (by.empty()) {
      by = "static", move = still_.Choose(game);
      if (!s_.Has("equity")) note << ",\"fallback\":\"static\"";
    }
    std::ostringstream out;
    out << "{\"by\":\"" << by << "\",\"bag\":" << bag << ",\"ms\":" << 1000 * (Now() - start) << ",\"over_ms\":" << 1000 * last_over_ << note.str() << "}";
    info = out.str();
    return move;
  }

 private:
  static constexpr int kEndUnseen = 14, kLateBag = 7;
  enum { kSim = 0, kLateSim = 3, kPeg = 6, kEndgame = 9, kKinds = 12 };  // each with 0, 1 or 2 blanks on the rack

  // Runs a part with `share` of the time until `until`, less what parts of its kind lately ran
  // over their limits, and keeps that figure: up at once, down slowly.
  template <class F>
  auto Timed(int kind, double until, double share, F run) -> decltype(run(0.0)) {
    const double start = Now();
    const double limit = std::max(0.001, (until - start) * share - over_[kind]);
    auto result = run(limit);
    last_over_ = Now() - start - limit;
    if (last_over_ > over_[kind]) {
      over_[kind] = last_over_;
    } else if (last_over_ > 0) {
      over_[kind] = 0.9 * over_[kind] + 0.1 * last_over_;
    }
    return result;
  }

  std::vector<SimResult> Simulate(const Game& game, double limit) {
    SimParams p;
    p.candidates = s_.v.at("cands");
    p.max_iterations = 100000;  // the time is the limit
    p.min_iterations = s_.v.at("min");
    p.batch = s_.v.at("batch");
    p.threads = threads_;
    p.seed = ++turns_;
    p.plies = s_.v.at("plies");
    p.time_limit_s = limit;
    p.end_unseen = kEndUnseen;
    p.late_bag = kLateBag;
    p.halving = s_.v.at("halving");
    p.anagram_index = &index_;
    p.late_candidates = s_.v.at("late");
    p.keep_bag_candidates = s_.v.at("keep");
    if (s_.Has("riskwin")) {
      RiskParams risk;
      risk.mode = RiskMode::kWinProb;
      RiskBot bot(gaddag_, leaves_, p, risk);
      bot.Choose(game);
      std::vector<SimResult> out;
      for (const RiskResult& r : bot.last_results()) out.push_back(r.sim);
      return out;
    }
    SimBot bot(gaddag_, leaves_, p);
    bot.Choose(game);
    return bot.last_results();
  }

  const Gaddag& gaddag_;
  const Leaves& leaves_;
  const AnagramIndex& index_;
  const Settings& s_;
  const int threads_;
  EquityBot still_;
  PreEndgameSolver peg_;
  EndgameSolver endgame_;
  std::uint64_t turns_ = 0;
  std::array<double, kKinds> over_ = {.003, .004, .008, .006, .008, .012, .005, .005, .005, .005, .005, .005};
  double last_over_ = 0;
};

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) {
    std::cerr << "usage: kingbble_bot WORDS.txt LEAVES.klv2 THREADS [BOT [NAME=VALUE...]]\n";
    return 2;
  }
  Settings s;
  if (argc > 4) s.bot = argv[4];
  for (int i = 5; i < argc; ++i) {
    const std::string a = argv[i];
    const std::size_t eq = a.find('=');
    if (eq == std::string::npos || !s.v.count(a.substr(0, eq))) {
      std::cerr << "kingbble_bot: unknown setting " << a << "\n";
      return 2;
    }
    s.v[a.substr(0, eq)] = std::stoi(a.substr(eq + 1));
  }
  if (!s.Has("sim") && !s.Has("riskwin") && !s.Has("equity")) {
    std::cerr << "kingbble_bot: unknown bot " << s.bot << "\n";
    return 2;
  }
  const Gaddag gaddag = Gaddag::FromFile(argv[1]);
  const Leaves leaves = Leaves::FromFile(argv[2]);
  const AnagramIndex index = AnagramIndex::FromGaddag(gaddag);
  Player player(gaddag, leaves, index, s, std::max(1, std::atoi(argv[3])));
  std::string info;
  // Two games against itself, so that every part has built what it leaves for its first call
  // and its overruns are known.
  for (std::uint64_t seed = 1; seed <= 2; ++seed)
    for (Game g(seed); !g.over();) g.Apply(player.Choose(g, Now() + 0.05, info));

  std::string line, cgp;
  double start = 0;
  std::uint64_t seed = 0;
  while (std::getline(std::cin, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line == "quit") break;
    if (line == "isready") {
      std::cout << "readyok" << std::endl;
    } else if (line.rfind("position cgp ", 0) == 0) {
      start = Now();
      cgp = line.substr(13);
    } else if (line.rfind("go", 0) == 0) {
      double ms = 1000;
      if (const std::size_t at = line.find("movetime"); at != std::string::npos) ms = std::atof(line.c_str() + at + 8);
      const Move move = player.Choose(ParseCgp(cgp, ++seed), start + (ms - 1) / 1000, info);
      std::cout << "info " << info << "\nbestmove " << Notation(move) << std::endl;
    }
  }
  return 0;
}
