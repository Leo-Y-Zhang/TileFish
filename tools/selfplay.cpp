// SPDX-License-Identifier: GPL-3.0-or-later
//
// selfplay: training positions for a neural evaluator (docs/NEURAL.md).
//
// Plays games between two static players (each move: the highest static equity, that is
// score plus leave value, from the engine's own move generator and leave values) and
// writes positions labelled with how the game ended.  After a header line, one line per
// position:
//
//   game<TAB>ply<TAB>bag<TAB>CGP<TAB>final_spread<TAB>result
//
// CGP is the position as the side to move sees it: the board, their rack, the opponent's
// rack left out, both scores and the count of scoreless turns (to_cgp in tilefish.cpp).
// final_spread is the side to move's final score minus the opponent's, end-of-game rack
// adjustments included; result is 1 for a win, 0.5 for a draw and 0 for a loss, from the
// same side.  ply 0 is the empty board; bag is the number of tiles left in the bag.
//
// Game g depends only on the seed and g, so shards are reproducible, the thread count does
// not change the file, and a run that stops can be restarted with the same command: it
// keeps the games already written and carries on from the first one missing.
//
//   g++ -O3 -std=c++17 -pthread -Wall -Werror tools/selfplay.cpp -o selfplay
//   ./selfplay LEXICON OUT GAMES SEED [first G] [sample K|all] [random P] [topk K] [threads T]
//
//   first G    number of the first game (shards: 0, GAMES, 2*GAMES, ...; default 0)
//   sample K   positions kept a game, chosen uniformly without repeats (default 1);
//              `all` keeps every position
//   random P   for the first P plies of a game, a move chosen uniformly from the top K
//              static moves (`topk`), so that games do not all open alike (default 4 and 5)
//   threads T  games played at once (default 1)
#define main tilefish_main
#include "../tilefish.cpp"
#undef main
#include <cstdio>
#include <map>
#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

using namespace tf;

namespace {

const char* const VERSION = "v1";

struct Options {
  std::string lexicon, out;
  long long games = 0, first = 0;
  u64 seed = 0;
  int sample = 1;  // 0 = all
  int random_plies = 4, topk = 5, threads = 1;
};

struct Record {
  int ply, bag, mover;
  std::string cgp;
};

// The file name only, with spaces made underscores ("built-in model" for a list without
// its own leave values), so the header stays one word per field.
std::string basename_of(const std::string& path) {
  const size_t k = path.find_last_of("/\\");
  std::string b = k == std::string::npos ? path : path.substr(k + 1);
  std::replace(b.begin(), b.end(), ' ', '_');
  return b;
}

std::string header(const Options& o, const App& app) {
  return std::string("# tilefish selfplay ") + VERSION + " lexicon=" + app.lex.name + " leaves=" +
         basename_of(app.leaves_src) + " seed=" + std::to_string(o.seed) + " first=" + std::to_string(o.first) +
         " games=" + std::to_string(o.games) + " sample=" + (o.sample ? std::to_string(o.sample) : std::string("all")) +
         " random=" + std::to_string(o.random_plies) + " topk=" + std::to_string(o.topk);
}

// Plays game g and returns its lines (empty if the game did not finish in 200 plies).
std::string play_game(const App& app, MoveGen& gen, const Options& o, long long g, long& plies) {
  Rng rng(mix64(o.seed ^ mix64((u64)g + 1)));
  Game G;
  G.reset(rng);
  std::vector<Record> recs;
  std::vector<Move> mv;
  int ply = 0;
  while (!G.over && ply < 200) {
    const Position P = Position::from_game(G);
    recs.push_back(Record{ply, G.bag.n, G.turn, to_cgp(G, app.lex.name, true)});
    const EvalCtx ctx = Simulator::ctx_for(P);
    Move m;
    if (ply < o.random_plies) {
      mv.clear();
      gen.generate_all(P.board, P.rack, ctx, mv);
      sort_by_equity(mv);
      const u32 k = (u32)std::min<size_t>(mv.size(), (size_t)o.topk);
      if (k) m = mv[rng.below(k)];
    } else {
      m = gen.generate_best(P.board, P.rack, ctx);
    }
    // As in play_one_game: never apply an illegal move (fall back to a pass).
    if (m.type == MT_EXCHANGE && (G.bag.n < RACK_SIZE || !G.rack[G.turn].contains(m.used()))) m = Move();
    if (m.type == MT_PLACE && !G.rack[G.turn].contains(m.used())) m = Move();
    G.apply(app.lex, m, rng);
    ++ply;
  }
  plies += ply;
  if (!G.over) return std::string();
  // Which positions to keep: a partial Fisher-Yates shuffle, then back in game order.
  std::vector<int> keep((size_t)recs.size());
  for (size_t i = 0; i < keep.size(); ++i) keep[i] = (int)i;
  if (o.sample > 0 && (size_t)o.sample < keep.size()) {
    for (int i = 0; i < o.sample; ++i) {
      const int j = i + (int)rng.below((u32)(keep.size() - (size_t)i));
      std::swap(keep[(size_t)i], keep[(size_t)j]);
    }
    keep.resize((size_t)o.sample);
    std::sort(keep.begin(), keep.end());
  }
  std::string out;
  for (int i : keep) {
    const Record& r = recs[(size_t)i];
    const int spread = G.score[r.mover] - G.score[1 - r.mover];
    out += std::to_string(g) + '\t' + std::to_string(r.ply) + '\t' + std::to_string(r.bag) + '\t' + r.cgp + '\t' +
           std::to_string(spread) + '\t' + (spread > 0 ? "1" : spread == 0 ? "0.5" : "0") + '\n';
  }
  return out;
}

bool read_file(const std::string& path, std::string& text) {
  FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) return false;
  char buf[1 << 16];
  size_t n;
  while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
  std::fclose(f);
  return true;
}

