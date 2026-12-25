#!/usr/bin/env python3
"""Tests of tools/match_queue.py, the plan of an experiment run (run with pytest)."""
import fnmatch
import json
import os
import re
import shutil
import subprocess
import sys
import textwrap

import pytest

import match_queue as q

WORKFLOW = q.WORKFLOW.read_text(encoding="utf-8")
ACTION = (q.ROOT / ".github/actions/pool-match/action.yml").read_text(encoding="utf-8")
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


def test_every_setting_goes_where_it_belongs():
    env = WORKFLOW.split("    needs: plan\n", 1)[1].split("    env:\n", 1)[1].split("    steps:\n", 1)[0]
    got = dict(re.findall(r"(\w+): \$\{\{ matrix\.part\.(\w+) \}\}", env))
    same = ("a_ref", "b_ref", "a_spec", "a_net", "b_spec", "movetime", "b_movetime", "threads", "pairs", "seed", "shard", "history", "positions")
    assert got == {**{name.upper(): name for name in same}, "LEX": "lexicon", "PREFIX_BAG": "prefix_until_bag"}


def test_no_script_holds_an_expression():
    scripts = 0
    for text in (WORKFLOW, ACTION):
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
    (match(b_ref="macondo@123456789abc", b_spec="simming 2", lexicon="CSW24"), "123456789abc"),
    (match(b_ref="macondo@master", lexicon="CSW24"), "master"),
    (match(b_ref="gnubg@47c8c952c477", lexicon="CSW24"), "gnubg"),
    (match(b_ref="macondo@47c8c952c477"), "ENABLE"),
    (match(name="shard-1"), "shard-1"),
    (match(name="two words"), "two words"),
    (match(name="a@1"), "a@1"),
    (match(name="../up"), "../up"),
    (match(name="$(id)"), "$(id)"),
    (match(name="a;id"), "a;id"),
    (match(name="-rf"), "-rf"),
    (match(name="n" * 101), "100"),
    (match(seed="10x"), "10x"),
    (match(seed="1;id"), "1;id"),
    (match(seed="9" * 5000), "seed must be"),
    (match(a_ref="$(id)"), "$(id)"),
    (match(a_ref="HEAD;id"), "HEAD;id"),
    (match(a_ref="--all"), "--all"),
    (match(a_ref="HEAD..HEAD"), "HEAD..HEAD"),
    (match(b_ref="macondo@47c8c952c477;id", b_spec="simming 2", lexicon="CSW24"), "47c8c952c477;id"),
    (match(b_ref="macondo@47c8c952c477", lexicon="CSW24"), "b_spec"),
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
    (match(a_net="tools"), "tools is no folder in nets/"),
    (match(shards=254), "257"),
    (match(shards=10**8), "100000003"),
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
    ([match("one", 1001), match("One", 1002)], "one"),
    ([], "empty"),
    ({"name": "one"}, "array"),
    ("[{]", "JSON"),
    ("[" * 100000, "JSON"),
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


def test_no_match_takes_the_logs_of_another(tmp_path):
    """The names of the artifacts and the patterns that collect them, as the workflow writes them."""
    names = ["one", "one-1", "on", "1", "0", "one.1", "One-2", "shard", "a+b"]
    parts, matches = plan(tmp_path, [match(n, 1001 + i, shards=11) for i, n in enumerate(names)])
    assert "          name: shard-${{ matrix.part.of }}${{ matrix.part.shard }}\n" in WORKFLOW
    artifacts = {f"shard-{p['of']}{p['shard']}": p["name"] for p in parts}
    assert len(artifacts) == len(parts)
    for kind, rows in (("part", parts), ("match", matches)):
        assert "          logs: shard-${{ matrix.%s.of }}*\n" % kind in WORKFLOW
        for row in rows:
            pattern = f"shard-{row['of']}*"
            assert [artifacts.get(a) for a in [*artifacts, *names] if fnmatch.fnmatchcase(a, pattern)] == [row["name"]] * 11


BASH = shutil.which("bash")


def script(text, start, end):
    return textwrap.dedent(text.split(start, 1)[1].split(end, 1)[0])


