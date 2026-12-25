s = open("tilefish.cpp", encoding="utf-8", newline="").read().replace("\r\n", "\n")
a = """      worse += w.win_loss > 0.01;
"""
assert s.count(a) == 1
s = s.replace(a, a + """      std::cerr << "bag " << P.bag_n << " spread " << P.spread() << " legal " << legal.size() << " engine " << move_str(P.board, D.move) << " asked " << move_str(P.board, worst)
                << " with it " << move_str(P.board, N.move) << " review " << move_str(P.board, w.best) << "\\n";
      if (!N.move.same_as(D.move) || !w.best.same_as(D.move))
        for (const Decision* X : {&D, &N})
          for (size_t k = 0; k < X->rows.size() && k < 7; ++k)
            std::cerr << "   " << move_str(P.board, X->rows[k].move) << fmt(" static %.1f win %.4f points %+.2f n %d%s", X->rows[k].static_eq, X->rows[k].win, X->rows[k].value,
                                                                                X->rows[k].iterations, X->rows[k].pruned ? " dropped" : "") << (k == 0 ? (X == &D ? "   (without)" : "   (with)") : "") << "\\n";
""")
open("diag.cpp", "w", encoding="utf-8").write(s)
