#!/usr/bin/env python3
"""Tests of tools/match_queue.py, the plan of an experiment run (run with pytest)."""
import json
import re

import pytest

import match_queue as q

WORKFLOW = q.WORKFLOW.read_text(encoding="utf-8")
HEAD = q.commit_of("HEAD")


@pytest.fixture(autouse=True)
def opponents(monkeypatch):
    """No network: every opponent has the commit 47c8c952c477 and no other."""
    monkeypatch.setattr(q, "opponent_has", lambda name, commit: commit == "47c8c952c477")


def plan(tmp_path, entries, **inputs):
    path = tmp_path / "list.json"
    path.write_text(entries if isinstance(entries, str) else json.dumps(entries), encoding="utf-8")
    return q.plan({**q.defaults(), "queue": str(path), **inputs})


def match(name="one", seed=1001, **more):
    return {"name": name, "seed": seed, "a_ref": "HEAD", "b_ref": "HEAD", **more}


def test_every_input_of_the_workflow_has_its_default_read():
    block = WORKFLOW.split("    inputs:\n", 1)[1].split("permissions:", 1)[0]
    names = [line.split(":")[0].strip() for line in block.splitlines()]
    assert list(q.defaults()) == names and {"name", "a_ref", "seed", "positions", "queue"} <= set(names)
    assert q.defaults()["movetime"] == "5000"


def test_the_workflow_takes_every_setting_from_the_plan():
    jobs = WORKFLOW.split("\njobs:\n", 1)[1]
    assert set(re.findall(r"\binputs\.(\w+)", jobs)) == set(q.RUN_ONLY)
    used = set(re.findall(r"matrix\.part\.(\w+)", jobs))
    assert used == (set(q.defaults()) - set(q.RUN_ONLY)) | {"of", "shard"}
    for name, url in q.OPPONENTS.items():
        assert f"startsWith(matrix.part.b_ref, '{name}@')" in jobs and f"git clone -q {url} " in jobs
    assert "|".join(name + "@*" for name in q.OPPONENTS) + ") continue" in jobs


def test_no_script_holds_an_expression():
    action = (q.ROOT / ".github/actions/pool-match/action.yml").read_text(encoding="utf-8")
    scripts = 0
    for text in (WORKFLOW, action):
        inside = None
        for line in text.splitlines():
            indent = len(line) - len(line.lstrip())
            if inside is not None and line.strip() and indent <= inside:
                inside = None
            if re.match(r"\s*(- )?run:", line):
                inside, scripts = indent, scripts + 1
            assert inside is None or "${{" not in line, line
    assert scripts >= 10


def test_a_single_match_is_taken_as_it_is():
    inputs = {**q.defaults(), "name": "screen of mine", "a_ref": "no-such-ref", "shards": "3", "history": "typo"}
    parts, matches = q.plan(inputs)
    settings = {k: v for k, v in inputs.items() if k not in q.RUN_ONLY}
    assert parts == [{**settings, "of": "", "shard": i} for i in range(3)]
    assert matches == [{"name": "screen of mine", "of": "", "shards": 3}]


def test_a_list_is_worked_off_in_its_order(tmp_path):
    parts, matches = plan(tmp_path, [match("b", 1002, shards=2, movetime=300, lexicon="CSW24", b_ref="macondo@47c8c952c477",
                                           b_spec="simming 2 15 leaves=0"), match("a-1", "1001", shards="3")])
    assert [(p["of"], p["shard"]) for p in parts] == [("b@", 0), ("b@", 1), ("a-1@", 0), ("a-1@", 1), ("a-1@", 2)]
    assert matches == [{"name": "b", "of": "b@", "shards": 2}, {"name": "a-1", "of": "a-1@", "shards": 3}]
    # What an entry leaves out is the workflow's default, and numbers become the strings that inputs are ...
    assert parts[0]["movetime"] == "300" and parts[2]["movetime"] == "5000" and parts[2]["seed"] == "1001"
    assert parts[0]["b_ref"] == "macondo@47c8c952c477" and parts[0]["b_spec"] == "simming 2 15 leaves=0"
    # ... and a branch or tag is the commit it named when the run was planned: parts start hours apart.
    assert parts[4]["a_ref"] == parts[4]["b_ref"] == HEAD and re.fullmatch("[0-9a-f]{40}", HEAD)


POSITIONS = "experiments/positions-late-dev.jsonl"


