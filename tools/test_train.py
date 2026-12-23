# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests for the trainer (tools/train.py; docs/NEURAL.md stage 1).

Build the generator first (CI does this in selftest.yml), then:
    g++ -O2 -std=c++17 -pthread -Wall -Werror tools/selfplay.cpp -o selfplay
    python3 -m pytest -q tools/test_train.py
SELFPLAY_BIN overrides the path of the binary.  The shards here are tiny (a few hundred
positions from ENABLE games); the point is that the code trains, is reproducible and keeps
its records, not that the net is any good.
"""
import hashlib
import json
import os
import subprocess
import sys

import numpy as np
import pytest

torch = pytest.importorskip("torch")

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.environ.get("SELFPLAY_BIN", os.path.join(ROOT, "selfplay"))
LEX = os.path.join(ROOT, "ENABLE.txt")
sys.path.append(os.path.join(ROOT, "tools"))  # after the standard library: tools/profile.py
import features as ft  # noqa: E402
import train  # noqa: E402

TINY = ["--layers", "1", "--width", "32", "--heads", "4", "--batch", "64", "--threads", "1"]


def run(*args):
    r = subprocess.run([BIN] + [str(a) for a in args], capture_output=True, text=True, timeout=900)
    assert r.returncode == 0, r.stdout + r.stderr
    return r


def make_shard(d, lexicon, games, seed):
    tsv, feat = d / ("s%d.tsv" % seed), d / ("s%d.feat" % seed)
    run(lexicon, tsv, games, seed, "sample", "all")
    run("features", lexicon, tsv, feat)
    return feat


@pytest.fixture(scope="module")
def shard(tmp_path_factory):
    return make_shard(tmp_path_factory.mktemp("train"), LEX, 12, 100001)


def train_once(shard, out, *extra):
    return train.main(["--data", str(shard), "--out", str(out), "--seed", "7"] + TINY + list(extra))


def test_default_net_is_the_planned_size():
    net = train.Net()
    n = sum(p.numel() for p in net.parameters())
    assert train.TOKENS == 254
    assert 1_100_000 <= n <= 1_400_000, n  # docs/NEURAL.md: about 1.3 million
    x = {"squares": torch.zeros(2, 225, 85), "tiles": torch.zeros(2, 27, 3), "state": torch.zeros(2, 6)}
    wdl, spread = net(x["squares"], x["tiles"], x["state"])
    assert wdl.shape == (2, 3) and spread.shape == (2,)


def test_memory_mapped_shard_matches_the_reader(shard):
    meta, premium, recs = ft.read(str(shard))
    meta2, premium2, mm = train.open_shard(str(shard))
    assert meta2 == meta and np.array_equal(premium2, premium)
    assert len(mm) == len(recs) > 100 and mm.tobytes() == recs.tobytes()


def test_split_keeps_each_game_on_one_side(shard):
    _, _, recs = ft.read(str(shard))
    val = train.is_validation(np.zeros(len(recs), np.int64), recs["game"], 0.25)
    games_val = set(recs["game"][val].tolist())
    games_train = set(recs["game"][~val].tolist())
    assert games_val and games_train and not games_val & games_train


def test_targets_are_win_draw_loss_classes(shard):
    _, premium, recs = ft.read(str(shard))
    x = ft.tensors(recs, premium)
    cls = train.wdl_class(x["result"])
    assert set(np.unique(cls).tolist()) <= {0, 1, 2}
    assert np.array_equal(cls == 2, x["result"] == 1.0) and np.array_equal(cls == 0, x["result"] == 0.0)


def test_training_lowers_the_loss_and_writes_its_record(shard, tmp_path):
    rec = train_once(shard, tmp_path / "a", "--epochs", "6", "--lr", "0.003")
    losses = [e["train_loss"] for e in rec["epochs"]]
    assert rec["epochs"][0]["epoch"] == 0  # the loss before any step
    assert losses[-1] < 0.9 * losses[0], losses
    with open(tmp_path / "a" / "train.json", encoding="utf-8") as f:
        saved = json.load(f)
    assert saved["data"][0]["lexicon"] == "ENABLE"
    assert saved["data"][0]["sha256"] == hashlib.sha256(open(shard, "rb").read()).hexdigest()
    assert saved["config"]["layers"] == 1 and saved["config"]["width"] == 32
    assert saved["positions"]["train"] + saved["positions"]["validation"] == len(ft.read(str(shard))[2])
    state = torch.load(tmp_path / "a" / "model.pt", map_location="cpu", weights_only=True)
    net = train.Net(**train.net_args(saved["config"]))
    net.load_state_dict(state)  # the saved weights rebuild the saved net


def test_same_seed_same_losses_and_weights(shard, tmp_path):
    a = train_once(shard, tmp_path / "a", "--epochs", "2")
    b = train_once(shard, tmp_path / "b", "--epochs", "2")
    c = train.main(["--data", str(shard), "--out", str(tmp_path / "c"), "--seed", "8", "--epochs", "2"] + TINY)
    assert [e["train_loss"] for e in a["epochs"]] == [e["train_loss"] for e in b["epochs"]]
    wa = open(tmp_path / "a" / "model.pt", "rb").read()
    assert hashlib.sha256(wa).digest() == hashlib.sha256(open(tmp_path / "b" / "model.pt", "rb").read()).digest()
    assert [e["train_loss"] for e in a["epochs"]] != [e["train_loss"] for e in c["epochs"]]


def test_other_word_lists_need_to_be_named(tmp_path):
    ox = make_shard(tmp_path, os.path.join(ROOT, "OXENDICT.txt"), 4, 100002)
    with pytest.raises(SystemExit):
        train_once(ox, tmp_path / "x", "--epochs", "1")
    rec = train_once(ox, tmp_path / "y", "--epochs", "1", "--lexicon", "OXENDICT")
    assert rec["data"][0]["lexicon"] == "OXENDICT"


def test_shards_of_different_word_lists_are_not_mixed(shard, tmp_path):
    ox = make_shard(tmp_path, os.path.join(ROOT, "OXENDICT.txt"), 2, 100003)
    with pytest.raises(SystemExit):
        train.main(["--data", str(shard), str(ox), "--out", str(tmp_path / "m"), "--lexicon", "ENABLE",
                    "--epochs", "1"] + TINY)


# ---- inputs made on the training device ----


def raw_bytes(recs):
    return torch.from_numpy(np.frombuffer(recs.tobytes(), np.uint8).reshape(len(recs), -1).copy())


def test_expansion_on_the_device_equals_the_reader(shard):
    _, premium, recs = ft.read(str(shard))
    x = ft.tensors(recs, premium)
    squares, tiles, state, wdl, spread = train.expand(raw_bytes(recs), torch.from_numpy(premium.astype(np.int64)))
    assert np.array_equal(squares.numpy(), x["squares"])
    assert np.array_equal(tiles.numpy(), x["tiles"])
    assert np.array_equal(state.numpy(), x["state"])
    assert np.array_equal(wdl.numpy(), train.wdl_class(x["result"]))
    assert np.array_equal(spread.numpy(), x["spread"] / train.SPREAD_SCALE)


def transposed(cgp):
    """The same position with rows and columns swapped, in the shard's own notation."""
    board, rest = cgp.split(" ", 1)
    rows = []
    for row in board.split("/"):
        cells, empty = [], ""
        for ch in row + " ":
            if ch.isdigit():
                empty += ch
                continue
            cells += ["."] * int(empty or 0) + [ch]
            empty = ""
        rows.append(cells[:15])
    out = []
    for c in range(15):
        line, empty = "", 0
        for r in range(15):
            if rows[r][c] == ".":
                empty += 1
                continue
            line += (str(empty) if empty else "") + rows[r][c]
            empty = 0
        out.append(line + (str(empty) if empty else ""))
    return "/".join(out) + " " + rest


