#!/usr/bin/env python3
"""The jobs of one experiment run: the parts of one match, or of a list of matches in its order.

Used by the plan job of .github/workflows/experiment.yml, which passes the run's inputs as JSON in
INPUTS and reads the outputs `parts` and `matches`.  Without a `queue` the inputs are one match and
are taken as they are.  A queue is a JSON file in the repository, an array of objects with the
workflow's inputs as keys:

    [{"name": "wide-1s", "a_ref": "COMMIT", "b_ref": "v2.1", "movetime": 1000, "shards": 40, "pairs": 500, "seed": 9890},
     {"name": "wide-3s", "a_ref": "COMMIT", "b_ref": "v2.1", "movetime": 3000, "shards": 40, "pairs": 250, "seed": 9891}]

What an entry leaves out is the workflow's default.  A list may be a registration, so it holds
everything about its matches, and anything doubtful in it stops the run before the first game.

"match_queue.py pool" puts the logs of one match's parts together (.github/actions/pool-match), but
only if they are the parts of one match and hold every game of it once.
"""
import collections
import functools
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WORKFLOW = ROOT / ".github/workflows/experiment.yml"
RUN_ONLY = ("queue", "parallel")  # inputs of the run, not of a match
JOBS = 256  # GitHub's limit for the matrix jobs of a run
LEAST = {"movetime": 1, "b_movetime": 0, "threads": 1, "shards": 1, "pairs": 1, "seed": 0, "prefix_until_bag": 0}
CHOICES = {"lexicon": ("ENABLE", "CSW24", "NWL23"), "history": ("none", "a", "b", "both")}
# What the logs of all parts of a match have in common: these fields of the header and these lines of the engines'
# build records.  The rest is the machine's or the clock's.
SAME = ("a", "b", "a_name", "b_name", "a_init", "b_init", "a_history", "b_history", "prefix", "prefix_init", "prefix_until_bag", "positions",
        "positions_sha256", "games", "single", "movetime", "b_movetime", "seed", "lexicon", "lexicon_sha256")
BUILD = ("engine", "commit", "setting", "net", "mode", "player", "bot and plies", "data")
OPPONENTS = {
    "macondo": "https://github.com/domino14/macondo.git",
    "magpie": "https://github.com/jvc56/MAGPIE.git",
    "quackle": "https://github.com/quackle/quackle.git",
    "wolges": "https://github.com/andy-k/wolges.git",
    "crab": "https://github.com/Tomodovodoo/Crab.git",
}


def stop(message):
    raise SystemExit("match list: " + message)


def defaults():
    """The workflow's inputs with their defaults, which are written down there only."""
    text = WORKFLOW.read_text(encoding="utf-8")
    return dict(re.findall(r'^      (\w+): \{ description: ".*", default: "(.*)" \}$', text, re.M))


def git(*args):
    return subprocess.run(["git", "-C", str(ROOT), *args], capture_output=True, text=True)


def commit_of(ref):
    """The full hash of the commit a branch, tag or hash names here, or an empty string."""
    found = git("rev-parse", "--verify", "--quiet", "--end-of-options", ref + "^{commit}").stdout.strip()
    return found if re.fullmatch("[0-9a-f]+", found) else ""  # a range such as A..B gives two lines


@functools.lru_cache(maxsize=None)
def opponent_has(name, commit):
    """Whether the branches and tags of an opponent's repository lead to this commit."""
    with tempfile.TemporaryDirectory() as d:
        subprocess.run(["git", "clone", "-q", "--bare", "--filter=tree:0", OPPONENTS[name], d], check=True)
        return subprocess.run(["git", "-C", d, "cat-file", "-e", commit + "^{commit}"], capture_output=True,
                              env={**os.environ, "GIT_NO_LAZY_FETCH": "1"}).returncode == 0


def no_key_twice(pairs):
    keys = [k for k, _ in pairs]
    for k in keys:
        if keys.count(k) > 1:
            stop('"%s" stands twice in one match' % k)
    return dict(pairs)


def read(path):
    """The entries of a list file."""
    if not (ROOT / path).is_file():
        stop("there is no file %s at this commit" % path)
    try:
        entries = json.loads((ROOT / path).read_text(encoding="utf-8"), object_pairs_hook=no_key_twice)
    except (ValueError, RecursionError) as e:
        stop("%s is not JSON: %s" % (path, e))
    if not isinstance(entries, list):
        stop("%s must hold an array of matches" % path)
    if not entries:
        stop("%s is empty" % path)
    return entries


