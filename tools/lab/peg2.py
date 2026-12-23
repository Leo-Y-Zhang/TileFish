"""The one-tile solver of before with switches for the lab.   python peg2.py IN.cpp OUT.cpp"""
import sys
s=open(sys.argv[1],encoding='utf-8',newline='').read().replace('\r\n','\n')
def sub(a,b,n=1):
    global s
    assert s.count(a)==n,(s.count(a),a[:90]); s=s.replace(a,b)
sub("""struct PegResult {
""","""#ifndef PEG_SHARE
#define PEG_SHARE 1   // the draws share lists and table
#endif
#ifndef PEG_STEP
#define PEG_STEP 1    // depths 1, 2, 4, 6 instead of all
#endif
#ifndef PEG_SOFT
#define PEG_SOFT 0    // a value not proven counts as a chance: tenths of its blur in points at depth 0, less deeper
#endif
#ifndef PEG_KEEP
#define PEG_KEEP 6
#endif
#ifndef PEG_POINTS
#define PEG_POINTS 0  // what a point is worth beside winning, in hundredths of a per cent
#endif
#ifndef PEG_WIDE
#define PEG_WIDE 0    // three times as many moves at depth 1, twice as many at 2; when the leaders are solved, twice as many leaders
#endif
struct PegResult {
""")
sub("""      auto worker = [&](int id) {
        EndgameSolver& eg = *solvers_[(size_t)id];
""","""      begun.resize(solvers_.size(), 0);
      auto worker = [&](int id) {
        EndgameSolver& eg = *solvers_[(size_t)id];
""")
sub("""    auto run = [&](const std::vector<int>& cs, int depth) {
""","""    Rack pool = P.rack;
    for (int L = 0; L < NLET; ++L) pool.add(L, P.unseen.c[L]);
    std::vector<char> begun;  // whether a solver has worked on this position
    auto run = [&](const std::vector<int>& cs, int depth) {
""")
sub("""          ep.tt_bits = 18;
          const EndgameResult er = eg.solve(nb, opp, mine,""","""          ep.tt_bits = 18;
          if (PEG_SHARE) {
            ep.pool = &pool;
            ep.fresh = !begun[(size_t)id];
            begun[(size_t)id] = 1;
          }
          const EndgameResult er = eg.solve(nb, opp, mine,""")
sub("""        row.win += w * (final_spread > 0 ? 1.0 : (final_spread == 0 ? 0.5 : 0.0));
        row.spread += w * J.value;
""","""        if (PEG_SOFT && !J.exact) {
          const double blur = PEG_SOFT / 10.0 * (J.depth <= 0 ? 1.0 : J.depth == 1 ? 0.7 : J.depth <= 3 ? 0.55 : J.depth <= 5 ? 0.4 : 0.3);
          row.win += w * 0.5 * std::erfc(-(double)final_spread / (blur * std::sqrt(2.0)));
        } else {
          row.win += w * (final_spread > 0 ? 1.0 : (final_spread == 0 ? 0.5 : 0.0));
        }
        row.spread += w * J.value;
""")
sub("""      if (std::fabs(a.win - b.win) > 1e-9) return a.win > b.win;
      return a.spread > b.spread;
    };
    // Candidates ranked""","""      if (PEG_POINTS) return a.win + PEG_POINTS * 1e-4 * a.spread > b.win + PEG_POINTS * 1e-4 * b.spread;
      if (std::fabs(a.win - b.win) > 1e-9) return a.win > b.win;
      return a.spread > b.spread;
    };
    // Candidates ranked""")
sub("""    const int keep = 6;
    for (int d = 1; d <= 40 && now_s() < deadline; ++d) {
      std::vector<int> top(rank.begin(), rank.begin() + std::min<size_t>(keep, rank.size()));
""","""    int keep = PEG_KEEP;
    for (int d = 1; d <= 40 && now_s() < deadline; d += PEG_STEP && d >= 2 ? 2 : 1) {
      const size_t many = std::min<size_t>((size_t)(keep * (PEG_WIDE && d == 1 ? 3 : PEG_WIDE && d == 2 ? 2 : 1)), rank.size());
      std::vector<int> top(rank.begin(), rank.begin() + (long)many);
""")
sub("""      if (top.size() < 2 || all_exact) break;
""","""      if (PEG_WIDE && all_exact && many < rank.size()) {
        keep *= 2;
        d = 0;
        continue;
      }
      if (top.size() < 2 || all_exact) break;
""")
sub("""    PegResult R;
    const double t0 = now_s();
    MoveGen gen(lex_, lt_);
""","""    PegResult R;
    const double t0 = now_s();
    if (PEG_CANDS) max_candidates = PEG_CANDS;
    MoveGen gen(lex_, lt_);
""")
sub("""#ifndef PEG_WIDE
""","""#ifndef PEG_CANDS
#define PEG_CANDS 0   // how many moves are looked at (0: as asked, 16)
#endif
#ifndef PEG_WIDE
""")
sub("""      const int v = greedy_playout(w, at, w.at[1], 0, 0, zeros);
      if (!stop_.load()) {
""","""      const int v = PEG_EST && p.max_depth == 0 ? root[0].order : greedy_playout(w, at, w.at[1], 0, 0, zeros);
      if (!stop_.load()) {
""")
sub("""class EndgameSolver {
""","""#ifndef PEG_EST
#define PEG_EST 0     // at depth 0 the best of the estimates of all replies instead of one play-out
#endif
class EndgameSolver {
""")
sub("""          const double left = deadline - now_s();
""","""          const double left = (depth == 0 && PEG_FIRST ? t0 + time_limit * PEG_FIRST / 100.0 : deadline) - now_s();
""")
sub("""#ifndef PEG_CANDS
""","""#ifndef PEG_FIRST
#define PEG_FIRST 0   // the first pass, at depth 0, gets this share of the time at most, per cent (0: all of it)
#endif
#ifndef PEG_CANDS
""")
open(sys.argv[2],'w',encoding='utf-8',newline='\n').write(s); print('ok')
