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