def test_turning_the_board_matches_the_engines_own_inputs(shard, tmp_path):
    src = tmp_path / "s.tsv"
    run(LEX, src, 12, 100001, "sample", "all")
    text = src.read_text(encoding="utf-8").splitlines()
    turned = [text[0]] + ["\t".join(f[:3] + [transposed(f[3])] + f[4:]) for f in (line.split("\t") for line in text[1:])]
    (tmp_path / "t.tsv").write_bytes(("\n".join(turned) + "\n").encode())
    run("features", LEX, tmp_path / "t.tsv", tmp_path / "t.feat")
    _, premium, recs = ft.read(str(tmp_path / "t.feat"))
    want = ft.tensors(recs, premium)
    _, premium, mine = ft.read(str(shard))
    raw, prem = raw_bytes(mine), torch.from_numpy(premium.astype(np.int64))
    got = train.expand(raw, prem, torch.ones(len(raw), dtype=torch.bool))
    assert np.array_equal(got[0].numpy(), want["squares"])
    assert np.array_equal(got[1].numpy(), want["tiles"]) and np.array_equal(got[2].numpy(), want["state"])
    half = torch.arange(len(raw)) % 2 == 0  # each position is turned, or not, on its own
    mixed, plain = train.expand(raw, prem, half)[0], train.expand(raw, prem)[0]
    assert torch.equal(mixed[half], got[0][half]) and torch.equal(mixed[~half], plain[~half])


