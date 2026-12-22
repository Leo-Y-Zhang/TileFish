# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests of tools/nnstudy.py on made-up studies whose right answer is known."""
import json
import os
import sys

import numpy as np
import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import nnstudy  # noqa: E402


def study(net_is_right, n=400, deals=64, seed=3):
    """Positions where the simulation misses part of the truth; the net sees that part, or its opposite, or nothing."""
    rng = np.random.default_rng(seed)
    out = []
    for i in range(n):
        missed = np.append(0.0, rng.normal(0, 0.03, 3))  # what the simulation does not know of each finalist
        post = np.sort(rng.uniform(-0.02, 0, 4))[::-1] - 0.0
        post -= post[0]
        truth = post + missed
        d = net_is_right * missed[:, None] + rng.normal(0, 0.05, (4, deals))
        out.append({"i": i, "bag": 8 + i % 79, "spread": 0, "post": list(post), "d": d.tolist(), "ms": 5.0,
                    "t": list(truth + np.append(0.0, rng.normal(0, 0.01, 3))), "tse": [0.0, 0.01, 0.01, 0.01], "t0": 0.5})
    return out


def rule(s, weight, tau, deals):
    return next(r for r in s["rules"] if (r["weight"], r["tau"], r["deals"]) == (weight, tau, deals))


def test_a_net_that_sees_what_the_simulation_misses_gains_and_its_opposite_loses():
    right, wrong = (nnstudy.summary(study(k), 400, 400) for k in (1, -1))
    assert rule(right, 1.0, 0.0, 64)["ci95"][0] > 0.5  # points of winning chance a move
    assert rule(wrong, 1.0, 0.0, 64)["ci95"][1] < -0.5


def test_the_fit_finds_the_weights_the_study_was_made_with():
    best = nnstudy.summary(study(1, n=1500), 1500, 200)["best weights"]
    assert best["simulation"]["weight"] == pytest.approx(1, abs=0.15)
    assert best["net"]["weight"] == pytest.approx(1, abs=0.15)
    assert nnstudy.summary(study(0), 400, 200)["best weights"]["net"]["ci95"][0] < 0.3


def test_the_spread_of_true_gaps_leaves_out_the_luck_of_the_deals():
    # True gaps are 0.03 apart; with 4 deals a gap's own error is about 0.035, so the raw spread is far larger.
    few = [dict(p, d=np.asarray(p["d"])[:, :4].tolist()) for p in study(1, n=2000)]
    assert nnstudy.spread_of_gaps(few)[1] == pytest.approx(0.03, abs=0.004)


def test_the_rule_is_the_engines():
    # Simulator::look: post + weight * tau^2/(tau^2 + error^2) * (mean gap to the first finalist).
    p = {"post": [0.0, -0.01], "d": [[0.0, 0.0, 0.0, 0.0], [0.01, 0.05, 0.01, 0.05]]}
    gap, err = nnstudy.gaps(p, 4)
    assert gap[1] == pytest.approx(0.03) and err[1] == pytest.approx(0.02 / np.sqrt(3))
    assert nnstudy.choose(p, 0.5, 0.0, 4) == 1  # -0.01 + 0.5 * 0.03 > 0
    assert nnstudy.choose(p, 0.25, 0.0, 4) == 0
    trust = 0.01**2 / (0.01**2 + err[1] ** 2)
    assert 0.5 * trust * 0.03 < 0.01 and nnstudy.choose(p, 0.5, 0.01, 4) == 0


def test_quick_choices_are_set_against_the_best_static_move():
    # The static favourite is the second finalist; the third is 3 points better and the first is 1 better.
    p = {"i": 0, "post": [0.0] * 3, "st": [30.0, 35.0, 20.0], "t": [0.0, -0.01, 0.02], "a": [0.50, 0.49, 0.53],
         "q": {"0.1": 0, "1": 2, "4": -1, "champion:time=1": 1}}
    both = nnstudy.quick([p, dict(p, i=1, q={"0.1": 1, "1": 2, "4": -1, "champion:time=1": 1})], 200)
    rows = {r["choice"]: r["gain"] for r in both}
    assert rows["search 0.1 s"] == 0.5 and rows["search 1 s"] == pytest.approx(3) and "search 4 s" not in rows
    less = {r["choice"]: r["less"]["gain"] for r in both if "less" in r}  # than the study's first choice, position by position
    assert less == {"search 1 s": pytest.approx(2.5), "champion:time=1": pytest.approx(-0.5)}
    assert rows["the study's search"] == pytest.approx(1)
    assert rows["net, first look + 0.0 x equity"] == pytest.approx(3)
    assert rows["net, first look + 0.004 x equity"] == pytest.approx(0)  # 0.62, 0.63 and 0.61


def test_first_looks_are_scored_on_positions_judged_before(tmp_path):
    truth = {"i": 4, "bag": 30, "m": ["8D CAT", "8D ACT", "exch Q"], "st": [30.0, 35.0, 20.0], "t": [0.0, -0.01, 0.02], "q": {"1": 0}}
    looks = {"i": 4, "bag": 30, "m": ["exch Q", "8D CAT", "8D ACT"], "a": [0.53, 0.50, 0.49], "as": [7.0, 9.0, 8.0],  # in another order
             "q": {"champion:time=1": 0, "champion:time=2": 2, "champion:time=3": -1}}
    other = dict(truth, i=5)
    got = nnstudy.judged([looks], [truth, other])
    assert len(got) == 1 and got[0]["a"] == [0.50, 0.49, 0.53] and got[0]["as"] == [9.0, 8.0, 7.0] and got[0]["t"] == truth["t"]
    assert got[0]["q"] == {"champion:time=1": 2, "champion:time=2": 1, "champion:time=3": -1}  # the same moves, by the old order
    assert nnstudy.judged([dict(looks, q={})], [truth])[0]["q"] == {"1": 0}
    rows = {r["choice"]: r["gain"] for r in nnstudy.quick(got + [dict(got[0], i=5)], 200)}
    assert rows["champion:time=1"] == pytest.approx(3) and "the study's search" not in rows  # it did not say what its search liked
    assert rows["net, first look at the spread"] == pytest.approx(1) and rows["net, first look + 0.0 x equity"] == pytest.approx(3)
    with pytest.raises(SystemExit, match="8D ACT"):
        nnstudy.judged([dict(looks, m=["exch Q", "8D CAT", "8D TAC"])], [truth])


def test_a_position_counted_twice_is_refused(tmp_path):
    f = tmp_path / "a.jsonl"
    f.write_text("\n".join(json.dumps(p) for p in study(1, n=2)) + "\n", encoding="utf-8")
    assert len(nnstudy.load([str(f)])[0]) == 2
    with pytest.raises(SystemExit, match="twice"):
        nnstudy.load([str(f), str(f)])
