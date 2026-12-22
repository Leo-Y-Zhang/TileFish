"""The SIU front end against a scripted engine; run with python3 -m pytest tools/test_siu_bot.py."""

import json
import subprocess
import sys

import pytest

from tools import siu_bot

BOARD = "15/15/15/15/15/15/15/6CATs5/7X7/7E7/15/15/15/15/15"

# Speaks just enough SIU.  What it does with a turn depends on the mover's rack.
ENGINE = r"""
import sys
rack = lm = ""
for line in sys.stdin:
    t = line.split()
    if t[0] == "siu":
        print("id name Stub 1\ncapability gen sim auto stop\nsiuok")
    elif t[0] == "isready":
        print("readyok")
    elif t[0] == "position":
        rack, lm = t[3].split("/")[0], line.partition(" -lm ")[2].strip()
        if rack == "BADLAST" and lm:
            print("info string error bad-position lm")
    elif t[:2] == ["go", "gen"]:
        print("info gen move 8D.ZA score 11 eq 11 leave -\nbestmove 8D.ZA")
    elif t[0] == "go" and rack == "REFUSED":
        print("info string error bad-go")
    elif t[0] == "go" and rack != "SLOWEST":
        print("info string mode sim\ninfo sim move 8D.QI score 1\ninfo x-turn lm=%s ms=%s\nbestmove %s" % (
            lm.replace(" ", "_"), t[-1], {"SWAPALL": "ex.AL?.SWAPALL", "NOTHING": "pass"}.get(rack, "8G.(CATs)UP.UPQQQQQ")))
    elif t[0] == "stop":
        print("bestmove K1.L(E)T")
    sys.stdout.flush()
"""


def play(tmp_path, rack, history="", ms=300):
    stub = tmp_path / "stub.py"
    stub.write_text(ENGINE)
    sent = "isready\n" + ("history %s\n" % history if history else "")
    sent += "position cgp %s %s/ 0/14 0\ngo movetime %d\nquit\n" % (BOARD, rack, ms)
    out = subprocess.run([sys.executable, siu_bot.__file__, "--lexicon", "CSW24", "--", sys.executable, str(stub)],
                         input=sent, capture_output=True, text=True, timeout=60).stdout.splitlines()
    assert out[0] == "readyok" and len(out) == 3
    return out[2], json.loads(out[1][5:])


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
    best, info = play(tmp_path, rack)
    assert best == "bestmove " + move
    assert "fallback" not in info and info["mode"] == "sim"
    lm, ms = info["x-turn"].split()
    assert lm == "lm=" and 200 < int(ms[3:]) < 300  # what is left of the 300 ms, never more


def test_the_last_move_is_passed_on(tmp_path):
    _, info = play(tmp_path, "AEINRST", "#player1 p1 p1 | >p2: EX H8 .XE +14 14 | #rack1 AEINRST")
    assert info["x-turn"].split()[0] == "lm=H8.(A)XE_14"


def test_a_position_refused_for_its_last_move_is_sent_again_without_it(tmp_path):
    best, info = play(tmp_path, "BADLAST", "#player1 p1 p1 | >p2: EX H8 .XE +14 14 | #rack1 BADLAST")
    assert best == "bestmove 8G (CATs)UP" and info["refused"] == 1 and "fallback" not in info


def test_a_refused_search_falls_back_to_the_engines_static_move(tmp_path):
    best, info = play(tmp_path, "REFUSED")
    assert best == "bestmove 8D ZA" and info["fallback"] == "static" and info["errors"] == ["bad-go"]


def test_an_engine_past_its_time_is_stopped(tmp_path):
    best, info = play(tmp_path, "SLOWEST")
    assert best == "bestmove K1 L(E)T" and info["late"] is True
