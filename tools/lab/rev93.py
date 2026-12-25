# Lab: versions of tilefish.cpp for the review, into /tmp/v_NAME.cpp
#   python3 rev93.py [NAME...]     no name: all
import sys

s = open("tilefish.cpp", encoding="utf-8", newline="").read().replace("\r\n", "\n")
want = sys.argv[1:]
CHAOS = "CHAOS" in __import__("os").environ


# A self-test that cuts solves off at any moment (GUARD=1: in every version).
GUARD = "GUARD" in __import__("os").environ
if GUARD:
    for a, b in (
        ("    int n = 0, wrong[3] = {}, helped = 0, open = 0;\n", "    int n = 0, wrong[3] = {}, helped = 0, open = 0, early = 0, false_proof = 0;\n"),
        ("""        wrong[trial] += er.solved && (er.value != alone.value || worth != alone.value || !er.root[0].first.same_as(er.best));
      }
""", """        wrong[trial] += er.solved && (er.value != alone.value || worth != alone.value || !er.root[0].first.same_as(er.best));
      }
      several.set_trial(2);  // the best move late, and ended by the clock at any moment: what is called proven has to be so all the same
      for (int k = 1; k <= 40; ++k) {
        ep.threads = 1 + k % 4;
        ep.time_limit = alone.seconds * k / 30;
        const EndgameResult er = several.solve(P.board, P.rack, P.unseen, P.zeros, ep);
        early += !er.solved;
        false_proof += er.solved && er.value != alone.value;
      }
"""),
        ("    check(n > 5 && helped > n && open + wrong[0] + wrong[1] + wrong[2] == 0,\n",
         "    check(early > 5 * n && false_proof == 0, fmt(\"%d solves cut off by the clock with the best move late, none called proven that is not (%d are)\", early, false_proof));\n"
         "    check(n > 5 && helped > n && open + wrong[0] + wrong[1] + wrong[2] == 0,\n"),
    ):
        assert s.count(a) == 1, a
        s = s.replace(a, b)


def m(name, *subs):
    if want and name not in want:
        return
    t = s
    if CHAOS and name[0] == "m":  # the faults with every place where threads meet slowed down at random
        subs = list(subs) + [x for x in (eager,) + chaos if all(x[0] not in y[0] and y[0] not in x[0] for y in subs)]
    for a, b, *n in subs:
        n = n[0] if n else 1
        assert t.count(a) == n or CHAOS and t.count(a), (name, t.count(a), a)
        t = t.replace(a, b)
    open("/tmp/v_%s.cpp" % name, "w", encoding="utf-8", newline="").write(t)


HOLD = "const std::lock_guard<std::mutex> hold(round_.lock);"
eager = ("SHARE_AFTER = 0.0003;", "SHARE_AFTER = -1;")  # help is always asked for, so that the smallest solves are shared
chaos = (
    (HOLD, "::rev_chaos(3); " + HOLD, s.count(HOLD)),
    ("      check.store(c, std::memory_order_relaxed);\n", "      check.store(c, std::memory_order_relaxed);\n      ::rev_chaos(40);\n"),
    ("      a.store(x, std::memory_order_relaxed);\n", "      a.store(x, std::memory_order_relaxed);\n      ::rev_chaos(40);\n"),
    ("    const u64 a = slot.a.load(std::memory_order_relaxed), b = slot.b.load(std::memory_order_relaxed);",
     "    const u64 a = slot.a.load(std::memory_order_relaxed);\n    ::rev_chaos(200);\n    const u64 b = slot.b.load(std::memory_order_relaxed);"),
    ("    u64 none = 0;\n", "    ::rev_chaos(10);\n    u64 none = 0;\n"),
    ("  void end(u64 id) const { ", "  void end(u64 id) const { ::rev_chaos(10); "),
    ("  void finish(int depth) {\n", "  void finish(int depth) {\n    ::rev_chaos(2);\n"),
)
m("norm")
# The system gives no thread, or only two of those asked for.
for k in (1, 3):
    m("few%d" % k, eager, ("for (int i = 1; i < nthreads; ++i) helpers.emplace_back(", "for (int i = 1; i < nthreads; ++i) if (i == %d) throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again)); else helpers.emplace_back(" % k))