# ---- a token a line instead of a token a square ----


def test_a_net_of_lines_has_one_token_a_row_and_a_column(shard):
    net = train.Net(layers=1, width=32, heads=4, tokens="lines")
    assert net.place.shape == (1, 59, 32)
    _, premium, recs = ft.read(str(shard))
    x = ft.tensors(recs[:40], premium)
    sq, tl, st = (torch.from_numpy(x[k]) for k in ("squares", "tiles", "state"))
    wdl, spread = net(sq, tl, st)
    assert wdl.shape == (40, 3) and spread.shape == (40,)
    # A row sees the letters that fit across on its own squares, a column those that fit down on its own.
    grid = sq.view(-1, 15, 15, 85)
    lines = net.line_inputs(sq)
    assert lines.shape == (40, 30, 15 * 59)
    assert torch.equal(lines[:, 4].view(-1, 15, 59), grid[:, 4, :, :59])
    assert torch.equal(lines[:, 15 + 9].view(-1, 15, 59), torch.cat([grid[:, :, 9, :33], grid[:, :, 9, 59:]], dim=-1))


def test_a_net_of_lines_trains_and_its_record_rebuilds_it(shard, tmp_path):
    rec = train_once(shard, tmp_path / "l", "--tokens", "lines", "--epochs", "6", "--lr", "0.003")
    losses = [e["train_loss"] for e in rec["epochs"]]
    assert losses[-1] < 0.9 * losses[0], losses
    assert rec["config"]["tokens"] == "lines" and rec["tokens"] == 59
    net = train.Net(**train.net_args(rec["config"]))
    net.load_state_dict(torch.load(tmp_path / "l" / "model.pt", map_location="cpu", weights_only=True))


def test_a_record_without_the_kind_of_token_means_squares():
    old = {"layers": 1, "width": 32, "heads": 4, "ff": 4, "epochs": 3}  # as the first net's train.json
    assert train.Net(**train.net_args(old)).place.shape == (1, 254, 32)


# ---- shards read as text, two processes, stopping early ----


def test_text_shards_train_exactly_like_their_inputs(shard, tmp_path):
    src = tmp_path / "s100001.tsv"
    run(LEX, src, 12, 100001, "sample", "all")
    val = make_shard(tmp_path, LEX, 4, 900001)
    extra = ["--epochs", "2", "--piece", "128", "--val", str(val), "--selfplay", BIN, "--words", LEX]
    a = train_once(shard, tmp_path / "a", *extra)
    b = train_once(src, tmp_path / "b", *extra)
    assert [e["train_loss"] for e in a["epochs"]] == [e["train_loss"] for e in b["epochs"]]
    assert a["epochs"][-1]["validation"] == b["epochs"][-1]["validation"]
    assert b["data"][0]["positions"] == a["data"][0]["positions"] == a["positions"]["train"]
    assert b["data"][0]["sha256"] == hashlib.sha256(src.read_bytes()).hexdigest()


def test_a_net_can_learn_positions_right_after_a_move(shard, tmp_path):
    src, feat, val = tmp_path / "s100001.tsv", tmp_path / "after.feat", tmp_path / "val.tsv"
    run(LEX, src, 12, 100001, "sample", "all")
    run(LEX, val, 4, 900001, "sample", "all")
    run("features", LEX, src, feat, "after")
    column = [int(line.split("\t")[1]) for line in src.read_text(encoding="utf-8").splitlines()[1:]]
    assert max(column) >= 10 and list(train.plies(str(src))) == column
    extra = ["--view", "after", "--epochs", "2", "--piece", "128", "--val", str(val), "--selfplay", BIN, "--words", LEX]
    a = train_once(feat, tmp_path / "a", *extra)
    b = train_once(src, tmp_path / "b", *extra)
    assert [e["train_loss"] for e in a["epochs"]] == [e["train_loss"] for e in b["epochs"]]
    assert a["config"]["view"] == "after" and train_once(shard, tmp_path / "m", "--epochs", "0")["config"]["view"] == "move"
    assert a["positions"]["train"] == b["positions"]["train"] == sum(p >= 4 for p in column) < len(column)
    for data, view in ((shard, "after"), (feat, "move")):  # inputs of the other view are refused
        with pytest.raises(SystemExit, match="view"):
            train_once(data, tmp_path / "x", "--view", view)