def check(entry, usual):
    """One match with every input as a string, or the end of the run."""
    if not isinstance(entry, dict):
        stop("%s is not an object" % json.dumps(entry))
    here = "match %s: " % json.dumps(entry.get("name", entry))
    for key in ("name", "seed", "a_ref"):
        if key not in entry:
            stop(here + key + " is missing")
    m = dict(usual)
    for key, value in entry.items():
        if key not in usual:
            stop(here + 'there is no setting "%s"' % key)
        if isinstance(value, bool) or not isinstance(value, (str, int)) or not str(value).isprintable():
            stop(here + "%s must be a number or a string of one line" % key)
        m[key] = str(value)
    if not re.fullmatch(r"(?!shard-)[A-Za-z0-9][A-Za-z0-9._+-]{0,99}", m["name"]):
        stop(here + "the name becomes a file's: at most 100 letters, digits and . _ + - only, and no shard- in front")
    for key, least in LEAST.items():
        if m[key] == usual[key]:
            continue
        if not re.fullmatch("[0-9]{1,9}", m[key]) or int(m[key]) < least:
            stop(here + "%s must be a whole number from %d with at most 9 digits, not %s" % (key, least, m[key]))
        m[key] = str(int(m[key]))
    for key, choices in CHOICES.items():
        if m[key] not in choices:
            stop(here + "%s must be one of %s, not %s" % (key, ", ".join(choices), m[key]))
    engine, at, commit = m["b_ref"].partition("@")
    if at:
        if engine not in OPPONENTS or not re.fullmatch("[0-9a-f]{7,40}", commit):
            stop(here + "b_ref %s is not NAME@COMMIT with one of %s" % (m["b_ref"], ", ".join(OPPONENTS)))
        if m["lexicon"] == "ENABLE":
            stop(here + "%s does not play with ENABLE" % engine)
        if "b_spec" not in entry:
            stop(here + "b_spec is missing: %s has settings of its own" % engine)
        if not opponent_has(engine, commit):
            stop(here + "%s has no commit %s" % (engine, commit))
    for key in ("a_ref",) if at else ("a_ref", "b_ref"):
        # Parts of one match can start hours apart: all of them build the commit that the name means now.
        found = commit_of(m[key])
        if not found:
            branch = commit_of("origin/" + m[key])
            stop(here + ("%s %s is a branch, but not the one this run was started on: write its commit, %s" % (key, m[key], branch) if branch
                         else "%s %s is no commit, tag or branch of this repository" % (key, m[key])))
        m[key] = found
    if m["a_net"]:
        if not re.fullmatch("nets/[A-Za-z0-9-]+", m["a_net"]):  # as the workflow's step asks
            stop(here + "%s is no folder in nets/" % m["a_net"])
        if git("cat-file", "-e", "%s:%s/model.pt" % (m["a_ref"], m["a_net"])).returncode:
            stop(here + "there is no net %s at a_ref" % m["a_net"])
    if m["positions"]:
        if m["prefix_until_bag"]:
            stop(here + "positions and prefix_until_bag cannot be combined")
        if not (ROOT / m["positions"]).is_file():
            stop(here + "there is no file %s at this commit" % m["positions"])
        with open(ROOT / m["positions"], "rb") as f:
            have, need = sum(1 for _ in f), int(m["shards"]) * int(m["pairs"])
        if have < need:
            stop(here + "%s holds %d positions, %d are needed" % (m["positions"], have, need))
    return m


def plan(inputs):
    """(parts, matches) for the workflow's two matrices, from the run's inputs."""
    inputs = {**dict.fromkeys(defaults(), ""), **inputs}  # GitHub leaves out the empty ones
    single = {k: v for k, v in inputs.items() if k not in RUN_ONLY}
    if not inputs["queue"]:
        chosen = [single]
    else:
        usual = {k: v for k, v in defaults().items() if k not in RUN_ONLY}
        if set(usual) != set(single):
            stop("the defaults in %s cannot be read" % WORKFLOW.name)
        for key in single:
            if single[key] != usual[key]:
                stop("%s was given beside the list, but belongs in it" % key)
        if not re.fullmatch("|[1-9][0-9]?", inputs["parallel"]):
            stop("parallel must be a whole number from 1, not %s" % inputs["parallel"])
        chosen = [check(entry, usual) for entry in read(inputs["queue"])]
        for key in ("name", "seed"):
            values = [m[key].lower() for m in chosen]  # One.jsonl and one.jsonl are the same file on many machines
            for value in values:
                if values.count(value) > 1:
                    stop("two matches have the %s %s" % (key, value))
    shards = sum(int(m["shards"]) for m in chosen)
    if shards + len(chosen) > JOBS:
        stop("%d parts and %d for the summaries are %d jobs, and GitHub allows %d in one run" % (shards, len(chosen), shards + len(chosen), JOBS))
    parts, matches = [], []
    for m in chosen:
        # The artifacts are shard-N, in a list shard-NAME@N (no name holds an @).
        of = m["name"] + "@" if inputs["queue"] else ""
        shards = int(m["shards"])
        matches.append({"name": m["name"], "of": of, "shards": shards, "pairs": m["pairs"]})
        parts += [{**m, "of": of, "shard": i} for i in range(shards)]
    return parts, matches


