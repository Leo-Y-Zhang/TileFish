"""Hostile input must give an error or a legal answer: never a crash, a hang or an illegal move.

    TILEFISH=./tilefish python3 -m pytest -q tools/test_robust.py

Each test holds an input that once broke the engine; most were found by tools/fuzz/run.sh, whose
own regression files are tools/fuzz/regress/.  Run it on a build with the sanitizers as well: some
of these only showed there.
"""
import os
import re
import struct
import subprocess
import sys

import pytest

HERE = os.path.dirname(os.path.abspath(__file__))
ENGINE = os.environ.get("TILEFISH", os.path.join(".", "tilefish"))
EMPTY = "/".join(["15"] * 15)
END, ACCEPT = 1 << 22, 1 << 23


@pytest.fixture(scope="session")
def small(tmp_path_factory):
    """A list of a few thousand words of ENABLE, which loads at once."""
    words = [w.strip().upper() for w in open(os.path.join(HERE, "..", "ENABLE.txt")) if w.strip()]
    some = [w for w in words if len(w) <= 3] + [w for w in words if 3 < len(w) <= 15][::60]
    path = tmp_path_factory.mktemp("lex") / "small.txt"
    path.write_text("\n".join(some) + "\n")
    return path


def ask(lexicon, *lines, seconds=60, args=("--threads", "1")):
    """What the engine prints for these commands; it must read them all and end by itself."""
    r = subprocess.run([ENGINE, "--quiet", "--lexicon", str(lexicon), *args], input="\n".join(lines) + "\nisready\nquit\n",
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE, encoding="utf-8", errors="replace", timeout=seconds)
    assert r.returncode == 0 and "readyok" in r.stdout, "exit code %s\n%s\n%s" % (r.returncode, r.stdout[-500:], r.stderr[-1500:])
    return r.stdout


def write(path, data):
    path.write_bytes(data if isinstance(data, bytes) else data.encode())
    return str(path).replace("\\", "/")


# --- positions -------------------------------------------------------------------------------

def test_word_list_with_a_byte_order_mark_keeps_its_first_word(small, tmp_path):
    marked = tmp_path / "marked.txt"
    marked.write_bytes(b"\xef\xbb\xbf" + small.read_bytes())
    words = lambda path: re.search(r"\((\d+) words\)", ask(path, "lexicon"))[1]
    assert words(marked) == words(small)


def test_cgp_run_of_empty_squares_that_does_not_fit_a_number(small):
    # 4294967200 became -96, and the tile after it was written in front of the board.
    out = ask(small, "cgp 4294967200A110/" + "/".join(["15"] * 14) + " AEINRST/ 0/0 0")
    assert "error: row too long" in out


def test_cgp_scores_and_turns_that_do_not_fit_a_number(small):
    out = ask(small, "cgp %s AEINRST/ 99999999999/-99999999999 99999999999" % EMPTY, "showcgp", "go movetime 50")
    assert "9999/-9999" in out and "bestmove " in out


# --- game records ---------------------------------------------------------------------------

def test_gcg_exchange_of_999_tiles(small, tmp_path):
    f = write(tmp_path / "x.gcg", "#player1 a A\n#player2 b B\n>a: AEINRST -999 +0 0\n>b: AEINRST - +0 0\n>a: AEINRST - +0 0\n")
    out = ask(small, "gcg " + f, "review %s 0.1" % f, "ui import " + f, "ui record", "ui review 0 0.1", "ui gcg")
    assert "error" not in out.lower() or "{" in out


def test_gcg_with_more_tiles_than_the_set(small, tmp_path):
    lines = [">%s: ZZZZ %d%s ZZZZ +10 10" % ("ab"[k % 2], 8 + k, "H") for k in range(3)]
    f = write(tmp_path / "z.gcg", "\n".join(lines) + "\n")
    out = ask(small, "gcg " + f, "gen 5", "go movetime 50")
    assert "error: too many Z on the board" in out


def test_gcg_totals_that_do_not_fit_a_number(small, tmp_path):
    f = write(tmp_path / "t.gcg", ">a: AEINRST - +0 -99999999999\n>a: AEINRST (challenge) +5 99999999999\n>b: AEINRST - +0 2147483647\n")
    ask(small, "gcg " + f, "gcg %s -2147483648" % f, "ui import " + f, "ui review 0 0.1", "go movetime 50")


def test_gcg_of_a_hundred_thousand_passes(small, tmp_path):
    f = write(tmp_path / "p.gcg", ">a: AEINRST - +0 0\n>b: AEINRST - +0 0\n" * 50000)
    assert "too many moves" in ask(small, "ui import " + f)


