// SPDX-License-Identifier: GPL-3.0-or-later
// (Built against Quackle, which is GPL-3.0-or-later.  Tilefish itself contains no Quackle code.)
//
// quackle_bot: Quackle's computer players behind the line protocol of Tilefish's
// tools/referee.py, so the two can play each other under a neutral referee.
// Build it with tools/build_quackle_bot.sh.
//
// Protocol (one command per line on stdin, answers on stdout):
//   position cgp <CGP>     set the position (rack of the player to move first)
//   go movetime <ms>       answer "bestmove <move>"  (8D WORD, D8 WORD, exch ABC, pass),
//                          after an "info <JSON>" line: what decided, how long it took
//   isready                answer "readyok"
//   quit
// Arguments: QUACKLE_DIR LEXICON THREADS [MODE [SECONDS]] [nolimit]
//   speedy             the "Speedy Player" (default): its static evaluation, and its
//                      endgame solver once the bag is empty
//   bogowin SECONDS    "Smart Bogowin", the simulation inside the Championship Player: 14
//                      plays, 2 plies (to the end of the game from 14 tiles in the bag),
//                      2 to 5 play-aheads of each play for each of its SECONDS a turn;
//                      endgame solver
//   champ SECONDS      the "Championship Player": Smart Bogowin, its pre-endgame player
//                      with 1 or 2 tiles in the bag, endgame solver
//   nolimit            run the player exactly as Quackle's window does, with no regard to
//                      movetime (to see how long it takes by itself)
//
// Quackle counts time in whole seconds, and parts of it cannot be stopped.  So the time
// limit is kept here, without changing Quackle: every play any of its players generates is
// valued by one function, its evaluator, and the one installed below returns the same
// values but stops the search when time is up.  The answer is then what the player had
// found by that moment.
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <time.h>

#include "bogowinplayer.h"
#include "catchall.h"
#include "datamanager.h"
#include "endgameplayer.h"
#include "gameparameters.h"
#include "lexiconparameters.h"
#include "preendgame.h"
#include "resolvent.h"
#include "strategyparameters.h"
#include "test/trademarkedboards.h"

using namespace Quackle;

namespace {

// ---- Time ----------------------------------------------------------------------------
double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

double cpu_ms() {  // of this process, all threads
  timespec t;
  clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
  return 1000.0 * t.tv_sec + t.tv_nsec / 1e6;
}

struct OutOfTime {};
struct Settled {};

const double kNever = 1e300;
std::atomic<double> stop_at(kNever);

// ---- Quackle's endgame solver --------------------------------------------------------
// solve() plays out each of its plays greedily, then tests the hopeful ones against the
// replies, and last plays the chosen one out again only to show its value.  This keeps
// sight of its list, so that a search cut short, or already settled, can give its answer.
class TimedEndgame : public Endgame, public ComputerDispatch {
 public:
  TimedEndgame(int plays, int replies) {
    m_unnestedInitialPlayNumber = plays;
    m_unnestedDisappointPlayNumber = replies;
    setDispatch(this);
  }
  bool shouldAbort() override {  // asked before each play is played out; never stops it
    if (!m_marked)
      for (EndgameMove &m : m_endgameMoves) m.pessimistic = kUntried;
    m_marked = true;
    return false;
  }
  void signalFractionDone(double) override {}

