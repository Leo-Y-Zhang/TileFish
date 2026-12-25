#!/usr/bin/env python3
"""Tests of tools/match_queue.py, the plan of an experiment run (run with pytest)."""
import fnmatch
import inspect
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
REPORT = (q.ROOT / ".github/workflows/report.yml").read_text(encoding="utf-8")
HEAD = q.commit_of("HEAD")
OPPONENT_HAS = q.opponent_has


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
    assert matches == [{"name": "screen of mine", "of": "", "shards": 3, "pairs": "20"}]


def test_a_single_match_fits_into_one_run():
    assert len(q.plan({**q.defaults(), "shards": "255"})[0]) == 255
    with pytest.raises(SystemExit) as e:
        q.plan({**q.defaults(), "shards": "256"})
    assert "257 jobs, and GitHub allows 256" in str(e.value)


def test_a_list_is_worked_off_in_its_order(tmp_path):
    parts, matches = plan(tmp_path, [match("b", 1002, shards=2, movetime=300, lexicon="CSW24", b_ref="macondo@47c8c952c477",
                                           b_spec="simming 2 15 leaves=0"), match("a-1", "1001", shards="3")])
    assert [(p["of"], p["shard"]) for p in parts] == [("b@", 0), ("b@", 1), ("a-1@", 0), ("a-1@", 1), ("a-1@", 2)]
    assert matches == [{"name": "b", "of": "b@", "shards": 2, "pairs": "20"}, {"name": "a-1", "of": "a-1@", "shards": 3, "pairs": "20"}]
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
    ({"name": "one", "seed": 1001}, "a_ref is missing"),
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
    (match(pairs=0), "pairs"),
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


@pytest.mark.parametrize("key", sorted(set(q.defaults()) - set(q.RUN_ONLY)))
def test_no_setting_may_stand_beside_a_list(tmp_path, key):
    with pytest.raises(SystemExit) as e:
        plan(tmp_path, [match()], **{key: "7"})
    assert key + " was given beside the list" in str(e.value)


def test_what_stands_beside_a_list_stops_the_run(tmp_path):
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


def test_every_position_is_there_before_the_first_game(tmp_path):
    (tmp_path / "starts").write_text("x\n" * 6)
    few = {"positions": str(tmp_path / "starts"), "shards": 2}
    assert len(plan(tmp_path, [match(**few, pairs=3)])[0]) == 2
    (tmp_path / "starts").write_text("x\n" * 5)
    with pytest.raises(SystemExit) as e:
        plan(tmp_path, [match(**few, pairs=3)])
    assert "holds 5 positions, 6 are needed" in str(e.value)


@pytest.fixture
def repo(tmp_path, monkeypatch):
    """A repository of two commits, checked out as GitHub does: the second has a net, "side" is a branch of the server only."""
    d = tmp_path / "repo"
    (d / "nets/A").mkdir(parents=True)

    def git(*args):
        return subprocess.run(["git", "-C", str(d), "-c", "user.name=t", "-c", "user.email=t@example.invalid", "-c", "core.hooksPath=none", *args],
                              capture_output=True, text=True, check=True).stdout.strip()
    git("init", "-q")
    git("commit", "-q", "--allow-empty", "-m", "one")
    first = git("rev-parse", "HEAD")
    (d / "nets/A/model.pt").write_text("x")
    git("add", ".")
    git("commit", "-q", "-m", "two")
    git("update-ref", "refs/remotes/origin/side", first)
    monkeypatch.setattr(q, "ROOT", d)
    return d, first, git("rev-parse", "HEAD")


def test_the_net_is_looked_up_at_engine_a_s_commit(tmp_path, repo):
    _, first, second = repo
    assert plan(tmp_path, [match(a_ref=second, a_net="nets/A")])
    with pytest.raises(SystemExit) as e:
        plan(tmp_path, [match(a_ref=first, a_net="nets/A")])
    assert "there is no net nets/A" in str(e.value)


def test_a_branch_of_the_server_is_told_from_a_name_that_is_nothing(tmp_path, repo):
    with pytest.raises(SystemExit) as e:
        plan(tmp_path, [match(a_ref="side")])
    assert "a_ref side is a branch, but not the one this run was started on: write its commit, " + repo[1] in str(e.value)


def test_an_opponent_s_commit_is_looked_up(repo, monkeypatch):
    monkeypatch.setitem(q.OPPONENTS, "crab", repo[0].as_uri())
    OPPONENT_HAS.cache_clear()
    assert OPPONENT_HAS("crab", repo[2][:12]) and not OPPONENT_HAS("crab", "123456789abc")