def test_move_whose_row_does_not_fit_a_number(small):
    # 4294967304 was read as 8.
    out = ask(small, "cgp %s AEINRST/ 0/0 0" % EMPTY, "move 4294967304H AT", "move H4294967304 AT", "showcgp")
    assert out.count("error") >= 2 and EMPTY + " AEINRST/" in out


# --- compiled word lists --------------------------------------------------------------------

@pytest.fixture(scope="session")
def kwg(small, tmp_path_factory):
    path = str(tmp_path_factory.mktemp("kwg") / "small.kwg").replace("\\", "/")
    assert "saved" in ask(small, "savekwg " + path)
    data = open(path, "rb").read()
    return list(struct.unpack("<%dI" % (len(data) // 4), data))


def load(small, tmp_path, arcs):
    f = write(tmp_path / "bad.kwg", struct.pack("<%dI" % len(arcs), *arcs))
    out = ask(small, "lexicon " + f, "cgp %s AEINRS?/ 0/0 0" % EMPTY, "go movetime 50")
    print(out)
    return out


def test_kwg_itself_loads(small, kwg, tmp_path):
    out = load(small, tmp_path, kwg)
    assert "lexicon bad: " in out and "bestmove 8" in out


def test_kwg_whose_last_list_has_no_end(small, kwg, tmp_path):
    assert "error: " in load(small, tmp_path, kwg[:-1] + [kwg[-1] & ~END])


def test_kwg_that_runs_in_a_circle(small, kwg, tmp_path):
    root = kwg[0] & (END - 1)
    arcs = kwg[:]
    arcs[root] = arcs[root] & ~(END - 1) | root
    assert "error: " in load(small, tmp_path, arcs)


def test_kwg_of_too_many_words(small, tmp_path):
    # 14 lists of 26 letters, each leading to the next: 26^14 words in 1.5 kB.
    arcs = [2, 2]
    for k in range(14):
        nxt = len(arcs) + 26 if k < 13 else 0
        arcs += [(L << 24) | ACCEPT | (END if L == 26 else 0) | nxt for L in range(1, 27)]
    assert "error: " in load(small, tmp_path, arcs)


def test_kwg_with_a_changed_letter_gives_no_plays_that_are_not_words(small, kwg, tmp_path):
    # One arc of the GADDAG's first list goes elsewhere: the plays then were not words.
    first = kwg[1] & (END - 1)
    arcs = kwg[:]
    arcs[first], arcs[first + 1] = (arcs[first] & ~(END - 1) | arcs[first + 1] & (END - 1),
                                    arcs[first + 1] & ~(END - 1) | arcs[first] & (END - 1))
    assert "do not hold the same words" in load(small, tmp_path, arcs)


# --- leave values and win models ------------------------------------------------------------

def test_klv_whose_graph_has_too_many_paths(small, tmp_path):
    # Seven lists of 200 arcs, each leading to the next, and no leave: 200^7 paths to look at.
    arcs = [1]
    for k in range(7):
        nxt = len(arcs) + 200 if k < 6 else 0
        arcs += [(1 << 24) | (END if j == 199 else 0) | nxt for j in range(200)]
    f = write(tmp_path / "x.klv2", struct.pack("<I%dII" % len(arcs), len(arcs), *arcs, 0))
    assert "error: not a KLV file" in ask(small, "leaves " + f)


def test_leave_values_and_win_models_that_are_not_sensible_numbers(small, tmp_path):
    a = write(tmp_path / "x.leaves", "S 1e300\nE nan\nAE 5\n")
    b = write(tmp_path / "x.win", "0 0 1\n50 1e38 -1e38\n60 nan nan\n")
    out = ask(small, "leaves " + a, "win " + b, "cgp %s AEINRS?/ 0/0 0" % EMPTY, "gen 3", "go movetime 50")
    assert "1 entries" in out and "bestmove " in out and "inf" not in out.split("gen")[-1].replace("info", "").replace('"inf"', "")


def test_net_whose_weights_are_far_too_large(small, tmp_path):
    # Each is a finite number, as the file must hold, but what the net makes of a position was not.
    head = b"tilefish-nn v1 tokens=lines view=after layers=1 width=16 heads=1 ff=1 lexicon=small sha256=0\n"
    f = write(tmp_path / "x.net", head)
    n = int(re.search(r"not the (\d+) of its shape", ask(small, "nn load " + f)).group(1)) // 4
    write(tmp_path / "x.net", head + struct.pack("<%df" % n, *[1] * 9, *[(i * 7919 % 2001 / 1000 - 1) * 3e38 for i in range(9, n)]))
    out = ask(small, "nn load " + f, "cgp %s AEINRS?/ 0/0 0" % EMPTY, "nn moves 3", "player champion:nnprior=1", "go movetime 50")
    assert "neural net: " in out and "bestmove 8" in out and '"p_win":0' in out and "null" not in out.split("info ")[0]


# --- options and numbers --------------------------------------------------------------------

def test_threads_beyond_any_machine(small):
    # A thread was made for each: the program ended when the system refused.
    out = ask(small, "threads 1000000", "cgp %s AEINRST/ 0/0 0" % EMPTY, "go movetime 50")
    assert "bestmove 8" in out
    out = ask(small, "cgp %s AEINRST/ 0/0 0" % EMPTY, "go movetime 50", args=("--threads", "99999999999"))
    assert "bestmove 8" in out


@pytest.mark.parametrize("option", ["plies=2000000000", "plies=-5", "iters=1e300", "iters=-1", "cands=-5", "cands=1e18", "latecands=-3",
                                    "playout=1e99", "threads=1e9", "z=nan", "tau=nan", "tau=-1", "time=nan,iters=20", "egtime=nan", "pegtime=-1"])
def test_player_options_out_of_range(small, option):
    out = ask(small, "player sim:" + option, "cgp %s AEINRST/ 0/0 0" % EMPTY, "go movetime 50")
    assert "bestmove 8" in out


def test_no_look_ahead_is_still_a_choice(small):
    # plies=0 (the simulation judges the position right after each move) had become plies=1.
    out = ask(small, "player sim:plies=0,iters=20", "cgp %s AEINRST/ 0/0 0" % EMPTY, "go movetime 50")
    assert '"plies":0,' in out


def test_numbers_of_other_commands(small):
    out = ask(small, "new 1", "gen 1e300", "gen nan", "gen -1", "go nan movetime 50", "ui review 99999999999", "ui moves 99999999999",
              "ui at -99999999999", "ui rewind 99999999999")
    assert "bestmove " in out


def test_fuzz_regressions_read_as_game_records(small):
    """tools/fuzz/regress/gcg/*: two bytes for the fuzzer, then a record."""
    d = os.path.join(HERE, "fuzz", "regress", "gcg")
    for name in sorted(os.listdir(d)) if os.path.isdir(d) else []:
        with open(os.path.join(d, name), "rb") as f:
            data = f.read()
        path = os.path.join(d, name + ".tmp")
        try:
            with open(path, "wb") as f:
                f.write(data[2:])
            p = path.replace("\\", "/")
            n = str(data[0] % 64)
            ask(small, "gcg " + p, "gcg %s %s" % (p, n), "gen 3", "go movetime 50", "review %s 0.1" % p, "ui import " + p, "ui record",
                "ui gcg", "ui review %s 0.1" % n, "ui at " + n, "ui rewind " + n)
        finally:
            os.remove(path)


def test_fuzz_regressions_of_the_protocol(small):
    """tools/fuzz/regress/proto/* and cgp/*, sent as they are."""
    for kind in ("proto", "cgp"):
        d = os.path.join(HERE, "fuzz", "regress", kind)
        for name in sorted(os.listdir(d)) if os.path.isdir(d) else []:
            with open(os.path.join(d, name), encoding="utf-8", errors="replace") as f:
                text = f.read()
            ask(small, *(text.splitlines() if kind == "proto" else ["cgp " + " ".join(text.split()), "gen 5", "go movetime 50"]))


@pytest.mark.parametrize("kind, ext, command", [("kwg", ".kwg", "lexicon"), ("words", ".txt", "lexicon"), ("klv", ".klv2", "leaves"),
                                                ("leaves", ".leaves", "leaves"), ("win", ".win", "win")])
def test_fuzz_regressions_of_files(small, tmp_path, kind, ext, command):
    """tools/fuzz/regress/<kind>/*: a file of each kind, loaded and played with."""
    d = os.path.join(HERE, "fuzz", "regress", kind)
    for name in sorted(os.listdir(d)) if os.path.isdir(d) else []:
        with open(os.path.join(d, name), "rb") as f:
            path = write(tmp_path / (name + ext), f.read())
        ask(small, command + " " + path, "cgp %s AEINRS?/ 0/0 0" % EMPTY, "gen 3", "go movetime 50")


if __name__ == "__main__":
    sys.exit(pytest.main([__file__, "-q"]))