def test_a_look_ahead_is_a_label_with_less_luck(tmp_path):
    src, few, many, again = (tmp_path / n for n in ("s.tsv", "few.feat", "many.feat", "again.feat"))
    run(LEX, src, 40, 100008, "sample", "all")
    for feat, deals in ((few, 1), (many, 40), (again, 40)):
        run("features", LEX, src, feat, "after", "deals", deals)
    assert many.read_bytes() == again.read_bytes()
    meta, _, a = ft.read(str(few))
    b = ft.read(str(many))[2]
    assert meta["deals"] == "1" and a.dtype == ft.RECORD_AHEAD and len(a) == len(b) > 400
    # Both average to the same thing, and one deal strays far more than forty.
    base = 1 / (1 + np.exp(-b["base_logit"].astype(float)))
    assert abs((a["ahead_win"].astype(float) - b["ahead_win"]).mean()) < 0.02
    assert 0.02 < (a["ahead_win"].astype(float) - b["ahead_win"]).std() < 0.3
    assert (b["ahead_win"] - base).std() < 0.6 * (a["ahead_win"] - base).std()  # the static evaluation is near it
    luck = (b["result"] / 2 - b["ahead_win"]).std()
    assert (a["ahead_win"].astype(float) - b["ahead_win"]).std() < 0.6 * luck  # less luck than the game's result
    raw = torch.from_numpy(b.view(np.uint8).reshape(len(b), -1).copy())
    assert np.array_equal(train.look_ahead(raw).numpy(), np.stack([b["ahead_win"], b["ahead_spread"]], 1))
    assert np.array_equal(train.static_base(raw).numpy(), np.stack([b["base_spread"], b["base_logit"]], 1))


def test_the_look_ahead_is_what_a_net_learns_with_its_weight(tmp_path):
    # Two positions the net tells apart, with labels against each other: the result says win, the look ahead says 0.2.
    logits = torch.zeros(4, 3, requires_grad=True)
    pred = torch.zeros(4, requires_grad=True)
    inputs = (torch.zeros(4, 1), None, None, torch.full((4,), 2), torch.full((4,), 1.0))
    ahead = torch.tensor([[0.2, -50.0]] * 4)

    def loss(weight, *points):
        return train.losses(lambda *_: (logits, pred), inputs, False, None, ahead, weight, *points)[0]
    assert float(loss(1.0, 8.0)) == pytest.approx(np.log(2) + 8 * 0.25) and float(loss(0.0, 8.0)) == float(loss(0.0))
    plain, seen = float(loss(0.0)), float(loss(1.0))
    assert plain == pytest.approx(np.log(3) + 0.15 * 1.0) and seen == pytest.approx(np.log(2) + 0.15 * 0.25)
    assert float(loss(0.3)) == pytest.approx(0.7 * plain + 0.3 * seen)
    opt = torch.optim.Adam([logits, pred], lr=0.05)
    for _ in range(600):
        opt.zero_grad()
        loss(1.0).backward()
        opt.step()
    p = logits.detach().softmax(1)
    assert (p[:, 2] + p[:, 1] / 2).numpy() == pytest.approx(0.2, abs=0.01) and pred.detach().numpy() == pytest.approx(-0.5, abs=0.01)
    src = tmp_path / "s.tsv"
    run(LEX, src, 12, 100001, "sample", "all")
    extra = ["--view", "after", "--base", "static", "--val", str(src), "--selfplay", BIN, "--words", LEX, "--epochs", "1"]
    r = train_once(src, tmp_path / "a", "--deals", "2", "--ahead", "0.9", *extra)
    assert (r["config"]["deals"], r["config"]["ahead"]) == (2, 0.9)
    for bad in (["--deals", "2"], ["--ahead", "0.5"], ["--deals", "2", "--ahead", "1.5"]):
        with pytest.raises(SystemExit, match="go together"):
            train_once(src, tmp_path / "x", *bad, *extra)


