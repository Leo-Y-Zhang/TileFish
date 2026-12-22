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
//              [candidates M deals D [net FILE]]
//
//   first G    number of the first game (shards: 0, GAMES, 2*GAMES, ...; default 0)
//   sample K   positions kept a game, chosen uniformly without repeats (default 1);
//              `all` keeps every position
//   random P   for the first P plies of a game, a move chosen uniformly from the top K
//              static moves (`topk`), so that games do not all open alike (default 4 and 5)
//   threads T  games played at once (default 1)
//   candidates M deals D   judge M moves of every position kept: the best static move, then others
//              drawn from the 15 behind it (a position with fewer moves gives its last one again).
//              Lines get a seventh field, MOVE|WIN|SPREAD;MOVE|WIN|SPREAD;...: the chance of winning
//              and the spread that the static evaluation sees two plies after the move, averaged
//              over D deals of the tiles the player cannot see (Simulator::look_ahead).  The moves
//              of a position are judged on the same deals, so the luck they share drops out of the
//              differences between them.  Positions with an empty bag are left out.
//   net FILE   with them: what a small net (tools/export_net.py) adds to the static evaluation where the
//              look ahead stops counts too, so that the next net learns from one that sees further.
//              The header names it (net=, the SHA-256 of its weights).
//
// The network's inputs (docs/NEURAL.md, stage 1), made from a shard so that training never
// recomputes them:
//
//   ./selfplay features LEXICON IN.tsv OUT.feat [after [deals K]]
//
// writes two header lines (the second gives the premium square of each square), then one
// record of 2,099 bytes per position, little-endian: game (8 bytes), ply (2), tiles in the
// bag, on the opponent's rack, scoreless turns and the result (0 loss, 1 draw, 2 win; 1 byte
// each), the side to move's score, the opponent's and the final spread (2 each, signed),
// the side to move's rack and the unseen tiles (27 counts each, blank first), the board
// (225 bytes: 0 empty, letter 1..26, +128 for a blank) and the cross-sets, the letters that
// fit each square for an across play and then for a down play (225 + 225 masks of 4 bytes,
// bit L for letter L, 0 on an occupied square).  The cross-sets come from the engine's move
// generator and depend on the word list, so a shard made with another list is refused.
// tools/features.py reads the file.
//
// With `after`, a record is the position right after the static player's move there and before it
// draws, as that player sees it (Position::after): the board with the move on it, the tiles kept
// in place of the rack, and the score with the move's points.  The result stays the same
// player's.  Outside the first `random` plies of a game that move is the one the game went on
// with, so positions from those plies are left out.  Such a record has 8 more bytes at its end:
// what the static evaluation says there (StaticBase), the spread with the tiles kept at their
// leave value and the win model's log-odds, as two 32-bit floats.  With `deals K` two more floats
// follow: the same two things as a chance of winning and a spread, seen two plies later and
// averaged over K deals of the tiles that player cannot see (Simulator::look_ahead).  A label with
// far less luck in it than the game's result.
//
// A shard with `candidates M deals D` needs `after` and has these labels already: a line becomes M
// records, one after each of its moves, in the line's order.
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
  int candidates = 0, deals = 0;  // moves to judge in each position kept, and on how many deals (0: none)
  std::string net;                // the net that judges where the look ahead stops (none: the static evaluation)
};
const int AMONG = 16;  // the candidates are the best static move and others of the best 16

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
         " random=" + std::to_string(o.random_plies) + " topk=" + std::to_string(o.topk) +
         (o.candidates ? " candidates=" + std::to_string(o.candidates) + " deals=" + std::to_string(o.deals) : "") +
         (o.net.empty() ? "" : " net=" + app.nn.sha256);
}

// Where the deals of a position's look ahead start: from the game and the ply alone.
u64 look_seed(long long g, int ply) { return mix64((u64)g * 64 + (u64)ply) ^ 0x6168656164ULL; }

