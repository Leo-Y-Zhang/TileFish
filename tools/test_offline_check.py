# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests for the offline check of the net against the win model (tools/offline_check.py).

Build the generator first (CI does this in selftest.yml), then:
    g++ -O2 -std=c++17 -pthread -Wall -Werror tools/selfplay.cpp -o selfplay
    python3 -m pytest -q tools/test_offline_check.py
SELFPLAY_BIN overrides the path of the binary.  The net here is tiny and barely trained: the
point is that the check measures the right thing and refuses the wrong data.
"""
import json
import math
import os
import subprocess
import sys

import numpy as np
import pytest

pytest.importorskip("torch")

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.environ.get("SELFPLAY_BIN", os.path.join(ROOT, "selfplay"))
LEX, WIN = os.path.join(ROOT, "ENABLE.txt"), os.path.join(ROOT, "ENABLE.win")
sys.path.append(os.path.join(ROOT, "tools"))  # after the standard library: tools/profile.py
import offline_check as oc  # noqa: E402
import train  # noqa: E402


def make_shard(d, games, seed):
    tsv, feat = d / f"s{seed}.tsv", d / f"s{seed}.feat"
    for args in ([LEX, tsv, games, seed, "sample", "all"], ["features", LEX, tsv, feat]):
        r = subprocess.run([BIN] + [str(a) for a in args], capture_output=True, text=True, timeout=900)
        assert r.returncode == 0, r.stdout + r.stderr
    return tsv, feat


def lines(tsv):
    with open(tsv, encoding="utf-8") as f:
        return [line.rstrip("\n").split("\t") for line in f if not line.startswith("#")]


@pytest.fixture(scope="module")
def trained(tmp_path_factory):
    """A tiny net, the shard it was trained on and a held-out one."""
    d = tmp_path_factory.mktemp("offline")
    seen, held = make_shard(d, 12, 100001), make_shard(d, 12, 910001)
    train.main(["--data", str(seen[1]), "--out", str(d / "run"), "--seed", "7", "--layers", "1", "--width", "32",
                "--heads", "4", "--batch", "64", "--threads", "1", "--epochs", "2", "--lr", "0.003"])
    return d / "run", seen, held


def args(run, shard, out):
    return ["--model", str(run / "model.pt"), "--record", str(run / "train.json"), "--shard", str(shard[0]),
            "--features", str(shard[1]), "--win", WIN, "--out", str(out)]


def test_win_model_is_the_files_own_formula():
    a, b = oc.read_win(WIN)
    rows = {}
    with open(WIN, encoding="ascii") as f:
        for line in f:
            if line.strip() and not line.startswith("#"):
                t, x, y = line.split()
                rows[int(t)] = (float(x), float(y))
    assert len(a) == len(b) == len(rows) == max(rows) + 1
    for t, spread in ((1, 0), (7, -30), (40, 25), (93, -120)):
        z = oc.win_logit(a, b, np.array([spread]), np.array([t]))[0]
        assert z == pytest.approx(rows[t][0] + rows[t][1] * spread, rel=1e-6)
    top = max(rows)  # as WinModel::win: more unseen tiles than the table holds use its last row
    ten = np.array([10])
    assert oc.win_logit(a, b, ten, np.array([top + 5]))[0] == oc.win_logit(a, b, ten, np.array([top]))[0]


def test_losses_are_the_log_loss_of_the_expected_score():
    y = np.array([1.0, 0.5, 0.0])
    z = np.array([0.4, -1.2, 2.0])
    p = 1 / (1 + np.exp(-z))
    assert np.allclose(oc.loss_from_logit(y, z), -(y * np.log(p) + (1 - y) * np.log(1 - p)))
    logits = np.array([[0.1, -2.0, 0.7], [1.0, 0.2, -0.3], [-0.5, 0.0, 0.5]])  # loss, draw, win
    q = np.exp(logits) / np.exp(logits).sum(axis=1, keepdims=True)
    e = q[:, 2] + q[:, 1] / 2
    assert np.allclose(oc.loss_from_wdl(y, logits), -(y * np.log(e) + (1 - y) * np.log(1 - e)))
    # Certain and wrong is a large loss, never infinite or undefined.
    assert np.isfinite(oc.loss_from_logit(np.array([0.0]), np.array([500.0]))).all()
    assert np.isfinite(oc.loss_from_wdl(np.array([0.0]), np.array([[-400.0, -300.0, 400.0]]))).all()


def test_verdict_needs_the_whole_interval_below_zero():
    rng = np.random.default_rng(3)
    game = np.repeat(np.arange(400), 5)
    base = rng.exponential(0.5, len(game))
    noise = rng.normal(0, 0.2, len(game))
    better = oc.verdict(base - 0.1 + noise, base, game)
    assert better["passes"] and better["ci95"][1] < 0 and better["difference"] == pytest.approx(-0.1, abs=0.03)
    worse = oc.verdict(base + 0.1 + noise, base, game)
    assert not worse["passes"] and worse["ci95"][0] > 0
    same = oc.verdict(base, base, game)
    assert not same["passes"] and same["difference"] == 0
    # Better on average, but too few games to be sure: does not pass.
    unsure = oc.verdict(base[:60] - 0.01 + noise[:60], base[:60], game[:60])
    assert unsure["ci95"][0] < 0 < unsure["ci95"][1] and not unsure["passes"]
    assert oc.verdict(base - 0.1 + noise, base, game) == better  # a fixed bootstrap seed


def test_interval_resamples_whole_games():
    # Twenty positions of a game that all carry the same difference are one observation, not twenty.
    d = np.random.default_rng(4).normal(-0.02, 0.2, 100)
    one = oc.verdict(d, np.zeros(100), np.arange(100))["ci95"]
    copies = oc.verdict(np.repeat(d, 20), np.zeros(2000), np.repeat(np.arange(100), 20))["ci95"]
    assert copies[1] - copies[0] == pytest.approx(one[1] - one[0], rel=0.1)


def test_check_reports_both_losses(trained, tmp_path):
    run, _, held = trained
    out = tmp_path / "offline.json"
    r = oc.main(args(run, held, out))
    with open(out, encoding="utf-8") as f:
        assert json.load(f) == r
    n = len(lines(held[0]))
    assert r["positions"] == n > 100 and r["games"] == 12
    assert r["difference"] == pytest.approx(r["net_loss"] - r["win_model_loss"], abs=2e-6)
    assert sum(b["positions"] for b in r["by_bag"]) == n
    assert r["seed"] == 910001 and isinstance(r["passes"], bool)


def test_win_model_loss_matches_the_shard_itself(trained, tmp_path):
    """The win model's loss worked out from the shard's text: scores, unseen tiles and result."""
    run, _, held = trained
    a, b = oc.read_win(WIN)
    losses = []
    for _, _, bag, cgp, _, result in lines(held[0]):
        board, racks, scores = cgp.split()[:3]
        unseen = 100 - sum(ch.isalpha() for ch in board) - len(racks.split("/")[0])
        assert unseen >= max(1, int(bag))
        me, opp = (int(s) for s in scores.split("/"))
        p, y = 1 / (1 + math.exp(-(a[unseen] + b[unseen] * (me - opp)))), float(result)
        losses.append(-(y * math.log(p) + (1 - y) * math.log(1 - p)))
    r = oc.main(args(run, held, tmp_path / "o.json"))
    assert r["win_model_loss"] == pytest.approx(sum(losses) / len(losses), abs=1e-5)


def test_training_data_is_refused(trained, tmp_path):
    run, seen, held = trained
    with pytest.raises(SystemExit, match="900000"):  # a training seed
        oc.main(args(run, seen, tmp_path / "o.json"))
    # Held out by its seed, but named in the net's own record.
    with open(run / "train.json", encoding="utf-8") as f:
        rec = json.load(f)
    rec["data"][0]["sha256"] = train.sha256(held[1])
    bad = tmp_path / "run"
    bad.mkdir()
    (bad / "model.pt").write_bytes((run / "model.pt").read_bytes())
    (bad / "train.json").write_text(json.dumps(rec), encoding="utf-8")
    with pytest.raises(SystemExit, match="trained"):
        oc.main(args(bad, held, tmp_path / "o.json"))


def test_shard_and_features_must_belong_together(trained, tmp_path):
    run, seen, held = trained
    with pytest.raises(SystemExit, match="do not match"):
        oc.main(args(run, (held[0], seen[1]), tmp_path / "o.json"))
