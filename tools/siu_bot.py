#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""siu_bot: lets any engine that speaks SIU play under tools/referee.py.

SIU is Woogles' open protocol between a front end and a crossword-game engine
(github.com/woogles-io/open-protocols, siu/siu.md, draft 0.3): text lines on standard input
and output, like UCI for chess.  This program is the front end: it starts the engine from a
command line, and turns the referee's lines into SIU and the engine's answer back.

    siu_bot.py [options] -- COMMAND ARGUMENT...

    referee                              engine
    position cgp <CGP>                   position cgp <CGP> [-lm <last move>], isready
    go movetime N                        go auto movetime M
    bestmove 8G S(CAT)TER                bestmove 8G.S(CAT)TER
    bestmove exch ABC                    bestmove ex.ABC

Time.  The limit N runs from the first line of a turn to the answer.  M is what is left of it
when the engine has the position, less --margin for the way back.  An engine still searching at
N is told to stop, and its answer is marked "late".

Inference.  When the referee sends the game so far ("history", its --b-history), the opponent's
last move goes to the engine in the CGP's -lm field, where SIU engines look for it.  Without it
the engine is told nothing about earlier moves.

Fallback.  A search the engine refuses, or that ends without a move, is replaced by the
engine's own best static move (go gen), and by a pass only if it has none.  The "info" line
before the move says so ("fallback"), also when the engine itself answers with a static move,
as Crab does when it could not search, with what else the engine said about its search.
"""
import argparse
import json
import os
import queue
import subprocess
import sys
import tempfile
import threading
import time

EMPTY = "/".join(["15"] * 15)


def own_cpu(seconds=30):
    """Keeps this process, and so the engine, on one CPU that no other siu_bot has taken: an
    engine that starts helper threads then still gets one thread's worth of the machine."""
    import fcntl
    until = time.monotonic() + seconds
    while time.monotonic() < until:
        for cpu in sorted(os.sched_getaffinity(0)):
            lock = open(os.path.join(tempfile.gettempdir(), "siu_bot.cpu%d" % cpu), "w")
            try:
                fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except OSError:
                lock.close()
                continue
            os.sched_setaffinity(0, {cpu})
            return lock  # held for as long as this process lives
        time.sleep(0.05)  # an engine just closed may still hold one
    raise SystemExit("siu_bot: no CPU is free for --one-cpu")


def last_move(history, cgp):
    """The opponent's last move as the CGP's "-lm" operand, from the referee's GCG lines."""
    events = [line for line in history.split(" | ") if line.startswith(">")]
    if not events:
        return ""
    tok = events[-1].split(":", 1)[1].split()  # tiles, what was done, score, total
    if tok[1].startswith("-"):
        return " -lm " + ("ex.%d" % (len(tok[1]) - 1) if len(tok[1]) > 1 else "pass")
    coord, word, score = tok[1], tok[2], int(tok[3])
    board = []
    for row in cgp.split()[0].split("/"):
        cells, run = [], ""
        for ch in row + " ":
            if ch.isdigit():
                run += ch
                continue
            cells += [None] * int(run or 0)
            run = ""
            if ch != " ":
                cells.append(ch)
        board.append(cells)
    across = coord[0].isdigit()
    r, c = (int(coord[:-1]) - 1, ord(coord[-1]) - 65) if across else (int(coord[1:]) - 1, ord(coord[0]) - 65)
    out = ""
    for k, ch in enumerate(word):  # GCG writes "." for a tile that was already there
        out += "(%s)" % board[r if across else r + k][c + k if across else c] if ch == "." else ch
    return " -lm %s.%s %d" % (coord, out.replace(")(", ""), score)


def to_referee(move):
    """8G.S(CAT)TER[.RACK] -> 8G S(CAT)TER,  ex.ABC[.RACK] -> exch ABC,  pass -> pass."""
    f = move.split(".")
    if f[0] == "ex" and len(f) > 1:
        return "exch " + f[1]
    if f[0] != "pass" and len(f) > 1:
        return f[0] + " " + f[1]
    return "pass" if f[0] == "pass" else None


class Siu:
    """The engine's process.  A thread reads it, so waiting for an answer can time out."""

    def __init__(self, command):
        self.process = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        self.lines = queue.SimpleQueue()
        threading.Thread(target=self.reader, daemon=True).start()

    def reader(self):
        for raw in self.process.stdout:
            self.lines.put(raw.decode("utf-8", "replace").strip())
        self.lines.put(None)

    def send(self, *lines):
        self.process.stdin.write(("\n".join(lines) + "\n").encode())
        self.process.stdin.flush()

    def read(self, end, until):
        """The lines up to the one that starts with `end`; fewer if the clock reaches `until`."""
        got = []
        while not got or not got[-1].startswith(end):
            try:
                line = self.lines.get(timeout=max(0, until - time.monotonic()))
            except queue.Empty:
                break
            if line is None:
                raise SystemExit("siu_bot: the engine ended")
            got.append(line)
        return got

    def ask(self, command, end, seconds):
        self.send(*command)
        got = self.read(end, time.monotonic() + seconds)
        if not got or not got[-1].startswith(end):
            raise SystemExit("siu_bot: no %r after %r" % (end, command))
        return got