// The seventh field of a line: moves of P (the side to move's view) and what a look ahead says after each.
std::string judged(const App& app, MoveGen& gen, const Options& o, const Position& seen, u64 seed) {
  Position P = seen;
  P.has_opp_last = false;  // no inference: the opponent's rack is a uniform draw
  std::vector<Move> mv;
  gen.generate_all(P.board, P.rack, Simulator::ctx_for(P), mv);
  sort_by_equity(mv);
  // The static player's own choice comes first, also where another move is worth the same.
  const Move own = gen.generate_best(P.board, P.rack, Simulator::ctx_for(P));
  const auto at = std::find_if(mv.begin(), mv.end(), [&](const Move& m) { return m.same_as(own); });
  if (at != mv.end()) std::rotate(mv.begin(), at, at + 1);
  else mv.insert(mv.begin(), own);
  mv.resize(std::min(mv.size(), (size_t)AMONG));
  Simulator sim(&app.lex, &app.leaves, &app.wm);
  sim.set_net(&app.nn);
  Simulator::Second second;
  second.weight = 1;
  Rng rng(seed);
  std::string out;
  for (size_t j = 0; j < (size_t)o.candidates; ++j) {
    if (j > 0 && j < mv.size()) std::swap(mv[j], mv[j + rng.below((u32)(mv.size() - j))]);
    const Move& m = mv[std::min(j, mv.size() - 1)];
    double win, spread;
    sim.look_ahead(P, m, gen, 2, o.deals, seed, win, spread, o.net.empty() ? nullptr : &second);
    char label[64];
    std::snprintf(label, sizeof label, "|%.6f|%.4f", win, spread);
    out += (j ? ";" : "") + move_str(P.board, m) + label;
  }
  return out;
}

