# SPDX-License-Identifier: GPL-3.0-or-later
"""Tilefish as an SIU engine (docs/SIU.md), driven line by line as a front end drives it.

    TILEFISH=./tilefish python3 -m pytest -q tools/test_siu.py
"""
import os
import queue
import random
import re
import subprocess
import threading
import time

import pytest

ENGINE = os.path.abspath(os.environ.get("TILEFISH", "./tilefish"))
EMPTY = "/".join(["15"] * 15)
OPENING = EMPTY + " AEINRST/ 0/0 0"
# From the CGP specification: a play through CAT, and an endgame.
SCATTER = "15/15/15/15/15/15/15/6SCATTER2/15/15/15/15/15/15/15"
ENDGAME = ("5BERGS5/4PA3U5/2QAID3R5/3BEE3F2S2/1P1ET2VIATIC2/MA1TAW3c2H2/ES3IS2E2A2/AT1FOLIA4V2/LI1L1EX1E6/"
           "1N1O1D2N2Y3/1GNU2C1JETE3/2ER2OHO2N3/2O3GOY6/1INDOW1U7/4DORR7 IKLMTZ/AEINRU? 0/0 0")
# From MAGPIE's README: one tile in the bag.
PEG = ("15/3Q7U3/3U2TAURINE2/1CHANSONS2W3/2AI6JO3/DIRL1PO3IN3/E1D2EF3V4/F1I2p1TRAIK3/O1L2T4E4/ABy1PIT2BRIG2/"
       "ME1MOZELLE5/1GRADE1O1NOH3/WE3R1V7/AT5E7/G6D7 ENOSTXY/ACEISUY 356/378 0")
PLAY = re.compile(r"(\d+[A-O]|[A-O]\d+)\.([A-Za-z]|\([A-Za-z]+\))+|ex\.[A-Z?]+|pass")


