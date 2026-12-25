#!/usr/bin/env python3
"""What the analysis commands tell a reader: python3 tools/test_output.py ./tilefish

Run in the repository's folder.  It reads docs/example.gcg with ENABLE.txt and takes about 15 seconds.
"""
import json
import math
import os
import re
import subprocess
import sys
import unittest

BIN = sys.argv.pop(1) if len(sys.argv) > 1 else "./tilefish"
if os.name == "nt" and not BIN.endswith(".exe"):
    BIN = os.path.abspath(BIN) + ".exe"
GAME = "docs/example.gcg"
TWO = ("15/3Q7U3/3U2TAURINE2/1CHANSONS2W3/2AI6JO3/DIRL1PO3IN3/E1D2EF3V4/F1I2p1TRAIK3/O1L2T4E4/ABy1PIT2BRIG2/"
       "ME1MOZELLE5/1GRADE1O1NOH3/WE3R1V7/AT5E7/G14 ENOSTXY/ 356/378 0")


def run(*commands):
    done = subprocess.run([BIN, "--quiet", "--threads", "2", "--lexicon", "ENABLE.txt"], text=True, check=True,
                          input="\n".join(commands + ("quit",)), stdout=subprocess.PIPE, timeout=300)
    return done.stdout


def rows_of(text):
    """The table of `go` and `sim`: number -> the rest of its line."""
    return {int(m[1]): m[2] for m in re.finditer(r"^ *(\d+)  ((?:\d+[A-O]|[A-O]\d+|exch|pass).*)$", text, re.M)}