  // The best play whose value is settled: it goes out, or its replies have been tested.
  // The same choice, ties included, as solve() makes from the same list.
  const EndgameMove *settled() const {
    const EndgameMove *best = 0;
    if (!m_marked) return best;
    for (const EndgameMove &m : m_endgameMoves)
      if (m.outplay && m.pessimistic > kUntested && (!best || m.pessimistic >= best->pessimistic)) best = &m;
    for (const EndgameMove &m : m_endgameMoves)
      if (!m.outplay && m.pessimistic > kUntested && (!best || m.pessimistic > best->pessimistic)) best = &m;
    return best;
  }
  // The best play by the greedy play-outs alone.
  const EndgameMove *hopeful() const {
    const EndgameMove *best = 0;
    if (!m_marked) return best;
    for (const EndgameMove &m : m_endgameMoves)
      if (m.pessimistic != kUntried && (!best || m.optimistic > best->optimistic)) best = &m;
    return best;
  }
  // Nothing left that could change the choice.
  bool finished() const {
    if (!m_marked) return false;
    double best = kUntested;
    for (const EndgameMove &m : m_endgameMoves) {
      if (m.pessimistic == kUntried) return false;
      if (m.pessimistic > best) best = m.pessimistic;
    }
    for (const EndgameMove &m : m_endgameMoves)
      if (!m.outplay && m.pessimistic == kUntested && m.optimistic > best) return false;
    return true;
  }

 private:
  static constexpr double kUntested = -1000;  // solve()'s own mark
  static constexpr double kUntried = -2000;
  bool m_marked = false;
};

const TimedEndgame *solving = 0;

// Quackle's own evaluation, with a look at the clock on the way.
class ClockedEvaluator : public CatchallEvaluator {
 public:
  double equity(const GamePosition &position, const Move &move) const override {
    static thread_local unsigned calls = 0;
    if ((++calls & 31) == 0) {
      if (now_ms() >= stop_at.load(std::memory_order_relaxed)) throw OutOfTime();
      if ((calls & 255) == 0 && solving && solving->finished()) throw Settled();
    }
    return CatchallEvaluator::equity(position, move);
  }
};

// ---- Quackle's simulation ------------------------------------------------------------
class TimedBogowin : public SmartBogowin {
 public:
  // Its choice (the best win percentage) among the plays it has simulated enough.
  bool choice(long enough, Move *play) const {
    for (const Move &m : m_simulator.moves(/* prune */ false, /* byWin */ true))
      if (m_simulator.simmedMoveForMove(m).wins.incorporatedValues() >= enough) {
        *play = m;
        return true;
      }
    return false;
  }
  long playaheads() const {
    long n = 0;
    for (const SimmedMove &m : m_simulator.simmedMoves()) n += m.wins.incorporatedValues();
    return n;
  }
};

// Its pre-endgame player spends a sixth of its time on a simulation that picks 30 plays,
// then tries each against every rack the opponent may hold.  Asked between plays, this
// stops the first part at a sixth of the time and the second when there is not twice the
// time that a play has taken so far (a play cut short would lose all the others' results).
class PreendgameClock : public ComputerDispatch {
 public:
  PreendgameClock(double from, double until) : m_from(from), m_until(until), m_picked(from) {}
  bool shouldAbort() override {
    const double t = now_ms();
    if (m_fraction <= 1 / 6.0 + 1e-9) {  // still picking: a call right after a signal comes between plays
      const bool between = m_signalled;
      m_signalled = false;
      m_picked = t;
      return between && t >= m_from + (m_until - m_from) / 6;
    }
    ++tried;
    return t + 2 * (t - m_picked) / tried > m_until;
  }
  void signalFractionDone(double f) override {
    m_fraction = f;
    m_signalled = true;
  }
  int tried = 0;