class Session:
    def __init__(self, *arguments):
        self.p = subprocess.Popen([ENGINE, *arguments], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        self.lines = queue.Queue()
        threading.Thread(target=self.reader, daemon=True).start()

    def reader(self):
        for raw in self.p.stdout:
            self.lines.put(raw.decode(errors="replace").rstrip("\r\n"))
        self.lines.put(None)

    def send(self, *lines):
        self.p.stdin.write("".join(x + "\n" for x in lines).encode())
        self.p.stdin.flush()

    def until(self, start, seconds=30):
        got, end = [], time.monotonic() + seconds
        while not got or not got[-1].startswith(start):
            line = self.lines.get(timeout=max(0.001, end - time.monotonic()))
            assert line is not None, got
            got.append(line)
        return got

    def ask(self, *lines):
        """What the engine says to commands it answers at once."""
        self.send(*lines, "isready")
        return self.until("readyok")[:-1]

    def go(self, what, seconds=30):
        self.send("go " + what)
        return self.until("bestmove ", seconds)


@pytest.fixture
def e():
    s = Session()  # without arguments, as Macondo starts it
    s.send("siu")
    s.hello = s.until("siuok")
    assert s.ask("setoption name Threads value 2") == []
    yield s
    s.send("quit")
    assert s.p.wait(10) == 0


def test_handshake(e):
    assert e.hello[0].startswith("id name Tilefish ")
    assert e.hello[1].startswith("id author ") and e.hello[2] == "id protocol siu 0.3"
    assert e.hello[3].split()[0] == "capability" and {"gen", "sim", "auto", "stop", "stream"} <= set(e.hello[3].split())
    assert all(re.fullmatch(r"option name \w+ type (string|spin|combo) default.*", x) for x in e.hello[4:-1])


def test_command_line_mode_prints_nothing_before_siu():
    s = Session("siu")
    s.send("isready")
    assert s.until("readyok") == ["readyok"]
    s.p.stdin.close()  # a front end that goes away ends the engine
    assert s.p.wait(10) == 0


def test_other_piped_commands_still_work():
    r = subprocess.run([ENGINE], input="help\nquit\n", capture_output=True, text=True, timeout=60)
    assert "Tilefish 2.2" in r.stdout and "Tilefish commands" in r.stdout


def test_a_person_at_a_pipe_is_greeted_at_once():
    # In Git Bash a person's terminal looks like a pipe: something has to appear before the first command.
    p = subprocess.Popen([ENGINE], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    said = queue.Queue()
    threading.Thread(target=lambda: said.put(p.stderr.readline()), daemon=True).start()
    try:
        assert said.get(timeout=20).startswith(b"Tilefish ")
    finally:
        p.stdin.close()
        p.wait(20)


def test_options(e):
    assert e.ask("setoption name endgamehash value 100", "setoption name Strength value static") == ["info string EndgameHash is 96 MB"]
    assert e.ask("setoption name FullRacks value true") == ["info string ignored option fullracks"]
    for bad in ("Threads value 0", "Threads value x", "Threads", "Strength value strong", "Nonsense value 1", ""):
        assert e.ask("setoption name " + bad)[0].startswith("info string error bad-option"), bad


def test_isready_waits_for_the_word_list(e):
    """The first search is not late for it, and a list that is not there is told at once."""
    assert e.ask("setoption name Lexicon value NOSUCH") == ["info string error data-not-found lexicon NOSUCH"]
    assert e.ask() == []
    times = [time.monotonic()]
    assert e.ask("setoption name Lexicon value enable") == []  # values may be written in either case
    times.append(time.monotonic())
    assert e.ask("position cgp " + OPENING) == []
    times.append(time.monotonic())
    assert times[2] - times[1] < (times[1] - times[0]) / 3, times
    best = e.go("gen")[-1]
    assert e.ask("setoption name Lexicon value NOSUCH") == []  # a position is set, and keeps its list
    assert e.go("gen")[-1] == best


def test_wrong_commands(e):
    assert e.ask("stop") == []
    assert e.ask("joho 1") == ["info string error unknown-command joho"]
    assert e.ask("go gen") == ["info string error no-position"]
    assert e.ask("result heatmap 8D.X 1") == ["info string error unsupported-result heatmap", "resultok"]
    for bad in ("", "cgp", "cgp 15/15 A/ 0/0 0", "cgp " + EMPTY + " AEINRST/ 0/0", "cgp " + EMPTY + " AEINRST 0/0 0",
                "cgp " + EMPTY + " AEINRST/ x/0 0", "cgp " + EMPTY + " QQ/ 0/0 0", "cgp " + EMPTY + " ABCDEFGH/ 0/0 0",
                "cgp " + EMPTY.replace("15", "99999999999", 1) + " A/ 0/0 0", "cgp " + OPENING + " -var wordsmog",
                "cgp " + EMPTY + " AE!/ 0/0 0", "cgp " + SCATTER + " AEINRST/ 0/20 0 -lm 8G.S(DOG)TER 10",
                "cgp " + SCATTER + " AEINRST/ 0/20 0 -lm 8N.CATTER 10"):
        assert e.ask("position cgp " + OPENING) == []
        said = e.ask("position " + bad)
        assert said and said[0].startswith("info string error bad-position"), bad
        assert e.ask("go gen") == ["info string error no-position"], bad  # nothing of the refused one is kept
    assert e.ask("position cgp " + OPENING + " -lex NOSUCH")[0].startswith("info string error data-not-found")
    for bad in ("8H.CAT.(", "8H.C@T", "exch.AB", "9Z.CAT", "8H", "8H.", ".", "ex.", "ex.8", "phony.", "8H.CAT(", "8H.(CAT)"):
        assert e.ask("position cgp " + EMPTY + " / 0/0 0 moves " + bad)[0].startswith("info string error bad-move"), bad
    # Through tiles are marked, and only they are.
    cat = "position cgp " + EMPTY + " / 0/0 0 moves 8H.CAT "
    assert e.ask(cat + "8G.S(CAT)TER") == []
    for bad in ("8G.SCATTER", "8G.S...TER", "8G.(S)CATTER", "8G.S(DOG)TER"):
        assert e.ask(cat + bad)[0].startswith("info string error bad-move"), bad
    assert e.ask("position cgp " + OPENING) == []
    for bad in ("gen bogus 3", "sim movetime", "gen top 0", "gen movetime -5", "sim only 8D.ZZZ", "endgame", "nonsense"):
        assert e.ask("go " + bad)[0].startswith("info string error bad-"), bad
    assert e.ask("go peg") == ["info string error unsupported-mode peg"]
    assert e.ask("go infer")[0].startswith("info string error cannot-infer")


def test_damaged_lines(e):
    """Words and characters lost, doubled or changed: every line is answered, a refused `go` by an error and no move."""
    rng = random.Random(15)
    good = ["position cgp " + OPENING + " -lex ENABLE", "position cgp " + SCATTER + " AEINRS?/AB 0/20 0 -lm 8G.S(CAT)TER 10 -tmr 60000/500",
            "position cgp " + ENDGAME, "position cgp " + PEG + " -oru", "position cgp " + EMPTY + " / 10/0 0 moves 8H.CAT ex.QVV 8G.S(CAT)TER rack.AEINRST",
            "go gen top 5 also pass ex.AE", "go sim depth 2 candidates 5 seed 7 movetime 50 also ex.A", "go sim only pass useinference",
            "go infer top 3 movetime 50", "go endgame movetime 50", "go auto movetime 50", "go", "setoption name Threads value 2",
            "setoption name Strength value champion", "result heatmap 8D.X 1", "siunewgame"]
    started = refused = 0
    for _ in range(600):
        if rng.random() < 0.5:
            assert e.ask(rng.choice(good[:5])) == []
        line = rng.choice(good)
        for _ in range(rng.choice((0, 1, 1, 2, 3))):
            if rng.random() < 0.4:
                words = line.split(" ")
                at = rng.randrange(len(words))
                words[at:at + 1] = rng.choice(([], [words[at]] * 2, [rng.choice(rng.choice(good).split(" "))]))
                line = " ".join(words)
            else:
                at = rng.randrange(len(line) + 1)
                line = line[:at] + rng.choice(("", rng.choice("0123456789/.()-?;ABQZaq _!\t\0\u00e9") * rng.choice((1, 1, 9)))) + line[at + 1:]
        said = e.ask(line)
        errors = [x for x in said if x.startswith("info string error ")]
        assert len(errors) <= 1, (line, said)
        if line.split()[:1] == ["go"] and not errors:
            started += 1
            if not any(x.startswith("bestmove ") for x in said):
                e.send("stop")
                said += e.until("bestmove ")
        moves = [x for x in said if x.startswith("bestmove ")]
        assert len(moves) == (line.split()[:1] == ["go"] and not errors), (line, said)
        assert not moves or moves == ["bestmove none"] or PLAY.fullmatch(moves[0].split()[1]), (line, said)
        refused += len(errors)
    assert started > 30 and refused > 100, (started, refused)


def test_gen_is_an_ordered_list(e):
    e.ask("position cgp " + OPENING)
    got = [x.split() for x in e.go("gen top 5 also ex.AE pass") if x.startswith("info gen")]
    assert len(got) == 7 and [x[3] for x in got[5:]] == ["ex.AE", "pass"]
    assert all(x[2::2] == ["move", "score", "eq", "leave"] for x in got)
    assert [float(x[7]) for x in got[:5]] == sorted((float(x[7]) for x in got[:5]), reverse=True)
    assert got[0][9] == "-" and got[5][9] == "INRST" and got[6][9] == "AEINRST"
    assert e.go("gen only 8H.TIN 8D.RETAINS")[-1] == "bestmove 8D.RETAINS"


def test_blank_exchange_and_pass(e):
    e.ask("position cgp " + EMPTY + " ?QVUUWC/ 0/0 0")
    moves = [x.split()[3] for x in e.go("gen top 1000") if x.startswith("info gen")]
    assert "pass" in moves and any(re.search("[a-z]", m.split(".")[1]) for m in moves if m[0] == "8")
    assert any(m.startswith("ex.") and "?" in m for m in moves)
    assert all(PLAY.fullmatch(m) for m in moves)


@pytest.mark.parametrize("ms", [30, 300, 1500])
def test_fixed_time(e, ms):
    e.ask("position cgp " + OPENING)
    start = time.monotonic()
    said = e.go("auto movetime %d" % ms)
    assert time.monotonic() - start < ms / 1000 + 0.25
    kinds = [" ".join(x.split()[:3]) for x in said]
    assert kinds[:2] == ["info string provenance", "info string mode"] and "info sim status" in kinds
    with open(os.path.join(os.path.dirname(__file__), "..", "tilefish.cpp"), encoding="utf-8") as f:
        assert " engine=Tilefish/%s " % re.search(r'^#define TILEFISH_VERSION "([0-9.]+)"', f.read(), re.M)[1] in said[0]
    assert PLAY.fullmatch(said[-1].split()[1]) and said[-1].startswith("bestmove 8")
    assert ("info progress time" in kinds) == (ms > 1000)


def test_clocks(e):
    for timers, least, most in (("-tmr 12000/5000 -ti 0", 0.5, 2), ("-tmr 1000/-2500 -ti 1000", 0.4, 1), ("-tmr -500/1000", 0, 0.3)):
        e.ask("position cgp " + OPENING + " " + timers)
        start = time.monotonic()
        e.go("auto")
        assert least <= time.monotonic() - start <= most, timers


@pytest.mark.parametrize("what", ["auto movetime 60000", "sim", "sim useinference", "sim also ex.A pass"])
def test_stop_busy_and_isready_during_a_search(e, what):
    e.ask("position cgp " + SCATTER + " AEINRS?/ 0/20 0 -lm 8G.S(CAT)TER 10")
    e.send("go " + what)
    time.sleep(3)
    start = time.monotonic()
    said = e.ask("position cgp " + OPENING, "setoption name Threads value 1", "go gen")
    assert time.monotonic() - start < 0.2
    assert said.count("info string error busy") == 3 and not any(x.startswith("bestmove") for x in said)
    assert any(x.startswith("info sim move") for x in said) and any(x.startswith("info progress") for x in said)
    e.send("stop", "stop")
    start = time.monotonic()
    said = e.until("bestmove")
    assert time.monotonic() - start < 0.5
    assert any(x.startswith("info sim status stop ") for x in said)
    assert e.ask("stop") == []  # one bestmove, and nothing after it


def test_stop_right_after_go(e):
    e.ask("position cgp " + OPENING)
    for _ in range(20):
        start = time.monotonic()
        e.send("go sim", "stop")
        e.until("bestmove ")
        assert time.monotonic() - start < 1
    e.ask("position cgp " + ENDGAME)
    e.send("go endgame", "stop")
    e.until("bestmove ")
    e.send("go sim")  # quit during a search: the fixture waits for the end


def test_seed_repeats_a_search(e):
    e.ask("position cgp " + OPENING)
    go = "sim seed 7 threads 1 iterations 500"
    one, two = ("\n".join(e.go(go)).split("info sim status ")[1].split("\n")[1:] for _ in range(2))  # the final sets
    assert one == two and len(one) > 5


def test_parameters_of_macondos_own(e):
    """What its shell's sim and endgame commands send."""
    e.ask("position cgp " + OPENING)
    said = e.go("sim seed 5 top 2 depth 2 stopcondition 99 leafbag 2 cap 300 bestcap 0 cycle 1 only 8D.RETAINS 8D.NASTIER")
    assert [x for x in said if "ignored" in x] == ["info string ignored " + k for k in ("stopcondition", "leafbag", "bestcap", "cycle")]
    assert len([x for x in said if x.startswith("info sim move")]) == 2 and any("status iterations iters 300 " in x for x in said)
    e.ask("position cgp " + ENDGAME)
    said = e.go("endgame depth 2 id")  # ends by its depth: solving this one takes much longer
    assert not any("ignored" in x for x in said)
    assert next(x for x in said if x.startswith("info endgame")).startswith("info endgame depth 2 ")


def resident(e):
    """The program's memory in MB."""
    with open("/proc/%d/status" % e.p.pid) as f:
        return next(int(x.split()[1]) for x in f if x.startswith("VmRSS")) / 1024


@pytest.mark.skipif(not os.path.exists("/proc/self/status"), reason="reads the program's memory as Linux shows it")
def test_the_endgame_table_has_the_size_asked_for_before_the_first_endgame(e):
    """It is made with the word list, so that no turn waits for it."""
    e.ask("position cgp " + OPENING)
    small = resident(e)
    assert e.ask("setoption name EndgameHash value 192") == []
    e.ask("position cgp " + OPENING)
    large = resident(e)
    assert 140 < large - small < 230  # from 24 MB to 192
    e.ask("position cgp " + ENDGAME)
    e.go("endgame movetime 30")
    assert resident(e) < large + 60


def test_endgame(e):
    e.ask("position cgp " + ENDGAME)
    for mode in ("endgame movetime 5000", "auto movetime 5000"):
        said = e.go(mode)
        line = next(x for x in said if x.startswith("info endgame")).split()
        assert line[2:15:2] == ["depth", "move", "spread", "exact", "nodes", "time", "line"]
        assert line[15] == said[-1].split()[1] == line[5] and all(PLAY.fullmatch(m) for m in line[15:])
    assert "info string mode endgame" in said


def test_one_tile_in_the_bag(e):
    e.ask("position cgp " + PEG)  # with the opponent's rack: a simulation deals it
    assert "info string mode sim" in e.go("auto movetime 500")
    e.ask("position cgp " + PEG + " -oru")
    said = e.go("auto movetime 3000")
    assert "info string mode peg" in said and said[-1].split()[1] == next(x for x in said if x.startswith("info peg")).split()[3]


def test_two_and_three_tiles_in_the_bag(e):
    for rows, sets in (("G14", 36), ("15", 120)):
        cgp = "position cgp " + PEG.replace("/G6D7 ENOSTXY/ACEISUY ", "/" + rows + " ENOSTXY/ ")
        e.ask(cgp)
        said = e.go("auto movetime 1000")
        moves = [x.split() for x in said if x.startswith("info peg move ")]
        assert "info string mode peg" in said and said[-1].split()[1] == moves[0][3] and len(moves) > 1
        assert all(PLAY.fullmatch(m[3]) and m[4::2] == ["points", "spread"] and 0 <= float(m[5]) <= sets for m in moves)
        assert not any(x.startswith("info sim") for x in said)
        for what in ("auto movetime 200", "sim movetime 1000"):  # no time for it, or not asked
            said = e.go(what)
            assert "info string mode peg" not in said and any(x.startswith("info sim status") for x in said)
        e.ask(cgp.replace("ENOSTXY/ ", "ENOSTXY/AC "))  # tiles that the opponent is known to hold: a simulation deals them
        assert "info string mode sim" in e.go("auto movetime 1000")


def test_the_history_is_read(e):
    e.ask("position cgp " + EMPTY + " / 0/0 0 moves 8H.ZA")
    said = e.go("infer top 5 movetime 2000")
    leaves = [x.split() for x in said if x.startswith("info infer leave ")]
    assert said[-1] == "bestmove none" and len(leaves) == 5 and all(len(x[3]) == 5 for x in leaves)
    # The same position in both forms of the history gives the same moves, and the older operations are read.
    rows = []
    for cgp in (SCATTER + " AEINRST/ 0/20 0 -lex ENABLE -lm 8G.S(CAT)TER 10", SCATTER + " AEINRST/ 0/20 0 lex ENABLE; ld english;",
                EMPTY + " / 10/0 0 moves 8H.CAT 8G.S(CAT)TER rack.AEINRST"):
        assert e.ask("position cgp " + cgp) == []
        rows.append([x for x in e.go("gen top 20") if x.startswith("info gen")])
    assert rows[0] == rows[1] == rows[2]
