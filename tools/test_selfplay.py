# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests for the self-play data generator (tools/selfplay.cpp) and its checker.

Build the generator first (CI does this in selftest.yml):
    g++ -O2 -std=c++17 -pthread -Wall -Werror tools/selfplay.cpp -o selfplay
    python3 -m pytest -q tools/test_selfplay.py
SELFPLAY_BIN overrides the path of the binary.
"""
import os
import subprocess
import sys

import pytest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.environ.get("SELFPLAY_BIN", os.path.join(ROOT, "selfplay"))
LEX = os.path.join(ROOT, "ENABLE.txt")
sys.path.insert(0, os.path.join(ROOT, "tools"))
import selfplay_check as sc  # noqa: E402

EMPTY_BOARD = "/".join(["15"] * 15)


def run(out, games, seed, *extra, check=True):
    cmd = [BIN, LEX, str(out), str(games), str(seed)] + [str(x) for x in extra]
    r = subprocess.run(cmd, capture_output=True, text=True, timeout=900)
    if check:
        assert r.returncode == 0, r.stdout + r.stderr
    return r


def data_lines(path):
    with open(path, encoding="utf-8", newline="") as f:
        return [line for line in f.read().split("\n") if line and not line.startswith("#")]


def rows(path):
    out = []
    for line in data_lines(path):
        g, ply, bag, cgp, spread, result = line.split("\t")
        out.append((int(g), int(ply), int(bag), cgp, int(spread), result))
    return out


def test_one_position_per_game_with_consistent_labels(tmp_path):
    out = tmp_path / "a.tsv"
    run(out, 6, 123)
    got = rows(out)
    assert [r[0] for r in got] == list(range(6))  # sample 1: one position per game, in order
    for g, ply, bag, cgp, spread, result in got:
        assert ply >= 0 and 0 <= bag <= 86
        assert result == ("1" if spread > 0 else "0.5" if spread == 0 else "0")
        assert " lex ENABLE;" in cgp
    summary = sc.check(str(out), games=6)
    assert summary["games"] == 6 and summary["positions"] == 6


def test_every_position_of_a_game_alternates_sides(tmp_path):
    out = tmp_path / "all.tsv"
    run(out, 3, 7, "sample", "all")
    by_game = {}
    for r in rows(out):
        by_game.setdefault(r[0], []).append(r)
    assert sorted(by_game) == [0, 1, 2]
    for game in by_game.values():
        assert [r[1] for r in game] == list(range(len(game))) and len(game) >= 10
        assert game[0][3].split(" ")[0] == EMPTY_BOARD  # ply 0 is the empty board
        assert game[0][2] == 86  # 100 tiles less two racks of 7
        for a, b in zip(game, game[1:]):
            assert b[4] == -a[4]  # the side to move alternates, so the final spread flips sign
            assert b[2] <= a[2]  # the bag never grows (an exchange leaves it the same size)
    sc.check(str(out), games=3)


def test_same_seed_same_file_whatever_the_threads(tmp_path):
    a, b, c, d = (tmp_path / n for n in ("a.tsv", "b.tsv", "c.tsv", "d.tsv"))
    run(a, 8, 99)
    run(b, 8, 99)
    run(c, 8, 99, "threads", 3)
    assert a.read_bytes() == b.read_bytes() == c.read_bytes()
    run(d, 8, 100)
    assert data_lines(d) != data_lines(a)


def test_shards_add_up_to_one_run(tmp_path):
    whole, s1, s2 = tmp_path / "w.tsv", tmp_path / "s1.tsv", tmp_path / "s2.tsv"
    run(whole, 6, 5, "sample", "all")
    run(s1, 3, 5, "sample", "all", "first", 0)
    run(s2, 3, 5, "sample", "all", "first", 3)
    assert data_lines(s1) + data_lines(s2) == data_lines(whole)


def test_resumes_after_a_crash(tmp_path):
    full, part = tmp_path / "full.tsv", tmp_path / "part.tsv"
    run(full, 5, 42, "sample", "all")
    text = full.read_text(encoding="utf-8")
    cut = text.index("\n3\t") + 20  # a crash in the middle of one of game 3's lines
    part.write_text(text[:cut], encoding="utf-8", newline="")
    r = run(part, 5, 42, "sample", "all")
    assert part.read_bytes() == full.read_bytes()
    # The last game whose lines survive (game 2) may itself have been cut short, so it is
    # played again: a game is written in one piece, but a crash can stop that piece midway.
    assert "resuming at game 2" in r.stderr


def test_refuses_to_append_other_settings(tmp_path):
    out = tmp_path / "x.tsv"
    run(out, 2, 1)
    before = out.read_bytes()
    r = run(out, 2, 2, check=False)  # another seed must not be appended to this file
    assert r.returncode != 0
    assert out.read_bytes() == before


def test_checker_rejects_damaged_shards(tmp_path):
    out = tmp_path / "ok.tsv"
    run(out, 3, 11)
    good = out.read_text(encoding="utf-8").split("\n")

    def damaged(name, lines):
        p = tmp_path / name
        p.write_text("\n".join(lines), encoding="utf-8", newline="")
        with pytest.raises(sc.CheckError):
            sc.check(str(p), games=3)

    f = good[1].split("\t")
    f[5] = "1" if f[5] != "1" else "0"  # a result that contradicts the spread
    damaged("result.tsv", [good[0], "\t".join(f)] + good[2:])
    damaged("header.tsv", good[1:])  # no header
    damaged("order.tsv", [good[0], good[2], good[1]] + good[3:])  # games out of order
    damaged("missing.tsv", [good[0], good[1], good[2], ""])  # game 2 missing
    damaged("board.tsv", [good[0], good[1].replace("/", "/1", 1)] + good[2:])  # a row of 16
    damaged("cut.tsv", ["\n".join(good)[:-5]])  # the last line cut short
    assert sc.check(str(out), games=3)["games"] == 3


def test_judges_moves_of_every_position_with_tiles_in_the_bag(tmp_path):
    plain, judged, again = (tmp_path / n for n in ("plain.tsv", "judged.tsv", "again.tsv"))
    run(plain, 3, 5, "sample", "all")
    run(judged, 3, 5, "sample", "all", "candidates", 4, "deals", 2)
    run(again, 3, 5, "sample", "all", "candidates", 4, "deals", 2, "threads", 3)
    assert judged.read_bytes() == again.read_bytes()
    lines = data_lines(judged)
    with_bag = [line for line in data_lines(plain) if int(line.split("\t")[2]) > 0]
    assert [line.rsplit("\t", 1)[0] for line in lines] == with_bag and 20 < len(lines) < len(data_lines(plain))
    assert sc.check(str(judged), games=3)["positions"] == len(lines)
    for line in lines:
        moves = [m.split("|")[0] for m in line.split("\t")[6].split(";")]
        assert len(moves) == 4 and (int(line.split("\t")[2]) < 7 or len(set(moves)) == 4)
    head = judged.read_text(encoding="utf-8").split("\n")[0]
    for name, text in (("few", head + "\n" + lines[0].rsplit(";", 1)[0]), ("sure", head + "\n" + lines[0].replace("|0.", "|1.", 1)),
                       ("six", head + "\n" + lines[0].rsplit("\t", 1)[0]), ("head", head.rsplit(" ", 1)[0] + "\n" + lines[0])):
        (tmp_path / name).write_text(text + "\n", encoding="utf-8", newline="")
        with pytest.raises(sc.CheckError, match="moves|fields|go together"):
            sc.check(str(tmp_path / name))
    for bad in (["candidates", 4], ["deals", 2], ["candidates", 1, "deals", 2], ["candidates", 17, "deals", 2]):
        assert run(tmp_path / "bad.tsv", 1, 1, *bad, check=False).returncode == 2