# The lock at the root only when there is news: with both blanks the list has up to 60 000 moves, nearly all of them skipped.
m("fix", ("    bool found_exact = false;\n", "    bool found_exact = false;\n    std::atomic<unsigned> news{1};  // counts the moves found\n"),
  ("      nv.assign(root.size(), it_val);\n", "      nv.assign(root.size(), it_val);\n      unsigned seen = 0;\n"),
  ("        if (i) {  // has another worker found a better one?\n", "        if (i && round_.news.load(std::memory_order_relaxed) != seen) {  // has another worker found a better one?\n"),
  ("          if (round_.found_depth == depth && round_.found_value > alpha) {\n", "          seen = round_.news.load(std::memory_order_relaxed);\n          if (round_.found_depth == depth && round_.found_value > alpha) {\n"),
  ("            round_.found_exact = ex;\n", "            round_.found_exact = ex;\n            ++round_.news;\n"))
m("eager", eager)
m("chaos", eager, *chaos)

# Faults planted in the shared search.
m("m01_found_always_exact", ("best_exact = round_.found_exact;", "best_exact = true;"))
m("m02_exact_not_asked_at_the_end", ("      all_exact &= best_exact;\n", ""))
m("m03_torn_entries", ("return e.flag != 0 && (slot.check.load(std::memory_order_relaxed) ^ digest(a, b)) == key;",
                       "return e.flag != 0 && (slot.check.load(std::memory_order_relaxed) ^ mix64(a)) == key;"),
  ("slot.put(key ^ digest(a, b), a, b);", "slot.put(key ^ mix64(a), a, b);"))
m("m04_no_check", ("return e.flag != 0 && (slot.check.load(std::memory_order_relaxed) ^ digest(a, b)) == key;", "return e.flag != 0;"))
m("m05_unfinished_is_done", ("      if (stopped(w)) {\n        // A move that beat", "      if (stopped(w) && it_best < 0) {\n        // A move that beat"))
m("m06_other_iterations_order", ("if (round_.depth >= depth) continue;  // another worker was faster", ""))
m("m07_store_when_stopped", ("    if (stopped(w)) {\n      exact = false;\n      return best > -100000 ? best : 0;\n    }\n    exact = all_exact;",
                             "    if (done_.load() == STOPPED) {\n      exact = false;\n      return best > -100000 ? best : 0;\n    }\n    exact = all_exact;"))
m("m08_later_counts_as_bound", ("        if (margin >= 0 && later[i].order + margin <= alpha) {\n          all_exact = false;\n", "        if (margin >= 0 && later[i].order + margin <= alpha) {\n"))
m("m09_not_rotated", ("      if (sharing_) std::rotate(", "      if (false) std::rotate("))
m("m10_found_place_lost", ("            it_best = (int)round_.found;\n", ""))
m("m11_busy_never_ends", ("  void end(u64 id) const { busy(id).compare_exchange_strong(id, 0, std::memory_order_relaxed); }", "  void end(u64) const {}"))
m("m12_root_margin_exact", ("not worth a search yet\n          all_exact = false;", "not worth a search yet\n          all_exact &= true;"))
m("m13_no_second_search", ("if (!stopped(w) && v > alpha && v < beta) v = child_value(w, 0, 0, zeros, m, depth, alpha, beta, 0, ex);", ""))
m("m14_helpers_no_time", ("  bool stopped(const Worker& w) const { return done_.load(std::memory_order_relaxed) >= w.depth; }",
                          "  bool stopped(const Worker& w) const { return done_.load(std::memory_order_relaxed) == STOPPED && w.depth; }"))
m("m15_iterations_not_left", ("      finish(last ? STOPPED : depth);", "      if (last) finish(STOPPED);"))
m("m16_out_from_off", ("      c.out_from = 1.0;\n", ""))
m("m17_out_from_all", ("thread_time >= cfg.out_from - 1e-9", "thread_time > 0"))
m("m18_out_from_playout", ('if (k == "halve" || k == "plies" || k == "playout" || k == "deep") c.deep_from = c.out_from = 0;',
                           'if (k == "halve" || k == "plies" || k == "playout" || k == "deep") c.deep_from = 0;'))