class Output(unittest.TestCase):
    def test_report_and_version(self):
        with open("tilefish.cpp", encoding="utf-8") as f:
            version = re.search(r'^#define TILEFISH_VERSION "([0-9.]+)"', f.read(), re.M)[1]
        self.assertEqual(run("version").strip().split("\n")[-1], "Tilefish " + version)
        self.assertEqual(subprocess.run([BIN, "--version"], text=True, check=True, stdout=subprocess.PIPE, timeout=60).stdout.strip(), "Tilefish " + version)
        text = run(f"cgp {TWO}", "report")
        self.assertIn("https://github.com/TilefishDev/TileFish/issues/new/choose", text)
        self.assertRegex(text, r"Tilefish " + re.escape(version) + r" on (Windows|macOS|Linux), 64-bit, 2 threads\nWord list: ENABLE, 168551 words\nPosition: \S+ ENOSTXY/ \d+/\d+ \d+")  # not the other rack
        for form in ("wrong-play", "broken", "idea"):  # the page fills in the field `details`
            with open(f".github/ISSUE_TEMPLATE/{form}.yml", encoding="utf-8") as f:
                self.assertRegex(f.read(), r"(?m)^ +id: details$")

    def test_plays_never_searched_have_no_numbers(self):
        seen = 0
        for move in (1, 3, 5, 7):
            analysis = json.loads(run(f"gcg {GAME} {move}", "go 0.2 json").split("\n")[1])
            for i, m in enumerate(analysis["moves"]):
                if m["iterations"] == 0:
                    seen += 1
                    self.assertIsNone(m["win"], m)
                    self.assertIsNone(m["value"], m)
                elif m["iterations"] > 1:
                    self.assertGreaterEqual(m["winMargin"], 0)
                    self.assertGreater(m["valueMargin"], 0)
                    self.assertEqual("gapMargin" in m, i > 0)
        self.assertGreater(seen, 0, "no such play, so nothing was tested")

    def test_table_of_go(self):
        rows = rows_of(run(f"gcg {GAME} 3", "go 0.2"))
        self.assertEqual(list(rows), [1, 2, 3, 4, 5, 6, 7, 8])
        for row in rows.values():
            self.assertRegex(row, r"not searched$|\d \( *\d+\.\d\) +\+?-?\d+\.\d \( *\d+\.\d\) +\d+(  dropped)?$|\? \)")

    def test_table_with_few_tiles_in_the_bag(self):  # four: every legal play is tried
        text = run(f"gcg {GAME} 20", "go 0.5")
        said = re.search(r"(\d+) of (\d+) legal plays tried, the best of them on (\d+) draws, played out to the end, \d\.\ds\.\n", text)
        self.assertTrue(said, text)
        self.assertGreater(int(said[1]), 100)
        self.assertGreaterEqual(int(said[2]), int(said[1]))
        rows = rows_of(text)
        self.assertEqual(list(rows), [1, 2, 3, 4, 5, 6, 7, 8])
        self.assertEqual(rows[1].split()[-1], said[3])

    def test_two_tiles_in_the_bag(self):
        start = "cgp " + TWO
        text = run(start, "go 1.5")
        said = re.search(r"(\d+) of (\d+) legal plays tried, the leaders with up to 36 sets of tiles .* \d\.\ds\.\nwin: .*\n.* the order is not quite that of win%:\n((?:  .*\n)+)best: (.*?)  .*\[pre-endgame\]", text)
        self.assertTrue(said, text)
        self.assertGreaterEqual(int(said[2]), int(said[1]))
        rows = [re.fullmatch(r"  (\S.*?) +win +(\d+\.\d)%  spread +[-+]\d+\.\d +(\d+) sets", row) for row in said[3].splitlines()]
        self.assertTrue(all(rows) and len(rows) == 5, text)
        self.assertEqual(rows[0][1], said[4])
        self.assertTrue(all(0 < int(r[3]) <= 36 and float(r[2]) <= 100 for r in rows), text)
        analysis = json.loads(next(line for line in run(start, "go 1.5 json").split("\n") if line.startswith("{")))
        self.assertEqual((analysis["method"], analysis["exact"]), ("pre-endgame", False))
        self.assertEqual(analysis["moves"][0]["move"], analysis["best"])
        for m in analysis["moves"]:
            self.assertTrue(0 <= m["win"] <= 1 and m["iterations"] == -1 and "winMargin" not in m, m)
        # A move of the reader's is solved beside the best; a short search is by simulation.
        self.assertRegex(run(start, "go 3 include pass"),
                         r"\[pre-endgame\]\nYour move pass: win \d+\.\d%, value [-+]\d+\.\d; its choice: win \d+\.\d%, value ")
        self.assertIn("[simulation]", run(start, "go 0.3"))
        # A pass is among the legal plays already: asking about it must not count or show it twice.
        text = run(f"gcg {GAME} 20", "go 3 include pass", "go 3 json include pass")
        tried, legal = map(int, re.search(r"(\d+) of (\d+) legal plays tried", text).groups())
        self.assertLessEqual(tried, legal)
        listed = [m["move"] for m in json.loads(next(line for line in text.split("\n") if line.startswith("{")))["moves"]]
        self.assertEqual(len(listed), len(set(listed)), listed)

    def test_my_move_with_few_tiles_in_the_bag(self):  # seven: the best move and mine by the same play-outs, and the same in a review
        text = run(f"gcg {GAME} 19", "go 2 json include J9 EH")
        best, mine = json.loads(next(line for line in text.split("\n") if line.startswith("{")))["include"]
        self.assertEqual(mine["move"], "J9 EH")
        self.assertEqual(best["iterations"], mine["iterations"])
        self.assertLess(mine["win"] + mine["gapMargin"], best["win"])
        self.assertTrue(0.03 < best["win"] < 0.2, best)  # about 10%; without `usual_worth` it said 30%
        text = run(f"ui import {GAME}", "ui review 18 1", "ui review 2 0.5")
        few, many = [json.loads(line) for line in text.split("\n") if line.startswith('{"ok":true,"n"')]
        self.assertEqual((few["played"], few["same"]), ("J9 EH", False))
        self.assertGreater(few["winLoss"], few["winMargin"])
        self.assertAlmostEqual(few["winLoss"], few["bestWin"] - few["playedWin"], places=3)
        # Two searches on draws of their own: apart by no more than their margins (95%) allow in 999 of 1,000 cases.
        apart = 1.7 * math.hypot(few["winMargin"], mine["gapMargin"])
        self.assertAlmostEqual(few["winLoss"], best["win"] - mine["win"], delta=max(0.03, apart))
        self.assertLess(apart, 0.15)  # and the margins are small enough for that to say something
        self.assertEqual(many["method"], "simulation")

    def test_and_my_move(self):
        text = run(f"gcg {GAME} 3", "go 2 include exch E")
        self.assertRegex(text, r"\nYour move exch E against it, \d+ iterations each:\n")
        best, mine = rows_of(text.split("Your move")[1]).values()
        self.assertTrue(mine.startswith("exch E "), mine)
        self.assertEqual(best.split()[-1], mine.split()[-1], text)  # neither was dropped, so both were tried equally often
        self.assertIn("2L NO is its choice too", run(f"gcg {GAME} 23", "go 1 include 2L NO"))
        both = json.loads(run(f"gcg {GAME} 3", "go 1 json include exch E").split("\n")[1])["include"]
        self.assertEqual(both[1]["move"], "exch E")
        self.assertEqual(both[0]["iterations"], both[1]["iterations"])
        self.assertLess(both[1]["win"] + both[1]["gapMargin"], both[0]["win"])
        self.assertIn("error: you do not hold", run(f"gcg {GAME} 3", "go 1 include exch Z"))
        self.assertIn("error:", run(f"gcg {GAME} 3", "go 1 json include QQQ"))

    def test_and_my_move_at_the_end(self):
        text = run(f"gcg {GAME} 23", "go 5 include pass")  # the bag is empty
        self.assertRegex(text, r"Your move pass: win .*, value -?\+?\d+\.0; its choice: win 100\.0%, value \+24\.0\n")
        # One tile in the bag, and a play that is not among the first five shown.
        solved = json.loads(run(f"gcg {GAME} 21", "go 5 json").split("\n")[1])
        self.assertEqual(solved["method"], "pre-endgame")
        move = solved["moves"][6]["move"]
        text = run(f"gcg {GAME} 21", f"go 5 include {move}")
        self.assertRegex(text, r"\nYour move " + re.escape(move) + r": win \d+\.\d%, value [-+]\d+\.\d; its choice: ")

    def test_the_same_answer_every_time(self):
        # As docs/PROGRAMMERS.md says it: one thread, a fixed amount of work and a seed.
        def answer(seed):
            text = run("threads 1", f"player champion:iters=2000,time=1000,seed={seed}", f"gcg {GAME} 3", "go json")
            analysis = json.loads(next(line for line in text.split("\n") if line.startswith("{")))
            analysis.pop("seconds")
            return analysis
        self.assertEqual(answer(7), answer(7))
        self.assertNotEqual(answer(7), answer(8))

    def test_the_other_rack_is_not_shown_as_known(self):
        cgp = "15/15/15/15/15/15/15/5CAT7/15/15/15/15/15/15/15 AEINRST/ 5/0 0"
        self.assertIn(cgp + " lex", run("cgp " + cgp, "showcgp"))
        self.assertRegex(run("cgp " + cgp, "showcgp all"), r" AEINRST/[A-Z?]{7} 5/0 0")

    def test_review(self):
        text = run(f"review {GAME} 0.3")
        self.assertIn("win% lost (+/-)", text)
        lines = [r for r in text.split("\n") if re.match(r" *\d+  [12]  ", r)]
        self.assertGreater(len(lines), 20)
        sure = {}
        for line in lines:
            m = re.search(r" (\d+\.\d) (?:\( *(\d+\.\d)\))? +\d+\.\d +\d+\.\d(?:  (\S+))?$", line)
            self.assertTrue(m, line)
            loss, margin = float(m[1]), m[2]
            if m[3] in ("?", "??"):
                self.assertTrue(margin is None or loss >= float(margin), line)
                sure[int(line.split()[0])] = loss
            elif m[3] == "(?)":
                self.assertLessEqual(loss, float(margin), line)
            else:
                self.assertLessEqual(loss, 2.0, line)
        # The list at the end: the same moves, costliest first, at most five.
        listed = [int(n) for n in re.findall(r"^ *(\d+)  player [12] with .* played .* to win\. Stronger:$", text, re.M)]
        self.assertEqual(len(listed), min(5, len(sure)), text)
        losses = [sure[n] for n in listed]
        self.assertEqual(losses, sorted(sure.values(), reverse=True)[:5])
        for n, played, better in re.findall(r"^ *(\d+)  player [12] with \S+ played (.*?) for \d+: .*\n((?:       .*\n)+)", text, re.M):
            self.assertNotIn(f"       {played} ", better, f"move {n}")
        self.assertIn("go 30 include MOVE" if sure else "No move cost 2% or more", text)


if __name__ == "__main__":
    unittest.main()