@pytest.mark.parametrize("n", [0, 1, 2, 5])
def test_the_static_evaluation_is_read_from_any_number_of_records(n):
    recs = np.zeros(n, ft.RECORD_AFTER)
    recs["base_spread"], recs["base_logit"] = np.arange(n) + 0.5, -np.arange(n)
    got = train.static_base(torch.from_numpy(recs.view(np.uint8).reshape(n, ft.RECORD_AFTER.itemsize).copy()))
    assert got.shape == (n, 2) and got.tolist() == [[i + 0.5, -i] for i in range(n)]
    assert train.static_base(torch.zeros(n, ft.RECORD.itemsize, dtype=torch.uint8)) is None


def test_a_net_with_a_base_starts_as_the_static_evaluation_and_improves_on_it(tmp_path):
    seen, held = tmp_path / "s.tsv", tmp_path / "v.tsv"
    run(LEX, seen, 60, 100007, "sample", "all")
    run(LEX, held, 30, 900007, "sample", "all")
    feat = tmp_path / "v.feat"
    run("features", LEX, held, feat, "after")
    _, premium, recs = ft.read(str(feat))
    extra = ["--view", "after", "--epochs", "3", "--lr", "0.003", "--val", str(held), "--selfplay", BIN, "--words", LEX]
    r = train_once(seen, tmp_path / "a", "--base", "static", "--tokens", "lines", *extra)
    plain = train_once(seen, tmp_path / "b", "--tokens", "lines", *extra)
    # Before training: the win model's log-odds with a little left for a draw, and the static spread.
    odds = recs["base_logit"].astype(float) / 2
    z = np.stack([-odds, np.full(len(recs), -4.0), odds], 1)
    model = (np.log(np.exp(z).sum(1)) - z[np.arange(len(recs)), recs["result"]]).mean()
    first, last = r["epochs"][0]["validation"], r["epochs"][-1]["validation"]
    assert first["wdl_ce"] == pytest.approx(model, rel=1e-4)
    assert first["spread_mse"] == pytest.approx((((recs["final_spread"] - recs["base_spread"]) / 100) ** 2).mean(), rel=1e-3)
    assert min(e["train_loss"] for e in r["epochs"][1:]) < r["epochs"][0]["train_loss"]
    assert last["loss"] < plain["epochs"][-1]["validation"]["loss"]  # a few games do not teach the rest
    assert r["config"]["base"] == "static" and plain["config"]["base"] == "none"
    net = train.Net(**train.net_args(r["config"]))
    net.load_state_dict(torch.load(tmp_path / "a" / "model.pt", weights_only=True))
    with pytest.raises(SystemExit, match="view after"):
        train_once(seen, tmp_path / "x", "--base", "static")


def test_two_processes_train_like_one(shard, tmp_path):
    val = make_shard(tmp_path, LEX, 4, 900001)
    cmd = [os.path.join(ROOT, "tools", "train.py"), "--data", str(shard), "--val", str(val), "--seed", "7", "--epochs", "2",
           "--piece", "128", "--device", "cpu"] + TINY
    for name, launcher in (("one", []), ("two", ["-m", "torch.distributed.run", "--nproc_per_node=2"])):
        r = subprocess.run([sys.executable] + launcher + cmd + ["--out", str(tmp_path / name)], capture_output=True,
                           text=True, timeout=600, env={**os.environ, "OMP_NUM_THREADS": "1"})
        assert r.returncode == 0, r.stdout + r.stderr
    one, two = (json.load(open(tmp_path / n / "train.json", encoding="utf-8")) for n in ("one", "two"))
    assert two["software"]["processes"] == 2
    for a, b in zip(one["epochs"], two["epochs"], strict=True):
        assert b["train_loss"] == pytest.approx(a["train_loss"], abs=2e-3)
        assert b["validation"]["loss"] == pytest.approx(a["validation"]["loss"], abs=2e-3)


def test_a_run_out_of_time_keeps_what_it_has(shard, tmp_path):
    val = make_shard(tmp_path, LEX, 4, 900001)
    rec = train_once(shard, tmp_path / "t", "--epochs", "50", "--piece", "64", "--val", str(val), "--max-hours", "0")
    assert rec["stopped_early"] and len(rec["epochs"]) == 2  # before training, and the pass it stopped in
    assert 0 < rec["epochs"][-1]["positions"] < rec["positions"]["train"]
    assert rec["epochs"][-1]["validation"]["loss"] > 0 and (tmp_path / "t" / "model.pt").exists()


