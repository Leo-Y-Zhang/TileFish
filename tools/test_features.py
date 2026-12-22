# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests for the network inputs (`selfplay features`, tools/features.py; docs/NEURAL.md stage 1).

Build the generator first (CI does this in selftest.yml):
    g++ -O2 -std=c++17 -pthread -Wall -Werror tools/selfplay.cpp -o selfplay
    python3 -m pytest -q tools/test_features.py
SELFPLAY_BIN overrides the path of the binary.  The cross-sets are checked against the word
list itself, independently of the engine's move generator.
"""
import os
import re
import subprocess
import sys

import numpy as np
import pytest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.environ.get("SELFPLAY_BIN", os.path.join(ROOT, "selfplay"))
LEX = os.path.join(ROOT, "ENABLE.txt")
sys.path.insert(0, os.path.join(ROOT, "tools"))
import features as ft  # noqa: E402
import judged_luck as jl  # noqa: E402

# An independent copy of the tile distribution and the board (tilefish.cpp TILE_COUNT, LAYOUT).
TILE_COUNT = [2, 9, 2, 2, 4, 12, 2, 3, 2, 9, 1, 1, 4, 2, 6, 8, 2, 1, 6, 4, 6, 4, 2, 2, 1, 2, 1]
LAYOUT = [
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
]
PREMIUM_CODE = {" ": 0, "'": 1, '"': 2, "-": 3, "=": 4}
ALL_LETTERS = sum(1 << L for L in range(1, 27))


def run(*args, check=True):
    r = subprocess.run([BIN] + [str(a) for a in args], capture_output=True, text=True, timeout=900)
    if check:
        assert r.returncode == 0, r.stdout + r.stderr
    return r


def rows(path):
    out = []
    with open(path, encoding="utf-8", newline="") as f:
        for line in f.read().split("\n"):
            if line and not line.startswith("#"):
                g, ply, bag, cgp, spread, result = line.split("\t")
                out.append((int(g), int(ply), int(bag), cgp, int(spread), result))
    return out


def parse_board(rows_text):
    """Board from a CGP board field: 225 (letter 1..26 or 0, is_blank)."""
    board = []
    for row in rows_text.split("/"):
        i = 0
        while i < len(row):
            if row[i].isdigit():
                j = i
                while j < len(row) and row[j].isdigit():
                    j += 1
                board += [(0, False)] * int(row[i:j])
                i = j
            else:
                board.append((ord(row[i].upper()) - 64, row[i].islower()))
                i += 1
    assert len(board) == 225
    return board


def rack_counts(text):
    c = [0] * 27
    for ch in text:
        c[0 if ch == "?" else ord(ch) - 64] += 1
    return c


def cross_set(board, words, r, c, across):
    """Letters that may go on empty square (r, c) for a play across (the word formed down
    through it must be valid) or down (the word formed across)."""
    dr, dc = (1, 0) if across else (0, 1)

    def letter(rr, cc):
        return board[rr * 15 + cc][0] if 0 <= rr < 15 and 0 <= cc < 15 else 0

    before, rr, cc = "", r - dr, c - dc
    while letter(rr, cc):
        before = chr(64 + letter(rr, cc)) + before
        rr, cc = rr - dr, cc - dc
    after, rr, cc = "", r + dr, c + dc
    while letter(rr, cc):
        after += chr(64 + letter(rr, cc))
        rr, cc = rr + dr, cc + dc
    if not before and not after:
        return ALL_LETTERS
    return sum(1 << L for L in range(1, 27) if before + chr(64 + L) + after in words)


@pytest.fixture(scope="module")
def shard(tmp_path_factory):
    d = tmp_path_factory.mktemp("feat")
    tsv, feat = d / "s.tsv", d / "s.feat"
    run(LEX, tsv, 3, 4242, "sample", "all")
    run("features", LEX, tsv, feat)
    return tsv, feat


@pytest.fixture(scope="module")
def words():
    with open(LEX, encoding="utf-8") as f:
        return {w.strip().upper() for w in f if w.strip() and len(w.strip()) <= 15}


def test_right_after_a_move_its_player_sees_the_next_position_of_the_game(tmp_path):
    """`features ... after` works out the static player's move again; the game's next line shows what it really was."""
    tsv, plain, after = tmp_path / "s.tsv", tmp_path / "s.feat", tmp_path / "after.feat"
    run(LEX, tsv, 30, 4243, "sample", "all")
    run("features", LEX, tsv, plain)
    run("features", LEX, tsv, after, "after")
    meta, _, recs = ft.read(after)
    assert meta["view"] == "after" and "view" not in ft.read(plain)[0]
    before = {(int(r["game"]), int(r["ply"])): r for r in ft.read(plain)[2]}
    assert [(int(r["game"]), int(r["ply"])) for r in recs] == [k for k in before if k[1] >= 4]  # not the random opening
    followed = exchanged = 0
    for r in recs:
        game, ply = int(r["game"]), int(r["ply"])
        was, then = before[game, ply], before.get((game, ply + 1))
        assert r["result"] == was["result"] and r["final_spread"] == was["final_spread"]  # still the same player's
        gone = was["rack"].astype(int) - r["rack"]
        assert (gone >= 0).all()
        new = np.flatnonzero(r["board"] != was["board"])
        tiles = np.bincount([0 if t & ft.BLANK_BIT else int(t) & 31 for t in r["board"][new]], minlength=27)
        if len(new):  # a play: the tiles gone from the rack are on the board
            assert (tiles == gone).all() and (r["unseen"] == was["unseen"]).all()
        else:  # an exchange (or a pass): they are back among the unseen tiles
            exchanged += gone.sum() > 0
            assert (r["unseen"].astype(int) == was["unseen"].astype(int) + gone).all() and r["my_score"] == was["my_score"]
        assert r["opp_n"] == was["opp_n"] and int(r["bag"]) + int(r["opp_n"]) == r["unseen"].sum()
        if then is not None:
            followed += 1
            assert all((r[k] == then[k]).all() for k in ("board", "xchk_across", "xchk_down"))
            assert (r["my_score"], r["opp_score"], r["zeros"]) == (then["opp_score"], then["my_score"], then["zeros"])
    assert followed > 400 and exchanged > 0


def test_one_record_per_position_with_the_shards_labels(shard):
    tsv, feat = shard
    meta, premium, recs = ft.read(feat)
    got = rows(tsv)
    assert meta["lexicon"] == "ENABLE" and len(recs) == len(got) > 20
    for rec, (g, ply, bag, cgp, spread, result) in zip(recs, got):
        assert (int(rec["game"]), int(rec["ply"]), int(rec["bag"])) == (g, ply, bag)
        assert int(rec["final_spread"]) == spread
        assert int(rec["result"]) == {"0": 0, "0.5": 1, "1": 2}[result]


def test_board_racks_scores_and_unseen_tiles_match_the_position(shard):
    tsv, feat = shard
    _, _, recs = ft.read(feat)
    for rec, (_, _, bag, cgp, _, _) in zip(recs, rows(tsv)):
        b, racks, scores, zeros = cgp.split(" ")[:4]
        board = parse_board(b)
        assert [int(x) for x in rec["board"]] == [L + (128 if blank else 0) for L, blank in board]
        mine = rack_counts(racks.split("/")[0])
        assert [int(x) for x in rec["rack"]] == mine
        unseen = list(TILE_COUNT)
        for L, blank in board:
            if L:
                unseen[0 if blank else L] -= 1
        unseen = [u - m for u, m in zip(unseen, mine)]
        assert [int(x) for x in rec["unseen"]] == unseen
        assert int(rec["opp_n"]) == min(7, sum(unseen)) and int(rec["bag"]) == sum(unseen) - int(rec["opp_n"]) == bag
        my, opp = (int(x) for x in scores.split("/"))
        assert (int(rec["my_score"]), int(rec["opp_score"]), int(rec["zeros"])) == (my, opp, int(zeros))


def test_cross_sets_agree_with_the_word_list(shard, words):
    tsv, feat = shard
    _, _, recs = ft.read(feat)
    checked = 0
    for rec, (_, _, _, cgp, _, _) in zip(recs, rows(tsv)):
        board = parse_board(cgp.split(" ")[0])
        for s in range(225):
            r, c = divmod(s, 15)
            if board[s][0]:
                assert int(rec["xchk_across"][s]) == 0 and int(rec["xchk_down"][s]) == 0
                continue
            assert int(rec["xchk_across"][s]) == cross_set(board, words, r, c, True), (cgp, s, "across")
            assert int(rec["xchk_down"][s]) == cross_set(board, words, r, c, False), (cgp, s, "down")
            checked += 1
    assert checked > 5000


def test_premium_squares_are_the_board_layout(shard):
    _, premium, _ = ft.read(shard[1])
    assert [int(p) for p in premium] == [PREMIUM_CODE[ch] for row in LAYOUT for ch in row]


def test_tensors(shard):
    meta, premium, recs = ft.read(shard[1])
    x = ft.tensors(recs, premium)
    n = len(recs)
    assert x["squares"].shape == (n, 225, 85) and x["tiles"].shape == (n, 27, 3) and x["state"].shape == (n, 6)
    assert np.all(x["squares"][..., 0:27].sum(axis=2) == 1)  # exactly one tile class per square
    assert np.all(x["squares"][..., 28:33].sum(axis=2) == 1)  # exactly one premium class
    empty = recs["board"] == 0
    assert np.all(x["squares"][..., 0][empty] == 1) and np.all(x["squares"][..., 0][~empty] == 0)
    assert np.all(x["squares"][..., 33:][~empty] == 0)  # occupied squares take no letter
    total = recs["unseen"].sum(axis=1)
    assert np.allclose(x["tiles"][..., 2].sum(axis=1)[total > 0], 1.0)
    assert np.array_equal(x["state"][:, 2], x["state"][:, 0] - x["state"][:, 1])
    assert set(np.unique(x["result"])) <= {0.0, 0.5, 1.0}
    assert np.array_equal(x["result"] > 0.5, x["spread"] > 0)


def test_same_shard_same_bytes(shard, tmp_path):
    tsv, feat = shard
    again = tmp_path / "again.feat"
    run("features", LEX, tsv, again)
    assert again.read_bytes() == feat.read_bytes()


def test_refuses_a_shard_of_another_word_list(shard, tmp_path):
    r = run("features", os.path.join(ROOT, "OXENDICT.txt"), shard[0], tmp_path / "x.feat", check=False)
    assert r.returncode != 0 and "lexicon" in (r.stdout + r.stderr)


def test_a_file_cut_short_is_refused(shard, tmp_path):
    cut = tmp_path / "cut.feat"
    data = shard[1].read_bytes()
    cut.write_bytes(data[:-1])
    with pytest.raises(ValueError):
        ft.read(cut)


def test_moves_judged_in_a_position_become_records_that_share_their_deals(tmp_path):
    plain, judged, one, four = (tmp_path / n for n in ("plain.tsv", "judged.tsv", "one.feat", "four.feat"))
    run(LEX, plain, 40, 4244, "sample", "all")
    run(LEX, judged, 40, 4244, "sample", "all", "candidates", 4, "deals", 1, "threads", 2)
    run("features", LEX, plain, one, "after", "deals", 1)
    run("features", LEX, judged, four, "after")
    meta, _, recs = ft.read(four)
    assert (meta["view"], meta["candidates"], meta["deals"]) == ("after", "4", "1")
    with open(judged, encoding="utf-8") as f:
        lines = [line.rstrip("\n").split("\t") for line in f if not line.startswith("#")]
    recs = recs.reshape(len(lines), 4)

    # The first move is the static player's: its record is the one made from the game itself, look ahead and all.
    known = {(int(r["game"]), int(r["ply"])): r for r in ft.read(one)[2]}
    compared = 0
    for r in recs[:, 0]:
        k = known.get((int(r["game"]), int(r["ply"])))
        assert (k is None) == (r["ply"] < 4)  # the game did not go on with it in the random opening
        if k is not None:
            compared += 1
            for n in ft.RECORD_AFTER.names:
                assert np.array_equal(r[n], k[n]), n
            assert abs(r["ahead_win"] - k["ahead_win"]) < 1e-5 and abs(r["ahead_spread"] - k["ahead_spread"]) < 1e-3
    assert compared > 500

    # Every record is the position after the move its line names.
    kinds = {"exch": 0, "pass": 0, "play": 0}
    for (game, ply, _, cgp, spread, _, moves), group in zip(lines, recs):
        board, rack, scores = cgp.split(" ")[:3]
        board = parse_board(board)
        was = np.array([letter | (ft.BLANK_BIT if blank else 0) for letter, blank in board])
        for text, r in zip(moves.split(";"), group):
            move, win, points = text.split("|")
            assert (int(r["game"]), int(r["ply"]), int(r["final_spread"])) == (int(game), int(ply), int(spread))
            assert abs(r["ahead_win"] - float(win)) < 1e-6 and abs(r["ahead_spread"] - float(points)) < 1e-3
            gone = np.array(rack_counts(rack.split("/")[0])) - r["rack"]
            new = r["board"][np.flatnonzero(r["board"] != was)]
            word = move.split(" ")[-1]
            kind = move.split(" ")[0] if move.split(" ")[0] in kinds else "play"
            kinds[kind] += 1
            if kind == "play":
                assert np.array_equal(gone, np.bincount([0 if t & ft.BLANK_BIT else t & 31 for t in new], minlength=27))
                laid = re.sub(r"\(.*?\)", "", word)
                assert sorted(laid.upper()) == sorted(chr(64 + (int(t) & 31)) for t in new) and r["my_score"] > int(scores.split("/")[0])
            else:
                assert len(new) == 0 and r["my_score"] == int(scores.split("/")[0])
                assert np.array_equal(gone, rack_counts(word if kind == "exch" else ""))
    assert kinds["play"] > 1000 and kinds["exch"] > 20

    # What the static evaluation misses, luck above all, is much the same for the moves of a position.
    off = recs["ahead_win"].astype(float) - 1 / (1 + np.exp(-recs["base_logit"].astype(float)))
    shared = 1 - (off[:, 1:] - off[:, :1]).var() / (off[:, 1:].var() + off[:, 0].var())
    print(f"luck shared by the moves of a position: {shared:.2f}")
    assert shared > 0.3

    for bad in ([], ["after", "deals", 2]):
        assert run("features", LEX, judged, tmp_path / "bad.feat", *bad, check=False).returncode == 2
    text = judged.read_text(encoding="utf-8").split("\n")
    for wrong in ("8D ZZZZZ", "exch ZZZZZ"):
        line = text[1].split("\t")
        (tmp_path / "bad.tsv").write_text("\n".join([text[0], "\t".join(line[:6] + [wrong + line[6][line[6].index("|"):]]), ""]), encoding="utf-8")
        assert run("features", LEX, tmp_path / "bad.tsv", tmp_path / "bad.feat", "after", check=False).returncode == 1
    assert not (tmp_path / "bad.feat").exists()


def test_the_luck_of_a_look_ahead_is_told_from_what_moves_are_worth(tmp_path, capsys):
    # Made-up positions: 8 moves truly 2 points apart (standard deviation), 12 points of luck a deal, and a static evaluation that sees nothing.
    rng = np.random.default_rng(1)
    true, luck = 0.5 + 0.02 * rng.standard_normal((20000, 8)), 0.12 * rng.standard_normal((20000, 8, 64))
    looks = [(k, true + luck[:, :, :k].mean(2)) for k in (16, 1, 64, 4)]
    for r, deals in zip(jl.study(looks, np.full((20000, 8), 0.5)), (1, 4, 16), strict=True):
        noise = 0.12 ** 2 / deals
        assert r["deals"] == deals and r["left"] == pytest.approx(noise / (noise + 0.02 ** 2), abs=0.006)
        # The best of 8 by such a look: 1.4236 standard deviations up on what it sees, of which this share is real.
        assert abs(r["gain"] - 100 * 0.02 ** 2 / (noise + 0.02 ** 2) ** 0.5 * 1.4236) < 4 * r["error"]
    # Real shards: the deals of a shorter look are the first ones of a longer look.
    shards = [tmp_path / f"d{d}.tsv" for d in (1, 2, 4)]
    for d, path in zip((1, 2, 4), shards):
        run(LEX, path, 60, 4245, "sample", 4, "candidates", 6, "deals", d)
    run("features", LEX, shards[2], tmp_path / "d4.feat", "after")
    jl.main([str(p) for p in shards] + ["--base", str(tmp_path / "d4.feat")])
    assert "240 positions, 6 moves each" in capsys.readouterr().out
    one, two, four = (jl.read(p)[2] for p in shards)
    for later in (2 * two - one, 2 * four - two):  # the second deal alone, and the third and the fourth
        assert later.min() > -1e-4 and later.max() < 1 + 1e-4
    run(LEX, tmp_path / "other.tsv", 60, 4246, "sample", 4, "candidates", 6, "deals", 8)
    with pytest.raises(SystemExit, match="the same moves"):
        jl.main([str(shards[0]), str(tmp_path / "other.tsv")])
