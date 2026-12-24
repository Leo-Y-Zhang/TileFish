#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Macondo 1.0 and later behind the line protocol of tools/referee.py.

Since version 1.0 Macondo (github.com/domino14/macondo) searches with an engine of its own,
macondo-zig, which speaks SIU, a line protocol much like UCI for chess (zigcore/SIU.md there).
This program starts that engine and translates; it contains no Macondo code.
tools/build_macondo_zig_bot.sh builds the engine and lays out its data.

    macondo_zig_bot.py ENGINE DATA LEXICON THREADS [MODE [NUMBER [NUMBER]]] [KEY=VALUE ...]

MODE, the b_spec of .github/workflows/experiment.yml:
    simming [PLIES [CANDIDATES]]    the turn of BestBot (Macondo's `go auto`) without its reading of the
                                    opponent's rack.  5 plies and 100 candidates, BestBot's own, unless given
    infer [PLIES [CANDIDATES]]      the same with it: a fifth of the turn, as BestBot has it; needs the referee's
                                    --b-history, for the opponent's last play
    net [CANDIDATES [MODEL]]        the neural bot (FAST_ML_BOT): the best 50 moves by static value, one look of
                                    the value net at each, as many as fit in the time, the best of them played;
                                    also wants --b-history
    static                          the best move by static value (HastyBot)
KEY=VALUE pairs are handed on to the engine's `go sim` (SIU.md lists them), but for endgame=WORD+WORD: words for its
`go endgame`, such as alldepths and nocap.

The turns are BestBot's (elite.zig, plan): the endgame solver once the bag is empty, the pre-endgame solver with
one tile in it, before that the mode's own search.  Two things differ from `go auto`, which was made for minutes a
move, so that a short turn does not cost it games:
  - The solvers deepen step by step (`id`, as in Macondo's own app, shell and game analysis).  At the full depth
    alone, cut off after 0.1 s, `go auto` had no answer to 22 endgames in 100 and passed.  (Since version 1.0.9
    `go auto` does the same.)
  - With less than SOLVER_FROM seconds a move, the turn with one tile in the bag is simulated like those before it.
    On one thread the solver rarely finishes even one ply of it within 1 s, and never within 0.3 s; stopped, it answers
    with the best play so far.  Over 197 such turns, in points of winning chance over the best static move, that answer
    was worth 0.8 after 0.1 s, 2.0 after 0.3 s and 3.6 after 1 s, a simulation of 15 candidates 2.1, 2.5 and 2.8.

The time counts from "go": the engine is told to stop a little before the end of it.  Before each
"bestmove" comes one "info" line, a JSON object: the phase, what the search reached, and
"fallback": "static" where a search gave no move in time and the best static move was played.
"""
import json
import math
import os
import re
import select
import struct
import subprocess
import sys
import time

MARGIN = 0.004  # seconds before the end of the turn at which a search is stopped: a sample of a simulation takes up to 3.5 ms
SOLVER_FROM = 1  # seconds a move from which the pre-endgame solver is used
GRACE = 0.0015  # and how long its answer may then take before the last depth it finished is played
SIM = "stopcondition 99 cycle 1 summaries 0"  # BestBot's (goAuto), but for the summaries, which nobody reads here
EMPTY = "/".join(["15"] * 15)


class Siu:
    """The engine's process, a line at a time."""

    def __init__(self, engine):
        self.proc = subprocess.Popen([engine], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        self.text = b""

    def send(self, line):
        self.proc.stdin.write(line.encode() + b"\n")
        self.proc.stdin.flush()

    def read(self, until=None):
        """The next line, or None if it has not come by `until` (time.monotonic)."""
        while b"\n" not in self.text:
            wait = None if until is None else max(0.0, until - time.monotonic())
            if not select.select([self.proc.stdout], [], [], wait)[0]:
                return None
            more = os.read(self.proc.stdout.fileno(), 1 << 16)
            if not more:
                raise EOFError("the engine has exited")
            self.text += more
        line, self.text = self.text.split(b"\n", 1)
        return line.decode()

    def until(self, word):
        """Every line up to the one that starts with `word`, that one last."""
        lines = [self.read()]
        while not lines[-1].startswith(word):
            lines.append(self.read())
        return lines


def fields(line):
    """The words of a line as pairs: "info sim status movetime iters 12" -> {"status": "movetime", "iters": "12"}."""
    words = line.split()[2:]
    return dict(zip(words[::2], words[1::2]))


def squares(rows):
    """A CGP's board, a string of 225 squares, "." for an empty one."""
    out, run = "", ""
    for ch in rows.replace("/", " ") + " ":
        if ch.isdigit():
            run += ch
            continue
        out += "." * int(run or 0) + ch.strip()
        run = ""
    return out


def plan(unseen, on_rack, spread, plies, solver=True, version=(1, 0, 8)):
    """The search of a turn and its depth, by the tiles the mover cannot see (Macondo's elite.zig, plan)."""
    if unseen <= 7:
        # since 1.0.9 deep enough for lines with passes; it stops at the first depth whose value is exact
        return "endgame", min(25, max(2, 2 * (unseen + on_rack))) if version >= (1, 0, 9) else max(2, unseen + on_rack - 1)
    if unseen == 8 and solver:
        return "peg", 2 if abs(spread) >= 100 else 3 if abs(spread) >= 75 else 4 if abs(spread) >= 50 else 5
    return "sim", unseen if unseen <= 14 else max(2, plies)


def opponent(history, board):
    """From the referee's GCG: the opponent's last move as SIU writes it (None if the last turn was not theirs),
    and their turns since their last bingo, all of them if there was none, which the net wants to know."""
    lines = [line.split() for line in history.split(" | ")]
    me = [words[0][5:] for words in lines if words[0].startswith("#rack")]
    last, turns = None, 0
    for words in lines:
        if not words[0].startswith(">"):
            continue
        last = None
        if words[0] == ">p%s:" % (me or ["1"])[0]:
            continue
        what = words[2]
        turns += 1
        if what == "-":
            last = "pass"
        elif what.startswith("-"):
            last = "ex.%d" % len(what[1:])
        else:
            down = not what[0].isdigit()
            col, row = ord(what[0 if down else -1]) - 65, int(what[1:] if down else what[:-1]) - 1
            word = ""
            for k, ch in enumerate(words[3]):
                on = board[(row + k * down) * 15 + col + k * (not down)]
                word += "(%s)" % on if ch == "." else ch
            last = what + "." + word.replace(")(", "")
            if sum(ch != "." for ch in words[3]) == 7:
                turns = 0
    return last, turns


def for_referee(move):
    """8G.S(CAT)TER -> 8G S(CAT)TER, ex.ABC -> exch ABC."""
    return "exch " + move[3:] if move.startswith("ex.") else move.replace(".", " ", 1)


def pick(looks, spread):
    """The neural bot's choice (Macondo's mlbot.zig, rank) among looks (move, score, tiles, value, spread change):
    the best value, of equal ones the play with more tiles; once a game is decided (0.97 either way), of those
    within 0.01 of the best the one with the best final spread."""
    best = looks[0]
    for x in looks[1:]:
        if x[2] > best[2] if abs(x[3] - best[3]) < 1e-6 else x[3] > best[3]:
            best = x
    if abs(best[3]) >= 0.97:
        final = lambda x: spread + x[1] + 130 * math.atanh(max(-0.999999, min(0.999999, x[4])))  # noqa: E731
        best = max((x for x in looks if x[3] >= best[3] - 0.01), key=final)
    return best[0]


class Bot:
    def __init__(self, engine, data, lexicon, threads, mode):
        self.engine, self.data, self.lexicon, self.threads = engine, data, lexicon, threads
        self.extra = " ".join(w.replace("=", " ") for w in mode if "=" in w and not w.startswith("endgame="))
        self.endgame = "".join(" " + x for w in mode if w.startswith("endgame=") for x in w[8:].split("+"))
        mode = [w for w in mode if "=" not in w] or ["simming"]
        self.mode, numbers = mode[0], mode[1:]
        if self.mode not in ("simming", "infer", "net", "static") or len(numbers) > 2:
            raise SystemExit("macondo_zig_bot: unknown mode %s" % " ".join(mode))
        if self.mode == "net":
            self.candidates = int(numbers[0]) if numbers else 50
            self.model = numbers[1] if len(numbers) > 1 else "macondo-tf-csw" if lexicon.startswith("CSW") else "macondo-tf"
        else:
            self.plies = int(numbers[0]) if numbers else 5
            self.candidates = int(numbers[1]) if len(numbers) > 1 else 100
        # BestBot's budget of play-outs, in all and for the leader; with candidates of our own choice, the time alone.
        self.budget = "cap 1000 bestcap 10000" if len(numbers) < 2 else "bestcap 0"
        self.history, self.position, self.looks, self.hash = "", "", [], 0
        self.start()

    def start(self):
        """Starts the engine and has it load everything, so that no turn waits for it."""
        self.siu = Siu(self.engine)
        self.owed = False  # a search was left before its bestmove
        self.siu.send("siu")
        names = [ln for ln in self.siu.until("siuok") if ln.startswith("id name ")]
        self.version = tuple(int(n) for n in re.search(r"v(\d+)\.(\d+)\.(\d+)", names[0]).groups())
        for name, value in (("DataPath", self.data), ("Lexicon", self.lexicon), ("Threads", self.threads), ("RackTables", "auto")):
            self.siu.send("setoption name %s value %s" % (name, value))
        self.siu.send("position cgp %s AEINRST/ 0/0 0 -lex %s" % (EMPTY, self.lexicon))
        if self.mode == "net":
            lib = [f for f in sorted(os.listdir(self.data + "/onnxruntime")) if f.startswith("libonnxruntime.so")][-1]
            for name, value in (("OnnxRuntimeLib", self.data + "/onnxruntime/" + lib), ("OnnxThreads", self.threads), ("Model", self.model)):
                self.siu.send("setoption name %s value %s" % (name, value))
            for _ in range(4):
                self.look("pass", 0)
        self.siu.send("go sim candidates 10 depth 2 movetime 200 " + SIM)
        lines = self.siu.until("bestmove ")
        errors = [line for line in lines if "error" in line]
        if errors:
            raise SystemExit("macondo_zig_bot: " + errors[0])

    def look(self, move, turns):
        """One look of the net: its value of a move and the change in spread it expects."""
        start = time.monotonic()
        self.siu.send("mleval oppbingo %d %s" % (turns, move))
        line = self.siu.read()
        if not line.startswith("mleval "):
            raise SystemExit("macondo_zig_bot: " + line)
        self.siu.until("mlevalok")
        self.looks = (self.looks + [time.monotonic() - start])[-20:]
        words = line.split()
        return struct.unpack(">2f", bytes.fromhex(words[3] + words[5]))

    def search(self, go, end):
        """Runs `go`, to be over by `end`: (its move or None, its lines).  A search that is still busy a moment after
        it was told to stop is left to end by itself, and the last depth it finished gives the move."""
        self.siu.send("go %s movetime %d" % (go, max(1, int(1000 * (end - time.monotonic())))))
        lines, stopped, begun = [], False, False
        while True:
            line = self.siu.read(end + GRACE * stopped)
            if line is None and not stopped:
                self.siu.send("stop")
                stopped = True
            elif line is None:
                deepest = [ln.split() for ln in lines if ln.startswith(("info endgame depth ", "info peg depth "))]
                if deepest:
                    self.owed = True
                    return deepest[-1][deepest[-1].index("move" if go.startswith("endgame") else "best") + 1], lines
                lines += self.siu.until("bestmove ")
                return lines[-1].split()[1], lines
            elif line.startswith("bestmove "):
                return line.split()[1], lines
            elif line.startswith("info string error") and not begun:  # refused: no bestmove will come
                self.siu.send("isready")
                return None, lines + [line] + self.siu.until("readyok")
            else:
                begun = begun or line.startswith("info string provenance")
                lines.append(line)

    def best(self, ms, start):
        if self.owed:
            self.siu.until("bestmove ")
            self.owed = False
        end = start + ms / 1000.0 - MARGIN
        rows, racks, scores = self.position.split()[:3]
        board = squares(rows)
        on_rack = len(racks.split("/")[0])
        unseen = 100 - (225 - board.count(".")) - on_rack
        spread = int(scores.split("/")[0]) - int(scores.split("/")[1])
        last, turns = opponent(self.history, board) if self.history else (None, 0)
        size = 16 if ms < 1000 else 64 if ms < 5000 else 256  # MB; the engine wipes the table before each endgame
        if size != self.hash:
            self.siu.send("setoption name EndgameHash value %d" % size)
            self.hash = size
        self.siu.send("position cgp %s -lex %s%s" % (self.position, self.lexicon, " -lm " + last if last else ""))
        phase, depth = plan(unseen, on_rack, spread, self.plies if self.mode in ("simming", "infer") else 2, ms >= 1000 * SOLVER_FROM,
                            self.version)
        info = {"phase": phase}
        move = None
        if phase == "endgame":
            move, lines = self.search("endgame depth %d winout id%s" % (depth, self.endgame), end)
            done = [fields(ln) for ln in lines if ln.startswith("info endgame depth ")]
            info.update(plies=depth, reached=int(done[-1]["depth"]) if done else 0)
            if not done:  # not even one ply: its "pass" is no answer
                move = None
        elif phase == "peg":
            move, lines = self.search("peg depth %d cutoff id" % depth, end)
            status = [fields(ln) for ln in lines if ln.startswith("info peg status ")]
            steps = [int(ln.split()[3]) for ln in lines if ln.startswith("info peg depth ")]
            full = bool(status) and status[-1]["status"] == "done"
            info.update(plies=depth, reached=depth if full else max(steps, default=0))
            if not any(ln.startswith(("info peg move ", "info peg depth ")) for ln in lines):
                move = None
        elif self.mode == "net":
            move = self.neural(end, spread, turns, info)
        elif self.mode != "static":
            read = " inferbudget 1000 infertime %d" % min(20000, ms / 5 + 1) if self.mode == "infer" else ""
            move, lines = self.search("sim candidates %d depth %d top 1 %s %s%s %s" % (
                self.candidates, depth, SIM, self.budget, read, self.extra), end)
            status = [fields(ln) for ln in lines if ln.startswith("info sim status ")]
            info.update(plies=depth, playouts=int(status[-1]["rollouts"]) if status else 0)
            if status and status[-1]["status"] not in ("movetime", "stop"):
                info["status"] = status[-1]["status"]
            reads = [ln for ln in lines if ln.startswith("info infer ")]
            if self.mode == "infer":
                info["read"] = reads[-1][11:] if reads else "none"
        if self.mode == "static" and phase == "sim":
            move = self.static()
        elif move is None:
            move = self.static()
            info["fallback"] = "static"
        info["ms"] = round(1000 * (time.monotonic() - start), 1)
        return move, info

    def static(self):
        self.siu.send("go gen")
        return self.siu.until("bestmove ")[-1].split()[1]

    def neural(self, end, spread, turns, info):
        """As many looks as fit, the best static moves first; None if not one does."""
        self.siu.send("go gen top %d" % self.candidates)
        moves = [ln.split() for ln in self.siu.until("bestmove ") if ln.startswith("info gen move ")]
        looks = []
        for words in moves:
            slow = sorted(self.looks)[int(0.9 * len(self.looks))]
            if len(moves) > 1 and time.monotonic() + slow > end:
                break
            name, played = words[3], words[3].partition(".")[2]
            inside, placed = False, 0
            for ch in played if not name.startswith("ex.") else "":
                inside = ch == "(" or inside and ch != ")"
                placed += ch.isalpha() and not inside
            looks.append((name, int(words[5]), placed, *self.look(name, turns)))
        info.update(looks=len(looks), of=len(moves), look_ms=round(1000 * sorted(self.looks)[len(self.looks) // 2], 1))
        return pick(looks, spread) if looks else None

    def answer(self, ms):
        """The referee's two lines.  An engine that has died is started again and plays its best static move."""
        start = time.monotonic()
        try:
            move, info = self.best(ms, start)
        except (EOFError, OSError) as ex:
            self.siu.proc.kill()
            self.start()
            self.hash = 0
            self.siu.send("position cgp %s -lex %s" % (self.position, self.lexicon))
            move, info = self.static(), {"fallback": "static", "crash": str(ex)}
        self.history = ""
        return "info %s\nbestmove %s" % (json.dumps(info), for_referee(move))


def main():
    if len(sys.argv) < 5:
        raise SystemExit(__doc__)
    bot = Bot(sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4]), sys.argv[5:])
    for line in iter(sys.stdin.readline, ""):
        word, _, rest = line.strip().partition(" ")
        if word == "quit":
            break
        if word == "isready":
            print("readyok", flush=True)
        elif word == "history":
            bot.history = rest
        elif word == "position":
            bot.position = rest.partition("cgp ")[2]
        elif word == "go":
            print(bot.answer(float((rest.split() + ["", "1000"])[1])), flush=True)
    bot.siu.send("quit")


if __name__ == "__main__":
    main()