 private:
  double m_from, m_until, m_picked, m_fraction = 0;
  bool m_signalled = false;
};

// ---- Positions -----------------------------------------------------------------------
// The counters of a game in progress that only Quackle's own replay of a game sets.
struct Counters : public GamePosition {
  static void set(GamePosition &p, int turn, int scoreless, int in_bag, int on_other_rack) {
    p.*(&Counters::m_turnNumber) = turn;
    p.*(&Counters::m_scorelessTurnsInARow) = scoreless;
    p.*(&Counters::m_tilesInBag) = in_bag;
    p.*(&Counters::m_tilesOnRack) = on_other_rack;
  }
};

LetterString letters(const std::string &text) { return QUACKLE_ALPHABET_PARAMETERS->encode(text); }

// CGP: "ROWS RACK/OPPRACK SCORE/OPPSCORE SCORELESS ...".  The referee hides the opponent's
// rack while the bag has tiles; it is then dealt at random from the unseen tiles.  Quackle
// never reads it: its simulations and its pre-endgame deal or list the unseen tiles again.
bool parse(const std::string &cgp, GamePosition *out) {
  std::istringstream in(cgp);
  std::string rows, racks, scores;
  int scoreless = 0;
  if (!(in >> rows >> racks >> scores >> scoreless)) return false;
  const size_t slash = racks.find('/');
  int mine = 0, theirs = 0;
  if (slash == std::string::npos || sscanf(scores.c_str(), "%d/%d", &mine, &theirs) != 2) return false;

  Board board;
  board.prepareEmptyBoard();
  int row = 0, col = 0;
  for (size_t i = 0; i < rows.size();) {
    if (rows[i] == '/') {
      if (col != board.width()) return false;
      ++row, col = 0, ++i;
    } else if (isdigit((unsigned char)rows[i])) {
      int n = 0;
      while (i < rows.size() && isdigit((unsigned char)rows[i])) n = 10 * n + (rows[i++] - '0');
      col += n;
    } else {
      std::string word;
      while (i < rows.size() && isalpha((unsigned char)rows[i])) word += rows[i++];
      if (word.empty() || row >= board.height() || col + (int)word.size() > board.width()) return false;
      board.makeMove(Move::createPlaceMove(row, col, /* horizontal */ true, letters(word)));
      col += (int)word.size();
    }
  }
  if (row != board.height() - 1 || col != board.width()) return false;

  Bag bag = board.tilesNotOnBoard();
  const Rack rack(String::alphabetize(letters(racks.substr(0, slash))));
  Rack other(String::alphabetize(letters(racks.substr(slash + 1))));
  if (rack.empty() || !bag.removeLetters(rack.tiles())) return false;
  if (other.empty()) bag.refill(other);
  else if (!bag.removeLetters(other.tiles())) return false;

  Player me("me", Player::ComputerPlayerType, 0), opponent("opponent", Player::ComputerPlayerType, 1);
  me.setRack(rack);
  me.setScore(mine);
  opponent.setRack(other);
  opponent.setScore(theirs);
  PlayerList players;
  players.push_back(me);
  players.push_back(opponent);
  GamePosition position(players);
  position.setBoard(board);
  position.ensureBoardIsPreparedForAnalysis();
  position.setBag(bag);
  position.incrementTurn();  // before the first turn nobody is to move; now the first of the list is
  Counters::set(position, board.isEmpty() ? 1 : 2, scoreless, bag.size(), (int)other.size());
  *out = position;
  return true;
}

// ---- Choosing a move -----------------------------------------------------------------
struct Info {
  const char *by = "static";  // what decided: static, sim, peg or endgame
  bool cut = false;           // time ran out during the search
  bool fallback = false;      // ... before it had found anything: the best static play instead
  long playaheads = 0;        // of the simulation
  int tried = 0;              // plays the pre-endgame player tried
  int width = 0;              // plays of the last endgame search that was finished
};

// The solver's own width is 320 plays and 160 replies, which can take seconds.  It is run
// with 14 and 7 first (what Quackle itself uses within its pre-endgame), then with four
// times as many, up to its own.  A search cut short counts if the best play it had settled
// is worth at least as much as the last answer.
const int kPlays = 320, kReplies = 160;

Move solve_endgame(const GamePosition &position, const Move &best_static, Info &info) {
  info.by = "endgame";
  Move answer = best_static;
  double value = -kNever;
  for (int plays = 14;; plays *= 4) {
    const bool full = plays >= kPlays / 2;
    TimedEndgame solver(full ? kPlays : plays, full ? kReplies : plays / 2);
    solver.setPosition(position);
    solving = &solver;
    try {
      solver.solve(0);
    } catch (const Settled &) {
    } catch (const OutOfTime &) {
      info.cut = true;
    }
    solving = 0;
    const EndgameMove *best = solver.settled();
    if (best && (!info.cut || best->pessimistic >= value)) {
      answer = best->move;
      value = best->pessimistic;
    } else if (info.cut && value == -kNever) {
      if ((best = solver.hopeful())) answer = best->move;
      else info.fallback = true;
    }
    if (info.cut) break;
    info.width = full ? kPlays : plays;
    if (full) break;
  }
  return answer;
}

template <class PlayerType>
void prepare(PlayerType &player, const GamePosition &position, int seconds, int threads) {
  ComputerParameters parameters;
  parameters.secondsPerTurn = seconds;
  parameters.inferring = false;
  player.setParameters(parameters);
  player.setThreadCount(threads, ThreadQoS::Balanced);
  player.setPosition(position);
}

Move simulate(const GamePosition &position, const Move &best_static, int seconds, int threads, Info &info) {
  info.by = "sim";
  Move answer = best_static;
  TimedBogowin player;
  prepare(player, position, seconds, threads);
  try {
    answer = player.move();
  } catch (const OutOfTime &) {
    info.cut = true;
    info.fallback = !player.choice(2L * seconds, &answer);  // 2 a second: its least for any play
  }
  info.playaheads = player.playaheads();
  return answer;
}

// A third of the time goes to the simulation, whose answer stands if the pre-endgame
// player cannot try at least two plays in the rest.
Move solve_preendgame(const GamePosition &position, const Move &best_static, int seconds, int threads, double start,
                      double stop, Info &info) {
  stop_at = start + (stop - start) / 3;
  Move answer = simulate(position, best_static, seconds, threads, info);
  stop_at = stop;
  Preendgame player;
  PreendgameClock clock(now_ms(), stop);
  prepare(player, position, seconds, threads);
  player.setDispatch(&clock);
  try {
    const Move best = player.move();
    if (clock.tried > 1) {
      answer = best;
      info.by = "peg";
      info.fallback = false;
    }
  } catch (const OutOfTime &) {
    info.cut = true;
  }
  info.tried = clock.tried;
  return answer;
}

enum Mode { kSpeedy, kBogowin, kChamp };

Move choose(GamePosition &position, Mode mode, int seconds, int threads, bool limited, double start, double stop,
            Info &info) {
  if (!limited) {
    info.by = "quackle";
    EndgamePlayer speedy;
    SmartBogowin bogowin;
    Resolvent champ;
    ComputerPlayer &player = mode == kSpeedy ? (ComputerPlayer &)speedy : mode == kBogowin ? (ComputerPlayer &)bogowin : champ;
    prepare(player, position, seconds, threads);
    return player.move();
  }
  const Move best_static = position.staticBestMove();
  position.removeAllMoves();
  const int bag = position.bag().size();
  if (bag > 0 && mode == kSpeedy) return best_static;
  stop_at = stop;
  Move answer = best_static;
  if (bag == 0) answer = solve_endgame(position, best_static, info);
  else if (mode == kChamp && bag <= Preendgame::maximumTilesInBagToEngage())
    answer = solve_preendgame(position, best_static, seconds, threads, start, stop, info);
  else answer = simulate(position, best_static, seconds, threads, info);
  stop_at = kNever;
  return answer;
}

std::string notation(const Move &move) {
  if (move.action == Move::Place) return move.toString();  // 8D WO.D, D8 WO.D; blanks in lower case
  if (move.action == Move::Exchange) return "exch " + QUACKLE_ALPHABET_PARAMETERS->userVisible(move.tiles());
  return "pass";
}

}  // namespace