def test_a_mistake_ends_the_plan_s_step(tmp_path, monkeypatch, capsys):
    monkeypatch.setenv("GITHUB_OUTPUT", str(tmp_path / "out"))
    monkeypatch.setenv("INPUTS", json.dumps({**q.defaults(), "queue": "experiments/queue/none.json"}))
    with pytest.raises(SystemExit) as e:
        q.main()
    assert e.value.code == 1 and not (tmp_path / "out").exists()
    assert capsys.readouterr().out.startswith("::error::match list: there is no file experiments/queue/none.json")


INFO = "engine: Tilefish\ncommit: %s (main)\nsetting: champion\ntoolchain: g++ %d, -O3\ncpu: 4 x model %d\nnn bench: %d ms"


def part(k, commit="aaaa", first=None, **other):
    """The log of part k: a header and two pairs of two games."""
    meta = {**{key: "" for key in q.SAME}, "seed": 1001, "movetime": 300, "started": "at %d" % k, "cpus": 4 + k, "first_pair": 2 * k,
            "a_info": INFO % (commit, k, k, k), "b_info": INFO % ("cccc", k, k, k), **other}
    pairs = range(2 * k, 2 * k + 2) if first is None else range(first, first + 2)
    games = [{"pair": pair, "a_first": a_first, "sa": 400 + pair, "sb": 390, "spent": [1, 1], "moves": [9, 9], "maxt": [1, 1], "errors": []}
             for pair in pairs for a_first in (True, False)]
    return [json.dumps(x) for x in ({"meta": meta}, *games)]


def pool(tmp_path, monkeypatch, logs, missing="fail", name="one"):
    """What pooling three parts does: exit code, the action's output, the summary, the pairs of the pooled log's games."""
    (tmp_path / "logs").mkdir()
    for k, lines in logs.items():
        (tmp_path / f"logs/shard-{k}.jsonl").write_text("".join(x + "\n" for x in lines))
    monkeypatch.chdir(tmp_path)
    for key, value in {"NAME": name, "SHARDS": "3", "PAIRS": "2", "MISSING": missing, "GITHUB_STEP_SUMMARY": "summary", "GITHUB_OUTPUT": "output"}.items():
        monkeypatch.setenv(key, value)
    monkeypatch.setattr(sys, "argv", ["match_queue.py", "pool"])
    with pytest.raises(SystemExit) as e:
        q.main()
    output, summary, log = [(tmp_path / f).read_text() if (tmp_path / f).exists() else "" for f in ("output", "summary", f"{name}.jsonl")]
    return e.value.code, output, summary, [g["pair"] for g in map(json.loads, log.splitlines()) if "pair" in g]


@pytest.mark.parametrize("missing", ["pool", "wait", "fail"])
def test_a_whole_match_is_pooled_once(tmp_path, monkeypatch, missing):
    # What "shard-*" also collects in a second attempt, the pooled log of a match called shard-one, is no part.
    code, output, summary, pairs = pool(tmp_path, monkeypatch, {0: part(0), 1: part(1), 2: part(2), "one": part(0)}, missing)
    assert code == 0 and output == "pooled=true\n" and pairs == [0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5]
    assert summary.startswith("## one\n```\n") and "A: 12 games in 6 units" in summary and "not complete" not in summary


def test_a_part_waits_for_the_others(tmp_path, monkeypatch, capsys):
    assert pool(tmp_path, monkeypatch, {0: part(0), 2: part(2)}, "wait") == (0, "", "", [])
    assert "one: 2 of 3 parts are in" in capsys.readouterr().out


def test_a_list_leaves_no_pooled_log_that_lacks_a_part(tmp_path, monkeypatch, capsys):
    code, output, summary, _ = pool(tmp_path, monkeypatch, {0: part(0), 2: part(2)})
    assert code == 1 and output == "" and "::error::one is not complete: 2 of 3 parts" in capsys.readouterr().out
    assert "one is not complete: 2 of 3 parts" in summary and "A: 8 games in 4 units" in summary


def test_a_match_without_a_list_is_pooled_as_far_as_it_was_played(tmp_path, monkeypatch):
    code, output, summary, pairs = pool(tmp_path, monkeypatch, {0: part(0), 2: part(2)}, "pool")
    assert code == 0 and output == "pooled=true\n" and pairs == [0, 0, 1, 1, 4, 4, 5, 5]
    assert "one is not complete: 2 of 3 parts" in summary


