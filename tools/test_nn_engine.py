# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests for the engine's neural evaluator (NeuralNet in tilefish.cpp) and tools/export_net.py.

Build the engine and the generator first (CI does this in selftest.yml), then:
    g++ -O2 -std=c++17 -pthread -Wall -Werror tilefish.cpp -o tilefish
    g++ -O2 -std=c++17 -pthread -Wall -Werror tools/selfplay.cpp -o selfplay
    python3 -m pytest -q -s tools/test_nn_engine.py
TILEFISH_BIN and SELFPLAY_BIN override the paths of the binaries.  The nets have random
weights: the point is that the engine gives PyTorch's numbers, with AVX2 and in plain C++, not
that the numbers mean anything.

    python3 tools/test_nn_engine.py DIR

runs no test and writes the same nets to DIR, to time the engine with `nn bench`.
"""
import hashlib
import json
import os
import re
import subprocess
import sys

import numpy as np
import pytest

torch = pytest.importorskip("torch")

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ENGINE = os.environ.get("TILEFISH_BIN", os.path.join(ROOT, "tilefish"))
SELFPLAY = os.environ.get("SELFPLAY_BIN", os.path.join(ROOT, "selfplay"))
LEX = os.path.join(ROOT, "ENABLE.txt")
sys.path.append(os.path.join(ROOT, "tools"))  # after the standard library: tools/profile.py
import export_net  # noqa: E402
import offline_check as oc  # noqa: E402
import features as ft  # noqa: E402
import train  # noqa: E402

NETS = {
    "tiny-squares": dict(tokens="squares", layers=2, width=32, heads=4, ff=4),
    "tiny-lines": dict(tokens="lines", layers=1, width=48, heads=2, ff=6),
    "squares": dict(tokens="squares", layers=6, width=128, heads=8, ff=4),
    "lines": dict(tokens="lines", layers=6, width=256, heads=8, ff=4),
}
SMALL = dict(tokens="fast", layers=0, width=48, heads=0, ff=0, view="after", base="static")
PATHS = {"avx2": {"TILEFISH_NO_SIMD": ""}, "plain": {"TILEFISH_NO_SIMD": "1"}}


def make_net(folder, name):
    """A net with random weights, saved the way train.py saves one and exported: (net, model.pt, train.json, .nn file)."""
    torch.manual_seed(5)
    config = SMALL if name == "fast" else NETS[name]
    net = train.make(config).eval()
    with torch.no_grad():
        for p in net.parameters():  # as after training: no bias is 0, attention is choosy and gelu is off its straight parts
            p.mul_(1.5).add_(0.05 * torch.randn_like(p))
    model, record, out = (os.path.join(str(folder), name + end) for end in (".pt", ".json", ".nn"))
    torch.save(net.state_dict(), model)
    with open(record, "w", encoding="utf-8") as f:
        json.dump({"config": {**config, "lexicon": "ENABLE"}}, f)
    export_net.main(["--model", model, "--record", record, "--out", out])
    return net, model, record, out


def engine(commands, **env):
    """What the engine prints for the commands, line by line."""
    r = subprocess.run([ENGINE, "--quiet", "--threads", "1", "--lexicon", LEX], input="\n".join([*commands, "quit", ""]),
                       capture_output=True, text=True, timeout=900, env={**os.environ, **env})
    lines = r.stdout.splitlines()
    assert r.returncode == 0 and lines[:1] == ["ready"], r.stdout[-2000:] + r.stderr[-2000:]
    return lines[1:]


def has_avx2():
    try:
        with open("/proc/cpuinfo", encoding="utf-8") as f:
            return {"avx2", "fma"} <= set(f.read().split())
    except OSError:
        return False


@pytest.fixture(scope="module")
def nets(tmp_path_factory):
    folder, made = tmp_path_factory.mktemp("nets"), {}

    def get(name):
        if name not in made:
            made[name] = make_net(folder, name)
        return made[name]
    return get


@pytest.fixture(scope="module")
def positions(tmp_path_factory):
    """(CGPs, the network's inputs) of every position of a few new self-play games."""
    d = tmp_path_factory.mktemp("positions")
    tsv, feat = d / "s.tsv", d / "s.feat"
    for args in ([LEX, tsv, 12, 100003, "sample", "all"], ["features", LEX, tsv, feat]):
        r = subprocess.run([SELFPLAY] + [str(a) for a in args], capture_output=True, text=True, timeout=900)
        assert r.returncode == 0, r.stdout + r.stderr
    with open(tsv, encoding="utf-8") as f:
        cgps = [line.split("\t")[3] for line in f if not line.startswith("#")]
    _, premium, recs = ft.read(feat)
    x = ft.tensors(recs, premium)
    assert len(cgps) == len(recs) >= 200
    return cgps, [torch.from_numpy(x[k]) for k in ("squares", "tiles", "state")]


@pytest.mark.parametrize("path", PATHS)
@pytest.mark.parametrize("name", NETS)
def test_the_engine_gives_pytorchs_numbers(name, path, nets, positions):
    if path == "avx2" and not has_avx2():
        pytest.skip("this processor has no AVX2")
    net, _, _, file = nets(name)
    cgps, inputs = positions
    with torch.no_grad():
        parts = [net(*x) for x in zip(*(t.split(64) for t in inputs))]
    want = torch.softmax(torch.cat([logits for logits, _ in parts]).double(), 1).numpy()
    want_spread = torch.cat([spread for _, spread in parts]).double().numpy() * train.SPREAD_SCALE
    # The answers depend on the position, so a net that ignored it could not pass.
    assert want.std(axis=0).max() > 0.01 and want_spread.std() > 1

    commands = [c for cgp in cgps for c in ("position cgp " + cgp, "nn eval")]
    loaded, *evals, bench = engine(["nn load " + file, *commands, "nn bench 1"], **PATHS[path])
    assert not loaded.startswith("error") and len(evals) == len(cgps), (loaded, evals[:1])
    got = [json.loads(line) for line in evals]
    assert all(list(g) == ["p_win", "p_draw", "p_loss", "score", "spread"] for g in got)
    p = np.array([[g["p_loss"], g["p_draw"], g["p_win"]] for g in got])
    off, off_spread = np.abs(p - want).max(), np.abs(np.array([g["spread"] for g in got]) - want_spread).max()
    print(f"\n{name}, {path}: {len(got)} positions, off by at most {off:.1e} in a probability and {off_spread:.4f} points")
    assert off <= 1e-4 and off_spread <= 0.05
    assert np.allclose([g["score"] for g in got], p[:, 2] + p[:, 1] / 2, atol=1e-6)
    assert " ms a pass" in bench and bench.split()[-1] == path, bench


@pytest.mark.parametrize("kind,base,path", [("tiny-lines", "none", "avx2"), ("tiny-lines", "static", "avx2"),
                                            ("fast", "static", "avx2"), ("fast", "static", "plain")])
def test_a_net_of_the_view_after_judges_moves(kind, base, path, nets, tmp_path):
    if path == "avx2" and not has_avx2():
        pytest.skip("this processor has no AVX2")
    net, model, record, _ = nets(kind)
    plain = nets("tiny-lines")[3]
    with open(record, encoding="utf-8") as f:
        config = {**json.load(f)["config"], "view": "after", "base": base}
    weights, net = net.state_dict(), train.make(train.net_args(config)).eval()
    net.load_state_dict(weights)
    (tmp_path / "after.json").write_text(json.dumps({"config": config}), encoding="utf-8")
    file, tsv, feat = tmp_path / "after.nn", tmp_path / "s.tsv", tmp_path / "s.feat"
    head = export_net.main(["--model", model, "--record", str(tmp_path / "after.json"), "--out", str(file)])
    assert " view=after " in head and (" base=static " in head) == (base == "static")
    for args in ([LEX, tsv, 12, 100004, "sample", "all"], ["features", LEX, tsv, feat, "after"]):
        r = subprocess.run([SELFPLAY] + [str(a) for a in args], capture_output=True, text=True, timeout=900)
        assert r.returncode == 0, r.stdout + r.stderr
    with open(tsv, encoding="utf-8") as f:
        cgps = [c[3] for c in (line.split("\t") for line in f if not line.startswith("#")) if int(c[1]) >= 4]
    _, premium, recs = ft.read(feat)
    x = ft.tensors(recs, premium)
    with torch.no_grad():
        start = torch.from_numpy(np.stack([recs["base_spread"], recs["base_logit"]], 1))
        logits, spread = net(*(torch.from_numpy(x[k]) for k in ("squares", "tiles", "state")), start)
        want = torch.softmax(logits.double(), 1).numpy()
    loaded, *got = engine([f"nn load {file}", *(c for cgp in cgps for c in (f"position cgp {cgp}", "nn moves 1"))], **PATHS[path])
    assert "after a move" in loaded and len(got) == len(cgps) == len(recs) >= 150, (loaded, len(got), len(recs))
    assert loaded.endswith(path) and ("small" in loaded) == (kind == "fast"), loaded
    got = [json.loads(line) for line in got]
    p = np.array([[g["p_loss"], g["p_draw"], g["p_win"]] for g in got])
    assert want.std(axis=0).max() > 0.01 and np.abs(p - want).max() <= 1e-4
    assert np.abs(np.array([g["spread"] for g in got]) - spread.numpy() * train.SPREAD_SCALE).max() <= 0.05
    # The win model it is set against in the offline check: the engine's own sum and the check's.
    a, b = oc.read_win(LEX.replace(".txt", ".win"))
    model = 1 / (1 + np.exp(-oc.after_logit(a, b, oc.read_leaves(LEX.replace(".txt", ".leaves")), recs)))
    going = (recs["bag"] > 0) | (recs["rack"].sum(axis=1) > 0)  # where the move ended the game the engine knows the winner
    assert np.abs(np.array([g["win_model"] for g in got]) - model)[going].max() <= 1e-4 and model.std() > 0.1
    # Each kind of net answers only its own question.
    assert "nn moves" in engine([f"nn load {file}", f"position cgp {cgps[0]}", "nn eval"])[1]
    assert "nn eval" in engine([f"nn load {plain}", f"position cgp {cgps[0]}", "nn moves"])[1]


def test_a_net_judges_the_look_ahead_of_the_training_positions(nets, tmp_path):
    """A net that always expects 10 points more for the player who has just moved, who after two more turns is again the
    one whose move is judged: every spread seen is 10 points more, every chance of winning what it was."""
    net, model, record, any_net = nets("fast")
    weights = {k: v.clone() for k, v in net.state_dict().items()}
    for k in weights:
        if not k.endswith("_scale"):
            weights[k].zero_()
    weights["wdl.bias"][1], weights["spread.bias"][0] = -60, 10 / train.SPREAD_SCALE
    torch.save(weights, tmp_path / "ten.pt")
    export_net.main(["--model", str(tmp_path / "ten.pt"), "--record", record, "--out", str(tmp_path / "ten.nn")])

    def judged(name, *more):
        r = subprocess.run([SELFPLAY, LEX, str(tmp_path / name), "6", "100005", "sample", "all", "candidates", "3", "deals", "2", *more],
                           capture_output=True, text=True, timeout=900)
        assert r.returncode == 0, r.stdout + r.stderr
        head, *lines = (tmp_path / name).read_text(encoding="utf-8").splitlines()
        moves = [[m.split("|") for m in line.split("\t")[6].split(";")] for line in lines]
        bags = [int(line.split("\t")[2]) for line in lines]
        early = [m for bag, ms in zip(bags, moves) if bag > 21 for m in ms]  # no game ends within two turns
        return head, [m[0] for m in early], np.array([[float(m[1]), float(m[2])] for m in early])
    head, moves, plain = judged("plain.tsv")
    head_ten, moves_ten, ten = judged("ten.tsv", "net", str(tmp_path / "ten.nn"))
    _, _, other = judged("other.tsv", "net", any_net)
    assert moves == moves_ten and len(moves) > 100
    assert " net=" not in head and head_ten == head + " net=" + hashlib.sha256((tmp_path / "ten.pt").read_bytes()).hexdigest()
    assert np.abs(ten[:, 1] - plain[:, 1] - 10).max() < 1e-3 and np.abs(ten[:, 0] - plain[:, 0]).max() < 1e-5
    assert np.abs(other[:, 0] - plain[:, 0]).max() > 0.01
    r = subprocess.run([SELFPLAY, "features", LEX, str(tmp_path / "ten.tsv"), str(tmp_path / "ten.feat"), "after"], capture_output=True, text=True)
    assert r.returncode == 0 and ft.read(tmp_path / "ten.feat")[0]["net"] == head_ten.split("net=")[1], r.stderr
    with pytest.raises(SystemExit, match="same net"):
        train.main(["--data", str(tmp_path / "ten.tsv"), "--val", str(tmp_path / "plain.tsv"), "--selfplay", SELFPLAY, "--words", LEX, "--out",
                    str(tmp_path / "no"), "--view", "after", "--base", "static", "--deals", "2", "--ahead", "1", "--tokens", "fast", "--batch", "48"])


def test_the_header_names_the_net(nets):
    _, model, _, file = nets("tiny-lines")
    with open(file, "rb") as f:
        head = f.readline().decode("ascii")
    assert head == ("tilefish-nn v1 tokens=lines layers=1 width=48 heads=2 ff=6 lexicon=ENABLE sha256="
                    + train.sha256(model) + "\n")


def test_the_engine_refuses_a_file_that_is_not_a_whole_net(nets, tmp_path):
    good = nets("tiny-lines")[3]
    with open(good, "rb") as f:
        data = f.read()
    head, body = data[:data.index(b"\n") + 1], data[data.index(b"\n") + 1:]
    with open(nets("tiny-lines")[1], "rb") as f:
        model = f.read()
    with open(os.path.join(ROOT, "ENABLE.win"), "rb") as f:
        win = f.read()
    bad = {
        "one weight short": data[:-4], "one byte short": data[:-1], "one weight too many": data + body[:4],
        "a header alone": head, "half a header": head[:30], "empty": b"", "a win model": win, "a PyTorch file": model,
        "another version": data.replace(b" v1 ", b" v2 ", 1), "another form": data.replace(b"=lines ", b"=squares ", 1),
        "an unknown form": data.replace(b"=lines ", b"=diagonals ", 1), "another width": data.replace(b"width=48", b"width=64", 1),
        "a huge width": data.replace(b"width=48", b"width=1000000000", 1), "no width": data.replace(b" width=48", b"", 1),
        "no layers": data.replace(b"layers=1", b"layers=0", 1), "heads that do not fit": data.replace(b"heads=2", b"heads=5", 1),
        "a weight that is not a number": head + body[:-4] + b"\0\0\xc0\x7f",
    }
    files = []
    for i, content in enumerate(bad.values()):
        files.append(str(tmp_path / f"{i}.nn"))
        with open(files[-1], "wb") as f:
            f.write(content)
    refused = engine([c for file in [*files, str(tmp_path / "missing.nn")] for c in ("nn load " + file, "nn eval")])
    assert len(refused) == 2 * len(files) + 2
    for name, (load, evaluated) in zip([*bad, "missing"], zip(refused[::2], refused[1::2])):
        assert load.startswith("error: ") and "p_win" not in evaluated, (name, load, evaluated)
    # A file that is refused leaves the net that was there.
    _, before, load, after = engine(["position cgp " + "/".join(["15"] * 15) + " AEINRST/ 0/0 0", "nn load " + good, "nn eval",
                                     "nn load " + files[0], "nn eval"])
    assert load.startswith("error: ") and before == after and "p_win" in before


def test_export_refuses_weights_that_do_not_match_the_record(nets, tmp_path):
    _, model, _, _ = nets("tiny-lines")
    for key, value in (("width", 32), ("layers", 2), ("ff", 4), ("tokens", "squares"), ("lexicon", "two words")):
        record, out = tmp_path / "train.json", tmp_path / "net.nn"
        record.write_text(json.dumps({"config": {**NETS["tiny-lines"], "lexicon": "ENABLE", key: value}}), encoding="utf-8")
        with pytest.raises(SystemExit):
            export_net.main(["--model", model, "--record", str(record), "--out", str(out)])
        assert not out.exists(), key


if __name__ == "__main__":
    os.makedirs(sys.argv[1], exist_ok=True)
    for net_name in NETS:
        make_net(sys.argv[1], net_name)


def test_the_search_asks_the_net_about_its_finalists(nets):
    _, _, _, file = nets("tiny-lines")
    cgp = "15/15/15/15/15/15/15/7CAT5/15/15/15/15/15/15/15 EIOURST/ 0/10 0"

    def telemetry(*setup):
        out = engine([*setup, f"position cgp {cgp}", "go movetime 600"])
        return next(line for line in out if '"phase"' in line)
    seen = telemetry(f"nn load {file}", "player champion:nnblend=0.5,nnmargin=0.3")
    look = json.loads(re.search(r'"nn":(\{[^{}]*\})', seen).group(1))
    assert look["w"] == 0.5 and look["k"] >= 2 and look["passes"] >= look["deals"] > 0
    assert len(look["gap"]) == len(look["err"]) == len(look["shift"]) == look["k"]
    assert '"nn":' not in telemetry(f"nn load {file}", "player champion")  # only on request
    refused = engine(["player champion:nnblend=0.5"])  # never quietly without a net
    assert any("nnblend needs a net" in line for line in refused)


def test_the_search_asks_the_net_before_the_first_deal(nets, tmp_path):
    _, model, record, before = nets("tiny-lines")
    with open(record, encoding="utf-8") as f:
        config = {**json.load(f)["config"], "view": "after", "base": "static"}
    (tmp_path / "after.json").write_text(json.dumps({"config": config}), encoding="utf-8")
    after = tmp_path / "after.nn"
    export_net.main(["--model", model, "--record", str(tmp_path / "after.json"), "--out", str(after)])
    cgp = "15/15/15/15/15/15/15/7CAT5/15/15/15/15/15/15/15 EIOURST/ 0/10 0"

    def go(*setup):
        out = engine([*setup, f"position cgp {cgp}", "go movetime 400"])
        return next(line for line in out if '"phase"' in line)
    seen = go(f"nn load {after}", "player champion:nnprior=0.5,nnptau=40,halve=1")  # few are left out before the first deal
    look = json.loads(re.search(r'"nnp":(\{[^{}]*\})', seen).group(1))
    assert look["w"] == 0.5 and 2 <= look["k"] <= 30 and look["t"] < 0.4 and '"tau":40,' in seen
    alloc = json.loads(re.search(r'"alloc":(\[[^\]]*\])', seen).group(1))
    assert len(alloc) == look["k"] and len(set(alloc)) >= 3  # rounds: not all candidates get the same deals
    assert '"nnp":' not in go(f"nn load {after}", "player champion")  # only on request
    assert any("nnprior needs a net" in line for line in engine(["player champion:nnprior=1"]))
    assert any("after a move" in line for line in engine([f"nn load {before}", "player champion:nnprior=1"]) if "error" in line)