// What to keep of an existing OUT: everything before the last game present (which may have
// been cut short), and the number of the game to start from.  False if OUT was written with
// other settings or is not a run of consecutive games from `first`.
bool resume_point(const std::string& text, const std::string& head, long long first, std::string& keep, long long& start,
                  std::string& err) {
  const size_t eol = text.find('\n');
  if (eol == std::string::npos || text.compare(0, eol, head) != 0) {
    err = "it was written with other settings (header differs); use a new file";
    return false;
  }
  const size_t end = text.rfind('\n') + 1;  // drop a line cut short
  std::vector<std::pair<size_t, long long>> starts;  // (offset of the line, its game)
  for (size_t p = eol + 1; p < end;) {
    const size_t q = text.find('\n', p);
    starts.push_back({p, std::atoll(text.c_str() + p)});
    p = q + 1;
  }
  if (starts.empty()) {
    keep = text.substr(0, eol + 1);
    start = first;
    return true;
  }
  const long long last = starts.back().second;
  long long expect = first;
  size_t cut = end;
  for (const auto& s : starts) {
    if (s.second == last) {
      cut = s.first;
      break;
    }
    if (s.second != expect && s.second != expect + 1) {
      err = "its games are not consecutive from game " + std::to_string(first);
      return false;
    }
    expect = s.second;
  }
  keep = text.substr(0, cut);
  start = last;
  return true;
}

bool parse_args(int argc, char** argv, Options& o) {
  if (argc < 5) return false;
  o.lexicon = argv[1];
  o.out = argv[2];
  o.games = std::atoll(argv[3]);
  o.seed = std::strtoull(argv[4], nullptr, 10);
  for (int i = 5; i + 1 < argc; i += 2) {
    const std::string k = argv[i], v = argv[i + 1];
    if (k == "first") o.first = std::atoll(v.c_str());
    else if (k == "sample") o.sample = v == "all" ? 0 : std::atoi(v.c_str());
    else if (k == "random") o.random_plies = std::atoi(v.c_str());
    else if (k == "topk") o.topk = std::atoi(v.c_str());
    else if (k == "threads") o.threads = std::atoi(v.c_str());
    else return false;
  }
  if ((argc - 5) % 2) return false;
  return o.games > 0 && o.first >= 0 && o.sample >= 0 && o.random_plies >= 0 && o.topk >= 1 && o.threads >= 1 &&
         o.threads <= 256;
}

}  // namespace

