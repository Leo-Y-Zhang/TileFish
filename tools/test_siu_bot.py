"""The SIU front end against a scripted engine; run with python3 -m pytest tools/test_siu_bot.py."""

import json
import os
import subprocess
import sys

import pytest

from tools import siu_bot

BOARD = "15/15/15/15/15/15/15/6CATs5/7X7/7E7/15/15/15/15/15"

# Speaks just enough SIU.  What it does with a turn depends on the mover's rack.
ENGINE = r"""
import sys
rack = lm = ""
searching = refused = False
lingering = 3
for line in sys.stdin:
    t = line.split()
    if t[0] == "siu":
        print("id name Stub 1\ncapability gen sim auto stop\nsiuok")
    elif t[0] == "isready":
        print("readyok")
    elif t[0] == "position" and "LINGERS/" in line and lingering:  # its last search is not over yet
        lingering -= 1
        print("info string error busy")
    elif t[0] == "position":
        rack, lm = t[3].split("/")[0], line.partition(" -lm ")[2].strip()
        refused = rack == "BADLAST" and bool(lm)
        if refused:
            print("info string error bad-position lm")
    elif t[:2] == ["go", "gen"]:
        print("info gen move 8D.ZA score 11 eq 11 leave -\nbestmove 8D.ZA")
    elif t[0] == "go" and refused:  # it searches the position before, until it is told to stop
        searching = True
    elif t[0] == "go" and rack == "REFUSED":
        print("info string error bad-go")
    elif t[0] == "go" and rack == "FAILING":
        print("info string provenance engine=Stub/1 x-crab-player=static-fallback\ninfo string error x-crab-turn-failed panic\nbestmove 8D.FA")
    elif t[0] == "go" and rack == "STATIC?":
        print("info string provenance engine=Stub/1 x-crab-player=static-fallback\nbestmove 8D.ST")
    elif t[0] == "go" and rack == "SLOWEST":
        searching = True
    elif t[0] == "go":
        print("info string mode sim\ninfo sim move 8D.QI score 1\ninfo x-turn lm=%s ms=%s\nbestmove %s" % (
            lm.replace(" ", "_"), t[-1], {"SWAPALL": "ex.AL?.SWAPALL", "NOTHING": "pass"}.get(rack, "8G.(CATs)UP.UPQQQQQ")))
        if rack == "GOSSIPY":
            print("info string late news\nbestmove 1A.WRONG")
    elif t[0] == "stop" and searching:
        searching = False
        print("bestmove K1.L(E)T")
    sys.stdout.flush()
"""


def play(tmp_path, *turns, ms=300):
    """One session: each turn a rack, or a rack and the game so far; the answers, and what is said with each."""
    stub = tmp_path / "stub.py"
    stub.write_text(ENGINE)
    sent = "isready\n"
    for turn in turns:
        rack, history = turn if isinstance(turn, tuple) else (turn, "")
        sent += "history %s\n" % history if history else ""
        sent += "position cgp %s %s/ 0/14 0\ngo movetime %d\n" % (BOARD, rack, ms)
    out = subprocess.run([sys.executable, siu_bot.__file__, "--lexicon", "CSW24", "--", sys.executable, str(stub)],
                         input=sent + "quit\n", capture_output=True, text=True, timeout=60).stdout.splitlines()
    assert out[0] == "readyok" and len(out) == 1 + 2 * len(turns)
    return [(out[k + 1], json.loads(out[k][5:])) for k in range(1, len(out), 2)]


@pytest.mark.parametrize("line,operand", [
    (">p2: EX H8 .XE +14 24", "H8.(A)XE 14"),
    (">p2: ? 8G ...s +6 16", "8G.(CAT)s 6"),
    (">p2: ABC -ABC +0 10", "ex.3"),
    (">p2: A - +0 10", "pass"),
])
def test_last_move_is_written_as_the_cgp_operand(line, operand):
    history = "#player1 p1 p1 | >p1: E - +0 0 | %s | #rack1 AEINRST" % line
    assert siu_bot.last_move(history, BOARD + " AEINRST/ 0/24 0") == " -lm " + operand


def test_no_move_yet_has_no_operand():
    assert siu_bot.last_move("#player1 p1 p1 | #rack1 AEINRST", BOARD + " AEINRST/ 0/0 0") == ""