def trouble(logs, pairs):
    """Why these logs, {number of the part: path}, are not parts of one match with `pairs` pairs each; None if they are."""
    first = None
    for part, log in sorted(logs.items()):
        headers, games = [], collections.Counter()
        try:
            with open(log, encoding="utf-8") as f:
                for line in f:
                    d = json.loads(line)
                    if "meta" in d:
                        headers.append(d["meta"])
                    else:
                        games[d["pair"], d["a_first"]] += 1
            (meta,) = headers
            has = {k: meta.get(k) for k in SAME}  # older logs have fewer fields
            for side in "ab":
                lines = [line.partition(": ") for line in meta.get(side + "_info", "").splitlines()]
                has.update({"%s of engine %s" % (key, side.upper()): value for key, _, value in lines if key in BUILD})
        except (ValueError, KeyError, TypeError, AttributeError):
            return "the log of part %d is damaged" % part
        first = first or (part, has)
        for key in {**first[1], **has}:
            if first[1].get(key) != has.get(key):
                return "part %d has another %s than part %d (%s, not %s)" % (part, key, first[0], has.get(key), first[1].get(key))
        if games != collections.Counter((pair, a_first) for pair in range(part * pairs, (part + 1) * pairs) for a_first in (True, False)):
            return "part %d does not hold both games of each of its %d pairs once" % (part, pairs)
    return None


def pool(name, shards, pairs, missing):
    """Writes NAME.jsonl and the summary from the logs in logs/; the exit code of the step.  While parts are missing it
    pools the others ("pool"), does nothing ("wait") or shows the others' result and fails ("fail")."""
    logs = {int(p.stem[6:]): p for p in Path("logs").glob("shard-*.jsonl") if re.fullmatch("[0-9]+", p.stem[6:])}
    have = "%d of %d parts" % (len(logs), shards)

    def say(text, where):
        with open(os.environ[where], "a", encoding="utf-8") as f:
            f.write(text + "\n")

    if len(logs) < shards:
        print("%s: %s are in" % (name, have))
        if missing == "wait":
            return 0
        say('**%s is not complete: %s.** "Re-run failed jobs" plays the others.' % (name, have), "GITHUB_STEP_SUMMARY")
    wrong = trouble(logs, pairs) or (None if logs.keys() <= set(range(shards)) else "there are more parts than the match has")
    if wrong or not logs:
        wrong = wrong or "no part is in"
        say("**%s has no pooled log: %s.**" % (name, wrong), "GITHUB_STEP_SUMMARY")
        print("::error::%s has no pooled log: %s." % (name, wrong))
        return 1
    with open(name + ".jsonl", "wb") as out:
        for log in sorted(logs.values()):
            with open(log, "rb") as f:
                shutil.copyfileobj(f, out)
    # What the parts played is kept even if the analysis fails.
    result = subprocess.run([sys.executable, str(ROOT / "tools/analyze.py"), name + ".jsonl", "--bootstrap", "10000", "--plan", "20", "30"],
                            stdout=subprocess.PIPE, text=True).stdout
    print(result)
    say("## %s\n```\n%s```" % (name, result), "GITHUB_STEP_SUMMARY")
    if len(logs) < shards and missing == "fail":
        print('::error::%s is not complete: %s are in, so there is no pooled log. "Re-run failed jobs" plays the others.' % (name, have))
        return 1
    say("pooled=true", "GITHUB_OUTPUT")
    return 0


def main():
    if sys.argv[1:] == ["pool"]:
        raise SystemExit(pool(os.environ["NAME"], int(os.environ["SHARDS"]), int(os.environ["PAIRS"]), os.environ["MISSING"]))
    inputs = json.loads(os.environ["INPUTS"])
    try:
        parts, matches = plan(inputs)
    except SystemExit as e:
        print("::error::%s" % e)  # shown on the run's page
        raise SystemExit(1)
    for p in parts:
        if p["shard"] == 0:
            print("; ".join("%s %s" % kv for kv in p.items() if kv[1] != "" and kv[0] not in ("of", "shard")))
    with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as f:
        f.write("parts=%s\nmatches=%s\n" % (json.dumps(parts), json.dumps(matches)))


if __name__ == "__main__":
    main()