def test_the_loss_takes_a_positions_differences_and_its_mean_apart():
    seen = torch.tensor([[0.4, 0.0], [0.4, 0.0], [0.3, 100.0], [0.1, -100.0]])
    parts = train.judged_parts(torch.tensor([0.5, 0.7, 0.2, 0.2]), torch.tensor([10.0, 30.0, 0.0, 0.0]), seen, 2)
    # Off by 0.1, 0.3 | -0.1, 0.1 in the chance of winning and by 0.1, 0.3 | -1, 1 hundred points.
    assert parts.tolist() == pytest.approx([0.01, 0.505, 0.02, 0.02])
    weights = train.judged_weights(4, parts)
    assert float(parts @ weights) == pytest.approx(1) and (parts * weights).tolist() == pytest.approx([3 / 8, 3 / 8, 1 / 8, 1 / 8])


def test_gain_is_what_the_nets_choice_of_move_is_worth():
    class Second(torch.nn.Module):  # prefers the second move of every four
        def forward(self, squares, tiles, state, base):
            logits = torch.zeros(len(squares), 3)
            logits[1::4, 2] = 1.0
            return logits, base[:, 0] / 100

    recs = np.zeros(8, ft.RECORD_AHEAD)
    recs["ahead_win"] = [0.5, 0.6, 0.4, 0.3, 0.7, 0.2, 0.1, 0.1]
    recs["base_spread"], recs["ahead_spread"] = 7, [7, 7, 7, 7, 8, 6, 7, 7]
    raw = torch.from_numpy(recs.view(np.uint8).reshape(8, -1).copy())
    got = train.evaluate_judged(Second(), raw, torch.zeros(225, dtype=torch.long), 5, 4)  # a batch holds whole positions
    assert got["gain"] == pytest.approx(100 * (0.1 - 0.5) / 2) and got["gain_error"] == pytest.approx(30 / 2 ** 0.5, abs=1e-3)
    assert got["judged"] == 2 and got["left"][1] == got["left"][3] == 1  # its spreads are the static evaluation's


def test_moves_judged_together_train_a_net(shard, tmp_path):
    src, feat, val = tmp_path / "s.tsv", tmp_path / "s.feat", tmp_path / "v.tsv"
    run(LEX, src, 40, 100009, "sample", 3, "candidates", 4, "deals", 4)
    run(LEX, val, 20, 900009, "sample", 3, "candidates", 8, "deals", 4)
    run("features", LEX, src, feat, "after")
    extra = ["--view", "after", "--base", "static", "--deals", "4", "--val", str(val), "--selfplay", BIN, "--words", LEX, "--epochs", "2"]
    a = train_once(src, tmp_path / "a", "--ahead", "1", "--piece", "128", *extra)
    b = train_once(feat, tmp_path / "b", "--ahead", "1", "--piece", "128", *extra)
    assert [e["train_loss"] for e in a["epochs"]] == [e["train_loss"] for e in b["epochs"]]
    assert [e["validation"] for e in a["epochs"]] == [e["validation"] for e in b["epochs"]]
    assert a["config"]["candidates"] == 4 and a["positions"] == {"train": 480, "validation": 480}
    before = a["epochs"][0]  # the static evaluation, on positions of 4 moves and of 8
    assert before["train_loss"] == pytest.approx(1, abs=5e-3) and before["validation"]["loss"] == pytest.approx(1, abs=5e-3)
    assert before["validation"]["left"] == pytest.approx([1] * 4, abs=0.02) and before["validation"]["judged"] == 60
    assert a["epochs"][-1]["train_loss"] < before["train_loss"]

    # A piece holds whole positions, their moves in order and turned alike, and two processes share out all of them.
    s, seen = train.Shard(str(src), "ENABLE", BIN, LEX, "after", 4), []
    for rank in (0, 1):
        for _, raw, turn in train.pieces([s], [None], 64, np.random.default_rng(1), rank, 2):
            recs, turn = np.frombuffer(raw.tobytes(), ft.RECORD_AHEAD).reshape(-1, 4), turn.reshape(-1, 4)
            assert len(recs) <= 8 and (recs["game"] == recs["game"][:, :1]).all() and (recs["ply"] == recs["ply"][:, :1]).all()
            assert len(turn) == len(recs) and (turn == turn[:, :1]).all()
            seen += [(int(r["game"]), int(r["ply"])) for r in recs[:, 0]]
    lines = [line.split("\t") for line in src.read_text(encoding="utf-8").splitlines()[1:]]
    assert sorted(seen) == [(int(x[0]), int(x[1])) for x in lines] and len(seen) == 120

    for bad, why in ((["--ahead", "0.9"], "--ahead 1"), (["--ahead", "1", "--batch", "62"], "multiple"), (["--ahead", "1", "--deals", "2"], "deals=4")):
        with pytest.raises(SystemExit, match=why):
            train_once(src, tmp_path / "x", *extra, *bad)
    results = tmp_path / "r.tsv"
    run(LEX, results, 4, 900010, "sample", "all")
    with pytest.raises(SystemExit, match="one kind"):
        train_once(src, tmp_path / "x", *extra, "--ahead", "1", "--val", str(results))


