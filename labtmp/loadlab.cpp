#define main tilefish_main
#include TF
#undef main
int main(int argc, char** argv) {
  for (int a = 1; a < argc; ++a) {
    double best = 1e9, sum = 0;
    size_t w = 0;
    const int R = 15;
    for (int r = 0; r < R; ++r) {
      tf::Lexicon L; std::string err;
      const double t0 = tf::now_s();
      if (!L.load_kwg(argv[a], err)) { std::printf("%s: %s\n", argv[a], err.c_str()); return 1; }
      const double t = tf::now_s() - t0;
      best = std::min(best, t); sum += t; w = L.nwords;
    }
    std::printf("%s %zu words: best %.1f ms, mean %.1f ms\n", argv[a], w, best * 1000, sum / R * 1000);
  }
}
