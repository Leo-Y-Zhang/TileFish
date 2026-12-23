#!/usr/bin/env python3
"""Checks quackle_bot against games that Quackle itself recorded.

    quackle_check.py QUACKLE_DIR LEXICON     (after tools/build_quackle_bot.sh)

Quackle keeps reference games for its own regression tests (test/regression/suites): its
Speedy Player against itself, with every rack and every move.  In each position the bot
must find the recorded move, both with Quackle's player run as it is and under the bot's
own clock with time to spare.  That covers the position it builds from a CGP (board,
racks, scores, tiles left), the word list files, and what the clock does to the endgame
solver.  Prints one line, and fails if a move differs.
"""

import glob
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import referee  # noqa: E402

LINE = re.compile(r"^with (\S+), .* commits to (.*?) *\(score = (-?\d+), equity = ")


def recorded_games(quackle, lexicon):
    games = []
    for path in sorted(glob.glob(os.path.join(quackle, "test/regression/suites", lexicon.lower() + "-english",
                                              "expected", "selfplay-*.out"))):
        with open(path) as f:
            for line in f:
                if line.startswith("NEW GAME"):
                    games.append([])
                m = LINE.match(line)
                if m:
                    games[-1].append((m.group(1), m.group(2) if m.group(2) != "-" else "pass", int(m.group(3))))
    return games


def positions(game):
    """(CGP, recorded move, bag) for each move of a recorded game."""
    g = referee.Game(set(), 0)
    g.zeros = 0
    for rack, text, score in game:
        unseen = [t for t, n in referee.DIST.items() for _ in range(n)]
        for t in [x for row in g.board for x in row if x is not None]:
            unseen.remove("?" if t.islower() else t)
        for t in rack:
            unseen.remove(t)
        me = g.turn
        ends = len(unseen) <= referee.RACK  # the bag is empty: the referee shows the opponent's rack
        g.racks[me], g.racks[1 - me] = list(rack), unseen if ends else []
        yield g.cgp(show_opp=ends), text, 0 if ends else len(unseen) - referee.RACK
        move = g.parse(text)
        if move[0] == "place":
            _, row, col, down, cells = move
            for i, (ch, through) in enumerate(cells):
                if not through:
                    g.board[row + i * down][col + i * (1 - down)] = ch
        g.scores[me] += score
        g.zeros = 0 if move[0] == "place" and score > 0 else g.zeros + 1
        g.turn = 1 - me


def same(a, b):
    g = referee.Game(set(), 0)
    a, b = g.parse(a), g.parse(b)
    return sorted(a[1]) == sorted(b[1]) if a[0] == b[0] == "exch" else a == b


def main():
    quackle, lexicon = sys.argv[1], sys.argv[2]
    games = recorded_games(quackle, lexicon)
    if not games:
        raise SystemExit("no recorded games for " + lexicon)
    wrong = 0
    for how in (["nolimit"], []):
        bot = referee.Engine("proto:%s/bin/quackle_bot %s %s 1 speedy %s" % (quackle, quackle, lexicon, " ".join(how)), "quackle")
        moves, slowest = 0, 0.0
        for game in games:
            for cgp, text, bag in positions(game):
                found = bot.best(cgp, 600000)
                moves += 1
                slowest = max(slowest, bot.info["ms"])
                if not same(found, text):
                    wrong += 1
                    print("  differs: recorded %r, found %r, %s  [%s]" % (text, found, bot.info, cgp))
        bot.close()
        print("recorded games, %s: %d games, %d moves, %s, slowest %.0f ms" % (
            "its own player" if how else "under the clock", len(games), moves,
            "%d differ" % wrong if wrong else "all found", slowest))
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main())
