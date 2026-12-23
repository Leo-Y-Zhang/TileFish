#!/usr/bin/env python3
"""Seed inputs for tools/fuzz/fuzz.cpp, made from the project's own files.

    python3 tools/fuzz/seeds.py ./tilefish ENABLE.txt OUTDIR

Writes OUTDIR/small.txt (a word list of a few thousand words, which loads at once),
OUTDIR/dict.txt (the tokens libFuzzer may insert) and OUTDIR/seeds/<target>/*.  No
tournament word list is used.
"""
import glob
import os
import re
import struct
import subprocess
import sys

ENGINE, LEX, OUT = sys.argv[1:4]
HERE = os.path.dirname(os.path.abspath(__file__))
TARGETS = ("proto", "cgp", "gcg", "kwg", "words", "klv", "leaves", "win", "net")


def small_words(path):
    """All words of 2 and 3 letters, and every 60th of the longer ones."""
    words = [w.strip().upper() for w in open(path) if w.strip()]
    return [w for w in words if len(w) <= 3] + [w for w in words if 3 < len(w) <= 15][::60]


def klv(leaves):
    """A small KLV2 file: a graph of the leaves (blank 0 first), then a number for each."""
    root = {}
    for leave in leaves:
        node = root
        for L in sorted(0 if c == "?" else ord(c) - 64 for c in leave):
            node = node.setdefault(L, {})
        node[-1] = True
    nodes, lists = [0], [(0, root)]
    while lists:
        parent, tree = lists.pop(0)
        kids = sorted(k for k in tree if k >= 0)
        nodes[parent] |= len(nodes)
        first = len(nodes)
        for k in kids:
            nodes.append(k << 24 | (1 << 23 if tree[k].get(-1) else 0) | (1 << 22 if k == kids[-1] else 0))
        for j, k in enumerate(kids):
            if any(x >= 0 for x in tree[k]):
                lists.append((first + j, tree[k]))
    n = len(set("".join(sorted(x)) for x in leaves))
    return struct.pack("<%dI" % (len(nodes) + 1), len(nodes), *nodes) + struct.pack("<I%df" % n, n, *[0.5 * i for i in range(n)])