def test_a_square_knows_how_likely_a_tile_fits_it():
    squares, tiles = torch.zeros(1, 225, 85), torch.zeros(1, 27, 3)
    tiles[0, 0], tiles[0, 3], tiles[0, 5] = torch.tensor([1.0, 0, 0.1]), torch.tensor([2.0, 0, 0.2]), torch.tensor([0.0, 0, 0.3])  # ?, C, E
    squares[0, 1 * 15 + 2, 33 + 3 - 1] = squares[0, 1 * 15 + 2, 33 + 5 - 1] = 1  # row 1, column 2: C and E fit across
    squares[0, 1 * 15 + 2, 59 + 5 - 1] = 1  # ... and only E down
    lines = train.Net.line_inputs(squares, tiles).view(30, 15, 61)
    assert lines[1, 2, 59:].tolist() == pytest.approx([0.2 + 0.3 + 0.1, 3 / 7])  # row 1: the blank fits too
    assert lines[15 + 2, 1, 59:].tolist() == pytest.approx([0.3 + 0.1, 1 / 7])  # column 2
    assert lines[..., 59:].count_nonzero() == 4 and torch.equal(lines[..., :59], train.Net.line_inputs(squares).view(30, 15, 59))


@pytest.mark.parametrize("extra", [["--stem", "conv"], ["--fit"], ["--see-base"], ["--stem", "conv", "--fit", "--see-base", "--last-lr", "0.01"]])
def test_other_designs_start_as_the_static_evaluation_and_learn(extra, tmp_path):
    src = tmp_path / "s.tsv"
    run(LEX, src, 40, 100009, "sample", 3, "candidates", 4, "deals", 4)
    r = train_once(src, tmp_path / "a", "--view", "after", "--base", "static", "--tokens", "lines", "--deals", "4", "--ahead", "1", "--epochs", "2",
                   "--val", str(src), "--selfplay", BIN, "--words", LEX, *extra)
    assert r["epochs"][0]["train_loss"] == pytest.approx(1, abs=5e-3) and r["epochs"][-1]["validation"]["loss"] < r["epochs"][0]["validation"]["loss"]
    net = train.Net(**train.net_args(r["config"]))
    net.load_state_dict(torch.load(tmp_path / "a" / "model.pt", weights_only=True))
    for bad in (["--tokens", "squares", "--stem", "conv"], ["--base", "none", "--see-base"]):
        with pytest.raises(SystemExit, match="need"):
            train_once(src, tmp_path / "x", "--view", "after", "--base", "static", "--tokens", "lines", "--val", str(src), *bad)


def test_training_goes_on_from_the_weights_of_another_net(shard, tmp_path):
    held = ["--val-fraction", "0.3"]
    first = train_once(shard, tmp_path / "a", "--epochs", "3", *held)
    model = tmp_path / "a" / "model.pt"
    second = train_once(shard, tmp_path / "b", "--epochs", "1", "--init", str(model), "--seed", "8", *held)
    fresh = train_once(shard, tmp_path / "c", "--epochs", "1", "--seed", "8", *held)
    assert second["epochs"][0]["validation"] == first["epochs"][-1]["validation"] != fresh["epochs"][0]["validation"] is not None
    assert second["config"]["init"] == train.sha256(str(model)) and "init" not in fresh["config"]
    with pytest.raises(SystemExit, match="not a net of this shape"):
        train_once(shard, tmp_path / "x", "--width", "48", "--init", str(model))