def pool(tmp_path, have, missing, name="one"):
    """What the action's script does when the parts `have` of three are in; each has two pairs of two games."""
    (tmp_path / "logs").mkdir()
    for k in have:
        lines = [{"meta": {}}] + [{"pair": 2 * k + i // 2, "sa": 400 + i, "sb": 390, "spent": [1, 1], "moves": [9, 9], "maxt": [1, 1],
                                   "errors": []} for i in range(4)]
        (tmp_path / f"logs/shard-{k}.jsonl").write_text("".join(json.dumps(x) + "\n" for x in lines))
    (tmp_path / "tools").mkdir()
    shutil.copy(q.ROOT / "tools/analyze.py", tmp_path / "tools")
    run = 'python3() { "$PYTHON" "$@"; }\n' + script(ACTION, "      run: |\n", "    - uses:")
    r = subprocess.run([BASH, "-e", "-c", run], cwd=tmp_path, capture_output=True, text=True,
                       env={**os.environ, "PYTHON": sys.executable, "NAME": name, "SHARDS": "3", "MISSING": missing,
                            "GITHUB_STEP_SUMMARY": "summary", "GITHUB_OUTPUT": "output"})
    output, summary, log = [(tmp_path / f).read_text() if (tmp_path / f).exists() else "" for f in ("output", "summary", f"{name}.jsonl")]
    return r, output, summary, sorted(g["pair"] for g in map(json.loads, log.splitlines()) if "pair" in g)


@pytest.mark.parametrize("missing", ["pool", "wait", "fail"])
def test_a_whole_match_is_pooled_once(tmp_path, missing):
    r, output, summary, pairs = pool(tmp_path, [0, 1, 2], missing)
    assert r.returncode == 0 and output == "pooled=true\n" and pairs == [0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5]
    assert "A: 12 games in 6 units" in summary and "not complete" not in summary + r.stdout


def test_a_part_waits_for_the_others(tmp_path):
    r, output, summary, _ = pool(tmp_path, [0, 2], "wait")
    assert r.returncode == 0 and output == summary == "" and "2 of 3 parts" in r.stdout


def test_a_list_leaves_no_pooled_log_that_lacks_a_part(tmp_path):
    r, output, summary, _ = pool(tmp_path, [0, 2], "fail")
    assert r.returncode == 1 and output == "" and "::error::one is not complete: 2 of 3 parts" in r.stdout
    assert "one is not complete: 2 of 3 parts" in summary and "A: 8 games in 4 units" in summary


def test_a_match_without_a_list_is_pooled_as_far_as_it_was_played(tmp_path):
    r, output, summary, pairs = pool(tmp_path, [0, 2], "pool")
    assert r.returncode == 0 and output == "pooled=true\n" and pairs == [0, 0, 1, 1, 4, 4, 5, 5]
    assert "one is not complete: 2 of 3 parts" in summary


def test_the_workflow_says_what_a_missing_part_means():
    assert "      if: steps.pool.outputs.pooled == 'true'\n" in ACTION
    early, last = WORKFLOW.split("uses: ./.github/actions/pool-match\n")[1:]
    assert "          missing: wait\n" in early
    assert "          missing: ${{ inputs.queue && 'fail' || 'pool' }}\n" in last


HOSTILE = "a b;touch pwned $(touch pwned) `touch pwned` "


def test_no_value_is_run_by_a_shell(tmp_path):
    """Without a list nothing checks the values, so the scripts themselves must quote them."""
    r, _, summary, _ = pool(tmp_path, [0, 1, 2], "pool", name=HOSTILE)
    assert r.returncode == 0 and HOSTILE in summary
    stubs = "".join('%s() { printf "%%s\\n" "$@" >> args; }\n' % c for c in ("python3", "git", "g++")) + "nproc() { echo 4; }\n"
    given = dict.fromkeys(("A_REF", "B_REF", "A_SPEC", "B_SPEC", "MOVETIME", "B_MOVETIME", "SEED", "LEX", "POSITIONS"), HOSTILE)
    for name in ("Build Tilefish engines", "Play"):
        run = stubs + script(WORKFLOW, f"      - name: {name}\n        run: |\n", "\n      - ")
        subprocess.run([BASH, "-c", run], cwd=tmp_path, capture_output=True, check=name == "Play",
                       env={**os.environ, **given, "GITHUB_ENV": "env", "THREADS": "1", "SHARD": "1", "PAIRS": "2", "HISTORY": "none",
                            "PREFIX_BAG": ""})
    args = (tmp_path / "args").read_text().splitlines()
    assert args[args.index("--seed") + 1] == args[args.index("--positions") + 1] == HOSTILE
    assert HOSTILE + ":tilefish.cpp" in args and HOSTILE + "^{commit}" in args
    assert not (tmp_path / "pwned").exists()