def main():
    for t in TARGETS:
        os.makedirs(os.path.join(OUT, "seeds", t), exist_ok=True)

    def put(target, name, data):
        with open(os.path.join(OUT, "seeds", target, name), "wb") as f:
            f.write(data if isinstance(data, bytes) else data.encode())

    words = small_words(LEX)
    small = os.path.join(OUT, "small.txt")
    with open(small, "w") as f:
        f.write("\n".join(words) + "\n")

    def ask(lexicon, *lines):
        r = subprocess.run([ENGINE, "--quiet", "--threads", "1", "--lexicon", lexicon], input="\n".join(lines) + "\nquit\n",
                           stdout=subprocess.PIPE, text=True, check=True)
        return r.stdout

    # Positions and records of games of the static player, at several lengths.
    lines = ["player static"]
    for seed in range(1, 13):
        gcg = os.path.join(OUT, "game%d.gcg" % seed).replace("\\", "/")
        lines += ["new %d" % seed, "auto %d" % (2 * seed), "showcgp", "savegcg " + gcg]
    cgps = [x for x in ask(small, *lines).splitlines() if re.match(r"^[0-9A-Za-z]+(/[0-9A-Za-z]+){14} ", x)]
    assert len(cgps) == 12, "expected 12 positions, got %d" % len(cgps)
    for i, cgp in enumerate(cgps):
        put("cgp", "game%02d" % i, cgp)
        put("proto", "cgp%02d" % i, "position cgp %s\ngo movetime 20\nmove pass\nui state\ngen 5\n" % cgp)
        text = open(os.path.join(OUT, "game%d.gcg" % (i + 1))).read()
        put("gcg", "game%02d" % i, bytes([2 * i, i]) + text.encode())
        put("proto", "history%02d" % i, "history %s\nposition cgp %s\ngo movetime 20\n" % (" | ".join(text.splitlines()), cgp))
        os.remove(os.path.join(OUT, "game%d.gcg" % (i + 1)))
    put("cgp", "empty", "/".join(["15"] * 15) + " AEINRST/ 0/0 0")
    gcg = "#player1 a A\n#player2 b B\n>a: ?AEINRT 8D TRAINEe +66 66\n>b: CATSDOG 7H CAT +12 12\n>b: CATSDOG -- -12 0\n" \
          ">a: AEIOUUU -UUU +0 66\n>b: CATSDOG -3 +0 0\n>a: AEIOLNR - +0 66\n>b: DOGS (challenge) +5 5\n>a: AB (time) -10 56\n"
    put("gcg", "all-lines", b"\x03\x03" + gcg.encode())

    # The commands of the help text and the options of the player.
    source = open(os.path.join(HERE, "..", "..", "tilefish.cpp"), encoding="utf-8").read()
    options = sorted(set(re.findall(r'k == "([a-z]+)"', source)) - {"leaves", "winmodel"})
    subs = sorted(set(re.findall(r'sub == "([a-z]+)"', source)))
    commands = sorted(set(re.findall(r'cmd == "([a-z]+)"', source)))
    put("proto", "ui", "ui new 1 first\nui moves 5\nui move pass\nui bot sim:iters=20\nui hint 0.1\nui undo\nui judge 0.1 pass\nui gcg\n")
    put("proto", "ui2", "ui cgp %s\nui infer\nui review 0 0.1\nui check 8D CAT\nui phony 8D CAT\nui force pass\nui rewind 1\n" % cgps[2])
    put("proto", "game", "new 5\nrack AEINRS?\nmove exch AE\nsim 0.1\nendgame 0.1\npeg 0.1\nunseen\nhistory\nauto 3\nboard\nshowcgp\n")
    put("proto", "late", "cgp %s\nauto 40\nshowcgp\nhistory\ngo 1\n" % cgps[-1])
    for i, o in enumerate(options):
        put("proto", "opt-" + o, "player sim:%s=%s,iters=30\nnew %d\ngo movetime 30\n" % (o, ("1", "0", "3", "0.5")[i % 4], i))

    put("words", "small", "".join(w + "\n" for w in words[::12]))
    put("words", "odd", "# comment\r\nAA 1\r\ncat,definition\n  dogs;x\nA\nTOOLONGTOOLONGTOOLONG\nab-c\nzoo")
    for name, some in (("few", words[::40]), ("tiny", ["AA", "AT", "CAT", "CATS"])):
        path = os.path.join(OUT, "tmp.txt")
        with open(path, "w") as f:
            f.write("\n".join(some) + "\n")
        kwg = os.path.join(OUT, "tmp.kwg").replace("\\", "/")
        ask(path, "savekwg " + kwg)
        put("kwg", name, open(kwg, "rb").read())
        os.remove(path)
        os.remove(kwg)

    put("klv", "few", klv(["A", "E", "S", "?", "AE", "ER", "ST", "?S", "EST", "??", "AEINRT", "QU"]))
    put("klv", "one", klv(["S"]))
    root = os.path.join(HERE, "..", "..")
    with open(os.path.join(root, "ENABLE.leaves")) as f:
        put("leaves", "enable", "".join(line for _, line in zip(range(40), f)))
    put("leaves", "odd", "# c\n?S,31.5\nAE;1e1\nQQ 3\nABCDEFG 1\nAB\t-2.25\n")
    with open(os.path.join(root, "ENABLE.win")) as f:
        put("win", "enable", f.read())

    for i in range(12):
        put("net", "shape%d" % i, bytes([i, i, 7 * i]) + b"".join(struct.pack("<I", 9000 * k + i)[:3] + struct.pack("<f", k - 2) for k in range(4)))
    put("net", "huge", bytes([3, 0, 0]) + struct.pack("<I", 40)[:3] + struct.pack("<f", 1e38))
    put("net", "text", "tilefish-nn v1 tokens=lines view=after base=static layers=1 width=16 heads=1 ff=1 lexicon=small sha256=0\n")

    # Inputs that once broke something: they are replayed with the seeds.
    for path in glob.glob(os.path.join(HERE, "regress", "*", "*")):
        with open(path, "rb") as f:
            put(os.path.basename(os.path.dirname(path)), "regress-" + os.path.basename(path), f.read())

    tokens = commands + ["ui " + s for s in subs] + [o + "=" for o in options] + [
        "movetime ", "cgp ", "champion:", "sim:", "static", "include ", "json", "nodes=", "exch ", "pass", "8D ", "H8 ", "15/", "/15", "?",
        "-1", "99999999999", "2147483647", "1e300", "nan", "inf", "0.05", "#player1 ", "#player2 ", ">a: ", ">b: ", "--", "(challenge) +5 ",
        "(time) -10 ", "+0 ", "AEINRST", " | "]
    with open(os.path.join(OUT, "dict.txt"), "w") as f:
        for t in sorted(set(tokens)):
            f.write('"%s"\n' % t.replace("\\", "\\\\").replace('"', '\\"'))
    print("seeds:", ", ".join("%s %d" % (t, len(os.listdir(os.path.join(OUT, "seeds", t)))) for t in TARGETS))


if __name__ == "__main__":
    main()