int main(int argc, char** argv) {
  Options o;
  if (!parse_args(argc, argv, o)) {
    std::fprintf(stderr,
                 "usage: selfplay LEXICON OUT GAMES SEED [first G] [sample K|all] [random P] [topk K] [threads T]\n");
    return 2;
  }
  App app;
  if (!app.load_lexicon(o.lexicon, true)) return 1;
  const std::string head = header(o, app);

  // Start a new file, or resume an existing one written with the same settings.
  std::string old, keep = head + "\n", err;
  long long start = o.first;
  if (read_file(o.out, old) && !old.empty()) {
    if (!resume_point(old, head, o.first, keep, start, err)) {
      std::fprintf(stderr, "selfplay: will not append to %s: %s\n", o.out.c_str(), err.c_str());
      return 3;
    }
    std::fprintf(stderr, "selfplay: resuming at game %lld\n", start);
  }
#ifdef _WIN32
  FILE* f = std::fopen(o.out.c_str(), "wb");
#else
  // Readable by others but writable only by the owner. fopen would create the file as
  // 0666 less the umask, which leaves it world-writable wherever the umask is 0.
  int fd = ::open(o.out.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  FILE* f = fd < 0 ? nullptr : ::fdopen(fd, "wb");
  if (fd >= 0 && !f) ::close(fd);
#endif
  if (!f || std::fwrite(keep.data(), 1, keep.size(), f) != keep.size() || std::fflush(f) != 0) {
    std::fprintf(stderr, "selfplay: cannot write %s\n", o.out.c_str());
    if (f) std::fclose(f);
    return 1;
  }

  const long long end = o.first + o.games;
  std::atomic<long long> next{start};
  std::mutex mu;
  std::map<long long, std::string> ready;  // finished games waiting for their turn in the file
  long long next_write = start, written_pos = 0, unfinished = 0;
  long total_plies = 0;
  bool io_error = false;
  const double t0 = now_s();
  auto worker = [&]() {
    MoveGen gen(&app.lex, &app.leaves);
    long plies = 0;
    while (true) {
      const long long g = next.fetch_add(1);
      if (g >= end) break;
      std::string lines = play_game(app, gen, o, g, plies);
      std::lock_guard<std::mutex> lk(mu);
      if (lines.empty()) ++unfinished;
      ready[g] = std::move(lines);
      for (auto it = ready.find(next_write); it != ready.end(); it = ready.find(next_write)) {
        const std::string& s = it->second;
        if (!s.empty() && (std::fwrite(s.data(), 1, s.size(), f) != s.size() || std::fflush(f) != 0)) io_error = true;
        written_pos += (long long)std::count(s.begin(), s.end(), '\n');
        ready.erase(it);
        ++next_write;
        if ((next_write - start) % 10000 == 0)
          std::fprintf(stderr, "selfplay: %lld of %lld games\n", next_write - o.first, o.games);
      }
    }
    std::lock_guard<std::mutex> lk(mu);
    total_plies += plies;
  };
  std::vector<std::thread> pool;
  for (int t = 0; t < o.threads; ++t) pool.emplace_back(worker);
  for (auto& t : pool) t.join();
  if (std::fclose(f) != 0) io_error = true;
  if (io_error) {
    std::fprintf(stderr, "selfplay: error writing %s\n", o.out.c_str());
    return 1;
  }
  if (unfinished) {
    // A game that runs past 200 plies would have no true result; none is written.
    std::fprintf(stderr, "selfplay: %lld games did not finish in 200 plies\n", unfinished);
    return 1;
  }
  const double secs = std::max(1e-9, now_s() - t0);
  std::fprintf(stderr,
               "selfplay: %lld games, %ld positions played, %lld written in %.1f s on %d thread(s): %.0f games/s, "
               "%.0f positions/s\n",
               end - start, total_plies, written_pos, secs, o.threads, (double)(end - start) / secs,
               (double)total_plies / secs);
  return 0;
}
