// Lab: the solver on several threads against itself on one, over many endgames of real games.
//   egmany LEXICON POSITIONS.tsv EVERY FROM LIMIT "THREADS..."
// Every solve that was finished in time is asked: is the value that of one thread?  Is the best move the first of the root's
// list, with that value, and no other above it?  Is the move worth that, if it is played and one thread solves the rest?
#ifndef ENGINE
#define ENGINE "../../tilefish.cpp"
#endif
#define main tilefish_main
#include ENGINE
#undef main
using namespace tf;
int main(int argc, char** argv) {
  if (argc < 7) return 2;
  App app;
  std::streambuf* const cout_buf = std::cout.rdbuf(nullptr);
  if (!app.load_lexicon(argv[1], true)) return 1;
  std::cout.rdbuf(cout_buf);
  const int every = std::atoi(argv[3]), from = std::atoi(argv[4]);
  const double limit = std::atof(argv[5]);
  std::vector<int> threads;
  {
    std::istringstream in(argv[6]);
    for (int t; in >> t;) threads.push_back(t);
  }
  struct Sum {
    long n = 0, solved = 0, both = 0, value = 0, first = 0, above = 0, worth = 0, open = 0, moves = 0, shared = 0, late = 0;
    double most = 0;
  };
  std::map<int, Sum> sums;
  EndgameSolver one(&app.lex, 20), several(&app.lex, 20), rest(&app.lex, 20);
  std::ifstream in(argv[2]);
  std::string line;
  for (int k = 0; std::getline(in, line); ++k) {
    if (k % every != from) continue;
    const int number = std::atoi(line.c_str());
    Game g;
    std::string err;
    Rng rng(1);
    if (!from_cgp(trim(line.substr(line.find('\t') + 1)), app.lex, g, rng, err)) return 1;
    const Position P = Position::from_game(g);
    EndgameParams ep;
    ep.time_limit = limit;
    const EndgameResult alone = one.solve(P.board, P.rack, P.unseen, P.zeros, ep);
    std::map<std::string, std::pair<int, bool>> known;  // what a move is worth, and whether that was solved to the end
    for (const int t : threads) {
      ep.threads = t;
      const EndgameResult r = several.solve(P.board, P.rack, P.unseen, P.zeros, ep);
      Sum& S = sums[t];
      ++S.n;
      S.solved += r.solved;
      S.shared += r.threads > 1;
      S.most = std::max(S.most, r.seconds);
      S.late += r.seconds > 1.05 * limit;
      const bool first = !r.root.empty() && r.root[0].first.same_as(r.best) && (!r.solved || r.root[0].second == r.value);
      bool above = false;
      for (const auto& x : r.root) above |= r.solved && x.second > r.value;
      bool bad = !first || above;
      S.first += !first;
      S.above += above;
      if (r.solved && alone.solved) {
        ++S.both;
        S.value += r.value != alone.value;
        bad |= r.value != alone.value;
        S.moves += !r.best.same_as(alone.best);
      }
      if (r.solved) {
        const Move& m = r.best;
        const std::string name = move_str(P.board, m);
        auto it = known.find(name);
        if (it == known.end()) {
          std::pair<int, bool> w{0, false};  // a pass is not asked: the solver could not be told that there was one
          if (m.type == MT_PLACE) {
            Board b = P.board;
            b.place(app.lex, m);
            Rack left = P.rack;
            left.sub_all(m.used());
            if (!left.n) {
              w = {m.score + 2 * P.unseen.face(), true};
            } else {
              EndgameParams q;
              q.time_limit = 4 * limit;
              const EndgameResult a = rest.solve(b, P.unseen, left, m.score != 0 ? 0 : P.zeros + 1, q);
              w = {m.score - a.value, a.solved};
            }
          }
          it = known.insert({name, w}).first;
        }
        if (!it->second.second) {
          ++S.open;
        } else if (it->second.first != r.value) {
          ++S.worth;
          bad = true;
        }
      }
      if (bad) {
        std::printf("BAD endgame %d, %d threads: %s value %d solved %d, first of the list %s %d, one thread %s %d solved %d\n", number, t, move_str(P.board, r.best).c_str(), r.value,
                    r.solved ? 1 : 0, r.root.empty() ? "-" : move_str(P.board, r.root[0].first).c_str(), r.root.empty() ? 0 : r.root[0].second, move_str(P.board, alone.best).c_str(),
                    alone.value, alone.solved ? 1 : 0);
        std::fflush(stdout);
      }
    }
  }
  long wrong = 0;
  for (const auto& x : sums) {
    const Sum& S = x.second;
    wrong += S.value + S.first + S.above + S.worth;
    std::printf("%d threads: %ld endgames, %ld shared out, %ld proven, %ld by one thread too; %ld with another value, %ld with another move; "
                "%ld with another move first, %ld with a move above the best, %ld whose move is not worth the value (%ld not checked); %ld over 105%% of the limit, longest %.4f s\n",
                x.first, S.n, S.shared, S.solved, S.both, S.value, S.moves, S.first, S.above, S.worth, S.open, S.late, S.most);
  }
  return wrong > 0;
}
