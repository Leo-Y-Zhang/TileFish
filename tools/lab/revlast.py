"""Lab: the engine with one thing broken at a time; which of the new checks notices it?  (0: it passed)"""
import os
import shutil
import subprocess
import sys

import yaml

src = open("tilefish.cpp", encoding="utf-8").read()
steps = yaml.safe_load(open(".github/workflows/selftest.yml"))["jobs"]["build-and-test"]["steps"]
own = next(s for s in steps if s.get("name", "").startswith("A player's own copy"))["run"]
M = {
    "real": [],
    "no_bom": [('first && line.compare(0, 3, "\\xEF\\xBB\\xBF") == 0 ? 3 : 0', "0")],
    "no_note": [("if (ed && lex.nwords != ed->words)", "if (false)")],
    "note_for_every_list": [("if (ed && lex.nwords != ed->words)", "if (true)"), ("ed->title, ed->words, lex.nwords", '"x", (size_t)1, lex.nwords')],
    "words_of_the_other_edition": [("280887}", "196601}")],
    "report_shows_the_other_rack": [('to_cgp(game, lex.name, game.bag.n > 0) << "\\n";\n  }', 'to_cgp(game, lex.name) << "\\n";\n  }')],
    "report_with_a_path": [('fmt("Word list: %s, %zu words\\n", lex.name.c_str()', 'fmt("Word list: %s, %zu words\\n", leaves_src.c_str()')],
    "endgame_refused_not_caught": [("      } catch (const std::system_error&) {  // the system has no more threads", "      } catch (const std::bad_alloc&) {  // the system has no more threads")],
    "the_rest_left_undone": [("  for (; k < n; ++k) work(k);\n", "  work(n - 1);\n")],
}


def go(cmd, **k):
    return subprocess.run(cmd, capture_output=True, text=True, errors="replace", **k).returncode


for name, subs in M.items():
    t = src
    for a, b in subs:
        if t.count(a) != 1:
            print("==", name, "not planted:", t.count(a), a)
            break
        t = t.replace(a, b)
    else:
        with open("/tmp/x.cpp", "w", encoding="utf-8") as f:
            f.write(t)
        if go("g++ -O2 -std=c++17 -pthread /tmp/x.cpp -o tilefish", shell=True):
            print("==", name, "does not build")
            continue
        shutil.rmtree("mine", ignore_errors=True)
        env = dict(os.environ, TILEFISH="./tilefish")
        print("==", name, "| self-test", go(["./tilefish", "--threads", "2", "selftest quick"]), "| own list step", go(["bash", "-eo", "pipefail", "-c", own]),
              "| test_output", go([sys.executable, "tools/test_output.py", "./tilefish"]),
              "| robust", go([sys.executable, "-m", "pytest", "-q", "tools/test_robust.py", "-k", "byte_order or kwg"], env=env),
              "| siu", go([sys.executable, "-m", "pytest", "-q", "tools/test_siu.py"], env=env), flush=True)