@pytest.mark.parametrize("missing", ["pool", "wait", "fail"])
@pytest.mark.parametrize("wrong, says", [
    ({2: part(2, commit="bbbb")}, "part 2 has another commit of engine A than part 0 (bbbb (main), not aaaa (main))"),
    ({2: part(2, seed=1002)}, "part 2 has another seed than part 0 (1002, not 1001)"),
    ({1: part(1, movetime=100)}, "part 1 has another movetime than part 0"),
    ({1: part(1, b_init="player static")}, "part 1 has another b_init than part 0"),
    ({1: part(1, lexicon_sha256="0")}, "part 1 has another lexicon_sha256 than part 0"),
    ({1: part(1, b_info="engine: Tilefish")}, "part 1 has another commit of engine B than part 0"),
    ({2: part(2, first=2)}, "part 2 does not hold both games of each of its 2 pairs once"),
    ({2: part(2)[:-1]}, "part 2 does not hold both games"),
    ({2: part(2) + part(2)[-1:]}, "part 2 does not hold both games"),
    ({2: part(2) + part(2)[:1]}, "the log of part 2 is damaged"),
    ({2: part(2)[1:]}, "the log of part 2 is damaged"),
    ({2: [*part(2)[:-1], part(2)[-1][:20]]}, "the log of part 2 is damaged"),
    ({3: part(3)}, "there are more parts than the match has"),
])
def test_what_is_not_one_match_is_never_pooled(tmp_path, monkeypatch, capsys, wrong, says, missing):
    code, output, summary, pairs = pool(tmp_path, monkeypatch, {**{k: part(k) for k in range(3)}, **wrong}, missing)
    assert code == 1 and output == "" and pairs == []
    assert f"**one has no pooled log: {says}" in summary and f"::error::one has no pooled log: {says}" in capsys.readouterr().out


def test_no_part_is_no_match(tmp_path, monkeypatch):
    code, output, summary, _ = pool(tmp_path, monkeypatch, {}, "pool")
    assert code == 1 and output == "" and "no part is in" in summary


def test_every_field_of_a_log_s_header_is_compared_or_known_to_differ():
    import referee
    source = inspect.getsource(referee.run_meta).split("return dict(", 1)[1]
    differs = {"started", "first_pair", "parallel", "python", "os", "cpus"}  # the machine, the clock and the part's place
    assert set(re.findall(r"\b(\w+)=(?!=)", source)) == set(q.SAME) | differs | {"a_info", "b_info"}


def test_the_action_hands_everything_on():
    assert ("        path: logs\n        pattern: ${{ inputs.logs }}\n        merge-multiple: true\n    - id: pool\n") in ACTION
    env = ACTION.split("      env:\n", 1)[1].split("      run: python3 tools/match_queue.py pool\n", 1)[0]
    assert env == "".join("        %s: ${{ inputs.%s }}\n" % (k.upper(), k) for k in ("name", "shards", "pairs", "missing"))
    assert re.search(r"    - uses: actions/upload-artifact@\w+ # v[\d.]+\n      if: steps\.pool\.outputs\.pooled == 'true'\n      with:\n"
                     r"        name: \$\{\{ inputs\.name \}\}\n        path: \$\{\{ inputs\.name \}\}\.jsonl\n        overwrite: true ", ACTION)


def test_a_part_is_kept_only_if_it_was_played_to_the_end():
    """Its upload follows the step Play and has no condition of its own, so a failed Play leaves no log."""
    assert re.search(r'--log "shard-\$SHARD\.jsonl"\n      - uses: actions/upload-artifact@\w+ # v[\d.]+\n        with:\n'
                     r"          name: shard-\$\{\{ matrix\.part\.of \}\}\$\{\{ matrix\.part\.shard \}\}\n"
                     r"          path: shard-\$\{\{ matrix\.part\.shard \}\}\.jsonl\n          overwrite: true ", WORKFLOW)


def test_the_workflow_pools_early_and_at_the_end():
    early, last = [block.split("\n  summary:")[0] for block in WORKFLOW.split("uses: ./.github/actions/pool-match\n        with:\n")[1:]]
    given = "          name: ${{ matrix.%s.name }}\n          logs: shard-${{ matrix.%s.of }}*\n" \
            "          shards: ${{ matrix.%s.shards }}\n          pairs: ${{ matrix.%s.pairs }}\n"
    assert early == given.replace("%s", "part") + "          missing: wait"
    assert last == given.replace("%s", "match") + "          missing: ${{ inputs.queue && 'fail' || 'pool' }}\n"
    assert "        if: inputs.queue != ''\n        continue-on-error: true " in WORKFLOW
    assert "    needs: [plan, match]\n    if: always() && needs.plan.result == 'success'\n" in WORKFLOW


BASH = shutil.which("bash")


def script(text, start, end):
    return textwrap.dedent(text.split(start, 1)[1].split(end, 1)[0])