@pytest.mark.parametrize("rack,move", [("AEINRST", "8G (CATs)UP"), ("SWAPALL", "exch AL?"), ("NOTHING", "pass")])
def test_moves_reach_the_referee_in_its_notation(tmp_path, rack, move):
    (best, info), = play(tmp_path, rack)
    assert best == "bestmove " + move
    assert "fallback" not in info and info["mode"] == "sim"
    lm, ms = info["x-turn"].split()
    assert lm == "lm=" and 200 < int(ms[3:]) < 300  # what is left of the 300 ms, never more


def test_the_last_move_is_passed_on(tmp_path):
    (_, info), = play(tmp_path, ("AEINRST", "#player1 p1 p1 | >p2: EX H8 .XE +14 14 | #rack1 AEINRST"))
    assert info["x-turn"].split()[0] == "lm=H8.(A)XE_14"


def test_a_position_refused_for_its_last_move_is_sent_again_without_it(tmp_path):
    (best, info), = play(tmp_path, ("BADLAST", "#player1 p1 p1 | >p2: EX H8 .XE +14 14 | #rack1 BADLAST"))
    assert best == "bestmove 8G (CATs)UP" and info["refused"] == 1 and "fallback" not in info
    assert int(info["x-turn"].split()[1][3:]) > 200  # the search of the wrong position was stopped at once


def test_a_refused_search_falls_back_to_the_engines_static_move(tmp_path):
    (best, info), = play(tmp_path, "REFUSED")
    assert best == "bestmove 8D ZA" and info["fallback"] == "static" and info["errors"] == ["bad-go"]


def test_a_search_that_fails_on_the_way_keeps_its_answer_and_the_next_turn_its_own(tmp_path):
    (best, info), (following, _) = play(tmp_path, "FAILING", "SWAPALL")
    assert best == "bestmove 8D FA" and info["errors"] == ["x-crab-turn-failed panic"] and info["fallback"]
    assert following == "bestmove exch AL?"


def test_an_engine_that_played_its_static_move_is_counted(tmp_path):
    (best, info), = play(tmp_path, "STATIC?")
    assert best == "bestmove 8D ST" and info["fallback"] == "the engine's static move"


def test_lines_left_over_from_a_turn_are_not_the_next_answer(tmp_path):
    (best, _), (following, _) = play(tmp_path, "GOSSIPY", "SWAPALL")
    assert best == "bestmove 8G (CATs)UP" and following == "bestmove exch AL?"


def test_an_engine_that_is_busy_a_moment_longer_is_asked_again(tmp_path):
    (best, info), = play(tmp_path, "LINGERS")
    assert best == "bestmove 8G (CATs)UP" and "refused" not in info and "errors" not in info


def test_an_engine_past_its_time_is_stopped(tmp_path):
    (best, info), = play(tmp_path, "SLOWEST")
    assert best == "bestmove K1 L(E)T" and info["late"] is True


@pytest.mark.skipif(not hasattr(os, "sched_getaffinity"), reason="Linux only")
def test_one_cpu_is_each_engines_own_and_never_shared(monkeypatch, tmp_path):
    monkeypatch.setattr(siu_bot.tempfile, "gettempdir", lambda: str(tmp_path))
    every = os.sched_getaffinity(0)
    try:
        held = []
        for _ in every:
            held.append(siu_bot.own_cpu(0.2))
            held.append(os.sched_getaffinity(0))
            os.sched_setaffinity(0, every)
        assert all(len(cpu) == 1 for cpu in held[1::2]) and set().union(*held[1::2]) == every
        with pytest.raises(SystemExit):
            siu_bot.own_cpu(0.2)
    finally:
        os.sched_setaffinity(0, every)


@pytest.mark.parametrize("option, starts", [("X-Crab-RackModel=bayesian:3", True), ("X-Crab-RackModel=bayes", False)])
def test_a_refused_option_is_told_to_the_referee(tmp_path, option, starts):
    engine = tmp_path / "strict.py"
    engine.write_text(ENGINE.replace('    elif t[0] == "isready":', '    elif t[0] == "setoption" and t[-1] == "bayes":\n'
                                     '        print("info string error bad-option bayes")\n    elif t[0] == "isready":', 1))
    out = subprocess.run([sys.executable, siu_bot.__file__, "--set", option, "--", sys.executable, "-u", str(engine)], input="isready\nquit\n",
                         capture_output=True, text=True, timeout=60)
    assert out.stdout.startswith("readyok" if starts else "error: siu_bot: info string error bad-option bayes")
    assert (out.returncode == 0) == starts