class Bot:
    def __init__(self, a):
        self.a = a
        self.e = e = Siu(a.command)
        hello = e.ask(["siu"], "siuok", 60)
        self.name = " ".join(line[8:] for line in hello if line.startswith("id name "))
        self.modes = " ".join(line[11:] for line in hello if line.startswith("capability ")).split()
        options = [("Threads", a.threads)]
        options += [("DataPath", a.data)] if a.data else []
        options += [("Lexicon", a.lexicon)] if a.lexicon else []
        options += [o.split("=", 1) for o in a.set]
        # A first turn on the empty board loads and builds everything the engine leaves for later.
        said = e.ask(["setoption name %s value %s" % (n, v) for n, v in options] + ["isready"], "readyok", 900)
        said += e.ask(["position cgp %s AEINRST/ 0/0 0" % EMPTY, "isready"], "readyok", 900)
        said += e.ask(["go %s movetime 200" % a.search], "bestmove ", 900)
        said += e.ask(["siunewgame", "isready"], "readyok", 900)
        wrong = [line for line in said if line.startswith("info string error")]
        if wrong:
            raise SystemExit("siu_bot: " + "; ".join(wrong))
        self.tiles = 0

    def turn(self, start, cgp, history, ms):
        """The move in the referee's notation, and what the engine said about its search."""
        info = {"engine": self.name}
        due = start + ms / 1000.0
        tiles = sum(ch.isalpha() for ch in cgp.split()[0])
        if tiles < self.tiles:
            self.e.send("siunewgame")
        self.tiles = tiles
        lm = last_move(history, cgp)
        info["last_move"] = lm[5:]
        for operand in [lm, ""] if lm else [""]:
            if self.position(cgp + operand, info):
                left = max(1, int((due - time.monotonic()) * 1000 - self.a.margin))
                move = self.search("%s movetime %d" % (self.a.search, left), due, info)
                if move:
                    return move, info
            info["refused"] = info.get("refused", 0) + 1
        info["fallback"] = "static"
        if "gen" in self.modes and self.position(cgp, info):
            move = self.search("gen top 1", time.monotonic() + 1, info)
            if move:
                return move, info
        info["fallback"] = "pass"
        return "pass", info

    def position(self, cgp, info):
        """Sets the position and waits until the engine has it; whether it took it.  Whatever
        an earlier turn still had to say is read, and dropped, here."""
        for _ in range(100):
            said = self.e.ask(["position cgp " + cgp, "isready"], "readyok", 60)
            wrong = [line[18:] for line in said if line.startswith("info string error")]
            if not any(w.startswith("busy") for w in wrong):
                break
            time.sleep(0.001)  # its last search has answered, but is not over yet
        if wrong:
            info["errors"] = info.get("errors", []) + wrong
        return not wrong

    def search(self, go, due, info):
        """The answer to one "go"; None if the engine refused it."""
        ends, got = ("bestmove ", "info string error"), []
        self.e.send("go " + go)
        while True:
            got += self.e.read(ends, due)
            if got and got[-1].startswith(ends):
                break
            self.e.send("stop")  # past its time: whatever it has now
            info["late"] = True
            due = time.monotonic() + 3600  # the referee has its own watchdog
        if not got[-1].startswith("bestmove "):  # refused, or failed on the way: then its answer still comes
            got += self.e.ask(["isready"], "readyok", 60)
        # Of each kind of "info" line the last one, but not the lists of moves.
        move = None
        for line in got:
            tok = line.split(" ", 2)
            if tok[0] == "bestmove":
                move = to_referee(line[9:])
            if tok[0] != "info" or len(tok) < 3 or tok[2].startswith(("move ", "leave ", "rank ")):
                continue
            kind, rest = tok[1], tok[2]
            if kind == "string":
                kind, _, rest = rest.partition(" ")
            if kind == "error":
                info["errors"] = info.get("errors", []) + [rest]
            else:
                info[kind] = rest[:500]
        if "static-fallback" in info.get("provenance", ""):  # Crab's name for a move nothing searched
            info["fallback"] = "the engine's static move"
        return move


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--lexicon", default="", help="SIU option Lexicon, such as CSW24")
    ap.add_argument("--data", default="", help="SIU option DataPath, the folder with the word lists")
    ap.add_argument("--threads", type=int, default=1, help="SIU option Threads")
    ap.add_argument("--set", action="append", default=[], metavar="NAME=VALUE", help="another SIU option")
    ap.add_argument("--search", default="auto", help='what follows "go": auto (the engine\'s own turn) or gen (its best static move)')
    ap.add_argument("--margin", type=float, default=1, help="milliseconds of each move kept for passing the answer on")
    ap.add_argument("--one-cpu", action="store_true", help="hold the engine, with every thread it starts, on one CPU (Linux)")
    ap.add_argument("command", nargs="+", help="the engine's command line, after --")
    a = ap.parse_args()
    lock = own_cpu() if a.one_cpu else None  # noqa: F841 (its file stays open)
    try:
        bot = Bot(a)
    except (SystemExit, OSError) as ex:
        print("error: %s" % ex, flush=True)  # for the referee, which does not see stderr
        raise SystemExit(1)
    start, cgp, history = None, "", ""
    while True:
        line = sys.stdin.readline()
        start = start or time.monotonic()
        if not line or line.startswith("quit"):
            break
        line = line.strip()
        if line == "isready":
            print("readyok", flush=True)
            start = None
        elif line.startswith("history "):
            history = line[8:]
        elif line.startswith("position cgp "):
            cgp = line[13:]
        elif line.startswith("go"):
            move, info = bot.turn(start, cgp, history, float(line.split("movetime", 1)[1].split()[0]))
            print("info %s\nbestmove %s" % (json.dumps(info), move), flush=True)
            start, history = None, ""
    bot.e.send("quit")


if __name__ == "__main__":
    main()
