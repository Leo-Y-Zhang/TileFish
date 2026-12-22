# SPDX-License-Identifier: GPL-3.0-or-later
"""Reads the network inputs that `selfplay features` writes (docs/NEURAL.md, stage 1).

    ./selfplay features LEXICON shard.tsv shard.feat

turns every position of a shard into one fixed-size record: the board, both cross-sets of
every square (the letters that fit there for an across play and for a down play, from the
engine's own move generator, so they depend on the word list), the side to move's rack, the
unseen tiles, the scores, the bag and the labels.  This module reads such a file and makes
the network's inputs from it:

    meta, premium, recs = read("shard.feat")
    x = tensors(recs, premium)

    x["squares"]  float32 [n, 225, 85]  per square, row by row from the top left:
                  0..26  the tile (0 = empty, 1..26 = A..Z, a blank counts as its letter)
                  27     1 if the tile is a blank
                  28..32 the premium square (none, double letter, triple letter,
                         double word, triple word)
                  33..58 the letters A..Z that fit for an across play (empty squares)
                  59..84 the letters A..Z that fit for a down play (empty squares)
    x["tiles"]    float32 [n, 27, 3]    per tile type (0 = blank, 1..26 = A..Z): how many
                  the side to move holds, how many are unseen (bag and opponent's rack), and
                  the chance that a tile drawn from the unseen tiles is of this type
    x["state"]    float32 [n, 6]        the side to move's score, the opponent's, the spread,
                  tiles in the bag, tiles on the opponent's rack, scoreless turns in a row
    x["result"]   float32 [n]           1 win, 0.5 draw, 0 loss for the side to move
    x["spread"]   float32 [n]           the side to move's final spread
    x["game"]     uint64  [n]           the game number (keep a game's positions together)

Values are raw counts and points; scaling them is the trainer's choice.

A file made with `selfplay features ... after` has view=after in its header: its positions are right
after a move, and "the side to move" above is the player who made it and has not drawn yet.  Its
records end with what the static evaluation says there: base_spread, the spread with the tiles
kept at their leave value, and base_logit, the win model's log-odds of winning.  With `deals K`
two more fields follow, ahead_win and ahead_spread: the chance of winning and the spread that the
static evaluation sees two plies later, averaged over K deals.

With candidates=M in the header too, every M records in a row are the positions after M moves of one
position, the best static move first, all judged on the same K deals (selfplay, `candidates M`).
"""
import numpy as np

VERSION = "v1"
RECORD = np.dtype(
    [
        ("game", "<u8"),
        ("ply", "<u2"),
        ("bag", "u1"),
        ("opp_n", "u1"),
        ("zeros", "u1"),
        ("result", "u1"),  # 0 loss, 1 draw, 2 win
        ("my_score", "<i2"),
        ("opp_score", "<i2"),
        ("final_spread", "<i2"),
        ("rack", "u1", (27,)),
        ("unseen", "u1", (27,)),
        ("board", "u1", (225,)),  # 0 empty, 1..26 = A..Z, +128 for a blank
        ("xchk_across", "<u4", (225,)),  # bit L (1..26): letter L fits for an across play
        ("xchk_down", "<u4", (225,)),
    ]
)
RECORD_AFTER = np.dtype(RECORD.descr + [("base_spread", "<f4"), ("base_logit", "<f4")])  # view=after
RECORD_AHEAD = np.dtype(RECORD_AFTER.descr + [("ahead_win", "<f4"), ("ahead_spread", "<f4")])  # ... deals=K
SQUARE_FEATURES = 85
BLANK_BIT = 128


def read(path):
    """Returns (meta, premium, records) of a features file; raises ValueError if it is not one."""
    with open(path, "rb") as f:
        data = f.read()
    meta, premium, start = parse_header(data, path)
    body, kind = data[start:], record_type(meta)
    if len(body) % kind.itemsize:
        raise ValueError(f"{path}: {len(body)} bytes of records is not a whole number of records (cut short?)")
    return meta, premium, np.frombuffer(body, dtype=kind)


def record_type(meta):
    """What a record of the file holds, from its header."""
    return RECORD if meta.get("view") != "after" else RECORD_AHEAD if int(meta.get("deals", 0)) else RECORD_AFTER


def parse_header(data, path):
    """(meta, premium, offset of the first record) from the start of a features file."""
    first = data.find(b"\n")
    second = data.find(b"\n", first + 1)
    if first < 0 or second < 0:
        raise ValueError(f"{path}: no header")
    head = data[:first].decode("ascii").split()
    if head[:4] != ["#", "tilefish", "features", VERSION]:
        raise ValueError(f"{path}: not a tilefish features {VERSION} file")
    meta = dict(field.split("=", 1) for field in head[4:] if "=" in field)
    if int(meta.get("record", -1)) != record_type(meta).itemsize:
        raise ValueError(f"{path}: records of {meta.get('record')} bytes, expected {record_type(meta).itemsize}")
    prem = data[first + 1 : second].decode("ascii").split()
    if prem[:2] != ["#", "premium"] or len(prem) != 3 or len(prem[2]) != 225:
        raise ValueError(f"{path}: bad premium line")
    premium = np.frombuffer(prem[2].encode("ascii"), dtype=np.uint8) - ord("0")
    if premium.max() > 4:
        raise ValueError(f"{path}: bad premium code")
    return meta, premium, second + 1


def tensors(recs, premium):
    """The network's inputs and labels for records from read()."""
    n = len(recs)
    board = recs["board"].astype(np.int64)
    letter = board & 31
    sq = np.zeros((n, 225, SQUARE_FEATURES), np.float32)
    sq[np.arange(n)[:, None], np.arange(225)[None, :], letter] = 1.0  # empty squares have letter 0
    sq[..., 27] = (board & BLANK_BIT) != 0
    sq[:, np.arange(225), 28 + premium.astype(np.int64)] = 1.0
    bits = np.arange(1, 27, dtype=np.uint32)
    sq[..., 33:59] = (recs["xchk_across"][..., None] >> bits) & 1
    sq[..., 59:85] = (recs["xchk_down"][..., None] >> bits) & 1

    tiles = np.zeros((n, 27, 3), np.float32)
    tiles[..., 0] = recs["rack"]
    tiles[..., 1] = recs["unseen"]
    total = recs["unseen"].sum(axis=1, dtype=np.int64)
    np.divide(tiles[..., 1], total[:, None], out=tiles[..., 2], where=total[:, None] > 0)

    my = recs["my_score"].astype(np.float32)
    opp = recs["opp_score"].astype(np.float32)
    state = np.stack(
        [my, opp, my - opp, recs["bag"].astype(np.float32), recs["opp_n"].astype(np.float32),
         recs["zeros"].astype(np.float32)],
        axis=1,
    )
    return {
        "squares": sq,
        "tiles": tiles,
        "state": state,
        "result": recs["result"].astype(np.float32) / 2.0,
        "spread": recs["final_spread"].astype(np.float32),
        "game": recs["game"].copy(),
    }
