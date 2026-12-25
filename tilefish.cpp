// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * =====================================================================================
 *   TILEFISH 2.1  -  a championship-style Scrabble(R) engine in one C++17 file
 * =====================================================================================
 *
 *  "Stockfish, but for tiles."  Everything lives in this single file: the lexicon
 *  compiler, move generator, evaluation, Monte-Carlo simulation, endgame and
 *  pre-endgame solvers, opponent-rack inference, self-play training, engine-vs-engine
 *  matches and an interactive terminal UI.  No dependencies beyond the C++ standard
 *  library.
 *
 *  BUILD
 *    Linux / macOS / WSL / MinGW:
 *        g++ -O3 -march=native -std=c++17 -pthread tilefish.cpp -o tilefish
 *    (clang++ works the same way.)
 *    Windows (Visual Studio "x64 Native Tools" prompt):
 *        cl /O2 /std:c++17 /EHsc tilefish.cpp
 *
 *  QUICK START
 *        ./tilefish                 (finds ENABLE.txt + trained data in the folder)
 *    then type `help`.  Highlights:
 *        play                      play a game against the engine
 *        review game.gcg 10        chess-style game review: every move vs the engine
 *        gcg game.gcg 14 / cgp ... set up a position;  go / sim / endgame / peg
 *        autoplay 1000 sim static  engine-vs-engine match with statistics
 *        train games=100000        self-play training for the loaded lexicon
 *        selftest                  correctness checks against brute force
 *    For GUIs, broadcast overlays and scripts: `tilefish --quiet`, then send
 *    commands on stdin (`cgp ...`, `go 10 json`, `isready`); answers are single lines
 *    (JSON for `go ... json`).
 *
 *  A LEXICON IS REQUIRED.  Any plain word list works (one word per line, extra
 *  columns such as definitions are ignored), and so does a binary .kwg lexicon as
 *  used by wolges, MAGPIE and Macondo.  Tournament play uses CSW (Collins, WESPA /
 *  world championship) or NWL (NASPA, North America).  Those lists are copyrighted,
 *  so they are not bundled: load your own copy with --lexicon, together with leave
 *  values for it (FILE.klv2 or FILE.leaves next to it is picked up automatically),
 *  or run `train` so the engine learns leave values for that exact dictionary.
 *
 *  HOW THE ENGINE THINKS  (chess analogies in brackets)
 *    1. Move generation   GADDAG (Gordon 1994) compiled into a compact node array
 *                         generates every legal play, exchange and pass.  The best
 *                         play alone (the inner loop of simulation) is found
 *                         best-first: every span of every anchor gets an upper
 *                         bound, spans are searched best bound first across the
 *                         board, and the words for each subset of the rack come
 *                         from anagram maps.   [movegen]
 *    2. Static equity     score + value(tiles kept) + end-of-game adjustments.
 *                         Leave values are *learned by self-play*, because face
 *                         values mis-price tiles (S and ? are worth far more than
 *                         their points, Q/V/U far less).   [evaluation function]
 *    3. Simulation        For the best candidates, sample the unseen tiles many
 *                         times, play the game forward a few turns and measure
 *                         both spread and WIN PROBABILITY.  Candidates that are
 *                         statistically beaten get pruned early (successive
 *                         elimination), so time goes to the moves that matter.
 *                         Common random numbers: every candidate sees the same
 *                         bags, so luck cancels out.   [search]
 *    4. Endgame           Bag empty = perfect information.  Negamax + alpha-beta,
 *                         iterative deepening, transposition table: exact
 *                         solutions.  Each side's plays are generated once and
 *                         filtered as tiles land; at the depth limit both sides
 *                         play greedily to the end.   [tablebase-like]
 *    5. Pre-endgame       One tile in the bag: every possible draw is enumerated,
 *                         each resulting endgame is valued by greedy play-outs,
 *                         and the leading candidates are searched deeper.
 *    6. Inference         The opponent's last play tells us about the tiles they
 *                         kept; the sampler weights their possible racks.
 *    7. Self-play         `train` plays thousands of games against itself and
 *                         re-learns leave values + the win model. [AlphaZero-ish]
 *
 *  LICENCE
 *    Copyright (C) 2026 the Tilefish authors.  Tilefish is free software: you can
 *    redistribute it and/or modify it under the terms of the GNU General Public
 *    License as published by the Free Software Foundation, either version 3 of the
 *    License, or (at your option) any later version.  It is distributed WITHOUT ANY
 *    WARRANTY; see the LICENSE file for details.
 *
 *  Scrabble is a registered trademark of Hasbro (North America) and Mattel
 *  (elsewhere).  This program is an independent implementation of the published
 *  algorithms; it contains no code from other engines.
 * =====================================================================================
 */

// The number of the release.  Program, page, SIU and .github/workflows/release.yml all take it from here (docs/HANDOVER.md, "How to make a release").
#define TILEFISH_VERSION "2.2.6"

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cctype>
#include <cstdarg>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iterator>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#if defined(_WIN32)
#include <io.h>
#else
#include <unistd.h>
#endif
#if defined(_MSC_VER)
#include <intrin.h>
// Every thread gets 8 MB of stack, as on Linux and macOS: the self-test needs more than Visual Studio's 1 MB.
#pragma comment(linker, "/STACK:8388608")
#endif
// 64-bit x86 gets a second version of the neural evaluator's inner loops (§8b), compiled for AVX2 and FMA
// whatever the compiler's options and used only where the processor has them.  Not with GCC on Windows, which
// may keep such registers on a stack that is not aligned for them (GCC bug 54412).
#if (defined(__SSE2__) || defined(_M_X64)) && !defined(_M_ARM64EC)
#include <emmintrin.h>
#define TILEFISH_SSE2
#endif
#if (defined(__x86_64__) || defined(_M_X64)) && !defined(_M_ARM64EC) && (!defined(__MINGW32__) || defined(__clang__))
#include <immintrin.h>
#if defined(_MSC_VER) && !defined(__clang__)
#define TILEFISH_AVX2
#else
#define TILEFISH_AVX2 __attribute__((target("avx2,fma")))
#endif
#endif

namespace tf {

using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using u64 = uint64_t;
using i16 = int16_t;

// =====================================================================================
// §1  Utilities: clock, random numbers, strings
// =====================================================================================

inline double steady_s() {
  using namespace std::chrono;
  return duration<double>(steady_clock::now().time_since_epoch()).count();
}

// The clock every search looks at.  A search told to stop (g_stopped: when, by steady_s; 0: it was not)
// sees it run a billion times as fast from then on, so that all its time limits are over at once.
inline std::atomic<double> g_stopped{0};
// work(0) to work(n - 1), side by side: the last of them on the thread that asks, each other one on a thread of its own.  If the system
// gives fewer threads than that, the thread that asks does the rest, one after another, and no thread is left running: a std::thread
// that is destroyed while it runs ends the program.
inline int g_most_threads = 1 << 30;  // for the self-test: the system gives no more at a time
template <class Work>
void side_by_side(int n, const Work& work) {
  std::vector<std::thread> given;
  given.reserve((size_t)std::max(0, n - 1));
  int k = 0;
  try {
    for (; k < n - 1; ++k) {
      if (k >= g_most_threads) throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again));
      given.emplace_back([&work, k] { work(k); });
    }
  } catch (const std::system_error&) {
  }
  for (; k < n; ++k) work(k);
  for (auto& t : given) t.join();
}

inline double now_s() {
  const double stopped = g_stopped.load(std::memory_order_relaxed), t = steady_s();
  return stopped > 0 && t > stopped ? t + (t - stopped) * 1e9 : t;  // never a time before the stop
}

inline u64 mix64(u64 z) {
  z += 0x9E3779B97F4A7C15ULL;
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
  return z ^ (z >> 31);
}

// xoshiro256** : fast, high quality, reproducible across platforms.
struct Rng {
  u64 s[4];
  explicit Rng(u64 seed = 0x243F6A8885A308D3ULL) { seed_with(seed); }
  void seed_with(u64 seed) {
    u64 x = seed;
    for (int i = 0; i < 4; ++i) {
      x = mix64(x + (u64)i);
      s[i] = x;
    }
    if (!(s[0] | s[1] | s[2] | s[3])) s[0] = 1;
  }
  static inline u64 rotl(u64 x, int k) { return (x << k) | (x >> (64 - k)); }
  inline u64 next() {
    const u64 result = rotl(s[1] * 5, 7) * 9;
    const u64 t = s[1] << 17;
    s[2] ^= s[0];
    s[3] ^= s[1];
    s[1] ^= s[2];
    s[0] ^= s[3];
    s[2] ^= t;
    s[3] = rotl(s[3], 45);
    return result;
  }
  // Uniform integer in [0, n).
  inline u32 below(u32 n) { return (u32)(((next() >> 32) * (u64)n) >> 32); }
  inline double uniform() { return (double)(next() >> 11) * (1.0 / 9007199254740992.0); }
};

// Index of the highest set bit (x != 0).
inline int highest_bit(uint32_t x) {
#if defined(_MSC_VER)
  unsigned long idx;
  _BitScanReverse(&idx, x);
  return (int)idx;
#else
  return 31 - __builtin_clz(x);
#endif
}

// Index of the lowest set bit (x != 0).
inline int lowest_bit64(u64 x) {
#if defined(_MSC_VER)
  unsigned long idx;
  _BitScanForward64(&idx, x);
  return (int)idx;
#else
  return __builtin_ctzll(x);
#endif
}

inline u64 time_seed() {
  return mix64((u64)std::chrono::high_resolution_clock::now().time_since_epoch().count());
}

inline std::string trim(const std::string& s) {
  size_t a = s.find_first_not_of(" \t\r\n");
  if (a == std::string::npos) return "";
  size_t b = s.find_last_not_of(" \t\r\n");
  return s.substr(a, b - a + 1);
}

inline std::vector<std::string> split_ws(const std::string& s) {
  std::vector<std::string> out;
  std::istringstream is(s);
  std::string t;
  while (is >> t) out.push_back(t);
  return out;
}

inline std::string to_upper(std::string s) {
  for (auto& c : s) c = (char)std::toupper((unsigned char)c);
  return s;
}

inline std::string to_lower(std::string s) {
  for (auto& c : s) c = (char)std::tolower((unsigned char)c);
  return s;
}

inline bool starts_with(const std::string& s, const std::string& p) {
  return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}

// Numbers from outside, kept in a range: what atoi gives for one that does not fit is undefined, and a
// limit that is not a number or without end would never be reached.
constexpr int MAX_THREADS = 256;
inline int to_int(const std::string& s, int lo = -1000000000, int hi = 1000000000) {
  const long long v = std::strtoll(s.c_str(), nullptr, 10);
  return v < lo ? lo : v > hi ? hi : (int)v;
}
inline double to_num(const std::string& s) {
  const double v = std::strtod(s.c_str(), nullptr);
  return std::isnan(v) ? 0 : std::clamp(v, -1e9, 1e9);
}

inline std::string fmt(const char* f, ...) {
  char buf[1024];
  va_list ap;
  va_start(ap, f);
  vsnprintf(buf, sizeof buf, f, ap);
  va_end(ap);
  return buf;
}

// Parses "key=value" style options ("iters=500", "plies=2").
inline std::map<std::string, std::string> parse_kv(const std::string& s, char sep = ',') {
  std::map<std::string, std::string> kv;
  std::string item;
  std::istringstream is(s);
  while (std::getline(is, item, sep)) {
    auto p = item.find('=');
    if (p == std::string::npos) kv[trim(item)] = "1";
    else kv[trim(item.substr(0, p))] = trim(item.substr(p + 1));
  }
  return kv;
}

// =====================================================================================
// §2  Tiles, alphabet and board geometry (standard English Scrabble)
// =====================================================================================

constexpr int N = 15;             // board is 15 x 15 = 225 squares
constexpr int NSQ = N * N;
constexpr int RACK_SIZE = 7;
constexpr int BINGO_BONUS = 50;   // using all 7 tiles
constexpr int NLET = 27;          // rack alphabet: 0 = blank '?', 1..26 = A..Z
constexpr int BLANK = 0;
constexpr u8 BLANK_BIT = 0x80;    // on the board, a blank is stored as letter | BLANK_BIT
constexpr int SEP = 0;            // GADDAG separator label (sorts before every letter)
constexpr u32 ALL_LETTERS = 0x7FFFFFEu;  // bits 1..26
constexpr int CENTER = 7 * N + 7;
constexpr int TOTAL_TILES = 100;
constexpr int MAX_UNSEEN = TOTAL_TILES - RACK_SIZE;

//                               ?  A  B  C  D  E   F  G  H  I  J  K  L  M  N  O  P  Q   R  S  T  U  V  W  X  Y  Z
constexpr int TILE_COUNT[NLET] = {2, 9, 2, 2, 4, 12, 2, 3, 2, 9, 1, 1, 4, 2, 6, 8, 2, 1, 6, 4, 6, 4, 2, 2, 1, 2, 1};
constexpr int TILE_SCORE[NLET] = {0, 1, 3, 3, 2, 1, 4, 2, 4, 1, 8, 5, 1, 3, 1, 1, 3, 10, 1, 1, 1, 1, 4, 4, 8, 4, 10};

inline bool is_vowel(int L) { return L == 1 || L == 5 || L == 9 || L == 15 || L == 21; }

inline char rack_char(int L) { return L == BLANK ? '?' : char('A' + L - 1); }
// '?' or '_' is a blank; letters are case-insensitive for racks.
inline int char_to_rack(char c) {
  if (c == '?' || c == '_') return BLANK;
  if (c >= 'A' && c <= 'Z') return c - 'A' + 1;
  if (c >= 'a' && c <= 'z') return c - 'a' + 1;
  return -1;
}
inline int tile_letter(u8 t) { return t & 31; }
inline bool tile_blank(u8 t) { return (t & BLANK_BIT) != 0; }
inline int tile_face(u8 t) { return (t & BLANK_BIT) ? 0 : TILE_SCORE[t & 31]; }
// Upper case = real tile, lower case = blank standing for that letter.
inline char tile_char(u8 t) {
  char c = char('A' + (t & 31) - 1);
  return (t & BLANK_BIT) ? char(c - 'A' + 'a') : c;
}
// Which rack tile a board tile consumes.
inline int tile_rack_code(u8 t) { return (t & BLANK_BIT) ? BLANK : (t & 31); }

// '=' triple word, '-' double word, '"' triple letter, '\'' double letter.
static const char* const LAYOUT[N] = {
    "=  '   =   '  =",
    " -   \"   \"   - ",
    "  -   ' '   -  ",
    "'  -   '   -  '",
    "    -     -    ",
    " \"   \"   \"   \" ",
    "  '   ' '   '  ",
    "=  '   -   '  =",
    "  '   ' '   '  ",
    " \"   \"   \"   \" ",
    "    -     -    ",
    "'  -   '   -  '",
    "  -   ' '   -  ",
    " -   \"   \"   - ",
    "=  '   =   '  =",
};

struct PremiumTable {
  u8 lm[NSQ];  // letter multiplier
  u8 wm[NSQ];  // word multiplier
  PremiumTable() {
    for (int r = 0; r < N; ++r)
      for (int c = 0; c < N; ++c) {
        const char ch = LAYOUT[r][c];
        const int s = r * N + c;
        lm[s] = 1;
        wm[s] = 1;
        if (ch == '\'') lm[s] = 2;
        else if (ch == '"') lm[s] = 3;
        else if (ch == '-') wm[s] = 2;
        else if (ch == '=') wm[s] = 3;
      }
  }
};
static const PremiumTable PREM;

inline std::string square_name(int r, int c) { return std::string(1, char('A' + c)) + std::to_string(r + 1); }

// A multiset of tiles (a rack, a leave, the bag, the unseen pool...).
struct Rack {
  int8_t c[NLET];
  int n;
  Rack() { clear(); }
  void clear() {
    std::memset(c, 0, sizeof c);
    n = 0;
  }
  void add(int L, int k = 1) {
    c[L] = (int8_t)(c[L] + k);
    n += k;
  }
  void sub(int L, int k = 1) {
    c[L] = (int8_t)(c[L] - k);
    n -= k;
  }
  int face() const {
    int s = 0;
    for (int L = 1; L < NLET; ++L) s += c[L] * TILE_SCORE[L];
    return s;
  }
  bool contains(const Rack& o) const {
    for (int L = 0; L < NLET; ++L)
      if (o.c[L] > c[L]) return false;
    return true;
  }
  void add_all(const Rack& o) {
    for (int L = 0; L < NLET; ++L) c[L] = (int8_t)(c[L] + o.c[L]);
    n += o.n;
  }
  void sub_all(const Rack& o) {
    for (int L = 0; L < NLET; ++L) c[L] = (int8_t)(c[L] - o.c[L]);
    n -= o.n;
  }
  // Letters in alphabetical order, blanks last ("AEINRST?").
  std::string str() const {
    std::string s;
    for (int L = 1; L < NLET; ++L)
      for (int k = 0; k < c[L]; ++k) s += rack_char(L);
    for (int k = 0; k < c[0]; ++k) s += '?';
    return s;
  }
  static bool parse(const std::string& s, Rack& r) {
    r.clear();
    for (char ch : s) {
      const int L = char_to_rack(ch);
      if (L < 0) return false;
      r.add(L);
    }
    return true;
  }
  bool operator==(const Rack& o) const { return n == o.n && std::memcmp(c, o.c, sizeof c) == 0; }
  bool operator!=(const Rack& o) const { return !(*this == o); }
  static Rack full_distribution() {
    Rack r;
    for (int L = 0; L < NLET; ++L) r.add(L, TILE_COUNT[L]);
    return r;
  }
};

}  // namespace tf
namespace tf {

// =====================================================================================
// §3  Lexicon: a minimised DAWG + GADDAG packed into one array of 32-bit arcs
// =====================================================================================
//
//  Every arc is one u32:
//      bits  0..21  index of the child's arc list (0 = no children)
//      bit   22     last arc of its sibling list
//      bit   23     "accepts": the path ending with this arc spells a complete entry
//      bits 24..31  label (0 = GADDAG separator, 1..26 = A..Z)
//  Sibling lists are sorted by label, so the separator (label 0) always comes first.
//
//  DAWG   : holds the words themselves; used to validate words and build cross-checks.
//  GADDAG : for a word w and each split point i (1..n) holds  reverse(w[0..i)) ^ w[i..n)
//           (the separator is omitted when the suffix is empty).  Starting from the
//           anchor square it lets the generator grow words leftwards, then turn right.
//
//  Both automata are built from sorted input with Daciuk et al.'s incremental
//  minimisation and share identical sub-structures.

// Which bags of letters spell a word, and which words: a multiset of letters has as its key the
// sum of a random 64-bit number per letter, so the key of a union is the sum of the keys.
//
// Least-significant-digit radix sort in 16-bit digits (digit(x, 0) the lowest): the same
// order as std::sort, in a few linear passes.  The lexicon's indexes sort millions of keys
// every time a word list loads, which std::sort made the slowest part of the load.
template <class T, class Digit>
inline void radix_sort(std::vector<T>& a, int ndigits, Digit digit) {
  std::vector<T> b(a.size());
  std::vector<u32> cnt((size_t)1 << 16);
  for (int d = 0; d < ndigits; ++d) {
    std::fill(cnt.begin(), cnt.end(), 0u);
    for (const T& x : a) cnt[digit(x, d)]++;
    if (a.empty() || cnt[digit(a[0], d)] == a.size()) continue;  // one value: nothing moves
    u32 sum = 0;
    for (u32& c : cnt) {
      const u32 t = c;
      c = sum;
      sum += t;
    }
    for (const T& x : a) b[cnt[digit(x, d)]++] = x;
    a.swap(b);
  }
}
inline void radix_sort(std::vector<std::pair<u64, u32>>& a) {  // by first, then second
  radix_sort(a, 6, [](const std::pair<u64, u32>& x, int d) {
    return d < 2 ? (x.second >> (16 * d)) & 0xFFFFu : (u32)(x.first >> (16 * (d - 2))) & 0xFFFFu;
  });
}

// A first look before a search in an AnagramMap: three bits in one 64-bit word for every key.  It says yes to
// a key that is not there about once in three hundred times, and never no to one that is.
class KeyFilter {
 public:
  void clear(size_t keys) {
    int bits = 10;
    while ((64ull << bits) < 16ull * keys) ++bits;
    shift_ = 64 - bits;
    t_.assign((size_t)1 << bits, 0);
  }
  void add(u64 key) { t_[(size_t)(key >> shift_)] |= bits_of(key); }
  inline bool has(u64 key) const {
    const u64 b = bits_of(key);
    return (t_[(size_t)(key >> shift_)] & b) == b;
  }

 private:
  std::vector<u64> t_;
  int shift_ = 64;
  static inline u64 bits_of(u64 key) { return 1ull << (key & 63) | 1ull << (key >> 6 & 63) | 1ull << (key >> 12 & 63); }
};

// Anagram map: letter-multiset key -> a run of n words, or of entries, from `at` on.  Keys go
// in in ascending order, so every slot a probe passes before reaching its key holds a
// smaller key: the first slot holding a key >= the one looked for decides.
class AnagramMap {
 public:
  void clear(size_t keys) {
    int bits = 10;
    while ((1ull << bits) < keys + keys / 2) ++bits;
    shift_ = 64 - bits;
    mask_ = (1u << bits) - 1;
    slots_.assign((size_t)1 << bits, Slot());  // empty slots hold the largest key
  }
  void add(u64 key, u32 at, u32 n) {
    u32 h = (u32)(key >> shift_);
    while (slots_[h].n) h = (h + 1) & mask_;
    slots_[h] = Slot{key, at, n};
  }
  // How many there are for `key`, and where they start.
  inline int find(u64 key, u32& at) const {
    for (u32 h = (u32)(key >> shift_);; h = (h + 1) & mask_) {
      const Slot& sl = slots_[h];
      if (sl.key < key) continue;
      at = sl.at;
      return sl.key == key ? (int)sl.n : 0;
    }
  }
  bool empty() const { return slots_.empty(); }

 private:
  struct Slot {
    u64 key = ~0ull;
    u32 at = 0, n = 0;
  };
  std::vector<Slot> slots_;
  int shift_ = 64;
  u32 mask_ = 0;
};

class Lexicon {
 public:
  std::vector<u32> nodes;
  u32 dawg_root = 0;    // index of the DAWG root arc list
  u32 gaddag_root = 0;  // index of the GADDAG root arc list
  size_t nwords = 0;
  std::string name;

  static constexpr u32 CHILD_MASK = 0x3FFFFFu;
  static constexpr u32 END_BIT = 1u << 22;
  static constexpr u32 ACCEPT_BIT = 1u << 23;
  static inline u32 child(u32 v) { return v & CHILD_MASK; }
  static inline bool is_end(u32 v) { return (v & END_BIT) != 0; }
  static inline bool accepts(u32 v) { return (v & ACCEPT_BIT) != 0; }
  static inline int label(u32 v) { return int(v >> 24); }

  bool loaded() const { return !nodes.empty(); }

  u64 lkey[NLET] = {0};  // letter L's random number
  // Word maps for anagram-based move generation (words of 2..15 letters), and the filters to ask
  // first: spell0 before amap0, spell1 before amap1.  Words of the same
  // letters lie side by side in wl_letters.  amap0: key -> the first of them there.  amap1, for
  // letters that spell a word together with a blank: key -> entries of wl_blank, each
  // a word's place in wl_letters | the blank's letter << 24.
  AnagramMap amap0, amap1;
  KeyFilter spell0, spell1;
  std::vector<u8> wl_letters;
  std::vector<u32> wl_blank;

  // The letters (as bits) that make a word between the np letters at w and the ns behind them.
  // Play-outs ask for the same ones again and again, so answers are kept, in one number each
  // that threads read and write whole: 38 bits that, with the entry's place, say for which letters
  // it is, and 26 for the answer.  (5 bits a letter, 0 for the gap: up to nine letters have a number
  // below 2^52, and multiplying by an odd number only moves those about.)
  u32 fits(const u8* w, int np, int ns) const {
    if (np + ns > 9 || !fits_) return find_fits(w, np, ns);
    u64 key = 0;
    for (int i = 0; i < np; ++i) key = key << 5 | w[i];
    key <<= 5;
    for (int i = np; i < np + ns; ++i) key = key << 5 | w[i];
    key = key * 0x9E3779B97F4A7C15ULL & ((1ull << 52) - 1);
    std::atomic<u64>& e = fits_[key >> 38];
    const u64 tag = key << 26, known = e.load(std::memory_order_relaxed);
    if ((known ^ tag) >> 26 == 0) return (u32)(known & 0x3FFFFFFu) << 1;
    const u32 letters = find_fits(w, np, ns);
    e.store(tag | letters >> 1, std::memory_order_relaxed);
    return letters;
  }

  // Index of the arc labelled L in the list starting at `list`, or 0.
  inline u32 find(u32 list, int L) const {
    if (!list) return 0;
    for (u32 i = list;; ++i) {
      const u32 v = nodes[i];
      const int t = label(v);
      if (t == L) return i;
      if (t > L || is_end(v)) return 0;
    }
  }

  // w holds letters 1..26.
  bool is_word(const u8* w, int len) const {
    if (len < 2) return false;
    u32 list = dawg_root, arc = 0;
    for (int i = 0; i < len; ++i) {
      arc = find(list, w[i] & 31);
      if (!arc) return false;
      list = child(nodes[arc]);
    }
    return accepts(nodes[arc]);
  }
  bool is_word(const std::string& s) const {
    u8 w[32];
    if (s.size() > 31) return false;
    for (size_t i = 0; i < s.size(); ++i) {
      const int L = char_to_rack(s[i]);
      if (L <= 0) return false;
      w[i] = (u8)L;
    }
    return is_word(w, (int)s.size());
  }

  // Reads a plain word list.  The first token of each line is the word; anything
  // after it (definitions, probabilities) is ignored.  Lines starting with '#' are
  // comments.  Words must consist of letters only and have 2..15 letters.
  bool load_word_list(const std::string& path, std::string& err) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
      err = "cannot open " + path;
      return false;
    }
    std::vector<std::string> words;
    std::string line;
    for (bool first = true; std::getline(in, line); first = false) {
      size_t a = first && line.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;  // the mark that some editors put before UTF-8
      while (a < line.size() && std::isspace((unsigned char)line[a])) ++a;
      if (a == line.size() || line[a] == '#') continue;
      size_t b = a;
      while (b < line.size() && !std::isspace((unsigned char)line[b]) && line[b] != ',' && line[b] != ';') ++b;
      std::string w;
      bool ok = true;
      for (size_t i = a; i < b; ++i) {
        const int L = char_to_rack(line[i]);
        if (L <= 0) {
          ok = false;
          break;
        }
        w += (char)L;
      }
      if (!ok || w.size() < 2 || w.size() > (size_t)N) continue;  // not a playable word
      words.push_back(std::move(w));
    }
    if (words.empty()) {
      err = "no usable words found in " + path;
      return false;
    }
    if (!build(words, err)) return false;
    name = base_name(path);
    return true;
  }

  // Builds from words encoded as bytes 1..26.  Sorts/deduplicates in place.
  bool build(std::vector<std::string>& words, std::string& err);

  // Loads a KWG (Kurnia Word Graph, the binary lexicon format of wolges, MAGPIE and
  // Macondo).  Its arcs use exactly our bit layout; arc 0 points at the DAWG root
  // and arc 1 at the GADDAG root.  Only the English alphabet (tiles 1..26) is
  // accepted.
  bool load_kwg(const std::string& path, std::string& err) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
      err = "cannot open " + path;
      return false;
    }
    std::ostringstream all;  // many times as fast as one character after another
    all << in.rdbuf();
    const std::string buf = all.str();
    if (buf.size() < 8 || buf.size() % 4) {
      err = "not a KWG file (size)";
      return false;
    }
    std::vector<u32> nd(buf.size() / 4);
    for (size_t i = 0; i < nd.size(); ++i) {
      const unsigned char* p = reinterpret_cast<const unsigned char*>(buf.data()) + 4 * i;
      nd[i] = (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
    }
    for (size_t i = 2; i < nd.size(); ++i)
      if (child(nd[i]) >= nd.size() || child(nd[i]) == 1 || label(nd[i]) > 26 ||
          (is_end(nd[i]) ? false : i + 1 == nd.size() || label(nd[i + 1]) <= label(nd[i]))) {
        err = "not an English KWG file (bad arc " + std::to_string(i) + ")";
        return false;
      }
    const u32 d = child(nd[0]), g = child(nd[1]);
    if (d < 2 || g < 2 || d >= nd.size() || g >= nd.size()) {
      err = "KWG without both a DAWG and a GADDAG";
      return false;
    }
    nodes = std::move(nd);
    dawg_root = d;
    gaddag_root = g;
    const auto read_words = [&] {
      std::vector<std::string> words;
      for_each_word([&](const std::string& w) {
        if (w.size() <= (size_t)N) words.push_back(w);  // KWGs may hold longer, unplayable words
      });
      nwords = words.size();
      build_word_maps(words);
    };
    if (!graphs_agree(read_words)) {
      nodes.clear();
      err = "damaged KWG file (its DAWG and its GADDAG do not hold the same words)";
      return false;
    }
    name = base_name(path);
    return true;
  }

  // Writes the graph as a KWG file, which load_kwg reads far faster than a word list is
  // built.  A graph built here keeps index 0 as the null list, so its arcs move up one
  // slot behind the two root arcs; a graph loaded from a KWG is written as it is.
  bool save_kwg(const std::string& path) const {
    if (nodes.empty() || nodes.size() + 1 > CHILD_MASK) return false;
    std::vector<u32> out;
    if (nodes[0] == 0) {
      out.reserve(nodes.size() + 1);
      out.push_back(END_BIT | (dawg_root + 1));
      out.push_back(END_BIT | (gaddag_root + 1));
      for (size_t i = 1; i < nodes.size(); ++i) out.push_back(child(nodes[i]) ? nodes[i] + 1 : nodes[i]);
    } else {
      out = nodes;
    }
    std::ofstream f(path, std::ios::binary);
    for (u32 x : out) {
      const unsigned char b[4] = {(unsigned char)x, (unsigned char)(x >> 8), (unsigned char)(x >> 16), (unsigned char)(x >> 24)};
      f.write((const char*)b, 4);
    }
    return (bool)f;
  }

  static std::string base_name(std::string base) {
    const size_t slash = base.find_last_of("/\\");
    if (slash != std::string::npos) base = base.substr(slash + 1);
    const size_t dot = base.find_last_of('.');
    if (dot != std::string::npos && dot > 0) base = base.substr(0, dot);
    return base;
  }

  // False if the words have more letters than the maps can number (2^24, a hundred times the largest list).
  bool build_word_maps(const std::vector<std::string>& words) {
    size_t letters = 0;
    for (const std::string& w : words) letters += w.size();
    if (letters >= (size_t)1 << 24) return false;
    fits_.reset(new std::atomic<u64>[(size_t)1 << 14]);
    for (size_t i = 0; i < (size_t)1 << 14; ++i) fits_[i].store(0, std::memory_order_relaxed);  // no letters have the number 0
    Rng r(0x5EED5EED1234ULL);
    for (int L = 0; L < NLET; ++L) lkey[L] = L ? r.next() : 0;
    std::vector<std::pair<u64, u32>> by_key;  // (key, word)
    by_key.reserve(words.size());
    for (size_t i = 0; i < words.size(); ++i) {
      if (words[i].size() > (size_t)N || words[i].size() < 2) continue;
      u64 k = 0;
      for (char ch : words[i]) k += lkey[(u8)ch];
      by_key.push_back({k, (u32)i});
    }
    const auto different = [](const std::vector<std::pair<u64, u32>>& a) {  // keys, which are sorted
      size_t n = 0;
      for (size_t i = 0; i < a.size(); ++i) n += !i || a[i].first != a[i - 1].first;
      return n;
    };
    radix_sort(by_key);
    amap0.clear(different(by_key));
    spell0.clear(different(by_key));
    wl_letters.clear();
    std::vector<std::pair<u64, u32>> blank;  // (key without one letter, the word's place | the letter << 24)
    blank.reserve(words.size() * 7);
    for (size_t i = 0; i < by_key.size();) {
      size_t j = i;
      const u32 at = (u32)wl_letters.size();
      for (; j < by_key.size() && by_key[j].first == by_key[i].first; ++j) {
        const std::string& w = words[by_key[j].second];
        const u32 here = (u32)wl_letters.size();
        u32 seen = 0;
        for (char ch : w) {
          wl_letters.push_back((u8)ch);
          if ((seen >> (u8)ch) & 1u) continue;
          seen |= 1u << (u8)ch;
          blank.push_back({by_key[i].first - lkey[(u8)ch], here | ((u32)(u8)ch << 24)});
        }
      }
      amap0.add(by_key[i].first, at, (u32)(j - i));
      spell0.add(by_key[i].first);
      i = j;
    }
    wl_letters.resize(wl_letters.size() + 16, 0);  // so that any word can be read as 16 letters
    radix_sort(blank);
    amap1.clear(different(blank));
    spell1.clear(different(blank));
    wl_blank.clear();
    wl_blank.reserve(blank.size());
    for (size_t i = 0; i < blank.size();) {
      size_t j = i;
      const u32 at = (u32)wl_blank.size();
      for (; j < blank.size() && blank[j].first == blank[i].first; ++j) wl_blank.push_back(blank[j].second);
      amap1.add(blank[i].first, at, (u32)(j - i));
      spell1.add(blank[i].first);
      i = j;
    }
    return true;
  }

  // Enumerates every word (DAWG order).  Used by self-tests.
  void for_each_word(const std::function<void(const std::string&)>& f) const {
    std::string cur;
    walk_words(dawg_root, cur, f);
  }

 private:
  std::unique_ptr<std::atomic<u64>[]> fits_;

  // A file can hold anything, and the searches follow its arcs without looking.  True if no path of a loaded
  // graph runs in a circle or grows without end, and the GADDAG holds the words of the DAWG and no others: a
  // damaged file then gives an error, never a play that is not a word.
  //
  // For the comparison a letter is a 2x2 matrix of arbitrary numbers modulo a prime and a word the product of
  // its letters' matrices, between two vectors.  The sum over all words needs one visit to each list, also in
  // the GADDAG, where a word is spelt from each of its letters back to its first and then on from there.  Two
  // different sets of words have the same sum about once in a hundred million times.
  //
  // The GADDAG is four fifths of the file: it is looked at on a second thread while this one does the caller's
  // work with the DAWG, which has been found in order by then.  (The page's engine does one after the other.)
  template <class Work>
  bool graphs_agree(Work&& with_dawg) const {
    constexpr u64 P = 2147483647;
    constexpr u32 MOST = 1u << 24;  // letters of all words, as in build_word_maps
    constexpr int LONGEST = 40;
    u64 mat[27][4], u[2], v[2], x = 1;
    const auto any = [&] { return x = x * 48271 % P; };
    for (auto& of_letter : mat)
      for (u64& m : of_letter) m = any();
    for (int i = 0; i < 2; ++i) u[i] = any(), v[i] = any();

    // What the strings of a list add up to.  Forwards: their products with v, and those times their lengths.
    // Backwards, before the separator: u and the letters up to here on the left, those after it and v on the right.
    struct Sums { u32 sum[4] = {0, 0, 0, 0}, words = 0, letters = 0; int depth = 0; };
    std::vector<Sums> sums(2);
    sums.reserve(2 + (size_t)std::count_if(nodes.begin(), nodes.end(), [](u32 n) { return is_end(n); }));
    std::vector<u32> at[2] = {std::vector<u32>(nodes.size()), std::vector<u32>(nodes.size())};  // 0: not seen, 1: being worked out
    const auto visit = [&](auto&& self, u32 list, bool back, int level) -> bool {
      if (at[back][list] > 1) return true;
      if (at[back][list] == 1 || level > LONGEST) return false;
      at[back][list] = 1;
      Sums t;
      u64 sum[4] = {0, 0, 0, 0};
      for (u32 i = list;; ++i) {
        const u32 to = child(nodes[i]);
        const u64 ends = accepts(nodes[i]) ? 1 : 0;
        const bool sep = label(nodes[i]) == SEP;
        if ((!to && !ends) || (sep && (!back || ends)) || (level == 0 && (sep || ends))) return false;
        if (to && !self(self, to, back && !sep, level + 1)) return false;
        const Sums below = to ? sums[at[back && !sep][to]] : Sums();
        const u32* s = below.sum;
        const u64* m = mat[label(nodes[i])];
        if (sep) {
          for (int k = 0; k < 4; ++k) sum[k] += u[k / 2] * s[k % 2] % P;
        } else if (back) {
          for (int k = 0; k < 2; ++k) {
            const u64 a = (s[k] + ends * (u[0] * v[k] % P)) % P, b = (s[2 + k] + ends * (u[1] * v[k] % P)) % P;
            sum[k] += (a * m[0] + b * m[2]) % P;
            sum[2 + k] += (a * m[1] + b * m[3]) % P;
          }
        } else {
          const u64 a = (s[0] + ends * v[0]) % P, b = (s[1] + ends * v[1]) % P, c = (s[2] + a) % P, d = (s[3] + b) % P;
          sum[0] += (m[0] * a + m[1] * b) % P;
          sum[1] += (m[2] * a + m[3] * b) % P;
          sum[2] += (m[0] * c + m[1] * d) % P;
          sum[3] += (m[2] * c + m[3] * d) % P;
        }
        t.words = std::min(MOST, t.words + below.words + (u32)ends);
        t.letters = std::min(MOST, t.letters + below.letters + below.words + (u32)ends);
        t.depth = std::max(t.depth, 1 + below.depth);
        if (is_end(nodes[i])) break;
      }
      for (int k = 0; k < 4; ++k) t.sum[k] = (u32)(sum[k] % P);
      at[back][list] = (u32)sums.size();
      sums.push_back(t);
      return t.depth <= LONGEST;
    };
    if (!visit(visit, dawg_root, false, 0)) return false;
    const Sums d = sums[at[0][dawg_root]];
    if (d.letters >= MOST) return false;
    bool same = false;
    const auto look = [&] {
      if (!visit(visit, gaddag_root, true, 0)) return;
      const Sums& g = sums[at[1][gaddag_root]];
      same = g.words == d.letters && (u[0] * d.sum[2] + u[1] * d.sum[3]) % P == ((u64)g.sum[0] + g.sum[3]) % P;
    };
#ifdef __EMSCRIPTEN__
    look();
    if (same) with_dawg();
#else
    side_by_side(2, [&](int k) { k ? with_dawg() : look(); });
#endif
    return same;
  }

  u32 find_fits(const u8* w, int np, int ns) const {
    u32 list = dawg_root;
    for (int i = 0; i < np; ++i) {
      const u32 a = find(list, w[i]);
      if (!a) return 0;
      list = child(nodes[a]);
    }
    u32 letters = 0;
    for (u32 i = list; i; ++i) {
      const u32 v = nodes[i];
      u32 a = i;
      for (int k = np; a && k < np + ns; ++k) a = find(child(nodes[a]), w[k]);
      if (a && accepts(nodes[a])) letters |= 1u << label(v);
      if (is_end(v)) break;
    }
    return letters & ALL_LETTERS;
  }
  void walk_words(u32 list, std::string& cur, const std::function<void(const std::string&)>& f) const {
    if (!list) return;
    for (u32 i = list;; ++i) {
      const u32 v = nodes[i];
      cur.push_back((char)label(v));
      if (accepts(v)) f(cur);
      walk_words(child(v), cur, f);
      cur.pop_back();
      if (is_end(v)) break;
    }
  }
};

// Incremental construction of a minimal acyclic automaton from sorted strings
// (Daciuk, Mihov, Watson & Watson 2000).
class LexBuilder {
 public:
  struct State {
    std::vector<std::pair<u8, int>> arcs;
    bool fin = false;
  };
  std::vector<State> st;

  LexBuilder() : reg_(1 << 16, Hash{this}, Eq{this}) {}
  LexBuilder(const LexBuilder&) = delete;
  LexBuilder& operator=(const LexBuilder&) = delete;

  int new_state() {
    if (!free_.empty()) {
      const int id = free_.back();
      free_.pop_back();
      st[id].arcs.clear();
      st[id].fin = false;
      return id;
    }
    st.emplace_back();
    return (int)st.size() - 1;
  }

  void add(int root, const u8* w, int len) {
    int s = root, i = 0;
    while (i < len && !st[s].arcs.empty() && st[s].arcs.back().first == w[i]) {
      s = st[s].arcs.back().second;
      ++i;
    }
    if (!st[s].arcs.empty()) replace_or_register(s);
    for (; i < len; ++i) {
      const int ns = new_state();
      st[s].arcs.push_back({w[i], ns});
      s = ns;
    }
    st[s].fin = true;
  }

  void finish(int root) {
    if (!st[root].arcs.empty()) replace_or_register(root);
  }

 private:
  struct Hash {
    const LexBuilder* b;
    size_t operator()(int id) const {
      const State& s = b->st[id];
      u64 h = s.fin ? 0x9E3779B97F4A7C15ULL : 0x632BE59BD9B4E019ULL;
      for (const auto& a : s.arcs) h = mix64(h ^ ((u64)a.first << 40) ^ (u64)(u32)a.second);
      return (size_t)h;
    }
  };
  struct Eq {
    const LexBuilder* b;
    bool operator()(int x, int y) const { return b->st[x].fin == b->st[y].fin && b->st[x].arcs == b->st[y].arcs; }
  };
  std::unordered_set<int, Hash, Eq> reg_;
  std::vector<int> free_;

  void replace_or_register(int s) {
    const int ch = st[s].arcs.back().second;
    if (!st[ch].arcs.empty()) replace_or_register(ch);
    auto it = reg_.find(ch);
    if (it != reg_.end()) {
      st[s].arcs.back().second = *it;
      st[ch].arcs.clear();
      st[ch].arcs.shrink_to_fit();
      free_.push_back(ch);
    } else {
      reg_.insert(ch);
    }
  }
};

inline bool Lexicon::build(std::vector<std::string>& words, std::string& err) {
  std::sort(words.begin(), words.end());
  words.erase(std::unique(words.begin(), words.end()), words.end());
  nwords = words.size();
  if (!nwords) {
    err = "empty lexicon";
    return false;
  }
  std::unique_ptr<LexBuilder> B(new LexBuilder());
  const int droot = B->new_state();
  const int groot = B->new_state();
  for (const auto& w : words) B->add(droot, (const u8*)w.data(), (int)w.size());
  B->finish(droot);

  {
    std::vector<std::string> g;
    size_t total = 0;
    for (const auto& w : words) total += w.size();
    g.reserve(total);
    for (const auto& w : words) {
      const int n = (int)w.size();
      for (int i = 1; i <= n; ++i) {
        std::string s;
        s.reserve(n + 1);
        for (int k = i - 1; k >= 0; --k) s += w[k];
        if (i < n) {
          s += (char)SEP;
          s.append(w, i, n - i);
        }
        g.push_back(std::move(s));
      }
    }
    std::sort(g.begin(), g.end());
    g.erase(std::unique(g.begin(), g.end()), g.end());
    for (const auto& s : g) B->add(groot, (const u8*)s.data(), (int)s.size());
    B->finish(groot);
  }

  nodes.assign(1, 0u);  // index 0 is the null list
  std::vector<u32> memo(B->st.size(), UINT32_MAX);
  std::unordered_map<std::string, u32> seen;
  bool overflow = false;
  std::function<u32(int)> emit = [&](int s) -> u32 {
    if (B->st[s].arcs.empty()) return 0;
    if (memo[s] != UINT32_MAX) return memo[s];
    const size_t k = B->st[s].arcs.size();
    std::vector<u32> packed(k);
    for (size_t i = 0; i < k; ++i) {
      const int t = B->st[s].arcs[i].second;
      const u32 ch = emit(t);
      packed[i] = ((u32)B->st[s].arcs[i].first << 24) | (B->st[t].fin ? ACCEPT_BIT : 0u) | ch;
    }
    packed.back() |= END_BIT;
    std::string key((const char*)packed.data(), packed.size() * sizeof(u32));
    auto it = seen.find(key);
    u32 idx;
    if (it != seen.end()) {
      idx = it->second;
    } else {
      idx = (u32)nodes.size();
      if (idx + k > CHILD_MASK) overflow = true;
      nodes.insert(nodes.end(), packed.begin(), packed.end());
      seen.emplace(std::move(key), idx);
    }
    memo[s] = idx;
    return idx;
  };
  dawg_root = emit(droot);
  gaddag_root = emit(groot);
  if (overflow) {
    nodes.clear();
    err = "lexicon too large for the 22-bit node format";
    return false;
  }
  if (!build_word_maps(words)) {
    nodes.clear();
    err = "too many words";
    return false;
  }
  return true;
}

}  // namespace tf
namespace tf {

// =====================================================================================
// §4  Moves
// =====================================================================================

enum MoveType : u8 { MT_PLACE = 0, MT_EXCHANGE = 1, MT_PASS = 2 };

struct Move {
  u8 type = MT_PASS;
  u8 row = 0, col = 0;  // first square of the main word
  u8 dir = 0;           // 0 = across, 1 = down
  u8 len = 0;           // PLACE: squares spanned by the main word; EXCHANGE: tiles exchanged
  u8 ntiles = 0;        // tiles taken from the rack
  u8 tiles[N];          // PLACE: 0 = existing tile played through, else letter (|BLANK_BIT)
                        // EXCHANGE: rack codes (0 = blank)
  i16 score = 0;
  float equity = 0;

  Move() { std::memset(tiles, 0, sizeof tiles); }
  bool is_place() const { return type == MT_PLACE; }
  bool is_pass() const { return type == MT_PASS; }
  bool is_exchange() const { return type == MT_EXCHANGE; }
  int square(int i) const { return dir == 0 ? row * N + col + i : (row + i) * N + col; }

  // Tiles this move removes from the rack.
  Rack used() const {
    Rack r;
    if (type == MT_PLACE) {
      for (int i = 0; i < len; ++i)
        if (tiles[i]) r.add(tile_rack_code(tiles[i]));
    } else if (type == MT_EXCHANGE) {
      for (int i = 0; i < len; ++i) r.add(tiles[i]);
    }
    return r;
  }
  int played_face() const {
    int s = 0;
    if (type == MT_PLACE)
      for (int i = 0; i < len; ++i)
        if (tiles[i]) s += tile_face(tiles[i]);
    return s;
  }
  u32 hash() const {
    u64 h = mix64(((u64)type << 32) | ((u64)row << 24) | ((u64)col << 16) | ((u64)dir << 8) | len);
    for (int i = 0; i < len; ++i) h = mix64(h ^ tiles[i]);
    return (u32)(h ^ (h >> 32));
  }
  bool same_as(const Move& o) const {
    if (type != o.type) return false;
    if (type == MT_PASS) return true;
    if (type == MT_EXCHANGE) return used() == o.used();
    return row == o.row && col == o.col && dir == o.dir && len == o.len && std::memcmp(tiles, o.tiles, len) == 0;
  }
};

// =====================================================================================
// §5  Board with cross-checks
// =====================================================================================
//
//  xchk[d][s] : for an empty square s, the letters that may be placed there by a play in
//               direction d (d = 0 across, 1 down) without forming an invalid word in the
//               perpendicular direction.
//  xsc[d][s]  : face value of the perpendicular tiles touching s, or -1 when a tile placed
//               at s forms no perpendicular word.
//  look[d][k] : a number for all that a play along row k (d = 0) or column k (d = 1) depends on, the
//               line's tiles, xchk[d] and xsc[d]: a 64-bit sum over its squares, so two lines with
//               the same number are the same line.  It is what the best-play search knows a line by.

struct Board {
  u8 sq[NSQ];
  u32 xchk[2][NSQ];
  i16 xsc[2][NSQ];
  u64 look[2][N];
  int count = 0;

  Board() { clear(); }
  // Square s's share of look[d]: different for every direction, square, tile, set of letters and score.
  u64 share(int d, int s) const {
    return mix64((u64)xchk[d][s] | (u64)sq[s] << 27 | (u64)(u16)(xsc[d][s] + 1) << 35 | (u64)s << 51 | (u64)d << 59);
  }
  void look_again() {  // all of look, from the squares
    std::memset(look, 0, sizeof look);
    for (int s = 0; s < NSQ; ++s) {
      look[0][s / N] += share(0, s);
      look[1][s % N] += share(1, s);
    }
  }
  void clear() {
    std::memset(sq, 0, sizeof sq);
    for (int d = 0; d < 2; ++d)
      for (int s = 0; s < NSQ; ++s) {
        xchk[d][s] = ALL_LETTERS;
        xsc[d][s] = -1;
      }
    count = 0;
    struct Looks {
      u64 of[2][N];
    };
    static const Looks empty = [this] {
      look_again();
      Looks l;
      std::memcpy(l.of, look, sizeof look);
      return l;
    }();
    std::memcpy(look, empty.of, sizeof look);
  }
  bool empty() const { return count == 0; }
  u8 at(int r, int c) const { return sq[r * N + c]; }

  bool has_neighbor(int s) const {
    const int r = s / N, c = s % N;
    return (r > 0 && sq[s - N]) || (r < N - 1 && sq[s + N]) || (c > 0 && sq[s - 1]) || (c < N - 1 && sq[s + 1]);
  }

  // Sets what a play in direction d finds on square s.
  void set_xchk(int d, int s, u32 letters, int score) {
    if (xchk[d][s] == letters && xsc[d][s] == score) return;
    u64& line = look[d][d == 0 ? s / N : s % N];
    line -= share(d, s);
    xchk[d][s] = letters;
    xsc[d][s] = (i16)score;
    line += share(d, s);
  }
  void compute_xchk(const Lexicon& lex, int s, int d) {
    if (sq[s]) {
      set_xchk(d, s, 0, -1);
      return;
    }
    // Across plays (d = 0) make their cross words down the column.
    const int step = d == 0 ? N : 1, at = d == 0 ? s / N : s % N;
    int first = at, last = at;  // of the squares in the column (or row) that the cross word covers
    while (first > 0 && sq[s - (at - first + 1) * step]) --first;
    while (last < N - 1 && sq[s + (last - at + 1) * step]) ++last;
    if (first == last) {
      set_xchk(d, s, ALL_LETTERS, -1);
      return;
    }
    u8 w[N];
    int n = 0, score = 0;
    for (int i = first; i <= last; ++i) {
      if (i == at) continue;
      const u8 t = sq[s + (i - at) * step];
      w[n++] = t & 31;
      score += tile_face(t);
    }
    set_xchk(d, s, lex.fits(w, at - first, last - at), score);
  }

  void recompute_all(const Lexicon& lex) {  // for a board whose tiles were set by hand
    count = 0;
    for (int s = 0; s < NSQ; ++s) {
      if (sq[s]) ++count;
      compute_xchk(lex, s, 0);
      compute_xchk(lex, s, 1);
    }
    look_again();
  }

  // Places a PLACE move and incrementally refreshes the affected cross-checks.
  void place(const Lexicon& lex, const Move& m) {
    if (m.type != MT_PLACE) return;
    const int d = m.dir;
    for (int i = 0; i < m.len; ++i)
      if (m.tiles[i]) {
        const int s = m.square(i);
        u64 &row = look[0][s / N], &col = look[1][s % N];
        row -= share(0, s);
        col -= share(1, s);
        sq[s] = m.tiles[i];
        ++count;
        xchk[0][s] = xchk[1][s] = 0;
        xsc[0][s] = xsc[1][s] = -1;
        row += share(0, s);
        col += share(1, s);
      }
    // Squares just before / after the main word: their cross-word (along d) changed.
    const int first = m.square(0), last = m.square(m.len - 1);
    const int fr = first / N, fc = first % N, lr = last / N, lc = last % N;
    if (d == 0) {
      if (fc > 0) compute_xchk(lex, first - 1, 1);
      if (lc < N - 1) compute_xchk(lex, last + 1, 1);
    } else {
      if (fr > 0) compute_xchk(lex, first - N, 0);
      if (lr < N - 1) compute_xchk(lex, last + N, 0);
    }
    // For every new tile: the ends of its perpendicular run.
    for (int i = 0; i < m.len; ++i) {
      if (!m.tiles[i]) continue;
      const int s = m.square(i);
      const int r = s / N, c = s % N;
      if (d == 0) {  // perpendicular = vertical
        int rr = r;
        while (rr > 0 && sq[(rr - 1) * N + c]) --rr;
        if (rr > 0) compute_xchk(lex, (rr - 1) * N + c, 0);
        rr = r;
        while (rr < N - 1 && sq[(rr + 1) * N + c]) ++rr;
        if (rr < N - 1) compute_xchk(lex, (rr + 1) * N + c, 0);
      } else {  // perpendicular = horizontal
        int cc = c;
        while (cc > 0 && sq[r * N + cc - 1]) --cc;
        if (cc > 0) compute_xchk(lex, r * N + cc - 1, 1);
        cc = c;
        while (cc < N - 1 && sq[r * N + cc + 1]) ++cc;
        if (cc < N - 1) compute_xchk(lex, r * N + cc + 1, 1);
      }
    }
  }

  Rack tiles_on_board() const {
    Rack r;
    for (int s = 0; s < NSQ; ++s)
      if (sq[s]) r.add(tile_rack_code(sq[s]));
    return r;
  }

  std::string ascii(bool color = false) const {
    std::ostringstream o;
    o << "     A B C D E F G H I J K L M N O\n";
    o << "   +-------------------------------+\n";
    for (int r = 0; r < N; ++r) {
      o << std::setw(2) << (r + 1) << " | ";
      for (int c = 0; c < N; ++c) {
        const u8 t = sq[r * N + c];
        if (t) {
          if (color) o << (tile_blank(t) ? "\x1b[1;35m" : "\x1b[1m") << tile_char(t) << "\x1b[0m";
          else o << tile_char(t);
        } else {
          const char p = LAYOUT[r][c];
          char shown = '.';
          if (p == '=') shown = '=';
          else if (p == '-') shown = '-';
          else if (p == '"') shown = '"';
          else if (p == '\'') shown = '\'';
          if (r * N + c == CENTER) shown = '*';
          if (color) o << "\x1b[2m" << shown << "\x1b[0m";
          else o << shown;
        }
        o << (c < N - 1 ? " " : "");
      }
      o << " | " << (r + 1) << "\n";
    }
    o << "   +-------------------------------+\n";
    o << "     A B C D E F G H I J K L M N O\n";
    return o.str();
  }
};

// =====================================================================================
// §6  Notation: printing, parsing, independent scoring and validation
// =====================================================================================
//
//  Standard notation: "8D WORD" = row 8, column D, across.  "D8 WORD" = column D, row 8,
//  down.  Lower-case letters are blanks.  Tiles already on the board are written in
//  parentheses "WO(R)D" or as dots "WO.D".  Exchanges: "exch ABC" or "-ABC".  Pass: "pass".

inline std::string move_coord(const Move& m) {
  if (m.dir == 0) return std::to_string(m.row + 1) + char('A' + m.col);
  return std::string(1, char('A' + m.col)) + std::to_string(m.row + 1);
}

inline std::string move_word(const Board& b, const Move& m) {
  std::string s;
  bool open = false;
  for (int i = 0; i < m.len; ++i) {
    if (m.tiles[i]) {
      if (open) {
        s += ')';
        open = false;
      }
      s += tile_char(m.tiles[i]);
    } else {
      if (!open) {
        s += '(';
        open = true;
      }
      s += tile_char(b.sq[m.square(i)]);
    }
  }
  if (open) s += ')';
  return s;
}

// GCG-style word: played-through tiles as '.'.
inline std::string move_word_dots(const Move& m) {
  std::string s;
  for (int i = 0; i < m.len; ++i) s += m.tiles[i] ? tile_char(m.tiles[i]) : '.';
  return s;
}

inline std::string move_str(const Board& b, const Move& m) {
  if (m.type == MT_PASS) return "pass";
  if (m.type == MT_EXCHANGE) return "exch " + m.used().str();
  return move_coord(m) + " " + move_word(b, m);
}
// A line of moves from a position (an endgame's principal variation), each written on the
// board as it stands when it is played.
inline std::vector<std::string> line_str(const Lexicon& lex, Board b, const std::vector<Move>& line) {
  std::vector<std::string> out;
  for (const Move& m : line) {
    out.push_back(move_str(b, m));
    if (m.type == MT_PLACE) b.place(lex, m);
  }
  return out;
}

inline bool parse_coord(const std::string& tok, int& row, int& col, int& dir) {
  if (tok.empty()) return false;
  std::string t = to_upper(tok);
  if (std::isdigit((unsigned char)t[0])) {
    size_t i = 0;
    int r = 0;
    while (i < t.size() && std::isdigit((unsigned char)t[i])) r = std::min(r * 10 + (t[i++] - '0'), N + 1);
    if (i + 1 != t.size() || t[i] < 'A' || t[i] > 'O') return false;
    row = r - 1;
    col = t[i] - 'A';
    dir = 0;
  } else {
    if (t[0] < 'A' || t[0] > 'O' || t.size() < 2) return false;
    int r = 0;
    for (size_t i = 1; i < t.size(); ++i) {
      if (!std::isdigit((unsigned char)t[i])) return false;
      r = std::min(r * 10 + (t[i] - '0'), N + 1);
    }
    col = t[0] - 'A';
    row = r - 1;
    dir = 1;
  }
  return row >= 0 && row < N && col >= 0 && col < N;
}

inline bool parse_move(const Board& b, const std::string& text, Move& m, std::string& err) {
  m = Move();
  std::vector<std::string> tok = split_ws(text);
  if (tok.empty()) {
    err = "empty move";
    return false;
  }
  std::string t0 = to_lower(tok[0]);
  if (t0 == "pass" || (t0 == "-" && tok.size() == 1)) {
    m.type = MT_PASS;
    return true;
  }
  std::string exch;
  if (t0 == "exch" || t0 == "exchange" || t0 == "x" || t0 == "swap" || t0 == "-") {
    if (tok.size() < 2) {
      err = "exchange needs tiles, e.g. exch QVU";
      return false;
    }
    exch = tok[1];
  } else if (t0.size() > 1 && t0[0] == '-') {
    exch = tok[0].substr(1);
  }
  if (!exch.empty()) {
    if (exch.size() > (size_t)RACK_SIZE) {
      err = "too many tiles to exchange";
      return false;
    }
    m.type = MT_EXCHANGE;
    m.len = 0;
    for (char ch : exch) {
      const int L = char_to_rack(ch);
      if (L < 0) {
        err = std::string("bad tile '") + ch + "'";
        return false;
      }
      m.tiles[m.len++] = (u8)L;
    }
    m.ntiles = m.len;
    return true;
  }
  if (tok.size() < 2) {
    err = "expected e.g. '8D WORD', 'D8 WORD', 'exch ABC' or 'pass'";
    return false;
  }
  int row, col, dir;
  if (!parse_coord(tok[0], row, col, dir)) {
    err = "bad coordinate '" + tok[0] + "' (use 8D for across, D8 for down)";
    return false;
  }
  const std::string& w = tok[1];
  std::vector<std::pair<char, bool>> letters;  // (char, forced-through)
  bool paren = false;
  for (char ch : w) {
    if (ch == '(') {
      paren = true;
      continue;
    }
    if (ch == ')') {
      paren = false;
      continue;
    }
    letters.push_back({ch, paren});
  }
  if (letters.empty() || (int)letters.size() > N) {
    err = "bad word";
    return false;
  }
  m.type = MT_PLACE;
  m.row = (u8)row;
  m.col = (u8)col;
  m.dir = (u8)dir;
  m.len = (u8)letters.size();
  const int end_r = dir == 0 ? row : row + m.len - 1;
  const int end_c = dir == 0 ? col + m.len - 1 : col;
  if (end_r >= N || end_c >= N) {
    err = "word runs off the board";
    return false;
  }
  for (int i = 0; i < m.len; ++i) {
    const int s = m.square(i);
    const char ch = letters[i].first;
    const u8 on = b.sq[s];
    if (ch == '.' || letters[i].second) {
      if (!on) {
        err = "square " + square_name(s / N, s % N) + " is empty but marked as played-through";
        return false;
      }
      if (ch != '.' && std::toupper((unsigned char)ch) != std::toupper((unsigned char)tile_char(on))) {
        err = "letter mismatch at " + square_name(s / N, s % N);
        return false;
      }
      m.tiles[i] = 0;
      continue;
    }
    int L = char_to_rack(ch);
    if (L <= 0) {
      err = std::string("bad letter '") + ch + "' (use lower case for blanks)";
      return false;
    }
    if (on) {
      if (tile_letter(on) != L) {
        err = "square " + square_name(s / N, s % N) + " already holds " + std::string(1, tile_char(on));
        return false;
      }
      m.tiles[i] = 0;
      continue;
    }
    m.tiles[i] = (u8)(std::islower((unsigned char)ch) ? (L | BLANK_BIT) : L);
    m.ntiles++;
  }
  if (!m.ntiles) {
    err = "the move places no tiles";
    return false;
  }
  const int first = m.square(0), last = m.square(m.len - 1);
  const int before = dir == 0 ? (col > 0 ? first - 1 : -1) : (row > 0 ? first - N : -1);
  const int after = dir == 0 ? (end_c < N - 1 ? last + 1 : -1) : (end_r < N - 1 ? last + N : -1);
  if ((before >= 0 && b.sq[before]) || (after >= 0 && b.sq[after])) {
    err = "the word must include the tiles touching both of its ends";
    return false;
  }
  return true;
}

// Scores a PLACE move from scratch (independent of the move generator).
inline int score_move(const Board& b, const Move& m) {
  if (m.type != MT_PLACE) return 0;
  int main_sum = 0, wmul = 1, cross = 0;
  for (int i = 0; i < m.len; ++i) {
    const int s = m.square(i);
    if (!m.tiles[i]) {
      main_sum += tile_face(b.sq[s]);
      continue;
    }
    const int ls = tile_face(m.tiles[i]) * PREM.lm[s];
    main_sum += ls;
    wmul *= PREM.wm[s];
    const int r = s / N, c = s % N;
    const int dr = m.dir == 0 ? 1 : 0, dc = m.dir == 0 ? 0 : 1;
    int sum = 0;
    bool any = false;
    for (int rr = r - dr, cc = c - dc; rr >= 0 && cc >= 0 && b.sq[rr * N + cc]; rr -= dr, cc -= dc) {
      sum += tile_face(b.sq[rr * N + cc]);
      any = true;
    }
    for (int rr = r + dr, cc = c + dc; rr < N && cc < N && b.sq[rr * N + cc]; rr += dr, cc += dc) {
      sum += tile_face(b.sq[rr * N + cc]);
      any = true;
    }
    if (any) cross += (sum + ls) * PREM.wm[s];
  }
  return main_sum * wmul + cross + (m.ntiles == RACK_SIZE ? BINGO_BONUS : 0);
}

// Full legality check of a PLACE move against the lexicon (independent of cross-checks).
inline bool validate_move(const Lexicon& lex, const Board& b, const Move& m, std::string& err,
                          std::vector<std::string>* words = nullptr) {
  if (m.type != MT_PLACE) return true;
  if (m.ntiles < 1 || m.len < 1) {
    err = "no tiles placed";
    return false;
  }
  bool touches = false, covers_center = false;
  for (int i = 0; i < m.len; ++i) {
    const int s = m.square(i);
    if (m.tiles[i]) {
      if (b.sq[s]) {
        err = "square occupied";
        return false;
      }
      if (s == CENTER) covers_center = true;
      if (b.has_neighbor(s)) touches = true;
    } else if (!b.sq[s]) {
      err = "played-through square is empty";
      return false;
    }
  }
  if (b.empty() ? !covers_center : !touches) {
    err = b.empty() ? "the first play must cover the centre square" : "the play is not connected";
    return false;
  }
  // Main word = maximal run through the placed tiles.
  Board nb = b;
  for (int i = 0; i < m.len; ++i)
    if (m.tiles[i]) nb.sq[m.square(i)] = m.tiles[i];
  auto run_word = [&](int s, int d, std::string& out) {
    const int step = d == 0 ? 1 : N;
    int a = s;
    while (true) {
      const int r = a / N, c = a % N;
      const bool can = d == 0 ? c > 0 : r > 0;
      if (can && nb.sq[a - step]) a -= step;
      else break;
    }
    out.clear();
    int z = a;
    while (true) {
      out += tile_char(nb.sq[z]);
      const int r = z / N, c = z % N;
      const bool can = d == 0 ? c < N - 1 : r < N - 1;
      if (can && nb.sq[z + step]) z += step;
      else break;
    }
  };
  std::string w;
  int placed_idx = 0;
  while (!m.tiles[placed_idx]) ++placed_idx;
  run_word(m.square(placed_idx), m.dir, w);
  std::vector<std::string> formed;
  if (w.size() >= 2) formed.push_back(w);
  for (int i = 0; i < m.len; ++i) {
    if (!m.tiles[i]) continue;
    run_word(m.square(i), 1 - m.dir, w);
    if (w.size() >= 2) formed.push_back(w);
  }
  if (formed.empty()) {
    err = "a single tile must form a word";
    return false;
  }
  if (words) *words = formed;
  for (const auto& fw : formed)
    if (!lex.is_word(to_upper(fw))) {
      err = "not in the lexicon: " + to_upper(fw);
      return false;
    }
  return true;
}

}  // namespace tf
namespace tf {

// =====================================================================================
// §7  Leave values ("what the tiles you keep are worth")
// =====================================================================================
//
//  The single most important piece of static knowledge.  A leave is the multiset of
//  1..6 tiles kept after a play.  Its value is how many points (on average, over the
//  rest of the game) holding those tiles is worth compared with an average draw.
//  Face values are a poor guide: ? is worth ~25 points, S ~8, while Q, V, UU, IIII...
//  cost you points.  Values are stored for every feasible leave (~900k of them) in one
//  plain table.  A leave's key is its place there, among all multisets of up to 6 of the
//  27 tiles, smaller ones first: with its tiles in order (blank, A..Z), tile L in place i
//  (from 0) adds C(L + i, i + 1), and the leaves of n tiles start at first[n].

struct LeaveKeys {
  static constexpr int MAX = 6;  // tiles in a leave, at most
  u32 place[NLET][MAX] = {};     // [L][i]: what tile L adds in place i
  u32 first[MAX + 2] = {};       // [n]: the key of the first leave of n tiles; [MAX + 1]: how many keys there are
  static constexpr u32 choose(int n, int k) {
    u64 r = k <= n;
    for (int i = 1; i <= k && k <= n; ++i) r = r * (u64)(n - k + i) / (u64)i;
    return (u32)r;
  }
  constexpr LeaveKeys() {
    for (int L = 0; L < NLET; ++L)
      for (int i = 0; i < MAX; ++i) place[L][i] = choose(L + i, i + 1);
    for (int n = 0; n <= MAX; ++n) first[n + 1] = first[n] + choose(NLET - 1 + n, n);
  }
};
inline constexpr LeaveKeys LEAVE_KEYS{};

class LeaveTable {
 public:
  LeaveTable() { init_default(); }
  // An empty table, to load a file into: fill_default() then completes it, without
  // working out the model for every leave a file already gives.
  struct Empty {};
  explicit LeaveTable(Empty) { clear(); }

  static u32 key_of(const int8_t* cnt) {  // at most 6 tiles
    u32 at = 0;
    int n = 0;
    for (int L = 0; L < NLET; ++L)
      for (int k = 0; k < cnt[L]; ++k) at += LEAVE_KEYS.place[L][n++];
    return LEAVE_KEYS.first[n] + at;
  }
  static void counts_of(u32 key, int8_t* cnt) {
    std::memset(cnt, 0, NLET);
    int n = 0;
    while (n < LEAVE_KEYS.MAX && key >= LEAVE_KEYS.first[n + 1]) ++n;
    u32 at = key - LEAVE_KEYS.first[n];
    for (int i = n - 1, L = NLET - 1; i >= 0; --i) {  // the last tile first: the highest that fits
      while (LEAVE_KEYS.place[L][i] > at) --L;
      at -= LEAVE_KEYS.place[L][i];
      cnt[L]++;
    }
  }
  static std::string key_str(u32 key) {
    int8_t cnt[NLET];
    counts_of(key, cnt);
    std::string s;
    for (int L = 1; L < NLET; ++L)
      for (int k = 0; k < cnt[L]; ++k) s += rack_char(L);
    for (int k = 0; k < cnt[BLANK]; ++k) s += '?';
    return s;
  }

  float get(u32 key) const { return vals_[key]; }
  bool has(u32 key) const { return key && have_[key]; }
  float value(const Rack& r) const {
    if (r.n <= 0 || r.n > LEAVE_KEYS.MAX) return 0.f;
    return get(key_of(r.c));
  }
  // The whole table, by key (what the best-play search reads).
  const float* data() const { return vals_.data(); }
  void set(u32 key, float v) {
    if (!key) return;
    count_ += !have_[key];
    have_[key] = true;
    vals_[key] = v;
  }
  size_t size() const { return count_; }

  template <class F>
  void for_each(F f) const {
    for (u32 key = 1; key < LEAVE_KEYS.first[LEAVE_KEYS.MAX + 1]; ++key)
      if (have_[key]) f(key, vals_[key]);
  }

  // Calls f(counts, size) for every feasible leave of 1..maxsize tiles.
  template <class F>
  static void enumerate(int maxsize, F f) {
    int8_t cnt[NLET] = {0};
    enumerate_from(cnt, 0, 0, maxsize, f);
  }
  // enumerate(6, ...) in the same order, with each leave's key_of() built along the way.
  template <class F>
  static void enumerate_keyed(F f) {
    int8_t cnt[NLET] = {0};
    keyed_from(cnt, 0, 0, 0u, f);
  }
  // The number of feasible leaves of 1..6 tiles (914,624 with the standard tiles).
  static size_t feasible_count() {
    static const size_t n = [] {
      u64 ways[7] = {1, 0, 0, 0, 0, 0, 0};  // multisets of each size from the letters so far
      for (int L = 0; L < NLET; ++L)
        for (int s = 6; s >= 1; --s)
          for (int k = 1; k <= TILE_COUNT[L] && k <= s; ++k) ways[s] += ways[s - k];
      u64 t = 0;
      for (int s = 1; s <= 6; ++s) t += ways[s];
      return (size_t)t;
    }();
    return n;
  }

  // Built-in model used until a trained table is loaded (see `train`).
  static float model_value(const int8_t* c);

  void init_default() {
    clear();
    enumerate_keyed([&](const int8_t* cnt, u32 key) { set(key, model_value(cnt)); });
  }
  // The built-in model for every feasible leave the table lacks: after a load into an empty
  // table, the same values as init_default() followed by that load.
  void fill_default() {
    if (count_ >= feasible_count()) return;
    enumerate_keyed([&](const int8_t* cnt, u32 key) {
      if (!has(key)) set(key, model_value(cnt));
    });
  }

  static bool parse_leave(const std::string& s, int8_t* cnt, int& n) {
    std::memset(cnt, 0, NLET);
    n = 0;
    for (char ch : s) {
      const int L = char_to_rack(ch);
      if (L < 0) return false;
      cnt[L]++;
      n++;
    }
    for (int L = 0; L < NLET; ++L)
      if (cnt[L] > TILE_COUNT[L]) return false;
    return n >= 1 && n <= 6;
  }

  // Binary KLV / KLV2 leave files (the format used by wolges and Macondo): a u32 node
  // count, that many u32 DAWG nodes (same bit layout as our lexicon graph: label in the
  // top 8 bits, accepts = bit 23, end-of-list = bit 22, 22-bit child index; node 0
  // points at the root), a u32 value count, then the values: f32 (KLV2) or i16/256
  // (KLV).  Leaves are the DAWG's words in order, tiles sorted with blank = 0 first.
  // The file is only accepted if every check passes.
  bool load_klv(const std::string& path, std::string& err, size_t* loaded = nullptr) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
      err = "cannot open " + path;
      return false;
    }
    std::vector<unsigned char> buf((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    auto rd32 = [&](size_t off) -> u32 {
      return (u32)buf[off] | ((u32)buf[off + 1] << 8) | ((u32)buf[off + 2] << 16) | ((u32)buf[off + 3] << 24);
    };
    if (buf.size() < 8) {
      err = "file too small for KLV";
      return false;
    }
    const u32 nn = rd32(0);
    if (nn < 2 || nn > (1u << 22) || 4 + (size_t)nn * 4 + 4 > buf.size()) {
      err = "not a KLV file (bad node count)";
      return false;
    }
    std::vector<u32> nodes(nn);
    for (u32 i = 0; i < nn; ++i) nodes[i] = rd32(4 + (size_t)i * 4);
    size_t off = 4 + (size_t)nn * 4;
    const u32 nv = rd32(off);
    off += 4;
    const size_t rest = buf.size() - off;
    bool f32 = false;
    if (rest == (size_t)nv * 4) f32 = true;
    else if (rest != (size_t)nv * 2) {
      err = "not a KLV/KLV2 file (value block has the wrong size)";
      return false;
    }
    // Enumerate the DAWG's words in order: for each, its key if it is a feasible leave of
    // 1..6 tiles (else 0), or a tile outside A-Z and the blank.
    struct Word { u32 key; bool alien; };
    std::vector<Word> words;
    words.reserve(nv);
    int8_t cnt[NLET] = {0};
    int n = 0, alien = 0;
    bool bad = false;
    size_t looked = 0;  // a graph of leaves has at most as many arcs on its paths as its leaves have tiles
    auto walk = [&](auto&& self, u32 list, int depth) -> void {
      if (!list || bad) return;
      if (depth > 7) {
        bad = true;
        return;
      }
      for (u32 i = list;; ++i) {
        if (i >= nn || ++looked > (size_t)nv * 8) {
          bad = true;
          return;
        }
        const u32 v = nodes[i];
        const int L = (int)(v >> 24);
        if (L < NLET) cnt[L]++; else alien++;
        n++;
        if (v & (1u << 23)) {
          bool feasible = n >= 1 && n <= 6 && !alien;
          for (int k = 0; k < NLET && feasible; ++k) feasible = cnt[k] <= TILE_COUNT[k];
          words.push_back({feasible ? key_of(cnt) : 0u, alien > 0});
        }
        self(self, v & 0x3FFFFFu, depth + 1);
        if (L < NLET) cnt[L]--; else alien--;
        n--;
        if (v & (1u << 22)) break;
      }
    };
    walk(walk, nodes[0] & 0x3FFFFFu, 0);
    if (bad || words.size() != nv) {
      err = fmt("not a KLV file (%zu leaves in the graph, %u values)", words.size(), nv);
      return false;
    }
    std::vector<std::pair<u32, float>> parsed;
    parsed.reserve(nv);
    for (size_t i = 0; i < words.size(); ++i) {
      if (words[i].alien) {
        err = "KLV contains tiles outside A-Z/blank (other alphabet?)";
        return false;
      }
      float v;
      if (f32) {
        const u32 raw = rd32(off + i * 4);
        std::memcpy(&v, &raw, 4);
      } else {
        const int16_t raw = (int16_t)((u16)buf[off + i * 2] | ((u16)buf[off + i * 2 + 1] << 8));
        v = (float)raw / 256.0f;
      }
      if (!std::isfinite(v) || std::fabs(v) > 200.f) {
        err = "KLV values out of range";
        return false;
      }
      if (words[i].key) parsed.push_back({words[i].key, v});
    }
    for (const auto& kv : parsed) set(kv.first, kv.second);
    if (loaded) *loaded = parsed.size();
    return true;
  }

  // Text format: one leave per line, "LEAVE value" or "LEAVE,value" (letter order free).
  bool load(const std::string& path, std::string& err, size_t* loaded = nullptr) {
    {
      const std::string low = to_lower(path);
      if (low.size() > 4 && (low.compare(low.size() - 4, 4, ".klv") == 0 || low.compare(low.size() - 5, 5, ".klv2") == 0))
        return load_klv(path, err, loaded);
    }
    std::ifstream in(path);
    if (!in) {
      err = "cannot open " + path;
      return false;
    }
    std::string line;
    size_t n_ok = 0;
    while (std::getline(in, line)) {
      line = trim(line);
      if (line.empty() || line[0] == '#') continue;
      for (auto& ch : line)
        if (ch == ',' || ch == '\t' || ch == ';') ch = ' ';
      std::istringstream is(line);
      std::string leave;
      double v;
      if (!(is >> leave >> v) || !(std::fabs(v) <= 200)) continue;  // as in .klv files
      int8_t cnt[NLET];
      int n;
      if (!parse_leave(leave, cnt, n)) continue;
      set(key_of(cnt), (float)v);
      ++n_ok;
    }
    if (loaded) *loaded = n_ok;
    if (!n_ok) {
      err = "no leave values found in " + path;
      return false;
    }
    return true;
  }
  bool save(const std::string& path) const {
    std::ofstream out(path);
    if (!out) return false;
    std::vector<std::pair<std::string, float>> rows;
    for_each([&](u32 k, float v) { rows.push_back({key_str(k), v}); });
    std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) {
      return a.first.size() != b.first.size() ? a.first.size() < b.first.size() : a.first < b.first;
    });
    out << "# Tilefish leave values: LEAVE VALUE (points)\n";
    for (const auto& r : rows) out << r.first << ' ' << std::fixed << std::setprecision(3) << r.second << '\n';
    return (bool)out;
  }

 private:
  std::vector<float> vals_;  // by key; 0 for the empty leave and for those without a value
  std::vector<bool> have_;
  size_t count_ = 0;

  void clear() {
    vals_.assign(LEAVE_KEYS.first[LEAVE_KEYS.MAX + 1], 0.f);
    have_.assign(vals_.size(), false);
    count_ = 0;
  }
  template <class F>
  static void keyed_from(int8_t* cnt, int L, int size, u32 at, F& f) {
    if (L == NLET) {
      if (size > 0) f((const int8_t*)cnt, LEAVE_KEYS.first[size] + at);
      return;
    }
    for (int k = 0; k <= TILE_COUNT[L]; ++k) {
      cnt[L] = (int8_t)k;
      keyed_from(cnt, L + 1, size + k, at, f);
      if (size + k == LEAVE_KEYS.MAX) break;
      at += LEAVE_KEYS.place[L][size + k];
    }
    cnt[L] = 0;
  }
  template <class F>
  static void enumerate_from(int8_t* cnt, int L, int size, int maxsize, F& f) {
    if (L == NLET) {
      if (size > 0) f((const int8_t*)cnt, size);
      return;
    }
    for (int k = 0; k <= TILE_COUNT[L] && size + k <= maxsize; ++k) {
      cnt[L] = (int8_t)k;
      enumerate_from(cnt, L + 1, size + k, maxsize, f);
    }
    cnt[L] = 0;
  }
};

// A compact parametric leave model: per-tile values, duplicate penalties,
// vowel/consonant balance and a few synergies.  It is only the starting point; `train`
// replaces it with values learned from self-play for the loaded lexicon.
inline float LeaveTable::model_value(const int8_t* c) {
  //                               ?     A     B     C     D     E     F     G     H     I     J     K     L     M
  static const float single[NLET] = {25.0f, 1.0f, -2.0f, 0.5f, 0.5f, 4.0f, -2.0f, -2.5f, 1.0f, -0.5f, -2.5f, -1.5f, 0.0f, 0.3f,
                                     //  N     O     P     Q     R     S     T     U     V     W     X     Y     Z
                                     0.5f, -1.5f, -0.5f, -7.0f, 1.5f, 8.0f, 0.5f, -3.5f, -5.5f, -3.0f, 3.0f, -0.5f, 2.0f};
  float v = 0.f;
  int vow = 0, con = 0, n = 0;
  for (int L = 0; L < NLET; ++L) {
    const int k = c[L];
    if (!k) continue;
    n += k;
    v += single[L] * (float)k;
    if (L != BLANK) {
      if (is_vowel(L)) vow += k;
      else con += k;
    }
    if (k >= 2 && L != BLANK) {
      float base = is_vowel(L) ? 4.0f : 3.5f;
      if (L == 19) base = 2.5f;                               // SS is not so bad
      if (L == 9 || L == 21 || L == 15) base = 6.0f;          // II, UU, OO are awful
      v -= base * (float)(k - 1) * (float)k * 0.5f;
    }
  }
  // Q wants a U; a U without Q is mildly bad.
  if (c[17]) v += c[21] ? 5.0f : -2.0f;
  // Balance: a good leave has roughly 40% vowels.
  const int diff = vow - con;
  if (diff > 1) v -= 3.0f * (float)((diff - 1) * (diff - 1));
  if (diff < -2) v -= 1.8f * (float)((-diff - 2) * (-diff - 2));
  if (n >= 2 && vow == 0 && c[BLANK] == 0) v -= 1.5f * (float)(n - 1);
  // Bingo-friendly synergies.
  if (c[5] && c[18]) v += 1.5f;               // ER
  if (c[5] && c[19]) v += 1.5f;               // ES
  if (c[9] && c[14] && c[7]) v += 3.0f;       // ING
  if (c[5] && c[4]) v += 0.8f;                // ED
  return v;
}

// =====================================================================================
// §8  Win-probability model
// =====================================================================================
//
//  P(win) for the player to move, given spread S (my score - opponent's) and the number
//  T of tiles I cannot see (bag + opponent's rack).  Logistic in S with separate
//  intercept/slope per T:  P = 1 / (1 + exp(-(a[T] + b[T]*S))).  `train` refits it from
//  self-play for the loaded lexicon.  a[T] > 0 encodes the advantage of being on turn.

struct WinModel {
  float a[MAX_UNSEEN + 1];
  float b[MAX_UNSEEN + 1];
  WinModel() { set_default(); }

  void set_default() {
    for (int t = 0; t <= MAX_UNSEEN; ++t) {
      const float sigma = std::sqrt(10.0f + 50.0f * (float)t);
      b[t] = 1.7f / sigma;
      a[t] = b[t] * (3.0f + 0.08f * (float)t);
    }
  }
  float win(float spread, int unseen) const {
    if (unseen <= 0) return spread > 0 ? 1.f : (spread < 0 ? 0.f : 0.5f);
    if (unseen > MAX_UNSEEN) unseen = MAX_UNSEEN;
    const float z = a[unseen] + b[unseen] * spread;
    return 1.f / (1.f + std::exp(-z));
  }
  bool load(const std::string& path, std::string& err) {
    std::ifstream in(path);
    if (!in) {
      err = "cannot open " + path;
      return false;
    }
    std::string line;
    int n = 0;
    while (std::getline(in, line)) {
      line = trim(line);
      if (line.empty() || line[0] == '#') continue;
      std::istringstream is(line);
      int t;
      float aa, bb;
      if (!(is >> t >> aa >> bb)) continue;
      if (t < 0 || t > MAX_UNSEEN || !(std::fabs(aa) <= 1000 && std::fabs(bb) <= 1000)) continue;
      a[t] = aa;
      b[t] = bb;
      ++n;
    }
    if (!n) {
      err = "no rows in " + path;
      return false;
    }
    return true;
  }
  bool save(const std::string& path) const {
    std::ofstream out(path);
    if (!out) return false;
    out << "# Tilefish win model: UNSEEN a b   (P(win) = 1/(1+exp(-(a + b*spread))))\n";
    for (int t = 0; t <= MAX_UNSEEN; ++t) out << t << ' ' << std::setprecision(6) << a[t] << ' ' << b[t] << '\n';
    return (bool)out;
  }
};

// =====================================================================================
// §8b  Neural evaluator
// =====================================================================================
//
//  The network of docs/NEURAL.md: tools/train.py trains it and tools/export_net.py writes the
//  file (and describes it).  A transformer encoder looks at the board with the letters that fit
//  on it, the rack of the side to move, the unseen tiles and the scores, and says how the game
//  is likely to end.  NeuralNet::eval gives the numbers of Net.forward in tools/train.py.
//  Nothing in the search uses it yet.
//
//  How it is made fast:
//    * The board's inputs are zeros and ones, so the first layer adds up rows of weights.
//    * Everywhere else rows of numbers, one for each token, meet a matrix kept in panels of
//      16 columns.  Six rows at a time meet a piece of a panel small enough to stay in the
//      first-level cache until all the rows have met it.
//    * Only the last token is read at the end, so the last layer works out only that
//      token's attention and feed-forward.
//  The inner loops exist twice: for AVX2 and FMA, used where the processor has them, and in
//  plain C++ that compilers can turn into vector code.  TILEFISH_NO_SIMD=1 in the
//  environment forces the plain ones.

// Zeroed floats on a 64-byte boundary, a whole number of blocks of 16.
struct alignas(64) FloatBlock {
  float v[16];
};
struct FloatArray {
  std::vector<FloatBlock> blocks;
  void reset(size_t n) { blocks.assign((n + 15) / 16, FloatBlock()); }
  float* data() { return reinterpret_cast<float*>(blocks.data()); }
  const float* data() const { return reinterpret_cast<const float*>(blocks.data()); }
};

// The inner loops.  The lengths n are multiples of 16.
struct NetKernels {
  const char* name;
  // For each of up to six rows r and for j < 16:
  //   out[r][j] = start[r][j] + the sum over i < depth of a[r][i] * b[i][j].
  // The steps are the distances from one row to the next; with a start_step of 0 all rows start alike.
  void (*tile)(int rows, const float* a, size_t a_step, const float* b, int depth, const float* start, size_t start_step,
               float* out, size_t out_step);
  void (*norm)(const float* x, const float* gain, float* out, int n);  // LayerNorm; the n biases follow the n gains
  void (*softmax)(float* x, int n);
  void (*gelu)(float* x, int n);
};

// exp(x) for -80 <= x <= 80 to 1e-7 of its value: 2^k times a polynomial (the one of Cephes).
inline float net_exp(float x) {
  const float shifted = x * 1.44269504f + 12582912.f;  // + 1.5 * 2^23, so that the lowest bits hold k
  const float k = shifted - 12582912.f;
  const float r = (x - k * 0.693359375f) + k * 2.12194440e-4f;  // x - k ln 2
  float y = 1.9875691500e-4f;
  y = y * r + 1.3981999507e-3f;
  y = y * r + 8.3334519073e-3f;
  y = y * r + 4.1665795894e-2f;
  y = y * r + 1.6666665459e-1f;
  y = y * r + 5.0000001201e-1f;
  y = y * r + 1.f;
  y = y * r + 1.f;
  u32 bits, power;
  std::memcpy(&bits, &y, sizeof bits);
  std::memcpy(&power, &shifted, sizeof power);
  bits += power << 23;
  std::memcpy(&y, &bits, sizeof y);
  return y;
}

// The exact GELU, x times the normal distribution function, to 4e-7 (Abramowitz and Stegun 7.1.26 for erf).
inline float net_gelu(float x) {
  const float z = std::fabs(x), t = 1.f / (1.f + 0.2316419f * z);
  const float y = ((((1.061405429f * t - 1.453152027f) * t + 1.421413741f) * t - 0.284496736f) * t + 0.254829592f) * t;
  return std::max(x, 0.f) - 0.5f * z * (y * net_exp(std::max(-0.5f * x * x, -80.f)));
}

// The plain versions work in loops of exactly 16, which compilers turn into vector code.
inline void net_tile_plain(int rows, const float* a, size_t a_step, const float* b, int depth, const float* start,
                           size_t start_step, float* out, size_t out_step) {
  for (int r = 0; r < rows; ++r) {
    const float* x = a + r * a_step;
    float sum[16];
    std::memcpy(sum, start + r * start_step, sizeof sum);
    int i = 0;
    for (; i + 4 <= depth; i += 4) {
      const float x0 = x[i], x1 = x[i + 1], x2 = x[i + 2], x3 = x[i + 3];
      const float *b0 = b + i * 16, *b1 = b0 + 16, *b2 = b1 + 16, *b3 = b2 + 16;
      for (int j = 0; j < 16; ++j) sum[j] += x0 * b0[j] + x1 * b1[j] + x2 * b2[j] + x3 * b3[j];
    }
    for (; i < depth; ++i)
      for (int j = 0; j < 16; ++j) sum[j] += x[i] * b[i * 16 + j];
    std::memcpy(out + r * out_step, sum, sizeof sum);
  }
}

inline void net_norm_plain(const float* __restrict x, const float* __restrict gain, float* __restrict out, int n) {
  float sum[16] = {0}, square[16] = {0};
  for (int i = 0; i < n; i += 16)
    for (int j = 0; j < 16; ++j) sum[j] += x[i + j];
  const float mean = std::accumulate(sum, sum + 16, 0.f) / (float)n;
  for (int i = 0; i < n; i += 16)
    for (int j = 0; j < 16; ++j) square[j] += (x[i + j] - mean) * (x[i + j] - mean);
  const float scale = 1.f / std::sqrt(std::accumulate(square, square + 16, 0.f) / (float)n + 1e-5f);
  for (int i = 0; i < n; i += 16)
    for (int j = 0; j < 16; ++j) out[i + j] = (x[i + j] - mean) * scale * gain[i + j] + gain[n + i + j];
}

inline void net_softmax_plain(float* x, int n) {
  float most[16], sum[16] = {0};
  std::memcpy(most, x, sizeof most);
  for (int i = 16; i < n; i += 16)
    for (int j = 0; j < 16; ++j) most[j] = std::max(most[j], x[i + j]);
  const float top = *std::max_element(most, most + 16);
  for (int i = 0; i < n; i += 16)
    for (int j = 0; j < 16; ++j) {
      x[i + j] = net_exp(std::max(x[i + j] - top, -80.f));
      sum[j] += x[i + j];
    }
  const float scale = 1.f / std::accumulate(sum, sum + 16, 0.f);
  for (int i = 0; i < n; i += 16)
    for (int j = 0; j < 16; ++j) x[i + j] *= scale;
}

inline void net_gelu_plain(float* x, int n) {
  for (int i = 0; i < n; i += 16)
    for (int j = 0; j < 16; ++j) x[i + j] = net_gelu(x[i + j]);
}

inline constexpr NetKernels NET_PLAIN{"plain", net_tile_plain, net_norm_plain, net_softmax_plain, net_gelu_plain};

#ifdef TILEFISH_AVX2
// True if the processor has AVX2 and FMA and the system keeps their registers.
inline bool cpu_has_avx2() {
#if defined(_MSC_VER)
  int r[4];
  __cpuid(r, 0);
  if (r[0] < 7) return false;
  __cpuid(r, 1);
  const int need = (1 << 12) | (1 << 27) | (1 << 28);  // FMA, OSXSAVE, AVX
  if ((r[2] & need) != need || (_xgetbv(0) & 6) != 6) return false;
  __cpuidex(r, 7, 0);
  return (r[1] & (1 << 5)) != 0;
#else
  return __builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma");
#endif
}

// s and t, 16 sums, plus the number at a times the 16 numbers in b0 and b1.
TILEFISH_AVX2 inline void net_row_avx2(__m256& s, __m256& t, const float* a, __m256 b0, __m256 b1) {
  const __m256 x = _mm256_broadcast_ss(a);
  s = _mm256_fmadd_ps(x, b0, s);
  t = _mm256_fmadd_ps(x, b1, t);
}

// NetKernels::tile for R rows.  Six rows add to twelve registers of sums in turn, enough to keep a processor
// busy that starts two multiply-adds a cycle and needs four or five cycles for each.
template <int R>
TILEFISH_AVX2 inline void net_rows_avx2(const float* a, size_t a_step, const float* b, int depth, const float* start,
                                        size_t start_step, float* out, size_t out_step) {
  const float *a1 = a + (R > 1 ? 1 : 0) * a_step, *a2 = a + (R > 2 ? 2 : 0) * a_step, *a3 = a + (R > 3 ? 3 : 0) * a_step;
  const float *a4 = a + (R > 4 ? 4 : 0) * a_step, *a5 = a + (R > 5 ? 5 : 0) * a_step;
  __m256 s0 = _mm256_loadu_ps(start), t0 = _mm256_loadu_ps(start + 8);
  __m256 s1 = s0, t1 = t0, s2 = s0, t2 = t0, s3 = s0, t3 = t0, s4 = s0, t4 = t0, s5 = s0, t5 = t0;
  if (start_step) {
    if (R > 1) s1 = _mm256_loadu_ps(start + start_step), t1 = _mm256_loadu_ps(start + start_step + 8);
    if (R > 2) s2 = _mm256_loadu_ps(start + 2 * start_step), t2 = _mm256_loadu_ps(start + 2 * start_step + 8);
    if (R > 3) s3 = _mm256_loadu_ps(start + 3 * start_step), t3 = _mm256_loadu_ps(start + 3 * start_step + 8);
    if (R > 4) s4 = _mm256_loadu_ps(start + 4 * start_step), t4 = _mm256_loadu_ps(start + 4 * start_step + 8);
    if (R > 5) s5 = _mm256_loadu_ps(start + 5 * start_step), t5 = _mm256_loadu_ps(start + 5 * start_step + 8);
  }
  for (int i = 0; i < depth; ++i, b += 16) {
    const __m256 b0 = _mm256_load_ps(b), b1 = _mm256_load_ps(b + 8);
    net_row_avx2(s0, t0, a + i, b0, b1);
    if (R > 1) net_row_avx2(s1, t1, a1 + i, b0, b1);
    if (R > 2) net_row_avx2(s2, t2, a2 + i, b0, b1);
    if (R > 3) net_row_avx2(s3, t3, a3 + i, b0, b1);
    if (R > 4) net_row_avx2(s4, t4, a4 + i, b0, b1);
    if (R > 5) net_row_avx2(s5, t5, a5 + i, b0, b1);
  }
  _mm256_storeu_ps(out, s0), _mm256_storeu_ps(out + 8, t0);
  if (R > 1) _mm256_storeu_ps(out + out_step, s1), _mm256_storeu_ps(out + out_step + 8, t1);
  if (R > 2) _mm256_storeu_ps(out + 2 * out_step, s2), _mm256_storeu_ps(out + 2 * out_step + 8, t2);
  if (R > 3) _mm256_storeu_ps(out + 3 * out_step, s3), _mm256_storeu_ps(out + 3 * out_step + 8, t3);
  if (R > 4) _mm256_storeu_ps(out + 4 * out_step, s4), _mm256_storeu_ps(out + 4 * out_step + 8, t4);
  if (R > 5) _mm256_storeu_ps(out + 5 * out_step, s5), _mm256_storeu_ps(out + 5 * out_step + 8, t5);
  _mm256_zeroupper();
}

TILEFISH_AVX2 inline void net_tile_avx2(int rows, const float* a, size_t a_step, const float* b, int depth,
                                        const float* start, size_t start_step, float* out, size_t out_step) {
  switch (rows) {
    case 6: return net_rows_avx2<6>(a, a_step, b, depth, start, start_step, out, out_step);
    case 5: return net_rows_avx2<5>(a, a_step, b, depth, start, start_step, out, out_step);
    case 4: return net_rows_avx2<4>(a, a_step, b, depth, start, start_step, out, out_step);
    case 3: return net_rows_avx2<3>(a, a_step, b, depth, start, start_step, out, out_step);
    case 2: return net_rows_avx2<2>(a, a_step, b, depth, start, start_step, out, out_step);
    default: return net_rows_avx2<1>(a, a_step, b, depth, start, start_step, out, out_step);
  }
}

// The sum of the eight numbers, in all eight places.
TILEFISH_AVX2 inline __m256 net_sum_avx2(__m256 v) {
  v = _mm256_hadd_ps(v, v);
  v = _mm256_hadd_ps(v, v);
  return _mm256_add_ps(v, _mm256_permute2f128_ps(v, v, 1));
}

// As net_exp.
TILEFISH_AVX2 inline __m256 net_exp_avx2(__m256 x) {
  const __m256 k = _mm256_round_ps(_mm256_mul_ps(x, _mm256_set1_ps(1.44269504f)),
                                   _MM_FROUND_TO_NEAREST_INT | _MM_FROUND_NO_EXC);
  const __m256 r = _mm256_fmadd_ps(k, _mm256_set1_ps(2.12194440e-4f), _mm256_fnmadd_ps(k, _mm256_set1_ps(0.693359375f), x));
  __m256 y = _mm256_set1_ps(1.9875691500e-4f);
  y = _mm256_fmadd_ps(y, r, _mm256_set1_ps(1.3981999507e-3f));
  y = _mm256_fmadd_ps(y, r, _mm256_set1_ps(8.3334519073e-3f));
  y = _mm256_fmadd_ps(y, r, _mm256_set1_ps(4.1665795894e-2f));
  y = _mm256_fmadd_ps(y, r, _mm256_set1_ps(1.6666665459e-1f));
  y = _mm256_fmadd_ps(y, r, _mm256_set1_ps(5.0000001201e-1f));
  y = _mm256_fmadd_ps(y, r, _mm256_set1_ps(1.f));
  y = _mm256_fmadd_ps(y, r, _mm256_set1_ps(1.f));
  return _mm256_castsi256_ps(_mm256_add_epi32(_mm256_castps_si256(y), _mm256_slli_epi32(_mm256_cvtps_epi32(k), 23)));
}

TILEFISH_AVX2 inline void net_norm_avx2(const float* x, const float* gain, float* out, int n) {
  const __m256 one = _mm256_set1_ps(1.f), share = _mm256_div_ps(one, _mm256_set1_ps((float)n));
  __m256 a = _mm256_setzero_ps(), b = a;
  for (int i = 0; i < n; i += 16) {
    a = _mm256_add_ps(a, _mm256_loadu_ps(x + i));
    b = _mm256_add_ps(b, _mm256_loadu_ps(x + i + 8));
  }
  const __m256 mean = _mm256_mul_ps(net_sum_avx2(_mm256_add_ps(a, b)), share);
  a = b = _mm256_setzero_ps();
  for (int i = 0; i < n; i += 16) {
    const __m256 u = _mm256_sub_ps(_mm256_loadu_ps(x + i), mean), v = _mm256_sub_ps(_mm256_loadu_ps(x + i + 8), mean);
    a = _mm256_fmadd_ps(u, u, a);
    b = _mm256_fmadd_ps(v, v, b);
  }
  const __m256 variance = _mm256_mul_ps(net_sum_avx2(_mm256_add_ps(a, b)), share);
  const __m256 scale = _mm256_div_ps(one, _mm256_sqrt_ps(_mm256_add_ps(variance, _mm256_set1_ps(1e-5f))));
  for (int i = 0; i < n; i += 8) {
    const __m256 u = _mm256_mul_ps(_mm256_sub_ps(_mm256_loadu_ps(x + i), mean), scale);
    _mm256_storeu_ps(out + i, _mm256_fmadd_ps(u, _mm256_loadu_ps(gain + i), _mm256_loadu_ps(gain + n + i)));
  }
  _mm256_zeroupper();
}

TILEFISH_AVX2 inline void net_softmax_avx2(float* x, int n) {
  __m256 a = _mm256_loadu_ps(x), b = _mm256_loadu_ps(x + 8);
  for (int i = 16; i < n; i += 16) {
    a = _mm256_max_ps(a, _mm256_loadu_ps(x + i));
    b = _mm256_max_ps(b, _mm256_loadu_ps(x + i + 8));
  }
  a = _mm256_max_ps(a, b);  // and now the largest of its eight numbers to all eight places
  a = _mm256_max_ps(a, _mm256_permute2f128_ps(a, a, 1));
  a = _mm256_max_ps(a, _mm256_permute_ps(a, _MM_SHUFFLE(1, 0, 3, 2)));
  const __m256 top = _mm256_max_ps(a, _mm256_permute_ps(a, _MM_SHUFFLE(2, 3, 0, 1))), lowest = _mm256_set1_ps(-80.f);
  __m256 sum = _mm256_setzero_ps();
  for (int i = 0; i < n; i += 8) {
    const __m256 e = net_exp_avx2(_mm256_max_ps(_mm256_sub_ps(_mm256_loadu_ps(x + i), top), lowest));
    _mm256_storeu_ps(x + i, e);
    sum = _mm256_add_ps(sum, e);
  }
  const __m256 scale = _mm256_div_ps(_mm256_set1_ps(1.f), net_sum_avx2(sum));
  for (int i = 0; i < n; i += 8) _mm256_storeu_ps(x + i, _mm256_mul_ps(_mm256_loadu_ps(x + i), scale));
  _mm256_zeroupper();
}

// As net_gelu.
TILEFISH_AVX2 inline void net_gelu_avx2(float* x, int n) {
  const __m256 zero = _mm256_setzero_ps(), one = _mm256_set1_ps(1.f), minus_half = _mm256_set1_ps(-0.5f);
  for (int i = 0; i < n; i += 8) {
    const __m256 v = _mm256_loadu_ps(x + i), z = _mm256_max_ps(v, _mm256_sub_ps(zero, v));
    const __m256 t = _mm256_div_ps(one, _mm256_fmadd_ps(z, _mm256_set1_ps(0.2316419f), one));
    __m256 y = _mm256_fmadd_ps(t, _mm256_set1_ps(1.061405429f), _mm256_set1_ps(-1.453152027f));
    y = _mm256_fmadd_ps(y, t, _mm256_set1_ps(1.421413741f));
    y = _mm256_fmadd_ps(y, t, _mm256_set1_ps(-0.284496736f));
    y = _mm256_fmadd_ps(y, t, _mm256_set1_ps(0.254829592f));
    const __m256 e = net_exp_avx2(_mm256_max_ps(_mm256_mul_ps(_mm256_mul_ps(v, v), minus_half), _mm256_set1_ps(-80.f)));
    const __m256 tail = _mm256_mul_ps(_mm256_mul_ps(y, t), _mm256_mul_ps(e, z));
    _mm256_storeu_ps(x + i, _mm256_fmadd_ps(tail, minus_half, _mm256_max_ps(v, zero)));
  }
  _mm256_zeroupper();
}

inline constexpr NetKernels NET_AVX2{"avx2", net_tile_avx2, net_norm_avx2, net_softmax_avx2, net_gelu_avx2};
#endif

// The loops for this processor.
inline const NetKernels& net_kernels() {
#ifdef TILEFISH_AVX2
  const char* off = std::getenv("TILEFISH_NO_SIMD");
  if ((!off || !*off || *off == '0') && cpu_has_avx2()) return NET_AVX2;
#endif
  return NET_PLAIN;
}

// y += times * x, for n numbers.
inline void net_add(float* __restrict y, const float* __restrict x, int n, float times = 1.f) {
  for (int i = 0; i < n; i += 16)
    for (int j = 0; j < 16; ++j) y[i + j] += times * x[i + j];
}

// out = start + a * b.  a has `rows` rows of `depth` numbers.  b is `panels` panels of 16 columns, one
// after the other, each with its `depth` rows of 16 numbers together.  `start` holds 16 numbers a
// panel, the same for every row (null: zeros).  In `out` the 16 results for a row and a panel are
// `row_step` from the next row's and `panel_step` from the next panel's.
inline void net_multiply(const NetKernels& kn, const float* a, size_t a_step, int rows, const float* b, int depth,
                         int panels, const float* start, float* out, size_t row_step, size_t panel_step = 16) {
  constexpr int PIECE = 256;  // rows of a panel at a time: 16 KB, half of a first-level cache
  static const float zeros[16] = {0};
  for (int i = 0; i < depth; i += PIECE)
    for (int p = 0; p < panels; ++p) {
      const float* piece = b + ((size_t)p * depth + i) * 16;
      const float* from = start ? start + p * 16 : zeros;
      for (int r = 0; r < rows; r += 6) {
        float* o = out + p * panel_step + r * row_step;
        kn.tile(std::min(6, rows - r), a + r * a_step + i, a_step, piece, std::min(PIECE, depth - i), i ? o : from,
                i ? row_step : 0, o, row_step);
      }
    }
}

// A linear layer, its weights in panels of 16 outputs.
struct NetLinear {
  int in = 0, panels = 0;
  FloatArray weight, bias;

  // From weights [out, in], row by row.  Every `group` outputs start a new panel, and zeros fill up a group's last one.
  void set(const float* w, const float* b, int inputs, int outputs, int group) {
    const int group_panels = (group + 15) / 16;
    in = inputs;
    panels = outputs / group * group_panels;
    weight.reset((size_t)panels * in * 16);
    bias.reset((size_t)panels * 16);
    for (int o = 0; o < outputs; ++o) {
      const int column = o / group * group_panels * 16 + o % group;
      float* to = weight.data() + (size_t)(column / 16) * in * 16 + column % 16;
      for (int i = 0; i < in; ++i) to[(size_t)i * 16] = w[(size_t)o * in + i];
      bias.data()[column] = b[o];
    }
  }
  void apply(const NetKernels& kn, const float* x, size_t x_step, int rows, float* out, size_t row_step,
             size_t panel_step = 16) const {
    net_multiply(kn, x, x_step, rows, weight.data(), in, panels, bias.data(), out, row_step, panel_step);
  }
};

// How the net expects the game to end for the side to move.
struct NetEval {
  float loss = 0, draw = 0, win = 0;  // probabilities
  float spread = 0;                   // final spread, in points
  float score() const { return win + 0.5f * draw; }
};

// What the static evaluation makes of a position right after a move, for the player who made it: the spread
// with the tiles kept at their leave value, and the win model's log-odds of winning with the opponent to move.
// A net whose file says base=static was trained to add to it, so it only had to learn what is missing there.
struct StaticBase {
  float spread = 0, logit = 0;
  StaticBase() = default;
  StaticBase(const LeaveTable& lt, const WinModel& wm, int ahead, const Rack& kept, const Rack& unseen, int bag_n, int opp_n) {
    const int t = std::min(unseen.n + kept.n - opp_n, MAX_UNSEEN);  // what the opponent has not seen
    if (t <= 0) {  // the move ended the game: twice the opponent's tiles, and nothing left to doubt
      spread = (float)(ahead + 2 * unseen.face());
      logit = spread > 0 ? 8.f : spread < 0 ? -8.f : 0.f;
      return;
    }
    spread = (float)ahead + (bag_n > 0 ? lt.value(kept) : 0.f);
    logit = wm.b[t] * spread - wm.a[t];
  }
};

struct NeuralNet {
  // One thread's scratch memory: `eval` makes it fit the net, so one may serve several nets in turn.
  struct Workspace {
    std::array<int, 4> shape{{0, 0, 0, 0}};
    FloatArray x, y, normed, queries, keys, key_panels, values, attention, mixed, hidden;
  };

  bool lines = false;  // a token for each row and each column of the board; if false, one for each square
  bool after = false;  // judges a position right after a move (Position::after); if false, before one
  bool from_static = false;  // its output is added to what the static evaluation says there (StaticBase)
  int layers = 0, width = 0, heads = 0, ff = 0, tokens = 0;
  std::string lexicon;                     // the word list it was trained with
  std::string sha256;                      // of the model.pt it was made from
  const NetKernels* kernels = &NET_PLAIN;  // chosen when it is loaded

  bool loaded() const { return tokens > 0; }

  // Reads a file written by tools/export_net.py.  On failure `err` says why, and a net loaded before stays.
  bool load(const std::string& path, std::string& err) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
      err = "cannot open " + path;
      return false;
    }
    std::ostringstream bytes;
    bytes << in.rdbuf();
    if (parse(bytes.str(), err)) return true;
    err = path + ": " + err;
    return false;
  }

  // As load, from the contents of the file.
  bool parse(const std::string& bytes, std::string& err) {
    const size_t body = bytes.find('\n') + 1;  // 0 if there is no line
    const std::string head = body ? bytes.substr(0, body - 1) : std::string();
    if (!starts_with(head, "tilefish-nn v1 ")) {
      err = "not a net this version can read (tools/export_net.py writes them)";
      return false;
    }
    std::map<std::string, std::string> field = parse_kv(head, ' ');
    auto number = [&](const char* name) { return to_int(field[name]); };
    NeuralNet n;
    n.lines = field["tokens"] == "lines";
    const std::string view = field.count("view") ? field["view"] : "move";
    n.after = view == "after";
    n.from_static = field.count("base") > 0;
    n.layers = number("layers");
    n.width = number("width");
    n.heads = number("heads");
    n.ff = number("ff");
    n.lexicon = field["lexicon"];
    n.sha256 = field["sha256"];
    if ((!n.lines && field["tokens"] != "squares") || (!n.after && view != "move") ||
        (n.from_static && (field["base"] != "static" || !n.after)) || n.layers < 1 || n.layers > 64 || n.width < 16 || n.width > 2048 ||
        n.width % 16 || n.heads < 1 || n.width % n.heads || n.ff < 1 || n.ff > 16) {
      err = "a net of a shape this engine does not run: " + head;
      return false;
    }
    n.tokens = (n.lines ? 2 * N : NSQ) + NLET + 2;
    const size_t W = (size_t)n.width, F = W * n.ff, T = (size_t)n.tokens, D = W / n.heads;
    const size_t inputs = n.lines ? N * LINE_INPUTS : SQUARE_INPUTS;
    // The file's tensors one by one, added up: what does not grow with the width, what lies outside the layers, the layers.
    const size_t total = 13 + W * (inputs + T + 19) + n.layers * (4 * W * W + 2 * F * W + F + 9 * W);
    if (bytes.size() - body != 4 * total) {
      err = fmt("%zu bytes of weights, not the %zu of its shape (cut short?)", bytes.size() - body, 4 * total);
      return false;
    }
    std::vector<float> weights(total);
    for (size_t i = 0; i < total; ++i) {
      const unsigned char* p = reinterpret_cast<const unsigned char*>(bytes.data()) + body + 4 * i;
      const u32 v = (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
      std::memcpy(&weights[i], &v, sizeof v);
      if (!std::isfinite(weights[i])) {
        err = "a weight that is not a number";
        return false;
      }
    }

    float* at = weights.data();  // the next tensor of the file
    auto take = [&](size_t count) { return (at += count) - count; };
    auto copy = [&](FloatArray& to, size_t count) {
      to.reset(count);
      std::memcpy(to.data(), take(count), count * sizeof(float));
    };
    // First-layer weights [width, count] turned over, so that a row is what one input adds; `scale` divides the inputs.
    auto by_input = [&](FloatArray& to, size_t count, const float* scale) {
      const float* w = take(W * count);
      to.reset(W * count);
      for (size_t o = 0; o < W; ++o)
        for (size_t c = 0; c < count; ++c) to.data()[c * W + o] = w[o * count + c] / (scale ? scale[c] : 1.f);
      return take(W);  // the bias
    };
    const float *tile_scale = take(3), *state_scale = take(6);
    const float* board_bias = by_input(n.board, inputs, nullptr);
    const float* tile_bias = by_input(n.tiles, 3, tile_scale);
    const float* state_bias = by_input(n.state, 6, state_scale);
    const float* summary = take(W);
    copy(n.base, T * W);
    // What does not depend on the position: a token's place and bias, and the premium squares.
    for (size_t t = 0; t < T; ++t)
      net_add(n.base.data() + t * W,
              t == T - 1 ? summary : t == T - 2 ? state_bias : t + NLET + 2 < T ? board_bias : tile_bias, (int)W);
    for (int s = 0; s < NSQ; ++s) {
      const int premium = NLET + 1 + (PREM.wm[s] > 1 ? PREM.wm[s] + 1 : PREM.lm[s] - 1);  // as in `selfplay features`
      const int row = s / N, col = s % N;
      if (n.lines) {
        net_add(n.base.data() + row * W, n.board.data() + (col * LINE_INPUTS + premium) * W, (int)W);
        net_add(n.base.data() + (N + col) * W, n.board.data() + (row * LINE_INPUTS + premium) * W, (int)W);
      } else {
        net_add(n.base.data() + s * W, n.board.data() + premium * W, (int)W);
      }
    }
    // Most empty squares take any letter: the 26 letters' rows added up, for each set of them.
    const int sets = n.lines ? N : 2;
    n.any_letter.reset(sets * W);
    for (int k = 0; k < sets; ++k)
      for (int L = 0; L < 26; ++L) net_add(n.any_letter.data() + k * W, n.board.data() + (n.letters_at(k) + L) * W, (int)W);

    n.layer.resize((size_t)n.layers);
    const float unit = 1.f / std::sqrt((float)D);  // attention scores are divided by this root: the queries bring it along
    for (Layer& L : n.layer) {
      copy(L.norm1, 2 * W);
      float *in = take(3 * W * W), *in_bias = take(3 * W);
      for (size_t i = 0; i < W * W; ++i) in[i] *= unit;
      for (size_t i = 0; i < W; ++i) in_bias[i] *= unit;
      L.query.set(in, in_bias, (int)W, (int)W, (int)W);
      L.key.set(in + W * W, in_bias + W, (int)W, (int)W, (int)W);
      L.value.set(in + 2 * W * W, in_bias + 2 * W, (int)W, (int)W, (int)D);
      const float* w = take(W * W);
      L.out.set(w, take(W), (int)W, (int)W, (int)W);
      copy(L.norm2, 2 * W);
      w = take(F * W);
      L.up.set(w, take(F), (int)W, (int)F, (int)F);
      w = take(W * F);
      L.down.set(w, take(W), (int)F, (int)W, (int)W);
    }
    copy(n.norm, 2 * W);
    copy(n.wdl, 3 * W + 3);
    copy(n.spread, W + 1);
    n.kernels = &net_kernels();
    *this = std::move(n);
    return true;
  }

  // One pass.  `rack` is the side to move's, `unseen` the bag and the opponent's rack together, `opp_n`
  // the number of tiles on that rack and `zeros` the scoreless turns so far (as in Position).  Any number
  // of threads may call this at once, each with a workspace of its own.  A net must be loaded.
  NetEval eval(const Board& b, const Rack& rack, const Rack& unseen, int my_score, int opp_score, int bag_n, int opp_n,
               int zeros, Workspace& ws, const StaticBase& from = StaticBase()) const {
    const NetKernels& kn = *kernels;
    const int T = tokens, W = width, D = W / heads, F = W * ff;
    const int columns = up16(T), D16 = up16(D);  // tokens and a head's values in whole panels
    const size_t mixed_step = mixed_row(), hidden_step = hidden_row();
    fit(ws);
    float *x = ws.x.data(), *y = ws.y.data(), *normed = ws.normed.data(), *hidden = ws.hidden.data();
    float *queries = ws.queries.data(), *keys = ws.keys.data(), *values = ws.values.data();
    float *attention = ws.attention.data(), *mixed = ws.mixed.data();
    embed(b, rack, unseen, {{my_score, opp_score, my_score - opp_score, bag_n, opp_n, zeros}}, x);

    for (int l = 0; l < layers; ++l) {
      const Layer& L = layer[(size_t)l];
      const int first = l + 1 < layers ? 0 : T - 1, rows = T - first;  // the tokens whose new values are needed
      float* changed = x + (size_t)first * W;

      // Attention.  The keys go into panels of 16 tokens and the values into panels of a head's own.
      for (int t = 0; t < T; ++t) kn.norm(x + (size_t)t * W, L.norm1.data(), normed + (size_t)t * W, W);
      L.query.apply(kn, normed + (size_t)first * W, W, rows, queries, W);
      L.key.apply(kn, normed, W, T, keys, W);
      L.value.apply(kn, normed, W, T, values, 16, (size_t)T * 16);
      for (int h = 0; h < heads; ++h) {
        float* panels = ws.key_panels.data() + (size_t)h * columns * D;
        for (int t = 0; t < T; t += 16)
          for (int i = 0, m = std::min(16, T - t); i < D; ++i)
            for (int j = 0; j < m; ++j) panels[(size_t)t * D + i * 16 + j] = keys[(size_t)(t + j) * W + (size_t)h * D + i];
        for (int r = 0; r < rows; r += 6) {
          const int m = std::min(6, rows - r);
          net_multiply(kn, queries + (size_t)r * W + (size_t)h * D, W, m, panels, D, columns / 16, nullptr, attention, columns);
          for (int j = 0; j < m; ++j) {
            float* scores = attention + (size_t)j * columns;
            std::fill(scores + T, scores + columns, -1e30f);  // no attention to what fills the last panel
            kn.softmax(scores, columns);
          }
          // Whole panels may run past a head's D numbers: onto the next head's, which come later, or the row's spare ones.
          net_multiply(kn, attention, columns, m, values + (size_t)h * D16 * T, T, D16 / 16, nullptr,
                       mixed + r * mixed_step + (size_t)h * D, mixed_step);
        }
      }
      L.out.apply(kn, mixed, mixed_step, rows, y, W);
      net_add(changed, y, rows * W);

      // Feed-forward.
      for (int t = 0; t < rows; ++t) kn.norm(changed + (size_t)t * W, L.norm2.data(), normed + (size_t)t * W, W);
      L.up.apply(kn, normed, W, rows, hidden, hidden_step);
      for (int t = 0; t < rows; ++t) kn.gelu(hidden + t * hidden_step, F);
      L.down.apply(kn, hidden, hidden_step, rows, y, W);
      net_add(changed, y, rows * W);
    }

    kn.norm(x + (size_t)(T - 1) * W, norm.data(), normed, W);
    auto output = [&](const FloatArray& a, int out, int outs) {
      double z = a.data()[(size_t)outs * W + out];
      for (int i = 0; i < W; ++i) z += (double)a.data()[(size_t)out * W + i] * normed[i];
      return z;
    };
    const double z[3] = {output(wdl, 0, 3) - from.logit / 2, output(wdl, 1, 3), output(wdl, 2, 3) + from.logit / 2}, top = std::max({z[0], z[1], z[2]});
    const double p[3] = {std::exp(z[0] - top), std::exp(z[1] - top), std::exp(z[2] - top)}, sum = p[0] + p[1] + p[2];
    const double margin = 100 * output(spread, 0, 1);  // trained in hundreds of points
    NetEval e;
    if (!std::isfinite(sum) || !(std::fabs(margin) <= 1e6)) {  // weights far too large to mean anything
      e.draw = 1;
      return e;
    }
    e.loss = (float)(p[0] / sum);
    e.draw = (float)(p[1] / sum);
    e.win = (float)(p[2] / sum);
    e.spread = (float)margin + from.spread;
    return e;
  }

  // One pass for a net that judges positions right after a move: `rack` holds the tiles kept.
  NetEval eval_after(const Board& b, const Rack& kept, const Rack& unseen, int my_score, int opp_score, int bag_n, int opp_n,
                     int zeros, const LeaveTable& lt, const WinModel& wm, Workspace& ws) const {
    const StaticBase from = from_static ? StaticBase(lt, wm, my_score - opp_score, kept, unseen, bag_n, opp_n) : StaticBase();
    return eval(b, kept, unseen, my_score, opp_score, bag_n, opp_n, zeros, ws, from);
  }

 private:
  // A square's inputs: the tile (none, A to Z), whether it is a blank, the premium (five kinds), the letters
  // that fit there for a play across and those for one down.  A line has, for each of its 15 squares, the
  // same but only the letters that fit along the line.
  static constexpr int SQUARE_INPUTS = NLET + 1 + 5 + 26 + 26, LINE_INPUTS = NLET + 1 + 5 + 26;

  struct Layer {
    FloatArray norm1, norm2;  // gains, then biases
    NetLinear query, key, value, out, up, down;
  };
  FloatArray board, any_letter, tiles, state, base;
  std::vector<Layer> layer;
  FloatArray norm, wdl, spread;  // the last two: weights, then biases

  static int up16(int n) { return (n + 15) / 16 * 16; }
  // Where the letters of set k start among the inputs: a line has a set a square, a square one across and one down.
  int letters_at(int k) const { return NLET + 6 + k * (lines ? LINE_INPUTS : 26); }
  // Distances from row to row.  The first leaves room for the last head's spare numbers.  The second adds a
  // quarter of 4 KB, so that six rows do not all compete for the same sets of the first-level cache.
  size_t mixed_row() const { return (size_t)width + 16; }
  size_t hidden_row() const { return (size_t)width * ff + 256; }

  void fit(Workspace& ws) const {
    const std::array<int, 4> shape{{tokens, width, heads, ff}};
    if (ws.shape == shape) return;
    ws.shape = shape;
    const size_t T = (size_t)tokens, W = (size_t)width, columns = (size_t)up16(tokens);
    for (FloatArray* a : {&ws.x, &ws.y, &ws.normed, &ws.queries, &ws.keys}) a->reset(T * W);
    ws.key_panels.reset(columns * W);
    ws.values.reset(T * heads * up16(width / heads));
    ws.attention.reset(6 * columns);
    ws.mixed.reset(T * mixed_row());
    ws.hidden.reset(T * hidden_row());
  }

  // The first layer: a position's tokens.  `about` holds the two scores, the spread, the tiles in the bag and on
  // the opponent's rack, and the scoreless turns.
  void embed(const Board& b, const Rack& rack, const Rack& unseen, const std::array<int, 6>& about, float* x) const {
    const int W = width;
    std::memcpy(x, base.data(), sizeof(float) * tokens * W);
    auto add = [&](int token, const FloatArray& from, int input, float times) {
      net_add(x + (size_t)token * W, from.data() + (size_t)input * W, W, times);
    };
    auto add_tile = [&](int token, u8 tile, int at) {
      add(token, board, at + tile_letter(tile), 1);
      if (tile_blank(tile)) add(token, board, at + NLET, 1);
    };
    auto add_letters = [&](int token, u32 fitting, int set) {
      if (fitting == ALL_LETTERS) return add(token, any_letter, set, 1);
      for (u32 m = fitting >> 1; m; m &= m - 1) add(token, board, letters_at(set) + lowest_bit64(m), 1);
    };
    for (int s = 0; s < NSQ; ++s) {
      const int row = s / N, col = s % N;
      if (lines) {
        add_tile(row, b.sq[s], col * LINE_INPUTS);
        add_letters(row, b.xchk[0][s], col);
        add_tile(N + col, b.sq[s], row * LINE_INPUTS);
        add_letters(N + col, b.xchk[1][s], row);
      } else {
        add_tile(s, b.sq[s], 0);
        add_letters(s, b.xchk[0][s], 0);
        add_letters(s, b.xchk[1][s], 1);
      }
    }
    for (int L = 0; L < NLET; ++L) {
      const int token = tokens - NLET - 2 + L;
      add(token, tiles, 0, (float)rack.c[L]);
      add(token, tiles, 1, (float)unseen.c[L]);
      add(token, tiles, 2, (float)unseen.c[L] / (float)std::max(1, unseen.n));
    }
    for (int i = 0; i < 6; ++i) add(tokens - 2, state, i, (float)about[(size_t)i]);
  }
};

}  // namespace tf
namespace tf {

// =====================================================================================
// §9  Move generation (Gordon's GADDAG algorithm) and static equity
// =====================================================================================
//
//  For every line (row for across plays, column for down plays) and every anchor
//  square (an empty square next to a tile, or the centre on the first move) the
//  generator walks the GADDAG: first leftwards from the anchor, then through the
//  separator rightwards.  Letters are only tried where the cross-check allows them,
//  so every generated play is legal by construction.  A play is generated from the
//  leftmost anchor it covers (leftward growth stops at the previous anchor), so each
//  play is produced exactly once; single-tile plays are produced by the across pass
//  when they form an across word.
//
//  Static equity  = score + leave value + end-of-game adjustments.
//  The leave value is looked up once per distinct subset of the rack (at most 128
//  per call): the rack tiles get bit positions, and removing a letter always clears
//  the highest remaining bit of that letter, so every leave has one canonical mask.
//
//  Play-outs only ever ask for the play with the best static equity: that one is found another
//  way (best_by_words, below).

enum GenMode { GEN_ALL = 0, GEN_BEST = 1 };

struct EvalCtx {
  int bag = 0;                 // tiles in the bag before the move
  int opp_face = 0;            // face value of the opponent's rack (used when bag == 0)
  bool allow_exchange = true;  // exchanges also need bag >= 7
  bool use_leaves = true;
  bool add_pass = true;
};

// Tunable static-evaluation constants.
struct StaticParams {
  float not_out_const = 10.f;  // endgame: penalty for a play that does not go out ...
  float not_out_mult = 2.f;    // ... plus this many times the face value kept
  float pass_penalty = 20.f;   // passing while tiles remain in the bag
};
inline StaticParams STATIC_PARAMS;

class MoveGen {
 public:
  explicit MoveGen(const Lexicon* lex = nullptr, const LeaveTable* leaves = nullptr) : lex_(lex), leaves_(leaves) {}
  void set(const Lexicon* lex, const LeaveTable* leaves) {
    lex_ = lex;
    leaves_ = leaves;
    tabs_.clear();  // what is kept from move to move depends on both
    slots_.clear();
  }
  const LeaveTable* leaves() const { return leaves_; }
  const Lexicon* lexicon() const { return lex_; }

  // Appends every legal move (plays, then exchanges if allowed, then pass) to `out`.
  void generate_all(const Board& b, const Rack& rack, const EvalCtx& ctx, std::vector<Move>& out) {
    setup(b, rack, ctx);
    mode_ = GEN_ALL;
    out_ = &out;
    run();
  }
  // Like generate_all, but only plays that cover at least one of the squares in
  // `anchors` (each play once, from its leftmost such square); no exchanges or pass.
  void generate_near(const Board& b, const Rack& rack, const EvalCtx& ctx, const bool* anchors, std::vector<Move>& out) {
    setup(b, rack, ctx);
    mode_ = GEN_ALL;
    out_ = &out;
    near_ = anchors;
    EvalCtx c = ctx;
    c.allow_exchange = false;
    c.add_pass = false;
    ctx_ = c;
    run();
    near_ = nullptr;
  }
  // Returns the move with the highest static equity.
  Move generate_best(const Board& b, const Rack& rack, const EvalCtx& ctx) {
    if (use_shadow_ && rack.n > 0 && rack.n <= RACK_SIZE && lex_ && !lex_->amap0.empty()) return best_by_words(b, rack, ctx);
    setup(b, rack, ctx);
    mode_ = GEN_BEST;
    out_ = nullptr;
    run();
    Rack kept = rack;
    kept.sub_all(best_.used());
    rest_ = ctx.use_leaves && (best_.is_exchange() || (best_.is_place() && ctx.bag > 0)) ? leave_value(kept) : 0.f;
    return best_;
  }
  // --- All plays on a line, for the endgame solver -------------------------------------
  // Some of a rack's tiles, blanks counted apart: a number for each tile added up, so that whether they are among those
  // left is one subtraction (EndgameSolver::enough).
  struct Choice {
    u64 key = 0;   // multiset key of the letters
    u64 used = 0;  // the tiles
    u8 face = 0, blanks = 0;  // their points, and how many are blanks
  };
  // All different choices from what is left of a rack: those of k tiles from first[k] to first[k + 1].
  struct Choices {
    u64 salt = 0;  // a number of its own
    int first[RACK_SIZE + 2] = {};
  };
  // A play on a row or a column.
  struct LinePlay {
    u64 used = 0;                 // as in Choice
    u32 word = 0;                 // its letters, in Lexicon::wl_letters
    i16 score = 0;
    i16 order = 0;                // 2 * score + 4 * points of the tiles played + 3 * their number
    u8 line = 0, lo = 0, hi = 0;  // the row (0 to 14) or column (15 to 29), and its first and last square there
    u8 ntiles = 0, face = 0;      // tiles played, and their points
    signed char blank = -1, blank2 = -1;  // squares of the line that blanks fill
  };
  // For `line_plays` it remembers a share-th part of what it may.  What is remembered changes no result.
  void remember(size_t share) {
    max_fills_ = MAX_FILLS / share;
    max_fill_ = share > 1 ? 4 * max_fills_ / 16 * 15 : 0;
  }
  // Appends every play with those tiles on row `at` (d = 0) or column `at` (d = 1), one for each place a blank can take.
  // A lone tile that makes words both ways is listed with its row.
  void line_plays(const Board& b, const Choices& C, const Choice* choice, int d, int at, std::vector<LinePlay>& out) {
    if (b.empty() && (d || at != 7)) return;
    B_ = &b;
    make_room();
    const int q = line_at(d, at, b.empty());
    Shape H;
    for (int i = lines_[q].first, end = i + lines_[q].n; i < end; ++i) {
      const Span& S = spans_[i];
      if (C.first[S.k] == C.first[S.k + 1]) continue;  // fewer tiles left
      const Fills F = fills(C, choice, S);
      if (!F.n) continue;
      shape(H, Item{0.f, 0.f, i, -1, (u16)q, 0});
      u64 fit = 0;  // of the next 64 words, those that have the tiles played through where they are
      for (u32 f = 0; f < F.n; ++f) {
        const Fill* const of = fill_.data() + F.first + (f & ~63u);
        if (f % 64 == 0) {
          fit = 0;
          for (u32 j = 0; j < std::min(64u, F.n - f); ++j) {
            u64 a[2];
            std::memcpy(a, of[j].letters, sizeof a);
            fit |= (u64)((((a[0] ^ H.through[0]) & H.where[0]) | ((a[1] ^ H.through[1]) & H.where[1])) == 0) << j;
          }
        }
        if (!(fit >> f % 64)) {
          f |= 63;
          continue;
        }
        f += (u32)lowest_bit64(fit >> f % 64);
        const Fill& W = of[f % 64];
        const u8* const w = W.letters;
        if (!letters_fit(H, w)) continue;
        int score = S.fixed;
        for (int j = 0; j < S.k; ++j) score += TILE_SCORE[w[S.pos[j] - S.lo]] * H.eff[j];
        LinePlay p;
        p.used = W.used;
        p.word = W.word;
        p.line = (u8)(d * N + at);
        p.lo = S.lo;
        p.hi = S.hi;
        p.ntiles = S.k;
        p.face = W.face;
        const auto put = [&](int points, int s1, int s2) {
          p.score = (i16)points;
          p.order = (i16)(2 * points + 4 * W.face + 3 * S.k);
          p.blank = (signed char)s1;
          p.blank2 = (signed char)s2;
          out.push_back(p);
        };
        if (!W.blank) {
          put(score, -1, -1);
          continue;
        }
        for (int j = 0; j < S.k; ++j) {
          if (w[S.pos[j] - S.lo] != W.blank) continue;
          const int less = score - TILE_SCORE[W.blank] * H.eff[j];
          if (!W.blank2) put(less, S.pos[j], -1);
          for (int h = 0; W.blank2 && h < S.k; ++h)
            if (h != j && w[S.pos[h] - S.lo] == W.blank2 && (W.blank != W.blank2 || j < h))
              put(less - TILE_SCORE[W.blank2] * H.eff[h], S.pos[j], S.pos[h]);
        }
      }
    }
  }
  // The most that tiles worth points[0] >= points[1] ... score with a play on row `at` (d = 0) or column `at` (d = 1);
  // `out` more for taking all n of them.  -1: there is no room for any.
  int line_bound(const Board& b, const u8* points, int n, int out, int d, int at) {
    B_ = &b;
    make_room();
    const Line& Q = lines_[line_at(d, at, b.empty())];
    int most = -1;
    for (const Span *S = spans_.data() + Q.first, *end = S + Q.n; S < end; ++S) {
      if (S->k > n) continue;
      int sum = S->fixed + (S->k == n ? out : 0);
      for (int i = 0; i < S->k; ++i) sum += S->eff[i] * points[i];
      most = std::max(most, sum);
    }
    return most;
  }

  // The leave value of what the last move of generate_best keeps (0 after a pass, and once the bag is empty).
  float rest() const { return rest_; }
  // false: generate_best goes through all plays, as generate_all does (to check the search, and to time it).
  void set_shadow(bool on) { use_shadow_ = on; }
  long lines_listed = 0, spans_listed = 0, spans_searched = 0;  // by generate_best, so far

  float leave_value(const Rack& leave) const { return leaves_ ? leaves_->value(leave) : 0.f; }

  // Static equity of an arbitrary move (e.g. a human's), consistent with the generator.
  float equity_of(const Move& m, const Rack& rack, const EvalCtx& ctx) const {
    Rack leave = rack;
    if (m.type != MT_PASS) leave.sub_all(m.used());
    if (m.type == MT_PASS) {
      if (ctx.bag > 0) return (leave.n <= 6 && ctx.use_leaves ? leave_value(leave) : 0.f) - STATIC_PARAMS.pass_penalty;
      return -(STATIC_PARAMS.not_out_mult * (float)leave.face() + STATIC_PARAMS.not_out_const);
    }
    if (m.type == MT_EXCHANGE) return ctx.use_leaves ? leave_value(leave) : 0.f;
    if (ctx.bag > 0) return (float)m.score + (ctx.use_leaves ? leave_value(leave) : 0.f);
    if (leave.n == 0) return (float)(m.score + 2 * ctx.opp_face);
    return (float)m.score - STATIC_PARAMS.not_out_mult * (float)leave.face() - STATIC_PARAMS.not_out_const;
  }

 private:
  const Lexicon* lex_;
  const LeaveTable* leaves_;
  const Board* B_ = nullptr;
  EvalCtx ctx_;
  GenMode mode_ = GEN_ALL;
  std::vector<Move>* out_ = nullptr;
  Move best_;
  float best_eq_ = -1e30f, rest_ = 0.f;
  bool use_shadow_ = true;
  const bool* near_ = nullptr;  // generate_near: the allowed anchor squares

  // rack state
  int nr_ = 0;
  u8 rt_[RACK_SIZE];
  int rstart_[NLET];
  int rk_[NLET];
  int rack_left_ = 0;
  u32 rack_mask_ = 0;  // letters (1..26) currently on the rack
  int tiles_played_ = 0;
  u32 mask_ = 0, full_mask_ = 0;
  float lv_[128];
  int lf_[128];
  u8 lv_done_[128];

  // current line
  int dir_ = 0, line_ = 0;
  u8 lt_[N];
  u32 lx_[N];
  i16 lxs_[N];
  u8 llm_[N], lwm_[N];
  int anchor_ = 0, last_anchor_ = -1;
  bool no_right_ = true;
  u8 strip_[N];
  bool is_anchor_[NSQ];

  void setup(const Board& b, const Rack& rack, const EvalCtx& ctx) {
    B_ = &b;
    ctx_ = ctx;
    nr_ = 0;
    for (int L = 0; L < NLET; ++L) {
      rstart_[L] = nr_;
      rk_[L] = rack.c[L];
      for (int k = 0; k < rack.c[L] && nr_ < RACK_SIZE; ++k) rt_[nr_++] = (u8)L;
    }
    rack_left_ = nr_;
    rack_mask_ = 0;
    for (int L = 1; L < NLET; ++L)
      if (rk_[L]) rack_mask_ |= 1u << L;
    tiles_played_ = 0;
    full_mask_ = mask_ = (nr_ >= 32) ? 0xFFFFFFFFu : ((1u << nr_) - 1);
    std::memset(lv_done_, 0, sizeof lv_done_);
    best_eq_ = -1e30f;
    best_ = Move();
  }

  inline float leave_val(u32 m) {
    if (!lv_done_[m]) {
      int8_t cnt[NLET] = {0};
      int size = 0, face = 0;
      for (int i = 0; i < nr_; ++i)
        if ((m >> i) & 1u) {
          cnt[rt_[i]]++;
          ++size;
          face += TILE_SCORE[rt_[i]];
        }
      lv_[m] = (size == 0 || size > 6 || !ctx_.use_leaves || !leaves_) ? 0.f : leaves_->get(LeaveTable::key_of(cnt));
      lf_[m] = face;
      lv_done_[m] = 1;
    }
    return lv_[m];
  }

  inline float equity(int score, u32 m) {
    if (ctx_.bag > 0) return (float)score + leave_val(m);
    if (m == 0) return (float)(score + 2 * ctx_.opp_face);
    leave_val(m);
    return (float)score - STATIC_PARAMS.not_out_mult * (float)lf_[m] - STATIC_PARAMS.not_out_const;
  }

  inline void take(int L) {
    if (--rk_[L] == 0 && L) rack_mask_ &= ~(1u << L);
    --rack_left_;
    ++tiles_played_;
    mask_ &= ~(1u << (rstart_[L] + rk_[L]));
  }
  inline void untake(int L) {
    mask_ |= 1u << (rstart_[L] + rk_[L]);
    if (rk_[L]++ == 0 && L) rack_mask_ |= 1u << L;
    ++rack_left_;
    --tiles_played_;
  }

  void load_line(int d, int line) {
    dir_ = d;
    line_ = line;
    const Board& b = *B_;
    for (int k = 0; k < N; ++k) {
      const int s = d == 0 ? line * N + k : k * N + line;
      lt_[k] = b.sq[s];
      lx_[k] = b.xchk[d][s];
      lxs_[k] = b.xsc[d][s];
      llm_[k] = PREM.lm[s];
      lwm_[k] = PREM.wm[s];
    }
  }

  // Every play, exchange and pass, or (GEN_BEST) the best of them.
  void run() {
    const Board& b = *B_;
    if (ctx_.allow_exchange && ctx_.bag >= RACK_SIZE && nr_ > 0) gen_exchanges();
    if (nr_ > 0 && lex_ && lex_->loaded()) {
      if (b.empty()) {
        load_line(0, 7);
        anchor_ = 7;
        last_anchor_ = -1;
        no_right_ = true;
        rec(7, lex_->gaddag_root, 0, 1, 0, 7);
      } else {
        u32 rows = 0, cols = 0;  // lines holding an anchor
        if (near_) {
          for (int s = 0; s < NSQ; ++s) {
            is_anchor_[s] = near_[s] && !b.sq[s] && b.has_neighbor(s);
            if (is_anchor_[s]) {
              rows |= 1u << (s / N);
              cols |= 1u << (s % N);
            }
          }
        } else {
          for (int s = 0; s < NSQ; ++s) is_anchor_[s] = !b.sq[s] && b.has_neighbor(s);
          rows = cols = (1u << N) - 1;
        }
        for (int d = 0; d < 2; ++d)
          for (int line = 0; line < N; ++line) {
            if (!(((d == 0 ? rows : cols) >> line) & 1u)) continue;
            bool any = false;
            for (int k = 0; k < N && !any; ++k) any = is_anchor_[d == 0 ? line * N + k : k * N + line];
            if (!any) continue;
            load_line(d, line);
            last_anchor_ = -1;
            for (int k = 0; k < N; ++k) {
              if (!is_anchor_[d == 0 ? line * N + k : k * N + line]) continue;
              anchor_ = k;
              no_right_ = (k == N - 1) || lt_[k + 1] == 0;
              if (lx_[k]) rec(k, lex_->gaddag_root, 0, 1, 0, k);
              last_anchor_ = k;
            }
          }
      }
    }
    if (mode_ == GEN_ALL) {
      if (ctx_.add_pass) {
        Move p;
        p.type = MT_PASS;
        p.equity = pass_equity();
        out_->push_back(p);
      }
    } else if (best_eq_ <= -1e29f || ctx_.add_pass) {
      // Passing, when nothing else is possible or it has the best equity (as in the
      // full move list, e.g. a lone blank kept while the bag still has tiles).
      const float pe = pass_equity();
      if (best_eq_ <= -1e29f || pe > best_eq_) {
        best_ = Move();
        best_.type = MT_PASS;
        best_.equity = pe;
        best_eq_ = pe;
      }
    }
  }

  // --- The best play, by words ----------------------------------------------------------
  // What a play-out asks for thousands of times a second.  A span is a stretch of a line that
  // a play could cover: some empty squares, an anchor among them, and the tiles between and
  // beside them, which are played through.  Every span of the board gets an upper bound of the
  // equity of a play there: the rack's k tiles with their highest scores on the squares that
  // multiply them most, and what the tiles kept are worth, for the best choice of k tiles.
  // The choices of tiles are then taken best bound first over the whole board (a span comes up
  // again for its next best ones), until no bound beats the best play found: each is looked up in
  // the anagram maps together with the tiles played through, and the words found are checked
  // against the line and scored.  (Shadow playing and word maps are ideas of MAGPIE's and
  // wolges' authors; the code is Tilefish's own.)
  //
  // Next to nothing is worked out twice in a simulation, where the same positions come back all the time:
  //   Line     a line's spans, whoever plays there: known by the number the board keeps of what
  //            is on the line (Board::look), and kept from move to move;
  //   RackTab  what follows from the rack: its choices of tiles with their keys, scores and leave values;
  //   Known    what a line offers a rack.  Every candidate hands the opponent the same rack and changes
  //            a few lines only, so the reply to the next candidate needs only those searched.
  // Of plays with the same equity the one with the highest Play::order is taken, whatever the search
  // comes to first, so that what is remembered changes no result.

  // A span, without regard to the rack.
  struct Span {
    u64 key = 0;            // multiset key of the tiles played through
    i16 fixed = 0;          // points without the tiles played: those played through, those in cross words, and 50 for seven tiles
    u16 tight = 0;          // squares to fill where not every letter fits, as bits of the line
    u16 sum = 0;            // of eff
    u8 lo = 0, hi = 0;      // its first and last square
    u8 k = 0;               // squares to fill
    u8 wmul = 1;            // word multiplier
    u8 through = 0;         // 0: nothing is played through, 1..26: this one letter, 32: several
    u16 number = 0;         // on its line, for order_of
    u8 pos[RACK_SIZE] = {};      // the squares to fill: the anchor, then leftwards, then rightwards
    u8 eff[RACK_SIZE + 1] = {};  // what the points of a tile there are multiplied by, highest first
  };
  struct Line {
    int first = 0, n = 0;  // its spans
    int uses = 0;          // how often they were listed
    u16 tight = 0;         // squares where some letters fit and others do not, as bits
    u8 dir = 0, at = 0;
    u8 t[32] = {};         // letters on the line (0: an empty square, or none)
    u8 lm[N] = {};         // letter multipliers
    u8 lw[N] = {};         // letter times word multiplier where a tile makes a cross word too, else 0
    u32 x[N] = {};         // letters that fit
  };
  struct Slot {
    u64 look = 0;
    int line = 0;  // 1 + its number in lines_; 0: a free slot
  };
  static constexpr int TABS = 8;  // racks remembered
  static constexpr int SLOT_BITS = 12;
  static constexpr size_t MAX_LINES = 2000, MAX_SPANS = 40000;  // kept, before all are forgotten
  std::vector<Slot> slots_;
  std::vector<Line> lines_;
  std::vector<Span> spans_;

  // A play that was the best one for a rack.
  struct Play {
    float equity = -1e30f, rest = 0;  // and the leave value of what it keeps
    int line = -1, span = 0;          // -1: none
    u32 number = 0;                   // which play it is, for Known
    u64 order = 0;                    // decides between plays worth the same (order_of)
    u32 word = 0;                     // its letters, in lex_->wl_letters
    i16 score = 0;
    signed char blank = -1, blank2 = -1;  // squares of the line that blanks fill
  };
  struct Known {
    u32 rack = 0;    // RackTab::stamp
    float most = 0;  // no play on the line is worth more to the rack
    u32 by = 0;      // this play goes before those worth just that (0: not known)
  };
  std::vector<Known> known_;  // [line * TABS + tab]

  // The number in lines_ of row `at` (d = 0) or column `at` of the board.  Opening: the centre square is its only anchor.
  int line_at(int d, int at, bool opening) {
    const u64 look = opening ? ~B_->look[d][at] : B_->look[d][at];
    for (u32 h = (u32)(look >> (64 - SLOT_BITS));; h = (h + 1) & ((1u << SLOT_BITS) - 1)) {
      Slot& s = slots_[h];
      if (s.look == look && s.line) return s.line - 1;
      if (!s.line) {
        s.look = look;
        add_line(d, at, opening);
        s.line = (int)lines_.size();
        return s.line - 1;
      }
    }
  }
  void add_line(int d, int at, bool opening) {
    load_line(d, at);
    Line Q;
    Q.first = (int)spans_.size();
    Q.dir = (u8)d;
    Q.at = (u8)at;
    for (int s = 0; s < N; ++s) {
      Q.t[s] = lt_[s] & 31;
      Q.lm[s] = llm_[s];
      Q.lw[s] = lxs_[s] >= 0 ? (u8)(llm_[s] * lwm_[s]) : 0;
      Q.x[s] = lx_[s];
      if (lx_[s] && lx_[s] != ALL_LETTERS) Q.tight |= (u16)(1u << s);
    }
    int last = -1;  // the anchor before: spans that hold it are its own
    for (int a = 0; a < N; ++a) {
      if (lt_[a]) continue;
      const bool anchor = opening ? a == 7 : lxs_[a] >= 0 || (a > 0 && lt_[a - 1]) || (a < N - 1 && lt_[a + 1]);
      if (!anchor) continue;
      if (lx_[a]) add_spans(a, last, Q.tight, Q.first);
      last = a;
    }
    Q.n = (int)spans_.size() - Q.first;
    lines_.push_back(Q);
    known_.resize(lines_.size() * TABS);
  }
  // The spans of anchor a of the loaded line: to each start, leftwards, all ends, rightwards.
  void add_spans(int a, int last, u32 tight, int first) {
    struct Part {  // what the squares taken in so far come to
      int k = 0, w = 1;             // squares to fill and the product of their word multipliers
      int lms = 0, lws = 0;         // sums of their letter multipliers, and of Line::lw
      int cross = 0;                // points of the tiles in their cross words
      int points = 0, tiles = 0, letter = 0;  // of the tiles played through: face values, how many, the last one's letter
      u64 key = 0;
      int e[RACK_SIZE] = {};        // multipliers of the tiles' points, highest first
    };
    u8 pos[RACK_SIZE] = {};
    int lm[RACK_SIZE], lw[RACK_SIZE];
    const auto insert = [](int* e, int n, int v) {
      while (n > 0 && e[n - 1] < v) {
        e[n] = e[n - 1];
        --n;
      }
      e[n] = v;
    };
    const auto fill_square = [&](Part& P, int s) {
      const int k = P.k++, wm = lwm_[s];
      pos[k] = (u8)s;
      lm[k] = llm_[s];
      lw[k] = lxs_[s] >= 0 ? lm[k] * wm : 0;
      if (lxs_[s] >= 0) P.cross += lxs_[s] * wm;
      P.lms += lm[k];
      P.lws += lw[k];
      if (wm == 1) {
        insert(P.e, k, lm[k] * P.w + lw[k]);
      } else {
        P.w *= wm;
        for (int j = 0; j <= k; ++j) insert(P.e, j, lm[j] * P.w + lw[j]);
      }
    };
    const auto play_through = [&](Part& P, int s) {
      P.points += tile_face(lt_[s]);
      P.letter = lt_[s] & 31;
      P.key += lex_->lkey[P.letter];
      ++P.tiles;
    };
    Part left;
    fill_square(left, a);
    for (int lo = a;;) {
      if (lo == 0 || !lt_[lo - 1]) {
        Part P = left;
        for (int hi = a;;) {
          // A lone tile needs a word along the line here; of the two directions it may make words in, the first lists it.
          if ((hi == N - 1 || !lt_[hi + 1]) && (P.k > 1 || (P.tiles && !(dir_ == 1 && lxs_[a] >= 0)))) {
            Span S;
            S.key = P.key;
            S.fixed = (i16)(P.points * P.w + P.cross + (P.k == RACK_SIZE ? BINGO_BONUS : 0));
            S.tight = (u16)(tight & (((2u << hi) - 1) ^ ((1u << lo) - 1)));
            S.sum = (u16)(P.lms * P.w + P.lws);
            S.lo = (u8)lo;
            S.hi = (u8)hi;
            S.k = (u8)P.k;
            S.wmul = (u8)P.w;
            S.through = (u8)(P.tiles > 1 ? 32 : P.letter);
            S.number = (u16)((int)spans_.size() - first);
            std::memcpy(S.pos, pos, sizeof S.pos);  // (those past k mean nothing)
            for (int j = 0; j < P.k; ++j) S.eff[j] = (u8)P.e[j];
            spans_.push_back(S);
          }
          if (hi == N - 1) break;
          if (lt_[hi + 1]) play_through(P, ++hi);
          else if (P.k == RACK_SIZE || !lx_[hi + 1]) break;
          else fill_square(P, ++hi);
        }
      }
      if (lo == 0) break;
      if (lt_[lo - 1]) play_through(left, --lo);
      else if (lo - 1 == last || left.k == RACK_SIZE || !lx_[lo - 1]) break;
      else fill_square(left, --lo);
    }
  }

  // On two spans of three that hold several tiles no word fits, whatever the rack.  A line that keeps coming back loses
  // those (a new one does not: finding them takes as long as a move).
  static constexpr int HOT = 24;  // uses of a line before that (16 to 32 are as fast)
  void prune_line(int q) {
    const int from = lines_[q].first, end = from + lines_[q].n, first = (int)spans_.size();
    for (int i = from; i < end; ++i) {
      const Span S = spans_[i];
      if (S.through < 32 || word_fits(lines_[q], S)) spans_.push_back(S);
    }
    lines_[q].first = first;  // plays found before go on pointing at the old ones
    lines_[q].n = (int)spans_.size() - first;
  }
  bool word_fits(const Line& Q, const Span& S) const {
    // From the longest run of its tiles: leftwards to the span's first square, then on to its last.
    int from = S.lo, most = 0;
    for (int p = S.lo; p <= S.hi; ++p) {
      int n = 0;
      while (p <= S.hi && Q.t[p]) ++n, ++p;
      if (n > most) {
        most = n;
        from = p - 1;
      }
    }
    int steps = 3000;
    return fits_from(Q, S, lex_->gaddag_root, from, from, steps);
  }
  bool fits_from(const Line& Q, const Span& S, u32 list, int at, int from, int& steps) const {
    if (!list) return false;
    const u32 letters = Q.t[at] ? 1u << Q.t[at] : Q.x[at];
    for (u32 i = list;; ++i) {
      const u32 v = lex_->nodes[i];
      const int L = Lexicon::label(v);
      if (L != SEP && (letters >> L) & 1u) {
        if (--steps < 0) return true;  // it takes too long to be sure
        u32 next = Lexicon::child(v);
        if (at > S.lo && at <= from) {
          if (fits_from(Q, S, next, at - 1, from, steps)) return true;
        } else if (at == S.hi || (at == S.lo && from == S.hi)) {
          if (Lexicon::accepts(v)) return true;
        } else if (at > from) {
          if (fits_from(Q, S, next, at + 1, from, steps)) return true;
        } else if (next && Lexicon::label(lex_->nodes[next]) == SEP) {  // the start: on behind the run
          next = Lexicon::child(lex_->nodes[next]);
          if (fits_from(Q, S, next, from + 1, from, steps)) return true;
        }
      }
      if (Lexicon::is_end(v)) return false;
    }
  }

  // What follows from a rack.  The different choices of k of its tiles to play have the numbers AT[k] on, those that
  // keep the first letters of the alphabet first (in the order of the tiles kept as a number, the blank its lowest bits).
  static constexpr int SUBSETS = 152;                                     // places for them: a rack has 35 choices of 3 or 4
  static constexpr int AT[RACK_SIZE + 1] = {0, 0, 8, 32, 72, 112, 136, 144};
  static constexpr int WIDE[RACK_SIZE + 1] = {0, 8, 24, 40, 40, 24, 8, 8};    // places for those of k tiles
  static constexpr int POINTS = 560;
  static constexpr int POINTS_AT[RACK_SIZE + 1] = {0, 0, 8, 56, 176, 336, 456, 504};
  struct RackTab {
    alignas(16) float rest[SUBSETS];   // the leave value of what is kept, or with the bag empty what it costs
    alignas(16) i16 points[POINTS];    // of the j-th highest tile of choice f of k tiles: [POINTS_AT[k] + j * WIDE[k] + f]
    alignas(16) i16 front[128][8];     // the choices that no other one of as many tiles beats in every way: points of their tiles
    float front_rest[128];
    u64 key[SUBSETS];                  // multiset key of the tiles played, blanks aside
    u8 blanks[SUBSETS];
    int nr = 0;
    int n[RACK_SIZE + 1] = {};         // choices of k tiles
    int front_at[RACK_SIZE + 2] = {};  // where the front ones of k tiles start
    float one[NLET];                   // `rest` after playing just this tile
    u32 letters = 0;                   // on the rack, as bits
    bool blank = false;
    int ntop = 0;                      // different scores of its tiles, highest first, and the letters with each
    int top[RACK_SIZE] = {};
    u32 top_letters[RACK_SIZE] = {};
    float exchange = -1e30f, pass = 0;  // the best equity of an exchange, and that of passing
    u32 asked = 0, spells = 0;         // letters asked for in `seven`, and those with which it was true
    u32 stamp = 0;                     // a number of its own
    int nplays = 0;                    // best plays found with it before (the last few)
    Play plays[8];
  };
  std::vector<RackTab> tabs_;
  u64 tab_id_[TABS] = {};    // which rack each is for (0: none)
  u32 tab_used_[TABS] = {};  // and when it was last asked for
  u32 tab_clock_ = 0;
  u32 stamps_ = 0, numbers_ = 0;

  // Whether seven tiles spell a word, with one more letter (0: on their own); it may say yes wrongly.
  bool seven(RackTab& T, int letter) const {
    const u32 bit = 1u << letter;
    if (!(T.asked & bit)) {
      T.asked |= bit;
      const u64 key = T.key[AT[RACK_SIZE]] + lex_->lkey[letter];
      const int blanks = T.blanks[AT[RACK_SIZE]];
      if (blanks > 1 || (blanks ? lex_->spell1.has(key) : lex_->spell0.has(key))) T.spells |= bit;
    }
    return (T.spells & bit) != 0;
  }

  RackTab& rack_tab(const Rack& rack) {
    u8 tile[RACK_SIZE];
    int nr = 0;
    u64 id = 0x9E3779B97F4A7C15ULL * (u64)(rack.c[BLANK] + 1);
    u64 counts[4] = {0, 0, 0, 0};
    std::memcpy(counts, rack.c, NLET);
    for (int i = 0; i < 4; ++i)
      for (u64 c = counts[i]; c;) {
        const int at = lowest_bit64(c) >> 3, L = 8 * i + at;
        for (int j = rack.c[L]; j > 0 && nr < RACK_SIZE; --j) {
          tile[nr++] = (u8)L;
          id += lex_->lkey[L];
        }
        c &= ~(0xFFull << (8 * at));
      }
    const bool leaves = ctx_.use_leaves && leaves_;
    if (ctx_.bag <= 0) id ^= mix64((u64)ctx_.opp_face + 1);
    else if (!leaves) id = ~id;
    int at = 0;  // where it is, or else the one asked for longest ago
    for (int i = 0; i < TABS; ++i) {
      if (tab_id_[i] == id) {
        at = i;
        break;
      }
      if (tab_used_[i] < tab_used_[at]) at = i;
    }
    tab_used_[at] = ++tab_clock_;
    if (tab_id_[at] != id) {
      tab_id_[at] = id;
      fill_tab(tabs_[at], tile, nr, leaves);
      tabs_[at].stamp = ++stamps_;
    }
    return tabs_[at];
  }

  void fill_tab(RackTab& T, const u8* tile, int nr, bool leaves) const {
    struct Popcount {
      u8 of[128];
      constexpr Popcount() : of{} {
        for (int m = 1; m < 128; ++m) of[m] = (u8)(of[m >> 1] + (m & 1));
      }
    };
    static constexpr Popcount COUNT{};
    const bool bag = ctx_.bag > 0;
    const u32 full = (1u << nr) - 1;
    T.nr = nr;
    T.nplays = 0;
    T.asked = T.spells = 0;
    T.letters = 0;
    T.ntop = 0;
    u32 twins = 0;  // tiles that are the same as the one before
    u8 by_points[RACK_SIZE];
    u64 all = 0;
    int nblank = 0;
    for (int i = 0; i < nr; ++i) {
      const int L = tile[i];
      if (i && tile[i - 1] == L) twins |= 1u << i;
      all += lex_->lkey[L];
      nblank += L == BLANK;
      if (L) T.letters |= 1u << L;
      int j = i;
      for (; j > 0 && TILE_SCORE[tile[by_points[j - 1]]] < TILE_SCORE[L]; --j) by_points[j] = by_points[j - 1];
      by_points[j] = (u8)i;
    }
    T.blank = nblank > 0;
    u8 place[RACK_SIZE];  // a tile's place by points
    for (int j = 0; j < nr; ++j) {
      const int L = tile[by_points[j]], points = TILE_SCORE[L];
      place[by_points[j]] = (u8)j;
      if (!L) continue;
      if (!T.ntop || T.top[T.ntop - 1] != points) {
        T.top[T.ntop] = points;
        T.top_letters[T.ntop++] = 0;
      }
      T.top_letters[T.ntop - 1] |= 1u << L;
    }
    // For every set of tiles kept (bit i: tile i): its place among the leaves of as many tiles, the key of the others and
    // which these are by points; and for every set of tiles by points, their points, highest first, a byte each.
    u32 rank[128];
    u64 key[128], points[128];
    u8 played[128];
    rank[0] = 0;
    key[0] = all;
    played[0] = (u8)full;
    points[0] = 0;
    for (int i = 0; i < nr; ++i) {
      const u32 bit = 1u << i;
      const u64 lk = lex_->lkey[tile[i]], by = (u64)TILE_SCORE[tile[by_points[i]]];
      const u8 out = (u8)(1u << place[i]);
      u32 add[RACK_SIZE] = {};  // (seven tiles have no rank)
      for (int j = 0; j < LeaveKeys::MAX; ++j) add[j] = LEAVE_KEYS.place[tile[i]][j];
      for (u32 m = 0; m < bit; ++m) key[bit + m] = key[m] - lk;
      for (u32 m = 0; m < bit; ++m) played[bit + m] = played[m] ^ out;
      for (u32 m = 0; m < bit; ++m) rank[bit + m] = rank[m] + add[COUNT.of[m]];
      for (u32 m = 0; m < bit; ++m) points[bit + m] = points[m] | by << (8 * COUNT.of[m]);
    }
    const float* value = leaves ? leaves_->data() : nullptr;
    const auto cost = [&](u32 m) {  // of keeping tiles, once the bag is empty
      int face = 0;
      for (int i = 0; i < nr; ++i) face += (m >> i & 1u) * TILE_SCORE[tile[i]];
      return -STATIC_PARAMS.not_out_mult * (float)face - STATIC_PARAMS.not_out_const;
    };
    T.pass = !bag ? cost(full) : (value && nr <= LeaveKeys::MAX ? value[LEAVE_KEYS.first[nr] + rank[full]] : 0.f) - STATIC_PARAMS.pass_penalty;
    // The different choices of tiles to keep, by how many the others are; of twins, the first ones are kept.
    u8 kept[SUBSETS];
    for (int k = 0; k <= RACK_SIZE; ++k) T.n[k] = 0;
    for (u32 m = 0; m < full; ++m) {
      const int k = nr - COUNT.of[m];
      kept[AT[k] + T.n[k]] = (u8)m;
      T.n[k] += (m & twins & ~(m << 1)) == 0;
    }
    for (float& v : T.one) v = -1e30f;
    T.exchange = -1e30f;
    int front = 0;
    for (int k = 1; k <= RACK_SIZE; ++k) {
      T.front_at[k] = front;
      const int n = T.n[k];
      if (!n) continue;
      const u8* sets = kept + AT[k];
      float* rest = T.rest + AT[k];
      u64* keys = T.key + AT[k];
      u8* blanks = T.blanks + AT[k];
      alignas(16) u64 p[40];  // the points of the tiles played, as above
      if (!bag) {
        for (int f = 0; f < n; ++f) rest[f] = sets[f] ? cost(sets[f]) : (float)(2 * ctx_.opp_face);
      } else if (value) {
        const float* of = value + LEAVE_KEYS.first[nr - k];  // (0 for nothing kept)
        for (int f = 0; f < n; ++f) rest[f] = of[rank[sets[f]]];
      } else {
        for (int f = 0; f < n; ++f) rest[f] = 0.f;
      }
      for (int f = 0; f < n; ++f) {
        keys[f] = key[sets[f]];
        blanks[f] = (u8)(nblank - COUNT.of[sets[f] & ((1u << nblank) - 1)]);
        p[f] = points[played[sets[f]]];
      }
      for (int f = n; f & 7; ++f) {  // the search takes them eight at a time
        rest[f] = -1e30f;
        p[f] = 0;
      }
      i16* rows = T.points + POINTS_AT[k];
      for (int f = 0; f < n; f += 8) turn_points(p + f, rows + f, k, WIDE[k]);
      if (k == 1)  // the bound of a single tile looks at the letters that fit, and has no front
        for (int f = 0; f < n; ++f) T.one[tile[highest_bit(full ^ sets[f])]] = rest[f];
      // The front: again and again the choice with the highest rest, less all that it beats in every tile's points as well.
      constexpr u64 HIGH = 0x8080808080808080ULL;
      int best = highest_of(rest, n);
      T.exchange = std::max(T.exchange, rest[best]);
      u64 left = k == 1 ? 0 : (1ull << n) - 1;
      while (left) {
        const u64 b = p[best] | HIGH;
        T.front_rest[front] = rest[best];
        for (int j = 0; j < 8; ++j) T.front[front][j] = (i16)((p[best] >> (8 * j)) & 0xFF);
        ++front;
        u64 more = 0;
        best = -1;
        for (u64 s = left; s; s &= s - 1) {
          const int f = lowest_bit64(s);
          if (((b - p[f]) & HIGH) == HIGH) continue;
          more |= 1ull << f;
          if (best < 0 || rest[f] > rest[best]) best = f;
        }
        left = more;
      }
    }
    T.front_at[RACK_SIZE + 1] = front;
  }

  // The place of the first of the highest of n numbers (which go on to a multiple of four with lower ones).
  static int highest_of(const float* v, int n) {
#if defined(TILEFISH_SSE2)
    __m128 m = _mm_load_ps(v);
    for (int f = 4; f < n; f += 4) m = _mm_max_ps(m, _mm_load_ps(v + f));
    m = _mm_max_ps(m, _mm_shuffle_ps(m, m, 0x4E));
    m = _mm_max_ps(m, _mm_shuffle_ps(m, m, 0xB1));
    for (int f = 0;; f += 4) {
      const int at = _mm_movemask_ps(_mm_cmpeq_ps(m, _mm_load_ps(v + f)));
      if (at) return f + lowest_bit64((u64)at);
    }
#else
    return (int)(std::max_element(v, v + n) - v);
#endif
  }

  // Eight numbers whose k lowest bytes are points, turned into k rows of eight, `wide` apart.
  static void turn_points(const u64* p, i16* rows, int k, int wide) {
#if defined(TILEFISH_SSE2)
    const auto two_at = [p](int i) { return _mm_load_si128((const __m128i*)&p[i]); };
    const __m128i a = two_at(0), b = two_at(2), c = two_at(4), d = two_at(6);
    // bytes 0, 1, ... of the first two numbers in turn, and so on
    const __m128i ab = _mm_unpacklo_epi8(a, _mm_unpackhi_epi64(a, a)), cd = _mm_unpacklo_epi8(b, _mm_unpackhi_epi64(b, b));
    const __m128i ef = _mm_unpacklo_epi8(c, _mm_unpackhi_epi64(c, c)), gh = _mm_unpacklo_epi8(d, _mm_unpackhi_epi64(d, d));
    const __m128i ad = _mm_unpacklo_epi16(ab, cd), eh = _mm_unpacklo_epi16(ef, gh);  // bytes 0 to 3 of the first four, of the others
    const __m128i AD = _mm_unpackhi_epi16(ab, cd), EH = _mm_unpackhi_epi16(ef, gh);  // bytes 4 to 7
    const __m128i two[4] = {_mm_unpacklo_epi32(ad, eh), _mm_unpackhi_epi32(ad, eh), _mm_unpacklo_epi32(AD, EH), _mm_unpackhi_epi32(AD, EH)};
    const __m128i zero = _mm_setzero_si128();
    for (int j = 0; j < k; ++j)
      _mm_store_si128((__m128i*)(rows + j * wide), j & 1 ? _mm_unpackhi_epi8(two[j >> 1], zero) : _mm_unpacklo_epi8(two[j >> 1], zero));
#else
    for (int j = 0; j < k; ++j)
      for (int f = 0; f < 8; ++f) rows[j * wide + f] = (i16)((p[f] >> (8 * j)) & 0xFF);
#endif
  }

  // The spans to search, in lists by whole points of their bounds: list b holds bounds from BUCKET_LO + b up to the next.
  struct Item {
    float bound;
    float tried;     // its choices with bounds as high as this have been tried
    int span, next;  // its number in spans_, and the next one in its list (-1: none)
    u16 line;
    i16 cap;         // what the tiles played can score at most, given the letters that fit
  };
  static constexpr int NBUCKET = 512;
  static constexpr float BUCKET_LO = -128.f;
  std::vector<Item> items_;
  std::vector<int> buckets_;  // the first in each list
  int bottom_ = NBUCKET;      // the lowest list in use
  static int bucket_of(float bound) {
    const float x = bound - BUCKET_LO;
    return x < 0.f ? 0 : (x >= (float)(NBUCKET - 1) ? NBUCKET - 1 : (int)x);
  }
  Play found_;  // the best play so far
  // Of plays worth the same: the one in the span with the higher bound (by whole points), then in a column rather than a
  // row, in the last line, the last span of it, with the first choice of tiles.
  u64 order_of(float bound, int line, int span, int choice) const {
    const Line& Q = lines_[line];
    return (u64)bucket_of(bound) << 28 | (u64)(Q.dir * N + Q.at) << 20 | (u64)spans_[span].number << 8 | (u64)(255 - choice);
  }

  // Sum of the products of eight points and eight multipliers.
#if defined(TILEFISH_SSE2)
  static int dot8(const i16* points, __m128i eff) {
    __m128i s = _mm_madd_epi16(_mm_load_si128((const __m128i*)points), eff);
    s = _mm_add_epi32(s, _mm_shuffle_epi32(s, 0x4E));
    return _mm_cvtsi128_si32(_mm_add_epi32(s, _mm_shuffle_epi32(s, 0xB1)));
  }
#else
  static int dot8(const i16* points, const u8* eff) {
    int s = 0;
    for (int j = 0; j < 8; ++j) s += points[j] * eff[j];
    return s;
  }
#endif

  // Puts the spans of line q whose bounds are up to the best play so far into the lists, which hold n already; highest:
  // of all the bounds on the line.
  int list_spans(RackTab& T, int q, int n, int& top, float& highest) {
    const Line& Q = lines_[q];
    if (items_.size() < (size_t)(n + Q.n)) items_.resize((size_t)(n + Q.n) * 2);
    // Squares where no tile of the rack fits, and those where its best tile does not: how much less another one makes.
    u32 bad = 0, low = 0;
    int less[N], lessw[N];
    const int most = T.ntop ? T.top[0] : 0;
    const u32 best_letters = T.ntop ? T.top_letters[0] : 0;
    for (u32 s = Q.tight; s; s &= s - 1) {
      const int p = lowest_bit64(s);
      const u32 x = Q.x[p];
      if (x & best_letters) continue;
      if (!(x & T.letters) && !T.blank) {
        bad |= 1u << p;
        continue;
      }
      int i = 1;
      while (i < T.ntop && !(x & T.top_letters[i])) ++i;
      const int d = most - (i < T.ntop ? T.top[i] : 0);  // (0 points: only a blank fits)
      low |= 1u << p;
      less[p] = d * Q.lm[p];
      lessw[p] = d * Q.lw[p];
    }
    const float bar = std::max(found_.equity, -1e29f);
    float high = -1e30f;
    const int nr = T.nr;
    Item* const items = items_.data();
    int* const buckets = buckets_.data();
    for (int i = Q.first, end = Q.first + Q.n; i < end; ++i) {
      const Span& S = spans_[i];
      const int k = S.k;
      if (k > nr || (S.tight & bad)) continue;
      if (k == RACK_SIZE && S.through < 32 && !seven(T, S.through)) continue;  // seven tiles are played in a line whole or not at all
      int cap = most * S.sum;
      for (u32 s = S.tight & low; s; s &= s - 1) {
        const int p = lowest_bit64(s);
        cap -= less[p] * S.wmul + lessw[p];
      }
      float var = -1e30f;
      if (k == 1) {
        const u32 x = Q.x[S.pos[0]];
        for (u32 m = x & T.letters; m; m &= m - 1) {
          const int L = lowest_bit64(m);
          var = std::max(var, (float)(TILE_SCORE[L] * S.eff[0]) + T.one[L]);
        }
        if (T.blank) var = std::max(var, T.one[BLANK]);
      } else {
#if defined(TILEFISH_SSE2)
        const __m128i eff = _mm_unpacklo_epi8(_mm_loadl_epi64((const __m128i*)S.eff), _mm_setzero_si128());
#else
        const u8* eff = S.eff;
#endif
        for (int f = T.front_at[k], stop = T.front_at[k + 1]; f < stop; ++f)
          var = std::max(var, (float)std::min(dot8(T.front[f], eff), cap) + T.front_rest[f]);
      }
      const float bound = (float)S.fixed + var;
      high = std::max(high, bound);
      if (bound < bar) continue;
      const int b = bucket_of(bound);
      items[n] = Item{bound, 1e30f, i, buckets[b], (u16)q, (i16)cap};
      buckets[b] = n++;
      top = std::max(top, b);
      bottom_ = std::min(bottom_, b);
    }
    highest = high;
    return n;
  }

  // The bounds of the choices of K tiles in a span; returned, as bits: those with bounds from `from` on and below
  // `below`; next: the highest bound under `from`.
  template <int K>
  static u64 choices(const RackTab& T, const Span& S, int cap, float from, float below, float* bound, float& next) {
    const i16* points = T.points + POINTS_AT[K];
    const float* rest = T.rest + AT[K];
    const int n = T.n[K];
    u64 out = 0;
#if defined(TILEFISH_SSE2)
    __m128i eff[K];
    for (int j = 0; j < K; ++j) eff[j] = _mm_set1_epi16(S.eff[j]);
    const __m128i caps = _mm_set1_epi16((i16)cap), fixed = _mm_set1_epi16(S.fixed), zero = _mm_setzero_si128();
    const __m128 lowest = _mm_set1_ps(from), limit = _mm_set1_ps(below), none = _mm_set1_ps(-1e30f);
    __m128 high = none;
    const auto take = [&](__m128 v, float* to) {
      const __m128 up = _mm_cmpge_ps(v, lowest);
      _mm_store_ps(to, v);
      high = _mm_max_ps(high, _mm_or_ps(_mm_andnot_ps(up, v), _mm_and_ps(up, none)));
      return _mm_movemask_ps(_mm_and_ps(up, _mm_cmplt_ps(v, limit)));
    };
    for (int f = 0; f < n; f += 8) {
      __m128i d = _mm_mullo_epi16(_mm_load_si128((const __m128i*)(points + f)), eff[0]);
      for (int j = 1; j < K; ++j)
        d = _mm_add_epi16(d, _mm_mullo_epi16(_mm_load_si128((const __m128i*)(points + j * WIDE[K] + f)), eff[j]));
      d = _mm_add_epi16(_mm_min_epi16(d, caps), fixed);
      const int lo = take(_mm_add_ps(_mm_cvtepi32_ps(_mm_unpacklo_epi16(d, zero)), _mm_load_ps(rest + f)), bound + f);
      const int hi = take(_mm_add_ps(_mm_cvtepi32_ps(_mm_unpackhi_epi16(d, zero)), _mm_load_ps(rest + f + 4)), bound + f + 4);
      out |= (u64)(lo | hi << 4) << f;
    }
    high = _mm_max_ps(high, _mm_shuffle_ps(high, high, 0x4E));
    next = _mm_cvtss_f32(_mm_max_ps(high, _mm_shuffle_ps(high, high, 0xB1)));
#else
    next = -1e30f;
    for (int f = 0; f < n; ++f) {
      int d = 0;
      for (int j = 0; j < K; ++j) d += points[j * WIDE[K] + f] * S.eff[j];
      bound[f] = (float)(S.fixed + std::min(d, cap)) + rest[f];
      if (bound[f] < from) next = std::max(next, bound[f]);
      else out |= (u64)(bound[f] < below) << f;
    }
#endif
    return out;
  }

  // A span as the words tried there see it.
  struct Shape {
    int line, span, choice;
    float bound;
    const Line* Q;
    const Span* S;
    u64 through[2], where[2];  // the letters played through and their places, a byte a square from the span's first on
    int eff[RACK_SIZE];        // what a tile's points are multiplied by on the squares to fill (Span::pos)
  };
  void shape(Shape& H, const Item& I) const {
    const Line& Q = lines_[I.line];
    const Span& S = spans_[I.span];
    H.line = I.line;
    H.span = I.span;
    H.bound = I.bound;
    H.Q = &Q;
    H.S = &S;
    std::memcpy(H.through, Q.t + S.lo, sizeof H.through);
    const int len = S.hi - S.lo + 1;
    if (len <= 8) {
      H.through[1] = 0;
      if (len < 8) H.through[0] &= (1ull << (8 * len)) - 1;
    } else if (len < 16) {
      H.through[1] &= (1ull << (8 * (len - 8))) - 1;
    }
    for (int i = 0; i < 2; ++i)  // letters are at most 26: a byte is not zero if adding 127 sets its highest bit
      H.where[i] = (((H.through[i] + 0x7F7F7F7F7F7F7F7FULL) & 0x8080808080808080ULL) >> 7) * 0xFF;
    for (int i = 0; i < S.k; ++i) H.eff[i] = Q.lm[S.pos[i]] * S.wmul + Q.lw[S.pos[i]];
  }

  // The words that so many of the tiles left spell together with those played through, wherever they are.  An endgame
  // asks for the same ones again and again: a new line mostly has the old tiles in it.
  struct Fill {
    u8 letters[N] = {};
    u8 face = 0;               // as in LinePlay (sixteen bytes to here)
    u64 used = 0;
    u32 word = 0;
    u8 blank = 0, blank2 = 0;  // the letters blanks stand for (0: none)
  };
  struct Fills {
    u64 key = 0;  // of the tiles played through, the number of tiles and the choices (0: none)
    u32 first = 0, n = 0;
  };
  std::vector<Fill> fill_;
  std::vector<Fills> fills_;
  size_t nfills_ = 0;
  static constexpr size_t MAX_FILLS = (size_t)1 << 17;  // before all are forgotten
  size_t max_fills_ = MAX_FILLS;
  size_t max_fill_ = 0;  // with less to remember, `fill_` ends a little below a power of two, before it takes twice the room
  Fills fills(const Choices& C, const Choice* choice, const Span& S) {
    const u64 key = S.key + C.salt + (u64)S.k * 0x9E3779B97F4A7C15ULL;
    const bool full = max_fill_ && fill_.size() > max_fill_;
    if (full || nfills_ * 2 >= fills_.size()) {  // twice the room, or everything afresh
      const bool afresh = full || nfills_ >= max_fills_ || fill_.size() > 4 * max_fills_;
      std::vector<Fills> old(afresh || fills_.empty() ? (size_t)1 << 12 : fills_.size() * 2);
      old.swap(fills_);
      if (afresh) {
        old.clear();
        fill_.clear();
        nfills_ = 0;
      }
      for (const Fills& f : old)
        if (f.key) *fills_at(f.key) = f;
    }
    Fills* f = fills_at(key);
    if (f->key != key) {
      f->key = key;
      f->first = (u32)fill_.size();
      for (int c = C.first[S.k]; c < C.first[S.k + 1]; ++c) find_fills(choice[c], S);
      f->n = (u32)fill_.size() - f->first;
      ++nfills_;
    }
    return *f;
  }
  Fills* fills_at(u64 key) {
    const size_t mask = fills_.size() - 1;
    size_t h = (size_t)(key >> 24) & mask;
    while (fills_[h].key && fills_[h].key != key) h = (h + 1) & mask;
    return &fills_[h];
  }
  void find_fills(const Choice& c, const Span& S) {
    const size_t len = (size_t)(S.hi - S.lo + 1);
    const u64 key = c.key + S.key;
    const auto put = [&](u32 word, int L1, int L2) {
      fill_.emplace_back();
      Fill& e = fill_.back();
      std::memcpy(e.letters, lex_->wl_letters.data() + word, len);
      e.word = word;
      e.used = c.used;
      e.face = c.face;
      e.blank = (u8)L1;
      e.blank2 = (u8)L2;
    };
    u32 w = 0;
    if (!c.blanks) {
      if (lex_->spell0.has(key))
        for (int n = lex_->amap0.find(key, w); n > 0; --n, w += (u32)len) put(w, 0, 0);
    } else if (c.blanks == 1) {
      if (lex_->spell1.has(key))
        for (int n = lex_->amap1.find(key, w); n > 0; --n, ++w) put(lex_->wl_blank[w] & 0xFFFFFFu, (int)(lex_->wl_blank[w] >> 24), 0);
    } else {
      for (int L = 1; L < NLET; ++L) {
        if (!lex_->spell1.has(key + lex_->lkey[L])) continue;
        for (int n = lex_->amap1.find(key + lex_->lkey[L], w); n > 0; --n, ++w) {
          const int M = (int)(lex_->wl_blank[w] >> 24);
          if (M >= L) put(lex_->wl_blank[w] & 0xFFFFFFu, M, L);
        }
      }
    }
  }

  // Whether a word's letters fit on the squares to fill where not every letter does.
  static inline bool letters_fit(const Shape& H, const u8* w) {
    for (u32 s = H.S->tight; s; s &= s - 1) {
      const int p = lowest_bit64(s);
      if (!((H.Q->x[p] >> w[p - H.S->lo]) & 1u)) return false;
    }
    return true;
  }

  // A word that the tiles spell, one letter (or two) of it played by a blank (0: none): the best play so far?
  void try_word(const Shape& H, u32 word, int letter, int letter2, float rest) {
    const Span& S = *H.S;
    const u8* w = lex_->wl_letters.data() + word;
    if (S.through) {
      u64 a[2];
      std::memcpy(a, w, sizeof a);
      if (((a[0] ^ H.through[0]) & H.where[0]) | ((a[1] ^ H.through[1]) & H.where[1])) return;
    }
    if (!letters_fit(H, w)) return;
    // A blank goes where its letter counts least.
    int at = -1, at2 = -1;
    const auto lowest = [&](int L, int taken) {
      int best = -1;
      for (int i = 0; i < S.k; ++i)
        if (w[S.pos[i] - S.lo] == L && i != taken && (best < 0 || H.eff[i] < H.eff[best])) best = i;
      return best;
    };
    if (letter) at = lowest(letter, -1);
    if (letter2) at2 = lowest(letter2, at);
    int score = S.fixed;
    for (int i = 0; i < S.k; ++i)
      if (i != at && i != at2) score += TILE_SCORE[w[S.pos[i] - S.lo]] * H.eff[i];
    const float eq = (float)score + rest;
    if (eq < found_.equity) return;
    const u64 order = order_of(H.bound, H.line, H.span, H.choice);
    if (eq == found_.equity && (found_.line < 0 || order <= found_.order)) return;
    found_.equity = eq;
    found_.rest = rest;
    found_.line = H.line;
    found_.span = H.span;
    found_.order = order;
    found_.number = 0;
    found_.word = word;
    found_.score = (i16)score;
    found_.blank = (signed char)(at < 0 ? -1 : S.pos[at]);
    found_.blank2 = (signed char)(at2 < 0 ? -1 : S.pos[at2]);
  }

  // Tries the choices of span number i of list b whose bounds belong there or up to SLACK points below, and puts the span
  // into the list of the next one.  (Without slack spans come up too often, and with none left behind too many are tried.)
  static constexpr float SLACK = 20.f;
  void search_span(RackTab& T, int i, int b) {
    Item& I = items_[i];
    const Span& S = spans_[I.span];
    const int k = S.k, len = S.hi - S.lo + 1;
    const float edge = b > 0 ? BUCKET_LO + (float)b - SLACK : -1e29f, from = std::max(edge, found_.equity);
    alignas(16) float bound[40];
    float next = 0;
    u64 in = 0;
    switch (k) {
      case 1: in = choices<1>(T, S, I.cap, from, I.tried, bound, next); break;
      case 2: in = choices<2>(T, S, I.cap, from, I.tried, bound, next); break;
      case 3: in = choices<3>(T, S, I.cap, from, I.tried, bound, next); break;
      case 4: in = choices<4>(T, S, I.cap, from, I.tried, bound, next); break;
      case 5: in = choices<5>(T, S, I.cap, from, I.tried, bound, next); break;
      case 6: in = choices<6>(T, S, I.cap, from, I.tried, bound, next); break;
      default: in = choices<7>(T, S, I.cap, from, I.tried, bound, next); break;
    }
    I.tried = from;
    // Those that may spell a word with the tiles played through: few do, and the filters tell at once.
    const u64* const keys = T.key + AT[k];
    const u8* const blanks = T.blanks + AT[k];
    u64 maybe = 0;
    if (!T.blank) {
      for (u64 s = in; s; s &= s - 1) {
        const int f = lowest_bit64(s);
        maybe |= (u64)lex_->spell0.has(keys[f] + S.key) << f;
      }
    } else {
      for (u64 s = in; s; s &= s - 1) {
        const int f = lowest_bit64(s);
        const u64 key = keys[f] + S.key;
        maybe |= (u64)(blanks[f] > 1 || (blanks[f] ? lex_->spell1.has(key) : lex_->spell0.has(key))) << f;
      }
    }
    if (maybe) {
      Shape H;
      shape(H, I);
      for (; maybe; maybe &= maybe - 1) {
        const int f = lowest_bit64(maybe);
        if (bound[f] < found_.equity) continue;  // a better play has been found since
        const u64 key = keys[f] + S.key;
        const float rest = T.rest[AT[k] + f];
        u32 w = 0;
        H.choice = f;
        if (!blanks[f]) {
          for (int n = lex_->amap0.find(key, w); n > 0; --n, w += (u32)len) try_word(H, w, 0, 0, rest);
        } else if (blanks[f] == 1) {
          for (int n = lex_->amap1.find(key, w); n > 0; --n) {
            const u32 e = lex_->wl_blank[w++];
            try_word(H, e & 0xFFFFFFu, (int)(e >> 24), 0, rest);
          }
        } else {
          // Two blanks: every letter for one of them, the map gives the other's; each pair of letters once.
          for (int L = 1; L < NLET; ++L) {
            if (!lex_->spell1.has(key + lex_->lkey[L])) continue;
            for (int n = lex_->amap1.find(key + lex_->lkey[L], w); n > 0; --n) {
              const u32 e = lex_->wl_blank[w++];
              if ((int)(e >> 24) >= L) try_word(H, e & 0xFFFFFFu, (int)(e >> 24), L, rest);
            }
          }
        }
      }
    }
    if (next >= found_.equity && next > -1e29f) {
      const int to = std::min(bucket_of(next), b - 1);
      I.next = buckets_[to];
      buckets_[to] = i;
      bottom_ = std::min(bottom_, to);
    }
  }

  // The tables on first use, and room in them for the lines of another position.
  void make_room() {
    if (tabs_.empty()) {
      tabs_.resize(TABS);
      std::memset(tab_id_, 0, sizeof tab_id_);
      buckets_.assign(NBUCKET, -1);
    }
    if (slots_.empty() || lines_.size() > MAX_LINES || spans_.size() > MAX_SPANS) {
      slots_.assign((size_t)1 << SLOT_BITS, Slot());
      lines_.clear();
      spans_.clear();
      known_.clear();
      for (RackTab& T : tabs_) {
        T.nplays = 0;
        T.stamp = ++stamps_;
      }
    }
  }

  Move best_by_words(const Board& b, const Rack& rack, const EvalCtx& ctx) {
    B_ = &b;
    ctx_ = ctx;
    make_room();
    RackTab& T = rack_tab(rack);
    const int tab = (int)(&T - tabs_.data());
    // The board's lines: rows, then columns.
    int lines[2 * N], nlines = 0, at[2 * N];
    if (b.empty()) {
      at[7] = lines[nlines++] = line_at(0, 7, true);
    } else {
      for (; nlines < 2 * N; ++nlines) at[nlines] = lines[nlines] = line_at(nlines / N, nlines % N, false);
    }
    // To begin with: the best exchange, or the best of the plays found before whose lines are still there.
    const bool exchange = ctx.allow_exchange && ctx.bag >= RACK_SIZE;
    found_.line = -1;
    found_.equity = exchange ? T.exchange : -1e30f;
    for (int i = 0; i < T.nplays && i < 8; ++i) {
      const Play& p = T.plays[i];
      const int o = (int)(p.order >> 20) & 31;
      if ((b.empty() && o != 7) || at[o] != p.line) continue;
      if (p.equity > found_.equity || (p.equity == found_.equity && found_.line >= 0 && p.order > found_.order)) found_ = p;
    }
    // The spans of the lines that may have something better.
    int n = 0, top = -1, listed = 0;
    bottom_ = NBUCKET;
    float high[2 * N];
    for (int i = 0; i < nlines; ++i) {
      const int q = lines[i];
      const Known& K = known_[(size_t)(q * TABS + tab)];
      if (K.rack == T.stamp && (K.most < found_.equity || (K.most == found_.equity && (found_.line < 0 || K.by == found_.number)))) continue;
      if (++lines_[q].uses == HOT) prune_line(q);
      n = list_spans(T, q, n, top, high[listed]);
      lines[listed++] = q;
    }
    spans_listed += n;
    lines_listed += listed;
    for (int k = top; k >= bottom_; --k) {
      // every bound left is below this list's upper edge (the top list has none)
      if (k < NBUCKET - 1 && BUCKET_LO + (float)(k + 1) <= found_.equity) break;
      for (int i = buckets_[k], next; i >= 0; i = next) {
        next = items_[i].next;
        if (items_[i].bound < found_.equity) continue;
        ++spans_searched;
        search_span(T, i, k);
      }
    }
    for (int k = bottom_; k <= top; ++k) buckets_[k] = -1;
    best_eq_ = found_.equity;
    if (found_.line >= 0 && !found_.number) {  // a new one
      found_.number = ++numbers_;
      T.plays[T.nplays++ & 7] = found_;
    }
    for (int i = 0; i < listed; ++i) {
      Known& K = known_[(size_t)(lines[i] * TABS + tab)];
      K.rack = T.stamp;
      K.most = std::min(high[i], best_eq_);
      K.by = high[i] < best_eq_ || found_.line < 0 ? 0 : found_.number;
    }
    Move m;
    if ((ctx.add_pass && T.pass > best_eq_) || best_eq_ <= -1e29f) {
      m.equity = T.pass;
      rest_ = 0.f;
      return m;
    }
    if (found_.line < 0) {  // an exchange: this one is the best of
      setup(b, rack, ctx);
      mode_ = GEN_BEST;
      gen_exchanges();
      rest_ = best_eq_;
      return best_;
    }
    const Line& Q = lines_[found_.line];
    const Span& S = spans_[found_.span];
    const u8* w = lex_->wl_letters.data() + found_.word;
    m.type = MT_PLACE;
    m.dir = Q.dir;
    m.row = Q.dir == 0 ? Q.at : S.lo;
    m.col = Q.dir == 0 ? S.lo : Q.at;
    m.len = (u8)(S.hi - S.lo + 1);
    m.ntiles = S.k;
    for (int i = 0; i < S.k; ++i) {
      const int p = S.pos[i];
      m.tiles[p - S.lo] = (u8)(w[p - S.lo] | (p == found_.blank || p == found_.blank2 ? BLANK_BIT : 0));
    }
    m.score = (i16)found_.score;
    m.equity = best_eq_;
    rest_ = ctx.bag > 0 ? found_.rest : 0.f;
    return m;
  }

  float pass_equity() {
    if (ctx_.bag > 0) return (nr_ <= 6 ? leave_val(full_mask_) : 0.f) - STATIC_PARAMS.pass_penalty;
    leave_val(full_mask_);
    return -(STATIC_PARAMS.not_out_mult * (float)lf_[full_mask_] + STATIC_PARAMS.not_out_const);
  }

  void rec(int col, u32 list, int lsum, int wmul, int xsum, int leftmost) {
    const u8 cur = lt_[col];
    if (cur) {
      const u32 a = lex_->find(list, cur & 31);
      if (a) {
        strip_[col] = 0;
        go_on(col, lex_->nodes[a], lsum + tile_face(cur), wmul, xsum, leftmost);
      }
      return;
    }
    if (!rack_left_) return;
    // Letters we could put here: allowed by the cross-check and available on the rack.
    const u32 avail = lx_[col] & (rk_[BLANK] ? ALL_LETTERS : rack_mask_);
    if (!avail) return;
    const int max_label = highest_bit(avail);
    const u32* nodes = lex_->nodes.data();
    const int lm = llm_[col], wm = lwm_[col], xs = lxs_[col];
    for (u32 i = list;; ++i) {
      const u32 v = nodes[i];
      const int L = Lexicon::label(v);
      if (L > max_label) break;  // arcs are sorted by label
      if ((avail >> L) & 1u) {
        if (rk_[L]) {
          take(L);
          strip_[col] = (u8)L;
          const int ls = TILE_SCORE[L] * lm;
          go_on(col, v, lsum + ls, wmul * wm, xs >= 0 ? xsum + (xs + ls) * wm : xsum, leftmost);
          untake(L);
        }
        if (rk_[BLANK]) {
          take(BLANK);
          strip_[col] = (u8)(L | BLANK_BIT);
          go_on(col, v, lsum, wmul * wm, xs >= 0 ? xsum + xs * wm : xsum, leftmost);
          untake(BLANK);
        }
      }
      if (Lexicon::is_end(v)) break;
    }
  }

  void go_on(int col, u32 v, int lsum, int wmul, int xsum, int leftmost) {
    const u32 next = Lexicon::child(v);
    const bool acc = Lexicon::accepts(v);
    if (col <= anchor_) {
      const bool no_left = (col == 0) || lt_[col - 1] == 0;
      if (acc && no_left && no_right_) record(col, anchor_, lsum, wmul, xsum);
      if (!next) return;
      if (col > 0 && col - 1 != last_anchor_) rec(col - 1, next, lsum, wmul, xsum, col - 1);
      if (no_left && anchor_ < N - 1) {
        const u32 sv = lex_->nodes[next];
        if (Lexicon::label(sv) == SEP) {
          const u32 nl = Lexicon::child(sv);
          if (nl) rec(anchor_ + 1, nl, lsum, wmul, xsum, col);
        }
      }
    } else {
      const bool no_right = (col == N - 1) || lt_[col + 1] == 0;
      if (acc && no_right) record(leftmost, col, lsum, wmul, xsum);
      if (next && col < N - 1) rec(col + 1, next, lsum, wmul, xsum, leftmost);
    }
  }

  void record(int start, int end, int lsum, int wmul, int xsum) {
    const int tp = tiles_played_;
    if (dir_ == 1 && tp == 1) {
      // A lone tile that also forms an across word was already generated by the across pass.
      for (int k = start; k <= end; ++k)
        if (strip_[k]) {
          if (lxs_[k] >= 0) return;
          break;
        }
    }
    const int score = lsum * wmul + xsum + (tp == RACK_SIZE ? BINGO_BONUS : 0);
    const float eq = equity(score, mask_);
    if (mode_ == GEN_BEST) {
      if (eq <= best_eq_) return;
      best_eq_ = eq;
      fill(best_, start, end, score, eq);
    } else {
      out_->emplace_back();
      fill(out_->back(), start, end, score, eq);
    }
  }

  void fill(Move& m, int start, int end, int score, float eq) {
    m.type = MT_PLACE;
    m.dir = (u8)dir_;
    if (dir_ == 0) {
      m.row = (u8)line_;
      m.col = (u8)start;
    } else {
      m.row = (u8)start;
      m.col = (u8)line_;
    }
    m.len = (u8)(end - start + 1);
    std::memcpy(m.tiles, strip_ + start, m.len);
    if (m.len < N) std::memset(m.tiles + m.len, 0, N - m.len);
    m.ntiles = (u8)tiles_played_;
    m.score = (i16)score;
    m.equity = eq;
  }

  void gen_exchanges() {
    int dl[NLET], dc[NLET], nd = 0;
    for (int L = 0; L < NLET; ++L)
      if (rk_[L]) {
        dl[nd] = L;
        dc[nd] = rk_[L];
        ++nd;
      }
    int k[NLET] = {0};
    while (true) {
      int i = 0;
      while (i < nd) {
        if (k[i] < dc[i]) {
          ++k[i];
          break;
        }
        k[i] = 0;
        ++i;
      }
      if (i == nd) break;
      u32 kept = 0;
      int total = 0;
      for (int j = 0; j < nd; ++j) {
        const int keep = dc[j] - k[j];
        kept |= ((1u << keep) - 1u) << rstart_[dl[j]];
        total += k[j];
      }
      const float eq = leave_val(kept);
      if (mode_ == GEN_BEST) {
        if (eq <= best_eq_) continue;
        best_eq_ = eq;
        best_ = Move();
        fill_exchange(best_, dl, k, nd, total, eq);
      } else {
        out_->emplace_back();
        fill_exchange(out_->back(), dl, k, nd, total, eq);
      }
    }
  }

  static void fill_exchange(Move& m, const int* dl, const int* k, int nd, int total, float eq) {
    m.type = MT_EXCHANGE;
    m.len = (u8)total;
    m.ntiles = (u8)total;
    int p = 0;
    for (int j = 0; j < nd; ++j)
      for (int t = 0; t < k[j]; ++t) m.tiles[p++] = (u8)dl[j];
    for (; p < N; ++p) m.tiles[p] = 0;
    m.score = 0;
    m.equity = eq;
  }
};

inline void sort_by_equity(std::vector<Move>& v) {
  std::stable_sort(v.begin(), v.end(), [](const Move& a, const Move& b) { return a.equity > b.equity; });
}

}  // namespace tf
namespace tf {

// =====================================================================================
// §10  Game state and rules (WESPA / NASPA tournament rules)
// =====================================================================================
//
//  * 100 tiles, racks of 7, 50-point bingo bonus.
//  * Exchanges need at least 7 tiles in the bag.
//  * The game ends when a player plays out with the bag empty (they gain twice the
//    value of the opponent's rack in spread: + opp rack for them, - for the opponent),
//    or after six consecutive scoreless turns (each player loses their own rack value).

inline int draw_tile(Rack& bag, Rng& rng) {
  u32 x = rng.below((u32)bag.n);
  for (int L = 0; L < NLET; ++L) {
    if (x < (u32)bag.c[L]) {
      bag.sub(L);
      return L;
    }
    x -= (u32)bag.c[L];
  }
  return -1;
}

inline void fill_rack(Rack& rack, Rack& bag, Rng& rng) {
  while (rack.n < RACK_SIZE && bag.n > 0) rack.add(draw_tile(bag, rng));
}

// Tiles not visible to the holder of `rack`: full distribution - board - rack.
inline Rack unseen_from(const Board& b, const Rack& rack) {
  Rack u = Rack::full_distribution();
  for (int s = 0; s < NSQ; ++s)
    if (b.sq[s]) u.sub(tile_rack_code(b.sq[s]));
  u.sub_all(rack);
  return u;
}

struct GameEvent {
  int player;
  Move move;
  Rack rack_before;  // the mover's rack before the move (known in self-play/analysis)
  int score_after;
  std::string note;
  bool judgeable = true;  // false for an imported move whose rack the record does not give
  // Challenges (ui phony, ui bonus): a play with a word not in the lexicon that was
  // challenged off is a pass that remembers the play (`tried`, with the score it would have
  // made); `bonus` is what an unsuccessful challenge of this move added to its player's
  // score.
  bool phony = false;
  Move tried;
  int bonus = 0;
};

struct Game {
  Board board;
  Rack rack[2];
  int score[2] = {0, 0};
  Rack bag;
  int turn = 0;   // player to move
  int zeros = 0;  // consecutive scoreless turns
  bool over = false;
  int end_bonus[2] = {0, 0};
  std::vector<GameEvent> events;
  // What the player to move knows about the opponent's last move (for inference).
  bool has_last = false;
  Board board_before_last;
  Move last_move;

  void reset(Rng& rng) {
    board.clear();
    bag = Rack::full_distribution();
    for (int p = 0; p < 2; ++p) {
      rack[p].clear();
      score[p] = 0;
      end_bonus[p] = 0;
    }
    fill_rack(rack[0], bag, rng);
    fill_rack(rack[1], bag, rng);
    turn = 0;
    zeros = 0;
    over = false;
    events.clear();
    has_last = false;
  }

  // Applies a legal move for the player to move and draws replacement tiles.
  void apply(const Lexicon& lex, const Move& m, Rng& rng) {
    const int p = turn;
    GameEvent ev;
    ev.player = p;
    ev.move = m;
    ev.rack_before = rack[p];
    board_before_last = board;
    last_move = m;
    has_last = true;
    if (m.type == MT_PLACE) {
      board.place(lex, m);
      rack[p].sub_all(m.used());
      score[p] += m.score;
      fill_rack(rack[p], bag, rng);
    } else if (m.type == MT_EXCHANGE) {
      const Rack out = m.used();
      rack[p].sub_all(out);
      fill_rack(rack[p], bag, rng);
      bag.add_all(out);
    }
    zeros = (m.type == MT_PLACE && m.score != 0) ? 0 : zeros + 1;
    if (m.type == MT_PLACE && rack[p].n == 0 && bag.n == 0) {
      const int v = rack[1 - p].face();
      score[p] += v;
      score[1 - p] -= v;
      end_bonus[p] = v;
      end_bonus[1 - p] = -v;
      over = true;
    } else if (zeros >= 6) {
      for (int q = 0; q < 2; ++q) {
        const int v = rack[q].face();
        score[q] -= v;
        end_bonus[q] = -v;
      }
      over = true;
    }
    ev.score_after = score[p];
    events.push_back(ev);
    turn = 1 - p;
  }
};

// Everything the player to move is entitled to know, plus derived quantities.
struct Position {
  Board board;
  Rack rack;             // rack of the player to move
  int my_score = 0, opp_score = 0;
  int zeros = 0;         // consecutive scoreless turns so far
  Rack unseen;           // bag + opponent's rack (from the mover's point of view)
  int bag_n = 0;         // tiles in the bag
  int opp_n = 0;         // tiles on the opponent's rack
  // Optional: the opponent's last move and the board before it (enables inference).
  bool has_opp_last = false;
  Board board_before_opp;
  Move opp_last;

  void derive() {
    unseen = unseen_from(board, rack);
    opp_n = std::min(RACK_SIZE, unseen.n);
    bag_n = unseen.n - opp_n;
  }
  int spread() const { return my_score - opp_score; }

  // The same player's view right after making `m` and before drawing: `rack` holds the tiles kept, tiles
  // exchanged are back in the bag, and the opponent is to move.  (Positions the evaluation nets with
  // `view=after` judge; tools/selfplay.cpp makes their training inputs with this.)
  Position after(const Lexicon& lex, const Move& m) const {
    Position A = *this;
    if (m.type == MT_PLACE) A.board.place(lex, m);
    if (m.type != MT_PASS) A.rack.sub_all(m.used());
    if (m.type == MT_PLACE) A.my_score += m.score;
    A.zeros = m.type == MT_PLACE && m.score != 0 ? 0 : zeros + 1;
    A.has_opp_last = false;
    A.derive();
    return A;
  }

  static Position from_game(const Game& g) {
    Position P;
    const int p = g.turn;
    P.board = g.board;
    P.rack = g.rack[p];
    P.my_score = g.score[p];
    P.opp_score = g.score[1 - p];
    P.zeros = g.zeros;
    P.derive();
    if (g.has_last && !g.events.empty() && g.events.back().player != p) {
      P.has_opp_last = true;
      P.board_before_opp = g.board_before_last;
      P.opp_last = g.last_move;
    }
    return P;
  }
};

}  // namespace tf
namespace tf {

// =====================================================================================
// §11  Monte-Carlo simulation ("rollouts")
// =====================================================================================
//
//  For each candidate move and each iteration:
//    1. deal the opponent a rack from the unseen tiles (weighted by inference when
//       available) and shuffle the rest into a bag;
//    2. play the candidate, then let both sides play `plies` more turns with the static
//       evaluator;
//    3. record the spread gained (+ residual leave values) and the win probability of
//       the resulting position.
//  Every candidate sees exactly the same opponent rack and bag order in a given
//  iteration (common random numbers), so comparisons between candidates are paired
//  and luck largely cancels.  Candidates that are significantly worse than the leader
//  (paired z-test) are dropped early, focusing the remaining time on close decisions;
//  the closest challenger is never dropped, so the whole time budget goes into the
//  decision (a move's unused time is not saved for later).

struct SimParams {
  int plies = 2;
  int playout_bag = 7;        // with this many tiles or fewer in the bag, play out to the end
  int max_candidates = 20;
  int late_candidates = 0;    // with playout_bag tiles or fewer in the bag (0: max_candidates)
  int deep_k = 0;             // deeper second stage on this many finalists (0: off)
  int deep_plies = 4;
  double deep_frac = 0.5;     // share of simulation time spent on the first stage
  int max_iterations = 1000000;  // per candidate (in practice the clock decides)
  double time_limit = 5.0;    // seconds
  int threads = 1;
  bool win_objective = true;      // rank by win probability (else by spread/equity)
  double equity_tiebreak = 0.0008;  // win-objective: + this much per point of equity
  double prune_z = 2.4;           // successive-elimination threshold
  int min_iterations = 96;        // before any pruning
  int batch = 48;                 // iterations between pruning checks
  double shrink_tau = 4.0;        // prior: static equity is right to within ~this many points
  // The opponent's rack, when inference has nothing: a draw from the unseen tiles in which
  // each tile kept counts with odds exp(keep * its one-tile leave value), so good tiles are
  // likelier on the rack than in the bag (0: a uniform draw).  Applied with 1..keep_bag
  // tiles in the bag.
  double keep = 0.0;
  int keep_bag = 7;
  // Play-outs to the end: once the bag is empty, each side picks among its eg_k best static
  // moves the one that does best when both sides then play greedily to the end, instead
  // of the static best (0: static play to the end).
  int eg_k = 0;
  // A second judge of the finalists (docs/NEURAL.md, `nnblend`): the evaluation net looks at the
  // positions where their play-outs stop, beside the win model.  With more than playout_bag
  // tiles in the bag only.
  double nn_weight = 0;      // weight of the net's estimate beside the win model's (0: off)
  double nn_frac = 0.5;      // share of the move's time
  int nn_k = 6;              // finalists, at most
  double nn_margin = 0.03;   // ... and no further than this behind the leader (win probability)
  double nn_tau = 0.02;      // how far apart the two judges' differences between moves usually are (0: any)
  int nn_deals = 1000000;    // deals, at most (in practice the clock decides)
  // The net's look at every candidate before the first deal (docs/NEURAL.md, `nnprior`), which then stands in
  // for static equity as the prior.  Nets of the view after a move, with more than playout_bag tiles in the bag.
  double nn_prior = 0;        // weight of what it adds to the static evaluation (0: off)
  double nn_prior_tau = 3.0;  // how far off the two together usually are, in points (shrink_tau's part)
  // For short searches: candidates that the prior alone puts far behind are left out, and the time is cut into as
  // many rounds as it takes to halve the others down to two; after each, the better half goes on.
  bool halve = false;
  // With 2 to 7 tiles in the bag, if they are played out to the end: the choice is among all legal moves, at most so many
  // (Simulator::widen; 0: among the candidates, as before that).
  int wide = 0;
  u64 seed = 0;                   // 0 = random
  bool verbose = false;
};

// Fisher's noncentral hypergeometric distribution over racks: the weight of a rack is the
// product, over its tiles, of their letters' odds (times the number of ways to pick them
// from the unseen tiles).  build() tabulates the partial sums once per search; sample()
// then draws a rack exactly, letter by letter.
struct RackPrior {
  int n = 0;
  int cnt[NLET] = {0};
  double w[NLET] = {0};
  double g[NLET + 1][RACK_SIZE + 1] = {{0}};  // g[i][k]: weight of all k-tile picks from letters i..
  static double choose(int a, int b) {
    if (b < 0 || b > a) return 0;
    double r = 1;
    for (int i = 1; i <= b; ++i) r = r * (a - b + i) / i;
    return r;
  }
  void build(const Rack& unseen, int rack_n, const double* odds) {
    n = std::min(rack_n, unseen.n);
    for (int L = 0; L < NLET; ++L) {
      cnt[L] = unseen.c[L];
      w[L] = odds[L];
    }
    for (int k = 0; k <= RACK_SIZE; ++k) g[NLET][k] = k == 0 ? 1.0 : 0.0;
    for (int L = NLET - 1; L >= 0; --L)
      for (int k = 0; k <= RACK_SIZE; ++k) {
        double s = 0, wj = 1;
        for (int j = 0; j <= std::min(cnt[L], k); ++j, wj *= w[L]) s += choose(cnt[L], j) * wj * g[L + 1][k - j];
        g[L][k] = s;
      }
  }
  void sample(Rng& rng, Rack& out) const {
    out.clear();
    int k = n;
    for (int L = 0; L < NLET && k > 0; ++L) {
      const double u = rng.uniform() * g[L][k];
      double acc = 0, wj = 1;
      int pick = -1, last = 0;  // last: the largest feasible count, if rounding leaves u unmatched
      for (int j = 0; j <= std::min(cnt[L], k); ++j, wj *= w[L]) {
        const double t = choose(cnt[L], j) * wj * g[L + 1][k - j];
        if (t <= 0) continue;
        last = j;
        acc += t;
        if (u < acc) {
          pick = j;
          break;
        }
      }
      if (pick < 0) pick = last;
      out.add(L, pick);
      k -= pick;
    }
  }
};

struct SimCandidate {
  Move move;
  float static_eq = 0;
  std::vector<float> eq, win;
  int n = 0;
  bool active = true;
  double prior = NAN;  // what a net expects, in units of the objective (NaN: static equity is the prior)
  double post = 0;  // posterior objective relative to the most-simulated candidate (ranking key)
  double prior_w = NAN;  // share of the posterior's precision that comes from the static prior (0..1)
  double sim_diff = NAN;  // simulated difference from the reference candidate (objective units)
  double chance = NAN;    // of winning, as `Simulator::widen` sees it, which its order goes by (NaN: mean_win)
  double mean_eq() const {
    double s = 0;
    for (int i = 0; i < n; ++i) s += eq[i];
    return n ? s / n : 0;
  }
  double mean_win() const {
    double s = 0;
    for (int i = 0; i < n; ++i) s += win[i];
    return n ? s / n : 0;
  }
  double chance_shown() const { return std::isnan(chance) ? mean_win() : chance; }
  double se_eq() const { return se(eq); }
  double se_win() const { return se(win); }
  double objective(bool win_obj, double tb) const { return win_obj ? mean_win() + tb * mean_eq() : mean_eq(); }
  // Standard error of the difference between two candidates' mean win.  They share the draws they were both tried
  // on, so that part of the luck cancels; the one tried more often has the rest of its draws to itself.
  static double se_between(const SimCandidate& a, const SimCandidate& b) {
    if (a.n < b.n) return se_between(b, a);
    if (b.n < 2) return NAN;
    const double w = (double)b.n / a.n;
    double s = 0, s2 = 0, r = 0, r2 = 0;
    for (int i = 0; i < b.n; ++i) {
      const double d = w * a.win[i] - b.win[i];
      s += d;
      s2 += d * d;
    }
    for (int i = b.n; i < a.n; ++i) {
      r += a.win[i];
      r2 += (double)a.win[i] * a.win[i];
    }
    const int rest = a.n - b.n;
    double var = std::max(0.0, s2 / b.n - s / b.n * (s / b.n)) / (b.n - 1);
    if (rest > 1) var += (1 - w) * (1 - w) * std::max(0.0, r2 / rest - r / rest * (r / rest)) / (rest - 1);
    return std::sqrt(var);
  }

 private:
  double se(const std::vector<float>& v) const {
    if (n < 2) return 0;
    double s = 0, s2 = 0;
    for (int i = 0; i < n; ++i) {
      s += v[i];
      s2 += (double)v[i] * v[i];
    }
    const double m = s / n;
    const double var = std::max(0.0, s2 / n - m * m) * n / (n - 1);
    return std::sqrt(var / n);
  }
};

struct SimResult {
  std::vector<SimCandidate> cands;  // best first
  int began = 0;                    // `wide`: how many moves the search began with
  bool every_deal = false;          // ... and whether the best were tried on all the deals there are
  int iterations = 0;
  double seconds = 0;
  long positions = 0;
};

// Weighted list of possible opponent leaves (from inference).
struct OppModel {
  std::vector<Rack> leaves;
  std::vector<double> cum;  // cumulative weights
  int drawn = 0;            // tiles the opponent drew after the inferred play
  bool empty() const { return leaves.empty(); }
  const Rack& sample(Rng& rng) const {
    const double x = rng.uniform() * cum.back();
    const size_t i = std::upper_bound(cum.begin(), cum.end(), x) - cum.begin();
    return leaves[std::min(i, leaves.size() - 1)];
  }
};

class Simulator {
 public:
  Simulator(const Lexicon* lex, const LeaveTable* lt, const WinModel* wm) : lex_(lex), lt_(lt), wm_(wm) {}

  // Top candidates by static equity for position P (`generated`: how many legal moves there were).
  std::vector<Move> candidates(const Position& P, int max_n, int* generated = nullptr, const Move* keep = nullptr) const {
    MoveGen gen(lex_, lt_);
    std::vector<Move> all;
    EvalCtx ctx = ctx_for(P);
    gen.generate_all(P.board, P.rack, ctx, all);
    if (generated) *generated = (int)all.size();
    sort_by_equity(all);
    if (keep) {  // appended after the normal candidates if the cut would drop it
      for (int i = max_n; i < (int)all.size(); ++i)
        if (all[i].same_as(*keep)) {
          all[max_n] = all[i];
          ++max_n;
          break;
        }
    }
    if ((int)all.size() > max_n) all.resize(max_n);
    return all;
  }

  static EvalCtx ctx_for(const Position& P) {
    EvalCtx ctx;
    ctx.bag = P.bag_n;
    ctx.opp_face = P.bag_n == 0 ? P.unseen.face() : 0;
    ctx.allow_exchange = P.bag_n >= RACK_SIZE;
    return ctx;
  }

  // `priors`: what a net expects of each candidate, in units of the objective (null: static equity is the prior).
  SimResult run(const Position& P, const std::vector<Move>& cand_moves, const SimParams& sp, const OppModel* opp = nullptr,
                const std::function<void(const SimResult&)>& progress = nullptr, const std::vector<double>* priors = nullptr) const {
    SimResult R;
    const double t0 = now_s();
    const u64 seed = sp.seed ? sp.seed : time_seed();
    R.cands.resize(cand_moves.size());
    for (size_t i = 0; i < cand_moves.size(); ++i) {
      R.cands[i].move = cand_moves[i];
      R.cands[i].static_eq = cand_moves[i].equity;
      if (priors) R.cands[i].prior = (*priors)[i];
    }
    if (cand_moves.size() <= 1) {
      R.seconds = now_s() - t0;
      return R;
    }
    const int nthreads = std::max(1, sp.threads);
    // Near the end the game is decided by who goes out and who gets stuck: play it out.
    const int plies = P.bag_n <= sp.playout_bag ? std::max(sp.plies, 40) : sp.plies;
    const int egk = P.bag_n <= sp.playout_bag ? sp.eg_k : 0;
    RackPrior prior;
    const RackPrior* kp = nullptr;
    if (keep_active(P, sp, opp)) {
      prior.build(P.unseen, P.opp_n, keep_odds(sp.keep).data());
      kp = &prior;
    }
    std::vector<std::unique_ptr<MoveGen>> gens;
    for (int t = 0; t < nthreads; ++t) gens.emplace_back(new MoveGen(lex_, lt_));
    // Each candidate's board after it is played, set up once for all iterations.
    std::vector<Board> starts(R.cands.size(), P.board);
    for (size_t i = 0; i < R.cands.size(); ++i)
      if (R.cands[i].move.type == MT_PLACE) starts[i].place(*lex_, R.cands[i].move);
    std::atomic<long> positions{0};
    int iters = 0;
    int last_prune_check = 0;
    double per_iter = 0;  // seconds per iteration in the last batch
    SimParams rp = sp;    // for the ranking
    if (P.bag_n <= sp.playout_bag) rp.shrink_tau *= 2.5;  // static equity is a weaker guide near the end
    int rounds = 1, round = 1;  // `halve`: how many rounds there are, and the one the search is in
    if (sp.halve) {
      float best = R.cands[0].static_eq;
      for (const auto& c : R.cands) best = std::max(best, c.static_eq);
      leave_behind(R, rp, point_worth(P, best, sp));
      int field = 0;
      for (const auto& c : R.cands) field += c.active;
      while ((2 << (rounds - 1)) < field) ++rounds;
    }
    const auto last_iteration = [&](int r) { return (int)((long long)sp.max_iterations * r / rounds); };  // of round r
    while (true) {
      int n_active = 0;
      for (auto& c : R.cands) n_active += c.active;
      if (n_active <= 1) break;
      if (iters >= sp.max_iterations) break;
      if (now_s() - t0 >= sp.time_limit && iters > 0) break;
      const int batch = iters > 0 ? next_batch(iters, sp.time_limit * round / rounds - (now_s() - t0), per_iter, sp.batch, nthreads)
                                  : std::max(nthreads, std::min(sp.batch, 2 * nthreads));
      const double t_batch = now_s();
      const int it0 = iters;
      const int it1 = std::min(std::max(it0 + 1, last_iteration(round)), iters + batch);
      for (auto& c : R.cands)
        if (c.active) {
          c.eq.resize(it1);
          c.win.resize(it1);
        }
      std::atomic<int> next{it0};
      auto worker = [&](int tid) {
        MoveGen& gen = *gens[tid];
        while (true) {
          const int k = next.fetch_add(1);
          if (k >= it1) break;
          Deal deal;
          make_deal(P, seed, k, opp, kp, deal);
          for (auto& c : R.cands) {
            if (!c.active) continue;
            float e, w;
            const int done = simulate(P, starts[&c - R.cands.data()], deal, c.move, gen, plies,
                                      seed ^ (u64)k * 0x9E3779B97F4A7C15ULL, e, w, egk);
            c.eq[k] = e;
            c.win[k] = w;
            positions.fetch_add(done, std::memory_order_relaxed);
          }
        }
      };
      if (nthreads == 1) worker(0);
      else side_by_side(nthreads, worker);
      per_iter = (now_s() - t_batch) / std::max(1, it1 - it0);
      iters = it1;
      for (auto& c : R.cands)
        if (c.active) c.n = iters;
      if (iters >= sp.min_iterations && iters - last_prune_check >= std::max(sp.batch, iters / 16)) {
        last_prune_check = iters;
        prune(R, sp);
      }
      for (; round < rounds && (iters >= last_iteration(round) || now_s() - t0 >= sp.time_limit * round / rounds); ++round)
        better_half(R, rp);
      if (progress) progress(R);
    }
    R.iterations = iters;
    rank(R, rp);
    R.seconds = now_s() - t0;
    R.positions = positions.load();
    return R;
  }

  // What play-outs with static moves miss of a move with 2 to 7 tiles in the bag, in units of the chance of winning in a level
  // game (next to nothing in one that is all but decided): they think too little of leaving a few tiles in the bag, of having
  // few tiles on the rack once it is empty, and of static equity.  Fitted to 2,300 moves that play-outs with a search on every
  // turn and exact endgames have valued; half of the fit did best on others (experiments/README.md, section 26).
  static double unseen_worth(const Position& P, const Move& m, float best_equity) {
    static constexpr double LEFT[RACK_SIZE + 1] = {0, 0.34, 0.41, 0.45, 0.47, 0.47, 0.47, 0.47};
    const int played = m.type == MT_PLACE ? m.ntiles : 0;
    return 0.5 * (LEFT[std::max(0, std::min(RACK_SIZE, P.bag_n - played))] + 0.088 * played + 0.0029 * (m.equity - best_equity));
  }
  // So much of it a usual move has: it says which of two moves is better, and nothing about the chance of winning, of which such
  // play-outs even think a little too well.  Fitted to 1,194 moves that the same judge has valued (docs/HANDOVER.md).
  static double usual_worth(const Position& P) { return 0.31 + 0.02 * P.bag_n; }

  // `wide`, for 2 to 7 tiles in the bag: the best of all legal moves by play-outs to the end of the game, best first and at
  // most `hand_on` of them.  Static equity wants the bag emptied and so chooses candidates badly there: half of what the
  // engine lost with 30 of them it lost because the best move was not among them.  Here it only says which moves are left out
  // when there are too many for the time, and counts for a few deals.  All moves are played on the same deals; after each
  // round the better half goes on, until three or four are left for the last one, and every round has the same share of the
  // time (or of the iterations).  `tell` hears about once a second how things stand.  The moves `asked` about stay to the end,
  // so that they are tried as often as the best; with `only`, no others are tried.  One that would have been left out is a guest:
  // it does not count when the better half is taken, so that asking changes the choice among the others in nothing.
  SimResult widen(const Position& P, const SimParams& sp, const OppModel* opp, size_t hand_on,
                  const std::function<void(const SimResult&)>& tell = nullptr, const std::vector<Move>& asked = {}, bool only = false) const {
    static constexpr double PULL = 2, POINT = 0.012;  // static equity counts for so many deals, in which a point of it is worth so much
    static constexpr double SOFT = 0.5, BLUR = 12;    // beside the win itself: its chance if the final spread were off by so many points
    static constexpr int FIRST = 2;                   // the first round has time for so many deals, and one a thread, or fewer moves begin
    static constexpr size_t LAST = 2;                 // the last round is the one after which so many moves would be left
    const double t0 = now_s();
    const u64 seed = sp.seed ? sp.seed : time_seed();
    const int nthreads = std::max(1, sp.threads);
    const bool even = !opp || opp->empty();
    const int there_are = !even || P.unseen.n != RACK_SIZE + P.bag_n || P.bag_n > 3 ? 1 << 30 : P.bag_n == 2 ? 72 : 720;
    const int deals = std::min(sp.max_iterations, there_are);
    std::vector<Move> all = candidates(P, 1 << 30);
    SimResult R;
    if (all.empty()) return R;
    const float top_equity = all[0].equity;
    if (only) all = asked;
    std::vector<std::unique_ptr<MoveGen>> gens;
    for (int t = 0; t < nthreads; ++t) gens.emplace_back(new MoveGen(lex_, lt_));
    std::atomic<long> positions{0};
    const auto play_out = [&](const Board& start, const Move& m, const Deal& deal, int k, MoveGen& gen, float& e, float& w) {
      positions.fetch_add(simulate(P, start, deal, m, gen, 1000, seed ^ (u64)k * 0x9E3779B97F4A7C15ULL, e, w), std::memory_order_relaxed);
    };
    const auto deal_out = [&](int k, Deal& deal) {
      if (even) make_even_deal(P, seed, k, deal);
      else make_deal(P, seed, k, opp, nullptr, deal);
    };
    const auto shortlist = [&](size_t most) {
      if (all.size() <= most) return;
      // half of the places for the highest static equity, the others for the best of each number of tiles left in the bag
      std::vector<Move> some(all.begin(), all.begin() + (std::ptrdiff_t)(most / 2)), rest[RACK_SIZE + 1];
      for (size_t i = most / 2; i < all.size(); ++i) {
        const int left = all[i].type == MT_PLACE ? std::max(0, P.bag_n - (int)all[i].ntiles) : P.bag_n;
        rest[std::min(left, RACK_SIZE)].push_back(all[i]);
      }
      for (size_t k = 0; some.size() < most; ++k)
        for (const auto& r : rest)
          if (k < r.size() && some.size() < most) some.push_back(r[k]);
      all = some;
    };
    const auto rounds_for = [](size_t n) {
      int r = 1;
      while (n > (LAST << r)) ++r;
      return r;
    };
    shortlist((size_t)std::max(2, sp.wide));
    // How long a play-out takes here: some moves on two deals, of which the first fills the generator's tables.
    double cost = 0;
    for (int k = 0; k < 2; ++k) {
      const size_t few = std::min<size_t>(8, all.size());
      const double t = now_s();
      Deal deal;
      deal_out(k, deal);
      for (size_t j = 0; j < few; ++j) {
        const Move& m = all[j * all.size() / few];
        Board b = P.board;
        if (m.type == MT_PLACE) b.place(*lex_, m);
        float e, w;
        play_out(b, m, deal, k, *gens[0], e, w);
      }
      cost = std::max(1e-6, std::min((now_s() - t) / (double)few, 0.01));
    }
    shortlist((size_t)std::max(30.0, (sp.time_limit - (now_s() - t0)) * nthreads / cost / rounds_for(all.size()) / std::max(FIRST, nthreads)));
    const size_t invited = all.size();
    for (const Move& m : asked)
      if (std::none_of(all.begin(), all.end(), [&](const Move& x) { return x.same_as(m); })) all.push_back(m);
    std::vector<char> guest(all.size(), 0);
    std::fill(guest.begin() + (std::ptrdiff_t)invited, guest.end(), 1);
    const int rounds = rounds_for(invited);
    std::vector<SimCandidate> cands(all.size());
    std::vector<Board> starts(all.size(), P.board);
    std::vector<size_t> in(all.size()), out;  // those still in, and those that are not, best first
    std::vector<double> value(all.size());
    const auto stays = [&](size_t i) { return std::any_of(asked.begin(), asked.end(), [&](const Move& m) { return m.same_as(all[i]); }); };
    for (size_t i = 0; i < all.size(); ++i) {
      cands[i].move = all[i];
      cands[i].static_eq = all[i].equity;
      if (all[i].type == MT_PLACE) starts[i].place(*lex_, all[i]);
      in[i] = i;
    }
    int n = 0;  // deals that all of them have had
    double per_deal = cost * (double)in.size() / nthreads;
    const auto left = [&]() { return sp.time_limit - (now_s() - t0); };
    // Plays those still in on the deals from n to `to`; when time is up, a deal that not all of them have had is lost.
    const auto play = [&](int to) {
      const double t = now_s();
      const int from = n;
      for (size_t i : in) {
        cands[i].eq.resize((size_t)to);
        cands[i].win.resize((size_t)to);
      }
      std::vector<char> whole((size_t)(to - from), 0);
      std::atomic<int> next{from};
      const auto worker = [&](int tid) {
        for (int k = next.fetch_add(1); k < to; k = next.fetch_add(1)) {
          Deal deal;
          deal_out(k, deal);
          for (size_t i : in) {
            if (left() <= 0) return;
            play_out(starts[i], all[i], deal, k, *gens[(size_t)tid], cands[i].eq[(size_t)k], cands[i].win[(size_t)k]);
          }
          whole[(size_t)(k - from)] = 1;
        }
      };
      if (nthreads == 1) worker(0);
      else side_by_side(nthreads, worker);
      while (n < to && whole[(size_t)(n - from)]) ++n;
      if (n > from) per_deal = (now_s() - t) / (n - from);
      for (size_t i : in) {
        cands[i].eq.resize((size_t)n);
        cands[i].win.resize((size_t)n);
        cands[i].n = n;
      }
    };
    const auto rank = [&]() {
      double top = n > 0 ? 0 : 0.5;  // the chance of winning after the best of them
      for (size_t i : in) {
        const SimCandidate& c = cands[i];
        double won = 0, points = 0;
        for (size_t k = 0; k < (size_t)n; ++k) {
          won += (1 - SOFT) * c.win[k] + SOFT * 0.5 * std::erfc(-(P.spread() + c.eq[k]) / (BLUR * std::sqrt(2.0)));
          points += c.eq[k];
        }
        if (n > 0 && !guest[i]) top = std::max(top, std::min(1.0, won / n));
        cands[i].chance = n > 0 ? won / n : NAN;
        value[i] = (won + sp.equity_tiebreak * points + PULL * POINT * (c.static_eq - top_equity)) / (n + PULL);
      }
      for (size_t i : in) {
        const double open = 4 * top * (1 - top), worth = unseen_worth(P, all[i], top_equity);
        value[i] += open * worth;
        if (n > 0) cands[i].chance = std::max(0.0, std::min(1.0, cands[i].chance + open * (worth - usual_worth(P))));
      }
      std::stable_sort(in.begin(), in.end(), [&](size_t a, size_t b) { return value[a] > value[b]; });
    };
    const auto stands = [&]() {
      SimResult S;
      S.began = (int)all.size();
      S.iterations = n;
      S.every_deal = n >= there_are;
      S.seconds = now_s() - t0;
      S.positions = positions.load();
      for (const auto* list : {&in, &out})
        for (size_t i : *list) {
          if (S.cands.size() >= std::max<size_t>(1, hand_on) && !stays(i)) continue;
          S.cands.push_back(cands[i]);
          SimCandidate& c = S.cands.back();
          c.post = S.cands.size() < 2 ? 0 : std::min(S.cands[S.cands.size() - 2].post, value[i] - value[in[0]]);
          c.sim_diff = c.objective(true, sp.equity_tiebreak) - S.cands[0].objective(true, sp.equity_tiebreak);
        }
      return S;
    };
    double next_tell = 1;
    for (int round = 1; in.size() > 1; ++round) {
      const double until = left() * (1 - 1.0 / std::max(1, rounds - round + 1));  // what is to be left after this round
      const int share = std::max(1, (int)((long long)sp.max_iterations * round / rounds)), upto = std::min(deals, share);
      for (bool begun = false; n < upto && (!begun || left() > until); begun = true) {
        // half of the time left to the round, but at most five times the deals so far: a coarse clock may say that they took no time
        const double fit = 0.5 * std::max(0.0, left() - until) / std::max(1e-9, per_deal), most = n > 0 ? 4.0 * n + 64 : 2.0;
        const int batch = std::max(nthreads, (int)std::min(most, fit)), before = n;
        play(std::min(upto, n + batch));
        if (n == before) break;
        if (tell && now_s() - t0 >= next_tell) {
          next_tell = now_s() - t0 + 1;
          rank();
          tell(stands());
        }
      }
      rank();
      if (n >= deals || round >= rounds || left() <= 0) break;
      const size_t go = std::max(LAST, (size_t)(std::count_if(in.begin(), in.end(), [&](size_t i) { return !guest[i]; }) + 1) / 2);
      std::vector<size_t> on, off;
      size_t kept = 0;
      for (size_t i : in) {
        if (!guest[i] && kept >= go) {
          if (!stays(i)) {
            cands[i].active = false;
            off.push_back(i);
            continue;
          }
          guest[i] = 1;
        }
        kept += !guest[i];
        on.push_back(i);
      }
      if (off.empty()) continue;
      out.insert(out.begin(), off.begin(), off.end());
      per_deal *= (double)on.size() / (double)in.size();
      in = on;
    }
    return stands();
  }

  // The iterations to run before the clock is looked at again.  Batches (and pruning checks) grow with the
  // iterations done, so that their overhead stays small.  None is planned to take more than half of the time left:
  // how long an iteration takes is only known from the last batch, and a short search planned in one go would
  // overrun its time by as much as that was off.
  static int next_batch(int iters, double left, double per_iter, int least, int threads) {
    const int fit = (int)std::min(1e9, 0.5 * std::max(0.0, left) / std::max(1e-7, per_iter));
    return std::max(threads, std::min(std::max(least, iters / 16), fit + 1));
  }

  // The ranking `run` ends with, applied to a snapshot taken during the search (telemetry:
  // how the choice changes with more work).
  static void rank_snapshot(SimResult& R, const Position& P, const SimParams& sp) {
    SimParams rp = sp;
    if (P.bag_n <= sp.playout_bag) rp.shrink_tau *= 2.5;
    rank(R, rp);
  }

  // A position where a play-out stopped, as the player to move sees it.
  struct Leaf {
    Board board;
    Rack rack, unseen;
    Rack kept;                // what the other player kept when it made the last move, before drawing
    int side = 0;             // 0: the player the search is for, 1: the opponent
    int score[2] = {0, 0};    // the player to move's, then the other's
    int bag = 0, opp_n = 0, zeros = 0;
    float win = 0;            // the win model's estimate for the player to move
    bool over = false;        // the game had ended: nothing left to judge
  };
  // Expected score (0..1) for the player to move; called from several threads at once.
  using Judge = std::function<float(const Leaf&, int thread)>;
  struct Look {
    int finalists = 0, deals = 0;
    long passes = 0;
    double seconds = 0;
    std::vector<double> gap, err, shift;  // a finalist: how much better than the first one the judge finds it than the win
                                          // model does, the standard error of that, and what it added to the ranking
  };

  // The second judge's look at the finalists of a finished simulation R (best first), which it may
  // reorder.  Every finalist is played out on the same deals, and at each position where a
  // play-out stops the judge's estimate is set against the win model's; the simulation has
  // already averaged the win model over many more deals, so only the difference has to be
  // measured, and the luck of the deal largely cancels.  A finalist's value becomes
  //     post + nn_weight * shrunk mean of (its difference - the first finalist's)
  // where the shrinking trusts a noisy mean less, as `rank` does with the simulation's own.
  Look look(const Position& P, SimResult& R, const SimParams& sp, const Judge& judge, double time_limit,
            const OppModel* opp = nullptr) const {
    Look L;
    const double t0 = now_s();
    int n = 0;
    while (n < (int)R.cands.size() && n < sp.nn_k && R.cands[n].n >= 2 &&
           R.cands[0].post - R.cands[n].post <= sp.nn_margin) ++n;
    if (n < 2) return L;
    const int nthreads = std::max(1, sp.threads);
    const u64 seed = mix64((sp.seed ? sp.seed : time_seed()) ^ 0x6E6E626C656E64ULL);
    std::vector<std::unique_ptr<MoveGen>> gens;
    for (int t = 0; t < nthreads; ++t) gens.emplace_back(new MoveGen(lex_, lt_));
    std::vector<Board> starts((size_t)n, P.board);
    for (int i = 0; i < n; ++i)
      if (R.cands[i].move.type == MT_PLACE) starts[i].place(*lex_, R.cands[i].move);
    std::vector<std::vector<float>> d((size_t)n);  // d[i][k]: judge minus win model for finalist i on deal k
    std::vector<char> in((size_t)n, 1);
    std::atomic<long> passes{0};
    // Mean and standard error of finalist i's difference less finalist j's, over the deals both had.
    auto paired = [&](int i, int j, double& mean, double& se) {
      const size_t m = std::min(d[i].size(), d[j].size());
      double s = 0, s2 = 0;
      for (size_t k = 0; k < m; ++k) {
        const double x = (double)d[i][k] - d[j][k];
        s += x;
        s2 += x * x;
      }
      mean = m ? s / m : 0;
      se = m > 1 ? std::sqrt(std::max(1e-12, (s2 / m - mean * mean) / (m - 1))) : 1e9;
    };
    double per_deal = 0;
    while (L.deals < sp.nn_deals) {
      const double left = time_limit - (now_s() - t0);
      if (L.deals > 0 && left <= 0) break;
      int batch = nthreads;
      if (L.deals > 0) batch = std::max(nthreads, std::min(std::max(8, L.deals / 4), (int)(left / std::max(1e-7, per_deal)) + 1));
      batch = std::min(batch, sp.nn_deals - L.deals);
      const double t_batch = now_s();
      const int k0 = L.deals, k1 = L.deals + batch;
      for (int i = 0; i < n; ++i)
        if (in[i]) d[i].resize((size_t)k1);
      std::atomic<int> next{k0};
      auto worker = [&](int tid) {
        Leaf leaf;
        while (true) {
          const int k = next.fetch_add(1);
          if (k >= k1) break;
          Deal deal;
          make_deal(P, seed, k, opp, nullptr, deal);
          for (int i = 0; i < n; ++i) {
            if (!in[i]) continue;
            float e, w;
            simulate(P, starts[i], deal, R.cands[i].move, *gens[tid], sp.plies, seed ^ (u64)k * 0x9E3779B97F4A7C15ULL, e, w,
                     0, &leaf);
            float v = w;
            if (!leaf.over) {
              const float s = judge(leaf, tid);
              v = leaf.side == 0 ? s : 1.f - s;
              passes.fetch_add(1, std::memory_order_relaxed);
            }
            d[i][k] = v - w;
          }
        }
      };
      if (nthreads == 1) worker(0);
      else side_by_side(nthreads, worker);
      per_deal = (now_s() - t_batch) / batch;
      L.deals = k1;
      if (L.deals < 16) continue;
      // Leave out the finalists that cannot catch the leader any more, and stop when only it is
      // left.  The first finalist stays in as the yardstick of the others' differences.
      int lead = 0;
      double best = 0;
      for (int i = 1; i < n; ++i) {
        double m, se;
        paired(i, 0, m, se);
        const double x = R.cands[i].post - R.cands[0].post + sp.nn_weight * m;
        if (in[i] && x > best) {
          best = x;
          lead = i;
        }
      }
      int rivals = 0;
      for (int i = 0; i < n; ++i) {
        if (!in[i] || i == lead) continue;
        double m, se;
        paired(i, lead, m, se);
        const bool beaten = R.cands[i].post - R.cands[lead].post + sp.nn_weight * (m + sp.prune_z * se) < 0;
        if (beaten && i) in[i] = 0;
        rivals += !beaten;
      }
      if (!rivals) break;
    }
    for (int i = 0; i < n; ++i) {
      double m = 0, se = 0;
      if (i) paired(i, 0, m, se);
      const double t2 = sp.nn_tau * sp.nn_tau, trust = sp.nn_tau > 0 ? t2 / (t2 + se * se) : 1.0;
      L.gap.push_back(m);
      L.err.push_back(se);
      L.shift.push_back(sp.nn_weight * trust * m);
      R.cands[i].post += L.shift.back();
    }
    std::stable_sort(R.cands.begin(), R.cands.begin() + n,
                     [](const SimCandidate& a, const SimCandidate& b) { return a.post > b.post; });
    L.finalists = n;
    L.passes = passes.load();
    L.seconds = now_s() - t0;
    return L;
  }

  // The mean over `deals` play-outs of `plies` turns after `m`, on one thread and for the player who makes it: the win
  // model's estimate where they stop, and the spread there with the tiles kept at their leave value.  The same deals,
  // and so the same play-outs, as the first iterations of `run` with this seed.
  void look_ahead(const Position& P, const Move& m, MoveGen& gen, int plies, int deals, u64 seed, double& win, double& spread) const {
    Board start = P.board;
    if (m.type == MT_PLACE) start.place(*lex_, m);
    win = spread = 0;
    for (int k = 0; k < deals; ++k) {
      Deal deal;
      make_deal(P, seed, k, nullptr, nullptr, deal);
      float e, w;
      simulate(P, start, deal, m, gen, plies, seed ^ (u64)k * 0x9E3779B97F4A7C15ULL, e, w);
      win += w / (double)deals;
      spread += (P.spread() + (double)e) / deals;
    }
  }

  // Whether the opponent's rack is drawn from the keep prior in this position.
  static bool keep_active(const Position& P, const SimParams& sp, const OppModel* opp) {
    return sp.keep > 0 && P.bag_n > 0 && P.bag_n <= sp.keep_bag && P.opp_n > 0 && (!opp || opp->empty());
  }

  // Odds of each letter in the keep prior: exp(keep * one-tile leave value).
  std::array<double, NLET> keep_odds(double keep) const {
    std::array<double, NLET> w;
    for (int L = 0; L < NLET; ++L) {
      Rack one;
      one.add(L);
      const double v = lt_ ? (double)lt_->value(one) : 0.0;
      w[L] = std::exp(std::max(-8.0, std::min(8.0, keep * v)));
    }
    return w;
  }

  // What nobody at the board knows: the opponent's rack, and the bag in the order in which it is drawn.
  struct Deal {
    u8 opp[RACK_SIZE];
    int opp_n = 0;
    u8 bag[TOTAL_TILES];
    int bag_n = 0;
  };
  // Deal k of `widen`.  As many deals as there are unseen tiles are one circle of them turned round place by place, so that
  // each tile is once in every place of the bag.  With 2 or 3 tiles in the bag every circle has them at other distances, and
  // all the deals there are (72 or 720) come once before any comes again.
  static void make_even_deal(const Position& P, u64 seed, int k, Deal& D) {
    u8 t[TOTAL_TILES];
    int n = 0;
    for (int L = 0; L < NLET; ++L)
      for (int j = 0; j < P.unseen.c[L]; ++j) t[n++] = (u8)L;
    D.opp_n = D.bag_n = 0;
    if (n == 0) return;
    const int b = std::min(P.bag_n, RACK_SIZE);
    const bool all = (b == 2 || b == 3) && n == RACK_SIZE + b;  // the same circle for every block
    const int block = k / n, turn = k % n;
    Rng rng(mix64(seed + (all ? 0 : (u64)block) * 0xD1B54A32D192ED03ULL));
    for (int i = n - 1; i > 0; --i) std::swap(t[i], t[rng.below((u32)i + 1)]);
    int from[RACK_SIZE];  // places of the bag's tiles
    for (int i = 0; i < RACK_SIZE; ++i) from[i] = i;
    if (all) {
      int steps[(RACK_SIZE + 2) * (RACK_SIZE + 2)][2], m = 0;
      for (int x = 1; x < n; ++x)
        for (int y = 1; y < n; ++y)
          if (b == 2 ? y == 1 : y != x) {
            steps[m][0] = x;
            steps[m++][1] = y;
          }
      for (int i = m - 1; i > 0; --i) {
        const int j = (int)rng.below((u32)i + 1);
        std::swap(steps[i][0], steps[j][0]);
        std::swap(steps[i][1], steps[j][1]);
      }
      from[1] = steps[block % m][0];
      if (b == 3) from[2] = steps[block % m][1];
    }
    bool in_bag[TOTAL_TILES] = {false};
    for (int i = 0; i < b; ++i) {
      const int at = (from[i] + turn) % n;
      in_bag[at] = true;
      D.bag[D.bag_n++] = t[at];
    }
    for (int i = 0; i < n; ++i) {
      const int at = (i + turn) % n;
      if (in_bag[at]) continue;
      if (D.opp_n < P.opp_n) D.opp[D.opp_n++] = t[at];
      else D.bag[D.bag_n++] = t[at];
    }
  }

  // The final spread of the player who makes `m` (`start`: the board after it) if both sides then play static best moves to the
  // end of the game, with this rack on the other side and the bag's tiles drawn in this order.
  int static_end(const Position& P, const Board& start, const Move& m, const Rack& opp, const u8* bag, int bag_n, MoveGen& gen) const {
    Deal D;
    for (int L = 0; L < NLET; ++L)
      for (int j = 0; j < opp.c[L]; ++j) D.opp[D.opp_n++] = (u8)L;
    std::memcpy(D.bag, bag, (size_t)bag_n);
    D.bag_n = bag_n;
    float gain, win;
    simulate(P, start, D, m, gen, 1000, 0, gain, win);
    return P.spread() + (int)std::lround(gain);
  }

 private:
  const Lexicon* lex_;
  const LeaveTable* lt_;
  const WinModel* wm_;

  static void make_deal(const Position& P, u64 seed, int k, const OppModel* opp, const RackPrior* rp, Deal& D) {
    Rng rng(mix64(seed + (u64)k * 0xD1B54A32D192ED03ULL));
    Rack pool = P.unseen;
    D.opp_n = 0;
    if (rp) {
      Rack r;
      rp->sample(rng, r);
      for (int L = 0; L < NLET; ++L)
        for (int j = 0; j < r.c[L]; ++j) D.opp[D.opp_n++] = (u8)L;
      pool.sub_all(r);
    } else if (opp && !opp->empty() && P.bag_n > 0) {
      const Rack& leave = opp->sample(rng);
      if (pool.contains(leave) && leave.n <= P.opp_n) {
        for (int L = 0; L < NLET; ++L)
          for (int j = 0; j < leave.c[L]; ++j) D.opp[D.opp_n++] = (u8)L;
        pool.sub_all(leave);
      }
    }
    u8 rest[TOTAL_TILES];
    int rn = 0;
    for (int L = 0; L < NLET; ++L)
      for (int j = 0; j < pool.c[L]; ++j) rest[rn++] = (u8)L;
    for (int i = rn - 1; i > 0; --i) std::swap(rest[i], rest[rng.below((u32)i + 1)]);
    int p = 0;
    while (D.opp_n < P.opp_n && p < rn) D.opp[D.opp_n++] = rest[p++];
    D.bag_n = 0;
    while (p < rn) D.bag[D.bag_n++] = rest[p++];
  }

  // Returns the number of plies played (including the candidate).
  // `start` is P.board with the candidate already placed on it.  With `leaf`, the position
  // where the play-out stopped is described there too.
  int simulate(const Position& P, const Board& start, const Deal& D, const Move& cand, MoveGen& gen, int plies, u64 salt,
               float& out_eq, float& out_win, int egk = 0, Leaf* leaf = nullptr) const {
    Board b = start;
    Rack rk[2];
    rk[0] = P.rack;
    for (int i = 0; i < D.opp_n; ++i) rk[1].add(D.opp[i]);
    u8 bag[TOTAL_TILES];
    int bn = D.bag_n, bp = 0;
    std::memcpy(bag, D.bag, (size_t)bn);
    int sc[2] = {P.my_score, P.opp_score};
    float last_leave[2] = {0.f, 0.f};
    int zeros = P.zeros;
    bool over = false;
    Rng rng(0);  // where exchanged tiles go in the bag: seeded when it is first asked
    bool seeded = false;

    // place_on_board: false when the board already has the play, or is never read again; kept: the leave value of
    // the tiles it keeps
    auto play = [&](int side, const Move& m, bool place_on_board, float kept) {
      Rack& r = rk[side];
      if (m.type == MT_PLACE) {
        if (place_on_board) b.place(*lex_, m);
        for (int i = 0; i < m.len; ++i)
          if (m.tiles[i]) r.sub(tile_rack_code(m.tiles[i]));
        if (leaf) leaf->kept = r;
        last_leave[side] = bp < bn ? kept : 0.f;
        sc[side] += m.score;
        for (int k = 0; k < m.ntiles && bp < bn; ++k) r.add(bag[bp++]);
        if (r.n == 0 && bp >= bn) {
          const int v = rk[1 - side].face();
          sc[side] += v;
          sc[1 - side] -= v;
          over = true;
        }
      } else if (m.type == MT_EXCHANGE) {
        const Rack out = m.used();
        r.sub_all(out);
        if (leaf) leaf->kept = r;
        last_leave[side] = kept;
        if (!seeded) rng.seed_with(salt ^ cand.hash());
        seeded = true;
        for (int k = 0; k < m.len && bp < bn; ++k) r.add(bag[bp++]);
        // return the exchanged tiles to random places in the remaining bag
        for (int L = 0; L < NLET; ++L)
          for (int j = 0; j < out.c[L]; ++j) {
            // bp > 0 here because at least len tiles were drawn
            bag[--bp] = (u8)L;
            const int span = bn - bp;
            std::swap(bag[bp], bag[bp + (int)rng.below((u32)span)]);
          }
      } else {
        if (leaf) leaf->kept = r;
        last_leave[side] = 0.f;
      }
      zeros = (m.type == MT_PLACE && m.score != 0) ? 0 : zeros + 1;
      if (!over && zeros >= 6) {
        sc[0] -= rk[0].face();
        sc[1] -= rk[1].face();
        over = true;
      }
    };

    Rack kept = P.rack;
    kept.sub_all(cand.used());
    play(0, cand, false, lt_->value(kept));
    int side = 1;
    int played = 1;
    for (int ply = 0; ply < plies && !over; ++ply, ++played) {
      EvalCtx ctx;
      ctx.bag = bn - bp;
      ctx.opp_face = ctx.bag > 0 ? 0 : rk[1 - side].face();
      ctx.allow_exchange = ctx.bag >= RACK_SIZE;
      const Move m = egk > 0 && ctx.bag == 0 ? endgame_pick(b, rk[side], rk[1 - side], zeros, gen, egk)
                                             : gen.generate_best(b, rk[side], ctx);
      play(side, m, ply + 1 < plies || leaf, gen.rest());
      side = 1 - side;
    }
    const int spread = sc[0] - sc[1];
    if (leaf) leaf->over = over;
    if (over) {
      out_eq = (float)(spread - P.spread());
      out_win = spread > 0 ? 1.f : (spread < 0 ? 0.f : 0.5f);
      return played;
    }
    out_eq = (float)(spread - P.spread()) + last_leave[0] - last_leave[1];
    // `side` is now the player to move.
    const int unseen_for_side = (bn - bp) + rk[1 - side].n;
    float s_side = (float)(side == 0 ? spread : -spread) + last_leave[side] - last_leave[1 - side];
    const float w = wm_->win(s_side, unseen_for_side);
    out_win = side == 0 ? w : 1.f - w;
    if (leaf) {
      leaf->board = b;
      leaf->rack = rk[side];
      leaf->unseen = unseen_from(b, rk[side]);
      leaf->side = side;
      leaf->score[0] = sc[side];
      leaf->score[1] = sc[1 - side];
      leaf->bag = bn - bp;
      leaf->opp_n = rk[1 - side].n;
      leaf->zeros = zeros;
      leaf->win = w;
    }
    return played;
  }

  // The endgame in a play-out (bag empty, both racks known), spread for the side to move
  // when both sides play their static best (a play that goes out first) to the end.
  int greedy_finish(Board b, const Rack& me, const Rack& opp, int zeros, MoveGen& gen) const {
    Rack r[2] = {me, opp};
    int side = 0, spread = 0;
    for (int turn = 0; turn < 30 && zeros < 6; ++turn) {  // six scoreless turns end the game at once
      EvalCtx ctx;
      ctx.bag = 0;
      ctx.opp_face = r[1 - side].face();
      ctx.allow_exchange = false;
      const Move m = gen.generate_best(b, r[side], ctx);
      const int sign = side == 0 ? 1 : -1;
      if (m.type == MT_PLACE) {
        b.place(*lex_, m);
        r[side].sub_all(m.used());
        spread += sign * m.score;
        if (r[side].n == 0) return spread + sign * 2 * r[1 - side].face();
      }
      zeros = (m.type == MT_PLACE && m.score != 0) ? 0 : zeros + 1;
      if (zeros >= 6) break;
      side = 1 - side;
    }
    return spread - r[0].face() + r[1].face();
  }

  // With the bag empty: of the side's k best moves by static equity, the one that leaves it
  // best off when both sides then play greedily to the end.  This sees one move ahead of
  // the static player: setting up an out in two, or blocking the opponent's out.
  Move endgame_pick(const Board& b, const Rack& me, const Rack& opp, int zeros, MoveGen& gen, int k) const {
    thread_local std::vector<Move> all;
    all.clear();
    EvalCtx ctx;
    ctx.bag = 0;
    ctx.opp_face = opp.face();
    ctx.allow_exchange = false;
    gen.generate_all(b, me, ctx, all);
    if (all.empty()) return Move();
    const int n = std::min<int>(k, (int)all.size());
    std::partial_sort(all.begin(), all.begin() + n, all.end(),
                      [](const Move& x, const Move& y) { return x.equity > y.equity; });
    int best = 0, best_v = -1000000;
    for (int i = 0; i < n; ++i) {
      const Move& m = all[i];
      int v;
      if (m.type == MT_PLACE) {
        Board nb = b;
        nb.place(*lex_, m);
        Rack left = me;
        left.sub_all(m.used());
        v = left.n == 0 ? m.score + 2 * opp.face()
                        : m.score - greedy_finish(nb, opp, left, m.score != 0 ? 0 : zeros + 1, gen);
      } else {
        v = zeros + 1 >= 6 ? opp.face() - me.face() : -greedy_finish(b, opp, me, zeros + 1, gen);
      }
      if (v > best_v) {
        best_v = v;
        best = i;
      }
    }
    return all[best];
  }

  // Final ranking.  The simulation measures each candidate's advantage over the most
  // simulated candidate (paired, so luck cancels); that measurement is combined with
  // the static evaluator's opinion as a Bayesian prior:
  //     posterior = (sim_diff / se^2 + static_diff / prior_var) / (1/se^2 + 1/prior_var)
  // With few iterations the static ranking dominates, with many the simulation does.
  static void rank(SimResult& R, const SimParams& sp) {
    posterior(R, sp);
    std::stable_sort(R.cands.begin(), R.cands.end(), [&](const SimCandidate& a, const SimCandidate& b) {
      return sp.halve && a.active != b.active ? a.active : a.post > b.post;  // `halve`: one of those that went on to the end
    });
  }
  // `halve`: only the better half of the candidates still simulated goes on, but at least two.
  static void better_half(SimResult& R, const SimParams& sp) {
    posterior(R, sp);
    std::vector<SimCandidate*> in;
    for (auto& c : R.cands)
      if (c.active) in.push_back(&c);
    std::stable_sort(in.begin(), in.end(), [](const SimCandidate* a, const SimCandidate* b) { return a->post > b->post; });
    for (size_t i = std::max<size_t>(2, (in.size() + 1) / 2); i < in.size(); ++i) in[i]->active = false;
  }
  // `halve`, before the first deal: leaves out the candidates that the prior alone puts prune_z standard errors behind
  // its favourite (never all but one).  `point`: what a point is worth in units of the objective.
  static void leave_behind(SimResult& R, const SimParams& sp, double point) {
    std::vector<std::pair<double, SimCandidate*>> in;
    for (auto& c : R.cands) in.push_back({std::isnan(c.prior) ? point * c.static_eq : c.prior, &c});
    std::stable_sort(in.begin(), in.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (size_t i = 2; i < in.size(); ++i)
      in[i].second->active = in[0].first - in[i].first <= sp.prune_z * std::sqrt(2.0) * sp.shrink_tau * point;
  }
  // What a point of spread is worth in units of the objective after a move of this equity, by the win model.
  double point_worth(const Position& P, float equity, const SimParams& sp) const {
    if (!sp.win_objective) return 1;
    const int t = std::min(P.unseen.n, MAX_UNSEEN);
    const double p = wm_->win(-(P.spread() + equity), t);  // the opponent's chance, who is then to move
    return (double)wm_->b[t] * p * (1 - p) + sp.equity_tiebreak;
  }
  // Sets every candidate's `post`: the simulated difference from the most-simulated one, shrunk towards the prior's.
  static void posterior(SimResult& R, const SimParams& sp) {
    auto obj = [&](const SimCandidate& c, int k) {
      return sp.win_objective ? (double)c.win[k] + sp.equity_tiebreak * c.eq[k] : (double)c.eq[k];
    };
    int ref = 0;
    for (size_t i = 1; i < R.cands.size(); ++i) {
      const auto& a = R.cands[i];
      const auto& b = R.cands[ref];
      if (a.n > b.n || (a.n == b.n && a.objective(sp.win_objective, sp.equity_tiebreak) >
                                          b.objective(sp.win_objective, sp.equity_tiebreak)))
        ref = (int)i;
    }
    const SimCandidate& Rc = R.cands[ref];
    // Exchange rate between equity and the objective (win probability per point).
    double scale = 1.0;
    if (sp.win_objective) {
      double sxy = 0, sxx = 0;
      for (const auto& c : R.cands) {
        const int n = std::min(c.n, Rc.n);
        if (n < 8 || &c == &Rc) continue;
        const double x = c.mean_eq() - Rc.mean_eq(), y = c.mean_win() - Rc.mean_win();
        sxy += n * x * y;
        sxx += n * x * x;
      }
      const double slope = sxx > 0 ? std::max(0.0, std::min(0.03, sxy / sxx)) : 0.005;
      scale = slope + sp.equity_tiebreak;
    }
    for (auto& c : R.cands) {
      const double prior_mean = std::isnan(c.prior) || std::isnan(Rc.prior) ? scale * ((double)c.static_eq - (double)Rc.static_eq)
                                                                            : c.prior - Rc.prior;
      const double prior_var = 2.0 * std::pow(scale * sp.shrink_tau, 2);
      if (&c == &Rc) {
        c.post = 0;
        c.prior_w = NAN;
        c.sim_diff = 0;
        continue;
      }
      const int n = std::min(c.n, Rc.n);
      c.prior_w = n < 2 ? 1.0 : (sp.shrink_tau <= 0 ? 0.0 : NAN);
      c.sim_diff = NAN;
      if (n < 2 || sp.shrink_tau <= 0) {
        c.post = n < 2 ? prior_mean : c.objective(sp.win_objective, sp.equity_tiebreak) -
                                          Rc.objective(sp.win_objective, sp.equity_tiebreak);
        continue;
      }
      double sum = 0, sum2 = 0;
      for (int k = 0; k < n; ++k) {
        const double d = obj(c, k) - obj(Rc, k);
        sum += d;
        sum2 += d * d;
      }
      const double m = sum / n;
      const double se2 = std::max(1e-12, (sum2 / n - m * m) / (n - 1));
      c.post = (m / se2 + prior_mean / prior_var) / (1.0 / se2 + 1.0 / prior_var);
      c.prior_w = (1.0 / prior_var) / (1.0 / se2 + 1.0 / prior_var);
      c.sim_diff = m;
    }
  }

  static void prune(SimResult& R, const SimParams& sp) {
    int best = -1;
    double best_obj = -1e300;
    for (size_t i = 0; i < R.cands.size(); ++i) {
      const auto& c = R.cands[i];
      if (!c.active) continue;
      const double o = c.objective(sp.win_objective, sp.equity_tiebreak);
      if (o > best_obj) {
        best_obj = o;
        best = (int)i;
      }
    }
    if (best < 0) return;
    const auto& B = R.cands[best];
    int survivors = 0, closest = -1;
    double closest_z = 1e300;
    for (size_t i = 0; i < R.cands.size(); ++i) {
      auto& c = R.cands[i];
      if (!c.active || (int)i == best) continue;
      const int n = std::min(c.n, B.n);
      if (n < 2) {
        ++survivors;
        continue;
      }
      double s = 0, s2 = 0;
      for (int k = 0; k < n; ++k) {
        const double ob = sp.win_objective ? B.win[k] + sp.equity_tiebreak * B.eq[k] : B.eq[k];
        const double oc = sp.win_objective ? c.win[k] + sp.equity_tiebreak * c.eq[k] : c.eq[k];
        const double d = ob - oc;
        s += d;
        s2 += d * d;
      }
      const double m = s / n;
      const double var = std::max(1e-12, (s2 / n - m * m) * n / (n - 1));
      const double se = std::sqrt(var / n);
      if (m - sp.prune_z * se > 0) {
        c.active = false;
        if (m / se < closest_z) {
          closest_z = m / se;
          closest = (int)i;
        }
      } else {
        ++survivors;
      }
    }
    // Keep the closest challenger rather than stop early.
    if (survivors == 0 && closest >= 0) R.cands[closest].active = true;
  }
};

}  // namespace tf
namespace tf {

// =====================================================================================
// §12  Endgame solver
// =====================================================================================
//
//  With the bag empty both racks are known (the opponent holds exactly the unseen
//  tiles), so the endgame is a finite two-player zero-sum game with perfect
//  information.  Negamax with alpha-beta, iterative deepening, principal-variation
//  search and a transposition table solves it.  Values are "spread gained from here to
//  the end of the game" for the side to move.  A result is marked exact when every
//  line in the searched tree reached the end of the game (no depth cut-off was used).
//
//  Rules modelled: playing out ends the game (+2x opponent rack); two consecutive
//  passes, or six scoreless turns in a row, end it (each side loses its own rack).
//
//  Most positions of the tree are ones where every move fails, and hardly any of those moves
//  needs a search: `estimate` plays the rest of the game out on the plays that both sides have
//  now, without touching the board, and is right about three times in four.  A move far below
//  what the side has already is left out near the horizon.  If the other side can go out at once,
//  the estimate is a proven bound, and the move is left out at any depth (so does MAGPIE's solver).

struct EndgameParams {
  double time_limit = 10.0;
  int max_depth = 40;
  int tt_bits = 20;  // 2^20 entries x 24 bytes = 24 MB
  int threads = 1;   // workers that search the same tree together
  bool verbose = false;
  // A budget in search nodes instead of seconds (0: none).  Such a solve runs on one thread
  // from an empty table with a fixed salt, so whether it finishes, and what it finds, depend
  // on the position alone: the same on every machine, build and thread count.
  long max_nodes = 0;
  // For solves that belong together, as those of the draws with one tile in the bag: all the tiles they are about.
  // They share their lists, and the table too: it is not begun anew unless `fresh`.
  const Rack* pool = nullptr;
  bool fresh = true;
  // For a caller who wants to know who wins, not by how much (LateSolver): the side to move is `lead` points ahead, and the
  // search ends when after d plies it would end decided[d] points ahead or behind (the last one: after more plies, too).
  // Values further from a draw than decided[1] are bounds only, and there is no line of play.  decided[0] = 0: off.
  // Such a search is short and runs on one thread.
  int lead = 0;
  std::array<int, 8> decided{};
  long work = 0;  // the search ends after so many nodes, too (0: any number); unlike max_nodes this changes nothing else
};
// The table of a solve with a node budget, cleared for each: small enough to clear quickly.
constexpr int FIXED_TT_BITS = 18;

struct EndgameResult {
  Move best;
  int value = 0;         // spread gained from here to the end, for the side to move
  bool solved = false;   // proven exact
  int depth = -1;        // deepest completed iteration (0: greedy play-out estimate only)
  long nodes = 0;
  double seconds = 0;
  int threads = 1;  // that took part: a short solve needs no help
  std::vector<Move> pv;
  std::vector<std::pair<Move, int>> root;  // root moves with their (last completed) values
};

//  Moves are not generated position by position.  A play changes about ten of the board's
//  thirty lines, so nearly every line of a position has been seen before in the search: the plays
//  that the tiles left to a side have on a line are listed once, under the line's number
//  (Board::look) and those tiles, and a position's moves are the thirty lists together.  The best
//  play of each stands beside it, so that a step of a greedy play-out takes thirty look-ups.

class EndgameSolver {
 public:
  explicit EndgameSolver(const Lexicon* lex, int tt_bits = 20) : lex_(lex), default_bits_(tt_bits) {}
  void beside(int solvers) { beside_ = std::max(1, solvers); }  // of so many it is one, and they share the memory

  void resize_tt(int bits) {
    if (bits == tt_bits_ && !tt_.empty()) return;
    tt_bits_ = bits;
    tt_.assign((size_t)1 << bits, Slot());
    tt_mask_ = ((u64)1 << bits) - 1;
  }

  // Test hook: walks random lines of play from (b, racks) and checks that the lists used
  // inside the search hold exactly the legal plays found by full generation, and the greedy
  // step the best of them.  Returns mismatches.
  int check_move_source(const Board& b0, const Rack& me, const Rack& opp, Rng& rng, int lines) {
    set_racks(me, opp, nullptr);
    if (workers_.empty()) workers_.emplace_back(new Worker(lex_));
    workers_[0]->start(share(1));
    Worker& w = *workers_[0];
    MoveGen full(lex_, nullptr);
    int bad = 0;
    auto key = [](const Move& m) {
      std::string k = std::to_string(m.row) + "," + std::to_string(m.col) + "," + std::to_string(m.dir) + ":" + std::to_string(m.score) + ":";
      for (int i = 0; i < m.len; ++i) k += std::to_string(m.tiles[i]) + ".";
      return k;
    };
    for (int line = 0; line < lines; ++line) {
      State s = start(b0);
      Rack r[2] = {me, opp};
      int side = 0;
      for (int ply = 0; ply < 8; ++ply) {
        std::vector<Play> a;
        std::vector<Move> c;
        moves(w, s, side, a);
        EvalCtx ctx;
        ctx.allow_exchange = ctx.use_leaves = ctx.add_pass = false;
        full.generate_all(s.b, r[side], ctx, c);
        std::multiset<std::string> ka, kc;
        for (const auto& p : a) ka.insert(key(as_move(s.b, p)));
        int most = -1;
        for (const auto& m : c) {
          kc.insert(key(m));
          most = std::max(most, m.score + (m.ntiles == r[side].n ? GOES_OUT : 0));
        }
        Play p;
        const int found = greedy(w, s, side, p);
        if (ka != kc || found != most || (found >= 0 && p.score + (p.used == s.have[side] ? GOES_OUT : 0) != most)) ++bad;
        if (a.empty()) break;
        const Play next = a[rng.below((u32)a.size())];  // follow a random play
        r[side].sub_all(as_move(s.b, next).used());
        play(s, side, next);
        int face = 0;
        for (int L = 1; L < NLET; ++L) face += r[side].c[L] * TILE_SCORE[L];
        if (s.n[side] != r[side].n || s.face[side] != face) ++bad;
        if (!r[side].n) break;
        side ^= 1;
      }
    }
    return bad;
  }

  // Test hook: whether the first play that `estimate` finds in a long list is the one that going through the whole list
  // finds, after random plays.  Returns mismatches, -1 if the side to move has no long list or nothing was found.
  int check_long_list(const Board& b, const Rack& me, const Rack& opp, Rng& rng, int times) {
    set_racks(me, opp, nullptr);
    if (workers_.empty()) workers_.emplace_back(new Worker(lex_));
    workers_[0]->start(share(1));
    Worker& w = *workers_[0];
    const State s = start(b);
    list_both(w, s, 0);
    int bad = 0, outs = 0, fits = 0;
    for (int t = 0; t < times && !w.ours.empty(); ++t) {
      Hits H;
      u64 left = s.have[0];
      for (int k = 0; k <= t % 3; ++k) {
        const Play& p = w.ours[rng.below((u32)w.ours.size())];
        if (p.used == left || !enough(left, p.used)) continue;
        hit(H, s.b, p);
        left -= p.used;
      }
      for (const bool out : {false, true}) {
        const Play* const p = first_play(w.ours, w.groups[0], left, H, out);
        bad += p != first_play(w.ours, typename Worker::Groups(), left, H, out);
        (out ? outs : fits) += p != nullptr;
      }
    }
    return w.groups[0].of.empty() || !outs || !fits ? -1 : bad;
  }

  // The k best plays with these tiles by static equity, or passing if that is among them, best first, with `bag` tiles in the
  // bag: what generate_all of `gen` finds, but from the lists that the solves about the same tiles (EndgameParams::pool) use.
  void best_plays(const Board& b, const Rack& hand, const Rack& pool, const MoveGen& gen, int bag, size_t k, std::vector<Move>& out) {
    set_racks(hand, Rack(), &pool);
    if (workers_.empty()) workers_.emplace_back(new Worker(lex_));
    workers_[0]->start(share(1));
    Worker& w = *workers_[0];
    const State s = start(b);
    moves(w, s, 0, w.moved);
    struct Worth {
      u64 used = 0;
      float is = 0;
    } known[256];  // the value of what is kept, by the tiles played: 127 different ones at most
    std::vector<std::pair<float, u32>> v;
    v.reserve(w.moved.size());
    for (size_t i = 0; i < w.moved.size(); ++i) {
      const Play& p = w.moved[i];
      size_t h = (size_t)(mix64(p.used) & 255);
      while (known[h].used && known[h].used != p.used) h = (h + 1) & 255;
      if (!known[h].used) {
        Rack kept = hand;
        for (int L = 0; L < NLET; ++L)
          if (unit_[L]) kept.sub(L, (int)(p.used >> shift_[L] & 15u));
        known[h].used = p.used;
        known[h].is = gen.leave_value(kept);
      }
      v.push_back({-((float)p.score + known[h].is), (u32)i});
    }
    const size_t n = std::min(k, v.size());
    std::partial_sort(v.begin(), v.begin() + (long)n, v.end());
    out.clear();
    for (size_t i = 0; i < n; ++i) {
      out.push_back(as_move(b, w.moved[v[i].second]));
      out.back().equity = -v[i].first;
    }
    EvalCtx ctx;
    ctx.bag = bag;
    ctx.allow_exchange = false;
    Move pass;
    pass.equity = gen.equity_of(pass, hand, ctx);
    size_t at = out.size();
    while (at > 0 && out[at - 1].equity < pass.equity) --at;
    out.insert(out.begin() + (long)at, pass);
    if (out.size() > k) out.pop_back();
  }

  // Test hook: what happens seldom with several workers, all the time.  1: every move counts as one that another worker is
  // at; 2: the best four moves at the root come in the wrong order, so that the workers find better ones for each other.
  // With both the others help from the start, however short the solve.  Neither may change what a solve proves.  0: as usual.
  void set_trial(int trial) { trial_ = trial; }

  // `me` is the side to move.
  EndgameResult solve(const Board& b, const Rack& me, const Rack& opp, int zeros, const EndgameParams& p) {
    EndgameResult R;
    const double t0 = now_s();
    const bool fixed = p.max_nodes > 0;
    deadline_ = fixed ? 1e300 : t0 + p.time_limit;
    max_nodes_ = p.max_nodes > 0 ? p.max_nodes : p.work;
    done_.store(0);
    resize_tt(p.tt_bits > 0 ? p.tt_bits : default_bits_);
    if (fixed) {  // nothing from earlier solves: the table empty, the salt and generation fixed
      std::fill(tt_.begin(), tt_.end(), Slot());
      salt_ = 0x9E3779B97F4A7C15ULL;
      gen_ = 1;
    } else if (p.fresh || !solves_) {
      salt_ = mix64(++solves_ * 0x9E3779B97F4A7C15ULL);  // entries from earlier solves no longer match
      gen_ = (u8)solves_;
    }
    set_racks(me, opp, p.pool);
    const State root = start(b);
    const int nthreads = fixed || p.decided[0] ? 1 : std::max(1, p.threads);
    while ((int)workers_.size() < nthreads) workers_.emplace_back(new Worker(lex_));
    for (int i = 0; i < nthreads; ++i) workers_[i]->start(share(nthreads));
    sharing_ = trial_ == 1;
    if ((nthreads > 1 || trial_) && !busy_) busy_.reset(new std::atomic<u64>[BUSY]());
    std::vector<std::thread> helpers;
    const std::function<void()> get_help = [&]() {
      sharing_ = true;
      try {
        for (int i = 1; i < nthreads && i <= g_most_threads; ++i) helpers.emplace_back([&, i]() { deepen(*workers_[i], root, zeros, p, t0, nullptr); });
      } catch (const std::system_error&) {  // the system has no more threads: those that it gave do the work
      }
    };
    const bool estimated = root_search(*workers_[0], root, zeros, p);
    deepen(*workers_[0], root, zeros, p, t0, nthreads > 1 ? &get_help : nullptr);
    finish(STOPPED);
    for (auto& h : helpers) h.join();
    R.depth = round_.depth ? round_.depth : estimated ? 0 : -1;
    R.solved = round_.solved;
    R.best = as_move(root.b, round_.best);
    R.value = round_.value;
    for (size_t i = 0; i < round_.root.size() && !p.decided[0]; ++i) R.root.push_back({as_move(root.b, round_.root[i]), round_.vals[i]});
    R.threads = 1 + (int)helpers.size();
    R.nodes = 0;
    for (int i = 0; i < nthreads; ++i) R.nodes += workers_[i]->nodes;
    R.seconds = now_s() - t0;
    if (!p.decided[0]) R.pv = principal_variation(root, zeros, R.best);
    return R;
  }

 private:
  using Play = MoveGen::LinePlay;
  static constexpr int GOES_OUT = 10000;     // more than any score
  static constexpr u8 PASS = 0xFF, NO_MOVE = 0xFE;  // Play::line, TTE::line: not a line
  static constexpr int PLIES = 64;
  // With one or two plies left a move is not searched if its estimate is this many points or more below what the side to
  // move has already (99 times in 100 the estimate is no further off), nor is one at the root of a search of up to four.
  static constexpr int MARGIN[3] = {-1, 12, 8}, ROOT_MARGIN = 30;

  struct TTE {
    i16 value = 0;
    u8 depth = 0;
    u8 flag = 0;  // 0 empty, 1 exact, 2 lower bound, 3 upper bound
    u8 gen = 0;   // solve that wrote it (replacement policy only)
    u8 line = NO_MOVE, lo = 0, hi = 0;  // the best move (as in Play)
    u32 word = 0;
    i16 score = 0;
    signed char blank = -1, blank2 = -1;
  };
  // An entry as it is in the table.  Threads write there without a lock: what two of them wrote in part fails the check.
  struct Slot {
    std::atomic<u64> check{0}, a{0}, b{0};  // key ^ digest(a, b), and the data (both 0: empty)
    Slot() = default;
    Slot(const Slot& s) { *this = s; }
    Slot& operator=(const Slot& s) {
      put(s.check.load(std::memory_order_relaxed), s.a.load(std::memory_order_relaxed), s.b.load(std::memory_order_relaxed));
      return *this;
    }
    void put(u64 c, u64 x, u64 y) {
      check.store(c, std::memory_order_relaxed);
      a.store(x, std::memory_order_relaxed);
      b.store(y, std::memory_order_relaxed);
    }
  };
  enum { F_EXACT = 1, F_LOWER = 2, F_UPPER = 3 };
  static constexpr u8 DEPTH_EXACT = 255;

  // A position: the board, and what each side has left, as in Play::used.
  struct State {
    Board b;
    u64 have[2] = {0, 0};
    int n[2] = {0, 0}, face[2] = {0, 0};  // tiles, and their points
  };

  struct Worker {
    MoveGen gen;
    std::vector<Play> plays;  // the lists, one after the other
    struct List {
      u64 key = 0;  // the line's number and the choices' (0: none)
      u32 first = 0;
      u16 n = 0;       // NO_LIST: nothing there is worth more than `value`, and it was not needed yet
      i16 value = -1;  // of the best play there: its score, GOES_OUT more if it takes all tiles left (-1: there is none)
      u16 best = 0;    // which one that is
    };
    std::vector<List> lists;
    size_t nlists = 0, max_plays = MAX_PLAYS;
    std::vector<MoveGen::Choice> choice;  // the choices of tiles from what is left of a rack
    std::vector<MoveGen::Choices> sets;
    std::vector<int> set_at;  // places in `sets`, by their numbers
    std::vector<State> at;
    std::vector<Play> tried[PLIES];
    std::vector<Play> ours, theirs, moved;  // the plays of the side to move and of the other one, from the highest score
    // Where in such a list the plays with the same tiles are, if it is long: with both blanks it can have tens of thousands.
    struct Groups {
      struct Group {
        u64 used = 0;
        u32 first = 0, end = 0;  // in `at`
      };
      std::vector<Group> of;  // empty: the list is short
      std::vector<u32> at;    // places in the list, ascending in every group
      std::vector<u8> number;
    } groups[2];
    u32 killer[PLIES][2];
    std::vector<Play> later[PLIES];  // moves that another worker was at
    long nodes = 0;
    u32 ticks = 0;  // the clock is read after 32 of these: a node, a step of a play-out, a quarter of a list, an estimate
    int depth = 1;  // of the iteration it is at
    explicit Worker(const Lexicon* l) : gen(l, nullptr), at(PLIES) {
      sets.reserve(MAX_SETS + 256);  // they stay where they are
      forget();
    }
    void forget() {
      plays.clear();
      lists.assign((size_t)1 << 13, List());
      nlists = 0;
    }
    void start(size_t share) {
      max_plays = share > 1 ? MAX_PLAYS / share / 16 * 15 : MAX_PLAYS;  // the lists end below a power of two as well
      gen.remember(share);
      nodes = 0;
      depth = 1;
      std::memset(killer, 0, sizeof killer);
      if (sets.size() > MAX_SETS || set_at.empty()) {
        sets.clear();
        choice.clear();
        set_at.assign(4 * MAX_SETS, -1);
      }
    }
  };
  static constexpr u16 NO_LIST = 0xFFFF;
  static constexpr size_t LONG_LIST = 1000;
  static constexpr size_t MAX_SETS = 512;  // a solve adds 256 at most: a rack leaves up to 128 different ones
  // In the lists of a thread, before all are forgotten.  With all that goes with them that is up to 95 MB, so more than two
  // threads share what two may have: in the browser there is 1 GB for everything.
  static constexpr size_t MAX_PLAYS = (size_t)1 << 19;
  int beside_ = 1;  // so many solvers are at work at the same time, each on threads of its own
  size_t share(int nthreads) const { return (size_t)std::max(1, beside_ * nthreads / 2); }

  const Lexicon* lex_;
  std::vector<std::unique_ptr<Worker>> workers_;
  Rack rack_[2];            // the racks at the root, the side to move there first
  u64 unit_[NLET] = {};     // what a tile adds to Play::used: four bits for every different one of both racks (14 at most, 16 fit)
  int shift_[NLET] = {};    // and where these are
  u64 pool_key_ = 0;        // for which tiles that is
  std::vector<Slot> tt_;
  u64 tt_mask_ = 0;
  int tt_bits_ = 0;
  double deadline_ = 0;
  long max_nodes_ = 0;
  std::atomic<int> done_{0};  // the depth of the last iteration that a worker has finished: the others leave it
  static constexpr int STOPPED = 1 << 30;  // in `done_`: they leave every iteration
  // What the workers know of the root's moves: their order and values after the last finished iteration, and the best move
  // that one of them has found in the next.
  struct Round {
    std::mutex lock;
    std::vector<Play> root;
    std::vector<int> vals;
    Play best;
    int value = 0, depth = 0;
    bool solved = false;
    size_t found = 0;  // place in `root`
    int found_value = 0, found_depth = 0;
    bool found_exact = false;
    std::atomic<unsigned> news{1};  // goes up with every move found, so that nobody has to take the lock to learn that there is none
  } round_;
  // The moves that are being searched, by position and move, when there are several workers.  One that comes to such a move
  // does the others first, and then finds the answer in the table (after Kerrigan's simplified ABDADA).  This is only a
  // hint, so that one place for each will do.
  static constexpr size_t BUSY = 4096;
  std::unique_ptr<std::atomic<u64>[]> busy_;
  bool sharing_ = false;
  int trial_ = 0;  // see set_trial
  static constexpr double SHARE_AFTER = 0.0003;  // seconds of a solve before others help: starting a thread takes about 0.05 ms
  u64 salt_ = 0, solves_ = 0;
  u8 gen_ = 0;
  int default_bits_ = 20;

  void set_racks(const Rack& me, const Rack& opp, const Rack* pool) {
    rack_[0] = me;
    rack_[1] = opp;
    pool_key_ = ~0ull;  // not 0: `choices` would then take two As for one blank, if there are no other tiles
    for (int L = 0, k = 0; L < NLET; ++L) {
      const bool there = me.c[L] || opp.c[L] || (pool && pool->c[L]);
      shift_[L] = there ? 4 * k++ : 0;
      unit_[L] = there ? 1ull << shift_[L] : 0;
      if (there) pool_key_ = mix64(pool_key_ ^ (u64)(L + 1));
    }
  }
  State start(const Board& b) const {
    State s;
    s.b = b;
    for (int p = 0; p < 2; ++p) {
      for (int L = 0; L < NLET; ++L) s.have[p] += (u64)rack_[p].c[L] * unit_[L];
      s.n[p] = rack_[p].n;
      s.face[p] = rack_[p].face();
    }
    return s;
  }
  // Whether the tiles left can make a play: no count of `used` above that of `have`.
  static bool enough(u64 have, u64 used) {
    constexpr u64 TOP = 0x8888888888888888ull;
    return (((have | TOP) - used) & TOP) == TOP;
  }

  // The choices from the tiles that a side has left.
  const MoveGen::Choices& choices(Worker& w, u64 have) const {
    const u64 salt = mix64(pool_key_ ^ mix64(have));
    size_t h = (size_t)salt % w.set_at.size();
    for (; w.set_at[h] >= 0; h = (h + 1) % w.set_at.size())
      if (w.sets[(size_t)w.set_at[h]].salt == salt) return w.sets[(size_t)w.set_at[h]];
    MoveGen::Choice all[128];  // one tile at a time; all[0]: nothing
    int tiles[128] = {}, n = 1;
    for (int L = 0; L < NLET; ++L) {
      if (!unit_[L]) continue;
      const int m = n;
      for (u64 c = have >> shift_[L] & 15u, j = 1; j <= c; ++j)
        for (int i = 0; i < m; ++i, ++n) {
          all[n] = all[n - m];
          all[n].used += unit_[L];
          if (L == BLANK) ++all[n].blanks;
          else all[n].key += lex_->lkey[L];
          all[n].face = (u8)(all[n].face + TILE_SCORE[L]);
          tiles[n] = tiles[n - m] + 1;
        }
    }
    MoveGen::Choices C;
    C.salt = salt;
    for (int k = 1; k <= RACK_SIZE; ++k) {
      C.first[k] = (int)w.choice.size();
      for (int i = 0; i < n; ++i)
        if (tiles[i] == k) w.choice.push_back(all[i]);
    }
    C.first[RACK_SIZE + 1] = (int)w.choice.size();
    w.set_at[h] = (int)w.sets.size();
    w.sets.push_back(C);
    return w.sets.back();
  }

  // Where the list with that key is, or would be.
  static Worker::List* find(Worker& w, u64 key) {
    const size_t mask = w.lists.size() - 1;
    size_t h = (size_t)(key >> 20) & mask;
    while (w.lists[h].key && w.lists[h].key != key) h = (h + 1) & mask;
    return &w.lists[h];
  }
  // A place for a new list.
  static Worker::List* add(Worker& w, u64 key) {
    if (w.plays.size() > w.max_plays || w.nlists > w.max_plays / 2) w.forget();
    if (++w.nlists * 2 > w.lists.size()) {  // twice as many places
      std::vector<typename Worker::List> old(w.lists.size() * 2);
      old.swap(w.lists);
      for (const auto& l : old)
        if (l.key) *find(w, l.key) = l;
    }
    Worker::List* const l = find(w, key);
    l->key = key;
    return l;
  }
  // The plays on line o (0 to 14 the rows, 15 to 29 the columns) with the tiles of C, all of which are `have`.
  Worker::List list(Worker& w, const Board& b, const MoveGen::Choices& C, u64 have, int o) const {
    const u64 key = b.look[o / N][o % N] ^ C.salt;
    Worker::List* l = find(w, key);
    if (l->key && l->n != NO_LIST) return *l;
    if (!l->key) l = add(w, key);
    // A list takes longer than a step, with both blanks up to a thousand times as long.
    w.ticks += unit_[BLANK] && (have >> shift_[BLANK] & 15u) > 1 ? 32 : 4;
    l->first = (u32)w.plays.size();
    w.gen.line_plays(b, C, w.choice.data(), o / N, o % N, w.plays);
    l->n = (u16)std::min<size_t>(w.plays.size() - l->first, NO_LIST - 1);
    l->value = -1;
    const Play* const of = w.plays.data() + l->first;
    for (u16 i = 0; i < l->n; ++i) {
      const int v = of[i].score + (of[i].used == have ? GOES_OUT : 0);
      if (v < l->value || (v == l->value && !goes_first(of[i], of[l->best]))) continue;
      l->value = (i16)v;
      l->best = i;
    }
    return *l;
  }
  // The points of the tiles a side has left, highest first.
  void points_of(u64 have, u8* points) const {
    int n = 0;
    for (int L = 0; L < NLET; ++L) {
      for (u64 c = unit_[L] ? have >> shift_[L] & 15u : 0; c > 0; --c) {
        int i = n++;
        for (; i > 0 && points[i - 1] < TILE_SCORE[L]; --i) points[i] = points[i - 1];
        points[i] = (u8)TILE_SCORE[L];
      }
    }
  }
  // The order in which moves are tried.  Of two that differ one is always first, so that it is the same everywhere.
  static bool goes_first(const Play& a, const Play& b) {
    if (a.order != b.order) return a.order > b.order;
    if (a.line != b.line) return a.line < b.line;
    if (a.lo != b.lo) return a.lo < b.lo;
    if (a.word != b.word) return a.word < b.word;
    return a.blank != b.blank ? a.blank < b.blank : a.blank2 < b.blank2;
  }
  // All plays of a side.
  void moves(Worker& w, const State& s, int side, std::vector<Play>& out) const {
    out.clear();
    if (!s.n[side]) return;
    const u64 have = s.have[side];
    const MoveGen::Choices& C = choices(w, have);
    for (int o = 0; o < 2 * N; ++o) {
      const auto l = list(w, s.b, C, have, o);
      out.insert(out.end(), w.plays.begin() + l.first, w.plays.begin() + l.first + l.n);
    }
  }
  // The play a greedy player makes: one that goes out, else the highest score.  Returns the score, GOES_OUT more if it
  // goes out, or -1: there is no play.
  int greedy(Worker& w, const State& s, int side, Play& out) const {
    const u64 have = s.have[side];
    const MoveGen::Choices& C = choices(w, have);
    int most = -1, from = 0, later[2 * N], nlater = 0;  // lines without a list come last, and only if they could have the best play
    for (int o = 0; o < 2 * N; ++o) {
      const Worker::List& l = *find(w, s.b.look[o / N][o % N] ^ C.salt);
      if (!l.key || l.n == NO_LIST) {
        later[nlater++] = o;
      } else if (l.value > most) {
        most = l.value;
        from = o;
      }
    }
    u8 points[RACK_SIZE];
    for (int i = 0; i < nlater; ++i) {
      const int o = later[i];
      if (!i) points_of(have, points);
      const u64 key = s.b.look[o / N][o % N] ^ C.salt;
      Worker::List* l = find(w, key);
      if (!l->key) {
        const int bound = w.gen.line_bound(s.b, points, s.n[side], GOES_OUT, o / N, o % N);
        l = add(w, key);
        l->n = NO_LIST;
        l->value = (i16)bound;
      }
      if (l->value < most) continue;
      const int value = list(w, s.b, C, have, o).value;
      if (value > most || (value == most && o < from)) {
        most = value;
        from = o;
      }
    }
    if (most < 0) return -1;
    const auto l = list(w, s.b, C, have, from);
    out = w.plays[l.first + l.best];
    return most;
  }

  Move as_move(const Board& b, const Play& p) const {
    Move m;
    if (p.line == PASS) return m;
    m.type = MT_PLACE;
    m.dir = p.line >= N;
    const u8 at = (u8)(p.line % N);
    m.row = m.dir ? p.lo : at;
    m.col = m.dir ? at : p.lo;
    m.len = (u8)(p.hi - p.lo + 1);
    m.score = p.score;
    const u8* w = lex_->wl_letters.data() + p.word;
    for (int i = 0; i < m.len; ++i) {
      if (b.sq[m.square(i)]) continue;
      const int on = p.lo + i;
      m.tiles[i] = (u8)(w[i] | (on == p.blank || on == p.blank2 ? BLANK_BIT : 0));
      ++m.ntiles;
    }
    return m;
  }
  void play(State& s, int side, const Play& p) const {
    s.b.place(*lex_, as_move(s.b, p));
    s.have[side] -= p.used;
    s.n[side] -= p.ntiles;
    s.face[side] -= p.face;
  }

  static u64 digest(u64 a, u64 b) { return mix64(a ^ mix64(b)); }
  static bool read(const Slot& slot, u64 key, TTE& e) {
    const u64 a = slot.a.load(std::memory_order_relaxed), b = slot.b.load(std::memory_order_relaxed);
    e.value = (i16)(u16)a;
    e.depth = (u8)(a >> 16);
    e.flag = (u8)(a >> 24);
    e.gen = (u8)(a >> 32);
    e.line = (u8)(a >> 40);
    e.lo = (u8)(a >> 48);
    e.hi = (u8)(a >> 56);
    e.word = (u32)b;
    e.score = (i16)(u16)(b >> 32);
    e.blank = (signed char)(u8)(b >> 48);
    e.blank2 = (signed char)(u8)(b >> 56);
    return e.flag != 0 && (slot.check.load(std::memory_order_relaxed) ^ digest(a, b)) == key;
  }
  bool probe(u64 key, TTE& out) const { return read(tt_[key & tt_mask_], key, out); }
  void store(u64 key, int value, u8 depth, u8 flag, const Play* m) {
    Slot& slot = tt_[key & tt_mask_];
    TTE old;
    const bool old_ok = read(slot, key, old);
    if (old_ok && old.depth == DEPTH_EXACT && depth != DEPTH_EXACT) return;  // keep proven results
    // Play-out estimates at the leaves are plentiful: they never evict a searched
    // entry (a bound or a best move) written during this solve.
    if (depth == 0 && old.flag != 0 && old.gen == gen_ && old.depth > 0) return;
    TTE e;
    e.value = (i16)std::max(-32000, std::min(32000, value));
    e.depth = depth;
    e.flag = flag;
    e.gen = gen_;
    if (m) {
      e.line = m->line;
      e.lo = m->lo;
      e.hi = m->hi;
      e.word = m->word;
      e.score = m->score;
      e.blank = m->blank;
      e.blank2 = m->blank2;
    }
    const u64 a = (u64)(u16)e.value | (u64)e.depth << 16 | (u64)e.flag << 24 | (u64)e.gen << 32 | (u64)e.line << 40 | (u64)e.lo << 48 | (u64)e.hi << 56;
    const u64 b = (u64)e.word | (u64)(u16)e.score << 32 | (u64)(u8)e.blank << 48 | (u64)(u8)e.blank2 << 56;
    slot.put(key ^ digest(a, b), a, b);
  }
  // The move of an entry; false if it has none that can be made here.
  bool unpack(const State& s, int side, const TTE& e, Play& p) const {
    if (e.line == NO_MOVE) return false;
    p = Play();
    p.line = e.line;
    if (e.line == PASS) return true;
    if (e.line >= 2 * N || e.lo > e.hi || e.hi >= N || (size_t)e.word + N >= lex_->wl_letters.size()) return false;
    p.lo = e.lo;
    p.hi = e.hi;
    p.word = e.word;
    p.score = e.score;
    p.blank = e.blank;
    p.blank2 = e.blank2;
    const u8* w = lex_->wl_letters.data() + e.word;
    for (int i = e.lo; i <= e.hi; ++i) {
      const u8 t = s.b.sq[e.line < N ? e.line * N + i : i * N + (e.line - N)];
      const int L = w[i - e.lo];
      if (t) {
        if ((t & 31) != L) return false;
        continue;
      }
      const bool blank = i == e.blank || i == e.blank2;
      const u64 unit = unit_[blank ? BLANK : L];
      if (!unit || L < 1 || L > 26) return false;
      p.used += unit;
      p.face = (u8)(p.face + (blank ? 0 : TILE_SCORE[L]));
      ++p.ntiles;
    }
    return p.ntiles && p.ntiles <= s.n[side] && enough(s.have[side], p.used);
  }
  u64 full_key(const State& s, int side, int passes, int zeros) const {
    u64 h = 0;
    for (int r = 0; r < N; ++r) h += s.b.look[0][r];
    return mix64(h ^ salt_) ^ mix64(s.have[0] ^ mix64(s.have[1] + 1)) ^
           mix64(0x5157ull + (u64)(side | (passes & 7) << 1 | std::min(zeros, 7) << 4));
  }

  // Leaf estimate at the depth limit: both sides in turn play their highest-scoring
  // play (going out first) until the game ends; returns the spread gained by `side`.
  // Once the search is stopped the value is meaningless (callers check `stopped`).
  int greedy_playout(Worker& w, const State& from, State& s, int side0, int passes, int zeros) {
    s = from;
    int side = side0, spread = 0;
    for (int step = 0; step < 12; ++step) {
      if (out_of_time(w)) return 0;
      const int sign = side == side0 ? 1 : -1;
      Play p;
      const int value = greedy(w, s, side, p);
      if (value < 0) {  // must pass
        ++passes;
        ++zeros;
        if (passes >= 2 || zeros >= 6) return spread + sign * (s.face[side ^ 1] - s.face[side]);
        side ^= 1;
        continue;
      }
      if (value >= GOES_OUT) return spread + sign * (p.score + 2 * s.face[side ^ 1]);
      passes = 0;
      spread += sign * p.score;
      zeros = p.score == 0 ? zeros + 1 : 0;
      play(s, side, p);
      side ^= 1;
      if (zeros >= 6) break;  // six scoreless turns: the game ends as below
    }
    // Game over or not finished: each side is charged its remaining tiles.
    return spread + (side == side0 ? 1 : -1) * (s.face[side ^ 1] - s.face[side]);
  }

  // The squares of every line where a play changes what plays there depend on.
  struct Hits {
    u16 of[2 * N] = {};
    // Whether it changes a square of another play, or one just before or behind it.
    bool on(const Play& p) const { return (of[p.line] & (((4u << p.hi) - 1) ^ ((1u << p.lo >> 1) - (p.lo > 0)))) != 0; }
  };
  void hit(Hits& H, const Board& b, const Play& p) const {
    const bool down = p.line >= N;
    const int at = p.line % N, along = down ? N : 1, across = down ? 1 : N, first = down ? at : at * N;
    u16 *const same = H.of + (down ? N : 0), *const other = H.of + (down ? 0 : N);  // lines that go as the play does, and those across
    const u16 here = (u16)(1u << at);
    if (p.lo > 0) other[p.lo - 1] |= here;
    if (p.hi < N - 1) other[p.hi + 1] |= here;
    for (int i = p.lo; i <= p.hi; ++i) {
      const int s = first + i * along;
      if (b.sq[s]) continue;
      const u16 there = (u16)(1u << i);
      same[at] |= there;
      other[i] |= here;
      int a = at - 1;  // the squares at the ends of the tiles across
      while (a >= 0 && b.sq[s + (a - at) * across]) --a;
      if (a >= 0) same[a] |= there;
      a = at + 1;
      while (a < N && b.sq[s + (a - at) * across]) ++a;
      if (a < N) same[a] |= there;
    }
  }
  // Both sides' plays in the order of their scores, for `estimate`.
  void list_both(Worker& w, const State& s, int side) {
    for (int k = 0; k < 2; ++k) {
      moves(w, s, k ? side ^ 1 : side, w.moved);
      int count[257] = {};
      for (const Play& p : w.moved) ++count[256 - std::min<int>(p.score, 255)];
      for (int i = 1; i <= 256; ++i) count[i] += count[i - 1];
      std::vector<Play>& to = k ? w.theirs : w.ours;
      to.resize(w.moved.size());
      for (const Play& p : w.moved) to[(size_t)count[255 - std::min<int>(p.score, 255)]++] = p;
      group(to, w.groups[k]);
    }
  }
  static void group(const std::vector<Play>& list, typename Worker::Groups& G) {
    G.of.clear();
    if (list.size() < LONG_LIST) return;
    G.number.resize(list.size());
    int place[256];  // of the groups, by their tiles; there are 127 at most
    std::fill(place, place + 256, -1);
    for (size_t i = 0; i < list.size(); ++i) {
      size_t h = (size_t)(mix64(list[i].used) & 255);
      while (place[h] >= 0 && G.of[(size_t)place[h]].used != list[i].used) h = (h + 1) & 255;
      if (place[h] < 0) {
        place[h] = (int)G.of.size();
        G.of.push_back({list[i].used, 0, 0});
      }
      G.number[i] = (u8)place[h];
      ++G.of[(size_t)place[h]].end;
    }
    u32 sum = 0;
    for (auto& g : G.of) {
      const u32 n = g.end;
      g.first = g.end = sum;
      sum += n;
    }
    G.at.resize(list.size());
    for (size_t i = 0; i < list.size(); ++i) G.at[G.of[G.number[i]].end++] = (u32)i;
  }
  // The first play of the list that still stands and takes all tiles left, or (out: false) that they can make.
  static const Play* first_play(const std::vector<Play>& list, const typename Worker::Groups& G, u64 left, const Hits& H, bool out) {
    if (G.of.empty()) {
      for (const Play& p : list)
        if ((out ? p.used == left : enough(left, p.used)) && !H.on(p)) return &p;
      return nullptr;
    }
    size_t best = list.size();
    for (const auto& g : G.of) {
      if (out ? g.used != left : !enough(left, g.used)) continue;
      for (u32 i = g.first; i < g.end && G.at[i] < best; ++i)
        if (!H.on(list[G.at[i]])) best = G.at[i];
      if (out) break;
    }
    return best < list.size() ? &list[best] : nullptr;
  }
  // What move m is worth if both sides then take in turn the highest-scoring of the plays listed that still stands, or one
  // that goes out.  Nearly always this is what the play-out on the board gives; what the plays on the way make
  // possible is missing.  Proven: the other side goes out at once, so m is worth no more than that.
  int estimate(const Worker& w, const State& s, int side, const Play& m, bool& proven) const {
    proven = true;
    if (m.used == s.have[side]) return m.score + 2 * s.face[side ^ 1];
    proven = false;
    Hits H;
    u64 have[2] = {s.have[side], s.have[side ^ 1]};  // the side to move, the other one
    int face[2] = {s.face[side], s.face[side ^ 1]}, spread = m.score, passes = m.line == PASS;
    if (!passes) {
      hit(H, s.b, m);
      have[0] -= m.used;
      face[0] -= m.face;
    }
    for (int turn = 1, step = 0; step < 12; turn ^= 1, ++step) {
      const std::vector<Play>& of = turn ? w.theirs : w.ours;
      const u64 left = have[turn];
      if (const Play* const p = first_play(of, w.groups[turn], left, H, true)) {
        proven = step == 0 && !passes;
        return turn ? spread - p->score - 2 * face[0] : spread + p->score + 2 * face[1];
      }
      const Play* const best = first_play(of, w.groups[turn], left, H, false);
      if (!best) {
        if (++passes >= 2) break;
        continue;
      }
      passes = 0;
      spread += turn ? -best->score : best->score;
      have[turn] -= best->used;
      face[turn] -= best->face;
      hit(H, s.b, *best);
    }
    return spread + face[1] - face[0];
  }

  void finish(int depth) {
    int was = done_.load();
    while (was < depth && !done_.compare_exchange_weak(was, depth)) {
    }
  }
  // Whether the worker's iteration is over: the time is up, or another one has finished it.
  bool stopped(const Worker& w) const { return done_.load(std::memory_order_relaxed) >= w.depth; }
  bool out_of_time(Worker& w) {
    if (stopped(w)) return true;
    if (max_nodes_ && w.nodes >= max_nodes_) {
      finish(STOPPED);
      return true;
    }
    if (++w.ticks >= 32) {
      w.ticks = 0;
      if (now_s() > deadline_) {
        finish(STOPPED);
        return true;
      }
    }
    return false;
  }

  std::atomic<u64>& busy(u64 id) const { return busy_[(size_t)(id >> 40) % BUSY]; }
  bool is_busy(u64 id) const { return busy(id).load(std::memory_order_relaxed) == id || trial_ == 1; }
  void begin(u64 id) const {
    u64 none = 0;
    busy(id).compare_exchange_strong(none, id, std::memory_order_relaxed);
  }
  void end(u64 id) const { busy(id).compare_exchange_strong(id, 0, std::memory_order_relaxed); }

  static u32 hash_of(const Play& p) {
    return (u32)(mix64((u64)p.word << 24 | (u64)p.line << 16 | (u64)p.lo << 8 | (u64)((p.blank + 1) * 16 + p.blank2 + 1)) >> 32) | 1u;
  }

  // Value (for the side to move at ply `ply`) of playing m, i.e. m.score - value(child).
  int child_value(Worker& w, int side, int passes, int zeros, const Play& m, int depth, int alpha, int beta, int ply, bool& exact) {
    const State& s = w.at[ply];
    State& next = w.at[ply + 1];
    exact = true;
    if (m.line == PASS) {
      next = s;
      return -negamax(w, side ^ 1, passes + 1, zeros + 1, depth - 1, -beta, -alpha, ply + 1, exact);
    }
    if (m.used == s.have[side]) return m.score + 2 * s.face[side ^ 1];
    next = s;
    play(next, side, m);
    return m.score - negamax(w, side ^ 1, 0, m.score == 0 ? zeros + 1 : 0, depth - 1, -beta + m.score, -alpha + m.score, ply + 1, exact);
  }

  int negamax(Worker& w, int side, int passes, int zeros, int depth, int alpha, int beta, int ply, bool& exact) {
    ++w.nodes;
    if (out_of_time(w)) {
      exact = false;
      return 0;
    }
    const State& s = w.at[ply];
    if (passes >= 2 || zeros >= 6) {
      exact = true;
      return s.face[side ^ 1] - s.face[side];
    }
    const u64 key = full_key(s, side, passes, zeros);
    TTE e;
    Play ttm;
    bool have_tt = false;
    if (probe(key, e)) {
      if (e.depth >= depth) {
        const bool ex = e.depth == DEPTH_EXACT;
        if (e.flag == F_EXACT || (e.flag == F_LOWER && e.value >= beta) || (e.flag == F_UPPER && e.value <= alpha)) {
          exact = ex;
          return e.value;
        }
      }
      have_tt = unpack(s, side, e, ttm);
    }
    if (depth <= 0 || ply >= PLIES - 2) {
      exact = false;
      const int v = greedy_playout(w, s, w.at[ply + 1], side, passes, zeros);
      if (!stopped(w)) store(key, v, 0, F_EXACT, nullptr);
      return v;
    }
    const int alpha0 = alpha;
    int best = -100000;
    Play best_move;
    bool have_best = false;
    bool all_exact = true;
    int searched = 0;
    bool cut = false;
    std::vector<Play>& later = w.later[ply];
    later.clear();
    auto consider = [&](const Play& m, bool wait) {  // wait: not now if another worker is at it
      bool ex = true;
      int v;
      if (searched == 0) {  // the first move they search together
        v = child_value(w, side, passes, zeros, m, depth, alpha, beta, ply, ex);
      } else {
        const u64 id = sharing_ ? key ^ mix64(hash_of(m)) : 0;
        if (sharing_ && wait && is_busy(id)) {
          later.push_back(m);
          return;
        }
        if (sharing_) begin(id);
        v = child_value(w, side, passes, zeros, m, depth, alpha, alpha + 1, ply, ex);
        if (!stopped(w) && v > alpha && v < beta)
          v = child_value(w, side, passes, zeros, m, depth, alpha, beta, ply, ex);
        if (sharing_) end(id);
      }
      if (stopped(w)) return;
      ++searched;
      all_exact &= ex;
      if (v > best) {
        best = v;
        best_move = m;
        have_best = true;
      }
      if (v > alpha) alpha = v;
      if (alpha >= beta) {
        cut = true;
        if (m.line != PASS) {
          const u32 h = hash_of(m);
          if (w.killer[ply][0] != h) {
            w.killer[ply][1] = w.killer[ply][0];
            w.killer[ply][0] = h;
          }
        }
      }
    };
    // First the move that was best here before, or else the one a greedy player makes: it often settles the matter, and
    // finding it takes less than listing all moves.
    if (!have_tt) have_tt = greedy(w, s, side, ttm) >= 0;
    if (have_tt) consider(Play(ttm), true);
    if (!cut && !stopped(w)) {
      std::vector<Play>& mv = w.tried[ply];
      moves(w, s, side, mv);
      put_in_order(w, s, side, ply, mv);
      const int margin = depth <= 2 ? MARGIN[depth] : -1;
      bool judged = false;
      for (size_t i = 0; i < mv.size() && !cut; ++i) {
        if (searched && !judged) {  // the first move did not settle it: those that cannot matter go
          judged = true;
          list_both(w, s, side);
          size_t n = i;
          for (size_t j = i; j < mv.size() && !out_of_time(w); ++j) {
            if (have_tt && same(mv[j], ttm)) continue;
            bool proven = false;
            const int e = estimate(w, s, side, mv[j], proven);
            if (proven && e <= alpha) {
              best = std::max(best, e);
              continue;
            }
            mv[n] = mv[j];
            mv[n++].order = (i16)e;
          }
          if (stopped(w)) break;
          mv.resize(n);
          std::sort(mv.begin() + (long)i, mv.end(), goes_first);
          if (i >= mv.size()) break;
        }
        if (judged) {
          if (margin >= 0 && mv[i].order + margin <= alpha) {  // nor do the others
            all_exact = false;
            best = std::max(best, alpha);
            break;
          }
          consider(Play(mv[i]), true);
          if (stopped(w)) break;
          continue;
        }
        // The first few one by one, as one of them often settles it; then the rest at once.
        if (i < 3) std::iter_swap(mv.begin() + (long)i, std::min_element(mv.begin() + (long)i, mv.end(), goes_first));
        else if (i == 3) std::sort(mv.begin() + 3, mv.end(), goes_first);
        const Play m = mv[i];
        if (have_tt && same(m, ttm)) continue;
        consider(m, true);
        if (stopped(w)) break;
      }
      for (size_t i = 0; i < later.size() && !cut && !stopped(w); ++i) {
        if (margin >= 0 && later[i].order + margin <= alpha) {
          all_exact = false;
          best = std::max(best, alpha);
          continue;
        }
        consider(Play(later[i]), false);
      }
    }
    if (stopped(w)) {
      exact = false;
      return best > -100000 ? best : 0;
    }
    exact = all_exact;
    const u8 flag = best <= alpha0 ? F_UPPER : (best >= beta ? F_LOWER : F_EXACT);
    store(key, best, all_exact ? DEPTH_EXACT : (u8)std::min(depth, 254), flag, have_best ? &best_move : nullptr);
    return best;
  }
  static bool same(const Play& a, const Play& b) {
    return a.line == b.line && a.lo == b.lo && a.word == b.word && a.blank == b.blank && a.blank2 == b.blank2;
  }
  // Search order: going out first, then what cut the search at this ply before, then by score plus the value of
  // tiles unloaded (Play::order as it comes); passing last.
  void put_in_order(const Worker& w, const State& s, int side, int ply, std::vector<Play>& mv) const {
    const u32 k0 = ply >= 0 ? w.killer[ply][0] : 0, k1 = ply >= 0 ? w.killer[ply][1] : 0;
    for (Play& p : mv) {
      if (p.used == s.have[side]) {
        p.order = (i16)(20000 + p.score);
      } else if (k0 || k1) {
        const u32 h = hash_of(p);
        if (h == k0 || h == k1) p.order = (i16)(p.order + 10000);
      }
    }
    Play pass;
    pass.line = PASS;
    pass.order = -30000;
    mv.push_back(pass);
  }

  // The moves at the root in the order of their estimates, for the first iteration, and a first value.  False: there was no
  // time for that.
  bool root_search(Worker& w, const State& at, int zeros, const EndgameParams& p) {
    std::vector<Play>& root = round_.root;
    moves(w, at, 0, root);
    put_in_order(w, at, 0, -1, root);
    list_both(w, at, 0);
    if (root.size() > LONG_LIST) std::sort(root.begin(), root.end(), goes_first);  // the time may not be enough for all
    for (size_t i = 0; i < root.size(); ++i) {
      if (i && out_of_time(w)) {  // the others come after those that have an estimate
        for (; i < root.size(); ++i) root[i].order = -30000;
        break;
      }
      bool proven = false;
      root[i].order = (i16)estimate(w, at, 0, root[i], proven);
    }
    std::sort(root.begin(), root.end(), goes_first);
    round_.vals.assign(root.size(), 0);
    round_.best = root[0];
    round_.value = root[0].order;  // the estimate, should there be no time for more
    round_.depth = round_.found_depth = 0;
    round_.solved = false;
    // Depth 0: both sides play greedily to the end.  A first estimate of the value,
    // for when not even one ply of search fits in the time limit.  If no more than that is asked for (the pre-endgame's
    // first pass), the best of the estimates of all moves serves: it says more and is there already.
    if (p.max_depth > 0 && !p.decided[0]) {
      const int v = greedy_playout(w, at, w.at[1], 0, 0, zeros);
      if (!stopped(w)) round_.value = v;
    }
    return !stopped(w);
  }

  // Iterative deepening at the root: one ply, two, four, six and so on, since an odd depth costs about as much as the next
  // even one and says less (MAGPIE's solver takes these steps too).  All workers are at the same iteration: when one has
  // finished it the others leave it, and all begin the next with its order of the moves.
  void deepen(Worker& w, const State& at, int zeros, const EndgameParams& p, double t0, const std::function<void()>* get_help) {
    const bool who = p.decided[0] > 0;  // who wins is all that is asked
    const int low = who ? -p.lead - p.decided[1] - 1 : -100000, beta = who ? -p.lead + p.decided[1] + 1 : 100000;
    w.at[0] = at;
    std::vector<Play> root;
    std::vector<int> nv;
    std::vector<size_t> later;
    for (;;) {
      {
        const std::lock_guard<std::mutex> hold(round_.lock);
        w.depth = round_.depth + (round_.depth < 2 ? 1 : 2);
        if (round_.solved || w.depth > p.max_depth) return;
        if (who && std::abs(p.lead + round_.value) >= p.decided[(size_t)std::min(round_.depth, 7)]) return;  // beyond doubt
        root = round_.root;
      }
      if (get_help && (trial_ || now_s() - t0 > SHARE_AFTER)) {
        (*get_help)();
        get_help = nullptr;
      }
      const int depth = w.depth;
      int alpha = low, it_best = -1, it_val = -100000;
      bool all_exact = true, best_exact = true;
      nv.assign(root.size(), it_val);
      unsigned seen = 0;
      later.clear();
      const int margin = depth <= 2 ? MARGIN[depth] : depth <= 4 ? ROOT_MARGIN : -1;
      for (size_t k = 0; k < root.size() + later.size(); ++k) {
        const size_t i = k < root.size() ? k : later[k - root.size()];
        const Play& m = root[i];
        // Has another worker found a better one?  Not asked under the lock for every move: with both blanks there are up to
        // 60,000 of them, nearly all skipped.  News that is seen a little late costs time, nothing else.
        if (i && round_.news.load(std::memory_order_relaxed) != seen) {
          const std::lock_guard<std::mutex> hold(round_.lock);
          seen = round_.news.load(std::memory_order_relaxed);
          if (round_.found_depth == depth && round_.found_value > alpha) {
            alpha = it_val = round_.found_value;
            it_best = (int)round_.found;
            best_exact = round_.found_exact;
          }
        }
        if (i && margin >= 0 && m.order + margin <= alpha) {  // not worth a search yet
          all_exact = false;
          nv[i] = std::min((int)m.order, alpha);
          continue;
        }
        bool ex = true;
        int v;
        if (i == 0) {
          v = child_value(w, 0, 0, zeros, m, depth, alpha, beta, 0, ex);
        } else {
          const u64 id = salt_ ^ mix64(hash_of(m));
          if (sharing_ && k < root.size() && is_busy(id)) {
            later.push_back(i);
            continue;
          }
          if (sharing_) begin(id);
          v = child_value(w, 0, 0, zeros, m, depth, alpha, alpha + 1, 0, ex);
          if (!stopped(w) && v > alpha && v < beta) v = child_value(w, 0, 0, zeros, m, depth, alpha, beta, 0, ex);
          if (sharing_) end(id);
        }
        if (stopped(w)) break;
        all_exact &= ex;
        nv[i] = v;
        if (v <= it_val) continue;
        it_val = v;
        it_best = (int)i;
        best_exact = true;  // as far as `all_exact` says
        alpha = std::max(alpha, v);
        {
          const std::lock_guard<std::mutex> hold(round_.lock);
          if (round_.found_depth < depth || (round_.found_depth == depth && round_.found_value < v)) {
            round_.found_depth = depth;
            round_.found_value = v;
            round_.found = i;
            round_.found_exact = ex;
            ++round_.news;
          }
        }
        if (alpha >= beta) {  // the others need not be searched
          all_exact = ex;
          for (size_t j = i + 1; j < root.size(); ++j) nv[j] = std::min((int)root[j].order, alpha - 1);
          break;
        }
      }
      const std::lock_guard<std::mutex> hold(round_.lock);
      if (round_.depth >= depth) continue;  // another worker was faster
      if (stopped(w)) {
        // A move that beat the previous best in the unfinished iteration is trusted, unless all that is known is that both lose.
        if (round_.found_depth == depth && round_.found > 0 && round_.found_value > low) {
          round_.best = round_.root[round_.found];
          round_.value = round_.found_value;
        }
        return;
      }
      nv[(size_t)it_best] = it_val;
      all_exact &= best_exact;
      round_.best = root[(size_t)it_best];
      round_.value = it_val;
      round_.depth = depth;
      round_.solved = all_exact;
      std::vector<size_t> idx(root.size());
      std::iota(idx.begin(), idx.end(), 0);
      // The best move is first, also before those in front of it that are only known to be no better: with several workers one
      // may have looked at them when another had found the best already.
      if (sharing_) std::rotate(idx.begin(), idx.begin() + it_best, idx.begin() + it_best + 1);
      std::stable_sort(idx.begin(), idx.end(), [&](size_t x, size_t y) { return nv[x] > nv[y]; });
      if (trial_ == 2 && !all_exact) std::reverse(idx.begin(), idx.begin() + (long)std::min<size_t>(4, idx.size()));
      for (size_t i = 0; i < idx.size(); ++i) {
        round_.root[i] = root[idx[i]];
        round_.vals[i] = nv[idx[i]];
      }
      if (p.verbose)
        std::cerr << fmt("  endgame depth %2d: best %-22s value %+4d  %.2fs%s\n", depth, move_str(at.b, as_move(at.b, round_.best)).c_str(), it_val,
                         now_s() - t0, all_exact ? "  (exact)" : "");
      const bool last = all_exact || now_s() > deadline_;
      finish(last ? STOPPED : depth);
      if (last) return;
    }
  }

  std::vector<Move> principal_variation(State s, int zeros, const Move& first) const {
    std::vector<Move> pv;
    int side = 0, passes = 0;
    Move m = first;
    for (int ply = 0; ply < 30; ++ply) {
      pv.push_back(m);
      if (m.type == MT_PLACE) {
        s.b.place(*lex_, m);
        for (int i = 0; i < m.len; ++i) {
          if (!m.tiles[i]) continue;
          s.have[side] -= unit_[tile_rack_code(m.tiles[i])];
          s.face[side] -= tile_face(m.tiles[i]);
          --s.n[side];
        }
        passes = 0;
        zeros = m.score == 0 ? zeros + 1 : 0;
        if (!s.n[side]) break;
      } else {
        ++passes;
        ++zeros;
      }
      side ^= 1;
      if (passes >= 2 || zeros >= 6) break;
      TTE e;
      Play p;
      if (!probe(full_key(s, side, passes, zeros), e) || !unpack(s, side, e, p)) break;
      m = as_move(s.b, p);
    }
    return pv;
  }
};

// =====================================================================================
// §13  Pre-endgame: exactly one tile in the bag
// =====================================================================================
//
//  Any play that uses at least one tile draws the last tile and empties the bag.  The
//  unseen pool is the opponent's 7 tiles plus the bag tile, so for each candidate we
//  enumerate which of the unseen tiles is the one we draw, solve the resulting endgame
//  (opponent to move) and average.  Candidates are ranked by win probability and, for a
//  little, by expected spread: first by the estimates of the replies (cheap, so every
//  candidate gets a value), then the leaders again with 1, 2, 4, 6, ... plies of search,
//  more of them at first than later.  When the leaders are solved and time is left, the
//  next ones get their turn.  How it was found: experiments/README.md, section 23.

struct PegResult {
  struct Row {
    Move move;
    double win = 0;
    double spread = 0;  // expected spread change for us
    bool exact = true;
  };
  std::vector<Row> rows;  // best first
  double seconds = 0;
};

class PreEndgameSolver {
  static constexpr int LEADERS = 6;  // searched deeper than 2 plies; twice as many to 2, three times as many to 1
  static constexpr double POINT = 0.0005;  // what a point of spread is worth beside a won game

 public:
  PreEndgameSolver(const Lexicon* lex, const LeaveTable* lt) : lex_(lex), lt_(lt) {}

  // A value that is not proven is off by so many points (one standard deviation), after a search of 0, 1, 2 to 3, 4 to 5
  // and more plies: it counts as a chance of winning, not as a game won or lost.
  static double blur(int depth) { return 6.0 * (depth <= 0 ? 1.0 : depth == 1 ? 0.7 : depth <= 3 ? 0.55 : depth <= 5 ? 0.4 : 0.3); }

  // An endgame solver for each thread, kept from turn to turn.
  const std::vector<std::unique_ptr<EndgameSolver>>& solvers(int threads) {
    while ((int)solvers_.size() < std::max(1, threads)) solvers_.emplace_back(new EndgameSolver(lex_, 18));
    for (auto& s : solvers_) s->beside(threads);
    return solvers_;
  }

  PegResult solve(const Position& P, int max_candidates, double time_limit, int threads, bool verbose = false,
                  const Move* must_include = nullptr) {
    PegResult R;
    const double t0 = now_s();
    MoveGen gen(lex_, lt_);
    std::vector<Move> all;
    EvalCtx ctx;
    ctx.bag = P.bag_n;
    ctx.allow_exchange = false;
    gen.generate_all(P.board, P.rack, ctx, all);
    sort_by_equity(all);
    std::vector<Move> cands;
    for (const auto& m : all) {
      if (m.type == MT_PLACE) cands.push_back(m);
      if ((int)cands.size() >= max_candidates) break;
    }
    int forced = -1;  // candidate that must be evaluated (review: the move actually played)
    if (must_include && must_include->type == MT_PLACE) {
      for (size_t c = 0; c < cands.size() && forced < 0; ++c)
        if (cands[c].same_as(*must_include)) forced = (int)c;
      if (forced < 0)
        for (const auto& m : all)
          if (m.same_as(*must_include)) {
            forced = (int)cands.size();
            cands.push_back(m);
            break;
          }
    }
    if (cands.empty()) return R;
    // Distinct possible bag tiles.
    std::vector<std::pair<int, int>> tiles;  // (letter, count)
    for (int L = 0; L < NLET; ++L)
      if (P.unseen.c[L]) tiles.push_back({L, P.unseen.c[L]});
    const int total = P.unseen.n;
    const int nt = (int)tiles.size();
    struct Job {
      int value = 0;
      int depth = -1;  // search depth its value comes from (-1: none yet)
      bool exact = false;
    };
    std::vector<Job> jobs(cands.size() * nt);  // candidate c, tile t: jobs[c * nt + t]
    // Everything, setup included, must fit in the time limit: no endgame starts
    // after the deadline.
    const double deadline = t0 + time_limit * 0.95;
    // All these endgames are about the same tiles, so the lists of plays and the table of a solver serve for the next one.
    Rack pool = P.rack;
    for (int L = 0; L < NLET; ++L) pool.add(L, P.unseen.c[L]);
    std::vector<char> begun;  // whether a solver has worked on this position
    // Solves the draws of candidates `cs` (in that order) to `depth` plies, 0 meaning
    // both sides just play greedily to the end.  A solve cut off by the deadline
    // leaves the job as it was.
    auto run = [&](const std::vector<int>& cs, int depth) {
      std::vector<int> which;
      for (int c : cs)
        for (int t = 0; t < nt; ++t)
          if (!jobs[c * nt + t].exact && jobs[c * nt + t].depth < depth) which.push_back(c * nt + t);
      std::atomic<size_t> next{0};
      begun.resize(solvers(threads).size(), 0);
      auto worker = [&](int id) {
        EndgameSolver& eg = *solvers_[(size_t)id];
        while (true) {
          const size_t k = next.fetch_add(1);
          if (k >= which.size()) break;
          const double left = deadline - now_s();
          if (left <= 0.001) break;
          Job& J = jobs[which[k]];
          const Move& m = cands[which[k] / nt];
          const int L = tiles[which[k] % nt].first;
          Board nb = P.board;
          nb.place(*lex_, m);
          Rack mine = P.rack;
          mine.sub_all(m.used());
          mine.add(L);
          Rack opp = P.unseen;
          opp.sub(L);
          EndgameParams ep;
          ep.time_limit = left;
          ep.max_depth = depth;
          ep.tt_bits = 18;
          ep.pool = &pool;
          ep.fresh = !begun[(size_t)id];
          begun[(size_t)id] = 1;
          const EndgameResult er = eg.solve(nb, opp, mine, m.score == 0 ? P.zeros + 1 : 0, ep);
          if (!er.solved && er.depth < depth) continue;
          J.value = m.score - er.value;
          J.exact = er.solved;
          J.depth = depth;
        }
      };
      if (threads <= 1) worker(0);
      else side_by_side(threads, worker);
    };
    auto complete = [&](int c, int depth) {
      for (int t = 0; t < nt; ++t)
        if (!jobs[c * nt + t].exact && jobs[c * nt + t].depth < depth) return false;
      return true;
    };
    auto row_of = [&](int c) {
      PegResult::Row row;
      row.move = cands[c];
      for (int t = 0; t < nt; ++t) {
        const Job& J = jobs[c * nt + t];
        const double w = (double)tiles[t].second / total;
        const int final_spread = P.spread() + J.value;
        row.win += w * (!J.exact ? 0.5 * std::erfc(-final_spread / (blur(J.depth) * std::sqrt(2.0)))
                                 : final_spread > 0 ? 1.0 : final_spread == 0 ? 0.5 : 0.0);
        row.spread += w * J.value;
        row.exact = row.exact && J.exact;
      }
      return row;
    };
    auto better = [](const PegResult::Row& a, const PegResult::Row& b) {
      return a.win + POINT * a.spread > b.win + POINT * b.spread;
    };
    // Candidates ranked so far, best first, with their rows.
    std::vector<int> rank;
    std::vector<PegResult::Row> rows;
    // Re-ranks the candidates in `cs` among themselves and moves them to the front,
    // above everything that was not searched as deep.
    auto promote = [&](const std::vector<int>& cs) {
      std::vector<std::pair<PegResult::Row, int>> v;
      for (int c : cs) v.push_back({row_of(c), c});
      std::stable_sort(v.begin(), v.end(), [&](const std::pair<PegResult::Row, int>& a, const std::pair<PegResult::Row, int>& b) {
        return better(a.first, b.first);
      });
      std::vector<int> nrank;
      std::vector<PegResult::Row> nrows;
      for (const auto& x : v) {
        nrank.push_back(x.second);
        nrows.push_back(x.first);
      }
      for (size_t i = 0; i < rank.size(); ++i)
        if (std::find(cs.begin(), cs.end(), rank[i]) == cs.end()) {
          nrank.push_back(rank[i]);
          nrows.push_back(rows[i]);
        }
      rank.swap(nrank);
      rows.swap(nrows);
    };
    // Pass 1, every candidate and draw: the best estimate of the replies.
    {
      std::vector<int> order;
      if (forced >= 0) order.push_back(forced);
      for (int c = 0; c < (int)cands.size(); ++c)
        if (c != forced) order.push_back(c);
      run(order, 0);
      std::vector<int> ok;
      for (int c : order)
        if (complete(c, 0)) ok.push_back(c);
      promote(ok);
    }
    // Deeper rounds over the leaders, one depth at a time so that the candidates
    // compared were searched equally deep.  When time runs out during a round, only
    // the leading candidates whose draws were all searched are re-ranked.
    int leaders = LEADERS;
    for (int d = 1; d <= 40 && now_s() < deadline; d += d < 2 ? 1 : 2) {
      const size_t many = std::min<size_t>((size_t)(leaders * (d == 1 ? 3 : d == 2 ? 2 : 1)), rank.size());
      std::vector<int> top(rank.begin(), rank.begin() + (long)many);
      const bool forced_extra = forced >= 0 && complete(forced, 0) && std::find(top.begin(), top.end(), forced) == top.end();
      bool all_exact = true;
      for (int c : top)
        for (int t = 0; t < nt; ++t) all_exact = all_exact && jobs[c * nt + t].exact;
      if (all_exact && many < rank.size() && rows[0].win < 1.0 - 1e-9) {  // solved, and not won for certain: the next ones
        leaders *= 2;
        d = 0;
        continue;
      }
      if (top.size() < 2 || all_exact) break;
      std::vector<int> order;
      if (forced_extra) order.push_back(forced);
      order.insert(order.end(), top.begin(), top.end());
      run(order, d);
      size_t p = 0;
      while (p < top.size() && complete(top[p], d)) ++p;
      if (p < 2) break;
      std::vector<int> done(top.begin(), top.begin() + p);
      if (forced_extra && complete(forced, d)) done.push_back(forced);
      promote(done);
      if (p < top.size()) break;
    }
    R.rows = rows;
    R.seconds = now_s() - t0;
    if (verbose)
      for (size_t i = 0; i < std::min<size_t>(8, R.rows.size()); ++i)
        std::cerr << fmt("  peg %-22s win %5.1f%%  spread %+6.1f%s\n", move_str(P.board, R.rows[i].move).c_str(),
                         100 * R.rows[i].win, R.rows[i].spread, R.rows[i].exact ? " (exact)" : "");
    return R;
  }

 private:
  const Lexicon* lex_;
  const LeaveTable* lt_;
  std::vector<std::unique_ptr<EndgameSolver>> solvers_;
};

// =====================================================================================
// §13b  Pre-endgame: two to four tiles in the bag
// =====================================================================================
//
//  Of the 9 to 11 tiles that nobody has seen the bag holds two, three or four: one of 36, 120 or 330 sets.  All moves are tried
//  with the same sets, taken in an order in which every tile is in the bag about equally often:
//    1. The legal moves, as many as there is time for, are played out by static play with a few sets, the better half of them
//       with more, and so on.
//    2. For the leaders the endgame solver says who wins once the bag is empty.  After a move that leaves tiles in the bag the
//       opponent has to reply before that, who sees neither our rack nor the bag: it takes the best of a few replies by static
//       play-outs over the tiles that it does not see.
//  What the static play-outs say of a move is a guess at what the solver would say, with a known error; the solver's word on
//  more and more sets takes its place.  The next set goes to the move that is best, or second best, in a draw from what is known
//  of all of them (top-two Thompson sampling), so that the time goes where the choice is still open.  Once it is settled, the
//  endgames of the best few moves are searched deeper.
//
//  Every set counts as equally likely, also when the opponent's last move is known: what that says of the tiles kept (§14) is
//  not used here.

struct LateResult {
  struct Row {
    Move move;
    double win = 0;     // chance of winning
    double spread = 0;  // points gained from here to the end of the game if both sides play static best moves, on average
    int sets = 0;       // for so many sets of tiles the endgame solver has said who wins
    double err = 0;     // how far off `win` may be because of the others (one standard deviation)
  };
  std::vector<Row> rows;     // the leaders, best first; none: there is nothing to say
  int legal = 0, tried = 0;  // the moves there are, and those played out
  int sets = 0;              // the sets of tiles there are, equal ones counted as often as they come
  long playouts = 0, endgames = 0;
  double seconds = 0;
};

class LateSolver {
  static constexpr double STATIC_TIME = 0.35;  // share of the time for the first step
  static constexpr size_t FIRST = 800;         // moves that begin, at most
  static constexpr size_t LEADERS = 24;        // moves whose endgames may be searched
  static constexpr int AHEAD = 6;              // static play-outs of such a move beside each set that is solved
  static constexpr size_t REPLIES = 10;        // the opponent chooses from so many replies,
  static constexpr float REPLY_GAP = 30;       // none of them so many points of static equity below the best,
  static constexpr int REPLY_DRAWS = 8;        // by play-outs of so many draws
  static constexpr size_t FINAL = 4;           // moves whose endgames are searched deeper in the end,
  static constexpr double CLOSE = 0.06;        // if their chance is so close to that of the best
  static constexpr double POINT = 0.0008;      // what a point of spread is worth beside a won game
  static constexpr double SOFT = 10;           // the final spread of a static play-out is off by so many points (one standard deviation)
  // How the solver's share of wins differs from that of the static play-outs, where these say a half; next to nothing where
  // they say that the game is all but decided.
  static constexpr double OFF = 0.17;    // one standard deviation from move to move
  static constexpr double PART = 0.3;    // from set to set the solver follows so much of what the static play-outs say,
  static constexpr double NOISE = 0.06;  // and the rest has this variance
  struct Effort {    // of the search of an endgame
    int depth;       // plies, at most
    long nodes;      // and nodes
    double decided;  // it ends when one side is so many standard deviations ahead
  };
  static constexpr Effort QUICK = {2, 600, 3}, DEEP = {10, 3000, 4};

 public:
  static constexpr int MOST = 4;            // tiles in the bag
  static constexpr size_t MOST_ASKED = 4;   // moves asked about that are searched as deep as the best
  static constexpr double SHORTEST = 0.95;  // seconds; in much less `Simulator::widen` chooses as well (a second, less what a protocol keeps back)
  static constexpr double FOUR = 2.85;      // and seconds of one thread's time with four tiles in the bag: at 1 s it is not proven to gain, at 3 s it is
  // About a move that the caller names it is the better judge in any time, with four tiles in the bag from so many seconds of one
  // thread's time (docs/HANDOVER.md): a move it would choose with more time it seldom calls a mistake.
  static constexpr double FOUR_NAMED = 0.5;

  struct Set {
    Rack opp;             // what the opponent holds
    std::vector<u8> bag;  // the other tiles, in an order of chance
  };

  LateSolver(const Lexicon* lex, const LeaveTable* lt, const Simulator* sim, PreEndgameSolver* one)
      : lex_(lex), lt_(lt), sim_(sim), one_(one) {}

  // The different sets of b of these tiles, and the order in which they are taken: equal ones as often as they come.
  static void make_sets(const Rack& unseen, int b, Rng& rng, std::vector<Set>& sets, std::vector<int>& order) {
    std::vector<u8> t;
    for (int L = 0; L < NLET; ++L)
      for (int j = 0; j < unseen.c[L]; ++j) t.push_back((u8)L);
    const int n = (int)t.size();
    std::vector<std::vector<int>> all;  // places in t
    std::vector<int> pick((size_t)b);
    std::iota(pick.begin(), pick.end(), 0);
    while (true) {
      all.push_back(pick);
      int i = b - 1;
      while (i >= 0 && pick[(size_t)i] == n - b + i) --i;
      if (i < 0) break;
      ++pick[(size_t)i];
      for (int j = i + 1; j < b; ++j) pick[(size_t)j] = pick[(size_t)j - 1] + 1;
    }
    for (size_t i = all.size() - 1; i > 0; --i) std::swap(all[i], all[rng.below((u32)i + 1)]);
    sets.clear();
    order.clear();
    std::vector<int> times((size_t)n, 0);  // how often each tile was in the bag so far
    std::map<std::vector<u8>, int> known;
    while (!all.empty()) {  // next the one whose tiles were there least often
      size_t best = 0;
      int least = 1 << 30;
      for (size_t i = 0; i < all.size(); ++i) {
        int s = 0;
        for (int x : all[i]) s += times[(size_t)x] * (times[(size_t)x] + 1);
        if (s < least) {
          least = s;
          best = i;
        }
      }
      std::vector<u8> bag;  // sorted, as t is
      for (int x : all[best]) {
        ++times[(size_t)x];
        bag.push_back(t[(size_t)x]);
      }
      all[best] = all.back();
      all.pop_back();
      const auto it = known.insert({bag, (int)sets.size()});
      order.push_back(it.first->second);
      if (!it.second) continue;
      Set S;
      S.opp = unseen;
      for (u8 L : bag) S.opp.sub(L);
      for (size_t i = bag.size() - 1; i > 0; --i) std::swap(bag[i], bag[rng.below((u32)i + 1)]);
      S.bag = bag;
      sets.push_back(S);
    }
  }

  // The best of all legal moves with 2 to MOST tiles in the bag.  No rows: there is nothing to say (no time, told to stop, only
  // one move, or more different letters than the endgame solver has room for).  Every thread has an endgame solver of its own
  // and works on a set of tiles of its own; with more than one the answer is not always the same.  The moves `asked` about are
  // among the rows, tried on as many sets and searched as deep as the best (or there is nothing to say), and then all of the time is used.
  LateResult solve(const Position& P, double time_limit, int threads, u64 seed = 0, const std::vector<Move>& asked = {}) {
    LateResult R;
    const double t0 = now_s();
    P_ = &P;
    end_ = t0 + 0.96 * time_limit;
    pool_ = P.rack;
    pool_.add_all(P.unseen);
    int kinds = 0;
    for (int L = 0; L < NLET; ++L) kinds += pool_.c[L] > 0;
    if (kinds > 16 || P.opp_n < RACK_SIZE || P.bag_n < 2 || P.bag_n > MOST || now_s() >= end_) return R;
    threads = std::max(1, threads);
    const auto& solvers = one_->solvers(threads);
    helpers_.resize((size_t)threads);
    for (size_t i = 0; i < helpers_.size(); ++i) {
      if (!helpers_[i]) helpers_[i].reset(new Helper(lex_, lt_));
      helpers_[i]->eg = solvers[i].get();
      helpers_[i]->begun = false;
      helpers_[i]->playouts = helpers_[i]->endgames = 0;
    }
    Rng rng(seed ? seed : time_seed());
    make_sets(P.unseen, P.bag_n, rng, sets_, order_);
    const int total = R.sets = (int)order_.size();
    again_.assign(order_.size(), 0);
    for (size_t k = 0, known = 0; k < order_.size(); ++k) {
      if ((size_t)order_[k] < known) again_[k] = 1;
      else ++known;
    }
    std::vector<Move> all;
    helpers_[0]->gen.generate_all(P.board, P.rack, Simulator::ctx_for(P), all);
    sort_by_equity(all);
    R.legal = (int)all.size();
    for (const Move& m : asked)  // these come first
      all.erase(std::remove_if(all.begin(), all.end(), [&](const Move& x) { return x.same_as(m); }), all.end());
    all.insert(all.begin(), asked.begin(), asked.end());
    const int na = (int)asked.size();  // so the first `na` of C are those asked about
    if (all.size() < 2) return R;
    if (all.size() > FIRST) all.resize(FIRST);
    std::vector<Cand> C(all.size());
    std::vector<int> in(all.size());  // those that are still in, by their places in C
    std::iota(in.begin(), in.end(), 0);
    for (size_t i = 0; i < all.size(); ++i) {
      Cand& x = C[i];
      x.m = all[i];
      x.left = P.bag_n;
      x.kept = P.rack;
      x.after = P.board;
      if (x.m.type == MT_PLACE) {
        x.left = std::max(0, P.bag_n - (int)x.m.ntiles);
        x.kept.sub_all(x.m.used());
        x.after.place(*lex_, x.m);
      }
      x.spread.assign(sets_.size(), NONE);
      x.win.assign(sets_.size(), -1.f);
      x.sure.assign(sets_.size(), 0);
    }
    std::vector<double> mean(in.size()), sd(in.size()), draw(in.size());  // of those in `in`
    const auto best_first = [&](size_t n) {  // the first n of them
      std::vector<std::pair<double, int>> v;
      for (size_t i = 0; i < n; ++i) {
        judge(C[(size_t)in[i]], mean[i], sd[i]);
        v.push_back({-mean[i], in[i]});
      }
      std::stable_sort(v.begin(), v.end(), [](const std::pair<double, int>& a, const std::pair<double, int>& b) { return a.first < b.first; });
      for (size_t i = 0; i < n; ++i) {
        in[i] = v[i].second;
        judge(C[(size_t)in[i]], mean[i], sd[i]);
      }
    };

    const auto first_go_on = [&](size_t n) {  // and those asked about
      bool moved = false;
      for (size_t k = n; k < in.size() && na; ++k)
        if (in[k] < na) {
          std::rotate(in.begin() + (std::ptrdiff_t)n, in.begin() + (std::ptrdiff_t)k, in.begin() + (std::ptrdiff_t)k + 1);
          ++n;
          moved = true;
        }
      if (n < in.size()) in.resize(n);
      for (size_t i = 0; i < in.size() && moved; ++i) judge(C[(size_t)in[i]], mean[i], sd[i]);
    };

    // 1. Static play-outs.  In each round all that are still in have the same sets.
    learn(C, {});
    const double begin = now_s(), end1 = begin + STATIC_TIME * std::max(0.0, end_ - begin);
    int rounds = 1, ns = 0;  // ns: sets that all of them have had
    for (double n = 0.5 * (double)in.size(); n > (double)LEADERS; n /= 2) ++rounds;
    double cost = 1e-9;  // seconds a play-out, with all threads at work
    for (int round = 0; round < rounds && now_s() < end_; ++round) {
      const double t1 = now_s(), until = t1 + (end1 - t1) / (rounds - round);
      while (ns < total) {
        const double t = now_s();
        const bool first = ns < 2;  // these show what a play-out costs: there is to be time for three sets, or fewer moves begin
        const double stop = first ? t + (until - t1) / 3 : end_;
        // Several sets at once only for the sake of the threads, and never more than so far: a coarse clock may say that those took no time.
        const double fit = 0.5 * (until - t) / (cost * (double)in.size());
        const int many = first || threads == 1 ? 1 : (int)std::max(1.0, std::min((double)std::min(ns, total - ns), fit));
        const size_t jobs = in.size() * (size_t)many;
        std::atomic<size_t> next{0}, done{jobs};  // done: the jobs before the first that was left out
        together([&](Helper& h) {
          for (size_t j = next.fetch_add(1); j < jobs; j = next.fetch_add(1)) {
            if ((!first || j >= 16) && now_s() > stop) {
              for (size_t was = done.load(); j < was && !done.compare_exchange_weak(was, j);) {}
              return;
            }
            Cand& x = C[(size_t)in[j % in.size()]];
            const size_t k = (size_t)ns + j / in.size();
            if (!again_[k]) x.spread[(size_t)order_[k]] = play_out(h, x, order_[k]);
          }
        });
        const double now = now_s();
        cost = std::max(1e-9, (now - t) / (double)jobs);
        if (first) in.resize(done.load());
        else if (done.load() < jobs) break;
        ns += many;
        if (ns >= 2 && now + 0.5 * cost * (double)in.size() >= until) break;
      }
      for (int c : in) count(C[(size_t)c]);
      if (round == 0) R.tried = (int)in.size();
      best_first(in.size());
      first_go_on(std::min(in.size(), std::max<size_t>(LEADERS, (in.size() + 1) / 2)));
    }
    first_go_on(std::min<size_t>(in.size(), LEADERS));

    // 2. Endgames.  Every thread takes the next move and set, and puts down what it has found.
    for (int c : in) C[(size_t)c].given_s = ns;
    const auto to_do = [&](size_t i) { return C[(size_t)in[i]].given_w < total; };
    const auto choose = [&]() {  // in.size(): the choice is settled
      const size_t n = in.size(), top = (size_t)(std::max_element(mean.begin(), mean.begin() + (long)n) - mean.begin());
      for (size_t i = 0; i < n && na; ++i)
        if (in[i] < na && to_do(i) && C[(size_t)in[i]].given_w < C[(size_t)in[top]].given_w) return i;
      bool open = false;
      for (size_t i = 0; i < n && !open; ++i) open = to_do(i) && mean[top] - mean[i] < 3 * sd[i];
      if (!open) return na && to_do(top) ? top : n;  // whoever asks wants to know how much worse, too
      const bool second = rng.next() >> 63;
      size_t ahead = n;
      for (int tries = 0; tries < 8; ++tries) {
        size_t best = 0;
        for (size_t i = 0; i < n; ++i) {
          draw[i] = mean[i] + sd[i] * std::sqrt(-2 * std::log(1 - rng.uniform())) * std::cos(6.283185307179586 * rng.uniform());
          if (draw[i] > draw[best]) best = i;
        }
        if (second && ahead == n) ahead = best;
        else if (best != ahead && to_do(best)) return best;
      }
      size_t likely = n;  // of those that still have sets
      for (size_t i = 0; i < n; ++i)
        if (to_do(i) && (likely == n || mean[i] + sd[i] > mean[likely] + sd[likely])) likely = i;
      return likely;
    };
    std::mutex mu;  // over everything but the play-outs and the endgames themselves
    long steps = 0;
    together([&](Helper& h) {
      std::unique_lock<std::mutex> lock(mu);
      while (now_s() < end_) {
        const size_t i = choose();
        if (i == in.size()) break;
        Cand& x = C[(size_t)in[i]];
        int sets[AHEAD], spread[AHEAD], n = 0;
        for (; x.given_s < total && n < AHEAD; ++x.given_s)
          if (!again_[(size_t)x.given_s]) sets[n++] = order_[(size_t)x.given_s];
        const size_t id = (size_t)order_[(size_t)x.given_w++];
        while (x.given_w < total && again_[(size_t)x.given_w]) ++x.given_w;
        lock.unlock();
        for (int k = 0; k < n; ++k) spread[k] = play_out(h, x, sets[k]);
        double win = 0;
        bool sure = false;
        const bool said = verdict(h, x, (int)id, QUICK, win, sure);
        lock.lock();
        for (int k = 0; k < n; ++k) x.spread[(size_t)sets[k]] = spread[k];
        if (said) {
          x.win[id] = (float)win;
          x.sure[id] = sure;
        }
        count(x);
        if (!said) break;
        judge(x, mean[i], sd[i]);
        if (++steps % 8) continue;
        learn(C, in);
        for (size_t k = 0; k < in.size(); ++k) judge(C[(size_t)in[k]], mean[k], sd[k]);
      }
    });
    learn(C, in);
    best_first(in.size());

    // 3. The best few again, deeper, set by set.
    size_t few = 0;
    while (few < in.size() && few < FINAL && C[(size_t)in[few]].nw == total && mean[0] - mean[few] < CLOSE) ++few;
    for (size_t k = few; few && k < in.size() && na && few < FINAL + MOST_ASKED; ++k)
      if (in[k] < na && C[(size_t)in[k]].nw == total) {
        std::rotate(in.begin() + (std::ptrdiff_t)few, in.begin() + (std::ptrdiff_t)k, in.begin() + (std::ptrdiff_t)k + 1);
        ++few;
      }
    if (few > 1 && now_s() < end_ - 0.02 * time_limit) {
      std::atomic<size_t> next{0};
      together([&](Helper& h) {
        for (size_t id = next.fetch_add(1); id < sets_.size(); id = next.fetch_add(1)) {
          double win[FINAL + MOST_ASKED];
          for (size_t i = 0; i < few; ++i) {
            const Cand& x = C[(size_t)in[i]];
            bool sure = false;
            win[i] = x.win[id];
            if (!x.sure[id] && (!verdict(h, x, (int)id, DEEP, win[i], sure) || now_s() >= end_)) return;  // cut short: not as deep as the others
          }
          for (size_t i = 0; i < few; ++i) C[(size_t)in[i]].win[id] = (float)win[i];  // for all of them, or for none
        }
      });
      for (size_t i = 0; i < few; ++i) {
        Cand& x = C[(size_t)in[i]];
        x.nw = 0;
        x.w_sum = 0;
        count(x);
      }
      best_first(few);
    }
    if (na) {  // one that was searched as deep as the best may belong further down
      for (size_t i = 0; i < in.size(); ++i) judge(C[(size_t)in[i]], mean[i], sd[i]);
      for (size_t i = in.size() - 1; i > 0; --i)
        for (size_t k = i; k < in.size() && in[k - 1] < na && mean[k] > mean[k - 1]; ++k) {
          std::swap(in[k], in[k - 1]);
          std::swap(mean[k], mean[k - 1]);
          std::swap(sd[k], sd[k - 1]);
        }
    }
    int found = 0;
    for (size_t i = 0; i < in.size(); ++i) {
      const Cand& x = C[(size_t)in[i]];
      if (!x.ns || (i && !x.nw && in[i] >= na)) continue;  // only static play has looked at it; the best is named all the same
      found += in[i] < na;
      LateResult::Row w;
      w.move = x.m;
      w.sets = x.nw;
      w.spread = x.points / x.ns - P.spread();
      w.win = std::max(0.0, std::min(1.0, mean[i] - POINT * x.points / x.ns));
      w.err = sd[i];
      R.rows.push_back(w);
    }
    if (found < na) R.rows.clear();
    for (const auto& h : helpers_) {
      R.playouts += h->playouts;
      R.endgames += h->endgames;
    }
    R.seconds = now_s() - t0;
    return R;
  }

  // Test hooks, about a play m in the position solved last.  Our chance of winning after it, with the endgames searched to the
  // end; and the reply that the opponent with that rack is taken to make.
  double chance_after(const Move& m) {
    Cand x;
    x.m = m;
    x.left = std::max(0, P_->bag_n - (int)m.ntiles);
    x.kept = P_->rack;
    x.kept.sub_all(m.used());
    x.after = P_->board;
    x.after.place(*lex_, m);
    double sum = 0;
    for (int id : order_) {
      double win = -1000;
      bool sure = false;
      verdict(*helpers_[0], x, id, Effort{40, 20000, 1000}, win, sure);
      sum += win;
    }
    return sum / (double)order_.size();
  }
  Move reply_to(const Move& m, const Rack& opp) {
    const Position& P = *P_;
    Board b = P.board;
    b.place(*lex_, m);
    Rack rest = pool_;
    rest.sub_all(m.used());
    rest.sub_all(opp);
    return reply(*helpers_[0], b, opp, rest, P.bag_n - (int)m.ntiles, P.opp_score, P.my_score + m.score, m.score ? 0 : P.zeros + 1);
  }

 private:
  struct Cand {
    Move m;
    Rack kept;     // our rack after it, before we draw
    int left = 0;  // tiles it leaves in the bag
    Board after;
    std::vector<int> spread;       // by set: the final spread of the static play-out (NONE: not known yet)
    std::vector<float> win;        // by set: our chance of winning by the endgame solver (below 0: not known yet)
    std::vector<char> sure;        // by set: whether that is proven
    int given_s = 0, given_w = 0;  // up to these places in `order_` the sets are given out, to be played out and to be solved
    int ns = 0, nw = 0;            // and up to these all is known: the sums are over so many sets
    double s_sum = 0, points = 0;  // chances of winning by the static play-outs, and final spreads
    double w_sum = 0;              // chances by the solver, less PART of those by the play-outs
  };
  struct Helper {  // what a thread works with
    MoveGen gen;
    EndgameSolver* eg = nullptr;
    bool begun = false;  // whether that has worked on this position
    Position seen;       // as the player who chooses a reply sees it: only rack, scores and scoreless turns are filled in
    std::vector<Move> replies;
    long playouts = 0, endgames = 0;
    Helper(const Lexicon* lex, const LeaveTable* lt) : gen(lex, lt) {}
  };
  static constexpr int NONE = 1 << 20;

  const Lexicon* lex_;
  const LeaveTable* lt_;
  const Simulator* sim_;
  PreEndgameSolver* one_;  // lends its endgame solvers: the two are never at work at the same time
  std::vector<std::unique_ptr<Helper>> helpers_;
  const Position* P_ = nullptr;
  Rack pool_;  // all tiles that are not on the board
  double end_ = 0;
  std::vector<Set> sets_;
  std::vector<int> order_;   // numbers in `sets_`
  std::vector<char> again_;  // by place in `order_`: that set was there before
  double bias_[3] = {};      // by tiles left in the bag (2: or more): by so much the solver's share of wins is below that of static play

  static double chance(double margin, double sd) { return 0.5 * std::erfc(-margin / (sd * std::sqrt(2.0))); }
  static double soft(int spread) { return chance(spread, SOFT); }
  static double won(int margin) { return margin > 0 ? 1.0 : margin == 0 ? 0.5 : 0.0; }
  static double open(double share) { return 4 * share * (1 - share); }

  void together(const std::function<void(Helper&)>& work) {
    side_by_side((int)helpers_.size(), [&](int i) { work(*helpers_[(size_t)i]); });
  }

  int play_out(Helper& h, const Cand& x, int id) const {
    ++h.playouts;
    const Set& S = sets_[(size_t)id];
    return sim_->static_end(*P_, x.after, x.m, S.opp, S.bag.data(), (int)S.bag.size(), h.gen);
  }

  // The chance that the side to move, `lead` points ahead, wins the endgame.  False: the time is up.
  bool endgame(Helper& h, const Board& b, const Rack& me, const Rack& other, int zeros, int lead, const Effort& effort, double& win, bool& sure) const {
    const double left = end_ - now_s();
    if (left < 0.0003) return false;
    EndgameParams ep;
    ep.time_limit = left;
    ep.tt_bits = 18;
    ep.pool = &pool_;
    ep.fresh = !h.begun;
    h.begun = true;
    ep.max_depth = effort.depth;
    ep.work = effort.nodes;
    ep.lead = lead;
    for (size_t d = 0; d < ep.decided.size(); ++d)  // the estimates before any search are trusted less
      ep.decided[d] = (int)std::ceil(effort.decided * PreEndgameSolver::blur((int)d) * (d ? 1.0 : 1.5));
    const EndgameResult E = h.eg->solve(b, me, other, zeros, ep);
    ++h.endgames;
    if (!E.solved && E.depth < 0) return false;
    win = E.solved ? won(lead + E.value) : chance(lead + E.value, PreEndgameSolver::blur(E.depth));
    sure = sure && E.solved;
    return true;
  }

  // What a player does while there are tiles in the bag: `hand` is that player's rack, `bag` tiles are left, and `rest` is the
  // other's rack and the bag, which the player cannot tell apart.
  Move reply(Helper& h, const Board& b, const Rack& hand, const Rack& rest, int bag, int mine, int theirs, int zeros) const {
    std::vector<Move>& all = h.replies;
    h.eg->best_plays(b, hand, pool_, h.gen, bag, REPLIES, all);
    size_t n = all.size();
    while (n > 1 && all[n - 1].equity < all[0].equity - REPLY_GAP) --n;
    if (n == 1) return all[0];
    h.seen.rack = hand;
    h.seen.my_score = mine;
    h.seen.opp_score = theirs;
    h.seen.zeros = zeros;
    std::vector<u8> tiles;
    for (int L = 0; L < NLET; ++L)
      for (int j = 0; j < rest.c[L]; ++j) tiles.push_back((u8)L);
    Rng rng(mix64(b.look[0][0] ^ b.look[0][7] ^ (u64)hand.face()));  // the same for the same question
    for (size_t i = tiles.size() - 1; i > 0; --i) std::swap(tiles[i], tiles[rng.below((u32)i + 1)]);
    const int m = (int)tiles.size(), draws = std::min<int>(REPLY_DRAWS, m);
    struct Try {
      size_t i;
      Board after;
      double v = 0;
    };
    std::vector<Try> tries(n);
    for (size_t i = 0; i < n; ++i) {
      tries[i].i = i;
      tries[i].after = b;
      if (all[i].type == MT_PLACE) tries[i].after.place(*lex_, all[i]);
    }
    int done = 0;
    for (int upto = 2; done < draws && tries.size() > 1; upto *= 2) {  // two draws for all of them, two more for the better half, ...
      upto = tries.size() <= 3 ? draws : std::min(upto, draws);
      for (int j = done; j < upto; ++j) {  // in turn, each tile is the next to be drawn
        u8 drawn[RACK_SIZE];
        Rack other = rest;
        for (int k = 0; k < bag; ++k) {
          drawn[k] = tiles[(size_t)((j + k) % m)];
          other.sub(drawn[k]);
        }
        for (Try& x : tries) {
          const int s = sim_->static_end(h.seen, x.after, all[x.i], other, drawn, bag, h.gen);
          x.v += soft(s) + POINT * s;
        }
      }
      done = upto;
      std::stable_sort(tries.begin(), tries.end(), [](const Try& x, const Try& y) { return x.v > y.v; });
      tries.resize((tries.size() + 1) / 2);
    }
    return all[tries[0].i];
  }

  // Our chance of winning after C with that set of tiles, by the endgame solver, on average over which tile is drawn first.
  // False: the time is up.
  bool verdict(Helper& h, const Cand& C, int id, const Effort& effort, double& win, bool& sure) const {
    const Position& P = *P_;
    const Set& S = sets_[(size_t)id];
    const int b = (int)S.bag.size(), score = C.m.type == MT_PLACE ? C.m.score : 0;
    const int zeros = score ? 0 : P.zeros + 1;
    sure = true;
    if (zeros >= 6) {  // that ends the game
      win = won(P.spread() - P.rack.face() + S.opp.face());
      return true;
    }
    if (C.left == 0) {
      Rack us = C.kept;
      for (u8 L : S.bag) us.add(L);
      double w = 0;
      if (!endgame(h, C.after, S.opp, us, zeros, -(P.spread() + score), effort, w, sure)) return false;
      win = 1 - w;
      return true;
    }
    Rack unknown = C.kept;  // to the opponent
    for (u8 L : S.bag) unknown.add(L);
    const Move first = reply(h, C.after, S.opp, unknown, C.left, P.opp_score, P.my_score + score, zeros);
    Board then = C.after;
    if (first.type == MT_PLACE) then.place(*lex_, first);
    double sum = 0;
    for (int turn = 0; turn < b; ++turn) {
      Rack r[2] = {C.kept, S.opp};  // ours, the opponent's
      int at = 0;                   // tiles drawn from the bag
      const auto fill = [&](int side, int n) {
        for (; n > 0 && at < b; --n) r[side].add(S.bag[(size_t)((turn + at++) % b)]);
      };
      fill(0, b - C.left);
      int lead = P.spread() + score, z = zeros, side = 1;
      Move m = first;
      Board now = then;  // with m on it
      double w = -1;
      while (true) {
        const int points = m.type == MT_PLACE ? m.score : 0;
        if (m.type == MT_PLACE) {
          r[side].sub_all(m.used());
          fill(side, m.ntiles);
        }
        lead += side ? -points : points;
        z = points ? 0 : z + 1;
        if (r[side].n == 0 && at >= b) {
          w = won(lead + (side ? -2 : 2) * r[1 - side].face());
          break;
        }
        if (z >= 6) {
          w = won(lead - r[0].face() + r[1].face());
          break;
        }
        side = 1 - side;
        if (at >= b) break;
        Rack hidden = r[1 - side];
        for (int j = at; j < b; ++j) hidden.add(S.bag[(size_t)((turn + j) % b)]);
        m = reply(h, now, r[side], hidden, b - at, side ? -lead : lead, 0, z);  // of the scores only the difference matters
        if (m.type == MT_PLACE) now.place(*lex_, m);
      }
      if (w < 0) {
        double x = 0;
        if (!endgame(h, now, r[side], r[1 - side], z, side ? -lead : lead, effort, x, sure)) return false;
        w = side ? 1 - x : x;
      }
      sum += w / b;
    }
    win = sum;
    return true;
  }

  // Takes in what has become known of the sets.
  void count(Cand& x) const {
    const int total = (int)order_.size();
    for (; x.ns < total && x.spread[(size_t)order_[(size_t)x.ns]] != NONE; ++x.ns) {
      const int s = x.spread[(size_t)order_[(size_t)x.ns]];
      x.s_sum += soft(s);
      x.points += s;
    }
    for (; x.nw < x.ns && x.win[(size_t)order_[(size_t)x.nw]] >= 0; ++x.nw) {
      const size_t id = (size_t)order_[(size_t)x.nw];
      x.w_sum += x.win[id] - PART * soft(x.spread[id]);
    }
  }
  // `bias_` from the moves `in` that were solved, beginning with what was usual in other positions.
  void learn(const std::vector<Cand>& C, const std::vector<int>& in) {
    const double usual[3] = {0.18, P_->bag_n == 2 ? 0.15 : 0.06, 0.08}, total = (double)order_.size();
    double a[3], b[3];
    for (int k = 0; k < 3; ++k) {
      a[k] = 1 / (0.06 * 0.06);  // its standard deviation from position to position
      b[k] = usual[k] * a[k];
    }
    for (int c : in) {
      const Cand& x = C[(size_t)c];
      if (!x.nw) continue;
      const double q = open(x.s_sum / x.ns), dev = OFF * q + 0.01;
      const double w = 1 / (dev * dev + (NOISE * q + 0.005) * (1.0 / x.nw - 1 / total) + 0.001);
      a[std::min(x.left, 2)] += w * q * q;
      b[std::min(x.left, 2)] -= w * q * (x.w_sum / x.nw - (1 - PART) * x.s_sum / x.ns);
    }
    for (int k = 0; k < 3; ++k) bias_[k] = b[k] / a[k];
  }
  // The value of a move by all that is known of it, its chance of winning and a little for the points, and how sure that is
  // (one standard deviation).
  void judge(const Cand& x, double& mean, double& sd) const {
    mean = 0;
    sd = 1;
    if (!x.ns) return;
    const double total = (double)order_.size(), s = x.s_sum / x.ns, q = open(s), dev = OFF * q + 0.01;
    double var = dev * dev + 2 * NOISE * q * (1.0 / x.ns - 1 / total);
    mean = s - bias_[std::min(x.left, 2)] * q;
    if (x.nw) {
      const double said = PART * s + x.w_sum / x.nw;  // those not solved yet differ from the solved ones as static play says
      const double v = (NOISE * q + 0.005) * (1.0 / x.nw - 1 / total) + 1e-7;
      mean = (mean / var + said / v) / (1 / var + 1 / v);
      var = 1 / (1 / var + 1 / v);
    }
    mean += POINT * x.points / x.ns;
    sd = std::sqrt(var);
  }
};

}  // namespace tf
namespace tf {

// =====================================================================================
// §14  Inference: what did the opponent keep?
// =====================================================================================
//
//  After the opponent plays tiles T they kept a leave L of 7-|T| tiles.  For each
//  possible L (enumerated exactly when there are few, otherwise sampled from the
//  unseen pool) we ask: with rack T+L, how close to the best static play was the play
//  they actually made?  Leaves under which their play looks like a mistake become
//  unlikely.  weight(L) = prior(L) * (floor + (1-floor) * exp(-regret / tau)).
//  The simulator then deals the opponent L plus random tiles.

struct InferenceParams {
  double time_limit = 1.0;
  int max_samples = 3000;
  double tau = 4.0;     // points of regret that divide the likelihood by e
  double floor = 0.10;  // keep some weight on every leave (the opponent is not us)
  int max_evals = 0;    // test hook: stop after this many leaves, as the clock would (0: no limit)
};

class Inference {
 public:
  Inference(const Lexicon* lex, const LeaveTable* lt) : lex_(lex), lt_(lt) {}

  // Returns an empty model when inference does not apply.
  OppModel infer(const Position& P, const InferenceParams& ip, std::string* note = nullptr) const {
    OppModel M;
    if (!P.has_opp_last || P.opp_last.type != MT_PLACE || P.bag_n <= 0) return M;
    const Move& om = P.opp_last;
    const Rack played = om.used();
    const int leave_n = RACK_SIZE - played.n;
    if (leave_n <= 0) return M;
    // Tiles unseen to us before their play (includes the tiles they played).
    Rack avail = unseen_from(P.board_before_opp, P.rack);
    if (!avail.contains(played)) return M;
    avail.sub_all(played);
    if (avail.n < leave_n) return M;
    MoveGen gen(lex_, lt_);
    EvalCtx ctx;
    ctx.bag = P.bag_n + played.n;  // bag size before they drew
    ctx.allow_exchange = ctx.bag >= RACK_SIZE;
    const double t0 = now_s();
    auto likelihood = [&](const Rack& leave) {
      Rack full = played;
      full.add_all(leave);
      const Move best = gen.generate_best(P.board_before_opp, full, ctx);
      const float theirs = gen.equity_of(om, full, ctx);
      const double regret = std::max(0.0, (double)best.equity - (double)theirs);
      return ip.floor + (1.0 - ip.floor) * std::exp(-regret / ip.tau);
    };
    // Count distinct leaves; enumerate exactly if few enough.
    std::vector<Rack> exact;
    bool too_many = false;
    {
      Rack cur;
      std::function<void(int, int)> rec = [&](int L, int left) {
        if (too_many) return;
        if (left == 0) {
          exact.push_back(cur);
          if ((int)exact.size() > ip.max_samples) too_many = true;
          return;
        }
        if (L >= NLET) return;
        for (int k = std::min<int>(left, avail.c[L]); k >= 0; --k) {
          cur.c[L] = (int8_t)k;
          cur.n += k;
          rec(L + 1, left - k);
          cur.n -= k;
          cur.c[L] = 0;
          if (too_many) return;
        }
      };
      rec(0, leave_n);
    }
    double total = 0;
    bool cut = false;  // the clock stopped the exact enumeration before its end
    if (!too_many) {
      // The leaves are weighed in a random order, so a clock that stops the loop early
      // leaves a uniform sample of them (each still weighted by its prior), not the first
      // ones in letter order, which hold mostly blanks and A's.  They are kept in letter
      // order, so a complete pass gives the same model as before.
      std::vector<int> order(exact.size());
      for (size_t i = 0; i < order.size(); ++i) order[i] = (int)i;
      Rng shuffle(mix64(om.hash() ^ (u64)exact.size()));
      for (int i = (int)order.size() - 1; i > 0; --i) std::swap(order[i], order[shuffle.below((u32)i + 1)]);
      std::vector<double> weight(exact.size(), -1.0);  // -1: not weighed
      int weighed = 0;
      for (int i : order) {
        if (now_s() - t0 > ip.time_limit || (ip.max_evals > 0 && weighed >= ip.max_evals)) {
          cut = true;
          break;
        }
        const Rack& leave = exact[i];
        double prior = 1;
        for (int L = 0; L < NLET; ++L)
          for (int k = 0; k < leave.c[L]; ++k) prior *= (double)(avail.c[L] - k) / (double)(k + 1);
        weight[i] = prior * likelihood(leave);
        ++weighed;
      }
      for (size_t i = 0; i < exact.size(); ++i)
        if (weight[i] >= 0) {
          M.leaves.push_back(exact[i]);
          total += weight[i];
          M.cum.push_back(total);
        }
    } else {
      Rng rng(time_seed());
      for (int s = 0; s < ip.max_samples; ++s) {
        if (now_s() - t0 > ip.time_limit || (ip.max_evals > 0 && s >= ip.max_evals)) break;
        Rack pool = avail, leave;
        for (int k = 0; k < leave_n; ++k) leave.add(draw_tile(pool, rng));
        const double w = likelihood(leave);
        M.leaves.push_back(leave);
        total += w;
        M.cum.push_back(total);
      }
    }
    // Need a reasonable coverage before trusting it.
    if (M.leaves.size() < 30 && (too_many || cut)) M = OppModel();
    if (note && !M.empty()) {
      // Report the most likely kept tiles.
      std::map<int, double> tile_w;
      double prev = 0;
      for (size_t i = 0; i < M.leaves.size(); ++i) {
        const double w = M.cum[i] - prev;
        prev = M.cum[i];
        for (int L = 0; L < NLET; ++L)
          if (M.leaves[i].c[L]) tile_w[L] += w;
      }
      std::vector<std::pair<double, int>> v;
      for (auto& kv : tile_w) v.push_back({kv.second / total, kv.first});
      std::sort(v.rbegin(), v.rend());
      std::ostringstream o;
      o << "inferred opponent leave (" << M.leaves.size()
        << (too_many ? " sampled" : cut ? " of " + std::to_string(exact.size()) + ", out of time" : " exact") << "): P(holds)";
      for (size_t i = 0; i < std::min<size_t>(6, v.size()); ++i)
        o << ' ' << rack_char(v[i].second) << '=' << std::fixed << std::setprecision(0) << 100 * v[i].first << '%';
      *note = o.str();
    }
    return M;
  }

 private:
  const Lexicon* lex_;
  const LeaveTable* lt_;
};

// =====================================================================================
// §15  The engine: picks the right tool for the position
// =====================================================================================

// What a net thinks of the position where a play-out stopped, for the player to move there.  A net that judges
// positions after a move is asked as the other player, who has just moved and has not seen its new tiles.
inline float net_opinion(const NeuralNet& net, const Simulator::Leaf& l, const LeaveTable& lt, const WinModel& wm,
                         NeuralNet::Workspace& ws) {
  if (!net.after) return net.eval(l.board, l.rack, l.unseen, l.score[0], l.score[1], l.bag, l.opp_n, l.zeros, ws).score();
  const Rack unseen = unseen_from(l.board, l.kept);
  return 1.f - net.eval_after(l.board, l.kept, unseen, l.score[1], l.score[0], unseen.n - l.rack.n, l.rack.n, l.zeros, lt, wm, ws)
                   .score();
}

struct EngineConfig {
  std::string name = "champion";
  bool simulate = true;       // false = static evaluation only
  SimParams sim;
  bool endgame = true;        // exact endgame solver when the bag is empty
  double endgame_time = 8.0;
  long endgame_nodes = 0;     // > 0: a budget in nodes instead (EndgameParams::max_nodes); hints only
  bool preendgame = true;     // exhaustive 1-tile-in-bag solver
  double peg_time = 8.0;
  int peg_candidates = 40;
  bool inference = true;
  InferenceParams inf;
  int threads = 1;
  std::string leaves_file;  // optional per-player data (matches between trained sets)
  std::string win_file;
  std::string include;      // analysis only: this move is simulated too, even if the cut drops it
  bool margins = false;     // analysis only: the rows carry margins of error
  std::vector<Move> cands;  // these candidates only, when the caller names them (SIU)
  std::vector<Move> asked;  // analysis only, with 2 to 7 tiles in the bag: moves (scores and equity known) that are among the rows, as sure as the best
  Rack opp_has;             // tiles the opponent is known to hold: dealt instead of inferred ones (SIU)
  int endgame_bits = 20;    // EndgameParams::tt_bits
  int endgame_depth = 40;   // EndgameParams::max_depth
  // Searches for a move to play that may take up to this many seconds of one thread's time are shared out by halves
  // (SimParams::halve; experiments/README.md, section 15).  `halve=0` and `halve=1` decide it for searches of any length.
  double halve_up_to = 1.0;
  // So are the champion's of this many seconds and more, which also look four plies ahead and play out to the end of the game
  // from 13 tiles in the bag (section 18).  0: never; `halve`, `plies`, `playout` and `deep` turn it off.
  double deep_from = 0;
  // With 2 to so many tiles in the bag LateSolver chooses, if the search has the time for it, with 4 more than with 2 or 3
  // (Engine::solves_late).
  int pre = 0;
  // The champion's searches of this many seconds and more, up to `deep_from`, play out to the end from 20 tiles in the bag
  // (section 25).  0: never; the same options turn it off.
  double out_from = 0;
  bool asks_net() const { return sim.nn_weight > 0 || sim.nn_prior > 0; }

  // "static", "sim", "champion", optionally followed by ":key=value,key=value".
  static bool parse(const std::string& spec, EngineConfig& c, std::string& err) {
    c = EngineConfig();
    std::string base = spec, opts;
    const size_t colon = spec.find(':');
    if (colon != std::string::npos) {
      base = spec.substr(0, colon);
      opts = spec.substr(colon + 1);
    }
    c.name = spec;
    if (base == "static") {
      c.simulate = false;
      c.endgame = false;
      c.preendgame = false;
      c.inference = false;
    } else if (base == "static+") {
      c.simulate = false;
      c.endgame_time = 1.0;
      c.peg_time = 1.0;
      c.inference = false;
    } else if (base == "sim") {
      c.sim.time_limit = 2.0;
      c.sim.max_iterations = 600;
      c.sim.max_candidates = 15;
      c.endgame_time = 2.0;
      c.peg_time = 2.0;
      c.inf.time_limit = 0.3;
    } else if (base == "champion") {
      c.sim.time_limit = 12.0;
      c.sim.max_iterations = 1000000;
      c.sim.max_candidates = 30;
      c.endgame_time = 12.0;
      c.peg_time = 12.0;
      c.deep_from = 3.0;
      c.sim.wide = 5000;
      c.pre = LateSolver::MOST;
      c.out_from = 1.0;
    } else {
      err = "unknown player '" + base + "' (use static, static+, sim or champion)";
      return false;
    }
    // Option values come from users and GUIs: the experimental options are kept in sensible
    // ranges (a NaN becomes the lower bound) so no setting can make a move unbounded.
    auto clampd = [](double x, double lo, double hi) { return x >= lo ? (x <= hi ? x : hi) : lo; };
    int wide = -1, pre = -1;
    bool counted = false;  // the search ends after so many iterations
    for (const auto& kv : parse_kv(opts)) {
      const std::string& k = kv.first;
      const double v = to_num(kv.second);
      if (k.empty()) continue;
      if (k == "halve" || k == "plies" || k == "playout" || k == "deep") c.deep_from = c.out_from = 0;
      if (k == "cands" || k == "latecands" || k == "egk" || k == "keep" || (k == "win" && v == 0)) c.sim.wide = c.pre = 0;  // they are about the other search
      if (k == "playout") c.pre = 0;
      if (k == "time") {
        c.sim.time_limit = v;
        c.endgame_time = v;
        c.peg_time = v;
      } else if (k == "iters") {
        c.sim.max_iterations = (int)clampd(v, 1, 1e9);
        counted = true;
      }
      else if (k == "plies") c.sim.plies = (int)clampd(v, 0, 200);
      else if (k == "playout") c.sim.playout_bag = (int)clampd(v, 0, 100);
      else if (k == "cands") c.sim.max_candidates = (int)clampd(v, 1, 1000);
      else if (k == "latecands") c.sim.late_candidates = (int)clampd(v, 0, 1000);
      else if (k == "wide") wide = (int)clampd(v, 0, 100000);
      else if (k == "pre") pre = (int)clampd(v, 0, LateSolver::MOST);
      else if (k == "deep") c.sim.deep_k = (int)clampd(v, 0, 30);
      else if (k == "deepplies") c.sim.deep_plies = (int)clampd(v, 1, 40);
      else if (k == "deepfrac") c.sim.deep_frac = clampd(v, 0.05, 0.95);
      else if (k == "nnblend") c.sim.nn_weight = clampd(v, 0, 1);
      else if (k == "nnfrac") c.sim.nn_frac = clampd(v, 0.05, 0.95);
      else if (k == "nnk") c.sim.nn_k = (int)clampd(v, 2, 30);
      else if (k == "nnmargin") c.sim.nn_margin = clampd(v, 0, 1);
      else if (k == "nntau") c.sim.nn_tau = clampd(v, 0, 1);
      else if (k == "nndeals") c.sim.nn_deals = (int)clampd(v, 1, 1000000);
      else if (k == "nnprior") c.sim.nn_prior = clampd(v, 0, 5);
      else if (k == "nnptau") c.sim.nn_prior_tau = clampd(v, 0.001, 100);
      else if (k == "halve") {
        c.sim.halve = v != 0;
        c.halve_up_to = 0;
      }
      else if (k == "threads") c.threads = (int)clampd(v, 1, MAX_THREADS);
      else if (k == "seed") c.sim.seed = std::strtoull(kv.second.c_str(), nullptr, 10);  // the same draws every time (0: other ones)
      else if (k == "z") c.sim.prune_z = v;
      else if (k == "tau") c.sim.shrink_tau = clampd(v, 0, 1e9);
      else if (k == "keep") c.sim.keep = clampd(v, 0, 1);
      else if (k == "keepbag") c.sim.keep_bag = (int)clampd(v, 0, 100);
      else if (k == "egk") c.sim.eg_k = (int)clampd(v, 0, 64);
      else if (k == "win") c.sim.win_objective = v != 0;
      else if (k == "eg") c.endgame = v != 0;
      else if (k == "egtime") c.endgame_time = v;
      else if (k == "peg") c.preendgame = v != 0;
      else if (k == "pegtime") c.peg_time = v;
      else if (k == "inf") c.inference = v != 0;
      else if (k == "sim") c.simulate = v != 0;
      else if (k == "leaves") c.leaves_file = kv.second;
      else if (k == "winmodel") c.win_file = kv.second;
      else {
        err = "unknown option '" + k + "'";
        return false;
      }
    }
    if (wide >= 0) c.sim.wide = wide;
    if (wide == 0) c.pre = 0;  // then the choice is not to be among all legal moves
    if (pre >= 0) c.pre = pre;
    if (counted) c.pre = 0;  // the solver goes by the clock
    return true;
  }
};

// One analysed candidate.  Fields that a method does not produce are NaN / -1.
struct DecisionRow {
  Move move;
  double static_eq = NAN;  // static equity
  double value = NAN;      // simulated spread gain / exact endgame value / expected pre-endgame spread
  double win = NAN;        // win probability (0..1)
  int iterations = -1;     // simulation iterations spent on this move (0: not searched, value and win are NaN)
  bool pruned = false;
  // With EngineConfig::margins, 95% margins of error of `value`, of `win`, and of win minus the first row's win.
  double value_err = NAN, win_err = NAN, gap_err = NAN;
};
// A simulation's candidates as rows, best first.
inline std::vector<DecisionRow> sim_rows(const SimResult& R, bool margins) {  // (margins of 0: nothing was left to the luck of the draw)
  std::vector<DecisionRow> rows;
  for (const auto& c : R.cands) {
    DecisionRow row;
    row.move = c.move;
    row.static_eq = c.static_eq;
    row.iterations = c.n;
    row.pruned = !c.active;
    if (c.n > 0) {
      row.value = c.mean_eq();
      row.win = c.chance_shown();
    }
    if (margins && c.n > 1) {
      row.value_err = 1.96 * c.se_eq();
      row.win_err = 1.96 * c.se_win();
      if (&c != &R.cands[0]) row.gap_err = 1.96 * SimCandidate::se_between(R.cands[0], c);
      if (R.every_deal && c.n == R.iterations) row.value_err = row.win_err = row.gap_err = 0;
      if (&c == &R.cands[0]) row.gap_err = NAN;
    }
    rows.push_back(row);
  }
  return rows;
}

struct Decision {
  Move move;
  std::string method;
  std::vector<std::string> report;  // human-readable analysis lines
  std::vector<DecisionRow> rows;    // structured analysis, best first
  double seconds = 0;
  bool exact = false;               // proven result (solved endgame / exhaustive pre-endgame)
  bool every_deal = false;          // a simulation that ended because it had tried all the deals there are
  std::string info;                 // telemetry, one JSON object (protocol mode prints it as "info ...")
  std::vector<std::string> line;    // endgame: the best line from here, as far as it is known
  int depth = -1;                   // endgame: EndgameResult::depth
  long nodes = 0;                   // positions an endgame or a simulation looked at
};

// Numbers for telemetry JSON (NaN and infinities become null).
inline std::string jnum(double v, int prec = 4) {
  if (!std::isfinite(v)) return "null";
  std::ostringstream o;
  o << std::setprecision(prec) << v;
  return o.str();
}

// Above a pre-endgame's table, for a reader.
inline std::string peg_heading(const Position& P) {
  return fmt("each play tried with each of the %d tiles the bag may hold (win: with how many it wins; spread: points gained, on average):",
             P.unseen.n);
}

// Analysis of a given move in a solved or searched endgame: its value among the root moves.
inline std::string endgame_include(const Position& P, const EndgameResult& er, const std::string& include) {
  Move keep;
  std::string err;
  if (include.empty() || !parse_move(P.board, include, keep, err)) return "";
  for (size_t i = 0; i < er.root.size(); ++i)
    if (er.root[i].first.same_as(keep))
      return ",\"inc\":{\"m\":\"" + move_str(P.board, keep) + "\",\"value\":" + std::to_string(er.root[i].second) + "}";
  return ",\"inc\":{\"m\":\"" + move_str(P.board, keep) + "\",\"value\":null}";
}

class Engine {
 public:
  Engine(const Lexicon* lex, const LeaveTable* lt, const WinModel* wm)
      : lex_(lex), lt_(lt), wm_(wm), sim_(lex, lt, wm), eg_(lex, 20), peg_(lex, lt), late_(lex, lt, &sim_, &peg_), inf_(lex, lt) {}

  // Told about once a second how a simulation stands, its candidates ranked best first (null: nobody is).
  std::function<void(const SimResult&)> watch;

  // The net `nnblend` and `nnprior` ask (kept by the caller; null: none).
  void set_net(const NeuralNet* net) { net_ = net; }

  // What the net expects of each candidate, in the units of the simulation's objective: the static evaluation right
  // after the move, and nn_prior times what the net adds to it.  Candidates come best first by static equity, and
  // those the net does not get to in half of the move's time are taken off the list (never with `all`).
  std::vector<double> expected(const Position& P, std::vector<Move>& cands, const SimParams& sp, bool all) const {
    const double t0 = now_s();
    std::vector<double> out(cands.size(), 0.0);
    std::atomic<int> next{0};
    auto worker = [&]() {
      NeuralNet::Workspace ws;
      while (all || next.load() < 2 || now_s() - t0 < 0.5 * sp.time_limit) {
        const int i = next.fetch_add(1);
        if (i >= (int)cands.size()) break;
        const Position A = P.after(*lex_, cands[(size_t)i]);
        const StaticBase from(*lt_, *wm_, A.spread(), A.rack, A.unseen, A.bag_n, A.opp_n);
        const NetEval e = net_->eval_after(A.board, A.rack, A.unseen, A.my_score, A.opp_score, A.bag_n, A.opp_n, A.zeros, *lt_, *wm_, ws);
        const double win = 1 / (1 + std::exp(-(double)from.logit));
        const double points = from.spread + sp.nn_prior * (e.spread - from.spread);
        out[(size_t)i] = sp.win_objective ? win + sp.nn_prior * (e.score() - win) + sp.equity_tiebreak * points : points;
      }
    };
    side_by_side(sp.threads, [&](int) { worker(); });
    const size_t seen = std::min(cands.size(), (size_t)next.load());
    cands.resize(seen);
    out.resize(seen);
    return out;
  }

  // Whether `choose` asks LateSolver first: with 2 to EngineConfig::pre tiles in the bag, if nothing but the best move is wanted and
  // there is the time for it, by the clock and whatever the number of threads; with 4 tiles, more of one thread's time as well.
  // If the caller asks about a move, that takes less.
  static bool solves_late(const Position& P, const EngineConfig& cfg) {
    const double thread_time = cfg.sim.time_limit * std::max(cfg.sim.threads, cfg.threads);
    const bool named = !cfg.asked.empty() || !cfg.include.empty();
    return P.bag_n >= 2 && P.bag_n <= cfg.pre && cfg.simulate && cfg.sim.win_objective && cfg.cands.empty() &&
           cfg.opp_has.n == 0 && (named || cfg.sim.time_limit >= LateSolver::SHORTEST) &&
           (P.bag_n < 4 || thread_time >= (named ? LateSolver::FOUR_NAMED : LateSolver::FOUR));
  }

  // Whether a simulation tries all legal moves, or those that the caller names, to the end of the game (Simulator::widen).
  static bool tries_all(const Position& P, const EngineConfig& cfg) {
    return P.bag_n >= 2 && P.bag_n <= std::min(cfg.sim.playout_bag, RACK_SIZE) && cfg.simulate && cfg.sim.wide > 0 && cfg.sim.win_objective;
  }

  Decision choose(const Position& P, const EngineConfig& cfg, bool verbose = false) {
    const double t_start = now_s();
    Decision D;
    MoveGen gen(lex_, lt_);
    const EvalCtx ctx = Simulator::ctx_for(P);
    // 1. Endgame: perfect information.
    if (P.bag_n == 0 && cfg.endgame && P.rack.n > 0) {
      EndgameParams ep;
      ep.time_limit = cfg.endgame_time;
      ep.threads = std::max(1, cfg.threads);
      ep.verbose = verbose;
      ep.tt_bits = cfg.endgame_bits;
      ep.max_depth = cfg.endgame_depth;
      if (cfg.endgame_nodes > 0) {
        ep.max_nodes = cfg.endgame_nodes;
        ep.tt_bits = FIXED_TT_BITS;
      }
      const EndgameResult er = eg_.solve(P.board, P.rack, P.unseen, P.zeros, ep);
      D.move = er.best;
      D.method = er.solved ? "endgame (solved)" : "endgame (depth " + std::to_string(er.depth) + ")";
      D.exact = er.solved;
      D.seconds = er.seconds;
      D.depth = er.depth;
      D.nodes = er.nodes;
      for (const auto& rm : er.root) {
        DecisionRow row;
        row.move = rm.first;
        row.value = rm.second;
        const int final_spread = P.spread() + rm.second;
        row.win = final_spread > 0 ? 1.0 : (final_spread == 0 ? 0.5 : 0.0);
        D.rows.push_back(row);
      }
      D.info = "{\"phase\":\"endgame\",\"bag\":0,\"unseen\":" + std::to_string(P.unseen.n) +
               ",\"spread\":" + std::to_string(P.spread()) + ",\"solved\":" + (er.solved ? "true" : "false") +
               ",\"depth\":" + std::to_string(er.depth) + ",\"nodes\":" + std::to_string(er.nodes) +
               ",\"value\":" + std::to_string(er.value) + ",\"roots\":" + std::to_string(er.root.size()) +
               endgame_include(P, er, cfg.include) +
               ",\"t\":{\"search\":" + jnum(er.seconds) + ",\"total\":" + jnum(now_s() - t_start) + "}}";
      std::ostringstream o;
      o << "endgame: " << move_str(P.board, er.best) << "  value " << std::showpos << er.value << std::noshowpos
        << (er.solved ? " (exact)" : " (best found)") << ", depth " << er.depth << ", " << er.nodes << " nodes, "
        << std::fixed << std::setprecision(2) << er.seconds << "s";
      D.report.push_back(o.str());
      if (!er.pv.empty()) {
        D.line = line_str(*lex_, P.board, er.pv);
        std::string line = "  principal variation:";
        for (const auto& m : D.line) line += "  " + m;
        D.report.push_back(line);
      }
      return D;
    }
    Move keep;
    std::string keep_err;
    const bool has_keep = !cfg.include.empty() && parse_move(P.board, cfg.include, keep, keep_err);
    std::vector<Move> asked = cfg.asked;
    if (has_keep && P.bag_n >= 2 && P.bag_n <= RACK_SIZE)
      for (const Move& m : sim_.candidates(P, 1 << 30))
        if (m.same_as(keep)) asked.push_back(m);
    if (has_keep && keep.type == MT_PASS && std::none_of(asked.begin(), asked.end(), [&](const Move& m) { return m.same_as(keep); })) {
      asked.push_back(keep);
      asked.back().equity = gen.equity_of(keep, P.rack, ctx);
    }
    // 2. Pre-endgame with one tile in the bag.
    if (P.bag_n == 1 && cfg.preendgame) {
      const PegResult pr = peg_.solve(P, cfg.peg_candidates, cfg.peg_time, cfg.threads, verbose, has_keep ? &keep : nullptr);
      if (pr.rows.empty()) {  // not even one candidate solved in time: static play
        D.move = gen.generate_best(P.board, P.rack, ctx);
        D.method = "static (pre-endgame out of time)";
        D.info = "{\"phase\":\"peg\",\"bag\":1,\"rows\":0,\"t\":{\"total\":" + jnum(now_s() - t_start) + "}}";
        DecisionRow row;
        row.move = D.move;
        row.static_eq = D.move.equity;
        D.rows.push_back(row);
        return D;
      }
      if (!pr.rows.empty()) {
        D.move = pr.rows[0].move;
        D.method = "pre-endgame";
        D.seconds = pr.seconds;
        D.exact = pr.rows[0].exact;
        {
          int exact_rows = 0;
          for (const auto& r : pr.rows) exact_rows += r.exact;
          std::string top;
          for (size_t i = 0; i < std::min<size_t>(4, pr.rows.size()); ++i)
            top += std::string(i ? "," : "") + "{\"m\":\"" + move_str(P.board, pr.rows[i].move) + "\",\"w\":" +
                   jnum(pr.rows[i].win) + ",\"e\":" + jnum(pr.rows[i].spread) + "}";
          D.info = "{\"phase\":\"peg\",\"bag\":1,\"unseen\":" + std::to_string(P.unseen.n) + ",\"spread\":" +
                   std::to_string(P.spread()) + ",\"rows\":" + std::to_string(pr.rows.size()) + ",\"exact_rows\":" +
                   std::to_string(exact_rows) + ",\"best\":{\"w\":" + jnum(pr.rows[0].win) + "},\"top\":[" + top +
                   "],\"t\":{\"search\":" + jnum(pr.seconds) + ",\"total\":" + jnum(now_s() - t_start) + "}}";
        }
        for (const auto& r : pr.rows) {
          DecisionRow row;
          row.move = r.move;
          row.value = r.spread;
          row.win = r.win;
          row.static_eq = r.move.equity;
          D.rows.push_back(row);
        }
        D.report.push_back(peg_heading(P));
        for (size_t i = 0; i < std::min<size_t>(5, pr.rows.size()); ++i)
          D.report.push_back(fmt("  %-24s win %5.1f%%  spread %+6.1f", move_str(P.board, pr.rows[i].move).c_str(),
                                 100 * pr.rows[i].win, pr.rows[i].spread));
        // The static fallback may still prefer a pass/other move; trust the solver.
        return D;
      }
    }
    // 3. Pre-endgame with a few more tiles in the bag.  If it has nothing to say, the simulation has the time that is left.
    const bool late = solves_late(P, cfg);
    if (late) {
      const LateResult lr = late_.solve(P, cfg.sim.time_limit - (now_s() - t_start), std::max(cfg.sim.threads, cfg.threads), cfg.sim.seed, asked);
      if (!lr.rows.empty()) {
        D.move = lr.rows[0].move;
        D.method = "pre-endgame";
        D.seconds = lr.seconds;
        D.report.push_back(fmt("%d of %d legal plays tried, the leaders with up to %d sets of tiles the bag may hold and a search of the endgames, %.1fs.",
                               lr.tried, lr.legal, lr.sets, lr.seconds));
        D.report.push_back("win: estimated chance to win; spread: points gained if both then play by static equity, on average.  The first few are");
        D.report.push_back("compared once more by deeper searches, and points count a little, so the order is not quite that of win%:");
        std::string top, inc;
        for (const auto& r : lr.rows) {
          DecisionRow row;
          row.move = r.move;
          row.value = r.spread;
          row.win = r.win;
          row.static_eq = r.move.equity;
          row.pruned = r.sets < lr.rows[0].sets;
          if (cfg.margins && &r != &lr.rows[0]) row.gap_err = 1.96 * std::hypot(r.err, lr.rows[0].err);
          D.rows.push_back(row);
          if (has_keep && r.move.same_as(keep))
            inc = ",\"inc\":{\"m\":\"" + move_str(P.board, keep) + "\",\"rank\":" + std::to_string(D.rows.size() - 1) + ",\"n\":" + std::to_string(r.sets) +
                  ",\"w\":" + jnum(r.win) + ",\"e\":" + jnum(r.spread) + "}";
          if (D.rows.size() <= 5)
            D.report.push_back(fmt("  %-24s win %5.1f%%  spread %+6.1f  %3d sets", move_str(P.board, r.move).c_str(), 100 * r.win, r.spread, r.sets));
          if (D.rows.size() <= 6)
            top += std::string(top.empty() ? "" : ",") + "{\"m\":\"" + move_str(P.board, r.move) + "\",\"w\":" + jnum(r.win) + ",\"e\":" + jnum(r.spread) +
                   ",\"n\":" + std::to_string(r.sets) + "}";
        }
        D.info = "{\"phase\":\"peg\",\"bag\":" + std::to_string(P.bag_n) + ",\"unseen\":" + std::to_string(P.unseen.n) + ",\"spread\":" +
                 std::to_string(P.spread()) + ",\"gen\":" + std::to_string(lr.legal) + ",\"tried\":" + std::to_string(lr.tried) + ",\"sets\":" +
                 std::to_string(lr.sets) + ",\"rows\":" + std::to_string(lr.rows.size()) + ",\"exact_rows\":0,\"playouts\":" + std::to_string(lr.playouts) +
                 ",\"endgames\":" + std::to_string(lr.endgames) + ",\"best\":{\"w\":" + jnum(lr.rows[0].win) + "},\"top\":[" + top + "]" + inc + ",\"t\":{\"search\":" +
                 jnum(lr.seconds) + ",\"total\":" + jnum(now_s() - t_start) + "}}";
        return D;
      }
    }
    // 4. Simulation.
    if (cfg.simulate) {
      int generated = 0;
      // Near the end the static ranking is a weaker guide, so more candidates may be kept.
      const int ncand = P.bag_n <= cfg.sim.playout_bag && cfg.sim.late_candidates > 0 ? cfg.sim.late_candidates
                                                                                     : cfg.sim.max_candidates;
      std::vector<Move> cands = cfg.cands.empty() ? sim_.candidates(P, ncand, &generated, has_keep ? &keep : nullptr) : cfg.cands;
      const double t_gen = now_s() - t_start;
      if (cands.size() > 1) {
        OppModel opp;
        std::string note;
        // Inference and simulation share the time for the move.
        InferenceParams ip = cfg.inf;
        ip.time_limit = std::min(ip.time_limit, 0.25 * (cfg.sim.time_limit - (late ? now_s() - t_start : 0)));
        const double t_inf0 = now_s();
        if (cfg.opp_has.n > 0) {
          opp.leaves.push_back(cfg.opp_has);
          opp.cum.push_back(1);
          opp.drawn = P.opp_n - cfg.opp_has.n;
        } else if (cfg.inference) {
          opp = inf_.infer(P, ip, &note);
        }
        const double t_inf = now_s() - t_inf0;
        if (!note.empty()) D.report.push_back(note);
        SimParams sp = cfg.sim;
        sp.threads = std::max(sp.threads, cfg.threads);
        sp.time_limit = std::max(0.02, cfg.sim.time_limit - (now_s() - t_start));
        const double thread_time = cfg.sim.time_limit * sp.threads;
        if (cfg.halve_up_to > 0 && cfg.include.empty() && thread_time <= cfg.halve_up_to + 1e-9) sp.halve = true;
        if (cfg.deep_from > 0 && cfg.include.empty() && thread_time >= cfg.deep_from - 1e-9) {
          sp.halve = true;
          sp.plies = 4;
          sp.playout_bag = 13;
        } else if (cfg.out_from > 0 && cfg.include.empty() && thread_time >= cfg.out_from - 1e-9) {
          sp.playout_bag = 20;
        }
        const bool can_ask = net_ && net_->loaded() && net_->after;
        std::vector<double> priors;
        const double t_net0 = now_s();
        if (sp.nn_prior > 0 && can_ask && P.bag_n > sp.playout_bag) {
          priors = expected(P, cands, sp, has_keep);
          sp.shrink_tau = sp.nn_prior_tau;
          sp.time_limit = std::max(0.01, sp.time_limit - (now_s() - t_net0));
        } else if (sp.nn_prior > 0 && !can_ask) {
          D.report.push_back("nnprior: no net of the view after a move is loaded, so it is off");
        }
        const double t_net = now_s() - t_net0;
        const bool deep = sp.deep_k >= 2 && P.bag_n > sp.playout_bag && (int)cands.size() > sp.deep_k;
        const double sim_time = sp.time_limit;
        if (deep) sp.time_limit *= sp.deep_frac;
        const bool look = !deep && sp.nn_weight > 0 && net_ && net_->loaded() && P.bag_n > sp.playout_bag;
        if (look) sp.time_limit *= 1 - sp.nn_frac;
        else if (sp.nn_weight > 0 && !(net_ && net_->loaded())) D.report.push_back("nnblend: no net is loaded, so it is off");
        // Telemetry: the ranking at 1/64, 1/32, ... 1/2 of the search, to see how the
        // choice changes with more work (a copy is ranked; the search itself is untouched).
        struct Snap {
          double t;
          int iters;
          Move top;
        };
        std::vector<Snap> snaps;
        double next_frac = 1.0 / 64, next_watch = 1;
        const double t_sim0 = now_s();
        auto progress = [&](const SimResult& R) {
          const double el = now_s() - t_sim0;
          if (watch && el >= next_watch) {
            next_watch = el + 1;
            SimResult copy = R;
            Simulator::rank_snapshot(copy, P, sp);
            watch(copy);
          }
          if (next_frac >= 1.0 || el < next_frac * sp.time_limit) return;
          while (next_frac < 1.0 && next_frac * sp.time_limit <= el) next_frac *= 2;
          SimResult copy = R;
          Simulator::rank_snapshot(copy, P, sp);
          int it = 0;
          for (const auto& c : R.cands) it = std::max(it, c.n);
          snaps.push_back({el, it, copy.cands[0].move});
        };
        const OppModel* known = opp.empty() ? nullptr : &opp;
        const bool wide = tries_all(P, cfg) && !Simulator::keep_active(P, sp, known);
        SimResult sr = wide ? sim_.widen(P, sp, known, 30, watch, cfg.cands.empty() ? asked : cands, !cfg.cands.empty()) : sim_.run(P, cands, sp, known, progress, priors.empty() ? nullptr : &priors);
        const Move simmed = sr.cands[0].move;  // the simulation's own choice
        Simulator::Look seen;
        if (look) {
          std::vector<NeuralNet::Workspace> ws((size_t)std::max(1, sp.threads));
          const auto judge = [&](const Simulator::Leaf& l, int tid) { return net_opinion(*net_, l, *lt_, *wm_, ws[(size_t)tid]); };
          seen = sim_.look(P, sr, sp, judge, std::max(0.02, sim_time - (now_s() - t_sim0)), opp.empty() ? nullptr : &opp);
        }
        SimResult dr;
        if (deep) {
          std::vector<Move> finalists;
          for (int i = 0; i < sp.deep_k; ++i) finalists.push_back(sr.cands[i].move);
          SimParams dp = sp;
          dp.plies = sp.deep_plies;
          dp.time_limit = std::max(0.02, sim_time - (now_s() - t_sim0));
          dr = sim_.run(P, finalists, dp, opp.empty() ? nullptr : &opp);
          // Keep the other candidates available to analysis and review, after the finalists.
          for (size_t i = sp.deep_k; i < sr.cands.size(); ++i) {
            dr.cands.push_back(sr.cands[i]);
            dr.cands.back().active = false;
          }
        }
        const SimResult& result = deep ? dr : sr;
        D.move = result.cands[0].move;
        D.method = "simulation";
        D.seconds = sr.seconds + (deep ? dr.seconds : 0) + seen.seconds;
        D.nodes = sr.positions + dr.positions;
        D.every_deal = sr.every_deal;
        {
          // Static rank of each candidate (cands is in static order).
          auto srank = [&](const Move& m) {
            for (size_t i = 0; i < cands.size(); ++i)
              if (cands[i].same_as(m)) return (int)i;
            return -1;
          };
          std::vector<int> alloc(cands.size(), 0);
          int pruned = 0;
          for (const auto& c : sr.cands) {
            const int k = srank(c.move);
            if (k >= 0) alloc[k] = c.n;
            pruned += !c.active;
          }
          const bool playout = P.bag_n <= sp.playout_bag;
          const int plies = playout ? std::max(sp.plies, 40) : sp.plies;
          std::ostringstream o;
          o << "{\"phase\":\"" << (playout ? "playout" : "sim") << "\",\"bag\":" << P.bag_n
            << ",\"unseen\":" << P.unseen.n << ",\"spread\":" << P.spread() << ",\"gen\":" << generated
            << ",\"cands\":" << (wide ? (size_t)sr.began : cands.size()) << ",\"plies\":" << plies << ",\"iters\":" << sr.iterations
            << ",\"pos\":" << sr.positions << ",\"pruned\":" << pruned
            << ",\"inf\":" << (opp.empty() ? -1 : (int)opp.leaves.size()) << (wide ? ",\"wide\":" + std::to_string(sr.began) : sp.halve ? ",\"halve\":1" : "")
            << ",\"tau\":" << jnum(sp.shrink_tau * (playout ? 2.5 : 1.0)) << ",\"z\":" << jnum(sp.prune_z)
            << (Simulator::keep_active(P, sp, opp.empty() ? nullptr : &opp) ? ",\"keep\":" + jnum(sp.keep) : std::string())
            << ",\"best\":{\"w\":" << jnum(result.cands[0].mean_win()) << ",\"e\":" << jnum(result.cands[0].mean_eq())
            << ",\"s\":" << srank(result.cands[0].move) << "},\"alloc\":[";
          for (size_t i = 0; i < alloc.size(); ++i) o << (i ? "," : "") << alloc[i];
          o << "],\"top\":[";
          for (size_t i = 0; i < std::min<size_t>(6, result.cands.size()); ++i) {
            const auto& c = result.cands[i];
            o << (i ? "," : "") << "{\"m\":\"" << move_str(P.board, c.move) << "\",\"s\":" << srank(c.move)
              << ",\"st\":" << jnum(c.static_eq) << ",\"n\":" << c.n << ",\"pr\":" << (c.active ? 0 : 1)
              << ",\"w\":" << jnum(c.mean_win()) << ",\"e\":" << jnum(c.mean_eq()) << ",\"post\":" << jnum(c.post, 5)
              << ",\"d\":" << jnum(c.sim_diff, 5) << ",\"pw\":" << jnum(c.prior_w) << "}";
          }
          o << "]";
          if (deep)
            o << ",\"deep\":{\"k\":" << sp.deep_k << ",\"plies\":" << sp.deep_plies
              << ",\"t1\":" << jnum(sr.seconds) << ",\"t2\":" << jnum(dr.seconds) << ",\"it2\":" << dr.iterations
              << ",\"s1\":\"" << move_str(P.board, sr.cands[0].move) << "\",\"same\":"
              << (sr.cands[0].move.same_as(D.move) ? 1 : 0) << "}";
          if (!priors.empty())
            o << ",\"nnp\":{\"w\":" << sp.nn_prior << ",\"k\":" << priors.size() << ",\"t\":" << jnum(t_net) << "}";
          if (look) {
            o << ",\"nn\":{\"w\":" << sp.nn_weight << ",\"k\":" << seen.finalists << ",\"deals\":" << seen.deals
              << ",\"passes\":" << seen.passes << ",\"t\":" << jnum(seen.seconds) << ",\"s1\":\"" << move_str(P.board, simmed)
              << "\",\"same\":" << (simmed.same_as(D.move) ? 1 : 0);
            const std::pair<const char*, const std::vector<double>*> lists[] = {
                {"gap", &seen.gap}, {"err", &seen.err}, {"shift", &seen.shift}};
            for (const auto& l : lists) {
              o << ",\"" << l.first << "\":[";
              for (size_t i = 0; i < l.second->size(); ++i) o << (i ? "," : "") << jnum((*l.second)[i], 5);
              o << "]";
            }
            o << "}";
          }
          if (has_keep) {
            for (size_t i = 0; i < sr.cands.size(); ++i)
              if (sr.cands[i].move.same_as(keep)) {
                const auto& c = sr.cands[i];
                o << ",\"inc\":{\"m\":\"" << move_str(P.board, c.move) << "\",\"rank\":" << i << ",\"s\":" << srank(c.move)
                  << ",\"n\":" << c.n << ",\"pr\":" << (c.active ? 0 : 1) << ",\"w\":" << jnum(c.mean_win())
                  << ",\"e\":" << jnum(c.mean_eq()) << ",\"post\":" << jnum(c.post, 5) << ",\"pw\":" << jnum(c.prior_w) << "}";
                break;
              }
          }
          o << ",\"snap\":[";
          for (size_t i = 0; i < snaps.size(); ++i)
            o << (i ? "," : "") << "{\"t\":" << jnum(snaps[i].t) << ",\"it\":" << snaps[i].iters << ",\"m\":\""
              << move_str(P.board, snaps[i].top) << "\",\"same\":" << (snaps[i].top.same_as(simmed) ? 1 : 0)
              << "}";
          o << "],\"t\":{\"gen\":" << jnum(t_gen) << ",\"inf\":" << jnum(t_inf) << ",\"sim\":" << jnum(sr.seconds)
            << ",\"total\":" << jnum(now_s() - t_start) << "}}";
          D.info = o.str();
        }
        D.rows = sim_rows(result, cfg.margins);
        if (wide) {
          D.report.push_back(fmt("%d of %d legal plays tried, the best of them on %s%d draws, played out to the end, %.1fs.", sr.began,
                                 generated, sr.every_deal ? "all " : "", sr.iterations, sr.seconds));
          D.report.push_back("win% also counts what such play-outs miss, above all tiles left in the bag; points count a little for the order:");
          return D;
        }
        const std::string far = P.bag_n <= sp.playout_bag ? "played out to the end" : fmt("%d plies", deep ? sp.deep_plies : sp.plies);
        D.report.push_back(fmt("simulated %d iterations, %s, %.1fs:", result.iterations, far.c_str(), result.seconds));
        return D;
      }
      if (cands.size() == 1) {
        D.move = cands[0];
        D.method = "only move";
        D.info = "{\"phase\":\"only\",\"bag\":" + std::to_string(P.bag_n) + ",\"gen\":1}";
        DecisionRow row;
        row.move = cands[0];
        row.static_eq = cands[0].equity;
        D.rows.push_back(row);
        return D;
      }
    }
    // 5. Static evaluation.
    D.move = gen.generate_best(P.board, P.rack, ctx);
    D.method = "static";
    {
      DecisionRow row;
      row.move = D.move;
      row.static_eq = D.move.equity;
      D.rows.push_back(row);
    }
    return D;
  }

  const WinModel* win_model() const { return wm_; }
  Simulator& simulator() { return sim_; }
  EndgameSolver& endgame() { return eg_; }
  PreEndgameSolver& preendgame() { return peg_; }
  LateSolver& late() { return late_; }
  Inference& inference() { return inf_; }

 private:
  const Lexicon* lex_;
  const LeaveTable* lt_;
  const WinModel* wm_;
  const NeuralNet* net_ = nullptr;
  Simulator sim_;
  EndgameSolver eg_;
  PreEndgameSolver peg_;
  LateSolver late_;
  Inference inf_;
};

}  // namespace tf
namespace tf {

// =====================================================================================
// §16  Autoplay: engine-vs-engine matches
// =====================================================================================

struct MatchResult {
  int games = 0;
  double wins = 0;  // for player A (ties count 1/2)
  double spread_sum = 0, spread_sq = 0;
  double score_a = 0, score_b = 0;
  long bingos_a = 0, bingos_b = 0;
  long turns = 0;
  double seconds = 0;
  void add(const MatchResult& o) {
    games += o.games;
    wins += o.wins;
    spread_sum += o.spread_sum;
    spread_sq += o.spread_sq;
    score_a += o.score_a;
    score_b += o.score_b;
    bingos_a += o.bingos_a;
    bingos_b += o.bingos_b;
    turns += o.turns;
  }
  std::string summary(const std::string& a, const std::string& b) const {
    if (!games) return "no games";
    const double wr = wins / games;
    const double ms = spread_sum / games;
    const double sd = std::sqrt(std::max(0.0, spread_sq / games - ms * ms));
    const double se_w = std::sqrt(std::max(1e-9, wr * (1 - wr) / games));
    double elo = 0;
    if (wr > 0 && wr < 1) elo = -400.0 * std::log10(1.0 / wr - 1.0);
    std::ostringstream o;
    o << std::fixed << std::setprecision(1);
    o << a << " vs " << b << ": " << games << " games\n";
    o << "  " << a << " wins " << wins << " (" << 100 * wr << "% +/- " << 196 * se_w << ")";
    o << "   mean spread " << std::showpos << ms << std::noshowpos << " +/- " << 1.96 * sd / std::sqrt((double)games);
    o << "   ~" << std::showpos << (int)std::lround(elo) << std::noshowpos << " Elo\n";
    o << "  avg score " << score_a / games << " - " << score_b / games << "   bingos/game " << (double)bingos_a / games
      << " - " << (double)bingos_b / games << "   " << seconds << "s";
    return o.str();
  }
};

// Plays one game; `first` is the index (0 = A, 1 = B) of the player who starts.
inline void play_one_game(const Lexicon& lex, Engine& ea, Engine& eb, const EngineConfig& ca, const EngineConfig& cb,
                          int first, u64 seed, MatchResult& out, Game* keep = nullptr) {
  Rng rng(seed);
  Game G;
  G.reset(rng);
  int turns = 0;
  while (!G.over && turns < 200) {
    const bool a_to_move = (G.turn == 0) == (first == 0);
    Position P = Position::from_game(G);
    Decision D = a_to_move ? ea.choose(P, ca) : eb.choose(P, cb);
    // Safety: never apply an illegal move (fall back to pass).
    if (D.move.type == MT_EXCHANGE && (G.bag.n < RACK_SIZE || !G.rack[G.turn].contains(D.move.used()))) D.move = Move();
    if (D.move.type == MT_PLACE && !G.rack[G.turn].contains(D.move.used())) D.move = Move();
    if (D.move.type == MT_PLACE && D.move.ntiles == RACK_SIZE) (a_to_move ? out.bingos_a : out.bingos_b)++;
    G.apply(lex, D.move, rng);
    ++turns;
  }
  const int sa = first == 0 ? G.score[0] : G.score[1];
  const int sb = first == 0 ? G.score[1] : G.score[0];
  out.games++;
  out.wins += sa > sb ? 1.0 : (sa == sb ? 0.5 : 0.0);
  out.spread_sum += sa - sb;
  out.spread_sq += (double)(sa - sb) * (sa - sb);
  out.score_a += sa;
  out.score_b += sb;
  out.turns += turns;
  if (keep) *keep = G;
}

inline MatchResult run_match(const Lexicon& lex, const LeaveTable& lt, const WinModel& wm, const EngineConfig& ca,
                             const EngineConfig& cb, int games, int threads, u64 seed, bool progress = true) {
  MatchResult total;
  const double t0 = now_s();
  // Per-player leave / win-model files, if given.
  std::unique_ptr<LeaveTable> la, lb;
  std::unique_ptr<WinModel> wa, wb;
  auto load_data = [&](const EngineConfig& c, std::unique_ptr<LeaveTable>& L, std::unique_ptr<WinModel>& W) {
    std::string err;
    if (c.leaves_file == "default") {
      L.reset(new LeaveTable());  // the built-in model
    } else if (c.leaves_file == "zero") {
      L.reset(new LeaveTable());  // no leave knowledge at all: pure score maximiser
      std::vector<u32> keys;
      L->for_each([&](u32 k, float) { keys.push_back(k); });
      for (u32 k : keys) L->set(k, 0.f);
    } else if (!c.leaves_file.empty()) {
      L.reset(new LeaveTable(LeaveTable::Empty{}));
      if (!L->load(c.leaves_file, err)) {
        std::cerr << "warning: " << err << " (using the current leaves)\n";
        L.reset();
      } else {
        L->fill_default();
      }
    }
    if (!c.win_file.empty()) {
      W.reset(new WinModel());
      if (!W->load(c.win_file, err)) {
        std::cerr << "warning: " << err << " (using the current win model)\n";
        W.reset();
      }
    }
  };
  load_data(ca, la, wa);
  load_data(cb, lb, wb);
  const LeaveTable* lta = la ? la.get() : &lt;
  const LeaveTable* ltb = lb ? lb.get() : &lt;
  const WinModel* wma = wa ? wa.get() : &wm;
  const WinModel* wmb = wb ? wb.get() : &wm;
  std::mutex mu;
  std::atomic<int> next{0};
  auto worker = [&]() {
    Engine ea(&lex, lta, wma), eb(&lex, ltb, wmb);
    while (true) {
      const int g = next.fetch_add(1);
      if (g >= games) break;
      MatchResult r;
      // Pairs of games share a seed with the first move swapped.
      play_one_game(lex, ea, eb, ca, cb, g & 1, mix64(seed + (u64)(g / 2)), r);
      std::lock_guard<std::mutex> lk(mu);
      total.add(r);
      if (progress && (total.games % std::max(1, games / 20) == 0 || total.games == games)) {
        const double wr = total.wins / total.games;
        std::cerr << fmt("\r  %d/%d games  %s win %.1f%%  mean spread %+.1f   ", total.games, games, ca.name.c_str(), 100 * wr,
                         total.spread_sum / total.games)
                  << std::flush;
      }
    }
  };
  std::vector<std::thread> th;
  for (int t = 0; t < std::max(1, threads); ++t) th.emplace_back(worker);
  for (auto& x : th) x.join();
  if (progress) std::cerr << "\n";
  total.seconds = now_s() - t0;
  return total;
}


// Writes leave values as KLV2 (see LeaveTable::load_klv): a minimal DAWG of the sorted
// leaves (blank = 0 first) followed by one f32 per leave in DAWG order.
inline bool save_klv2(const LeaveTable& lt, const std::string& path) {
  std::vector<std::string> words;
  lt.for_each([&](u32 key, float) {
    int8_t c[NLET];
    LeaveTable::counts_of(key, c);
    std::string w;
    for (int L = 0; L < NLET; ++L)
      for (int k = 0; k < c[L]; ++k) w += (char)L;
    words.push_back(w);
  });
  std::sort(words.begin(), words.end());
  std::unique_ptr<LexBuilder> B(new LexBuilder());
  const int root = B->new_state();
  for (const auto& w : words) B->add(root, (const u8*)w.data(), (int)w.size());
  B->finish(root);
  std::vector<u32> nodes(2, 0u);
  std::vector<u32> memo(B->st.size(), UINT32_MAX);
  std::function<u32(int)> emit = [&](int s) -> u32 {
    if (B->st[s].arcs.empty()) return 0;
    if (memo[s] != UINT32_MAX) return memo[s];
    const size_t k = B->st[s].arcs.size();
    std::vector<u32> packed(k);
    for (size_t i = 0; i < k; ++i) {
      const int t = B->st[s].arcs[i].second;
      packed[i] = ((u32)B->st[s].arcs[i].first << 24) | (B->st[t].fin ? Lexicon::ACCEPT_BIT : 0u) | emit(t);
    }
    packed.back() |= Lexicon::END_BIT;
    const u32 idx = (u32)nodes.size();
    nodes.insert(nodes.end(), packed.begin(), packed.end());
    memo[s] = idx;
    return idx;
  };
  const u32 r = emit(root);
  nodes[0] = Lexicon::END_BIT | r;  // DAWG root pointer
  nodes[1] = Lexicon::END_BIT;      // no GADDAG
  // Values in DAWG (pre-order) order.
  std::vector<float> vals;
  std::string cur;
  std::function<void(u32)> walk = [&](u32 list) {
    if (!list) return;
    for (u32 i = list;; ++i) {
      const u32 v = nodes[i];
      cur.push_back((char)Lexicon::label(v));
      if (Lexicon::accepts(v)) {
        int8_t c[NLET] = {0};
        for (char ch : cur) c[(u8)ch]++;
        vals.push_back(lt.get(LeaveTable::key_of(c)));
      }
      walk(Lexicon::child(v));
      cur.pop_back();
      if (Lexicon::is_end(v)) break;
    }
  };
  walk(r);
  std::ofstream out(path, std::ios::binary);
  if (!out) return false;
  auto w32 = [&](u32 x) {
    const unsigned char b[4] = {(unsigned char)x, (unsigned char)(x >> 8), (unsigned char)(x >> 16), (unsigned char)(x >> 24)};
    out.write((const char*)b, 4);
  };
  w32((u32)nodes.size());
  for (u32 x : nodes) w32(x);
  w32((u32)vals.size());
  for (float f : vals) {
    u32 x;
    std::memcpy(&x, &f, 4);
    w32(x);
  }
  return (bool)out;
}

// =====================================================================================
// §17  Self-play training of leave values and the win model
// =====================================================================================
//
//  Leave values.  In every self-play turn with a full rack R, the equity E of the best
//  play (score + value of what is kept) measures how good R was.  E is credited to
//  every sub-multiset L of R (1..6 tiles); then
//        value(L) = mean(E | L is part of the rack) - mean(E).
//  Holding L before a draw means your next rack will contain L, so this is exactly the
//  "worth of keeping L".  Rarely seen leaves are shrunk towards a structural prior
//  built from their sub-leaves (single-tile values plus pairwise synergies).
//  Generations repeat the process with the improved values (policy iteration).
//
//  Win model.  Every turn records (spread, unseen tiles) for the player to move and
//  whether they went on to win; a logistic curve is fitted per unseen-tile count.

class KeyIndex {
 public:
  void build() {
    keys_.clear();
    LeaveTable::enumerate(6, [&](const int8_t* cnt, int) { keys_.push_back(LeaveTable::key_of(cnt)); });
    size_t cap = 1;
    while (cap < keys_.size() * 2) cap <<= 1;
    slots_.assign(cap, -1);
    mask_ = cap - 1;
    for (size_t i = 0; i < keys_.size(); ++i) {
      size_t h = hash(keys_[i]);
      while (slots_[h] >= 0) h = (h + 1) & mask_;
      slots_[h] = (int)i;
    }
  }
  int find(u32 key) const {
    size_t h = hash(key);
    while (true) {
      const int i = slots_[h];
      if (i < 0) return -1;
      if (keys_[i] == key) return i;
      h = (h + 1) & mask_;
    }
  }
  size_t size() const { return keys_.size(); }
  u32 key(size_t i) const { return keys_[i]; }

 private:
  std::vector<u32> keys_;
  std::vector<int> slots_;
  size_t mask_ = 0;
  size_t hash(u32 k) const { return (size_t)((k * 2654435761u) ^ (k >> 13)) & mask_; }
};

struct TrainParams {
  int games = 20000;       // per generation
  int generations = 4;
  int threads = 1;
  double shrink = 25.0;    // prior weight, in observations
  bool learn_leaves = true;  // false: keep the leave values, refit only the win model
  std::string out = "trained";
  u64 seed = 0;
};

struct WinSample {
  float spread;
  u8 unseen;
  u8 won2;  // 0 loss, 1 tie, 2 win
};

inline void fit_win_model(const std::vector<WinSample>& data, WinModel& wm) {
  // Bucket by unseen count; fit logistic regression pooled over a small window.
  std::vector<std::vector<const WinSample*>> by(MAX_UNSEEN + 1);
  for (const auto& d : data)
    if (d.unseen <= MAX_UNSEEN) by[d.unseen].push_back(&d);
  WinModel def;
  for (int t = 1; t <= MAX_UNSEEN; ++t) {
    std::vector<const WinSample*> pts(by[t].begin(), by[t].end());
    for (int w = 1; w <= 6 && pts.size() < 20000; ++w) {
      if (t - w >= 1) pts.insert(pts.end(), by[t - w].begin(), by[t - w].end());
      if (t + w <= MAX_UNSEEN) pts.insert(pts.end(), by[t + w].begin(), by[t + w].end());
    }
    if (pts.size() < 200) {
      wm.a[t] = def.a[t];
      wm.b[t] = def.b[t];
      continue;
    }
    double a = 0, b = 0.02;
    for (int iter = 0; iter < 25; ++iter) {
      double ga = 0, gb = 0, haa = 0, hab = 0, hbb = 0;
      for (const WinSample* p : pts) {
        const double y = p->won2 * 0.5;
        const double z = a + b * p->spread;
        const double pr = 1.0 / (1.0 + std::exp(-z));
        const double r = y - pr;
        const double w = std::max(1e-6, pr * (1 - pr));
        ga += r;
        gb += r * p->spread;
        haa += w;
        hab += w * p->spread;
        hbb += w * p->spread * p->spread;
      }
      // small ridge for stability
      haa += 1e-3;
      hbb += 1e-3;
      const double det = haa * hbb - hab * hab;
      if (std::fabs(det) < 1e-12) break;
      const double da = (hbb * ga - hab * gb) / det;
      const double db = (-hab * ga + haa * gb) / det;
      a += da;
      b += db;
      if (std::fabs(da) < 1e-7 && std::fabs(db) < 1e-9) break;
    }
    if (!(b > 0) || !std::isfinite(a) || !std::isfinite(b)) {
      wm.a[t] = def.a[t];
      wm.b[t] = def.b[t];
    } else {
      wm.a[t] = (float)a;
      wm.b[t] = (float)b;
    }
  }
  wm.a[0] = 0;
  wm.b[0] = 1;
}

inline void train(const Lexicon& lex, LeaveTable& leaves, WinModel& wm, const TrainParams& tp, std::ostream& log) {
  KeyIndex index;
  index.build();
  const size_t NL = index.size();
  log << "training on lexicon " << lex.name << ": " << tp.generations << " generation(s) x " << tp.games << " games, "
      << tp.threads << " thread(s); " << NL << " leaves\n";
  const u64 seed = tp.seed ? tp.seed : time_seed();
  for (int gen_i = 0; gen_i < tp.generations; ++gen_i) {
    const double t0 = now_s();
    std::vector<double> sum(NL, 0.0);
    std::vector<u32> cnt(NL, 0);
    double all_sum = 0;
    double all_cnt = 0;
    std::vector<WinSample> wins;
    std::mutex mu;
    std::atomic<int> next{0};
    std::atomic<long> turns_total{0};
    auto worker = [&](int tid) {
      MoveGen gen(&lex, &leaves);
      std::vector<double> lsum(NL, 0.0);
      std::vector<u32> lcnt(NL, 0);
      double lall = 0, lallc = 0;
      std::vector<WinSample> lwins;
      long lturns = 0;
      while (true) {
        const int g = next.fetch_add(1);
        if (g >= tp.games) break;
        Rng rng(mix64(seed ^ ((u64)gen_i << 40) ^ (u64)g));
        Game G;
        G.reset(rng);
        std::vector<std::pair<int, WinSample>> recs;  // (player, sample)
        int turns = 0;
        while (!G.over && turns < 200) {
          const int p = G.turn;
          const Rack rack = G.rack[p];
          EvalCtx ctx;
          ctx.bag = G.bag.n;
          ctx.opp_face = G.bag.n == 0 ? G.rack[1 - p].face() : 0;
          ctx.allow_exchange = G.bag.n >= RACK_SIZE;
          const Move m = gen.generate_best(G.board, rack, ctx);
          WinSample ws;
          ws.spread = (float)(G.score[p] - G.score[1 - p]);
          ws.unseen = (u8)std::min(MAX_UNSEEN, G.bag.n + G.rack[1 - p].n);
          ws.won2 = 0;
          recs.push_back({p, ws});
          if (rack.n == RACK_SIZE && G.bag.n > 0) {
            // credit E to every distinct sub-multiset of the rack (1..6 tiles)
            const double E = m.equity;
            lall += E;
            lallc += 1;
            int dl[NLET], dc[NLET], nd = 0;
            for (int L = 0; L < NLET; ++L)
              if (rack.c[L]) {
                dl[nd] = L;
                dc[nd] = rack.c[L];
                ++nd;
              }
            int k[NLET] = {0};
            while (true) {
              int i = 0;
              while (i < nd) {
                if (k[i] < dc[i]) {
                  ++k[i];
                  break;
                }
                k[i] = 0;
                ++i;
              }
              if (i == nd) break;
              int8_t c[NLET] = {0};
              int size = 0;
              for (int j = 0; j < nd; ++j) {
                c[dl[j]] = (int8_t)k[j];
                size += k[j];
              }
              if (size >= RACK_SIZE) continue;
              const int idx = index.find(LeaveTable::key_of(c));
              if (idx >= 0) {
                lsum[idx] += E;
                lcnt[idx]++;
              }
            }
          }
          G.apply(lex, m, rng);
          ++turns;
        }
        lturns += turns;
        for (auto& pr : recs) {
          const int p = pr.first;
          const int d = G.score[p] - G.score[1 - p];
          pr.second.won2 = d > 0 ? 2 : (d == 0 ? 1 : 0);
          lwins.push_back(pr.second);
        }
        if (tid == 0 && (g % 500) == 0)
          log << fmt("\r  generation %d: %d/%d games", gen_i + 1, g, tp.games) << std::flush;
      }
      std::lock_guard<std::mutex> lk(mu);
      for (size_t i = 0; i < NL; ++i) {
        sum[i] += lsum[i];
        cnt[i] += lcnt[i];
      }
      all_sum += lall;
      all_cnt += lallc;
      wins.insert(wins.end(), lwins.begin(), lwins.end());
      turns_total += lturns;
    };
    std::vector<std::thread> th;
    for (int t = 0; t < std::max(1, tp.threads); ++t) th.emplace_back(worker, t);
    for (auto& x : th) x.join();

    const double mean_all = all_cnt > 0 ? all_sum / all_cnt : 0;
    if (!tp.learn_leaves) {
      fit_win_model(wins, wm);
      log << fmt("\r  generation %d: %d games, %ld turns, %.0fs; win model refitted (leaves unchanged)\n", gen_i + 1, tp.games,
                 turns_total.load(), now_s() - t0);
      log << fmt("    win model: P(win | +20, 60 unseen) = %.1f%%   P(win | 0, 93 unseen, on turn) = %.1f%%\n",
                 100 * wm.win(20, 60), 100 * wm.win(0, 93));
      if (!tp.out.empty()) {
        wm.save(tp.out + ".win");
        log << "    saved " << tp.out << ".win\n";
      }
      continue;
    }
    // New leave values, smallest leaves first so larger ones can use them as priors.
    LeaveTable next_leaves = leaves;
    std::vector<std::vector<size_t>> by_size(7);
    for (size_t i = 0; i < NL; ++i) {
      int8_t c[NLET];
      LeaveTable::counts_of(index.key(i), c);
      int n = 0;
      for (int L = 0; L < NLET; ++L) n += c[L];
      by_size[n].push_back(i);
    }
    float single[NLET] = {0};
    size_t observed = 0;
    for (int size = 1; size <= 6; ++size) {
      for (size_t i : by_size[size]) {
        const u32 key = index.key(i);
        int8_t c[NLET];
        LeaveTable::counts_of(key, c);
        double prior;
        if (size == 1) {
          prior = leaves.get(key);
        } else {
          // mean over distinct x in L of V(L-x) + marginal(x | L-x) with pairwise synergies
          double acc = 0;
          int terms = 0;
          for (int x = 0; x < NLET; ++x) {
            if (!c[x]) continue;
            int8_t rest[NLET];
            std::memcpy(rest, c, NLET);
            rest[x]--;
            double marg = single[x];
            for (int y = 0; y < NLET; ++y) {
              if (!rest[y]) continue;
              int8_t pair[NLET] = {0};
              pair[x]++;
              pair[y]++;
              const double syn = next_leaves.get(LeaveTable::key_of(pair)) - single[x] - single[y];
              marg += syn * rest[y];
            }
            acc += next_leaves.get(LeaveTable::key_of(rest)) + marg;
            ++terms;
          }
          prior = acc / std::max(1, terms);
        }
        double v = prior;
        if (cnt[i] > 0) {
          const double obs = sum[i] / cnt[i] - mean_all;
          v = (cnt[i] * obs + tp.shrink * prior) / (cnt[i] + tp.shrink);
          ++observed;
        }
        next_leaves.set(key, (float)v);
        if (size == 1) {
          for (int L = 0; L < NLET; ++L)
            if (c[L]) single[L] = (float)v;
        }
      }
    }
    leaves = next_leaves;
    fit_win_model(wins, wm);
    const double secs = now_s() - t0;
    log << fmt("\r  generation %d: %d games, %ld turns, %.0fs (%.0f games/s); %zu/%zu leaves observed; mean rack equity %.2f\n",
               gen_i + 1, tp.games, turns_total.load(), secs, tp.games / std::max(1e-9, secs), observed, NL, mean_all);
    auto show = [&](const char* s) {
      Rack r;
      Rack::parse(s, r);
      return fmt("%s=%+.1f", s, leaves.value(r));
    };
    log << "    " << show("?") << ' ' << show("S") << ' ' << show("Z") << ' ' << show("X") << ' ' << show("E") << ' '
        << show("Q") << ' ' << show("U") << ' ' << show("V") << ' ' << show("QU") << ' ' << show("ERS") << ' ' << show("EEE")
        << ' ' << show("AEINST") << "\n";
    log << fmt("    win model: P(win | +20, 60 unseen) = %.1f%%   P(win | 0, 93 unseen, on turn) = %.1f%%\n",
               100 * wm.win(20, 60), 100 * wm.win(0, 93));
    if (!tp.out.empty()) {
      leaves.save(tp.out + ".leaves");
      wm.save(tp.out + ".win");
      log << "    saved " << tp.out << ".leaves and " << tp.out << ".win\n";
    }
  }
}

}  // namespace tf
namespace tf {

// =====================================================================================
// §18  CGP positions (Crossword Game Position, the "FEN" of Scrabble)
// =====================================================================================
//
//  <15 rows separated by '/'> <rack to move>/<other rack> <score to move>/<other score>
//  <consecutive zero-score turns> [lex NAME;]
//  Rows use digits for runs of empty squares; upper case = tile, lower case = blank.
//  Example:  15/15/15/15/15/15/15/7CAT5/15/15/15/15/15/15/15 AEINRST/ 0/7 0

inline std::string to_cgp(const Game& g, const std::string& lexname, bool hide_opponent_rack = false) {
  std::ostringstream o;
  for (int r = 0; r < N; ++r) {
    int run = 0;
    for (int c = 0; c < N; ++c) {
      const u8 t = g.board.sq[r * N + c];
      if (!t) {
        ++run;
        continue;
      }
      if (run) o << run;
      run = 0;
      o << tile_char(t);
    }
    if (run) o << run;
    if (r < N - 1) o << '/';
  }
  const int p = g.turn;
  o << ' ' << g.rack[p].str() << '/' << (hide_opponent_rack ? std::string() : g.rack[1 - p].str()) << ' ' << g.score[p] << '/'
    << g.score[1 - p] << ' ' << g.zeros;
  if (!lexname.empty()) o << " lex " << lexname << ';';
  return o.str();
}

inline bool from_cgp(const std::string& text, const Lexicon& lex, Game& g, Rng& rng, std::string& err) {
  std::vector<std::string> tok = split_ws(text);
  if (tok.size() < 3) {
    err = "CGP needs at least: board racks scores";
    return false;
  }
  Game ng;
  ng.board.clear();
  // board
  int r = 0, c = 0;
  const std::string& bs = tok[0];
  for (size_t i = 0; i < bs.size(); ++i) {
    const char ch = bs[i];
    if (ch == '/') {
      if (c != N) {
        err = "row " + std::to_string(r + 1) + " does not have 15 squares";
        return false;
      }
      ++r;
      c = 0;
      continue;
    }
    if (r >= N) {
      err = "too many rows";
      return false;
    }
    if (std::isdigit((unsigned char)ch)) {
      int k = ch - '0';
      while (i + 1 < bs.size() && std::isdigit((unsigned char)bs[i + 1])) k = std::min(k * 10 + (bs[++i] - '0'), N + 1);
      c += k;
    } else {
      const int L = char_to_rack(ch);
      if (L <= 0) {
        err = std::string("bad board character '") + ch + "'";
        return false;
      }
      if (c >= N) {
        err = "row too long";
        return false;
      }
      ng.board.sq[r * N + c] = (u8)(std::islower((unsigned char)ch) ? (L | BLANK_BIT) : L);
      ++c;
    }
    if (c > N) {
      err = "row too long";
      return false;
    }
  }
  if (r != N - 1 || c != N) {
    err = "board must have 15 rows of 15 squares";
    return false;
  }
  ng.board.recompute_all(lex);
  // racks
  const std::string& rs = tok[1];
  const size_t slash = rs.find('/');
  const std::string r1 = rs.substr(0, slash), r2 = slash == std::string::npos ? "" : rs.substr(slash + 1);
  Rack a, b;
  if (!Rack::parse(r1, a) || !Rack::parse(r2, b) || a.n > RACK_SIZE || b.n > RACK_SIZE) {
    err = "bad racks";
    return false;
  }
  // scores
  const std::string& ss = tok[2];
  const size_t s2 = ss.find('/');
  if (s2 == std::string::npos) {
    err = "scores must look like 123/456";
    return false;
  }
  ng.score[0] = to_int(ss.substr(0, s2), -9999, 9999);
  ng.score[1] = to_int(ss.substr(s2 + 1), -9999, 9999);
  ng.zeros = tok.size() > 3 && std::isdigit((unsigned char)tok[3][0]) ? to_int(tok[3], 0, 100) : 0;
  // bag = everything else
  Rack bag = Rack::full_distribution();
  for (int s = 0; s < NSQ; ++s)
    if (ng.board.sq[s]) bag.sub(tile_rack_code(ng.board.sq[s]));
  for (int L = 0; L < NLET; ++L)
    if (bag.c[L] < 0) {
      err = std::string("too many ") + rack_char(L) + " on the board";
      return false;
    }
  if (!bag.contains(a)) {
    err = "rack " + r1 + " is not available (tiles already on the board)";
    return false;
  }
  bag.sub_all(a);
  if (!bag.contains(b)) {
    err = "second rack " + r2 + " is not available";
    return false;
  }
  bag.sub_all(b);
  ng.rack[0] = a;
  ng.rack[1] = b;
  // Unknown opponent rack: deal it from the bag.
  if (b.n == 0) fill_rack(ng.rack[1], bag, rng);
  if (a.n == 0) fill_rack(ng.rack[0], bag, rng);
  ng.bag = bag;
  ng.turn = 0;
  g = ng;
  return true;
}


// =====================================================================================
//  GCG game records (the standard format of Woogles, Quackle, cross-tables)
// =====================================================================================
//
//  >nick: RACK 8D WORD +SCORE TOTAL      play ('.' = tile played through)
//  >nick: RACK -ABC +0 TOTAL             exchange (or -7 when only the count is known)
//  >nick: RACK - +0 TOTAL                pass
//  >nick: RACK -- -SCORE TOTAL           phony withdrawn (undoes the previous play)
//  >nick: RACK (challenge) +5 TOTAL      bonuses / penalties / end-of-game rack points

struct GcgEvent {
  int player = 0;
  Rack rack;
  bool rack_known = false;
  std::string text;  // original move text
  Move move;         // PLACE / EXCHANGE / PASS; type 255 = score-only line
  bool withdrawn = false;
  int total = 0;
};

inline bool load_gcg_stream(std::istream& in, const std::string& path, const Lexicon& lex, int stop_at, Rng& rng,
                            Game& out, std::vector<GcgEvent>& events, std::string& err) {
  std::map<std::string, int> who;
  std::string line;
  events.clear();
  while (std::getline(in, line)) {
    line = trim(line);
    if (line.empty()) continue;
    if (starts_with(line, "#player1") || starts_with(line, "#player2")) {
      auto t = split_ws(line);
      if (t.size() >= 2) who[t[1]] = line[7] == '1' ? 0 : 1;
      continue;
    }
    if (line[0] != '>') continue;
    const size_t colon = line.find(':');
    if (colon == std::string::npos) continue;
    const std::string nick = line.substr(1, colon - 1);
    if (!who.count(nick)) who[nick] = (int)who.size() > 1 ? 1 : (int)who.size();
    std::vector<std::string> t = split_ws(line.substr(colon + 1));
    if (t.empty()) continue;
    GcgEvent e;
    e.player = who[nick];
    size_t i = 0;
    // The rack, if the line gives one (a rack holds no digits; a coordinate always does).
    const bool coord = std::any_of(t[0].begin(), t[0].end(), [](char ch) { return std::isdigit((unsigned char)ch); });
    if (!t[0].empty() && t[0][0] != '(' && t[0][0] != '-' && !coord && t.size() >= 3) {
      e.rack_known = Rack::parse(t[0], e.rack) && e.rack.n <= RACK_SIZE;
      i = 1;
    }
    if (i >= t.size()) continue;
    e.total = to_int(t.back(), -9999, 9999);
    const std::string a = t[i];
    e.move.type = 255;
    if (a == "--") {
      e.withdrawn = true;
    } else if (a == "-") {
      e.move = Move();
      e.move.type = MT_PASS;
      e.text = "pass";
    } else if (a.size() > 1 && a[0] == '-') {
      e.move = Move();
      e.move.type = MT_EXCHANGE;
      if (std::isdigit((unsigned char)a[1])) {
        e.move.len = (u8)to_int(a.substr(1), 0, RACK_SIZE);  // count only
        e.move.ntiles = e.move.len;
        e.text = "exch " + a.substr(1);
      } else {
        for (size_t k = 1; k < a.size() && e.move.len < RACK_SIZE; ++k) {
          const int L = char_to_rack(a[k]);
          if (L >= 0) e.move.tiles[e.move.len++] = (u8)L;
        }
        e.move.ntiles = e.move.len;
        e.text = "exch " + a.substr(1);
      }
    } else if (a[0] != '(' && i + 1 < t.size()) {
      e.text = a + " " + t[i + 1];
      e.move.type = MT_PLACE;  // parsed against the board below
    } else {
      e.text = a;
    }
    events.push_back(e);
    if (events.size() > 1000) {  // the longest possible games have some hundred turns
      err = "too many moves for one game in " + path;
      return false;
    }
  }
  if (events.empty()) {
    err = "no moves found in " + path;
    return false;
  }
  // Replay.
  Game g;
  g.board.clear();
  g.bag = Rack::full_distribution();
  std::vector<Board> boards;
  const int n = (stop_at < 0 || stop_at > (int)events.size()) ? (int)events.size() : stop_at;
  for (int k = 0; k < n; ++k) {
    GcgEvent& e = events[k];
    if (e.withdrawn) {
      if (!boards.empty()) {
        g.board = boards.back();
        boards.pop_back();
      }
    } else if (e.move.type == MT_PLACE) {
      Move m;
      std::string perr;
      if (!parse_move(g.board, e.text, m, perr)) {
        err = "move " + std::to_string(k + 1) + " (" + e.text + "): " + perr;
        return false;
      }
      m.score = (i16)score_move(g.board, m);
      e.move = m;
      boards.push_back(g.board);
      g.board.place(lex, m);
    }
    if (e.move.type != 255 || e.withdrawn) {
      const bool scoring = e.move.type == MT_PLACE && e.move.score != 0 && !e.withdrawn;
      g.zeros = scoring ? 0 : g.zeros + 1;
    }
    g.score[e.player] = e.total;
  }
  // Position before event n: the mover and their rack (if known).
  int mover = n < (int)events.size() ? events[n].player : 1 - (events.back().player);
  g.turn = mover;
  Rack unseen = Rack::full_distribution();
  for (int s = 0; s < NSQ; ++s)
    if (g.board.sq[s]) unseen.sub(tile_rack_code(g.board.sq[s]));
  for (int L = 0; L < NLET; ++L)
    if (unseen.c[L] < 0) {
      err = std::string("too many ") + rack_char(L) + " on the board";
      return false;
    }
  g.rack[0].clear();
  g.rack[1].clear();
  if (n < (int)events.size() && events[n].rack_known && unseen.contains(events[n].rack)) {
    g.rack[mover] = events[n].rack;
    unseen.sub_all(events[n].rack);
  } else {
    fill_rack(g.rack[mover], unseen, rng);
  }
  fill_rack(g.rack[1 - mover], unseen, rng);
  g.bag = unseen;
  g.board.recompute_all(lex);
  g.events.clear();
  g.has_last = false;
  out = g;
  return true;
}

inline bool load_gcg(const std::string& path, const Lexicon& lex, int stop_at, Rng& rng, Game& out,
                     std::vector<GcgEvent>& events, std::string& err) {
  std::ifstream in(path);
  if (!in) {
    err = "cannot open " + path;
    return false;
  }
  return load_gcg_stream(in, path, lex, stop_at, rng, out, events, err);
}

inline std::string gcg_text(const Game& g, const std::string& lexname, const std::string& p1 = "player1",
                            const std::string& p2 = "player2") {
  std::ostringstream o;
  const std::string nick[2] = {p1, p2};
  o << "#character-encoding UTF-8\n#player1 " << p1 << ' ' << p1 << "\n#player2 " << p2 << ' ' << p2 << "\n";
  if (!lexname.empty()) o << "#lexicon " << lexname << "\n";
  int total[2] = {0, 0};
  for (const auto& e : g.events) {
    const Move& m = e.move;
    total[e.player] += m.type == MT_PLACE ? m.score : 0;
    o << '>' << nick[e.player] << ": " << e.rack_before.str() << ' ';
    if (e.phony) {
      // The play as made, then taken off after a successful challenge.
      const Move& t = e.tried;
      o << move_coord(t) << ' ' << move_word_dots(t) << " +" << t.score << ' ' << total[e.player] + t.score << "\n";
      o << '>' << nick[e.player] << ": " << e.rack_before.str() << " -- -" << t.score;
    } else if (m.type == MT_PLACE) {
      o << move_coord(m) << ' ' << move_word_dots(m) << " +" << m.score;
    } else if (m.type == MT_EXCHANGE) {
      o << '-' << m.used().str() << " +0";
    } else {
      o << "- +0";
    }
    o << ' ' << total[e.player] << "\n";
    if (e.bonus) {
      total[e.player] += e.bonus;
      o << '>' << nick[e.player] << ": (challenge) +" << e.bonus << ' ' << total[e.player] << "\n";
    }
  }
  if (g.over && !g.events.empty()) {
    for (int p = 0; p < 2; ++p) {
      if (!g.end_bonus[p]) continue;
      total[p] += g.end_bonus[p];
      const int other_rack = g.end_bonus[p] > 0 ? 1 - p : p;
      o << '>' << nick[p] << ": (" << g.rack[other_rack].str() << ") " << (g.end_bonus[p] > 0 ? "+" : "") << g.end_bonus[p]
        << ' ' << total[p] << "\n";
    }
  }
  return o.str();
}

inline bool save_gcg(const Game& g, const std::string& path, const std::string& lexname, const std::string& p1 = "player1",
                     const std::string& p2 = "player2") {
  std::ofstream o(path);
  if (!o) return false;
  o << gcg_text(g, lexname, p1, p2);
  return (bool)o;
}

// =====================================================================================
// §19  Command-line interface
// =====================================================================================

struct App {
  Lexicon lex;
  LeaveTable leaves;
  WinModel wm;
  std::string leaves_src = "built-in model";
  std::string win_src = "built-in default";
  EngineConfig cfg;
  int threads = std::max(1u, std::thread::hardware_concurrency());
  Game game;
  Rng rng{time_seed()};
  bool color = false;
  bool quiet = false;  // protocol mode: no board echo after commands
  std::string pending_history;  // engine protocol: "history <GCG>" for the next position
  int exit_code = 0;   // non-zero after a failed selftest (for scripts and CI)
  std::unique_ptr<Engine> engine;
  NeuralNet nn;  // `nn load`; asked by the search only with the option `nnblend`

  App() {
    std::string e;
    EngineConfig::parse("champion", cfg, e);
    cfg.threads = threads;
  }

  Engine& eng() {
    if (!engine) engine.reset(new Engine(&lex, &leaves, &wm));
    engine->set_net(&nn);
    return *engine;
  }
  bool need_lex() {
    if (lex.loaded()) return true;
    std::cout << "No lexicon loaded. Use: lexicon FILE   (a word list, one word per line)\n";
    return false;
  }

  // Folders that hold Tilefish's own data files (the current one, then the program's).
  std::vector<std::string> data_dirs{""};

  // The two editions players bring themselves, by the name of the file (CSW2024.txt is CSW24 too), and how many words they have.
  struct Edition {
    const char* name;
    const char* year;  // the other way to write it
    const char* title;
    size_t words;
  };
  static const Edition* edition(const std::string& list) {
    static const Edition known[] = {{"CSW24", "CSW2024", "Collins 2024", 280887}, {"NWL23", "NWL2023", "NWL 2023", 196601}};
    for (const Edition& e : known)
      if (starts_with(to_upper(list), e.name) || starts_with(to_upper(list), e.year)) return &e;
    return nullptr;
  }
  bool load_lexicon(const std::string& path, bool auto_data) {
    std::string err;
    const double t0 = now_s();
    Lexicon L;
    const std::string low = to_lower(path);
    const bool kwg = low.size() > 4 && low.compare(low.size() - 4, 4, ".kwg") == 0;
    if (!(kwg ? L.load_kwg(path, err) : L.load_word_list(path, err))) {
      std::cout << "error: " << err << "\n";
      return false;
    }
    lex = std::move(L);
    engine.reset();
    std::cout << fmt("lexicon %s: %zu words, %zu graph nodes, %s in %.1fs\n", lex.name.c_str(), lex.nwords, lex.nodes.size(),
                     kwg ? "loaded" : "built", now_s() - t0);
    const Edition* const ed = edition(lex.name);
    if (ed && lex.nwords != ed->words)
      std::cout << fmt("note: %s has %zu words and this file %zu: it may be another edition, or not complete\n", ed->title, ed->words, lex.nwords);
    if (auto_data) {
      std::string stem = path;
      const size_t dot = stem.find_last_of('.');
      const size_t slash = stem.find_last_of("/\\");
      if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) stem = stem.substr(0, dot);
      // Leave values: our own trained text file first, then KLV2/KLV (wolges, MAGPIE).  Next
      // to the list first; otherwise Tilefish's own data for that list (CSW24.klv2 for a
      // player's own copy of CSW24, saved as CSW24.txt or CSW2024.txt, say) in the current
      // folder or the program's.
      std::vector<std::string> stems{stem};
      for (const std::string& dir : data_dirs) stems.push_back(dir + (ed ? ed->name : lex.name));
      bool leaves_found = false, win_found = false;
      for (const std::string& st : stems) {
        for (const char* ext : {".leaves", ".klv2", ".klv"}) {
          std::ifstream f(st + ext);
          if (!leaves_found && f) {
            load_leaves(st + ext);
            leaves_found = true;
          }
        }
        std::ifstream f2(st + ".win");
        if (!win_found && f2) {
          load_win(st + ".win");
          win_found = true;
        }
      }
    }
    game.reset(rng);
    return true;
  }
  bool load_leaves(const std::string& path) {
    std::string err;
    size_t n = 0;
    LeaveTable t{LeaveTable::Empty{}};
    if (!t.load(path, err, &n)) {
      std::cout << "error: " << err << "\n";
      return false;
    }
    t.fill_default();
    leaves = std::move(t);
    engine.reset();
    leaves_src = path;
    std::cout << "leave values: " << n << " entries from " << path << "\n";
    return true;
  }
  bool load_win(const std::string& path) {
    std::string err;
    WinModel w;
    if (!w.load(path, err)) {
      std::cout << "error: " << err << "\n";
      return false;
    }
    wm = w;
    engine.reset();
    win_src = path;
    std::cout << "win model from " << path << "\n";
    return true;
  }

  void show_position() {
    if (quiet) return;
    std::cout << game.board.ascii(color);
    const int p = game.turn;
    std::cout << fmt("Player %d to move.  Score: P1 %d - P2 %d   Bag: %d   Zero-turns: %d\n", p + 1, game.score[0],
                     game.score[1], game.bag.n, game.zeros);
    std::cout << "Rack (P" << (p + 1) << "): " << game.rack[p].str() << "\n";
    if (game.over) std::cout << "Game over.\n";
  }

  // What a report needs, to be pasted into a form of .github/ISSUE_TEMPLATE.  Nothing is sent from here.
  void print_report() {
#if defined(_WIN32)
    const char* const on = "Windows";
#elif defined(__APPLE__)
    const char* const on = "macOS";
#elif defined(__EMSCRIPTEN__)
    const char* const on = "a browser";
#else
    const char* const on = "Linux";
#endif
    std::cout << "Something wrong, or an idea?  Open https://github.com/TilefishDev/TileFish/issues/new/choose\n"
                 "and paste these lines into the form (it is public, and needs a free GitHub account):\n\n"
              << "Tilefish " TILEFISH_VERSION " on " << on << fmt(", %zu-bit, %d threads\n", 8 * sizeof(void*), threads);
    if (!lex.loaded()) return;
    std::cout << fmt("Word list: %s, %zu words\n", lex.name.c_str(), lex.nwords);
    std::cout << "Position: " << to_cgp(game, lex.name, game.bag.n > 0) << "\n";
  }

  void print_help() {
    std::cout << R"(Tilefish commands
  Setup
    lexicon FILE          load a word list or a .kwg lexicon (also loads FILE.leaves or
                          FILE.klv2, and FILE.win, if present)
    savewords FILE        write the word list as text, one word a line (e.g. from a .kwg)
    savekwg FILE          write the compiled lexicon as a .kwg (much faster to load)
    leaves FILE          load leave values        saveleaves FILE   save them
                          (text "LEAVE value" lines, or binary .klv/.klv2 as used by wolges/Macondo)
    win FILE              load win model           savewin FILE      save it
    threads N             worker threads (now )" << threads << R"()
    player SPEC           engine settings, e.g. champion, sim, static, champion:time=20
    color on|off          ANSI colours in the board display
    report                something wrong, or an idea: where to write, and the lines to paste there
    version               the version of this program
  Play
    play [SPEC] [first|second]    play a game against the engine in this terminal
  Analysis (the current position)
    new                   new random game             board      show the position
    cgp CGP               set a position (see README) showcgp    print it as CGP
                          (showcgp all: with both racks, also what the player to move cannot know)
    gcg FILE [N]          load a game record (Woogles/Quackle .gcg); N = before move N
    savegcg FILE          save the current game (e.g. after `play`) as .gcg
    review FILE [SECS]    game review: every move vs the engine's choice (win% and spread lost)
    rack LETTERS          set the rack of the player to move ('?' = blank)
    move MOVE             play a move: 8D WORD (across), D8 WORD (down), exch ABC, pass
    gen [N]               top N moves by static equity
    sim [SECS]            Monte-Carlo simulation of the top candidates
    endgame [SECS]        solve the endgame (bag must be empty)
    peg [SECS]            pre-endgame solver (1 tile in the bag)
    go [SECS] [include MOVE]   what the engine would play here, with its analysis, and what it thinks of MOVE
    go [SECS] json [include MOVE]
                          (json: one machine-readable line, for GUIs and broadcasts)
    position cgp CGP      engine protocol: set a position ...
    go movetime MS        ... and answer "bestmove <move>" (see tools/referee.py)
    history GCG           (optional, before position) the game so far, GCG lines joined by " | ",
                          so the engine can infer the opponent's rack from their last play
    ui new|move|bot|hint|state|undo|review ...   a game for a graphical front-end, in JSON (web/)
    auto [N]              let the engine play the next N moves (either side)
    unseen                tiles you cannot see (bag + opponent rack)
    history               moves so far
  Engine development
    autoplay N A B [threads=T] [seed=S]   match between engine configs A and B
    train [games=N] [gens=G] [threads=T] [out=NAME]   self-play training of leaves + win model
    selftest [quick]      correctness checks (move generator vs brute force etc.)
    verifybest [N]        fast best-move search vs full generation on N positions
    verifyendgame [N]     endgame move source and values vs full generation/minimax
    bench                 speed benchmarks
    benchgen [G] [R]      best-move generation speed on fixed positions
    benchsim [SECS [THREADS [ITERS]]]  simulation throughput (fixed ITERS: deterministic)
    benchendgame [N] [S]  N self-play endgames, S seconds each
    nn load FILE          load a neural net written by tools/export_net.py (docs/NEURAL.md)
    nn eval               how it expects the game to end from the current position (JSON)
    nn moves [N]          the same after each of the N best static moves (nets made with --view after)
    nn bench [N]          time N passes of it on one thread
    quit
Player SPECs: static (no search), static+ (static + endgame solvers), sim (fast search),
champion (full strength).  Options: time=S iters=N plies=N cands=N threads=N win=0|1
eg=0|1 peg=0|1 inf=0|1 z=Z tau=T playout=N latecands=N wide=N pre=N seed=N   e.g.  champion:time=30,plies=3
)";
  }

  // ------------------------------------------------------------------------------------
  void cmd_gen(int n) {
    if (!need_lex()) return;
    Position P = Position::from_game(game);
    MoveGen gen(&lex, &leaves);
    std::vector<Move> mv;
    gen.generate_all(P.board, P.rack, Simulator::ctx_for(P), mv);
    sort_by_equity(mv);
    std::cout << fmt("%zu moves.  Rack %s, bag %d\n", mv.size(), P.rack.str().c_str(), P.bag_n);
    for (int i = 0; i < n && i < (int)mv.size(); ++i) {
      Rack leave = P.rack;
      if (mv[i].type != MT_PASS) leave.sub_all(mv[i].used());
      std::cout << fmt("%3d. %-26s score %3d  leave %-7s equity %6.1f\n", i + 1, move_str(P.board, mv[i]).c_str(), mv[i].score,
                       leave.str().c_str(), mv[i].equity);
    }
  }

  static std::string json_str(const std::string& x) {
    std::string o = "\"";
    for (char c : x) {
      if (c == '\n') o += "\\n";
      else if (c == '\r') o += "\\r";
      else if (c == '\t') o += "\\t";
      else if ((unsigned char)c < 0x20) o += fmt("\\u%04x", (unsigned)c);
      else {
        if (c == '"' || c == '\\') o += '\\';
        o += c;
      }
    }
    return o + "\"";
  }
  static std::string json_num(double v, int prec = 3) {
    if (!std::isfinite(v)) return "null";
    std::ostringstream o;
    o << std::fixed << std::setprecision(prec) << v;
    return o.str();
  }
  // The neural evaluator on the current position: nn load FILE, nn eval, nn bench [N].
  void cmd_nn(const std::vector<std::string>& args, const std::string& rest) {
    const std::string what = args.empty() ? std::string() : to_lower(args[0]);
    if (what == "load" && args.size() > 1) {
      std::string err;
      if (!nn.load(trim(rest.substr(args[0].size())), err)) {
        std::cout << "error: " << err << "\n";
        return;
      }
      std::cout << fmt("neural net: %d layers of width %d with %d heads, a token a %s, judges a position %s a move, trained with %s%s; %s\n",
                       nn.layers, nn.width, nn.heads, nn.lines ? "line" : "square", nn.after ? "after" : "before", nn.lexicon.c_str(),
                       lex.loaded() && lex.name != nn.lexicon ? " (not the word list in use)" : "", nn.kernels->name);
      return;
    }
    if (what != "eval" && what != "bench" && what != "moves") {
      std::cout << "usage: nn load FILE | nn eval | nn moves [N] | nn bench [N]\n";
      return;
    }
    if (!need_lex()) return;
    if (!nn.loaded()) {
      std::cout << "No neural net loaded. Use: nn load FILE   (tools/export_net.py writes one)\n";
      return;
    }
    const Position P = Position::from_game(game);
    NeuralNet::Workspace ws;
    auto judge = [&](const Position& Q) {
      return nn.after ? nn.eval_after(Q.board, Q.rack, Q.unseen, Q.my_score, Q.opp_score, Q.bag_n, Q.opp_n, Q.zeros, leaves, wm, ws)
                      : nn.eval(Q.board, Q.rack, Q.unseen, Q.my_score, Q.opp_score, Q.bag_n, Q.opp_n, Q.zeros, ws);
    };
    if (what == (nn.after ? "eval" : "moves")) {
      std::cout << (nn.after ? "This net judges positions after a move. Use: nn moves [N]\n"
                             : "This net judges positions before a move. Use: nn eval\n");
      return;
    }
    if (what == "moves") {  // the N best moves by static equity, and how the net expects the game to end after each
      std::vector<Move> best = Simulator(&lex, &leaves, &wm).candidates(P, std::max(1, args.size() > 1 ? to_int(args[1]) : 10));
      // The static player's own choice comes first, also where another move is worth the same.
      const Move own = MoveGen(&lex, &leaves).generate_best(P.board, P.rack, Simulator::ctx_for(P));
      const auto at = std::find_if(best.begin(), best.end(), [&](const Move& m) { return m.same_as(own); });
      if (at != best.end()) std::rotate(best.begin(), at, at + 1);
      else if (!best.empty()) best[0] = own;
      for (const Move& m : best) {
        const Position A = P.after(lex, m);
        const NetEval e = judge(A);
        const StaticBase now(leaves, wm, A.spread(), A.rack, A.unseen, A.bag_n, A.opp_n);
        const float model = 1.f / (1.f + std::exp(-now.logit));
        std::cout << "{\"move\":" << json_str(move_str(P.board, m)) << ",\"p_win\":" << json_num(e.win, 7) << ",\"p_draw\":"
                  << json_num(e.draw, 7) << ",\"p_loss\":" << json_num(e.loss, 7) << ",\"score\":" << json_num(e.score(), 7)
                  << ",\"spread\":" << json_num(e.spread, 4) << ",\"win_model\":" << json_num(model, 7) << "}\n";
      }
      return;
    }
    auto pass = [&]() { return judge(P); };
    const NetEval e = pass();
    if (what == "eval") {
      std::cout << "{\"p_win\":" << json_num(e.win, 7) << ",\"p_draw\":" << json_num(e.draw, 7) << ",\"p_loss\":"
                << json_num(e.loss, 7) << ",\"score\":" << json_num(e.score(), 7) << ",\"spread\":" << json_num(e.spread, 4)
                << "}\n";
      return;
    }
    const int n = std::max(1, args.size() > 1 ? to_int(args[1]) : 100);
    double total = 0, fastest = 1e9;
    for (int i = 0; i < n; ++i) {
      const double t0 = now_s();
      pass();
      const double t = now_s() - t0;
      total += t;
      fastest = std::min(fastest, t);
    }
    std::cout << fmt("nn bench: %.2f ms a pass (fastest %.2f) over %d passes on one thread, %s\n", 1e3 * total / n,
                     1e3 * fastest, n, nn.kernels->name);
  }

  // One-line JSON description of an analysis (for GUIs, broadcast overlays, scripts).
  std::string rows_json(const Position& P, const std::vector<DecisionRow>& rows) {
    std::ostringstream o;
    o << '[';
    for (size_t i = 0; i < rows.size(); ++i) {
      const auto& r = rows[i];
      Rack leave = P.rack;
      if (r.move.type != MT_PASS) leave.sub_all(r.move.used());
      if (i) o << ',';
      o << "{\"move\":" << json_str(move_str(P.board, r.move)) << ",\"score\":" << (r.move.type == MT_PLACE ? r.move.score : 0)
        << ",\"leave\":" << json_str(leave.str()) << ",\"static\":" << json_num(r.static_eq, 2)
        << ",\"value\":" << json_num(r.value, 2) << ",\"win\":" << json_num(r.win, 4)
        << ",\"iterations\":" << r.iterations << ",\"pruned\":" << (r.pruned ? "true" : "false");
      if (!std::isnan(r.win_err)) o << ",\"valueMargin\":" << json_num(r.value_err, 2) << ",\"winMargin\":" << json_num(r.win_err, 4);
      if (!std::isnan(r.gap_err)) o << ",\"gapMargin\":" << json_num(r.gap_err, 4);
      o << '}';
    }
    o << ']';
    return o.str();
  }
  // `versus`: the best play and one that was asked about (`go 10 json include MOVE`).
  std::string decision_json(const Position& P, const Decision& D, const std::vector<DecisionRow>& versus = {}) {
    std::ostringstream o;
    o << "{\"position\":" << json_str(to_cgp(game, lex.name, true)) << ",\"method\":" << json_str(D.method)
      << ",\"exact\":" << (D.exact ? "true" : "false") << ",\"seconds\":" << json_num(D.seconds, 2)
      << ",\"best\":" << json_str(move_str(P.board, D.move)) << ",\"moves\":" << rows_json(P, D.rows);
    if (!versus.empty()) o << ",\"include\":" << rows_json(P, versus);
    if (!D.line.empty()) {
      o << ",\"line\":[";
      for (size_t i = 0; i < D.line.size(); ++i) o << (i ? "," : "") << json_str(D.line[i]);
      o << ']';
    }
    o << '}';
    return o.str();
  }

  // The first `most` candidates of a simulation, for a reader.
  static void print_sim(const Position& P, const std::vector<DecisionRow>& rows, size_t most) {
    std::cout << "  #  play                      pts  keeps    static    win% (+/-)    vs #1 (+/-)    sim-eq (+/-)   iters\n";
    std::string close;
    bool dropped = false;
    for (size_t i = 0; i < std::min(most, rows.size()); ++i) {
      const DecisionRow& r = rows[i];
      dropped |= r.pruned && r.iterations > 0;
      Rack keeps = P.rack;
      if (r.move.type != MT_PASS) keeps.sub_all(r.move.used());
      std::cout << fmt("%3zu  %-24s %4d  %-7s %7.1f", i + 1, move_str(P.board, r.move).c_str(),
                       r.move.type == MT_PLACE ? r.move.score : 0, keeps.str().c_str(), r.static_eq);
      if (r.iterations < 1) {
        std::cout << "   not searched\n";
        continue;
      }
      const double gap = r.win - rows[0].win;
      const auto margin = [](double e) { return std::isnan(e) ? std::string(" (  ? )") : fmt(" (%4.1f)", e); };
      std::cout << fmt("   %5.1f", 100 * r.win) << margin(100 * r.win_err)
                << (i ? fmt("   %+5.1f", 100 * gap) + margin(100 * r.gap_err) : std::string(15, ' '))
                << fmt("   %+6.1f", r.value) << margin(r.value_err) << fmt("  %6d%s\n", r.iterations, r.pruned ? "  dropped" : "");
      if (i && std::fabs(gap) <= r.gap_err) close += (close.empty() ? "" : ", ") + std::to_string(i + 1);
    }
    std::cout << "(+/-) is the 95% margin of error."
              << (dropped ? " dropped = looked weaker early on, so got less of the time.\n" : "\n");
    if (!close.empty()) std::cout << "Not settled against #1, within the margin: " << close << ".\n";
  }

  // `a` against `b`, both to the end of the time: rows for `a` and `b`.  In a search for the best play one that
  // looks weaker soon gets no more tries, which leaves a wide margin on how much weaker it is.  `infer`: guess the
  // opponent's rack from their last play, as Engine::choose does and a review does not.
  std::vector<DecisionRow> duel(const Position& P, const Move& a, Move b, double secs, bool infer) {
    const double t0 = now_s();
    OppModel opp;
    if (infer && cfg.inference) {
      InferenceParams ip = cfg.inf;
      ip.time_limit = std::min(ip.time_limit, 0.25 * secs);
      opp = eng().inference().infer(P, ip);
    }
    SimParams sp = cfg.sim;
    sp.threads = threads;
    sp.time_limit = std::max(0.02, secs - (now_s() - t0));
    sp.prune_z = 1e9;
    if (cfg.deep_from > 0 && secs * threads >= cfg.deep_from - 1e-9) {  // as far ahead as Engine::choose looks then
      sp.plies = 4;
      sp.playout_bag = 13;
    } else if (cfg.out_from > 0 && secs * threads >= cfg.out_from - 1e-9) {
      sp.playout_bag = 20;
    }
    b.equity = MoveGen(&lex, &leaves).equity_of(b, P.rack, Simulator::ctx_for(P));
    const OppModel* known = opp.empty() ? nullptr : &opp;
    SimResult R = Engine::tries_all(P, cfg) ? eng().simulator().widen(P, sp, known, 2, nullptr, {a, b}, true) : eng().simulator().run(P, {a, b}, sp, known);
    if (!R.cands[0].move.same_as(a)) std::swap(R.cands[0], R.cands[1]);
    return sim_rows(R, true);
  }

  void cmd_go(double secs, bool verbose, bool json = false, const std::string& include = "") {
    if (!need_lex()) return;
    if (game.over) {
      std::cout << "The game is over.\n";
      return;
    }
    Move asked;
    std::string err;
    if (!include.empty() && !human_move_ok(include, asked, err)) {
      std::cout << "error: " << err << "\n";
      return;
    }
    Position P = Position::from_game(game);
    EngineConfig c = cfg;
    c.margins = true;
    c.threads = threads;
    c.sim.threads = threads;
    if (secs > 0) {
      c.sim.time_limit = secs;
      c.endgame_time = secs;
      c.peg_time = secs;
    }
    c.include = include;
    if (P.bag_n != 1 && !include.empty() && !Engine::solves_late(P, c)) {  // (a solver looks at both moves together)
      c.include.clear();
      c.sim.time_limit /= 2;  // the other half is for the comparison
      c.pre = 0;              // which is by simulation, and so is the choice
    }
    Decision D = eng().choose(P, c, verbose && !json && P.bag_n != 1);
    // The move asked about: beside the best play, by the same means.
    std::vector<DecisionRow> versus;
    if (!include.empty() && !D.rows.empty()) {
      DecisionRow row;
      row.move = asked;
      const auto at = std::find_if(D.rows.begin(), D.rows.end(), [&](const DecisionRow& r) { return r.move.same_as(asked); });
      int value;
      if (D.move.same_as(asked)) {
        row = D.rows[0];
      } else if (P.bag_n == 0) {  // its row holds only a bound
        if (endgame_value_after(P, asked, c.endgame_time, value)) {
          row.value = value;
          row.win = P.spread() + value > 0 ? 1.0 : P.spread() + value == 0 ? 0.5 : 0.0;
        }
      } else if (!c.include.empty()) {
        if (at != D.rows.end()) row = *at;
      } else {
        versus = duel(P, D.move, asked, c.sim.time_limit, true);
      }
      if (versus.empty()) versus = {D.rows[0], row};
    }
    if (json) {
      std::cout << decision_json(P, D, versus) << std::endl;
      return;
    }
    for (const auto& line : D.report) std::cout << line << "\n";
    if (D.method == "simulation") print_sim(P, D.rows, 8);
    std::cout << "best: " << move_str(P.board, D.move) << (D.move.type == MT_PLACE ? fmt("  (%d)", D.move.score) : "")
              << "   [" << D.method << "]\n";
    if (versus.empty()) return;
    const std::string mine = move_str(P.board, asked);
    if (D.move.same_as(asked)) {
      std::cout << "Your move " << mine << " is its choice too.\n";
    } else if (versus[1].iterations > 0) {
      std::cout << "Your move " << mine << " against it, " << versus[1].iterations << " iterations each:\n";
      print_sim(P, versus, 2);
    } else if (std::isnan(versus[1].value)) {
      std::cout << "Your move " << mine << " was not solved in the time.\n";
    } else {
      std::cout << fmt("Your move %s: win %.1f%%, value %+.1f; its choice: win %.1f%%, value %+.1f\n", mine.c_str(), 100 * versus[1].win,
                       versus[1].value, 100 * versus[0].win, versus[0].value);
    }
  }

  // Engine protocol: answers "bestmove <move>" (see tools/referee.py).
  // Engine protocol: after "position cgp", use the referee's history (if one came first) to
  // record the opponent's last play and the board before it, which is what inference needs.
  // The history is used only if replaying it reproduces the CGP's board exactly and its last
  // move is the opponent's play; otherwise the position stands as the CGP alone.
  void attach_history() {
    if (pending_history.empty() || game.over) return;
    Rng scratch(1);  // the replay fills unknown racks; keep the engine's own stream untouched
    std::vector<GcgEvent> ev;
    std::string err;
    Game all;
    std::istringstream in(pending_history);
    if (!load_gcg_stream(in, "history", lex, -1, scratch, all, ev, err) || ev.empty()) return;
    const GcgEvent last = ev.back();
    if (last.withdrawn || last.move.type != MT_PLACE) return;
    for (int sq = 0; sq < NSQ; ++sq)
      if (all.board.sq[sq] != game.board.sq[sq]) return;
    std::vector<GcgEvent> ev2;
    Game before;
    std::istringstream in2(pending_history);
    if (!load_gcg_stream(in2, "history", lex, (int)ev.size() - 1, scratch, before, ev2, err)) return;
    game.has_last = true;
    game.board_before_last = before.board;
    game.last_move = last.move;
    GameEvent e;
    e.player = 1 - game.turn;
    e.move = last.move;
    e.score_after = game.score[1 - game.turn];
    game.events.push_back(e);
  }

  void cmd_go_protocol(double secs, const std::string& include = "") {
    if (!lex.loaded() || game.over) {
      std::cout << "bestmove pass" << std::endl;
      return;
    }
    Position P = Position::from_game(game);
    EngineConfig c = cfg;
    c.threads = threads;
    c.sim.threads = threads;
    c.include = include;
    if (secs > 0) {
      c.sim.time_limit = secs;
      c.endgame_time = secs;
      c.peg_time = secs;
    }
    Decision D = eng().choose(P, c, false);
    if (!D.info.empty()) std::cout << "info " << D.info << "\n";
    std::cout << "bestmove " << move_str(P.board, D.move) << std::endl;
  }

  void cmd_sim(double secs) {
    if (!need_lex()) return;
    Position P = Position::from_game(game);
    if (P.bag_n == 0) {
      std::cout << "Bag is empty: use `endgame` (exact) instead.\n";
    }
    SimParams sp = cfg.sim;
    sp.threads = threads;
    if (secs > 0) sp.time_limit = secs;
    Simulator& sim = eng().simulator();
    std::vector<Move> cands = sim.candidates(P, sp.max_candidates);
    OppModel opp;
    std::string note;
    if (cfg.inference) opp = eng().inference().infer(P, cfg.inf, &note);
    if (!note.empty()) std::cout << note << "\n";
    const SimResult R = sim.run(P, cands, sp, opp.empty() ? nullptr : &opp);
    std::cout << fmt("%d iterations, %d plies, %.1fs, %.0f positions/s\n", R.iterations, sp.plies, R.seconds,
                     R.positions / std::max(1e-9, R.seconds));
    print_sim(P, sim_rows(R, true), R.cands.size());
  }

  void cmd_endgame(double secs) {
    if (!need_lex()) return;
    Position P = Position::from_game(game);
    if (P.bag_n != 0) {
      std::cout << "The bag is not empty (" << P.bag_n << " tiles).\n";
      return;
    }
    EndgameParams ep;
    ep.time_limit = secs > 0 ? secs : cfg.endgame_time;
    ep.threads = threads;
    ep.verbose = true;
    std::cout << "Solving: " << P.rack.str() << " vs " << P.unseen.str() << " (spread " << P.spread() << ")\n";
    const EndgameResult R = eng().endgame().solve(P.board, P.rack, P.unseen, P.zeros, ep);
    std::cout << "best: " << move_str(P.board, R.best) << "  value " << std::showpos << R.value << std::noshowpos
              << "  final spread " << std::showpos << P.spread() + R.value << std::noshowpos
              << (R.solved ? "  (exact)" : "  (not proven: time limit)") << "\n";
    std::string line = "principal variation:";
    Board b = P.board;
    int side = 0;
    for (const auto& m : R.pv) {
      line += fmt("  %s%s", side ? "[opp] " : "", move_str(b, m).c_str());
      if (m.type == MT_PLACE) b.place(lex, m);
      side ^= 1;
    }
    std::cout << line << "\n";
    std::cout << "root moves:\n";
    for (size_t i = 0; i < std::min<size_t>(8, R.root.size()); ++i)
      std::cout << fmt("  %-26s %+d\n", move_str(P.board, R.root[i].first).c_str(), R.root[i].second);
  }

  void cmd_peg(double secs) {
    if (!need_lex()) return;
    Position P = Position::from_game(game);
    if (P.bag_n != 1) {
      std::cout << "The pre-endgame solver needs exactly 1 tile in the bag (there are " << P.bag_n << ").\n";
      return;
    }
    const PegResult R = eng().preendgame().solve(P, cfg.peg_candidates, secs > 0 ? secs : cfg.peg_time, threads, false);
    std::cout << peg_heading(P) << "\n";
    for (size_t i = 0; i < std::min<size_t>(12, R.rows.size()); ++i)
      std::cout << fmt("%2zu. %-26s win %5.1f%%  spread %+6.1f%s\n", i + 1, move_str(P.board, R.rows[i].move).c_str(),
                       100 * R.rows[i].win, R.rows[i].spread, R.rows[i].exact ? "" : "  (depth-limited)");
    std::cout << fmt("%.1fs\n", R.seconds);
  }

  bool human_move_ok(const std::string& text, Move& m, std::string& err, std::vector<std::string>* words = nullptr) {
    return move_ok_in(game, text, m, err, words);
  }
  // Is `text` legal for the player to move in `g`?  `words`: the words it forms, filled in
  // even when one of them is not in the lexicon.
  bool move_ok_in(const Game& g, const std::string& text, Move& m, std::string& err, std::vector<std::string>* words = nullptr) {
    if (!parse_move(g.board, text, m, err)) return false;
    const Rack& r = g.rack[g.turn];
    if (m.type == MT_EXCHANGE) {
      if (g.bag.n < RACK_SIZE) {
        err = "exchanges need at least 7 tiles in the bag";
        return false;
      }
      if (!r.contains(m.used())) {
        err = "you do not hold " + m.used().str();
        return false;
      }
      return true;
    }
    if (m.type == MT_PASS) return true;
    if (!r.contains(m.used())) {
      err = "you do not hold " + m.used().str() + " (use lower case for blanks)";
      return false;
    }
    std::vector<std::string> formed;
    const bool ok = validate_move(lex, g.board, m, err, &formed);
    if (words) *words = formed;
    if (!ok) return false;
    m.score = (i16)score_move(g.board, m);
    return true;
  }
  // Is `text` a play that would be legal for the player to move in `g` but for a word not
  // in the lexicon (a phony, which tournament rules let a player make and the opponent
  // challenge)?  `m` gets the play with the score it would make.
  bool phony_ok_in(const Game& g, const std::string& text, Move& m, std::string& err) {
    if (move_ok_in(g, text, m, err)) {
      err = m.type == MT_PLACE ? "every word is in the lexicon: play it as a move" : "only a play of tiles can be a phony";
      return false;
    }
    if (m.type != MT_PLACE || !starts_with(err, "not in the lexicon")) return false;
    m.score = (i16)score_move(g.board, m);
    err.clear();
    return true;
  }
  // The move text `ui record` gives and `ui force` replays: the move, "phony MOVE" for a
  // phony challenged off, and " bonus N" after a move whose unsuccessful challenge added N.
  std::string record_text(const Board& b, const GameEvent& e) {
    std::string t = e.phony ? "phony " + move_str(b, e.tried)
                            : e.move.type == MT_EXCHANGE ? "exch " + e.move.used().str() : move_str(b, e.move);
    if (e.bonus) t += " bonus " + std::to_string(e.bonus);
    return t;
  }
  std::string words_json(const std::vector<std::string>& words) {
    std::string o = "[";
    for (size_t i = 0; i < words.size(); ++i)
      o += std::string(i ? "," : "") + "{\"word\":" + json_str(to_upper(words[i])) + ",\"ok\":" + (lex.is_word(to_upper(words[i])) ? "true" : "false") + "}";
    return o + "]";
  }

  // ---- ui: a game against the engine driven by a graphical front-end (web/) ----
  // Every answer is one line of JSON.  The state is the human's view of the game: the
  // engine's rack appears only once the game is over.
  int ui_human = 0;
  double ui_win = -1;  // the human's winning chance after the engine's last move
  std::vector<Game> ui_before;  // the game before each move: takeback and review
  std::vector<Rng> ui_rng;      // ... and the tile-drawing generator, so draws repeat exactly

  void ui_apply(const Move& m) {
    ui_before.push_back(game);
    ui_rng.push_back(rng);
    game.apply(lex, m, rng);
  }

  static std::string board_json(const Board& b) {
    std::ostringstream o;
    o << "[";
    for (int r = 0; r < N; ++r) {
      std::string row;
      for (int c = 0; c < N; ++c) row += b.at(r, c) ? tile_char(b.at(r, c)) : '.';
      o << (r ? "," : "") << json_str(row);
    }
    o << "]";
    return o.str();
  }

  std::string ui_state() {
    const int h = ui_human;
    std::ostringstream o;
    o << "{\"board\":[";
    for (int r = 0; r < N; ++r) {
      std::string row;
      for (int c = 0; c < N; ++c) row += game.board.at(r, c) ? tile_char(game.board.at(r, c)) : '.';
      o << (r ? "," : "") << json_str(row);
    }
    o << "],\"rack\":" << json_str(game.rack[h].str()) << ",\"you\":" << game.score[h] << ",\"bot\":" << game.score[1 - h]
      << ",\"bag\":" << game.bag.n << ",\"yourTurn\":" << (!game.over && game.turn == h ? "true" : "false")
      << ",\"over\":" << (game.over ? "true" : "false")
      << ",\"unseen\":" << json_str(unseen_from(game.board, game.rack[h]).str()) << ",\"lexicon\":" << json_str(lex.name);
    if (game.over)
      o << ",\"botRack\":" << json_str(game.rack[1 - h].str()) << ",\"endYou\":" << game.end_bonus[h]
        << ",\"endBot\":" << game.end_bonus[1 - h];
    if (ui_win >= 0) o << ",\"win\":" << json_num(ui_win, 4);
    o << ",\"turn\":" << game.turn << ",\"seat\":" << h << ",\"moves\":" << game.events.size();
    o << ",\"history\":[";
    Board b;
    for (size_t i = 0; i < game.events.size(); ++i) {
      const auto& e = game.events[i];
      const bool mine = e.player == h;
      // The opponent's exchanged tiles are hidden, as at the board.
      const std::string text = e.phony ? move_str(b, e.tried)
                               : e.move.type == MT_EXCHANGE && !mine ? fmt("exch %d", e.move.used().n) : move_str(b, e.move);
      o << (i ? "," : "") << "{\"who\":" << (mine ? "\"you\"" : "\"bot\"") << ",\"move\":" << json_str(text)
        << ",\"score\":" << (e.move.type == MT_PLACE ? e.move.score : 0) << ",\"total\":" << e.score_after + e.bonus
        << ",\"tiles\":" << (e.move.type == MT_PLACE ? (int)e.move.ntiles : 0)
        << ",\"type\":" << json_str(e.phony ? "phony" : e.move.type == MT_PLACE ? "play" : e.move.type == MT_EXCHANGE ? "exchange" : "pass");
      if (e.bonus) o << ",\"bonus\":" << e.bonus;
      o << "}";
      if (e.move.type == MT_PLACE) b.place(lex, e.move);
    }
    o << "]}";
    return o.str();
  }

  //   ui new [first|second] [SEED]   new game (the human moves first or second)
  //   ui state                       the position as the human sees it
  //   ui check MOVE                  is MOVE legal for the human, and what it scores
  //   ui move MOVE                   the human plays MOVE
  //   ui bot [SPEC]                  the engine plays its move (SPEC as for `player`)
  //   ui hint [SECS] [nodes=N]       the engine's analysis of the human's position (nodes=N: an
  //                                  endgame solved with N nodes, N more for the exact values
  //                                  shown: the same answer everywhere)
  //   ui infer [SECS]                what the opponent probably kept from its last play
  //   ui force MOVE                  MOVE for whoever is to move (replaying a saved game; also
  //                                  "phony MOVE" and "MOVE bonus N", as ui record gives them)
  //   ui phony MOVE                  the human's MOVE, with a word not in the lexicon, challenged off:
  //                                  a scoreless turn (tournament rules)
  //   ui bonus N                     an unsuccessful challenge of the last move: its player gains N
  //   ui lastwords                   the words the last move formed, each with whether it is a word
  //   ui seat 0|1                    whose view the state shows (two players at one screen)
  //   ui undo                        take back the last move, draws included
  //   ui gcg                         the game as a GCG record
  //   ui at N                        the board after the first N moves
  //   ui review N [SECS]             move N judged with what its player could see then
  //   ui judge N MOVE [SECS]         any MOVE in that position judged the same way (SECS 0: checked only)
  //   ui moves [K]                   the K best moves for the player to move, by static evaluation
  //   ui record                      every move exactly (for saving; not for display)
  //   ui rewind N                    back to the position before move N, same draws ahead
  //   ui import FILE.gcg             a game record, for review (racks as recorded)
  //   ui cgp CGP / ui cgpout         set / show a position (the opponent's rack left out)
  void cmd_ui(const std::vector<std::string>& args, const std::string& rest) {
    const std::string sub = args.empty() ? "state" : to_lower(args[0]);
    auto fail = [](const std::string& e) { std::cout << "{\"ok\":false,\"error\":" << json_str(e) << "}" << std::endl; };
    if (!lex.loaded()) return fail("no word list loaded");
    if (sub == "new") {
      bool first = (rng.next() & 1) != 0;
      for (size_t i = 1; i < args.size(); ++i) {
        if (args[i] == "first") first = true;
        else if (args[i] == "second") first = false;
        else rng.seed_with(std::strtoull(args[i].c_str(), nullptr, 10));
      }
      game.reset(rng);
      ui_human = first ? 0 : 1;
      ui_win = -1;
      ui_before.clear();
      ui_rng.clear();
    } else if (sub == "seat") {
      if (args.size() < 2 || (args[1] != "0" && args[1] != "1")) return fail("usage: ui seat 0|1");
      ui_human = args[1][0] - '0';
    } else if (sub == "record") {
      std::cout << "{\"ok\":true,\"moves\":[";
      Board b;
      for (size_t i = 0; i < game.events.size(); ++i) {
        const Move& m = game.events[i].move;
        std::cout << (i ? "," : "") << json_str(record_text(b, game.events[i]));
        if (m.type == MT_PLACE) b.place(lex, m);
      }
      std::cout << "]}" << std::endl;
      return;
    } else if (sub == "rewind") {
      const size_t n = args.size() > 1 ? (size_t)std::max(0, to_int(args[1])) : 0;
      if (n >= ui_before.size()) return fail("no such move");
      game = ui_before[n];
      rng = ui_rng[n];
      ui_before.resize(n);
      ui_rng.resize(n);
      ui_win = -1;
    } else if (sub == "import") {
      const std::string path = args.size() > 1 ? trim(rest.substr(args[0].size())) : "";
      std::vector<GcgEvent> ev, ev2;
      std::string err;
      Game whole;
      if (path.empty() || !load_gcg(path, lex, -1, rng, whole, ev, err)) return fail(err.empty() ? "usage: ui import FILE" : err);
      std::vector<Game> before;
      std::vector<Rng> rngs;
      std::vector<GameEvent> events;
      size_t real = 0;
      for (size_t k = 0; k < ev.size(); ++k) {
        if (ev[k].withdrawn || ev[k].move.type == 255) continue;
        ++real;
        Game g;
        if (!load_gcg(path, lex, (int)k, rng, g, ev2, err)) break;
        // The move as played on the board before it (the record's own text, re-parsed).
        GameEvent e;
        e.player = ev[k].player;
        e.rack_before = ev[k].rack;
        e.score_after = ev[k].total;
        if (ev[k].move.type == MT_PLACE) {
          std::string perr;
          if (!parse_move(g.board, ev[k].text, e.move, perr)) break;
          e.move.score = (i16)score_move(g.board, e.move);
        } else {
          e.move = ev[k].move;
        }
        // A play the next line withdraws was a phony challenged off: a scoreless turn, as a
        // game played here records it.
        if (e.move.type == MT_PLACE && k + 1 < ev.size() && ev[k + 1].withdrawn && ev[k + 1].player == ev[k].player) {
          e.phony = true;
          e.tried = e.move;
          e.move = Move();
          e.move.type = MT_PASS;
          e.score_after = ev[k + 1].total;
        }
        // A challenge bonus right after a play belongs to it (its player's total rises).
        if (e.move.type == MT_PLACE && k + 1 < ev.size() && ev[k + 1].move.type == 255 && ev[k + 1].player == ev[k].player &&
            starts_with(to_lower(ev[k + 1].text), "(challenge)") && ev[k + 1].total > ev[k].total)
          e.bonus = std::min(1000, ev[k + 1].total - ev[k].total);
        // Review judges a move from its player's rack, so only where the record gives that
        // rack, it is the one the position holds, and it holds what was played (an exchange
        // recorded as a count names no tiles).
        const bool by_count = e.move.type == MT_EXCHANGE && ev[k].text.size() > 5 && std::isdigit((unsigned char)ev[k].text[5]);
        e.judgeable = ev[k].rack_known && g.rack[e.player] == ev[k].rack && ev[k].rack.contains(e.move.used()) && !by_count;
        events.push_back(e);
        before.push_back(g);
        rngs.push_back(rng);
      }
      if (real == 0) return fail("the record has no moves");
      if (events.size() < real) return fail(fmt("move %zu of the record could not be read", events.size() + 1));
      // Words are not checked (a record may hold an unchallenged phony), tile counts are.
      {
        int count[NLET] = {};
        const Rack full = Rack::full_distribution();
        for (int sq = 0; sq < NSQ; ++sq)
          if (whole.board.sq[sq] && ++count[tile_rack_code(whole.board.sq[sq])] > full.c[tile_rack_code(whole.board.sq[sq])])
            return fail(std::string("impossible record: more ") +
                        (tile_rack_code(whole.board.sq[sq]) == BLANK ? std::string("blanks")
                                                                     : std::string(1, tile_char(whole.board.sq[sq] & 31))) +
                        " on the board than the set holds");
      }
      game = whole;
      game.events = events;
      ui_human = 0;
      ui_win = -1;
      // Review needs the position before every move; without it, the record is shown only.
      const bool aligned = before.size() == game.events.size();
      ui_before = aligned ? before : std::vector<Game>();
      ui_rng = aligned ? rngs : std::vector<Rng>();
    } else if (sub == "cgp") {
      std::string err;
      Game g;
      if (!from_cgp(trim(rest.substr(args[0].size())), lex, g, rng, err)) return fail(err);
      game = g;
      ui_human = game.turn;
      ui_win = -1;
      ui_before.clear();
      ui_rng.clear();
    } else if (sub == "cgpout") {
      std::cout << "{\"ok\":true,\"cgp\":" << json_str(to_cgp(game, lex.name, true)) << "}" << std::endl;
      return;
    } else if (sub == "undo") {
      if (ui_before.empty()) return fail("nothing to take back");
      game = ui_before.back();
      rng = ui_rng.back();
      ui_before.pop_back();
      ui_rng.pop_back();
      ui_win = -1;
    } else if (sub == "gcg") {
      std::cout << "{\"ok\":true,\"gcg\":" << json_str(gcg_text(game, lex.name, ui_human == 0 ? "you" : "tilefish",
                                                                ui_human == 0 ? "tilefish" : "you"))
                << "}" << std::endl;
      return;
    } else if (sub == "at") {
      const size_t n = args.size() > 1 ? (size_t)std::max(0, to_int(args[1])) : game.events.size();
      const Board& b = n < ui_before.size() ? ui_before[n].board : game.board;
      std::cout << "{\"ok\":true,\"board\":" << board_json(b) << "}" << std::endl;
      return;
    } else if (sub == "review") {
      const size_t n = args.size() > 1 ? (size_t)std::max(0, to_int(args[1])) : 0;
      if (n >= ui_before.size() || n >= game.events.size()) return fail("no such move");
      const double secs = args.size() > 2 ? std::max(0.1, to_num(args[2])) : 1.0;
      const Position P = Position::from_game(ui_before[n]);  // the mover's view at that moment
      Move actual = game.events[n].move;
      if (!game.events[n].judgeable || !P.rack.contains(actual.used()))
        return fail("the record does not give the rack this move was played from");
      if (actual.type == MT_PLACE) actual.score = (i16)score_move(P.board, actual);
      ReviewVerdict v;
      if (!review_position(P, actual, secs, v)) return fail("no verdict for this move");
      std::cout << review_json(n, P, actual, v) << std::endl;
      return;
    } else if (sub == "judge") {
      // ui judge N MOVE [SECS]: any move for the player before move N, judged as review does;
      // SECS 0 only checks it (legal? score? the words it forms).
      const size_t n = args.size() > 1 ? (size_t)std::max(0, to_int(args[1])) : 0;
      if (n >= ui_before.size()) return fail("no such move");
      std::string text = trim(rest.substr(args[0].size()));
      text = trim(text.substr(args[1].size()));
      double secs = 1.0;
      const size_t sp = text.find_last_of(' ');
      if (sp != std::string::npos) {
        const std::string tail = text.substr(sp + 1);
        char* end = nullptr;
        const double d = std::strtod(tail.c_str(), &end);
        if (end && *end == 0 && !tail.empty() && (std::isdigit((unsigned char)tail[0]) || tail[0] == '.')) {
          secs = d;
          text = trim(text.substr(0, sp));
        }
      }
      const Game& g = ui_before[n];
      Move m;
      std::string err;
      std::vector<std::string> words;
      const bool ok = move_ok_in(g, text, m, err, &words);
      if (!ok || secs <= 0) {
        std::cout << "{\"ok\":" << (ok ? "true" : "false") << ",\"score\":" << (ok && m.type == MT_PLACE ? m.score : 0)
                  << ",\"error\":" << json_str(err) << ",\"words\":" << words_json(words) << "}" << std::endl;
        return;
      }
      const Position P = Position::from_game(g);
      ReviewVerdict v;
      if (!review_position(P, m, std::max(0.1, secs), v)) return fail("no verdict for this move");
      std::cout << review_json(n, P, m, v) << std::endl;
      return;
    } else if (sub == "moves") {
      // ui moves [N]: the player to move's N best moves by static evaluation (weaker players
      // in the page choose among them).
      if (game.over) return fail("the game is over");
      const int k = args.size() > 1 ? std::max(1, to_int(args[1])) : 50;
      const Position P = Position::from_game(game);
      const std::vector<Move> ms = eng().simulator().candidates(P, k);
      std::cout << "{\"ok\":true,\"moves\":[";
      for (size_t i = 0; i < ms.size(); ++i)
        std::cout << (i ? "," : "") << "{\"move\":" << json_str(move_str(P.board, ms[i])) << ",\"score\":"
                  << (ms[i].type == MT_PLACE ? ms[i].score : 0) << ",\"tiles\":" << (ms[i].type == MT_PLACE ? (int)ms[i].ntiles : 0)
                  << ",\"equity\":" << json_num(ms[i].equity, 2) << "}";
      std::cout << "]}" << std::endl;
      return;
    } else if (sub == "bonus") {
      // An unsuccessful challenge of the last move: its player gains N points (tournament
      // rules give 5 or 10 a word challenged).  Kept with that move, so a take-back of the
      // move takes it back too.
      const int n = args.size() > 1 ? to_int(args[1]) : -1;
      if (args.size() != 2 || n < 1 || n > 1000 || args[1].find_first_not_of("0123456789") != std::string::npos)
        return fail("usage: ui bonus N (1 to 1000)");
      if (game.events.empty()) return fail("there is no move to have challenged");
      GameEvent& e = game.events.back();
      if (e.move.type != MT_PLACE) return fail("only a play of tiles can be challenged");
      e.bonus += n;
      game.score[e.player] += n;
    } else if (sub == "lastwords") {
      // The words the last move formed, each with whether the lexicon has it: what a
      // challenge of that move would check.
      if (game.events.empty() || game.events.back().move.type != MT_PLACE || ui_before.size() != game.events.size())
        return fail("the last move made no words");
      std::string err;
      std::vector<std::string> words;
      validate_move(lex, ui_before.back().board, game.events.back().move, err, &words);
      std::cout << "{\"ok\":true,\"words\":" << words_json(words) << "}" << std::endl;
      return;
    } else if (sub == "phony" || (sub == "force" && args.size() > 1 && to_lower(args[1]) == "phony")) {
      // A play with a word not in the lexicon, challenged off: it scores nothing, the tiles
      // go back to the rack, and the turn passes (a scoreless turn, as the rules count it).
      if (game.over) return fail("the game is over");
      if (sub == "phony" && game.turn != ui_human) return fail("it is not your turn");
      std::string text = trim(rest.substr(args[0].size()));
      if (sub == "force") text = trim(text.substr(args[1].size()));
      Move tried;
      std::string err;
      if (!phony_ok_in(game, text, tried, err)) return fail(err);
      Move pass;
      pass.type = MT_PASS;
      ui_apply(pass);
      game.events.back().phony = true;
      game.events.back().tried = tried;
    } else if (sub == "move" || sub == "check" || sub == "force") {
      if (game.over) return fail("the game is over");
      if (sub != "force" && game.turn != ui_human) return fail("it is not your turn");
      Move m;
      std::string err;
      std::vector<std::string> words;
      std::string text = trim(rest.substr(args[0].size()));
      // A replayed move may carry the bonus an unsuccessful challenge of it gave (ui record).
      int bonus = 0;
      if (sub == "force" && args.size() == 5 && to_lower(args[3]) == "bonus") {
        bonus = to_int(args[4]);
        if (bonus < 1 || bonus > 1000 || args[4].find_first_not_of("0123456789") != std::string::npos) return fail("bad bonus");
        text = args[1] + " " + args[2];
      }
      const bool legal = human_move_ok(text, m, err, &words);
      if (sub == "check") {  // the words formed come back whether or not they are all valid
        std::cout << "{\"ok\":" << (legal ? "true" : "false") << ",\"score\":" << (legal && m.type == MT_PLACE ? m.score : 0)
                  << ",\"error\":" << json_str(err) << ",\"words\":" << words_json(words) << "}" << std::endl;
        return;
      }
      if (!legal) return fail(err);
      if (bonus && m.type != MT_PLACE) return fail("only a play of tiles can be challenged");
      ui_apply(m);
      if (bonus) {
        game.events.back().bonus = bonus;
        game.score[game.events.back().player] += bonus;
      }
    } else if (sub == "bot") {
      if (game.over) return fail("the game is over");
      if (game.turn == ui_human) return fail("it is your turn");
      EngineConfig ec = cfg;
      std::string err;
      if (args.size() > 1 && !EngineConfig::parse(args[1], ec, err)) return fail(err);
      ec.threads = ec.sim.threads = threads;
      const Position P = Position::from_game(game);
      const Decision D = eng().choose(P, ec, false);
      for (const auto& r : D.rows)
        if (r.move.same_as(D.move) && std::isfinite(r.win)) ui_win = 1.0 - r.win;
      ui_apply(D.move);
    } else if (sub == "hint") {
      if (game.over || game.turn != ui_human) return fail("a hint needs your turn");
      const double secs = args.size() > 1 ? std::max(0.1, to_num(args[1])) : 2.0;
      // nodes=N (an endgame): the solve has a budget of N nodes instead of seconds, and the
      // exact values shown share N more, so the answer is the same on every device (the
      // daily endgame).
      const long nodes = args.size() > 2 && starts_with(args[2], "nodes=") ? std::clamp(std::strtol(args[2].c_str() + 6, nullptr, 10), 0L, 1000000000L) : 0;
      EngineConfig c = cfg;
      c.threads = c.sim.threads = threads;
      c.sim.time_limit = c.endgame_time = c.peg_time = secs;
      c.halve_up_to = c.deep_from = c.out_from = 0;  // a hint shows the values of several moves, not only the best one
      c.endgame_nodes = nodes;
      const Position P = Position::from_game(game);
      c.margins = Engine::tries_all(P, c);  // so that the page can say which moves are level
      Decision D = eng().choose(P, c, false);
      if (D.exact && P.bag_n == 0 && D.rows.size() > 1) {  // exact values for the rows shown
        std::vector<std::pair<Move, int>> rows;
        for (const auto& r : D.rows) rows.push_back({r.move, (int)std::lround(r.value)});
        refine_endgame(P, rows, secs, nullptr, 0, nodes);
        D.rows.clear();
        for (const auto& r : rows) {
          DecisionRow row;
          row.move = r.first;
          row.value = r.second;
          const int f = P.spread() + r.second;
          row.win = f > 0 ? 1.0 : (f == 0 ? 0.5 : 0.0);
          D.rows.push_back(row);
        }
      }
      std::cout << "{\"ok\":true,\"hint\":" << decision_json(P, D) << "}" << std::endl;
      return;
    } else if (sub == "infer") {
      // What the opponent probably kept from its last play, by the same inference the
      // simulation uses (racks with which that play was a good choice are likelier): the
      // likeliest leaves and each tile's chance of being among the tiles kept.
      if (game.over || game.turn != ui_human) return fail("an estimate needs your turn");
      const double secs = args.size() > 1 ? std::max(0.1, to_num(args[1])) : 1.0;
      const Position P = Position::from_game(game);
      InferenceParams ip = cfg.inf;
      ip.time_limit = secs;
      const OppModel M = eng().inference().infer(P, ip);
      if (M.empty()) return fail("there is nothing to infer from the opponent's last move");
      std::map<std::string, double> by_leave;
      double letter[NLET] = {0}, prev = 0;
      const double total = M.cum.back();
      for (size_t i = 0; i < M.leaves.size(); ++i) {
        const double w = M.cum[i] - prev;
        prev = M.cum[i];
        by_leave[M.leaves[i].str()] += w;
        for (int L = 0; L < NLET; ++L)
          if (M.leaves[i].c[L]) letter[L] += w;
      }
      std::vector<std::pair<double, std::string>> top;
      for (const auto& kv : by_leave) top.push_back({kv.second / total, kv.first});
      std::stable_sort(top.begin(), top.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
      std::vector<std::pair<double, int>> tiles;
      for (int L = 0; L < NLET; ++L)
        if (letter[L] > 0) tiles.push_back({letter[L] / total, L});
      std::stable_sort(tiles.begin(), tiles.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
      // Each tile's chance before the play is taken into account: kept tiles drawn at
      // random from the tiles unseen then (as the inference's own prior).
      Rack avail = unseen_from(P.board_before_opp, P.rack);
      avail.sub_all(P.opp_last.used());
      const int kept = RACK_SIZE - P.opp_last.used().n;
      auto chance = [&](int L) {  // 1 - C(n - c, k) / C(n, k)
        double none = 1;
        for (int i = 0; i < kept; ++i) none *= (double)(avail.n - avail.c[L] - i) / (double)(avail.n - i);
        return 1 - std::max(0.0, none);
      };
      std::cout << "{\"ok\":true,\"move\":" << json_str(move_str(P.board_before_opp, P.opp_last))
                << ",\"kept\":" << kept << ",\"leaves\":[";
      for (size_t i = 0; i < top.size() && i < 8; ++i)
        std::cout << (i ? "," : "") << "{\"leave\":" << json_str(top[i].second) << ",\"p\":" << json_num(top[i].first, 4) << "}";
      std::cout << "],\"tiles\":[";
      for (size_t i = 0; i < tiles.size(); ++i)
        std::cout << (i ? "," : "") << "{\"tile\":" << json_str(std::string(1, rack_char(tiles[i].second))) << ",\"p\":" << json_num(tiles[i].first, 4)
                  << ",\"base\":" << json_num(chance(tiles[i].second), 4) << "}";
      std::cout << "],\"racks\":" << by_leave.size() << "}" << std::endl;
      return;
    } else if (sub != "state") {
      return fail("unknown ui command: " + sub);
    }
    std::cout << "{\"ok\":true,\"state\":" << ui_state() << "}" << std::endl;
  }

  // Makes the tiles in `want` the rack of the player to move (analysis helper).
  bool set_rack(const Rack& want, std::string& err) {
    const int p = game.turn;
    Rack pool = game.bag;
    pool.add_all(game.rack[p]);
    pool.add_all(game.rack[1 - p]);
    if (!pool.contains(want)) {
      err = "those tiles are not all unseen";
      return false;
    }
    game.bag.add_all(game.rack[p]);
    game.rack[p].clear();
    // Take from the bag first, then from the opponent (who redraws).
    Rack need = want;
    for (int L = 0; L < NLET; ++L) {
      const int from_bag = std::min<int>(need.c[L], game.bag.c[L]);
      game.bag.sub(L, from_bag);
      need.sub(L, from_bag);
    }
    for (int L = 0; L < NLET; ++L)
      if (need.c[L]) {
        game.rack[1 - p].sub(L, need.c[L]);
        need.sub(L, need.c[L]);
      }
    game.rack[p] = want;
    fill_rack(game.rack[1 - p], game.bag, rng);
    return true;
  }

  void cmd_move(const std::string& text) {
    if (!need_lex()) return;
    if (game.over) {
      std::cout << "The game is over.\n";
      return;
    }
    Move m;
    std::string err;
    if (!parse_move(game.board, text, m, err)) {
      std::cout << "error: " << err << "\n";
      return;
    }
    if (m.type == MT_PLACE) {
      std::vector<std::string> words;
      if (!validate_move(lex, game.board, m, err, &words)) {
        std::cout << "error: " << err << "\n";
        return;
      }
      m.score = (i16)score_move(game.board, m);
    }
    const Rack need = m.used();
    if (!game.rack[game.turn].contains(need)) {
      // Tracking a real game: make the rack consistent with the move if possible.
      Rack want = game.rack[game.turn];
      Rack add = need;
      for (int L = 0; L < NLET; ++L) add.c[L] = (int8_t)std::max(0, need.c[L] - want.c[L]);
      add.n = 0;
      for (int L = 0; L < NLET; ++L) add.n += add.c[L];
      // drop random other tiles to make room
      Rack keep = want;
      while (keep.n + add.n > RACK_SIZE) {
        for (int L = NLET - 1; L >= 0; --L)
          if (keep.c[L] > need.c[L]) {
            keep.sub(L);
            break;
          }
      }
      keep.add_all(add);
      if (!set_rack(keep, err)) {
        std::cout << "error: the tiles for this move are not available: " << err << "\n";
        return;
      }
    }
    std::cout << "P" << game.turn + 1 << " plays " << move_str(game.board, m)
              << (m.type == MT_PLACE ? fmt(" for %d", m.score) : "") << "\n";
    game.apply(lex, m, rng);
  }

  void cmd_play(const std::vector<std::string>& args) {
    if (!need_lex()) return;
    EngineConfig ec = cfg;
    bool human_first = (rng.next() & 1) != 0;
    for (const auto& a : args) {
      if (a == "first") human_first = true;
      else if (a == "second") human_first = false;
      else {
        std::string err;
        if (!EngineConfig::parse(a, ec, err)) {
          std::cout << "error: " << err << "\n";
          return;
        }
      }
    }
    ec.threads = threads;
    ec.sim.threads = threads;
    game.reset(rng);
    const int human = human_first ? 0 : 1;
    std::cout << "New game against Tilefish (" << ec.name << "). You are player " << human + 1
              << (human_first ? " and move first.\n" : " and move second.\n");
    std::cout << "Enter moves like  8D WORD  (across),  D8 WORD  (down),  exch QVU,  pass.\n"
                 "Lower case = blank.  Other commands: hint, unseen, board, resign.\n";
    std::string last;
    while (!game.over) {
      if (game.turn == human) {
        std::cout << "\n" << game.board.ascii(color);
        std::cout << fmt("You %d - %d Tilefish   Bag %d   %s\n", game.score[human], game.score[1 - human], game.bag.n,
                         last.c_str());
        std::cout << "Your rack: " << game.rack[human].str() << "\nyour move> " << std::flush;
        std::string line;
        if (!std::getline(std::cin, line)) return;
        line = trim(line);
        if (line.empty()) continue;
        const std::string low = to_lower(line);
        if (low == "quit" || low == "resign") {
          std::cout << "You resigned.\n";
          return;
        }
        if (low == "board") continue;
        if (low == "unseen") {
          Rack u = unseen_from(game.board, game.rack[human]);
          std::cout << "Unseen (" << u.n << "): " << u.str() << "\n";
          continue;
        }
        if (low == "hint") {
          cmd_go(std::min(5.0, ec.sim.time_limit), false);
          continue;
        }
        Move m;
        std::string err;
        if (!human_move_ok(line, m, err)) {
          std::cout << "Not accepted: " << err << "\n";
          continue;
        }
        // Feedback: how does the static evaluator rank the move?
        {
          Position P = Position::from_game(game);
          MoveGen gen(&lex, &leaves);
          std::vector<Move> mv;
          gen.generate_all(P.board, P.rack, Simulator::ctx_for(P), mv);
          sort_by_equity(mv);
          int rank = 0;
          for (size_t i = 0; i < mv.size(); ++i)
            if (mv[i].same_as(m)) {
              rank = (int)i + 1;
              break;
            }
          if (!mv.empty() && rank != 1)
            std::cout << fmt("  (static rank %d of %zu; top static move was %s)\n", rank, mv.size(),
                             move_str(P.board, mv[0]).c_str());
        }
        last = "You played " + move_str(game.board, m) + (m.type == MT_PLACE ? fmt(" for %d", m.score) : "");
        game.apply(lex, m, rng);
      } else {
        std::cout << "\nTilefish is thinking..." << std::flush;
        Position P = Position::from_game(game);
        Decision D = eng().choose(P, ec, false);
        std::cout << "\r";
        const std::string ms = move_str(game.board, D.move);
        last = "Tilefish played " + ms + (D.move.type == MT_PLACE ? fmt(" for %d", D.move.score) : "") + " [" + D.method + "]";
        std::cout << last << "\n";
        game.apply(lex, D.move, rng);
      }
    }
    std::cout << "\n" << game.board.ascii(color);
    std::cout << fmt("Final score: You %d - %d Tilefish.  %s\n", game.score[human], game.score[1 - human],
                     game.score[human] > game.score[1 - human]
                         ? "You win! Well played."
                         : (game.score[human] == game.score[1 - human] ? "A tie!" : "Tilefish wins."));
    std::cout << "Tilefish's last rack: " << game.rack[1 - human].str() << "\n";
  }

  void cmd_autoplay(const std::vector<std::string>& a) {
    if (!need_lex()) return;
    if (a.size() < 3) {
      std::cout << "usage: autoplay N PLAYER_A PLAYER_B [threads=T] [seed=S]\n";
      return;
    }
    const int n = std::max(1, to_int(a[0]));
    EngineConfig ca, cb;
    std::string err;
    if (!EngineConfig::parse(a[1], ca, err) || !EngineConfig::parse(a[2], cb, err)) {
      std::cout << "error: " << err << "\n";
      return;
    }
    if (ca.asks_net() || cb.asks_net()) {
      std::cout << "error: these matches do not load nets; play nnblend and nnprior with tools/referee.py\n";
      return;
    }
    int th = threads;
    u64 seed = time_seed();
    for (size_t i = 3; i < a.size(); ++i) {
      auto kv = parse_kv(a[i]);
      if (kv.count("threads")) th = to_int(kv["threads"], 1, MAX_THREADS);
      if (kv.count("seed")) seed = std::strtoull(kv["seed"].c_str(), nullptr, 10);
    }
    // Parallel games: each engine searches single-threaded.
    ca.threads = cb.threads = 1;
    ca.sim.threads = cb.sim.threads = 1;
    std::cout << "Match: " << ca.name << " vs " << cb.name << ", " << n << " games on " << th << " thread(s)...\n";
    const MatchResult R = run_match(lex, leaves, wm, ca, cb, n, th, seed, true);
    std::cout << R.summary(ca.name, cb.name) << "\n";
  }

  void cmd_train(const std::vector<std::string>& a) {
    if (!need_lex()) return;
    TrainParams tp;
    tp.threads = threads;
    tp.out = lex.name.empty() ? "trained" : lex.name;
    for (const auto& s : a) {
      auto kv = parse_kv(s);
      for (auto& p : kv) {
        if (p.first == "games") tp.games = to_int(p.second);
        else if (p.first == "gens") tp.generations = to_int(p.second);
        else if (p.first == "threads") tp.threads = to_int(p.second, 1, MAX_THREADS);
        else if (p.first == "out") tp.out = p.second;
        else if (p.first == "shrink") tp.shrink = to_num(p.second);
        else if (p.first == "leaves") tp.learn_leaves = to_int(p.second) != 0;
        else if (p.first == "seed") tp.seed = std::strtoull(p.second.c_str(), nullptr, 10);
        else if (p.first == "fresh") {
          leaves.init_default();
          wm.set_default();
        }
      }
    }
    train(lex, leaves, wm, tp, std::cout);
    engine.reset();
    leaves_src = tp.out + ".leaves";
    win_src = tp.out + ".win";
  }


  // Game review: for every move of a game record with a known rack, compare the move
  // played with the engine's choice (win-probability and spread lost).
  // How good was `actual` in position P, from the mover's point of view (only what they
  // could see)?  Exact in the endgame, the one-tile solver with one tile in the bag,
  // simulation (with `actual` among the candidates) otherwise.  False: no verdict.
  struct ReviewAlt {
    std::string move;
    int score;
    double win, value;
    bool settled = true;  // false: dropped early by a simulation, so its numbers are rough
  };
  struct ReviewVerdict {
    Move best;
    double win_loss = 0, eq_loss = 0, best_win = 0.5;
    double win_err = NAN;  // a simulation's 95% margin of error of win_loss
    std::string method;
    bool exact = false;
    std::vector<ReviewAlt> alts;
    // The played move's own estimate, and the highest-scoring move that was evaluated
    // (the page's review tells a move that gave up points for position from one that
    // simply scored less).
    double played_win = NAN, played_value = NAN;
    bool has_top = false;
    ReviewAlt top;
    // Endgames: the best line from the position, and the line after the move played.
    std::vector<std::string> line, played_line;
  };
  // A solved endgame proves only its best move's value: the other root moves keep the
  // bounds the search stopped at.  For the moves a page shows (`ui hint`, `ui review`),
  // this solves the position after the move, so its value is exact too.  The engine's own
  // choice of move never calls it.  False if that solve did not finish in `secs`.
  bool endgame_value_after(const Position& P, const Move& m, double secs, int& value, long nodes = 0, long* used = nullptr) {
    if (used) *used = 0;
    if (m.type == MT_PLACE && m.ntiles == P.rack.n) {
      value = m.score + 2 * P.unseen.face();
      return true;
    }
    Board nb = P.board;
    if (m.type == MT_PLACE) nb.place(lex, m);
    Rack mine = P.rack;
    if (m.type == MT_PLACE) mine.sub_all(m.used());
    EndgameParams ep;
    ep.time_limit = secs;
    ep.threads = threads;
    if (nodes > 0) {
      ep.max_nodes = nodes;
      ep.tt_bits = FIXED_TT_BITS;
    }
    const EndgameResult ea = eng().endgame().solve(nb, P.unseen, mine, (m.type == MT_PLACE && m.score) ? 0 : P.zeros + 1, ep);
    value = (m.type == MT_PLACE ? m.score : 0) - ea.value;
    if (used) *used = ea.nodes;
    return ea.solved;
  }
  // Exact values for the root moves of a solved endgame that a page shows: rows[0] is the
  // proven best; the next four, and the highest-scoring play (each of them, when several
  // score the most), are made exact, within `secs`.  A value not yet made exact is an upper
  // bound (the search failed low on it), so refining the highest such value and sorting
  // again finds the true next four.
  // Rows end best first; `known` is a move whose exact value is already known.  With
  // `nodes`, the solves share that budget in nodes instead, and there is no clock.
  void refine_endgame(const Position& P, std::vector<std::pair<Move, int>>& rows, double secs, const Move* known = nullptr,
                      int known_value = 0, long nodes = 0) {
    if (rows.size() < 2) return;
    std::vector<char> exact(rows.size(), 0);
    exact[0] = 1;
    const double until = now_s() + secs;
    long left = nodes;
    auto refine = [&](size_t r) {
      int ev;
      long used = 0;
      if (known && rows[r].first.same_as(*known)) ev = known_value;
      else if (nodes ? left <= 0 : now_s() >= until) return false;
      else {
        const bool ok = endgame_value_after(P, rows[r].first, std::max(0.05, until - now_s()), ev, nodes ? left : 0, &used);
        left -= used;
        if (!ok) return false;
      }
      rows[r].second = ev;
      exact[r] = 1;
      return true;
    };
    int top_score = -1;
    for (const auto& row : rows)
      if (row.first.type == MT_PLACE) top_score = std::max(top_score, (int)row.first.score);
    for (size_t r = 1; r < rows.size(); ++r)
      if (rows[r].first.type == MT_PLACE && rows[r].first.score == top_score && !refine(r)) break;
    for (;;) {
      std::vector<size_t> idx(rows.size() - 1);
      std::iota(idx.begin(), idx.end(), 1);
      std::stable_sort(idx.begin(), idx.end(), [&](size_t a, size_t b) { return rows[a].second > rows[b].second; });
      std::vector<std::pair<Move, int>> nr{rows[0]};
      std::vector<char> ne{1};
      for (size_t i : idx) {
        nr.push_back(rows[i]);
        ne.push_back(exact[i]);
      }
      rows.swap(nr);
      exact.swap(ne);
      size_t r = 1;
      while (r < rows.size() && r < 5 && exact[r]) ++r;
      if (r >= rows.size() || r >= 5 || !refine(r)) break;
    }
  }
  bool review_position(const Position& P, Move actual, double secs, ReviewVerdict& v) {
    MoveGen gen(&lex, &leaves);
    const EvalCtx ctx = Simulator::ctx_for(P);
    actual.equity = gen.equity_of(actual, P.rack, ctx);
    Move best;
    double win_loss = 0, eq_loss = 0;
    double best_win = 0.5;  // win probability of the player to move with best play
    if (P.bag_n == 0) {
      // exact: solve before the move, and after the actual move
      EndgameParams ep;
      ep.time_limit = secs;
      ep.threads = threads;
      const EndgameResult er = eng().endgame().solve(P.board, P.rack, P.unseen, P.zeros, ep);
      best = er.best;
      v.line = line_str(lex, P.board, er.pv);
      v.played_line = {move_str(P.board, actual)};
      int va;
      if (actual.type == MT_PLACE && actual.ntiles == P.rack.n) {
        va = actual.score + 2 * P.unseen.face();
      } else {
        Board nb = P.board;
        if (actual.type == MT_PLACE) nb.place(lex, actual);
        Rack mine = P.rack;
        if (actual.type == MT_PLACE) mine.sub_all(actual.used());
        const EndgameResult ea = eng().endgame().solve(nb, P.unseen, mine, (actual.type == MT_PLACE && actual.score) ? 0 : P.zeros + 1, ep);
        va = (actual.type == MT_PLACE ? actual.score : 0) - ea.value;
        for (const auto& m : line_str(lex, nb, ea.pv)) v.played_line.push_back(m);
      }
      eq_loss = std::max(0, er.value - va);
      v.method = er.solved ? "endgame (solved)" : "endgame (best found)";
      v.exact = er.solved;
    v.method = er.solved ? "endgame (solved)" : "endgame (best found)";
    v.exact = er.solved;
      auto res = [&](int v) { const int f = P.spread() + v; return f > 0 ? 1.0 : (f == 0 ? 0.5 : 0.0); };
      win_loss = std::max(0.0, res(er.value) - res(va));
      best_win = res(er.value);
      v.played_win = res(va);
      v.played_value = va;
      std::vector<std::pair<Move, int>> root = er.root;
      std::stable_sort(root.begin(), root.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
      if (er.solved) refine_endgame(P, root, secs, &actual, va);  // exact values for the moves shown
      for (size_t r = 0; r < root.size() && r < 5; ++r)
        v.alts.push_back({move_str(P.board, root[r].first), root[r].first.type == MT_PLACE ? root[r].first.score : 0,
                          res(root[r].second), (double)root[r].second});
      for (const auto& r : root)
        if (r.first.type == MT_PLACE && (!v.has_top || r.first.score > v.top.score)) {
          v.has_top = true;
          v.top = {move_str(P.board, r.first), r.first.score, res(r.second), (double)r.second};
        }
    } else if (P.bag_n == 1) {
      const PegResult pr = eng().preendgame().solve(P, cfg.peg_candidates, secs, threads, false, &actual);
      if (pr.rows.empty()) return false;
      best = pr.rows[0].move;
      best_win = pr.rows[0].win;
      v.method = "pre-endgame";
      for (size_t r = 0; r < pr.rows.size() && r < 5; ++r)
        v.alts.push_back({move_str(P.board, pr.rows[r].move), pr.rows[r].move.type == MT_PLACE ? pr.rows[r].move.score : 0,
                          pr.rows[r].win, pr.rows[r].spread});
      bool found = false;
      for (const auto& r : pr.rows) {
        if (r.move.same_as(actual)) {
          found = true;
          win_loss = std::max(0.0, pr.rows[0].win - r.win);
          eq_loss = std::max(0.0, pr.rows[0].spread - r.spread);
          v.played_win = r.win;
          v.played_value = r.spread;
        }
        if (r.move.type == MT_PLACE && (!v.has_top || r.move.score > v.top.score)) {
          v.has_top = true;
          v.top = {move_str(P.board, r.move), r.move.score, r.win, r.spread};
        }
      }
      if (!found && actual.type == MT_PLACE) return false;  // not evaluated in time: no verdict
    } else {
      std::vector<DecisionRow> rows;
      if (Engine::tries_all(P, cfg)) {  // the search the champion plays by: all legal moves, and as much time for the one played as for the best
        EngineConfig c = cfg;
        c.threads = c.sim.threads = threads;
        c.sim.time_limit = secs;
        c.inference = false;
        c.margins = true;
        c.asked = {actual};
        const Decision D = eng().choose(P, c);
        if (std::isfinite(D.rows[0].win)) rows = D.rows;
        v.method = D.method;
      }
      if (rows.empty()) {
        Simulator& sim = eng().simulator();
        std::vector<Move> cands = sim.candidates(P, cfg.sim.max_candidates);
        bool found = false;
        for (const auto& m : cands) found |= m.same_as(actual);
        if (!found) cands.push_back(actual);
        SimParams sp = cfg.sim;
        sp.threads = threads;
        sp.time_limit = secs;
        rows = sim_rows(sim.run(P, cands, sp), true);
        v.method = "simulation";
        for (DecisionRow& r : rows)
          if (r.iterations < 1) r.win = r.value = 0;
      }
      if (rows.empty()) return false;
      best = rows[0].move;
      best_win = rows[0].win;
      for (size_t r = 0; r < rows.size() && r < 5; ++r)
        v.alts.push_back({move_str(P.board, rows[r].move), rows[r].move.type == MT_PLACE ? rows[r].move.score : 0, rows[r].win, rows[r].value,
                          !rows[r].pruned});
      for (const auto& r : rows) {
        if (r.move.same_as(actual)) {
          win_loss = std::max(0.0, rows[0].win - r.win);
          v.win_err = r.gap_err;
          eq_loss = std::max(0.0, rows[0].value - r.value);
          v.played_win = r.win;
          v.played_value = r.value;
        }
        if (r.move.type == MT_PLACE && (!v.has_top || r.move.score > v.top.score)) {
          v.has_top = true;
          v.top = {move_str(P.board, r.move), r.move.score, r.win, r.value};
        }
      }
    }
    v.best = best;
    if (best.same_as(actual)) win_loss = eq_loss = 0;
    v.win_loss = win_loss;
    v.eq_loss = eq_loss;
    v.best_win = best_win;
    return true;
  }

  // A verdict as one line of JSON (`ui review`, `ui judge`).
  std::string review_json(size_t n, const Position& P, const Move& actual, const ReviewVerdict& v) {
    const bool same = v.best.same_as(actual);
    std::ostringstream o;
    o << "{\"ok\":true,\"n\":" << n << ",\"rack\":" << json_str(P.rack.str())
      << ",\"played\":" << json_str(move_str(P.board, actual)) << ",\"best\":" << json_str(move_str(P.board, v.best))
      << ",\"same\":" << (same ? "true" : "false") << ",\"winLoss\":" << json_num(v.win_loss, 4)
      << (std::isnan(v.win_err) ? "" : ",\"winMargin\":" + json_num(v.win_err, 4)) << ",\"valueLoss\":" << json_num(v.eq_loss, 2)
      << ",\"bestWin\":" << json_num(v.best_win, 4)
      << ",\"method\":" << json_str(v.method) << ",\"exact\":" << (v.exact ? "true" : "false")
      << ",\"bestScore\":" << (v.best.type == MT_PLACE ? v.best.score : 0)
      << ",\"playedScore\":" << (actual.type == MT_PLACE ? actual.score : 0)
      << ",\"playedWin\":" << json_num(v.played_win, 4) << ",\"playedValue\":" << json_num(v.played_value, 2);
    if (v.has_top)
      o << ",\"top\":{\"move\":" << json_str(v.top.move) << ",\"score\":" << v.top.score
        << ",\"win\":" << json_num(v.top.win, 4) << ",\"value\":" << json_num(v.top.value, 2) << "}";
    o << ",\"alts\":[";
    for (size_t k = 0; k < v.alts.size(); ++k)
      o << (k ? "," : "") << "{\"move\":" << json_str(v.alts[k].move) << ",\"score\":" << v.alts[k].score
        << ",\"win\":" << json_num(v.alts[k].win, 4) << ",\"value\":" << json_num(v.alts[k].value, 2) << "}";
    o << ']';
    for (const auto* L : {&v.line, &v.played_line}) {
      if (L->empty()) continue;
      o << (L == &v.line ? ",\"line\":[" : ",\"playedLine\":[");
      for (size_t i = 0; i < L->size(); ++i) o << (i ? "," : "") << json_str((*L)[i]);
      o << ']';
    }
    o << '}';
    return o.str();
  }

  void cmd_review(const std::vector<std::string>& a) {
    if (!need_lex()) return;
    if (a.empty()) {
      std::cout << "usage: review FILE.gcg [SECONDS_PER_MOVE]\n";
      return;
    }
    const std::string path = a[0];
    const double secs = a.size() > 1 ? std::max(0.1, to_num(a[1])) : 3.0;
    std::vector<GcgEvent> ev;
    std::string err;
    Game tmp;
    if (!load_gcg(path, lex, -1, rng, tmp, ev, err)) {
      std::cout << "error: " << err << "\n";
      return;
    }
    std::cout << fmt("Reviewing %s: %zu lines, %.1fs per move, %d thread(s)\n", path.c_str(), ev.size(), secs, threads);
    std::cout << "  #  P  rack      played                     score  engine prefers              win% lost (+/-)  spread lost  P1 win%\n";
    // The moves that cost most, beyond the margin of error: what a player will want to look at again.
    struct Costly {
      double loss;
      std::string text;
    };
    std::vector<Costly> costly;
    double lost_win[2] = {0, 0}, lost_eq[2] = {0, 0};
    int moves[2] = {0, 0}, best_count[2] = {0, 0};
    for (size_t k = 0; k < ev.size(); ++k) {
      const GcgEvent& e = ev[k];
      if (e.withdrawn || e.move.type == 255 || !e.rack_known) continue;
      Game g;
      std::vector<GcgEvent> ev2;
      if (!load_gcg(path, lex, (int)k, rng, g, ev2, err)) break;
      if (g.over) break;
      Position P = Position::from_game(g);
      if (P.rack != e.rack) continue;  // rack inconsistent with the board
      Move actual;
      if (e.move.type == MT_PLACE) {
        if (!parse_move(P.board, e.text, actual, err)) continue;
        actual.score = (i16)score_move(P.board, actual);
      } else if (e.move.type == MT_EXCHANGE) {
        actual = e.move;
        if (!P.rack.contains(actual.used()) || actual.len == 0) {
          // count-only exchange ("-7"): can't evaluate which tiles were thrown
          continue;
        }
      } else {
        actual = Move();
      }
      if (actual.type != MT_PASS && !P.rack.contains(actual.used())) continue;
      ReviewVerdict v;
      if (!review_position(P, actual, secs, v)) continue;
      const Move best = v.best;
      if (v.method == "simulation" && !best.same_as(actual)) {
        const std::vector<DecisionRow> r = duel(P, best, actual, secs, false);
        v.win_loss = std::max(0.0, r[0].win - r[1].win);
        v.eq_loss = std::max(0.0, r[0].value - r[1].value);
        v.win_err = r[1].gap_err;
      }
      double win_loss = v.win_loss, eq_loss = v.eq_loss;
      const double best_win = v.best_win;
      const int p = e.player;
      moves[p]++;
      if (best.same_as(actual)) {
        best_count[p]++;
        win_loss = eq_loss = 0;
      }
      lost_win[p] += win_loss;
      lost_eq[p] += eq_loss;
      const double p1_win = p == 0 ? best_win : 1.0 - best_win;
      const bool sure = std::isnan(v.win_err) || win_loss > v.win_err;
      std::cout << fmt("%3zu  %d  %-8s  %-26s %4d   %-26s %6.1f %-7s  %8.1f    %5.1f%s\n", k + 1, p + 1, P.rack.str().c_str(),
                       move_str(P.board, actual).c_str(), actual.type == MT_PLACE ? actual.score : 0,
                       best.same_as(actual) ? "=" : move_str(P.board, best).c_str(), 100 * win_loss,
                       std::isnan(v.win_err) ? "" : fmt("(%4.1f)", 100 * v.win_err).c_str(), eq_loss, 100 * p1_win,
                       win_loss < 0.02 ? "" : (!sure ? "  (?)" : (win_loss >= 0.05 ? "  ??" : "  ?")))
                << std::flush;
      if (win_loss >= 0.02 && sure) {
        std::string text = fmt("%3zu  player %d with %s played %s for %d: %.1f%% to win. Stronger:\n", k + 1, p + 1, P.rack.str().c_str(),
                               move_str(P.board, actual).c_str(), actual.type == MT_PLACE ? actual.score : 0, 100 * (best_win - win_loss));
        for (size_t i = 0; i < v.alts.size() && i < 3; ++i)
          if (v.alts[i].settled && v.alts[i].win > best_win - win_loss && v.alts[i].move != move_str(P.board, actual))
            text += fmt("       %-26s %4d   %5.1f%%   %+.1f points\n", v.alts[i].move.c_str(), v.alts[i].score, 100 * v.alts[i].win, v.alts[i].value);
        costly.push_back({win_loss, text});
      }
    }
    for (int p = 0; p < 2; ++p)
      if (moves[p])
        std::cout << fmt("Player %d: %d moves, engine's choice %d times, total win%% lost %.1f, spread lost %.1f (%.1f per move)\n",
                         p + 1, moves[p], best_count[p], 100 * lost_win[p], lost_eq[p], lost_eq[p] / moves[p]);
    std::cout << "(? = cost 2-5% win probability, ?? = more than 5%, (?) = that much, but within the margin of error)\n";
    std::stable_sort(costly.begin(), costly.end(), [](const Costly& x, const Costly& y) { return x.loss > y.loss; });
    if (costly.size() > 5) costly.resize(5);
    std::cout << (costly.empty() ? "\nNo move cost 2% or more beyond the margin of error.\n" : "\nThe moves that cost most:\n");
    for (const Costly& c : costly) std::cout << c.text;
    if (!costly.empty()) std::cout << "To look at one again: gcg " << path << " N, then go 30 include MOVE.\n";
  }

  void cmd_selftest(bool quick);
  void cmd_bench();
  void cmd_benchgen(int games, int reps, const std::string& mode);
  void cmd_benchsim(double secs, int nthreads, int iters);
  void cmd_benchendgame(int n, double secs);
  int cmd_verifybest(int npos, bool quiet = false);
  int cmd_verifyendgame(int n, bool quiet = false);

  // Returns false on quit.
  bool execute(const std::string& raw) {
    const std::string line = trim(raw);
    if (line.empty() || line[0] == '#') return true;
    std::vector<std::string> t = split_ws(line);
    const std::string cmd = to_lower(t[0]);
    std::vector<std::string> args(t.begin() + 1, t.end());
    const std::string rest = trim(line.substr(t[0].size()));
    auto num = [&](size_t i, double def) { return i < args.size() ? to_num(args[i]) : def; };
    if (cmd == "quit" || cmd == "exit" || cmd == "q") return false;
    if (cmd == "isready") {
      std::cout << "readyok" << std::endl;
      return true;
    }
    if (cmd == "help" || cmd == "?" || cmd == "h") print_help();
    else if (cmd == "version") std::cout << "Tilefish " TILEFISH_VERSION "\n";
    else if (cmd == "report") print_report();
    else if (cmd == "lexicon" || cmd == "lex") {
      if (args.empty()) std::cout << (lex.loaded() ? "lexicon: " + lex.name + fmt(" (%zu words)\n", lex.nwords) : "no lexicon\n");
      else load_lexicon(rest, true);
    } else if (cmd == "leaves") {
      if (args.empty()) std::cout << "leave values: " << leaves_src << "\n";
      else load_leaves(rest);
    } else if (cmd == "savewords") {
      // The playable words (up to 15 letters), one a line: the plain list that
      // tools/referee.py checks moves against, from any lexicon including a .kwg.
      if (!need_lex()) return true;
      std::ofstream f(rest);
      size_t n = 0;
      if (f)
        lex.for_each_word([&](const std::string& w) {
          if (w.size() > (size_t)N) return;
          std::string text(w.size(), ' ');
          for (size_t i = 0; i < w.size(); ++i) text[i] = char('A' + (u8)w[i] - 1);
          f << text << '\n';
          ++n;
        });
      std::cout << (f ? fmt("saved %zu words\n", n) : std::string("error: cannot write\n"));
    } else if (cmd == "savekwg") {
      // The compiled graph as a .kwg, which loads much faster than a word list is built.
      if (!need_lex()) return true;
      std::cout << (lex.save_kwg(rest) ? "saved\n" : "error: cannot write\n");
    } else if (cmd == "saveleaves") {
      const std::string low = to_lower(rest);
      const bool klv = low.size() > 5 && low.compare(low.size() - 5, 5, ".klv2") == 0;
      std::cout << ((klv ? save_klv2(leaves, rest) : leaves.save(rest)) ? "saved\n" : "error: cannot write\n");
    } else if (cmd == "win") {
      if (args.empty()) std::cout << "win model: " << win_src << "\n";
      else load_win(rest);
    } else if (cmd == "savewin") {
      std::cout << (wm.save(rest) ? "saved\n" : "error: cannot write\n");
    } else if (cmd == "threads") {
      if (!args.empty()) threads = to_int(args[0], 1, MAX_THREADS);
      cfg.threads = threads;
      std::cout << "threads: " << threads << "\n";
    } else if (cmd == "player" || cmd == "engine") {
      if (args.empty()) std::cout << "player: " << cfg.name << "\n";
      else {
        std::string err;
        EngineConfig c;
        if (!EngineConfig::parse(args[0], c, err)) std::cout << "error: " << err << "\n";
        else if (c.asks_net() && (!nn.loaded() || nn.lexicon != lex.name))
          std::cout << "error: " << (c.sim.nn_weight > 0 ? "nnblend" : "nnprior") << " needs a net trained on " << lex.name << ": nn load FILE first\n";
        else if (c.sim.nn_prior > 0 && !nn.after)
          std::cout << "error: nnprior needs a net that judges positions after a move (view=after)\n";
        else {
          cfg = c;
          cfg.threads = threads;
          std::cout << "player: " << cfg.name << "\n";
        }
      }
    } else if (cmd == "color" || cmd == "colour") {
      color = args.empty() || args[0] == "on";
    } else if (cmd == "new") {
      if (!args.empty()) rng.seed_with(std::strtoull(args[0].c_str(), nullptr, 10));
      game.reset(rng);
      show_position();
    } else if (cmd == "board" || cmd == "show") {
      show_position();
    } else if (cmd == "cgp") {
      if (!need_lex()) return true;
      std::string err;
      if (!from_cgp(rest, lex, game, rng, err)) std::cout << "error: " << err << "\n";
      else show_position();
    } else if (cmd == "gcg") {
      if (!need_lex()) return true;
      if (args.empty()) {
        std::cout << "usage: gcg FILE [N]   (N = position before the N-th move line, 1-based)\n";
        return true;
      }
      std::vector<GcgEvent> ev;
      std::string err;
      const int n = args.size() > 1 ? to_int(args[1], 0) - 1 : -1;
      if (!load_gcg(args[0], lex, n, rng, game, ev, err)) {
        std::cout << "error: " << err << "\n";
        return true;
      }
      if (args.size() == 1) {
        for (size_t k = 0; k < ev.size(); ++k)
          std::cout << fmt("%3zu. P%d %-8s %-20s %5d\n", k + 1, ev[k].player + 1, ev[k].rack_known ? ev[k].rack.str().c_str() : "?",
                           ev[k].withdrawn ? "(withdrawn)" : ev[k].text.c_str(), ev[k].total);
        std::cout << "Showing the final position; `gcg FILE N` sets up the position before move N.\n";
      }
      show_position();
    } else if (cmd == "review") {
      cmd_review(args);
    } else if (cmd == "savegcg") {
      if (args.empty()) std::cout << "usage: savegcg FILE\n";
      else std::cout << (save_gcg(game, args[0], lex.name) ? "saved " + args[0] + "\n" : "error: cannot write\n");
    } else if (cmd == "showcgp") {
      // While tiles are in the bag the other rack is unknown (this program dealt it itself), so it is left out.
      std::cout << to_cgp(game, lex.name, game.bag.n > 0 && to_lower(rest) != "all") << "\n";
    } else if (cmd == "rack") {
      Rack r;
      std::string err;
      if (args.empty() || !Rack::parse(args[0], r) || r.n > RACK_SIZE) std::cout << "usage: rack LETTERS (up to 7, ? = blank)\n";
      else if (!set_rack(r, err)) std::cout << "error: " << err << "\n";
      else show_position();
    } else if (cmd == "move" || cmd == "m") {
      cmd_move(rest);
      show_position();
    } else if (cmd == "gen") {
      cmd_gen((int)num(0, 15));
    } else if (cmd == "sim") {
      cmd_sim(num(0, 0));
    } else if (cmd == "endgame" || cmd == "eg") {
      cmd_endgame(num(0, 0));
    } else if (cmd == "peg") {
      cmd_peg(num(0, 0));
    } else if (cmd == "position") {
      // Engine protocol:  position cgp <CGP>
      if (!need_lex()) return true;
      std::string err;
      if (args.empty() || to_lower(args[0]) != "cgp") std::cout << "error: expected position cgp <CGP>\n";
      else if (!from_cgp(trim(rest.substr(rest.find_first_of(" \t") == std::string::npos ? rest.size() : rest.find_first_of(" \t"))),
                         lex, game, rng, err))
        std::cout << "error: " << err << "\n";
      else {
        attach_history();
        show_position();
      }
      pending_history.clear();
    } else if (cmd == "go" || cmd == "best" || cmd == "analyze" || cmd == "analyse") {
      bool json = false, protocol = false;
      double secs = 0;
      std::string include;
      for (size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "json") json = true;
        else if (args[i] == "movetime" && i + 1 < args.size()) {
          secs = to_num(args[++i]) / 1000.0;
          protocol = true;
        } else if (args[i] == "include") {  // analysis: also simulate this move
          for (size_t j = i + 1; j < args.size(); ++j) include += (j > i + 1 ? " " : "") + args[j];
          break;
        } else secs = to_num(args[i]);
      }
      if (protocol) cmd_go_protocol(secs, include);
      else cmd_go(secs, true, json, include);
    } else if (cmd == "auto") {
      if (!need_lex()) return true;
      const int n = args.empty() ? 1 : std::max(1, to_int(args[0]));
      EngineConfig c = cfg;
      c.threads = c.sim.threads = threads;
      for (int k = 0; k < n && !game.over; ++k) {
        Position P = Position::from_game(game);
        const Decision D = eng().choose(P, c, false);
        std::cout << fmt("P%d %-8s %-26s %4d  [%s]\n", game.turn + 1, game.rack[game.turn].str().c_str(),
                         move_str(game.board, D.move).c_str(), D.move.type == MT_PLACE ? D.move.score : 0, D.method.c_str());
        game.apply(lex, D.move, rng);
      }
      show_position();
    } else if (cmd == "unseen") {
      Rack u = unseen_from(game.board, game.rack[game.turn]);
      std::cout << "Unseen (" << u.n << "): " << u.str() << "\n";
    } else if (cmd == "history" && !args.empty()) {
      // Engine protocol: the game so far as GCG lines joined by " | ", for the next position.
      pending_history.clear();
      size_t a = 0;
      for (size_t b; (b = rest.find(" | ", a)) != std::string::npos; a = b + 3) pending_history += rest.substr(a, b - a) + "\n";
      pending_history += rest.substr(a) + "\n";
    } else if (cmd == "history") {
      Board b;
      for (size_t i = 0; i < game.events.size(); ++i) {
        const auto& e = game.events[i];
        std::cout << fmt("%3zu. P%d %-8s %-26s %4d\n", i + 1, e.player + 1, e.rack_before.str().c_str(),
                         move_str(b, e.move).c_str(), e.score_after);
        if (e.move.type == MT_PLACE) b.place(lex, e.move);
      }
    } else if (cmd == "ui") {
      cmd_ui(args, rest);
    } else if (cmd == "play") {
      cmd_play(args);
    } else if (cmd == "autoplay" || cmd == "match") {
      cmd_autoplay(args);
    } else if (cmd == "train") {
      cmd_train(args);
    } else if (cmd == "selftest") {
      cmd_selftest(!args.empty() && args[0] == "quick");
    } else if (cmd == "bench") {
      cmd_bench();
    } else if (cmd == "benchendgame") {
      cmd_benchendgame(args.empty() ? 20 : to_int(args[0]), args.size() > 1 ? to_num(args[1]) : 10.0);
    } else if (cmd == "benchsim") {
      cmd_benchsim(args.empty() ? 3.0 : to_num(args[0]), args.size() > 1 ? to_int(args[1]) : 1,
                   args.size() > 2 ? to_int(args[2]) : 0);
    } else if (cmd == "verifyendgame") {
      cmd_verifyendgame(args.empty() ? 30 : to_int(args[0]));
    } else if (cmd == "verifybest") {
      cmd_verifybest(args.empty() ? 200 : to_int(args[0]));
    } else if (cmd == "benchgen") {
      cmd_benchgen(args.empty() ? 30 : to_int(args[0]), args.size() > 1 ? to_int(args[1]) : 3,
                   args.size() > 2 ? args[2] : "");
    } else if (cmd == "nn") {
      cmd_nn(args, rest);
    } else {
      std::cout << "unknown command '" << cmd << "' (type help)\n";
    }
    return true;
  }
};

}  // namespace tf
namespace tf {

// =====================================================================================
// §20  Self-tests and benchmarks
// =====================================================================================

// Every legal play for `rack`, found the slow way: try every word at every position.
inline std::set<std::string> brute_force_plays(const Lexicon& lex, const Board& b, const Rack& rack,
                                               const std::vector<std::vector<std::string>>& bylen) {
  auto key_of = [](const Move& m) {
    std::string k;
    if (m.ntiles == 1) {
      for (int i = 0; i < m.len; ++i)
        if (m.tiles[i]) return "S" + std::to_string(m.square(i)) + ":" + std::to_string(m.tiles[i]);
    }
    k = std::to_string(m.row) + "," + std::to_string(m.col) + "," + std::to_string(m.dir) + ":";
    for (int i = 0; i < m.len; ++i) k += std::to_string(m.tiles[i]) + ".";
    return k;
  };
  std::set<std::string> out;
  for (int d = 0; d < (b.empty() ? 1 : 2); ++d)
    for (int line = 0; line < N; ++line)
      for (int start = 0; start < N; ++start) {
        auto sqi = [&](int k) { return d == 0 ? line * N + k : k * N + line; };
        if (start > 0 && b.sq[sqi(start - 1)]) continue;
        for (int len = 2; start + len <= N; ++len) {
          const int end = start + len - 1;
          if (end < N - 1 && b.sq[sqi(end + 1)]) continue;
          for (const auto& w : bylen[len]) {
            bool ok = true, touch = false, center = false;
            int need[NLET] = {0}, placed = 0;
            for (int i = 0; i < len && ok; ++i) {
              const int s = sqi(start + i);
              if (b.sq[s]) ok = (b.sq[s] & 31) == (u8)w[i];
              else {
                need[(u8)w[i]]++;
                ++placed;
                touch |= b.has_neighbor(s);
                center |= s == CENTER;
              }
            }
            if (!ok || !placed || placed > rack.n || (b.empty() ? !center : !touch)) continue;
            int shortfall = 0;
            for (int L = 1; L < NLET; ++L) shortfall += std::max(0, need[L] - rack.c[L]);
            if (shortfall > rack.c[BLANK]) continue;
            Move m;
            m.type = MT_PLACE;
            m.dir = (u8)d;
            m.row = (u8)(d == 0 ? line : start);
            m.col = (u8)(d == 0 ? start : line);
            m.len = (u8)len;
            m.ntiles = (u8)placed;
            Rack rk = rack;
            std::function<void(int)> assign = [&](int i) {
              if (i == len) {
                std::string e;
                if (validate_move(lex, b, m, e)) out.insert(key_of(m) + "=" + std::to_string(score_move(b, m)));
                return;
              }
              const int s = sqi(start + i);
              if (b.sq[s]) {
                m.tiles[i] = 0;
                assign(i + 1);
                return;
              }
              const int L = (u8)w[i];
              if (rk.c[L] > 0) {
                rk.sub(L);
                m.tiles[i] = (u8)L;
                assign(i + 1);
                rk.add(L);
              }
              if (rk.c[BLANK] > 0) {
                rk.sub(BLANK);
                m.tiles[i] = (u8)(L | BLANK_BIT);
                assign(i + 1);
                rk.add(BLANK);
              }
            };
            assign(0);
          }
        }
      }
  return out;
}

inline int brute_endgame(const Lexicon& lex, const Board& b, Rack* r, int side, int passes, int zeros) {
  if (passes >= 2 || zeros >= 6) return r[side ^ 1].face() - r[side].face();
  MoveGen gen(&lex, nullptr);
  std::vector<Move> mv;
  EvalCtx ctx;
  ctx.bag = 0;
  ctx.allow_exchange = false;
  ctx.use_leaves = false;
  gen.generate_all(b, r[side], ctx, mv);
  int best = -100000;
  for (const auto& m : mv) {
    int v;
    if (m.type == MT_PLACE && m.ntiles == r[side].n) v = m.score + 2 * r[side ^ 1].face();
    else if (m.type == MT_PASS) v = -brute_endgame(lex, b, r, side ^ 1, passes + 1, zeros + 1);
    else {
      Board nb = b;
      nb.place(lex, m);
      Rack nr[2] = {r[0], r[1]};
      nr[side].sub_all(m.used());
      v = m.score - brute_endgame(lex, nb, nr, side ^ 1, 0, m.score == 0 ? zeros + 1 : 0);
    }
    best = std::max(best, v);
  }
  return best;
}

inline void App::cmd_selftest(bool quick) {
  if (!need_lex()) {
    exit_code = 1;  // nothing was tested
    return;
  }
  int failures = 0;
  auto check = [&](bool ok, const std::string& what) {
    std::cout << (ok ? "  ok    " : "  FAIL  ") << what << "\n" << std::flush;
    if (!ok) ++failures;
  };
  std::cout << "Self-test (" << (quick ? "quick" : "full") << ") with lexicon " << lex.name << "\n";
  // 1. Lexicon
  std::vector<std::vector<std::string>> bylen(N + 1);
  size_t nw = 0, bad = 0;
  lex.for_each_word([&](const std::string& w) {
    if (w.size() > (size_t)N) return;  // KWGs may hold longer, unplayable words
    ++nw;
    if (!lex.is_word((const u8*)w.data(), (int)w.size())) ++bad;
    bylen[w.size()].push_back(w);
  });
  check(nw == lex.nwords && bad == 0, fmt("lexicon: %zu words enumerated, all accepted", nw));
  {
    // The radix sort behind the lexicon's indexes orders as std::sort does.
    Rng r(77);
    std::vector<std::pair<u64, u32>> b(20000);
    for (size_t i = 0; i < b.size(); ++i) b[i] = {r.next() >> (i % 2 ? 0 : 50), (u32)(r.next() % 50)};  // short keys too: whole digits repeat
    std::vector<std::pair<u64, u32>> b2 = b;
    radix_sort(b);
    std::sort(b2.begin(), b2.end());
    check(b == b2, "radix sort orders keys as std::sort does");
    // Every word is in the maps under its letters, and under its letters less one, and the filters before them let it by
    // but few numbers that are no word's.
    size_t lost = 0, others = 0;
    lex.for_each_word([&](const std::string& w) {
      if (w.size() > (size_t)N) return;
      const int L = (u8)w[w.size() / 2];
      u64 key = 0;
      for (char ch : w) key += lex.lkey[(u8)ch];
      bool whole = false, less = false;
      u32 at = 0;
      if (lex.spell0.has(key))
        for (int n = lex.amap0.find(key, at); n > 0; --n, at += (u32)w.size()) whole |= !std::memcmp(&lex.wl_letters[at], w.data(), w.size());
      if (lex.spell1.has(key - lex.lkey[L]))
        for (int n = lex.amap1.find(key - lex.lkey[L], at); n > 0; --n, ++at) {
          const u32 e = lex.wl_blank[at];
          less |= (int)(e >> 24) == L && !std::memcmp(&lex.wl_letters[e & 0xFFFFFFu], w.data(), w.size());
        }
      lost += !whole || !less;
    });
    for (int i = 0; i < 100000; ++i) others += lex.spell0.has(r.next()) + lex.spell1.has(r.next());
    check(lost == 0 && others < 3000, fmt("every word is found by its letters, with and without a blank (%.2f%% of other numbers pass the filters)", others / 2000.0));
  }
  {
    // Leave keys built during the enumeration, the count of feasible leaves, and a load into
    // an empty table completed by the model, against the plain ways.
    size_t n = 0, wrong = 0;
    LeaveTable::enumerate_keyed([&](const int8_t* cnt, u32 key) {
      ++n;
      wrong += key != LeaveTable::key_of(cnt);
    });
    LeaveTable model, part{LeaveTable::Empty{}};
    int8_t c[NLET] = {0};
    c[BLANK] = 1;
    part.set(LeaveTable::key_of(c), 40.f);
    part.fill_default();
    size_t diff = 0;
    model.for_each([&](u32 k, float v) { diff += part.get(k) != (k == LeaveTable::key_of(c) ? 40.f : v); });
    check(n == LeaveTable::feasible_count() && n == model.size() && !wrong && part.size() == n && !diff,
          fmt("leave table: %zu leaves, keys built on the way, a partial load completed by the model", n));
  }
  {
    // every GADDAG path of a sample of words exists
    size_t tested = 0, missing = 0;
    for (size_t len = 2; len <= 8; ++len)
      for (size_t i = 0; i < bylen[len].size(); i += 97) {
        const std::string& w = bylen[len][i];
        for (size_t split = 1; split <= w.size(); ++split) {
          std::string g;
          for (size_t k = split; k-- > 0;) g += w[k];
          if (split < w.size()) {
            g += (char)SEP;
            g += w.substr(split);
          }
          u32 list = lex.gaddag_root, arc = 0;
          for (char ch : g) {
            arc = lex.find(list, (u8)ch);
            if (!arc) break;
            list = Lexicon::child(lex.nodes[arc]);
          }
          ++tested;
          if (!arc || !Lexicon::accepts(lex.nodes[arc])) ++missing;
        }
      }
    check(missing == 0, fmt("GADDAG: %zu sampled paths present", tested));
  }
  // 2. Positions from self-play: cross-checks, move generation, scoring, shadow pruning
  MoveGen gen(&lex, &leaves);
  Rng r(20240601);
  const int npos = quick ? 4 : 14;
  int xbad = 0, gbad = 0, sbad = 0, shbad = 0;
  long total = 0;
  for (int p = 0; p < npos; ++p) {
    Game g;
    g.reset(r);
    const int moves = (int)r.below(16);
    for (int k = 0; k < moves && !g.over; ++k) {
      Position P = Position::from_game(g);
      std::vector<Move> mv;
      gen.generate_all(P.board, P.rack, Simulator::ctx_for(P), mv);
      sort_by_equity(mv);
      const Move m = mv[r.below((u32)std::min<size_t>(3, mv.size()))];
      g.apply(lex, m, r);
    }
    Board full = g.board;
    full.recompute_all(lex);
    for (int d = 0; d < 2; ++d)
      for (int s = 0; s < NSQ; ++s)
        if (!g.board.sq[s] && (full.xchk[d][s] != g.board.xchk[d][s] || full.xsc[d][s] != g.board.xsc[d][s])) ++xbad;
    xbad += std::memcmp(full.look, g.board.look, sizeof full.look) != 0;
    Rack test;
    {
      Rack pool = g.bag;
      pool.add_all(g.rack[0]);
      pool.add_all(g.rack[1]);
      while (test.n < RACK_SIZE && pool.n) test.add(draw_tile(pool, r));
      if (p % 2 == 0 && !test.c[BLANK] && test.n) {
        for (int L = 1; L < NLET; ++L)
          if (test.c[L]) {
            test.sub(L);
            test.add(BLANK);
            break;
          }
      }
    }
    std::vector<Move> mv;
    EvalCtx ctx;
    ctx.bag = 40;
    ctx.allow_exchange = false;
    ctx.add_pass = false;
    gen.generate_all(g.board, test, ctx, mv);
    std::set<std::string> got;
    for (const auto& m : mv) {
      std::string k;
      if (m.ntiles == 1) {
        for (int i = 0; i < m.len; ++i)
          if (m.tiles[i]) k = "S" + std::to_string(m.square(i)) + ":" + std::to_string(m.tiles[i]);
      } else {
        k = std::to_string(m.row) + "," + std::to_string(m.col) + "," + std::to_string(m.dir) + ":";
        for (int i = 0; i < m.len; ++i) k += std::to_string(m.tiles[i]) + ".";
      }
      got.insert(k + "=" + std::to_string(m.score));
      if (score_move(g.board, m) != m.score) ++sbad;
    }
    const std::set<std::string> want = brute_force_plays(lex, g.board, test, bylen);
    if (got != want || got.size() != mv.size()) ++gbad;
    total += (long)mv.size();
    // shadow-pruned best == best of the full list
    sort_by_equity(mv);
    const Move b = gen.generate_best(g.board, test, ctx);
    if (!mv.empty() && std::fabs(b.equity - mv[0].equity) > 1e-3) ++shbad;
    std::cout << fmt("\r  ...position %d/%d", p + 1, npos) << std::flush;
  }
  std::cout << "\r";
  check(xbad == 0, "incremental cross-checks and line numbers match full recomputation");
  check(gbad == 0, fmt("move generator == brute force on %d positions (%ld plays, blanks included)", npos, total));
  check(sbad == 0, "move scores match independent scoring");
  check(shbad == 0, "shadow-pruned best move == best of full generation");
  // 2b. What the best-play search remembers of lines and racks changes nothing: the replies to many plays on the same
  //     board, and the replies to those, are the same as from a generator that remembers nothing.
  {
    Rng rr(47);
    Game g;
    MoveGen keeps(&lex, &leaves);
    int asked = 0, same = 0, exchanges = 0, late = 0;
    long lines = 0, again = 0;
    for (int turn = 0; turn < (quick ? 60 : 400); ++turn) {
      if (!turn || g.over) g.reset(rr);
      const Position P = Position::from_game(g);
      Rack pool = P.unseen, reply;  // the opponent's rack, the same after every play
      while (reply.n < P.opp_n) reply.add(draw_tile(pool, rr));
      std::vector<Move> cands = eng().simulator().candidates(P, 9);
      for (const Move& c : cands) {
        Board nb = P.board;
        nb.place(lex, c);
        Rack own = P.rack;
        own.sub_all(c.used());
        const Rack* racks[2] = {&reply, &own};
        for (int ply = 0; ply < 2; ++ply) {
          EvalCtx ctx;
          ctx.bag = std::max(0, P.bag_n - (c.is_place() ? c.ntiles : 0));
          ctx.opp_face = ctx.bag ? 0 : racks[1 - ply]->face();
          ctx.allow_exchange = ctx.bag >= RACK_SIZE;
          MoveGen forgets(&lex, &leaves);
          const long before = keeps.lines_listed;
          const Move a = keeps.generate_best(nb, *racks[ply], ctx), b = forgets.generate_best(nb, *racks[ply], ctx);
          ++asked;
          same += a.same_as(b) && a.equity == b.equity && a.score == b.score && keeps.rest() == forgets.rest();
          exchanges += a.is_exchange();
          late += ctx.bag == 0;
          if (ply == 0) {
            lines += forgets.lines_listed;
            again += keeps.lines_listed - before;
          }
          nb.place(lex, a);
        }
      }
      g.apply(lex, cands[rr.below((u32)std::min<size_t>(3, cands.size()))], rr);
    }
    check(same == asked && asked > 900 && late > 20 && again * 3 < lines * 2,
          fmt("replies found again without searching all lines (%d of %d the same, %d exchanges, %d with an empty bag; %ld of %ld lines searched)",
              same, asked, exchanges, late, again, lines));
  }
  // 3. Endgames vs brute-force minimax
  {
    int tested = 0, wrong = 0;
    for (int gi = 0; gi < (quick ? 16 : 40) && tested < (quick ? 4 : 10); ++gi) {
      Rng rr(777 + gi);
      Game g;
      g.reset(rr);
      while (!g.over && (g.bag.n > 0 || g.rack[0].n > 3 || g.rack[1].n > 3)) {
        Position P = Position::from_game(g);
        g.apply(lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), rr);
      }
      if (g.over) continue;
      Position P = Position::from_game(g);
      EndgameParams ep;
      ep.time_limit = 30;
      ep.tt_bits = 18;
      ep.threads = (tested % 2) ? 2 : 1;  // exercise the multi-threaded search too
      EndgameSolver es(&lex, 18);
      const bool refused = tested % 4 == 3;  // a second thread is asked for at once, and the system does not give it
      if (refused) es.set_trial(2), g_most_threads = 0;
      const EndgameResult er = es.solve(P.board, P.rack, P.unseen, P.zeros, ep);
      g_most_threads = 1 << 30;
      Rack rr2[2] = {P.rack, P.unseen};
      const int bv = brute_endgame(lex, P.board, rr2, 0, 0, P.zeros);
      ++tested;
      if (bv != er.value || !er.solved || (refused && er.threads != 1)) ++wrong;
    }
    check(wrong == 0 && tested > 0, fmt("endgame solver == brute-force minimax on %d endgames", tested));
  }
  // A solve with a budget in nodes (the daily endgame) depends on the position alone: the
  // same result, nodes and verdict on whether it finished, on one thread or several and
  // whatever was solved before; a budget too small leaves it unsolved.
  {
    int n = 0, same = 0, tiny = 0;
    for (int gi = 0; gi < 40 && n < 3; ++gi) {
      Rng rr(4242 + gi);
      Game g;
      g.reset(rr);
      while (!g.over && (g.bag.n > 0 || g.rack[0].n + g.rack[1].n > 9)) {
        Position P = Position::from_game(g);
        g.apply(lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), rr);
      }
      if (g.over) continue;
      const Position P = Position::from_game(g);
      EndgameSolver es(&lex, 20);
      EndgameParams a;
      a.max_nodes = 300000;
      a.tt_bits = FIXED_TT_BITS;
      const EndgameResult r1 = es.solve(P.board, P.rack, P.unseen, P.zeros, a);
      EndgameParams other;  // something else first, timed and on two threads
      other.time_limit = 0.2;
      other.threads = 2;
      es.solve(P.board, P.unseen, P.rack, P.zeros, other);
      EndgameParams b = a;
      b.threads = 3;
      const EndgameResult r2 = es.solve(P.board, P.rack, P.unseen, P.zeros, b);
      bool eq = r1.solved == r2.solved && r1.value == r2.value && r1.nodes == r2.nodes && r1.best.same_as(r2.best) &&
                r1.root.size() == r2.root.size();
      for (size_t i = 0; eq && i < r1.root.size(); ++i) eq = r1.root[i].first.same_as(r2.root[i].first) && r1.root[i].second == r2.root[i].second;
      EndgameParams c = a;
      c.max_nodes = 10;
      tiny += es.solve(P.board, P.rack, P.unseen, P.zeros, c).solved;
      ++n;
      same += eq;
    }
    check(n > 0 && same == n && tiny == 0, fmt("an endgame solve with a node budget is the same on 1 and 3 threads, after other solves (%d endgames)", n));
  }
  // The system may refuse a thread at any moment.
  {
    bool once = true;
    for (const int most : {0, 1, 3}) {
      g_most_threads = most;
      std::atomic<int> done[4] = {};
      side_by_side(4, [&](int k) { done[k].fetch_add(1); });
      for (const auto& d : done) once = once && d.load() == 1;
    }
    g_most_threads = 1 << 30;
    check(once, "work for four threads is done, each part once, when the system gives fewer or none");
  }
  // One solver after another endgame with other tiles: what it remembers of a rack must not serve for a different one.
  {
    int n = 0, wrong = 0;
    EndgameSolver used(&lex, 16);
    for (int gi = 0; gi < 40 && n < 12; ++gi) {
      Rng rr(9500 + gi);
      Game g;
      g.reset(rr);
      while (!g.over && g.bag.n > 0) {
        const Position P = Position::from_game(g);
        g.apply(lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), rr);
      }
      if (g.over) continue;
      Rack blank, a, aa;
      blank.add(BLANK);
      a.add(1);
      aa.add(1, 2);
      EndgameParams ep;
      ep.time_limit = 60;
      EndgameSolver fresh(&lex, 16);
      used.solve(g.board, blank, blank, 0, ep);
      const EndgameResult x = used.solve(g.board, aa, a, 0, ep), y = fresh.solve(g.board, aa, a, 0, ep);
      ++n;
      wrong += !x.solved || !y.solved || x.value != y.value || !aa.contains(x.best.used());
    }
    check(n == 12 && wrong == 0, fmt("%d endgames with only As left, solved after one with only blanks: %d differ from a new solver's", n, wrong));
  }
  // Several threads share out one tree.  They must prove what one thread proves, and find a move that is worth it; also
  // when they come into each other's way all the time.
  {
    int n = 0, wrong[3] = {}, helped = 0, open = 0, early = 0, false_proof = 0;
    EndgameSolver one(&lex, 18), several(&lex, 18);
    for (int gi = 0; gi < 400 && n < (quick ? 12 : 60); ++gi) {
      Rng rr(9000 + gi);
      Game g;
      g.reset(rr);
      while (!g.over && (g.bag.n > 0 || g.rack[0].n + g.rack[1].n > 11)) {
        const Position P = Position::from_game(g);
        g.apply(lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), rr);
      }
      if (g.over) continue;
      const Position P = Position::from_game(g);
      EndgameParams ep;
      ep.tt_bits = 18;
      ep.max_nodes = 10000;
      const EndgameResult alone = one.solve(P.board, P.rack, P.unseen, P.zeros, ep);
      if (!alone.solved || alone.nodes < 1000) continue;  // too long for a test, or too short for help
      ep.max_nodes = 0;
      ep.time_limit = 60;
      for (const int trial : {0, 1, 2}) {
        several.set_trial(trial);
        ep.threads = trial == 1 ? 1 : 2 + n % 3;
        const EndgameResult er = several.solve(P.board, P.rack, P.unseen, P.zeros, ep);
        helped += er.threads > 1;
        int worth = er.value;
        if (er.best.type == MT_PLACE) {  // play it, and let one thread solve the rest
          Game after = g;
          const int me = g.turn;
          after.apply(lex, er.best, rr);
          worth = after.score[me] - after.score[1 - me] - g.score[me] + g.score[1 - me];
          if (!after.over) {
            const Position Q = Position::from_game(after);
            ep.threads = 1;
            worth -= one.solve(Q.board, Q.rack, Q.unseen, Q.zeros, ep).value;
          }
        }
        open += !er.solved;
        wrong[trial] += er.solved && (er.value != alone.value || worth != alone.value || !er.root[0].first.same_as(er.best));
      }
      several.set_trial(2);  // the best move late, and cut off by the clock at any moment: what is called proven has to be so all the same
      for (int k = 1; k <= 40; ++k) {
        ep.threads = 1 + k % 4;
        ep.time_limit = alone.seconds * k / 30;
        const EndgameResult er = several.solve(P.board, P.rack, P.unseen, P.zeros, ep);
        early += !er.solved;
        false_proof += er.solved && er.value != alone.value;
      }
      ++n;
    }
    check(early > n && false_proof == 0,
          fmt("%d solves on 1 to 4 threads cut off by the clock with the best move late: %d called proven that are not", early, false_proof));
    check(n > 5 && helped > n && open + wrong[0] + wrong[1] + wrong[2] == 0,
          fmt("%d endgames on 2, 3 and 4 threads: the same values as on one, and moves worth them (%d solves shared out, %d not finished; %d wrong, "
              "%d with every move left for later, %d with the best moves in the wrong order)", n, helped, open, wrong[0], wrong[1], wrong[2]));
  }
  // With both blanks a side can have tens of thousands of plays.  The estimates find in such a list what going through all
  // of it finds, and a solve without any time ends when the plays are listed: it took 0.87 s here on a limit of 0.1 s.
  {
    Game g;
    std::string err;
    Rng rr(7);
    const bool parsed = from_cgp("A2FETWA3B3/YA1U1Z1ATHEISE1/1ROD1A5L3/1TUG1R5L3/KI1YO10/EE2V10/ER2EDH8/F2GRIOT7/2MUG1XI1V5/"
                                 "2ANOW2QI5/2N1AE1BUNJE3/2I1DIP1IO5/2C2LOOR6/6ONE6/ETESIANS7 NPRST?" "?/ACDLM 381/411 0", lex, g, rr, err);
    int wrong = 0;
    double list = 1e9, none = 1e9;
    bool ok = parsed;
    if (parsed) {
      const Position P = Position::from_game(g);
      EndgameParams ep;
      ep.time_limit = 0;
      ep.tt_bits = 10;
      for (int k = 0; k < 3; ++k) {
        EndgameSolver one(&lex, 10), two(&lex, 10);
        double t0 = now_s();
        one.check_long_list(P.board, P.rack, P.unseen, rr, 0);  // only lists the plays
        list = std::min(list, now_s() - t0);
        const int bad = one.check_long_list(P.board, P.rack, P.unseen, rr, 200);
        t0 = now_s();
        const EndgameResult er = two.solve(P.board, P.rack, P.unseen, P.zeros, ep);
        none = std::min(none, now_s() - t0);
        ok = ok && bad >= 0 && er.best.type == MT_PLACE;
        wrong += bad;
      }
    }
    check(ok && wrong == 0 && none < 6 * list,
          fmt("an endgame with both blanks: long lists are searched rightly (%d wrong), and a solve without time ends at once (after %.1f times what the lists take)", wrong, none / list));
  }
  // One tile in the bag: moves that are not among the best static plays, in positions of real games with this list.  Each is
  // worth 6 to 19 points of winning chance more than what the solver found that looked at 16 plays, at 0.1, 0.3 and 1 s a move.
  if (lex.nwords == 168551) {
    const struct {
      const char* cgp;
      const char* best[2];
    } known[] = {{"7W5EF/4SPrIGGED1TI/7N2MEOWS/E2IVORY1RUB1ET/N3A8E1/D3C2A7/U3U2B7/R2ZORIL1L5/E3L2AGE5/SH2EM1TAXI4/1A2SI1IN1N4/OD3T1OD1I4/"
                  "PAYOUT1NE1A4/EL6R6/N7s6 ACFHIRT/ 367/429 0", {"15D CATFI(s)H", ""}},
                 {"14C/14L/4MU7JO/4IN1V3W1AN/4LI1AIRFOILS/1Z2TO1N3W1O1/1O3N1N4QUA/HAG1FILET4s1/O1O1IS1DE4I1/U1U1BE2E4EM/R1THE9E/"
                  "2YAR2Y6D/3P3A6A/2RATOoNER4K/IBEX3G6A DEIPRST/ 309/369 0", {"4D P(IN)", ""}},
                 {"1MIRLITON6/7K7/2BLITHE7/4N2H7/V3Q10/E3u10/X3I3Z1B4/I3RESTATED3/N1J1E3P1A4/GRIGRI1A2T4/2L1STUN2I3F/MOLA3C2FA2A/"
                  "A1SWOP1O1DYVOUR/G2AYE1N3O2O/E6E3W2S ACEINRU/ 369/365 0", {"N6 CURIAE", "L3 URANI(D)E"}}};
    int right = 0, tested = 0;
    double longest = 0;
    std::string got;
    for (const auto& k : known) {
      Game g;
      std::string err;
      Rng rr(5);
      if (!from_cgp(k.cgp, lex, g, rr, err)) continue;
      const Position P = Position::from_game(g);
      PreEndgameSolver solver(&lex, &leaves);
      const PegResult R = solver.solve(P, EngineConfig().peg_candidates, 1.0, 1);
      ++tested;
      longest = std::max(longest, R.seconds);
      const std::string move = R.rows.empty() ? "nothing" : move_str(P.board, R.rows[0].move);
      if (move == k.best[0] || move == k.best[1]) ++right;
      else got += " " + move;
    }
    check(tested == 3 && right == 3 && longest < 2, fmt("one tile in the bag: the best move found in %d of %d positions, at most %.2f s%s", right, tested, longest, got.c_str()));
  }
  // 4. CGP round trip + notation
  {
    Rng rr(99);
    Game g;
    g.reset(rr);
    for (int k = 0; k < 6; ++k) {
      Position P = Position::from_game(g);
      g.apply(lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), rr);
    }
    const std::string c1 = to_cgp(g, lex.name);
    Game g2;
    std::string err;
    const bool ok = from_cgp(c1, lex, g2, rr, err);
    const std::string c2 = ok ? to_cgp(g2, lex.name) : "";
    check(ok && c1 == c2, "CGP round trip");
    int nbad = 0;
    Position P = Position::from_game(g);
    std::vector<Move> mv;
    gen.generate_all(P.board, P.rack, Simulator::ctx_for(P), mv);
    for (const auto& m : mv) {
      Move back;
      if (!parse_move(P.board, move_str(P.board, m), back, err) || !back.same_as(m)) ++nbad;
    }
    check(nbad == 0, fmt("notation round trip for %zu moves", mv.size()));
  }
  // 5. Fast best-move search (bounds + word maps) vs full generation, and the
  //    endgame solver's move source vs full generation along random lines.
  {
    const int np = quick ? 120 : 600;
    check(cmd_verifybest(np, true) == 0, fmt("fast best-move search == full generation on %d random positions", np));
    const int ne = quick ? 6 : 20;
    check(cmd_verifyendgame(ne, true) == 0, fmt("endgame move source == full generation, values == minimax (%d endgames)", ne));
  }
  // 6. The opponent's-rack prior draws racks with the probabilities it defines: exact
  //    letter means by enumeration of every rack, against the sampler's means.
  {
    Rack pool;
    for (char ch : std::string("??AEEIQSSUV")) pool.add(ch == '?' ? BLANK : ch - 'A' + 1);
    double odds[NLET];
    for (int L = 0; L < NLET; ++L) odds[L] = 1.0;
    odds[BLANK] = 1.6;
    odds['S' - 'A' + 1] = 1.2;
    odds['Q' - 'A' + 1] = 0.7;
    double worst = 0;
    for (int pass = 0; pass < 2; ++pass) {
      const double* w = pass == 0 ? odds : nullptr;
      double ones[NLET];
      for (int L = 0; L < NLET; ++L) ones[L] = 1.0;
      RackPrior rp;
      rp.build(pool, RACK_SIZE, w ? w : ones);
      // exact means: enumerate racks letter by letter
      double total = 0, mean[NLET] = {0};
      std::vector<int> letters;
      for (int L = 0; L < NLET; ++L)
        if (pool.c[L]) letters.push_back(L);
      std::function<void(size_t, int, double, std::array<int, NLET>&)> walk = [&](size_t i, int left, double wt,
                                                                                    std::array<int, NLET>& r) {
        if (i == letters.size()) {
          if (left) return;
          total += wt;
          for (int L = 0; L < NLET; ++L) mean[L] += wt * r[L];
          return;
        }
        const int L = letters[i];
        for (int j = 0; j <= std::min<int>(pool.c[L], left); ++j) {
          r[L] = j;
          walk(i + 1, left - j, wt * RackPrior::choose(pool.c[L], j) * std::pow(w ? w[L] : 1.0, j), r);
        }
        r[L] = 0;
      };
      std::array<int, NLET> r{};
      walk(0, RACK_SIZE, 1.0, r);
      Rng rr(7 + pass);
      const int ns = quick ? 40000 : 200000;
      double got[NLET] = {0};
      for (int s = 0; s < ns; ++s) {
        Rack x;
        rp.sample(rr, x);
        if (x.n != RACK_SIZE || !pool.contains(x)) worst = 1e9;
        for (int L = 0; L < NLET; ++L) got[L] += x.c[L];
      }
      for (int L = 0; L < NLET; ++L) worst = std::max(worst, std::fabs(got[L] / ns - mean[L] / total));
      if (!w)  // with equal odds the draw is uniform: mean = 7 * count / pool size
        for (int L = 0; L < NLET; ++L)
          worst = std::max(worst, std::fabs(mean[L] / total - (double)RACK_SIZE * pool.c[L] / pool.n));
    }
    check(worst < 0.02, fmt("opponent's-rack prior samples its exact distribution (worst letter mean off by %.4f)", worst));
  }
  // 7. Deeper simulations choose a legal move from the first stage's finalists.
  {
    EngineConfig ec;
    std::string err;
    const bool parsed = EngineConfig::parse("champion:deep=3,deepplies=4,deepfrac=0.5,time=0.3", ec, err);
    check(parsed && ec.sim.deep_k == 3 && ec.sim.deep_plies == 4 && ec.sim.deep_frac == 0.5,
          "two-stage simulation options parsed");
    int tested = 0, wrong = 0;
    if (parsed) {
      // Fixed iterations and seed let us reproduce the first-stage ranking exactly,
      // and keep this check quick even with a large lexicon.  The iteration cap, not the
      // clock, must end both stages: with 0.3 s a slow build (a sanitizer's, say) stopped
      // the first stage early and failed the check.
      ec.inference = false;
      ec.threads = ec.sim.threads = std::min(2, std::max(1, threads));
      ec.sim.time_limit = 600;
      ec.sim.max_iterations = 16;
      ec.sim.seed = 99;
      Rng rr(5);
      Game g;
      g.reset(rr);
      for (int turn = 0; turn < 10 && !g.over; ++turn) {
        Position P = Position::from_game(g);
        if (turn >= 5 && turn % 2 == 1 && P.bag_n > ec.sim.playout_bag) {
          const auto cands = eng().simulator().candidates(P, ec.sim.max_candidates);
          if ((int)cands.size() > ec.sim.deep_k) {
            SimParams sp = ec.sim;
            sp.time_limit *= sp.deep_frac;
            const SimResult sr = eng().simulator().run(P, cands, sp);
            const Decision D = eng().choose(P, ec);
            std::vector<Move> legal;
            gen.generate_all(P.board, P.rack, Simulator::ctx_for(P), legal);
            bool found = false, finalist = false;
            for (const auto& m : legal) found |= m.same_as(D.move);
            for (int i = 0; i < ec.sim.deep_k; ++i) finalist |= sr.cands[i].move.same_as(D.move);
            bool rows_ok = D.rows.size() == sr.cands.size();
            if (rows_ok)
              for (size_t i = 0; i < D.rows.size(); ++i) {
                if ((int)i < ec.sim.deep_k) {
                  bool in = false;
                  for (int k = 0; k < ec.sim.deep_k; ++k) in |= D.rows[i].move.same_as(sr.cands[k].move);
                  rows_ok &= in;
                } else {
                  rows_ok &= D.rows[i].move.same_as(sr.cands[i].move) && D.rows[i].pruned;
                }
              }
            if (!found || !finalist || !rows_ok || sr.iterations != sp.max_iterations ||
                D.info.find("\"deep\":{\"k\":3,\"plies\":4") == std::string::npos) ++wrong;
            ++tested;
          }
        }
        g.apply(lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), rr);
      }
    }
    check(wrong == 0 && tested == 3, fmt("two-stage simulation: legal finalist chosen, other rows pruned (%d positions)", tested));
  }
  // 7a. The margin of error between two plays is the spread that repeated searches show: plays tried equally often and
  //     not, on draws that decide much of both results.
  {
    Rng rr(99);
    double worst = 1;
    for (const int n : {400, 100}) {
      double s = 0, s2 = 0, said = 0;
      const int times = 3000;
      for (int t = 0; t < times; ++t) {
        SimCandidate a, b;
        a.n = 400;
        b.n = n;
        for (int i = 0; i < a.n; ++i) {
          const double luck = rr.uniform();
          a.win.push_back(0.7 * luck + 0.3 * rr.uniform() > 0.45);
          if (i < n) b.win.push_back(0.7 * luck + 0.3 * rr.uniform() > 0.5);
        }
        const double d = a.mean_win() - b.mean_win();
        s += d;
        s2 += d * d;
        said += SimCandidate::se_between(t % 2 ? a : b, t % 2 ? b : a);
      }
      const double seen = std::sqrt(s2 / times - s / times * (s / times));
      const double ratio = said / times / seen;
      if (std::abs(ratio - 1) > std::abs(worst - 1) || n == 400) worst = ratio;
    }
    check(std::abs(worst - 1) < 0.06, fmt("margin of error between two plays: %.2f of the spread seen in 3,000 repeats", worst));
  }
  // 7b. A second judge of the finalists (nnblend) sees whole positions, changes nothing when it
  //     agrees with the win model, and brings a finalist it prefers to the top, by its weight.
  {
    EngineConfig ec;
    std::string err;
    const bool parsed = EngineConfig::parse("champion:nnblend=0.5,nnfrac=0.4,nnk=4,nnmargin=0.2,nntau=0.05,nndeals=40", ec, err);
    check(parsed && ec.sim.nn_weight == 0.5 && ec.sim.nn_frac == 0.4 && ec.sim.nn_k == 4 && ec.sim.nn_margin == 0.2 &&
              ec.sim.nn_tau == 0.05 && ec.sim.nn_deals == 40, "second-judge options parsed");
    SimParams sp = ec.sim;
    sp.threads = std::min(2, std::max(1, threads));
    sp.time_limit = 600;
    sp.max_iterations = 200;
    sp.seed = 7;
    std::atomic<int> torn{0};
    int agreed = 0, tested = 0, moved = 0, ignored = 0;
    Rng rr(11);
    Game g;
    g.reset(rr);
    for (int turn = 0; turn < 9 && !g.over; ++turn) {
      const Position P = Position::from_game(g);
      if (P.bag_n > sp.playout_bag) {
        const SimResult sr = eng().simulator().run(P, eng().simulator().candidates(P, 6), sp);
        // A square the second finalist covers and the first does not.
        int sq = -1;
        if (sr.cands.size() > 1 && sr.cands[1].move.type == MT_PLACE && sr.cands[0].post - sr.cands[1].post < 0.1)
          for (int i = 0; i < sr.cands[1].move.len; ++i) {
            const Move &a = sr.cands[0].move, &b = sr.cands[1].move;
            bool shared = !b.tiles[i];
            if (a.type == MT_PLACE)
              for (int j = 0; j < a.len; ++j) shared |= a.tiles[j] && a.square(j) == b.square(i);
            if (!shared) sq = b.square(i);
          }
        if (sq >= 0) {
          ++tested;
          SimResult same = sr;
          const auto L = eng().simulator().look(P, same, sp, [&](const Simulator::Leaf& l, int) {
            Game h, back;  // the position as text and back: the same tiles, cross-sets and counts
            h.board = l.board;
            h.turn = 0;
            h.rack[0] = l.rack;
            h.score[0] = l.score[0];
            h.score[1] = l.score[1];
            h.zeros = l.zeros;
            Rng r1(1);
            std::string e;
            bool ok = from_cgp(to_cgp(h, "", true), lex, back, r1, e) && l.unseen.n == l.bag + l.opp_n &&
                      unseen_from(back.board, back.rack[0]).n == l.unseen.n &&
                      unseen_from(l.board, l.kept).n - l.rack.n == l.bag + l.opp_n - l.kept.n;  // the bag before it drew
            for (int L = 0; L < NLET; ++L) ok &= l.kept.c[L] <= l.unseen.c[L];  // kept by the player who is not to move
            for (int s = 0; ok && s < NSQ; ++s)
              ok = back.board.sq[s] == l.board.sq[s] && back.board.xchk[0][s] == l.board.xchk[0][s] &&
                   back.board.xchk[1][s] == l.board.xchk[1][s];
            if (!ok) ++torn;
            return l.win;
          }, 600);
          bool order = L.finalists >= 2 && L.passes > 0;
          for (size_t i = 0; i < sr.cands.size(); ++i) order &= same.cands[i].move.same_as(sr.cands[i].move);
          agreed += order;
          // It likes positions that hold every tile of the second finalist's play.
          const Move& liked = sr.cands[1].move;
          Board with = P.board;
          with.place(lex, liked);
          const auto prefers = [&](const Simulator::Leaf& l, int) {
            float bonus = 0.5f;
            for (int i = 0; i < liked.len; ++i)
              if (l.board.sq[liked.square(i)] != with.sq[liked.square(i)]) bonus = 0;
            return l.side == 0 ? l.win + bonus : l.win - bonus;
          };
          SimResult other = sr;
          eng().simulator().look(P, other, sp, prefers, 600);
          moved += other.cands[0].move.same_as(sr.cands[1].move);
          SimParams light = sp;
          light.nn_weight = 1e-6;
          SimResult still = sr;
          eng().simulator().look(P, still, light, prefers, 600);
          ignored += still.cands[0].move.same_as(sr.cands[0].move) || sr.cands[0].post - sr.cands[1].post < 1e-5;
        }
      }
      g.apply(lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), rr);
    }
    check(tested >= 3 && torn == 0, fmt("the second judge sees whole positions (%d wrong)", torn.load()));
    check(agreed == tested && moved == tested && ignored == tested,
          fmt("it keeps the order when it agrees and lifts what it prefers (%d, %d and %d of %d)", agreed, moved, ignored, tested));
  }
  // The file of a small net of the view after a move, its weights drawn at random.
  const auto small_net = [](Rng& rr) {
    const int W = 16, T = 2 * N + NLET + 2, F = W;
    const size_t total = 13 + (size_t)W * (15 * 59 + T + 19) + 4 * W * W + 2 * F * W + F + 9 * W;
    std::string file = fmt("tilefish-nn v1 tokens=lines layers=1 width=%d heads=2 ff=1 lexicon=ENABLE view=after base=static sha256=0\n", W);
    const float scale[9] = {7, 12, 1, 100, 100, 100, 100, 7, 6};
    for (size_t i = 0; i < total; ++i) {
      const float x = i < 9 ? scale[i] : (float)(rr.below(2001) - 1000.0) / 1000.f;
      u32 v;
      std::memcpy(&v, &x, sizeof v);
      for (int b = 0; b < 4; ++b) file += (char)(u8)(v >> (8 * b));
    }
    return file;
  };
  // 7c. A net that judges positions after a move, asked where a play-out stops, takes the side of the player
  //     who moved last: when the play-outs stop right after our own move, it must say what it says of
  //     Position::after itself, whatever was dealt.  (A small net with weights drawn at random.)
  {
    Rng rr(23);
    NeuralNet net;
    std::string err;
    bool ok = net.parse(small_net(rr), err) && net.after && net.from_static;
    EngineConfig ec;
    ok &= EngineConfig::parse("champion:nnblend=1,nnk=6,nnmargin=1,nntau=0,nndeals=6", ec, err);
    SimParams sp = ec.sim;
    sp.threads = 1;
    sp.time_limit = 600;
    sp.max_iterations = 60;
    sp.prune_z = 1e9;
    sp.seed = 5;
    int asked = 0;
    double off = 0, apart = 0;
    Game g;
    g.reset(rr);
    NeuralNet::Workspace ws;
    for (int turn = 0; ok && turn < 7 && !g.over; ++turn) {
      const Position P = Position::from_game(g);
      SimResult sr = eng().simulator().run(P, eng().simulator().candidates(P, 6), sp);
      std::vector<double> said, want;
      for (const auto& c : sr.cands) {
        const Position A = P.after(lex, c.move);
        const StaticBase from(leaves, wm, A.spread(), A.rack, A.unseen, A.bag_n, A.opp_n);
        want.push_back(net.eval(A.board, A.rack, A.unseen, A.my_score, A.opp_score, A.bag_n, A.opp_n, A.zeros, ws, from).score());
      }
      SimParams stop = sp;
      stop.plies = 0;
      eng().simulator().look(P, sr, stop, [&](const Simulator::Leaf& l, int) {
        const float s = net_opinion(net, l, leaves, wm, ws);
        said.push_back(1.0 - s);
        return s;
      }, 600);
      ok &= said.size() == 6 * want.size() && want.size() >= 2;
      for (size_t i = 0; ok && i < said.size(); ++i, ++asked) off = std::max(off, std::abs(said[i] - want[i % want.size()]));
      for (double w : want) apart = std::max(apart, std::abs(w - want[0]));
      g.apply(lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), rr);
    }
    check(ok && asked >= 100 && off < 1e-6 && apart > 1e-4,
          fmt("a net of the view after a move sees a play-out's end as its last mover (%d looks, off by %.1e, moves %.5f apart)%s",
              asked, off, apart, err.c_str()));
  }
  // 7d. The training labels' look ahead is the simulation itself: the same deals give the same numbers.
  {
    Rng rr(29);
    Game g;
    g.reset(rr);
    int same = 0, looked = 0;
    double most = 0;
    for (int turn = 0; turn < 8 && !g.over; ++turn) {
      const Position P = Position::from_game(g);
      EngineConfig ec;
      std::string err;
      EngineConfig::parse("champion", ec, err);
      SimParams sp = ec.sim;
      sp.threads = 1;
      sp.time_limit = 600;
      sp.max_iterations = 40;
      sp.min_iterations = 1 << 30;
      sp.seed = 77 + (u64)turn;
      const SimResult sr = eng().simulator().run(P, eng().simulator().candidates(P, 3), sp);
      for (const auto& c : sr.cands) {
        double win, spread;
        eng().simulator().look_ahead(P, c.move, gen, sp.plies, 40, sp.seed, win, spread);
        ++looked;
        same += c.n == 40 && std::abs(win - c.mean_win()) < 1e-6 && std::abs(spread - P.spread() - c.mean_eq()) < 1e-3;
        most = std::max(most, std::abs(win - sr.cands[0].mean_win()));
      }
      g.apply(lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), rr);
    }
    check(looked >= 16 && same == looked && most > 1e-3, fmt("a look ahead is the simulation on the same deals (%d of %d)", same, looked));
  }
  // 7e. The net's look at every candidate before the first deal (nnprior): with a prior that is never doubted the
  //     choice is the net's own, and with one that counts for nothing the search is what it was (deals shared out
  //     evenly: by halves some rounds end level, and then any prior decides who goes on).
  {
    Rng rr(31);
    NeuralNet net;
    std::string err;
    EngineConfig sure, unsure, plain, two;
    bool ok = net.parse(small_net(rr), err);
    ok &= EngineConfig::parse("champion:halve=0,nnprior=4,nnptau=0.001,iters=40,time=600,cands=12,inf=0", sure, err);
    ok &= EngineConfig::parse("champion:halve=0,nnprior=4,nnptau=100,iters=40,time=600,cands=12,inf=0", unsure, err);
    ok &= EngineConfig::parse("champion:halve=0,tau=100,iters=40,time=600,cands=12,inf=0", plain, err);
    ok &= EngineConfig::parse("champion:nnprior=0.5,time=0.000001,cands=12,inf=0", two, err);
    ok &= sure.sim.nn_prior == 4 && sure.sim.nn_prior_tau == 0.001 && sure.asks_net() && !plain.asks_net();
    Engine engine(&lex, &leaves, &wm);
    engine.set_net(&net);
    int tested = 0, own = 0, other = 0, same = 0, late = 0;
    double off = 0;
    Game g;
    g.reset(rr);
    NeuralNet::Workspace ws;
    for (int turn = 0; ok && turn < 9 && !g.over; ++turn) {
      Position P = Position::from_game(g);
      P.has_opp_last = false;
      sure.sim.seed = unsure.sim.seed = plain.sim.seed = 91 + (u64)turn;
      std::vector<Move> cands = engine.simulator().candidates(P, 12);
      const std::vector<Move> all = cands;
      const std::vector<double> said = engine.expected(P, cands, sure.sim, true);
      int best = 0;
      for (size_t i = 0; i < all.size(); ++i) {
        const Position A = P.after(lex, all[i]);
        const StaticBase from(leaves, wm, A.spread(), A.rack, A.unseen, A.bag_n, A.opp_n);
        const NetEval e = net.eval(A.board, A.rack, A.unseen, A.my_score, A.opp_score, A.bag_n, A.opp_n, A.zeros, ws, from);
        const double win = 4 * e.score() - 3 / (1 + std::exp(-(double)from.logit));  // the static chance and 4 times the correction
        off = std::max(off, std::abs(said[i] - win - 0.0008 * (4 * e.spread - 3 * from.spread)));
        if (said[i] > said[(size_t)best]) best = (int)i;
      }
      const Decision D = engine.choose(P, sure);
      ++tested;
      own += D.move.same_as(all[(size_t)best]);
      other += best != 0;
      same += engine.choose(P, unsure).move.same_as(engine.choose(P, plain).move);
      SimParams hurry = two.sim;
      hurry.threads = 1;
      cands = all;
      late += engine.expected(P, cands, hurry, false).size() == 2 && cands.size() == 2 && engine.expected(P, cands, hurry, true).size() == 2;
      g.apply(lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), rr);
    }
    check(ok && tested == 9 && off < 1e-5 && own == tested && other >= 3 && same == tested && late == tested,
          fmt("the net's look before the first deal: %d, %d, %d and %d of %d, off by %.1e%s", own, other, same, late, tested, off, err.c_str()));
  }
  // 7f. Short searches shared out by halves (halve): the better half goes on after every round, two reach the end,
  //     and what is chosen is about as good as the best by a search many times as long.
  {
    EngineConfig ec;
    std::string err;
    bool ok = EngineConfig::parse("champion:halve=1", ec, err) && ec.sim.halve;
    SimParams sp = ec.sim;
    sp.threads = std::min(2, std::max(1, threads));
    sp.time_limit = 600;
    sp.max_iterations = 640;
    sp.min_iterations = 1 << 30;  // without the search's own test, so that only the rounds drop anybody
    int tested = 0, halved = 0, cut = 0, rounds = 0, better = 0;
    double lost = 0;
    long work = 0, uniform = 0;
    Rng rr(37);
    Game g;
    g.reset(rr);
    for (int turn = 0; ok && turn < 10 && !g.over; ++turn) {
      const Position P = Position::from_game(g);
      if (P.bag_n > sp.playout_bag) {
        sp.seed = 11 + (u64)turn;
        const std::vector<Move> cands = eng().simulator().candidates(P, 20);
        const SimResult sr = eng().simulator().run(P, cands, sp);
        std::map<int, int> at;  // iterations: how many candidates stopped there
        int in = 0;
        for (const auto& c : sr.cands) {
          ++at[c.n];
          in += c.n > 0;
          work += c.n;
          uniform += 640;
        }
        ++tested;
        cut += in < (int)cands.size();
        // Those that went on after the first round had done better in its deals than those that stopped there.
        int first = 640, went = 0, stopped = 0;
        for (const auto& c : sr.cands)
          if (c.n > 0) first = std::min(first, c.n);
        double on = 0, out = 0;
        for (const auto& c : sr.cands) {
          double sum = 0;
          for (int k = 0; c.n > 0 && k < first; ++k) sum += c.win[(size_t)k] + sp.equity_tiebreak * c.eq[(size_t)k];
          if (c.n > first) on += sum, ++went;
          else if (c.n > 0) out += sum, ++stopped;
        }
        if (went && stopped) ++rounds, better += on / went > out / stopped;
        // Two reach the end, and the others stop where a round does: at a share of the 640.
        int field = in, parts = 1;
        while ((2 << (parts - 1)) < field) ++parts;
        bool ends = at[640] == 2 && sr.cands[0].n == 640 && sr.cands[1].n == 640;
        for (int k = 1; ends && k < parts; ++k, field = (field + 1) / 2) ends = at[640 * k / parts] == field / 2;
        halved += ends;
        SimParams longer = sp;
        longer.halve = false;
        longer.max_iterations = 4000;
        longer.seed = 1000 + (u64)turn;
        const SimResult judge = eng().simulator().run(P, cands, longer);
        double best = -1e9, mine = -1e9;
        for (const auto& c : judge.cands) {
          best = std::max(best, c.objective(true, sp.equity_tiebreak));
          if (c.move.same_as(sr.cands[0].move)) mine = c.objective(true, sp.equity_tiebreak);
        }
        lost += best - mine;
      }
      g.apply(lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), rr);
    }
    check(tested >= 8 && halved == tested && cut >= 1 && rounds >= 5 && better == rounds && work * 3 < uniform && lost / tested < 0.01,
          fmt("short searches by halves: %d of %d end with two moves, the better half went on in %d of %d, %.0f%% of the work, %.4f a move lost",
              halved, tested, better, rounds, 100.0 * (double)work / (double)std::max(1L, uniform), lost / std::max(1, tested)));
  }
  // 7g. Which searches are shared out by halves: those for a move to play of up to a second of one thread's time, and the
  //     champion's of 3 s and more, which look four plies ahead, unless an option says otherwise.  And no batch of a search
  //     is planned to take more than half of the time left to it.
  {
    const struct {
      const char* player;
      int threads;
      const char* include;
      bool halved;
      int plies;
    } cases[] = {{"champion:time=1,iters=8", 1, "", true, 2},          {"champion:time=1.01,iters=8", 1, "", false, 2},
                 {"champion:time=0.5,iters=8", 2, "", true, 2},        {"champion:time=0.6,iters=8", 2, "", false, 2},
                 {"champion:time=0.5,iters=8,halve=0", 1, "", false, 2}, {"champion:time=2,iters=8,halve=1", 1, "", true, 2},
                 {"champion:time=0.5,iters=8", 1, "pass", false, 2},   {"champion:time=3,iters=8", 1, "", true, 4},
                 {"champion:time=1.5,iters=8", 2, "", true, 4},        {"champion:time=2.99,iters=8", 1, "", false, 2},
                 {"champion:time=9,iters=8,plies=2", 1, "", false, 2}, {"champion:time=9,iters=8,halve=0", 1, "", false, 2},
                 {"champion:time=9,iters=8", 1, "pass", false, 2},     {"sim:time=9,iters=8", 1, "", false, 2}};
    Rng rr(47);
    Game g;
    g.reset(rr);
    const Position P = Position::from_game(g);
    int right = 0, tested = 0;
    std::string err;
    for (const auto& c : cases) {
      EngineConfig ec;
      if (!EngineConfig::parse(c.player, ec, err)) break;
      ec.threads = c.threads;
      ec.include = c.include;
      const Decision D = eng().choose(P, ec);
      const bool halved = D.info.find("\"halve\":1") != std::string::npos;
      ++tested;
      right += D.method == "simulation" && halved == c.halved && D.info.find(fmt("\"plies\":%d,", c.plies)) != std::string::npos;
    }
    int plans = 0, long_ones = 0, idle = 0;
    for (int iters = 2; iters < 40000; iters += iters / 3 + 1)
      for (double left : {-0.01, 0.0, 0.0004, 0.01, 0.09, 0.9, 20.0})
        for (double per : {1e-9, 0.00002, 0.0002, 0.0035})
          for (int n : {1, 4}) {
            const int batch = Simulator::next_batch(iters, left, per, 48, n);
            ++plans;
            long_ones += batch > n && batch - 1 > 0.5 * std::max(0.0, left) / std::max(1e-7, per);
            idle += batch < n || (left > 1 && per < 0.001 && batch < 48);
          }
    check(right == tested && tested == 14 && plans > 500 && !long_ones && !idle,
          fmt("which searches are shared out by halves: %d of %d right; %d batches planned, %d too long, %d too short%s", right, tested, plans,
              long_ones, idle, err.c_str()));
  }
  // 7h. With 2 to 7 tiles in the bag the choice is among all legal moves (wide).  The deals are as even as they say; every
  //     legal move is tried, the last three or four on every deal and the others to the end of a round; the threads make no
  //     difference; what is chosen is no worse than the choice among the 30 moves of highest static equity; a move asked about is
  //     tried as often as the best, and moves listed by the caller are tried alone; and with no time at all, or told to stop, it
  //     still names a legal move.  A hint names the move the engine would play, and a review calls that one the best.
  {
    std::vector<Position> late;  // one position for each number of tiles, from games by static play
    std::vector<Game> games;
    for (u64 seed = 1; seed < 40 && late.size() < 6; ++seed) {
      Rng rr(seed);
      Game g;
      g.reset(rr);
      while (!g.over) {
        const Position P = Position::from_game(g);
        if (P.bag_n < 2) break;
        if (P.bag_n <= 7 && std::none_of(late.begin(), late.end(), [&](const Position& Q) { return Q.bag_n == P.bag_n; })) {
          late.push_back(P);
          games.push_back(g);
          break;
        }
        g.apply(lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), rr);
      }
    }
    int uneven = 0;
    for (const Position& P : late) {
      const int n = P.unseen.n, b = P.bag_n, all = b == 2 ? 72 : b == 3 ? 720 : 3 * n;
      Position Q = P;  // as many different tiles as there are places
      Q.unseen = Rack();
      for (int L = 0; L < n; ++L) Q.unseen.add(L);
      std::set<std::vector<int>> seen;
      std::vector<int> times((size_t)(b * n), 0);
      for (int k = 0; k < all; ++k) {
        Simulator::Deal D;
        Simulator::make_even_deal(Q, 99, k, D);
        std::vector<int> bag(D.bag, D.bag + D.bag_n), dealt(D.opp, D.opp + D.opp_n);
        dealt.insert(dealt.end(), bag.begin(), bag.end());
        std::sort(dealt.begin(), dealt.end());
        uneven += (int)dealt.size() != n || D.bag_n != b || std::unique(dealt.begin(), dealt.end()) != dealt.end();
        for (int i = 0; i < b && i < D.bag_n; ++i) ++times[(size_t)(i * n + bag[(size_t)i])];
        if (k % n == n - 1)  // after every circle
          for (int x : times) uneven += x != k / n + 1;
        seen.insert(bag);
      }
      if (b <= 3) uneven += (int)seen.size() != all;
    }
    EngineConfig wide, narrow;
    std::string err;
    bool ok = EngineConfig::parse("champion:time=600,iters=64,seed=5,inf=0", wide, err) &&
              EngineConfig::parse("champion:time=600,iters=120,seed=5,inf=0,wide=0", narrow, err) && late.size() == 6;
    int began = 0, tried = 0, same = 0, other = 0, legal_in_time = 0, hints = 0, best = 0, judged = 0, worse = 0;
    double gained = 0;
    const Game game_was = game;
    const int human_was = ui_human;
    const EngineConfig cfg_was = cfg;
    for (size_t i = 0; ok && i < late.size(); ++i) {
      const Position& P = late[i];
      std::vector<Move> legal;
      MoveGen(&lex, &leaves).generate_all(P.board, P.rack, Simulator::ctx_for(P), legal);
      const auto is_legal = [&](const Move& m) { return std::any_of(legal.begin(), legal.end(), [&](const Move& x) { return x.same_as(m); }); };
      wide.threads = 1;
      const Decision D = eng().choose(P, wide);
      began += D.info.find(fmt("\"wide\":%d,", (int)std::min<size_t>(5000, legal.size()))) != std::string::npos;
      wide.threads = 3;
      same += eng().choose(P, wide).move.same_as(D.move);
      const Decision S = eng().choose(P, narrow);
      const std::vector<Move> thirty = eng().simulator().candidates(P, 30);
      const SimResult every = eng().simulator().widen(P, wide.sim, nullptr, legal.size());
      size_t field = every.cands.size();
      int rounds = 1;
      while (field > ((size_t)2 << rounds)) ++rounds;
      bool ends = field == std::min<size_t>(5000, legal.size()) && every.cands[0].move.same_as(D.move);
      for (int r = 1; r <= rounds; ++r) {  // the worst of them had the deals of the first round, and so on
        const size_t on = r < rounds ? std::max<size_t>(2, (field + 1) / 2) : 0;
        for (size_t c = on; c < field; ++c) ends &= every.cands[c].n == std::max(1, 64 * r / rounds) && is_legal(every.cands[c].move);
        field = on;
      }
      tried += ends;
      if (!S.move.same_as(D.move)) {
        double win[2], spread[2];
        const Move* two[2] = {&D.move, &S.move};
        for (int k = 0; k < 2; ++k) eng().simulator().look_ahead(P, *two[k], gen, 1000, 600, 77, win[k], spread[k]);
        gained += win[0] - win[1];
      }
      EngineConfig named = wide, listed = wide, quick = wide;
      const Move worst = *std::min_element(legal.begin(), legal.end(), [](const Move& a, const Move& b) { return a.equity < b.equity; });
      named.include = move_str(P.board, worst);
      listed.cands = thirty;
      quick.sim.time_limit = 0;
      const Decision N = eng().choose(P, named), T = eng().choose(P, listed);
      const auto row = std::find_if(N.rows.begin(), N.rows.end(), [&](const DecisionRow& r) { return r.move.same_as(worst); });
      other += S.info.find("\"wide\"") == std::string::npos && N.move.same_as(D.move) && row != N.rows.end() && row->iterations == N.rows[0].iterations &&
               T.info.find(fmt("\"wide\":%d,", (int)thirty.size())) != std::string::npos;
      cfg = wide;
      game = games[i];
      ui_human = game.turn;
      std::ostringstream said;
      std::streambuf* const out = std::cout.rdbuf(said.rdbuf());
      cmd_ui({"hint", "600"}, "hint 600");
      std::cout.rdbuf(out);
      hints += said.str().find("\"best\":" + json_str(move_str(P.board, D.move)) + ",") != std::string::npos;
      ReviewVerdict v, w;
      best += review_position(P, D.move, 600, v) && v.best.same_as(D.move) && v.win_loss == 0 && v.played_win == v.best_win;
      judged += review_position(P, worst, 600, w) && w.best.same_as(D.move) && w.win_loss == std::max(0.0, w.best_win - w.played_win) && w.win_err >= 0 && !w.exact;
      worse += w.win_loss > 0.01;
      legal_in_time += is_legal(eng().choose(P, quick).move);
      g_stopped = steady_s();
      legal_in_time += is_legal(eng().choose(P, wide).move);
      g_stopped = 0;
    }
    game = game_was;
    ui_human = human_was;
    cfg = cfg_was;
    const int m = (int)late.size();
    // Some of these games are as good as decided, and then no move costs anything: one position where the last move does is enough.
    check(hints == m && best == m && judged == m && worse >= 1,
          fmt("2 to 7 tiles in the bag: of %d positions, a hint names the engine's move in %d; a review calls that the best in %d, judges the last by static equity beside it in %d "
              "and finds that worse in %d", m, hints, best, judged, worse));
    check(ok && !uneven && began == m && tried == m && same == m && other == m && legal_in_time == 2 * m && gained > -0.03 * m,
          fmt("2 to 7 tiles in the bag: all legal moves begin in %d of %d, each to the end of a round in %d, the same on three threads in %d, "
              "%+.3f a move by other deals; %d uneven deals, moves named or listed right in %d, %d of %d in no time%s",
              began, m, tried, same, gained / std::max(1, m), uneven, other, legal_in_time, 2 * m, err.c_str()));
  }
  // 7i. With 2 or 3 tiles in the bag and a second for the move, or 4 and three, LateSolver chooses.  It takes all the sets of tiles that there
  //     are, equal ones as often as they come, and every tile about equally often at any time; the replies it looks at are the
  //     generator's best; its verdict on a move, with the endgames searched to the end, is that of a plain calculation with every
  //     draw, and what it says after a real search is near it; it chooses on one thread and on three; a search that is shorter,
  //     counts its iterations or is about more than the best move goes the other way; and with no time, or told to stop, before
  //     the search or in the middle of it, there still is a legal move.
  {
    std::vector<Position> late;  // with 4 tiles in the bag, with 3, and ten with 2, from close games by static play
    for (int want = 4; want >= 2; --want)
      for (u64 seed = 100; seed < 2000 && late.size() < (want == 4 ? 1u : want == 3 ? 2u : 12u); ++seed) {
        Rng rr(seed);
        Game g;
        g.reset(rr);
        while (!g.over) {
          const Position P = Position::from_game(g);
          if (P.bag_n < want) break;
          if (P.bag_n == want && std::abs(P.spread()) <= 30) {
            late.push_back(P);
            break;
          }
          g.apply(lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), rr);
        }
      }
    const auto choose = [](int n, int k) {
      int c = 1;
      for (int i = 0; i < k; ++i) c = c * (n - i) / (i + 1);
      return c;
    };
    int wrong = 0;  // sets
    for (size_t i = 0; i < std::min<size_t>(3, late.size()); ++i)
      for (const bool all_different : {true, false}) {
        const Position& P = late[i];
        Rack unseen = P.unseen;
        if (all_different) {
          unseen = Rack();
          for (int L = 0; L < P.unseen.n; ++L) unseen.add(L);
        }
        std::vector<LateSolver::Set> sets;
        std::vector<int> order;
        Rng rr(7);
        LateSolver::make_sets(unseen, P.bag_n, rr, sets, order);
        wrong += (int)order.size() != choose(unseen.n, P.bag_n);
        std::set<std::string> seen;
        std::vector<int> often(sets.size(), 0), times((size_t)NLET, 0);
        for (int id : order) {
          if (id < 0 || id >= (int)sets.size()) {
            ++wrong;
            break;
          }
          ++often[(size_t)id];
          for (u8 L : sets[(size_t)id].bag) ++times[L];
          const auto ends = std::minmax_element(times.begin(), times.begin() + unseen.n);
          if (all_different) wrong += *ends.second - *ends.first > 2;
        }
        for (size_t k = 0; k < sets.size(); ++k) {
          Rack bag, both = sets[k].opp;
          for (u8 L : sets[k].bag) bag.add(L);
          both.add_all(bag);
          int ways = 1;
          for (int L = 0; L < NLET; ++L) ways *= choose(unseen.c[L], bag.c[L]);
          wrong += bag.n != P.bag_n || std::memcmp(both.c, unseen.c, sizeof both.c) != 0 || often[k] != ways || !seen.insert(bag.str()).second;
        }
      }
    // Our chance of winning after m, by plain calculation with 2 tiles in the bag (below 0: the opponent would pass).
    const auto plainly = [&](const Position& P, const Move& m) {
      std::vector<int> t;
      for (int L = 0; L < NLET; ++L) t.insert(t.end(), (size_t)P.unseen.c[L], L);
      EndgameParams ep;
      ep.max_nodes = 20000;
      ep.tt_bits = FIXED_TT_BITS;
      double wins = 0;
      int draws = 0;
      for (size_t i = 0; i < t.size(); ++i)
        for (size_t j = 0; j < t.size(); ++j) {  // t[i] is drawn first, then t[j]
          if (i == j || (m.ntiles > 1 && i > j)) continue;
          Board b = P.board;
          b.place(lex, m);
          Rack us = P.rack, opp = P.unseen;
          us.sub_all(m.used());
          us.add(t[i]);
          opp.sub(t[i]);
          opp.sub(t[j]);
          int lead = P.spread() + m.score;
          if (m.ntiles > 1) {
            us.add(t[j]);
            lead -= eng().endgame().solve(b, opp, us, m.score ? 0 : P.zeros + 1, ep).value;
          } else {
            const Move r = eng().late().reply_to(m, opp);
            if (r.type != MT_PLACE) return -1.0;
            b.place(lex, r);
            opp.sub_all(r.used());
            opp.add(t[j]);
            lead -= r.score;
            lead += eng().endgame().solve(b, us, opp, 0, ep).value;
          }
          wins += lead > 0 ? 1 : lead == 0 ? 0.5 : 0;
          ++draws;
        }
      return wins / draws;
    };
    int solved = 0, lists = 0, other = 0, unready = 0, compared[2] = {0, 0};
    double off[2] = {0, 0}, near = 0;  // the largest differences from the plain calculation: the verdict's, for moves that empty the bag and for those that leave one tile; the search's
    EngineConfig cfg;
    std::string err, said;
    bool ok = EngineConfig::parse("champion:time=600,seed=5", cfg, err) && late.size() == 12;
    for (size_t i = 2; ok && i < late.size() && (!compared[0] || !compared[1]); ++i) {
      const Position& P = late[i];
      const LateResult R = eng().late().solve(P, 600, 1, 5);
      for (const auto& r : R.rows) {
        const int k = r.move.type != MT_PLACE ? 2 : r.move.ntiles > 1 ? 0 : 1;
        if (k == 2 || r.sets < R.sets || compared[k] >= 2) continue;
        const double plain = plainly(P, r.move);
        if (plain < 0) continue;
        ++compared[k];
        const double full = eng().late().chance_after(r.move);
        off[k] = std::max(off[k], std::fabs(plain - full));
        near = std::max(near, std::fabs(plain - r.win));
        said += fmt(" %s %.3f %.3f %.3f", move_str(P.board, r.move).c_str(), r.win, full, plain);
      }
    }
    for (size_t i = 0; ok && i < 3; ++i) {
      const Position& P = late[i];
      std::vector<Move> legal, best;
      gen.generate_all(P.board, P.rack, Simulator::ctx_for(P), legal);
      sort_by_equity(legal);
      const auto is_legal = [&](const Move& m) { return std::any_of(legal.begin(), legal.end(), [&](const Move& x) { return x.same_as(m); }); };
      Rack pool = P.rack;
      pool.add_all(P.unseen);
      eng().endgame().best_plays(P.board, P.rack, pool, gen, P.bag_n, 10, best);
      lists += best.size() != std::min<size_t>(10, legal.size());
      for (size_t k = 0; k < best.size(); ++k)
        lists += !is_legal(best[k]) || std::fabs(best[k].equity - legal[k].equity) > 1e-3 || std::fabs(gen.equity_of(best[k], P.rack, Simulator::ctx_for(P)) - best[k].equity) > 1e-3;
      if (P.bag_n > 2) cfg.sim.time_limit = P.bag_n == 3 ? 2 : 3;
      for (const int threads : {1, 3}) {
        cfg.threads = cfg.sim.threads = threads;
        const Decision D = eng().choose(P, cfg);
        solved += D.method == "pre-endgame" && is_legal(D.move) && D.rows.size() > 1 && D.rows[0].win >= 0 && D.rows[0].win <= 1 && !D.exact &&
                  D.info.find(fmt("\"sets\":%d,", choose(P.unseen.n, P.bag_n))) != std::string::npos;
      }
      cfg.threads = cfg.sim.threads = 1;
      cfg.sim.time_limit = 600;
      if (P.bag_n == 2) {  // a move asked about is among the rows, tried on as many sets as the best
        const LateResult R = eng().late().solve(P, 600, 1, 5, {legal.back()});
        const auto row = std::find_if(R.rows.begin(), R.rows.end(), [&](const LateResult::Row& r) { return r.move.same_as(legal.back()); });
        other += row == R.rows.end() || row->sets != R.sets || R.rows[0].sets != R.sets || std::fabs(row->win - eng().late().chance_after(legal.back())) > 0.03;
      }
      unready += !eng().late().solve(P, 0, 1).rows.empty();
      g_stopped = steady_s();
      const Decision none = eng().choose(P, cfg);
      g_stopped = 0;
      unready += !is_legal(none.move) || none.method == "pre-endgame";
      const double t = steady_s();
      std::thread stopper([]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
        g_stopped = steady_s();
      });
      unready += !is_legal(eng().choose(P, cfg).move) || steady_s() - t > 60;
      stopper.join();
      g_stopped = 0;
      const auto asks = [&](const std::string& spec) {
        EngineConfig c;
        ok &= EngineConfig::parse(spec, c, err);
        return Engine::solves_late(P, c);
      };
      other += asks("champion:time=1") != (P.bag_n <= 3) || asks("champion:time=2.8") != (P.bag_n <= 3) || !asks("champion:time=3") || !asks("champion:time=1,threads=3") ||
               asks("champion:time=0.5,threads=8") || asks("champion:time=0.9,pre=4") || !asks("champion:time=3,wide=0,pre=4") || asks("champion:time=9,pre=3") != (P.bag_n <= 3) ||
               asks("champion:time=9,pre=0") || asks("champion:time=9,wide=0") || asks("champion:time=9,iters=100") || asks("champion:pre=4,iters=100,time=9") || asks("champion:time=9,win=0") ||
               asks("champion:time=9,cands=50") || asks("champion:time=9,pre=2") != (P.bag_n == 2) || asks("sim:time=9") || asks("static+:time=9");
      EngineConfig named = cfg, listed = cfg, known = cfg;
      named.include = move_str(P.board, legal[0]);
      listed.cands = legal;
      known.opp_has.add(1);
      other += !Engine::solves_late(P, named) || Engine::solves_late(P, listed) || Engine::solves_late(P, known);
      named.sim.time_limit = 0.3;  // about a named move it is asked in less time
      other += Engine::solves_late(P, named) != (P.bag_n <= 3);
      named.threads = 2;
      other += !Engine::solves_late(P, named);
      Position five = P;
      five.bag_n = 5;
      other += Engine::solves_late(five, cfg);
    }
    check(ok && !wrong && solved == 6 && !lists && !unready && !other && compared[0] > 0 && compared[1] > 0 && std::max(off[0], off[1]) < 0.03 && near < 0.15,
          fmt("2, 3 and 4 tiles in the bag: solved in %d of 6; %d wrong sets, %d replies not the generator's, %d other searches wrong, %d not ready in no time; "
              "verdict on %d moves within %.3f of a plain calculation, on %d that leave a tile within %.3f, a search within %.3f:%s%s",
              solved, wrong, lists, other, unready, compared[0], off[0], compared[1], off[1], near, said.c_str(), err.c_str()));
  }
  // 7j. Which searches play out to the end of the game: the champion's of 1 s to 3 s of one thread's time from 20 tiles in the
  //     bag, longer ones from 13, all others from 7, unless an option says otherwise.
  {
    const struct {
      const char* player;
      int threads;
      const char* include;
      int from;
    } cases[] = {{"champion:time=1,iters=8", 1, "", 20},     {"champion:time=0.99,iters=8", 1, "", 7},
                 {"champion:time=0.5,iters=8", 2, "", 20},   {"champion:time=2.99,iters=8", 1, "", 20},
                 {"champion:time=3,iters=8", 1, "", 13},     {"champion:time=1,iters=8", 1, "pass", 7},
                 {"champion:time=1,iters=8,playout=7", 1, "", 7}, {"champion:time=1,iters=8,plies=2", 1, "", 7},
                 {"sim:time=1,iters=8", 1, "", 7}};
    std::vector<Position> at(31);  // one with every number of tiles in the bag from 5 to 30, as far as three games have them
    bool have[31] = {};
    Rng rr(53);
    for (int k = 0; k < 3; ++k) {
      Game g;
      g.reset(rr);
      while (!g.over && g.bag.n >= 5) {
        const Position P = Position::from_game(g);
        if (P.bag_n <= 30) at[P.bag_n] = P, have[P.bag_n] = true;
        const std::vector<Move> best = eng().simulator().candidates(P, 1);
        g.apply(lex, best.empty() ? Move() : best[0], rr);
      }
    }
    int right = 0, tested = 0, between = 0;
    std::string err;
    for (int bag = 5; bag <= 30; ++bag)
      for (const auto& c : cases) {
        EngineConfig ec;
        if (!have[bag] || !EngineConfig::parse(c.player, ec, err)) continue;
        ec.inference = false;
        ec.threads = c.threads;
        ec.include = c.include;
        const Decision D = eng().choose(at[bag], ec);
        ++tested;
        between += bag > 7 && bag <= 20;
        right += D.info.find(bag <= c.from ? "\"phase\":\"playout\"" : "\"phase\":\"sim\"") != std::string::npos;
      }
    check(right == tested && tested >= 60 && between >= 27,
          fmt("which searches play out to the end: %d of %d right, %d of them with 8 to 20 tiles in the bag%s", right, tested, between, err.c_str()));
  }
  // 8. Inference cut short by the clock weighs a fair sample of the opponent's possible
  //    leaves, not the first ones in letter order (which hold mostly blanks and A's).
  {
    Position P;
    Move om;
    std::string err;
    const bool parsed = parse_move(P.board, "8D TRAIN", om, err) && Rack::parse("EIOURST", P.rack);
    double worst = 1e9;
    size_t full_n = 0, cut_n = 0;
    bool tiny_empty = false;
    if (parsed) {
      om.score = score_move(P.board, om);
      P.board_before_opp = P.board;
      P.board.place(lex, om);
      P.opp_score = om.score;
      P.has_opp_last = true;
      P.opp_last = om;
      P.derive();
      // Share of the leaves weighed that hold each letter.  It depends only on which leaves
      // were weighed, not on their weights, so the check is the same for every lexicon.
      auto holds = [](const OppModel& M) {
        std::array<double, NLET> h{};
        for (const Rack& r : M.leaves)
          for (int L = 0; L < NLET; ++L)
            if (r.c[L]) h[L] += 1.0 / M.leaves.size();
        return h;
      };
      InferenceParams ip;
      ip.time_limit = 1e9;
      const OppModel full = eng().inference().infer(P, ip);
      full_n = full.leaves.size();
      ip.max_evals = (int)(full_n * 2 / 5);
      const OppModel cut = eng().inference().infer(P, ip);
      cut_n = cut.leaves.size();
      if (!full.empty() && !cut.empty()) {
        const auto a = holds(full), b = holds(cut);
        worst = 0;
        for (int L = 0; L < NLET; ++L) worst = std::max(worst, std::fabs(a[L] - b[L]));
      }
      ip.max_evals = 10;  // too few leaves weighed to trust: no model
      tiny_empty = eng().inference().infer(P, ip).empty();
    }
    check(parsed && full_n > 100 && cut_n == full_n * 2 / 5 && worst < 0.06 && tiny_empty,
          fmt("inference cut short weighs a fair sample (%zu of %zu leaves; worst letter off by %.3f)", cut_n, full_n, worst));
  }
  // 9. The neural evaluator: two small nets of random weights on a made-up position, on the plain path and on
  //    this processor's, against numbers worked out apart from this program in double precision.
  //    (tools/test_nn_engine.py compares larger nets with PyTorch; this runs wherever the engine is built.)
  {
    const struct {
      const char* shape;
      size_t weights;
      u64 seed;
      float loss, draw, win, spread;
    } nets[] = {{"tokens=lines layers=2 width=48 heads=2 ff=8", 140029, 12, 0.241685f, 0.360516f, 0.397799f, 44.0250f},
                {"tokens=squares layers=2 width=32 heads=4 ff=4", 36877, 15, 0.318779f, 0.181298f, 0.499923f, -175.0705f}};
    bool ok = true;
    double worst = 0, worst_spread = 0;
    NeuralNet::Workspace ws;  // the same one for both: eval makes it fit
    for (const auto& c : nets) {
      Rng r(c.seed);
      Board b;
      for (int s = 0; s < NSQ; ++s) {
        const u32 kind = r.below(4);  // a tile, an empty square that takes some letters, or one that takes any
        if (kind == 0) {
          b.sq[s] = (u8)(1 + r.below(26));
          if (r.below(8) == 0) b.sq[s] |= BLANK_BIT;
          b.xchk[0][s] = b.xchk[1][s] = 0;
        } else if (kind == 1) {
          for (int d = 0; d < 2; ++d) b.xchk[d][s] = (u32)r.next() & ALL_LETTERS;
        }
      }
      Rack rack, unseen;
      Rack::parse("AEINRS?", rack);
      for (int L = 0; L < NLET; ++L) unseen.add(L, (int)r.below(5));
      std::vector<float> weights{7, 12, 1, 500, 500, 200, 100, 7, 6};  // the input scales come first
      while (weights.size() < c.weights) weights.push_back((float)(0.8 * (2 * r.uniform() - 1)));
      std::string file = std::string("tilefish-nn v1 ") + c.shape + " lexicon=none sha256=none\n", err;
      file.append(reinterpret_cast<const char*>(weights.data()), weights.size() * sizeof(float));
      NeuralNet net;
      ok = ok && !net.parse(file.substr(0, file.size() - 1), err) && !net.loaded() && net.parse(file, err);
      if (!ok) break;
      for (const NetKernels* path : {&NET_PLAIN, &net_kernels()}) {
        net.kernels = path;
        const NetEval e = net.eval(b, rack, unseen, 213, 187, unseen.n - RACK_SIZE, RACK_SIZE, 1, ws);
        const double off = std::max({std::fabs(e.loss - c.loss), std::fabs(e.draw - c.draw), std::fabs(e.win - c.win)});
        const double off_spread = std::fabs(e.spread - c.spread);
        ok = ok && off < 1e-5 && off_spread < 0.01;  // (false for a NaN as well)
        worst = std::max(worst, off);
        worst_spread = std::max(worst_spread, off_spread);
      }
    }
    check(ok, fmt("neural evaluator: two small nets, plain and %s, off by at most %.1e and %.4f points", net_kernels().name,
                  worst, worst_spread));
  }
  std::cout << (failures ? fmt("SELF-TEST FAILED (%d problem(s))\n", failures) : std::string("All self-tests passed.\n"));
  if (failures) exit_code = 1;
}

// Endgame checks: (1) the solver's move source equals full move generation along
// random lines of play; (2) solved values equal plain minimax on small endgames.
inline int App::cmd_verifyendgame(int n, bool quiet) {
  if (!need_lex()) return -1;
  MoveGen gen(&lex, &leaves);
  Rng r(4711);
  int src_bad = 0, val_bad = 0, tested = 0, small = 0;
  while (tested < n) {
    Game G;
    G.reset(r);
    while (!G.over && G.bag.n > 0) {
      Position P = Position::from_game(G);
      G.apply(lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), r);
    }
    if (G.over) continue;
    Position P = Position::from_game(G);
    EndgameSolver es(&lex, 18);
    src_bad += es.check_move_source(P.board, P.rack, P.unseen, r, 6);
    ++tested;
    // small endgames (few tiles left): exact value vs minimax
    Game H = G;
    while (!H.over && (H.rack[0].n > 3 || H.rack[1].n > 3)) {
      Position Q = Position::from_game(H);
      H.apply(lex, gen.generate_best(Q.board, Q.rack, Simulator::ctx_for(Q)), r);
    }
    if (H.over) continue;
    Position Q = Position::from_game(H);
    EndgameParams ep;
    ep.time_limit = 60;
    ep.tt_bits = 18;
    ep.threads = 1 + (small % 2);
    const EndgameResult er = es.solve(Q.board, Q.rack, Q.unseen, Q.zeros, ep);
    Rack rr[2] = {Q.rack, Q.unseen};
    const int bv = brute_endgame(lex, Q.board, rr, 0, 0, Q.zeros);
    ++small;
    if (bv != er.value || !er.solved) {
      ++val_bad;
      if (!quiet) std::cout << fmt("  value mismatch: %s vs %s: solver %d, minimax %d\n", Q.rack.str().c_str(), Q.unseen.str().c_str(), er.value, bv);
    }
  }
  if (!quiet)
    std::cout << fmt("verifyendgame: move source mismatches %d (in %d endgames); values: %d of %d small endgames wrong\n", src_bad,
                     tested, val_bad, small);
  return src_bad + val_bad;
}

// Checks that the fast best-move search (bounds, refinement, word maps) finds the
// same best equity as sorting the full move list, on random positions and racks
// (with and without blanks, in the midgame and with few tiles in the bag).
inline int App::cmd_verifybest(int npos, bool quiet) {
  if (!need_lex()) return -1;
  MoveGen fast(&lex, &leaves), full(&lex, &leaves);
  Rng r(123457);
  int bad = 0, done = 0;
  while (done < npos) {
    Game g;
    g.reset(r);
    const int moves = (int)r.below(22);
    for (int k = 0; k < moves && !g.over; ++k) {
      Position P = Position::from_game(g);
      g.apply(lex, full.generate_best(P.board, P.rack, Simulator::ctx_for(P)), r);
    }
    if (g.over) continue;
    for (int t = 0; t < 4 && done < npos; ++t, ++done) {
      // random rack from the unseen tiles; sometimes force one or two blanks
      Rack pool = g.bag;
      pool.add_all(g.rack[0]);
      pool.add_all(g.rack[1]);
      Rack rack;
      const int want = t == 3 ? 1 + (int)r.below(7) : RACK_SIZE;
      while (rack.n < want && pool.n) rack.add(draw_tile(pool, r));
      // t == 1: at least one blank (two on every other position)
      const int blanks_wanted = t == 1 ? 1 + (done / 4) % 2 : 0;
      while (rack.c[BLANK] < blanks_wanted && rack.n > rack.c[BLANK]) {
        for (int L = 1; L < NLET; ++L)
          if (rack.c[L]) {
            rack.sub(L);
            rack.add(BLANK);
            break;
          }
      }
      EvalCtx ctx;
      ctx.bag = t == 2 ? (int)r.below(8) : 40;
      ctx.opp_face = ctx.bag == 0 ? 10 : 0;
      ctx.allow_exchange = ctx.bag >= RACK_SIZE;
      std::vector<Move> all;
      full.generate_all(g.board, rack, ctx, all);
      float want_eq = -1e30f;
      for (const auto& m : all) want_eq = std::max(want_eq, m.equity);
      const Move b = fast.generate_best(g.board, rack, ctx);
      Rack kept = rack;
      kept.sub_all(b.used());
      const bool legal = (b.type != MT_PLACE || score_move(g.board, b) == b.score) &&
                         fast.rest() == (b.is_pass() || (b.is_place() && ctx.bag == 0) ? 0.f : fast.leave_value(kept));
      if (std::fabs(b.equity - want_eq) > 1e-3 || !legal) {
        ++bad;
        if (!quiet && bad <= 10)
          std::cout << fmt("  mismatch: rack %s bag %d: fast %s (%.2f) vs full best %.2f%s\n", rack.str().c_str(), ctx.bag,
                           move_str(g.board, b).c_str(), b.equity, want_eq, legal ? "" : " [bad score]");
      }
    }
  }
  if (!quiet) std::cout << fmt("verifybest: %d positions, %d mismatches\n", npos, bad);
  return bad;
}

// Deterministic move-generation benchmark: positions from `games` static self-play
// games, best-move generation timed over `reps` passes.
inline void App::cmd_benchgen(int games, int reps, const std::string& mode) {
  if (!need_lex() || games <= 0 || reps <= 0) return;
  MoveGen gen(&lex, &leaves);
  gen.set_shadow(mode != "plain");
  // The positions come from games played by the plain generator, so every variant
  // is timed on exactly the same positions.
  MoveGen ref(&lex, &leaves);
  ref.set_shadow(false);
  std::vector<std::pair<Board, Rack>> pos;
  std::vector<int> bags;
  Rng r(4242);
  for (int g = 0; g < games; ++g) {
    Game G;
    G.reset(r);
    while (!G.over && G.bag.n > 0) {
      Position P = Position::from_game(G);
      pos.push_back({P.board, P.rack});
      bags.push_back(P.bag_n);
      G.apply(lex, ref.generate_best(P.board, P.rack, Simulator::ctx_for(P)), r);
    }
  }
  double checksum = 0;
  const double t0 = now_s();
  for (int k = 0; k < reps; ++k)
    for (size_t i = 0; i < pos.size(); ++i) {
      EvalCtx ctx;
      ctx.bag = bags[i];
      ctx.allow_exchange = bags[i] >= RACK_SIZE;
      checksum += gen.generate_best(pos[i].first, pos[i].second, ctx).equity;
    }
  const double t = now_s() - t0;
  std::cout << fmt("best move: %.1f us/position over %zu positions x %d (checksum %.3f); spans searched %.1f of %.1f\n",
                   1e6 * t / (pos.size() * reps), pos.size(), reps, checksum / reps, (double)gen.spans_searched / (pos.size() * reps),
                   (double)gen.spans_listed / (pos.size() * reps));
}

// Endgame solver: n endgames from static self-play (bag empty, both racks full-ish),
// each solved with a time limit; reports how many were proven and how fast.  The games
// are played by the plain generator, so every build is timed on the same endgames (the
// fast search may break ties between equal plays differently).
inline void App::cmd_benchendgame(int n, double secs) {
  if (!need_lex() || n <= 0) return;
  MoveGen gen(&lex, &leaves);
  gen.set_shadow(false);
  Rng r(31337);
  int solved = 0, done = 0;
  double tsum = 0, tmax = 0;
  long nodes = 0;
  std::vector<double> times;
  EndgameSolver es(&lex, 20);  // one for all, as the engine keeps one
  while (done < n) {
    Game G;
    G.reset(r);
    while (!G.over && G.bag.n > 0) {
      Position P = Position::from_game(G);
      G.apply(lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), r);
    }
    if (G.over) continue;
    Position P = Position::from_game(G);
    EndgameParams ep;
    ep.time_limit = secs;
    ep.threads = threads;
    const EndgameResult er = es.solve(P.board, P.rack, P.unseen, P.zeros, ep);
    ++done;
    solved += er.solved;
    tsum += er.seconds;
    tmax = std::max(tmax, er.seconds);
    nodes += er.nodes;
    times.push_back(er.seconds);
    std::cout << fmt("  %2d. %-8s vs %-8s  %s %+4d  depth %2d  %8ld nodes  %6.2fs\n", done, P.rack.str().c_str(), P.unseen.str().c_str(),
                     er.solved ? "solved" : "open  ", er.value, er.depth, er.nodes, er.seconds);
  }
  std::sort(times.begin(), times.end());
  std::cout << fmt("endgames: %d/%d solved within %.1fs; mean %.2fs, median %.2fs, max %.2fs, %.0f nodes/s\n", solved, n, secs,
                   tsum / n, times[n / 2], tmax, nodes / std::max(1e-9, tsum));
}

// Simulation throughput on a fixed early-midgame position (single thread).
// With `iters` > 0 the run is a fixed number of iterations (deterministic, for
// profiling) instead of a fixed time.
inline void App::cmd_benchsim(double secs, int nthreads, int iters) {
  if (!need_lex()) return;
  MoveGen gen(&lex, &leaves);
  Game G;
  Rng rr(5);
  G.reset(rr);
  for (int k = 0; k < 5; ++k) {
    Position P = Position::from_game(G);
    G.apply(lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), rr);
  }
  Position P = Position::from_game(G);
  SimParams sp;
  sp.threads = std::max(1, nthreads);
  sp.time_limit = iters > 0 ? 1e9 : secs;
  sp.max_iterations = iters > 0 ? iters : 1000000;
  sp.prune_z = 100;
  sp.seed = 99;
  Simulator& sim = eng().simulator();
  const auto cands = sim.candidates(P, 10);
  const SimResult R = sim.run(P, cands, sp);
  double checksum = 0;  // with fixed iterations on one thread: identical across builds that play identically
  for (const auto& c : R.cands) checksum += c.mean_eq() + 100 * c.mean_win();
  std::cout << fmt("simulation (rack %s, bag %d, %d thread(s)): %.0f plies/s  (%d iterations x %zu candidates, %ld plies in %.1fs; checksum %.4f)\n",
                   P.rack.str().c_str(), P.bag_n, sp.threads, R.positions / R.seconds, R.iterations, cands.size(), R.positions,
                   R.seconds, checksum);
}

inline void App::cmd_bench() {
  if (!need_lex()) return;
  MoveGen gen(&lex, &leaves);
  std::vector<std::pair<Board, Rack>> pos;
  Rng r(4242);
  for (int g = 0; g < 30; ++g) {
    Game G;
    G.reset(r);
    while (!G.over && G.bag.n > 0) {
      Position P = Position::from_game(G);
      pos.push_back({P.board, P.rack});
      G.apply(lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), r);
    }
  }
  std::vector<Move> mv;
  mv.reserve(20000);
  double t0 = now_s();
  long moves = 0;
  for (auto& p : pos) {
    mv.clear();
    EvalCtx ctx;
    ctx.bag = 40;
    gen.generate_all(p.first, p.second, ctx, mv);
    moves += (long)mv.size();
  }
  const double t_all = now_s() - t0;
  t0 = now_s();
  for (auto& p : pos) {
    EvalCtx ctx;
    ctx.bag = 40;
    (void)gen.generate_best(p.first, p.second, ctx);
  }
  const double t_best = now_s() - t0;
  std::cout << fmt("move generation over %zu midgame positions:\n", pos.size());
  std::cout << fmt("  all moves : %7.1f us/position  (%.0f moves/position, %.2fM moves/s)\n", 1e6 * t_all / pos.size(),
                   (double)moves / pos.size(), moves / t_all / 1e6);
  std::cout << fmt("  best move : %7.1f us/position  (shadow pruning)\n", 1e6 * t_best / pos.size());
  // simulation throughput
  {
    Game G;
    Rng rr(5);
    G.reset(rr);
    for (int k = 0; k < 5; ++k) {
      Position P = Position::from_game(G);
      G.apply(lex, gen.generate_best(P.board, P.rack, Simulator::ctx_for(P)), rr);
    }
    Position P = Position::from_game(G);
    SimParams sp;
    sp.threads = threads;
    sp.time_limit = 3;
    sp.max_iterations = 100000;
    sp.prune_z = 100;  // no pruning: pure throughput
    Simulator& sim = eng().simulator();
    const auto cands = sim.candidates(P, 10);
    const SimResult R = sim.run(P, cands, sp);
    std::cout << fmt("  simulation: %.0f plies/s on %d thread(s)  (%d iterations x %zu candidates in %.1fs)\n",
                     R.positions / R.seconds, threads, R.iterations, cands.size(), R.seconds);
  }
}

}  // namespace tf

// =====================================================================================
// §21  main
// =====================================================================================

#ifdef __EMSCRIPTEN__
// Browser build (web/build.sh): the page's worker calls tf_run with ';'-separated
// commands and receives everything they printed.  One thread, no prompt.
extern "C" const char* tf_run(const char* commands) {
  static tf::App* app = nullptr;
  static std::string out;
  std::ostringstream sink;
  std::streambuf* saved = std::cout.rdbuf(sink.rdbuf());
  if (!app) {
    app = new tf::App();
    app->threads = app->cfg.threads = 1;
    app->quiet = true;
  }
  std::istringstream is(commands);
  std::string item;
  while (std::getline(is, item, ';')) app->execute(item);
  std::cout.rdbuf(saved);
  out = sink.str();
  return out.c_str();
}
#else
namespace tf {

// =====================================================================================
// §22  SIU: the open protocol between crossword-game programs and engines
// =====================================================================================
//
//  github.com/woogles-io/open-protocols, siu/siu.md, draft 0.3; docs/SIU.md says how to use it.
//  One thread reads the commands and a second one searches, so `stop`, `isready` and `quit` are
//  taken at any time.  Whatever the rest of the engine prints goes to stderr meanwhile.

class Siu {
 public:
  Siu(App& app, const std::string& lexicon) : app_(app), out_(std::cout.rdbuf(std::cerr.rdbuf())), lexicon_(lexicon) {}
  ~Siu() {
    halt();
    std::cout.rdbuf(out_.rdbuf());
  }

  void run(std::string line) {
    do {
      std::istringstream is(line);
      std::string word;
      if (!(is >> word)) continue;
      if (word == "quit") return;
      if (word == "stop") {
        if (busy_ && g_stopped == 0) g_stopped = steady_s();
      } else if (word == "isready") {
        if (preload_ && !busy_ && !ready_) {  // the word list an option named; a position names its own
          halt();
          need_lexicon(lexicon_);
          preload_ = false;
        }
        say("readyok");
      } else if (busy_) {
        error("busy");
      } else {
        halt();
        if (word == "siu") hello();
        else if (word == "setoption") set_option(split_ws(line));
        else if (word == "position") position(split_ws(line));
        else if (word == "go") go(split_ws(line));
        else if (word == "result") {
          error("unsupported-result", is >> word ? word : "");
          say("resultok");
        } else if (word != "siunewgame") error("unknown-command", word);
      }
    } while (std::getline(std::cin, line));
  }

  // An SIU move read strictly: the tiles already on the board in parentheses, and at least one placed.
  static bool read_move(const Board& b, const std::string& text, Move& m) {
    std::vector<std::string> f;
    std::istringstream is(text);
    for (std::string x; std::getline(is, x, '.');) f.push_back(x);
    std::string err;
    Rack r;
    if (text == "pass") return parse_move(b, text, m, err);
    if (f.size() < 2 || f.size() > 5 || f[1].empty() || text.back() == '.') return false;
    if (f.size() > 2 && (!Rack::parse(f[2], r) || r.n > RACK_SIZE)) return false;
    for (size_t i = 3; i < f.size(); ++i)
      if (!number(f[i], 0, 9999)) return false;
    if (f[0] == "ex") {
      if (f.size() > 3) return false;
      if (f[1].size() == 1 && f[1][0] >= '1' && f[1][0] <= '7') {  // tiles nobody has shown
        m = Move();
        m.type = MT_EXCHANGE;
        return true;
      }
      return Rack::parse(f[1], r) && r.n > 0 && r.n <= RACK_SIZE && parse_move(b, "exch " + f[1], m, err);
    }
    if (f[1].size() > 3 * N || !parse_move(b, to_upper(f[0]) + " " + f[1], m, err) || m.type != MT_PLACE) return false;
    bool through = false;
    int i = 0;
    for (const char ch : f[1]) {
      if (ch == '(' || ch == ')') {
        if (through == (ch == '(')) return false;
        through = ch == '(';
      } else if (!std::isalpha((unsigned char)ch) || (m.tiles[i++] != 0) == through) {
        return false;
      }
    }
    if (through || m.ntiles == 0) return false;
    m.score = (i16)score_move(b, m);
    return true;
  }

  static std::string write_move(const Board& b, const Move& m) {
    if (m.type == MT_PASS) return "pass";
    return m.type == MT_EXCHANGE ? "ex." + m.used().str() : move_coord(m) + "." + move_word(b, m);
  }

 private:
  struct Search {
    std::string mode = "auto";
    double start = 0, seconds = 0;  // seconds: 0 without a limit
    int top = 0;
    std::vector<Move> only, also;
    EngineConfig cfg;
  };

  static bool number(const std::string& s, long lo, long hi, long* to = nullptr) {
    const size_t sign = s.size() > 1 && s[0] == '-';
    if (s.empty() || s.size() > 9 || s.find_first_not_of("0123456789", sign) != std::string::npos) return false;
    const long v = std::atol(s.c_str());
    if (to) *to = v;
    return v >= lo && v <= hi;
  }
  static bool listed(const std::vector<Move>& v, const Move& m) {
    return std::any_of(v.begin(), v.end(), [&](const Move& x) { return x.same_as(m); });
  }

  void say(const std::string& text) {
    std::lock_guard<std::mutex> lock(mu_);
    out_ << text << std::endl;
  }
  void error(const std::string& code, const std::string& detail = "") {
    say("info string error " + code + (detail.empty() ? "" : " " + detail));
  }

  // Ends the search that runs, if one does.
  void halt() {
    if (busy_ && g_stopped == 0) g_stopped = steady_s();
    if (thread_.joinable()) thread_.join();
    g_stopped = 0;
  }

  void hello() {
    say("id name Tilefish " TILEFISH_VERSION "\nid author the Tilefish authors\nid protocol siu 0.3\n"
        "capability gen sim infer endgame auto stream stop seed top\n"
        "option name Lexicon type string default " + lexicon_ + "\n"
        "option name DataPath type string default\n"
        "option name Threads type spin default " + std::to_string(app_.threads) + " min 1 max 256\n"
        "option name EndgameHash type spin default 24 min 24 max 192\n"
        "option name Strength type combo default champion var champion var sim var static+ var static\n"
        "siuok");
  }

  void set_option(const std::vector<std::string>& t) {
    size_t v = 2;
    while (v < t.size() && to_lower(t[v]) != "value") ++v;
    if (t.size() < 3 || to_lower(t[1]) != "name" || v == 2) return error("bad-option", "setoption name <Name> value <v>");
    std::string name, value;
    for (size_t i = 2; i < v; ++i) name += (i > 2 ? " " : "") + to_lower(t[i]);
    for (size_t i = v + 1; i < t.size(); ++i) value += (i > v + 1 ? " " : "") + t[i];
    const std::string low = to_lower(value);
    long n = 0;
    if (name == "threads" && number(value, 1, 256, &n)) {
      app_.threads = (int)n;
    } else if (name == "endgamehash" && number(value, 1, 999999999, &n)) {
      hash_bits_ = n >= 192 ? 23 : n >= 96 ? 22 : n >= 48 ? 21 : 20;  // 24 bytes an entry (EndgameParams::tt_bits)
      const long mb = 24L << (hash_bits_ - 20);
      if (n != mb) say("info string EndgameHash is " + std::to_string(mb) + " MB");
    } else if (name == "lexicon" && !value.empty()) {
      lexicon_ = value;
      preload_ = true;
    } else if (name == "datapath") {
      data_path_ = value;
      loaded_.clear();
    } else if (name == "strength" && (low == "champion" || low == "sim" || low == "static+" || low == "static")) {
      strength_ = low;
    } else if (name == "threads" || name == "endgamehash" || name == "lexicon" || name == "strength") {
      error("bad-option", name + " " + value);
    } else {
      // Names of the protocol and of Macondo, which gives up on an engine that answers an option with an error.
      for (const char* x : {"letterdistribution", "leaves", "winpcttable", "challengerule", "variant", "model", "fullracks",
                            "kwgpathprefix", "wordmaps", "racktables"})
        if (name == x) return say("info string ignored option " + name);
      error("bad-option", name);
    }
  }

  // Loads a word list if it is not the one in use: a file, or a name looked up below DataPath and beside the program.
  // Then makes the table of the endgames: clearing 192 MB takes 0.1 s, which no turn has to spare.
  bool need_lexicon(const std::string& code) {
    if (code != loaded_ && !find_lexicon(code)) return false;
    app_.eng().endgame().resize_tt(hash_bits_);
    return true;
  }
  bool find_lexicon(const std::string& code) {
    std::vector<std::string> files, dirs;
    if (code.find_first_of("/\\.") != std::string::npos) files.push_back(code);
    std::istringstream is(data_path_);
    for (std::string d; std::getline(is, d, ';');)
      if (!d.empty()) dirs.push_back(d + "/");
    dirs.insert(dirs.end(), app_.data_dirs.begin(), app_.data_dirs.end());
    for (const std::string& d : dirs)
      for (const char* sub : {"", "lexica/gaddag/", "gaddag/", "lexica/"})
        for (const char* ext : {".kwg", ".txt"})
          for (const std::string& name : {code, to_upper(code)}) files.push_back(d + sub + name + ext);
    for (const std::string& f : files) {
      if (!std::ifstream(f)) continue;
      const App plain;
      app_.leaves = plain.leaves;  // not those of the list before
      app_.wm = plain.wm;
      app_.leaves_src = app_.win_src = "built-in";
      loaded_.clear();
      if (!app_.load_lexicon(f, true)) continue;
      loaded_ = code;
      return true;
    }
    error("data-not-found", "lexicon " + code);
    return false;
  }

  void position(const std::vector<std::string>& t) {
    ready_ = false;
    const auto bad = [&](const std::string& why) { error("bad-position", why); };
    if (t.size() < 6 || t[1] != "cgp") return bad("position cgp <board> <racks> <scores> <zeros>");
    // The operations, in either form: "-lex CSW24" or "lex CSW24;".
    std::map<std::string, std::vector<std::string>> ops;
    size_t at = 6;
    std::string op;
    for (; at < t.size() && t[at] != "moves"; ++at) {
      std::string w = t[at];
      const bool dash = w.size() > 1 && w[0] == '-' && std::isalpha((unsigned char)w[1]), semi = w.back() == ';';
      if (semi) w.pop_back();
      if (dash || op.empty()) ops[op = dash ? w.substr(1) : w];
      else if (!w.empty()) ops[op].push_back(w);
      if (semi) op.clear();
    }
    const auto first = [&](const char* k) { return ops.count(k) && !ops[k].empty() ? ops[k][0] : std::string(); };
    const auto other = [&](const char* k, const char* ours) { return !first(k).empty() && to_lower(first(k)) != ours; };
    if (other("var", "classic") || other("bdn", "crosswordgame") || other("ld", "english"))
      return bad("only the classic game, on the CrosswordGame board, with English tiles");
    // What from_cgp reads leniently is checked here.
    int digits = 0;
    for (const char ch : t[2])
      if ((digits = std::isdigit((unsigned char)ch) ? digits + 1 : 0) > 2) return bad("board");
    const size_t s = t[4].find('/'), r = t[3].find('/');
    long mine = 0, theirs = 0, zeros = 0;
    if (s == std::string::npos || !number(t[4].substr(0, s), -9999, 9999, &mine) ||
        !number(t[4].substr(s + 1), -9999, 9999, &theirs) || !number(t[5], 0, 99, &zeros))
      return bad("scores or zeros");
    Rack racks[2];
    if (r == std::string::npos || !Rack::parse(t[3].substr(0, r), racks[0]) || !Rack::parse(t[3].substr(r + 1), racks[1]))
      return bad("racks");
    if (!need_lexicon(first("lex").empty() ? lexicon_ : first("lex"))) return;
    Game g;
    std::string err;
    if (!from_cgp(t[2] + " " + t[3] + " " + t[4] + " " + t[5], app_.lex, g, app_.rng, err)) return bad(err);
    if (ops.count("oru")) racks[1] = Rack();
    Position P;
    P.board = g.board;
    P.zeros = (int)zeros;
    int score[2] = {(int)mine, (int)theirs}, turn = 0;
    Move m;
    // The last move, taken back from the board.
    const std::string last = first("lm");
    if (!last.empty() && last.compare(0, 6, "phony.") != 0) {
      Board before = P.board;
      const size_t dot = last.find('.');
      int row = 0, col = 0, dir = 0;
      if (dot != std::string::npos && parse_coord(last.substr(0, dot), row, col, dir)) {
        bool through = false;
        for (const char ch : last.substr(dot + 1)) {
          if (ch == '.') break;
          if (ch == '(' || ch == ')') {
            through = ch == '(';
            continue;
          }
          if (row >= N || col >= N) return bad("last move " + last);
          if (!through) before.sq[row * N + col] = 0;
          (dir ? row : col)++;
        }
        before.recompute_all(app_.lex);
      }
      if (!read_move(before, last, m)) return bad("last move " + last);
      if (m.type == MT_PLACE) {
        Board again = before;
        again.place(app_.lex, m);
        if (!std::equal(std::begin(again.sq), std::end(again.sq), std::begin(P.board.sq))) return bad("last move " + last);
        P.has_opp_last = true;
        P.board_before_opp = before;
        P.opp_last = m;
      }
    }
    // The moves played from there.
    for (++at; at < t.size(); ++at) {
      const std::string& w = t[at];
      if (w.compare(0, 5, "rack.") == 0 && at + 1 == t.size()) {
        if (!Rack::parse(w.substr(5), racks[turn])) return error("bad-move", w);
        break;
      }
      const bool phony = w.compare(0, 6, "phony.") == 0;
      if (!read_move(P.board, phony ? w.substr(6) : w, m)) return error("bad-move", w);
      P.has_opp_last = !phony && m.type == MT_PLACE;
      if (P.has_opp_last) {
        P.board_before_opp = P.board;
        P.opp_last = m;
        P.board.place(app_.lex, m);
        score[turn] += m.score;
      }
      P.zeros = P.has_opp_last && m.score ? 0 : P.zeros + 1;
      if (!phony && m.type != MT_PASS) {
        if (racks[turn].contains(m.used())) racks[turn].sub_all(m.used());
        else racks[turn] = Rack();
      }
      turn = 1 - turn;
    }
    P.rack = racks[turn];
    P.my_score = score[turn];
    P.opp_score = score[1 - turn];
    known_ = racks[1 - turn];
    Rack free = Rack::full_distribution();
    for (int i = 0; i < NSQ; ++i)
      if (P.board.sq[i]) free.sub(tile_rack_code(P.board.sq[i]));
    for (int L = 0; L < NLET; ++L)
      if (free.c[L] < 0) return bad("more tiles than the game has");
    for (const Rack* k : {&P.rack, &known_}) {
      if (k->n > RACK_SIZE || !free.contains(*k)) return bad("more tiles than the game has");
      free.sub_all(*k);
    }
    P.derive();
    if (P.bag_n == 0) known_ = Rack();  // the unseen tiles are the opponent's, written or not
    // The clocks of the game, in milliseconds: what the player to move has left, and the increment.
    long ms = 0;
    const std::string timers = first("tmr");
    clock_ = number(timers.substr(0, timers.find('/')), -999999999, 999999999, &ms) ? std::max(0.0, ms / 1000.0) : -1;
    increment_ = number(first("ti"), 0, 999999999, &ms) ? ms / 1000.0 : 0;
    P_ = P;
    ready_ = true;
  }

  void go(const std::vector<std::string>& t) {
    Search s;
    s.start = steady_s();
    size_t i = 1;
    if (i < t.size() && t[i] == "peg") return error("unsupported-mode", "peg");
    if (i < t.size() && (t[i] == "gen" || t[i] == "sim" || t[i] == "infer" || t[i] == "endgame" || t[i] == "auto")) s.mode = t[i++];
    if (!ready_) return error("no-position");
    const bool sim = s.mode == "sim", play = s.mode == "auto";
    std::string err;
    EngineConfig& c = s.cfg;
    EngineConfig::parse(sim ? "champion" : strength_, c, err);
    if (sim) {  // the champion's long simulation, whatever the phase
      c.endgame = c.preendgame = c.inference = false;
      c.sim.plies = 4;
      c.sim.playout_bag = 13;
      c.pre = 0;
      c.deep_from = c.out_from = c.halve_up_to = 0;
    } else if (!play) {
      c.endgame = true;
    }
    c.threads = app_.threads;
    std::vector<Move> all;
    MoveGen(&app_.lex, &app_.leaves).generate_all(P_.board, P_.rack, Simulator::ctx_for(P_), all);
    sort_by_equity(all);
    std::vector<std::string> ignored;
    long iterations = 0;
    while (i < t.size()) {
      const std::string k = t[i++];
      if (k == "only" || k == "also") {
        const bool use = s.mode == "gen" || sim;
        for (; i < t.size() && (t[i] == "pass" || t[i].find('.') != std::string::npos); ++i) {
          Move m;
          if (!read_move(P_.board, t[i], m)) return error("bad-move", t[i]);
          const auto it = std::find_if(all.begin(), all.end(), [&](const Move& x) { return x.same_as(m); });
          if (it == all.end()) return error("bad-move", t[i]);
          if (use) (k == "only" ? s.only : s.also).push_back(*it);
        }
        if (!use) ignored.push_back(k);
      } else if (k == "firstwin") {
        ignored.push_back(k);
      } else if (k == "id" && s.mode == "endgame") {  // Macondo's: search deeper by and by, as every endgame here does
      } else if (k == "leafbag" || k == "bestcap" || k == "cycle" || k == "budget") {  // Macondo's, each with its value
        if (i++ >= t.size()) return error("bad-go", k);
        ignored.push_back(k);
      } else if (k == "useinference") {
        if (sim) c.inference = true;
        else ignored.push_back(k);
      } else if (k == "seed" || k == "stopcondition") {
        if (i >= t.size() || t[i].size() > 20 || t[i].find_first_not_of("0123456789.") != std::string::npos) return error("bad-go", k);
        if (k == "seed" && (sim || play)) c.sim.seed = mix64(std::strtoull(t[i].c_str(), nullptr, 10)) | 1;
        else if (s.mode != "infer") ignored.push_back(k);  // a reading of the last move has no chance in it
        ++i;
      } else if (k == "depth" || k == "iterations" || k == "cap" || k == "candidates" || k == "top" || k == "movetime" || k == "threads") {
        long n = 0;
        if (i >= t.size() || !number(t[i], 1, 999999999, &n)) return error("bad-go", k);
        ++i;
        if (sim && (k == "depth" || k == "iterations" || k == "cap" || k == "candidates")) c.sim.wide = 0;  // they are about the other simulation
        if (k == "movetime") s.seconds = n / 1000.0;
        else if (k == "threads") c.threads = (int)std::min(256L, n);
        else if (k == "top" && !play && s.mode != "endgame") s.top = (int)n;
        else if (k == "depth" && sim) c.sim.plies = (int)std::min(40L, n);
        else if (k == "depth" && s.mode == "endgame") c.endgame_depth = (int)std::min(40L, n);
        else if (k == "candidates" && sim) c.sim.max_candidates = (int)std::min(1000L, n);
        else if ((k == "iterations" || k == "cap") && sim) c.sim.max_iterations = (int)(iterations = std::min(1000000L, n));
        else ignored.push_back(k);
      } else {
        return error("bad-go", k);
      }
    }
    if (s.mode == "infer") {
      if (!P_.has_opp_last || P_.bag_n == 0) return error("cannot-infer", "no last move with tiles in the bag");
    } else {
      if (P_.rack.n == 0) return error("bad-go", "the rack of the player on turn is not known");
      if (P_.unseen.n == 0) return error("bad-go", "the game is over");
      if (s.mode == "endgame" && P_.bag_n > 0) return error("bad-go", "an endgame has an empty bag");
    }
    for (const std::string& k : ignored) say("info string ignored " + k);
    if (play && s.seconds == 0 && clock_ >= 0) {
      // A share of the clock for each turn still to come, at about nine tiles for a turn of both players, and most of the increment.
      s.seconds = std::max(0.02, std::min(clock_ / ((P_.bag_n + 14) / 9 + 1) + 0.8 * increment_, 0.8 * clock_));
    }
    if (s.seconds > 0) {  // less what it takes to end a search
      const double x = std::max(0.005, s.seconds * 0.97 - 0.003);
      c.sim.time_limit = c.endgame_time = c.peg_time = x;
      c.inf.time_limit = s.mode == "infer" ? x : std::min(c.inf.time_limit, x);
    } else if (!play) {
      c.sim.time_limit = c.endgame_time = c.inf.time_limit = 1e5;
    }
    c.sim.halve = sim && s.seconds > 0 && !iterations && s.only.empty() && s.also.empty();
    c.sim.threads = c.threads;
    c.endgame_bits = hash_bits_;
    c.margins = true;
    c.opp_has = known_;
    if (known_.n > 0) c.preendgame = false;  // the simulation deals the tiles that are known
    c.cands = s.only;
    if (sim && s.seconds == 0) c.sim.wide = 0;  // it shares out its time, so it has to know it
    if (sim && Engine::tries_all(P_, c)) {
      if (s.only.empty()) c.asked = s.also;
    } else if (sim && s.only.empty() && !s.also.empty()) {
      c.cands = app_.eng().simulator().candidates(P_, c.sim.max_candidates);
      for (const Move& m : s.also)
        if (!listed(c.cands, m)) c.cands.push_back(m);
    }
    busy_ = true;
    thread_ = std::thread([this, s, all]() {
      const std::string best = search(s, all);
      std::lock_guard<std::mutex> lock(mu_);
      busy_ = false;  // before the answer: the next command may follow it at once
      out_ << "bestmove " << best << std::endl;
    });
  }

  std::string tail(const Move& m) const {  // what a move keeps
    Rack keep = P_.rack;
    if (m.type != MT_PASS) keep.sub_all(m.used());
    return keep.n ? keep.str() : "-";
  }
  std::string sim_line(const Move& m, double win, double win_se, double eq, double eq_se, int iters, bool pruned) const {
    for (double* x : {&win, &win_se, &eq, &eq_se})
      if (!std::isfinite(*x)) *x = 0;  // not tried, or only once
    return "info sim move " + write_move(P_.board, m) + " score " + std::to_string(m.score) + " leave " + tail(m) +
           fmt(" wp %.2f wpse %.2f eq %.2f eqse %.2f iters %d%s", 100 * win, 100 * win_se, eq, eq_se, iters, pruned ? " pruned 1" : "");
  }
  static std::string base(const std::string& path) {
    std::string b = path.substr(path.find_last_of("/\\") + 1);
    std::replace(b.begin(), b.end(), ' ', '_');
    return b;
  }

  // Runs in the second thread: everything but the answer itself, which it returns.
  std::string search(const Search& s, const std::vector<Move>& all) {
    const auto name = [&](const Move& m) { return write_move(P_.board, m); };
    const auto ms = [&]() { return (long)(1000 * (steady_s() - s.start)); };
    say("info string provenance engine=Tilefish/" TILEFISH_VERSION " leaves=" + base(app_.leaves_src) + " winpct=" + base(app_.win_src) +
        " lexicon=" + base(loaded_));
    if (s.mode == "gen") {
      std::vector<Move> rows = s.only.empty() ? all : s.only;
      sort_by_equity(rows);
      const std::string best = name(rows[0]);
      const size_t top = s.top ? s.top : s.only.empty() ? 1 : rows.size();
      if (rows.size() > top) rows.resize(top);
      for (const Move& m : s.also)
        if (!listed(rows, m)) rows.push_back(m);
      std::string text;
      for (const Move& m : rows)
        text += (text.empty() ? "" : "\n") + ("info gen move " + name(m)) + fmt(" score %d eq %.3f leave ", (int)m.score, m.equity) + tail(m);
      say(text);
      return best;
    }
    if (s.mode == "infer") {
      const OppModel M = app_.eng().inference().infer(P_, s.cfg.inf);
      std::map<std::string, double> by;
      for (size_t k = 0; k < M.leaves.size(); ++k)
        by[M.leaves[k].str()] += (M.cum[k] - (k ? M.cum[k - 1] : 0)) / M.cum.back();
      std::vector<std::pair<double, std::string>> v;
      for (const auto& x : by) v.push_back({-x.second, x.first});
      std::sort(v.begin(), v.end());
      if (g_stopped > 0) say("info infer status stopped");
      say("info infer leaves " + std::to_string(v.size()));
      for (size_t k = 0; k < std::min(v.size(), (size_t)(s.top ? s.top : 20)); ++k)
        say("info infer leave " + v[k].second + fmt(" prob %.6f", -v[k].first));
      return "none";
    }
    const EngineConfig& c = s.cfg;
    const bool ends = P_.bag_n == 0 && c.endgame, peg = (P_.bag_n == 1 && c.preendgame) || Engine::solves_late(P_, c);
    if (s.mode == "auto") say(std::string("info string mode ") + (ends ? "endgame" : peg ? "peg" : c.simulate ? "sim" : "gen"));
    Engine& e = app_.eng();
    const auto show = [&](const std::vector<std::pair<Move, std::string>>& rows) {
      std::string text;
      for (size_t k = 0; k < rows.size(); ++k)
        if (!s.top || k < (size_t)s.top || listed(s.also, rows[k].first)) text += (text.empty() ? "" : "\n") + rows[k].second;
      say(text);
    };
    e.watch = [&](const SimResult& R) {
      const SimCandidate& b = R.cands[0];
      const double t = std::max(0.001, steady_s() - s.start);
      say(fmt("info progress time %ld nodes %ld nps %.0f iters %d wp %.2f eq %.2f best ", ms(), R.positions, R.positions / t, b.n,
              100 * b.chance_shown(), b.mean_eq()) + name(b.move));
      std::vector<std::pair<Move, std::string>> rows;
      for (const SimCandidate& x : R.cands)
        rows.push_back({x.move, sim_line(x.move, x.chance_shown(), x.se_win(), x.mean_eq(), x.se_eq(), x.n, !x.active)});
      show(rows);
    };
    const Decision D = e.choose(P_, c);
    e.watch = nullptr;
    if (ends) {
      std::string line;
      for (const std::string& m : D.line) {  // "8D WORD", "exch ABC" or "pass"
        const size_t sp = m.find(' ');
        line += " " + (sp == std::string::npos ? m : (m[0] == 'e' ? "ex" : m.substr(0, sp)) + "." + m.substr(sp + 1));
      }
      int value = 0;
      for (const DecisionRow& r : D.rows)
        if (r.move.same_as(D.move)) value = (int)r.value;
      say(fmt("info endgame depth %d move ", std::max(0, D.depth)) + name(D.move) +
          fmt(" spread %d exact %d nodes %ld time %ld line", value, D.exact ? 1 : 0, D.nodes, ms()) + (line.empty() ? " " + name(D.move) : line));
    } else if (peg && D.nodes == 0) {  // (nodes: it was a simulation after all)
      int sets = 1;  // of tiles that the bag may hold: one point for each that wins
      for (int k = 0; k < P_.bag_n; ++k) sets = sets * (P_.unseen.n - k) / (k + 1);
      for (const DecisionRow& r : D.rows)
        if (std::isfinite(r.win)) say("info peg move " + name(r.move) + fmt(" points %.2f spread %.2f", r.win * sets, r.value));
    } else if (D.nodes > 0) {
      int iters = 0;
      std::vector<std::pair<Move, std::string>> rows;
      for (const DecisionRow& r : D.rows) {
        iters = std::max(iters, r.iterations);
        rows.push_back({r.move, sim_line(r.move, r.win, r.win_err / 1.96, r.value, r.value_err / 1.96, r.iterations, r.pruned)});
      }
      const char* why = g_stopped > 0 ? "stop" : iters >= c.sim.max_iterations || c.sim.time_limit > 9e4 || D.every_deal ? "iterations" : "movetime";
      say(fmt("info sim status %s iters %d time %ld threads %d", why, iters, ms(), c.threads));
      show(rows);
    }
    return name(D.move);
  }

  App& app_;
  std::ostream out_;  // the real standard output
  std::string lexicon_, loaded_, data_path_, strength_ = "champion";
  std::mutex mu_;  // over out_, and over busy_ when a search ends
  std::thread thread_;
  std::atomic<bool> busy_{false};
  int hash_bits_ = 20;
  bool preload_ = false;  // `isready` loads lexicon_
  bool ready_ = false;
  Position P_;
  Rack known_;  // tiles the opponent is known to hold
  double clock_ = -1, increment_ = 0;
};

// Whether another program (or a file) is at the other end of the standard input.
inline bool input_is_piped() {
#if defined(_WIN32)
  return !_isatty(_fileno(stdin));
#else
  return !isatty(0);
#endif
}

}  // namespace tf

int main(int argc, char** argv) {
  using namespace tf;
  App app;
  std::vector<std::string> cmds;
  std::string lexpath, leavespath, winpath;
  bool quiet = false;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
    if (a == "--lexicon" || a == "-l") lexpath = next();
    else if (a == "--leaves") leavespath = next();
    else if (a == "--win") winpath = next();
    else if (a == "--threads" || a == "-t") app.threads = to_int(next(), 1, MAX_THREADS);
    else if (a == "--color" || a == "--colour") app.color = true;
    else if (a == "--quiet" || a == "-q") quiet = true;
    else if (a == "--version" || a == "-V") {
      std::cout << "Tilefish " TILEFISH_VERSION "\n";
      return 0;
    } else if (a == "--help" || a == "-h") {
      std::cout << "usage: tilefish [--lexicon FILE(.txt|.kwg)] [--leaves FILE] [--win FILE] [--threads N] [--color] [--quiet] "
                   "[COMMAND...]\n"
                   "Without a command, starts the interactive prompt (type help).  Commands separated by ';'.\n"
                   "--quiet: no banner or prompt, for driving the engine from another program over stdin/stdout.\n"
                   "The command siu speaks SIU, the protocol of crossword-game programs such as Macondo (docs/SIU.md).\n";
      return 0;
    } else {
      std::string c;
      for (; i < argc; ++i) {
        if (!c.empty()) c += ' ';
        c += argv[i];
      }
      cmds.push_back(c);
    }
  }
  app.cfg.threads = app.threads;
  // Programs that speak SIU start an engine without arguments and send "siu" first, before anything is printed.
  std::string line;
  const bool piped = cmds.empty() && !quiet && input_is_piped();
  if (piped) std::cerr << "Tilefish " TILEFISH_VERSION " - type a command, or help\n";  // a person in Git Bash has a pipe here as well
  const bool peeked = piped && std::getline(std::cin, line);
  if ((peeked && trim(line) == "siu") || (cmds.size() == 1 && cmds[0] == "siu")) {
    const std::string self = argc > 0 ? argv[0] : "";
    app.data_dirs.push_back(self.substr(0, self.find_last_of("/\\") + 1));
    app.quiet = true;
    Siu(app, lexpath.empty() ? "ENABLE" : lexpath).run(line);
    return 0;
  }
  std::streambuf* saved = nullptr;
  std::ostringstream sink;
  if (quiet) saved = std::cout.rdbuf(sink.rdbuf());  // silence start-up messages
  std::cout << "Tilefish " TILEFISH_VERSION " - crossword game engine (" << app.threads << " threads)\n";
  if (lexpath.empty()) {
    // A tournament lexicon placed in the folder wins over the bundled ENABLE list.  The
    // folder is the current one or else the program's own, since a program started by
    // double-clicking it (in the macOS Finder, say) may start in another folder.
    std::vector<std::string> dirs{""};
    const std::string self = argc > 0 ? argv[0] : "";
    const size_t slash = self.find_last_of("/\\");
    if (slash != std::string::npos) dirs.push_back(self.substr(0, slash + 1));
    for (const std::string& dir : dirs) {
      for (const char* cand : {"CSW24.kwg", "NWL23.kwg", "CSW24.txt", "NWL2023.txt", "NWL23.txt", "CSW21.kwg", "NWL20.kwg", "CSW21.txt",
                               "NWL2020.txt", "lexicon.kwg", "lexicon.txt", "ENABLE.txt", "enable1.txt"}) {
        std::ifstream f(dir + cand);
        if (f) {
          lexpath = dir + cand;
          break;
        }
      }
      if (!lexpath.empty()) break;
    }
  }
  {
    const std::string self = argc > 0 ? argv[0] : "";
    const size_t slash = self.find_last_of("/\\");
    if (slash != std::string::npos) app.data_dirs.push_back(self.substr(0, slash + 1));
  }
  if (!lexpath.empty()) app.load_lexicon(lexpath, leavespath.empty() && winpath.empty());
  if (!leavespath.empty()) app.load_leaves(leavespath);
  if (!winpath.empty()) app.load_win(winpath);
  if (quiet) {
    app.quiet = true;
    std::cout.rdbuf(saved);
    if (!app.lex.loaded()) std::cout << "error: no lexicon loaded" << std::endl;
    else std::cout << "ready" << std::endl;
  }
  if (!cmds.empty()) {
    for (const auto& c : cmds) {
      std::string item;
      std::istringstream is(c);
      while (std::getline(is, item, ';'))
        if (!app.execute(item)) return app.exit_code;
    }
    return app.exit_code;
  }
  if (!quiet) std::cout << "Type 'help' for commands, 'play' to play a game.\n";
  for (bool have = peeked;; have = false) {
    if (!quiet) std::cout << "tilefish> " << std::flush;
    if (!have && !std::getline(std::cin, line)) break;
    if (!app.execute(line)) break;
    if (quiet) std::cout << std::flush;
  }
  return 0;
}
#endif