@pytest.mark.parametrize("entry, says", [
    (match(sped=3), "sped"),
    (match(parallel=3), "parallel"),
    (match(queue="x"), "queue"),
    ({"name": "one", "a_ref": "HEAD", "b_ref": "HEAD"}, "seed"),
    ({"seed": 1001, "a_ref": "HEAD", "b_ref": "HEAD"}, "name"),
    (match(a_ref="0" * 40), "0" * 40),
    (match(b_ref="v0.0-none"), "v0.0-none"),
    (match(a_ref="macondo@47c8c952c477", lexicon="CSW24"), "a_ref"),
    (match(b_ref="macondo@123456789abc", lexicon="CSW24"), "123456789abc"),
    (match(b_ref="macondo@master", lexicon="CSW24"), "master"),
    (match(b_ref="gnubg@47c8c952c477", lexicon="CSW24"), "gnubg"),
    (match(b_ref="macondo@47c8c952c477"), "ENABLE"),
    (match(name="shard-1"), "shard-1"),
    (match(name="two words"), "two words"),
    (match(name="a@1"), "a@1"),
    (match(name="../up"), "../up"),
    (match(seed="10x"), "10x"),
    (match(seed=True), "seed"),
    (match(seed=None), "seed"),
    (match(seed=1001.5), "seed"),
    (match(shards=0), "shards"),
    (match(pairs=-1), "pairs"),
    (match(movetime=0), "movetime"),
    (match(a_spec="champion\nLD_PRELOAD=x"), "a_spec"),
    (match(lexicon="CSW21"), "CSW21"),
    (match(history="A"), "history"),
    (match(positions="experiments/none.jsonl"), "none.jsonl"),
    (match(positions=POSITIONS, shards=100, pairs=100000), "10000000"),
    (match(positions=POSITIONS, shards=1, pairs=1, prefix_until_bag=7), "prefix_until_bag"),
    (match(a_net="nets/none"), "nets/none"),
    (match(shards=254), "257"),
    ("one", "object"),
])
def test_a_mistake_in_the_list_stops_the_run(tmp_path, entry, says):
    with pytest.raises(SystemExit) as e:
        plan(tmp_path, [match("right", 1999, shards=1), entry])
    assert says in str(e.value)


@pytest.mark.parametrize("entries, says", [
    ([match("one", 1001), match("two", 1001)], "1001"),
    ([match("one", 1001), match("two", "01001")], "1001"),
    ([match("one", 1001), match("one", 1002)], "one"),
    ([], "empty"),
    ({"name": "one"}, "array"),
    ("[{]", "JSON"),
    ('[{"name": "one", "seed": 1001, "seed": 1002}]', "seed"),
])
def test_a_wrong_list_stops_the_run(tmp_path, entries, says):
    with pytest.raises(SystemExit) as e:
        plan(tmp_path, entries)
    assert says in str(e.value)


def test_what_stands_beside_a_list_stops_the_run(tmp_path):
    with pytest.raises(SystemExit) as e:
        plan(tmp_path, [match()], movetime="300")
    assert "movetime" in str(e.value)
    with pytest.raises(SystemExit) as e:
        plan(tmp_path, [match()], parallel="all")
    assert "parallel" in str(e.value)
    with pytest.raises(SystemExit) as e:
        q.plan({**q.defaults(), "queue": "experiments/queue/none.json"})
    assert "experiments/queue/none.json" in str(e.value)
    assert len(plan(tmp_path, [match(shards=2)], parallel="2")[0]) == 2


def test_inputs_left_empty_are_not_in_what_github_passes(tmp_path):
    # toJSON(inputs) leaves out an input whose value is the empty string (seen in run 51686704442).
    path = tmp_path / "list.json"
    path.write_text(json.dumps([match(shards=2)]), encoding="utf-8")
    full = {**q.defaults(), "queue": str(path)}
    assert q.plan({k: v for k, v in full.items() if v}) == q.plan(full)
    full = {**q.defaults(), "b_spec": ""}
    parts, _ = q.plan({k: v for k, v in full.items() if v})
    assert parts == q.plan(full)[0] and parts[0]["b_spec"] == parts[0]["positions"] == ""


def test_the_largest_list_goes_through(tmp_path):
    parts, matches = plan(tmp_path, [match("one", 1001, shards=100), match("two", 1002, shards=154)])
    assert len(parts) + len(matches) == 256


def test_the_run_gets_the_plan_as_outputs(tmp_path, monkeypatch):
    out = tmp_path / "out"
    monkeypatch.setenv("GITHUB_OUTPUT", str(out))
    monkeypatch.setenv("INPUTS", json.dumps({**q.defaults(), "shards": "2"}))
    q.main()
    got = dict(line.split("=", 1) for line in out.read_text().splitlines())
    assert [p["shard"] for p in json.loads(got["parts"])] == [0, 1]
    assert json.loads(got["matches"])[0]["shards"] == 2