int main(int argc, char **argv) {
  bool limited = true;
  if (argc > 1 && std::string(argv[argc - 1]) == "nolimit") limited = false, --argc;
  const std::string mode_name = argc > 4 ? argv[4] : "speedy";
  const Mode mode = mode_name == "champ" ? kChamp : mode_name == "bogowin" ? kBogowin : kSpeedy;
  const int seconds = argc > 5 ? atoi(argv[5]) : 1;
  if (argc < 4 || argc > 6 || atoi(argv[3]) < 1 || seconds < 1 || (argc > 5 && argv[5] != std::to_string(seconds)) ||
      (mode == kSpeedy && mode_name != "speedy")) {
    // The referee stops at a line with "error"; a setting that is not understood must not be played as another.
    printf("error: usage: quackle_bot QUACKLE_DIR LEXICON THREADS [speedy | bogowin SECONDS | champ SECONDS] [nolimit]\n");
    return 2;
  }
  const std::string dir = argv[1];
  const int threads = atoi(argv[3]);
  std::string lexicon = argv[2];
  for (char &c : lexicon) c = (char)tolower((unsigned char)c);

  // As Quackle's window and its test harness start up: the word list, then its strategy files
  // (those of the word list where it has its own, else the English ones).
  DataManager data;
  data.setAppDataDirectory(dir + "/data");
  data.setUserDataDirectory(dir + "/botdata");
  data.setBoardParameters(new ScrabbleBoard());
  data.setEvaluator(new ClockedEvaluator());
  LexiconParameters *words = data.lexiconParameters();
  words->loadDawg(LexiconParameters::findDictionaryFile(lexicon + ".dawg"));
  words->loadGaddag(LexiconParameters::findDictionaryFile(lexicon + ".gaddag"));
  data.setBackupLexicon("default_english");
  StrategyParameters *strategy = data.strategyParameters();
  strategy->initialize(lexicon);
  if (!words->hasDawg() || !words->hasGaddag() || !strategy->hasSuperleaves() || !strategy->hasBogowin() ||
      !strategy->hasVcPlace() || !strategy->hasWorths() || !strategy->hasSyn2()) {
    fprintf(stderr, "quackle_bot: word list or strategy files missing for %s\n", lexicon.c_str());
    return 1;
  }
  std::cout.rdbuf(nullptr);  // its players print the positions they are given; only answers may go out

  std::string line, cgp;
  while (std::getline(std::cin, line)) {
    while (!line.empty() && isspace((unsigned char)line.back())) line.pop_back();
    if (line == "quit") break;
    if (line == "isready") {
      printf("readyok\n");
    } else if (line == "files") {  // for the record of the build: where its strategy comes from
      printf("strategy files:");
      for (const char *file : {"superleaves", "worths", "syn2", "vcplace", "bogowin"})
        printf(" %s", data.findDataFile("strategy", lexicon, file).substr(dir.size() + 1).c_str());
      printf("\n");
    } else if (line.compare(0, 13, "position cgp ") == 0) {
      cgp = line.substr(13);
    } else if (line.compare(0, 2, "go") == 0) {
      const double start = now_ms(), cpu = cpu_ms();
      const size_t at = line.find("movetime");
      const double ms = at == std::string::npos ? 1000 : atof(line.c_str() + at + 8);
      GamePosition position;
      if (!parse(cgp, &position)) {
        fprintf(stderr, "quackle_bot: bad cgp: %s\n", cgp.c_str());
        printf("bestmove pass\n");
        fflush(stdout);
        continue;
      }
      Info info;
      const int bag = position.bag().size();
      const Move move = choose(position, mode, seconds, threads, limited, start, start + ms - 3, info);
      printf("info {\"bag\": %d, \"by\": \"%s\", \"cut\": %s, \"fallback\": %s, \"playaheads\": %ld, \"tried\": %d, "
             "\"width\": %d, \"ms\": %.1f, \"cpu_ms\": %.1f}\n",
             bag, info.by, info.cut ? "true" : "false", info.fallback ? "true" : "false", info.playaheads, info.tried,
             info.width, now_ms() - start, cpu_ms() - cpu);
      printf("bestmove %s\n", notation(move).c_str());
    }
    fflush(stdout);
  }
  return 0;
}
