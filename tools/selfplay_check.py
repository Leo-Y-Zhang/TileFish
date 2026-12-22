#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Checks a shard of training positions written by tools/selfplay.cpp, then prints a summary.

    python3 tools/selfplay_check.py SHARD.tsv [--games N]

A shard starts with one header line and then holds one position per line:

    # tilefish selfplay v1 lexicon=ENABLE leaves=ENABLE.leaves seed=100000 first=0 games=500 sample=1 random=4 topk=5
    game<TAB>ply<TAB>bag<TAB>CGP<TAB>final_spread<TAB>result

The check fails, naming the first bad line, when the header is missing, a line has the wrong
number of fields, game numbers go backwards or leave the header's range, plies within a game
are not increasing, a board is not 15 x 15, or a result does not match the sign of the final
spread (1 for a win, 0.5 for a draw, 0 for a loss, all from the side to move).  With --games
the shard must also hold exactly N games, each with at least one position.

A shard whose header ends with candidates=M deals=D has a seventh field, M moves of the position
and what a look ahead says after each: MOVE|WIN|SPREAD;MOVE|WIN|SPREAD;...
"""
import argparse
import json
import sys

HEADER_PREFIX = "# tilefish selfplay v1 "
HEADER_KEYS = ("lexicon", "leaves", "seed", "first", "games", "sample", "random", "topk")
JUDGED_KEYS = ("candidates", "deals")  # both or neither
NET_KEY = "net"  # with them, if a net judged where the look ahead stops: the SHA-256 of its weights


class CheckError(Exception):
    """The shard is malformed."""


def parse_header(line):
    if not line.startswith(HEADER_PREFIX):
        raise CheckError("line 1: not a selfplay header")
    fields = {}
    for item in line[len(HEADER_PREFIX):].split():
        key, sep, value = item.partition("=")
        if not sep or key not in HEADER_KEYS + JUDGED_KEYS + (NET_KEY,) or key in fields:
            raise CheckError("line 1: bad header field %r" % item)
        fields[key] = value
    missing = [k for k in HEADER_KEYS if k not in fields]
    if missing:
        raise CheckError("line 1: header lacks " + ", ".join(missing))
    if len([k for k in JUDGED_KEYS if k in fields]) == 1:
        raise CheckError("line 1: candidates and deals go together")
    if NET_KEY in fields and ("deals" not in fields or len(fields[NET_KEY]) != 64):
        raise CheckError("line 1: a net judges moves (candidates, deals) and is named by a SHA-256")
    for key in ("seed", "first", "games", "random", "topk") + tuple(k for k in JUDGED_KEYS if k in fields):
        if not fields[key].isdigit():
            raise CheckError("line 1: %s must be a whole number" % key)
    if fields["sample"] != "all" and not fields["sample"].isdigit():
        raise CheckError("line 1: sample must be a whole number or all")
    return fields


def board_ok(board):
    """True if a CGP board has 15 rows of 15 squares (digits are runs of empty squares)."""
    rows = board.split("/")
    if len(rows) != 15:
        return False
    for row in rows:
        width, run = 0, ""
        for ch in row:
            if ch.isdigit():
                run += ch
                continue
            if run:
                width += int(run)
                run = ""
            if not ch.isalpha():
                return False
            width += 1
        if run:
            width += int(run)
        if width != 15:
            return False
    return True


def judged_ok(field, count):
    """True if a seventh field names `count` moves, each with a chance of winning and a spread."""
    moves = [m.split("|") for m in field.split(";")]
    try:
        return len(moves) == count and all(len(m) == 3 and m[0] and 0 <= float(m[1]) <= 1 and abs(float(m[2])) < 2000 for m in moves)
    except ValueError:
        return False


def check(path, games=None):
    with open(path, encoding="utf-8", newline="") as f:
        text = f.read()
    if not text.endswith("\n"):
        raise CheckError("the last line is incomplete")
    lines = text.split("\n")[:-1]
    if not lines:
        raise CheckError("empty file")
    head = parse_header(lines[0])
    first, count = int(head["first"]), int(head["games"])
    sample_all = head["sample"] == "all"
    per_game = None if sample_all else int(head["sample"])
    judged = int(head.get("candidates", 0))
    fields = 7 if judged else 6
    seen = {}
    last_game, last_ply = None, -1
    wins = draws = losses = 0
    spread_sum = 0
    bags = {"0": 0, "1-6": 0, "7-20": 0, "21-50": 0, "51+": 0}
    for no, line in enumerate(lines[1:], start=2):
        parts = line.split("\t")
        if len(parts) != fields:
            raise CheckError("line %d: %d fields, expected %d" % (no, len(parts), fields))
        g_s, ply_s, bag_s, cgp, spread_s, result = parts[:6]
        try:
            g, ply, bag, spread = int(g_s), int(ply_s), int(bag_s), int(spread_s)
        except ValueError:
            raise CheckError("line %d: game, ply, bag and spread must be whole numbers" % no)
        if not first <= g < first + count:
            raise CheckError("line %d: game %d outside the header's range" % (no, g))
        if last_game is not None and g < last_game:
            raise CheckError("line %d: game %d comes after game %d" % (no, g, last_game))
        if g == last_game and ply <= last_ply:
            raise CheckError("line %d: plies within game %d are not increasing" % (no, g))
        if ply < 0 or not 0 <= bag <= 100:
            raise CheckError("line %d: ply or bag out of range" % no)
        cgp_fields = cgp.split(" ")
        if len(cgp_fields) < 4 or not board_ok(cgp_fields[0]):
            raise CheckError("line %d: the board is not 15 x 15" % no)
        expected = "1" if spread > 0 else ("0.5" if spread == 0 else "0")
        if result != expected:
            raise CheckError("line %d: result %s does not match final spread %d" % (no, result, spread))
        if judged and not judged_ok(parts[6], judged):
            raise CheckError("line %d: the seventh field is not %d moves with a chance of winning and a spread" % (no, judged))
        seen[g] = seen.get(g, 0) + 1
        last_game, last_ply = g, ply
        spread_sum += spread
        wins += spread > 0
        draws += spread == 0
        losses += spread < 0
        key = "0" if bag == 0 else "1-6" if bag <= 6 else "7-20" if bag <= 20 else "21-50" if bag <= 50 else "51+"
        bags[key] += 1
    if per_game is not None:
        for g, n in seen.items():
            if n > per_game:
                raise CheckError("game %d has %d positions, the header allows %d" % (g, n, per_game))
    if games is not None:
        if games != count:
            raise CheckError("--games %d but the header says %d" % (games, count))
        missing = [g for g in range(first, first + count) if g not in seen]
        if missing:
            raise CheckError("%d games missing, the first is game %d" % (len(missing), missing[0]))
    positions = sum(seen.values())
    return {
        "lexicon": head["lexicon"],
        "seed": int(head["seed"]),
        "first": first,
        "games": len(seen),
        "positions": positions,
        "mean_final_spread_for_mover": round(spread_sum / positions, 3) if positions else 0.0,
        "wins_draws_losses_for_mover": [wins, draws, losses],
        "positions_by_bag": bags,
    }


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("shard")
    ap.add_argument("--games", type=int, default=None, help="the shard must hold exactly this many games")
    a = ap.parse_args(argv)
    try:
        summary = check(a.shard, a.games)
    except (CheckError, OSError) as e:
        print("selfplay_check: %s: %s" % (a.shard, e), file=sys.stderr)
        return 1
    print(json.dumps(summary, sort_keys=True))
    return 0


if __name__ == "__main__":
    sys.exit(main())