// Plays game g and returns its lines (empty if the game did not finish in 200 plies).
std::string play_game(const App& app, MoveGen& gen, const Options& o, long long g, long& plies) {
  Rng rng(mix64(o.seed ^ mix64((u64)g + 1)));
  Game G;
  G.reset(rng);
  std::vector<Record> recs;
  std::vector<Position> seen;  // of each record, if its moves are to be judged
  std::vector<Move> mv;
  int ply = 0;
  while (!G.over && ply < 200) {
    const Position P = Position::from_game(G);
    recs.push_back(Record{ply, G.bag.n, G.turn, to_cgp(G, app.lex.name, true)});
    if (o.candidates) seen.push_back(P);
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
  std::vector<int> keep;
  for (size_t i = 0; i < recs.size(); ++i)
    if (!o.candidates || recs[i].bag > 0) keep.push_back((int)i);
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
           std::to_string(spread) + '\t' + (spread > 0 ? "1" : spread == 0 ? "0.5" : "0");
    if (o.candidates) out += '\t' + judged(app, gen, o, seen[(size_t)i], look_seed(g, r.ply));
    out += '\n';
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

// Opens OUT for writing: readable by others but writable only by the owner. fopen would
// create the file as 0666 less the umask, which leaves it world-writable wherever the umask
// is 0.
FILE* open_out(const std::string& path) {
#ifdef _WIN32
  return std::fopen(path.c_str(), "wb");
#else
  int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  FILE* f = fd < 0 ? nullptr : ::fdopen(fd, "wb");
  if (fd >= 0 && !f) ::close(fd);
  return f;
#endif
}

// ---- features: the network's inputs (docs/NEURAL.md, stage 1; read by tools/features.py) ----

const int FEATURE_BYTES = 8 + 2 + 4 + 6 + 2 * NLET + NSQ + 2 * 4 * NSQ;  // 2,099
const int BASE_BYTES = 2 * 4;  // more with `after`: the static evaluation there (StaticBase)

void put_le(std::string& b, u64 v, int bytes) {
  for (int i = 0; i < bytes; ++i) b.push_back((char)(u8)((v >> (8 * i)) & 0xFF));
}

std::vector<std::string> split_at(const std::string& s, char sep) {
  std::vector<std::string> f;
  for (size_t p = 0;;) {
    const size_t q = s.find(sep, p);
    f.push_back(s.substr(p, q == std::string::npos ? std::string::npos : q - p));
    if (q == std::string::npos) return f;
    p = q + 1;
  }
}

// Appends the record of one shard line (game, ply, bag, CGP, final spread, result).
// `mover`: record the position after its move there (null: before); `deals`: and what a look ahead says of it.
// `candidates`: the line names that many moves and what a look ahead said after each: a record after each move.
bool feature_record(const App& app, const std::string& line, std::string& out, std::string& err, MoveGen* mover, int deals,
                    int candidates) {
  const std::vector<std::string> f = split_at(line, '\t');
  if (f.size() != (candidates ? 7u : 6u)) {
    err = candidates ? "expected 7 tab-separated fields" : "expected 6 tab-separated fields";
    return false;
  }
  const long long g = std::atoll(f[0].c_str());
  const int ply = std::atoi(f[1].c_str()), bag = std::atoi(f[2].c_str()), spread = std::atoi(f[4].c_str());
  const int result = f[5] == "1" ? 2 : f[5] == "0.5" ? 1 : f[5] == "0" ? 0 : -1;
  if (g < 0 || ply < 0 || ply > 65535 || result < 0 || (result == 2) != (spread > 0) || (result == 1) != (spread == 0)) {
    err = "bad game, ply, final spread or result";
    return false;
  }
  Game G;
  Rng rng(1);  // deals the hidden opponent's rack, which no input uses
  if (!from_cgp(f[3], app.lex, G, rng, err)) return false;
  Position P = Position::from_game(G);  // from_cgp puts the side to move first
  if (P.bag_n != bag) {
    err = "the bag column does not match the position";
    return false;
  }
  // Appends the record of position A, and what a look ahead said of it.
  auto put = [&](const Position& A, double win, double points) {
    const StaticBase base(app.leaves, app.wm, A.spread(), A.rack, A.unseen, A.bag_n, A.opp_n);
    const int scores[3] = {A.my_score, A.opp_score, spread};
    for (int v : scores)
      if (v < -32768 || v > 32767) {
        err = "a score does not fit in 16 bits";
        return false;
      }
    put_le(out, (u64)g, 8);
    put_le(out, (u64)ply, 2);
    put_le(out, (u64)A.bag_n, 1);
    put_le(out, (u64)A.opp_n, 1);
    put_le(out, (u64)std::min(A.zeros, 255), 1);
    put_le(out, (u64)result, 1);
    for (int v : scores) put_le(out, (u64)(u16)(int16_t)v, 2);
    for (int L = 0; L < NLET; ++L) put_le(out, (u64)(u8)A.rack.c[L], 1);
    for (int L = 0; L < NLET; ++L) put_le(out, (u64)(u8)A.unseen.c[L], 1);
    for (int s = 0; s < NSQ; ++s) put_le(out, A.board.sq[s], 1);
    for (int d = 0; d < 2; ++d)
      for (int s = 0; s < NSQ; ++s) put_le(out, A.board.xchk[d][s], 4);
    const float extra[4] = {base.spread, base.logit, (float)win, (float)points};
    for (int i = 0; i < (mover ? deals > 0 ? 4 : 2 : 0); ++i) {
      u32 bits;
      std::memcpy(&bits, &extra[i], sizeof bits);
      put_le(out, bits, 4);
    }
    return true;
  };
  if (!mover) return put(P, 0, 0);
  P.has_opp_last = false;
  if (!candidates) {
    const Move m = mover->generate_best(P.board, P.rack, Simulator::ctx_for(P));
    double win = 0, points = 0;
    if (deals > 0) Simulator(&app.lex, &app.leaves, &app.wm).look_ahead(P, m, *mover, 2, deals, look_seed(g, ply), win, points);
    return put(P.after(app.lex, m), win, points);
  }
  const std::vector<std::string> moves = split_at(f[6], ';');
  if (moves.size() != (size_t)candidates) {
    err = "the line does not have the header's number of moves";
    return false;
  }
  for (const std::string& text : moves) {
    const std::vector<std::string> part = split_at(text, '|');
    Move m;
    if (part.size() != 3) {
      err = "expected MOVE|WIN|SPREAD";
      return false;
    }
    if (!parse_move(P.board, part[0], m, err) || !validate_move(app.lex, P.board, m, err)) return false;
    if (m.type != MT_PASS && !P.rack.contains(m.used())) {
      err = "the rack does not have the tiles of " + part[0];
      return false;
    }
    m.score = score_move(P.board, m);
    if (!put(P.after(app.lex, m), std::atof(part[1].c_str()), std::atof(part[2].c_str()))) return false;
  }
  return true;
}

int features_main(int argc, char** argv) {
  const bool after = argc >= 6 && std::string(argv[5]) == "after";
  int deals = argc == 8 && after && std::string(argv[6]) == "deals" ? std::atoi(argv[7]) : 0;
  if (argc != 5 && !(after && (argc == 6 || deals > 0))) {
    std::fprintf(stderr, "usage: selfplay features LEXICON IN.tsv OUT.feat [after [deals K]]\n");
    return 2;
  }
  const std::string lexicon = argv[2], in = argv[3], out = argv[4];
  App app;
  if (!app.load_lexicon(lexicon, true)) return 1;
  std::string text;
  if (!read_file(in, text)) {
    std::fprintf(stderr, "selfplay features: cannot read %s\n", in.c_str());
    return 1;
  }
  // The shard's header names its word list; cross-sets from another list would be wrong.
  const size_t eol = text.find('\n');
  const std::string head = text.substr(0, eol);
  const size_t k = head.find(" lexicon=");
  const std::string lexname = k == std::string::npos ? std::string() : head.substr(k + 9, head.find(' ', k + 9) - (k + 9));
  if (head.rfind("# tilefish selfplay ", 0) != 0 || lexname != app.lex.name) {
    std::fprintf(stderr, "selfplay features: %s was made with lexicon '%s', not '%s'\n", in.c_str(), lexname.c_str(),
                 app.lex.name.c_str());
    return 3;
  }
  auto number = [&](const std::string& key) {
    const size_t at = head.find(" " + key + "=");
    return at == std::string::npos ? 0 : std::atoi(head.c_str() + at + key.size() + 2);
  };
  const int candidates = number("candidates");
  if (candidates) {
    if (!after || deals) {
      std::fprintf(stderr, "selfplay features: %s has moves judged already: use `after`, without `deals`\n", in.c_str());
      return 2;
    }
    deals = number("deals");
  }
  const int bytes = FEATURE_BYTES + (after ? BASE_BYTES : 0) + (deals > 0 ? BASE_BYTES : 0);
  const int random_plies = candidates ? 0 : number("random");  // a move judged need not be the one the game went on with
  const size_t net = head.find(" net=");  // the net that judged them, for the record
  std::string header = std::string("# tilefish features v1 lexicon=") + app.lex.name + " source=" + basename_of(in) +
                       " record=" + std::to_string(bytes) + (after ? " view=after" : "") +
                       (deals > 0 ? " deals=" + std::to_string(deals) : "") +
                       (candidates ? " candidates=" + std::to_string(candidates) : "") +
                       (net == std::string::npos ? std::string() : head.substr(net, head.find(' ', net + 1) - net)) + "\n# premium ";
  for (int s = 0; s < NSQ; ++s) {  // 0 none, 1 double letter, 2 triple letter, 3 double word, 4 triple word
    const int code = PREM.wm[s] == 3 ? 4 : PREM.wm[s] == 2 ? 3 : PREM.lm[s] == 3 ? 2 : PREM.lm[s] == 2 ? 1 : 0;
    header += char('0' + code);
  }
  header += '\n';
  FILE* f = open_out(out);
  bool ok = f && std::fwrite(header.data(), 1, header.size(), f) == header.size();
  long long n = 0, lineno = 1;
  std::string rec, err;
  MoveGen gen(&app.lex, &app.leaves);
  for (size_t p = eol == std::string::npos ? text.size() : eol + 1; ok && p < text.size();) {
    size_t q = text.find('\n', p);
    if (q == std::string::npos) q = text.size();
    const std::string line = text.substr(p, q - p);
    p = q + 1;
    ++lineno;
    if (line.empty() || line[0] == '#') continue;
    if (after && std::atoi(line.c_str() + line.find('\t') + 1) < random_plies) continue;
    rec.clear();
    if (!feature_record(app, line, rec, err, after ? &gen : nullptr, deals, candidates) ||
        rec.size() != (size_t)bytes * (size_t)std::max(1, candidates)) {
      std::fprintf(stderr, "selfplay features: %s line %lld: %s\n", in.c_str(), lineno, err.c_str());
      ok = false;
      break;
    }
    ok = std::fwrite(rec.data(), 1, rec.size(), f) == rec.size();
    n += std::max(1, candidates);
  }
  if (f && std::fclose(f) != 0) ok = false;
  if (!ok) {
    std::fprintf(stderr, "selfplay features: %s not written\n", out.c_str());
    if (f) std::remove(out.c_str());  // never leave a file that looks whole but is not
    return 1;
  }
  std::fprintf(stderr, "selfplay features: %lld positions, %d bytes each\n", n, bytes);
  return 0;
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
    else if (k == "candidates") o.candidates = std::atoi(v.c_str());
    else if (k == "deals") o.deals = std::atoi(v.c_str());
    else if (k == "net") o.net = v;
    else return false;
  }
  if ((argc - 5) % 2) return false;
  return o.games > 0 && o.first >= 0 && o.sample >= 0 && o.random_plies >= 0 && o.topk >= 1 && o.threads >= 1 &&
         o.threads <= 256 && (o.candidates == 0 ? o.deals == 0 && o.net.empty() :
                                                  o.candidates >= 2 && o.candidates <= AMONG && o.deals >= 1);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc >= 2 && std::string(argv[1]) == "features") return features_main(argc, argv);
  Options o;
  if (!parse_args(argc, argv, o)) {
    std::fprintf(stderr,
                 "usage: selfplay LEXICON OUT GAMES SEED [first G] [sample K|all] [random P] [topk K] [threads T]\n"
                 "                [candidates M deals D [net FILE]]\n"
                 "       selfplay features LEXICON IN.tsv OUT.feat [after [deals K]]\n");
    return 2;
  }
  App app;
  if (!app.load_lexicon(o.lexicon, true)) return 1;
  std::string err;
  if (!o.net.empty() && (!app.nn.load(o.net, err) || !app.nn.after || app.nn.lexicon != app.lex.name)) {
    std::fprintf(stderr, "selfplay: %s\n", err.empty() ? "the net must judge positions after a move and know this word list" : err.c_str());
    return 1;
  }
  const std::string head = header(o, app);

  // Start a new file, or resume an existing one written with the same settings.
  std::string old, keep = head + "\n";
  long long start = o.first;
  if (read_file(o.out, old) && !old.empty()) {
    if (!resume_point(old, head, o.first, keep, start, err)) {
      std::fprintf(stderr, "selfplay: will not append to %s: %s\n", o.out.c_str(), err.c_str());
      return 3;
    }
    std::fprintf(stderr, "selfplay: resuming at game %lld\n", start);
  }
  FILE* f = open_out(o.out);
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