def play(tmp_path, **env):
    """The scripts "Build Tilefish engines" and "Play" with programs that only write down what they are given."""
    stubs = "".join('%s() { printf "%%s\\n" "$@" | tee -a args; }\n' % c for c in ("python3", "git", "g++")) + "nproc() { echo 4; }\n"
    given = {**dict.fromkeys(("A_CMD", "B_CMD", "A_INIT", "B_INIT", "POSITIONS", "PREFIX_BAG", "LEX", "WORDS", "LEXFILE"), ""), "GITHUB_ENV": "env",
             "THREADS": "1", "SHARD": "1", "PAIRS": "2", "HISTORY": "none", **env}
    for name in ("Build Tilefish engines", "Play"):
        run = stubs + script(WORKFLOW, f"      - name: {name}\n        run: |\n", "\n      - ")
        subprocess.run([BASH, "-c", run], cwd=tmp_path, capture_output=True, check=name == "Play", env={**os.environ, **given})
    args = (tmp_path / "args").read_text().splitlines()
    return args, dict(zip(args, args[1:]))


def test_each_engine_gets_its_own_build_setting_and_time(tmp_path):
    _, args = play(tmp_path, A_REF="refa", B_REF="refb", A_SPEC="speca", B_SPEC="specb", MOVETIME="300", B_MOVETIME="700", SEED="41",
                   SHARD="3", PAIRS="50")
    assert "refa:tilefish.cpp" in (tmp_path / "tf_a.cpp").read_text() and "refb:tilefish.cpp" in (tmp_path / "tf_b.cpp").read_text()
    env = (tmp_path / "env").read_text()
    assert "A_CMD=proto:./tf_a " in env and "A_INIT=player speca\n" in env and "B_CMD=proto:./tf_b " in env and "B_INIT=player specb\n" in env
    assert [args[k] for k in ("--movetime", "--b-movetime", "--seed", "--games", "--first-pair")] == ["300", "700", "41", "50", "150"]


def report(tmp_path, names, failing=False, run_ended="success", jobs=("success", "success")):
    """How far report.yml gets with a run whose artifacts have these names: its output, with GitHub's answers made up."""
    run = script(REPORT, "        run: |\n", "          test -s ")
    stub = """gh() {
  case "$*" in
    *artifacts*) %s; case "$*" in *--paginate*) cat names ;; *) head -n 2 names ;; esac ;;
    *jobs*) case "$*" in *--paginate*) cat jobs ;; *) head -n 1 jobs ;; esac ;;
    "run download"*) echo POOLS ;;
    *) echo %s ;;
  esac
}
""" % ("echo '{}'; return 1" if failing else ":", run_ended)
    (tmp_path / "jobs").write_bytes("".join(j + "\n" for j in jobs).encode())
    (tmp_path / "names").write_text("".join(n + "\n" for n in names))
    r = subprocess.run([BASH, "-e", "-c", stub + run], cwd=tmp_path, capture_output=True, text=True,
                       env={**os.environ, "GITHUB_REPOSITORY": "o/r", "RUN": "1", "RUNNER_TEMP": "."})
    return r.returncode, r.stdout


def test_a_list_is_never_recorded_as_one_match(tmp_path):
    code, said = report(tmp_path, ["two", "one", "shard-two@1", "shard-one@0"])  # GitHub's first page shows two of them here
    assert code == 0 and "a list of matches; recorded by hand" in said and "POOLS" not in said
    code, said = report(tmp_path, ["one", "shard-0"], failing=True)
    assert code != 0 and "POOLS" not in said
    code, said = report(tmp_path, ["shard-1", "shard-0", "one"])
    assert "name 'one', conclusion success" in said and "POOLS" in said
    code, said = report(tmp_path, ["shard-0"])
    assert code == 0 and "nothing to record" in said and "POOLS" not in said


def test_a_failed_part_on_a_later_page_of_the_jobs_counts(tmp_path):
    code, said = report(tmp_path, ["shard-1", "shard-0", "one"], run_ended="failure", jobs=("success", "failure"))
    assert "name 'one', conclusion failure" in said
    code, said = report(tmp_path, ["shard-1", "shard-0", "one"], run_ended="failure")
    assert "name 'one', conclusion success" in said


HOSTILE = "a b;touch pwned $(touch pwned) `touch pwned` "


def test_no_value_is_run_by_a_shell(tmp_path, monkeypatch):
    """Without a list nothing checks the values, so the scripts themselves must quote them."""
    args, after = play(tmp_path, **dict.fromkeys(("A_REF", "B_REF", "A_SPEC", "B_SPEC", "MOVETIME", "B_MOVETIME", "SEED", "LEX", "POSITIONS"), HOSTILE))
    assert after["--seed"] == after["--positions"] == HOSTILE
    assert HOSTILE + ":tilefish.cpp" in args and HOSTILE + "^{commit}" in args
    code, _, summary, _ = pool(tmp_path, monkeypatch, {k: part(k) for k in range(3)}, name=HOSTILE)
    assert code == 0 and HOSTILE in summary
    assert not (tmp_path / "pwned").exists()
