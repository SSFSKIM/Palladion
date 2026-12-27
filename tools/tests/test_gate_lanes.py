"""The hosted check's lanes (ci/hosts.toml ci_lanes): what a lane runs (`tools/gate run --lane`),
the slice a shard of it takes (tools/lib/shard.py, pytest --shard), and the judge that passes
`premerge (<host>)` only when the lanes together ran all of it (`tools/gate ci-verify`)."""

import json
import os
import shutil
import stat
import subprocess
import sys
import textwrap

import pytest
from conftest import REPO, run_group, sh, write

sys.path.insert(0, str(REPO / "tools/lib"))
import shard  # noqa: E402

LANES = """
[host.linux]
description = "the hosted runner's role"
ci = "ubuntu-22.04"
ci_lanes = [
  { name = "build", jobs = ["build"] },
  { name = "unit", jobs = ["unit"], shards = 2, after = "build" },
  { name = "rest", after = "build" },
]
[host.mac]
description = "another role"
"""

# `unit` writes a shard's manifest of a two-test suite, as tools/lib/shard.py does
JOBS = """
[[job]]
name = "build"
hosts = ["linux", "mac"]
run = 'echo "${PALLADION_GATE_SHARD:-whole}" > "$PALLADION_ARTIFACTS/shard.txt"'
groups = ["premerge"]
[[job]]
name = "unit"
hosts = ["linux"]
needs = ["build"]
run = 'echo "${PALLADION_GATE_SHARD:-whole}/${PALLADION_GATE_SHARDS:-whole}" > "$PALLADION_ARTIFACTS/shard.txt" && tools/lib/py tests_manifest.py'
groups = ["premerge"]
[[job]]
name = "lint"
hosts = ["linux"]
run = "true"
groups = ["premerge"]
[[job]]
name = "slow"
hosts = ["linux"]
needs = ["build"]
run = "true"
groups = ["premerge"]
[[job]]
name = "elsewhere"
hosts = ["mac"]
run = "true"
groups = ["premerge"]
[[job]]
name = "outside"
hosts = ["linux"]
run = "exit 1"
"""

MANIFEST = """
import os, sys
from pathlib import Path
sys.path.insert(0, "tools/lib")
import shard
k, n = shard.from_env() or (1, 1)
names = [f"t{i}" for i in range(1, 11)]  # both halves hold some
mine = shard.by_hash(names, k, n) if os.environ.get("TAMPER") != str(k) else names
shard.write_manifest(Path(os.environ["PALLADION_ARTIFACTS"]), shard.manifest("suite", k, n, names, mine))
"""


def gate(root, *args, env_extra=None):
    env = {k: v for k, v in os.environ.items() if not k.startswith("PALLADION_") and k != "GITHUB_ACTIONS"}
    env["PALLADION_GATE_SLOTS_DIR"] = str(root.parent / ".slots")  # outside the checkout: a run of it stays clean
    env.update(env_extra or {})
    return run_group([str(root / "tools/gate"), *args], cwd=root, env=env)


@pytest.fixture
def repo(checkout):
    write(checkout, "ci/hosts.toml", LANES)
    write(checkout, "ci/jobs.d/k0.toml", JOBS)
    write(checkout, "tests_manifest.py", MANIFEST)
    sh("git", "add", "-A", cwd=checkout)
    sh("git", "commit", "-qm", "lanes", cwd=checkout)
    return checkout


def lane(root, lanes_dir, name, shard_spec=None, env_extra=None):
    d = lanes_dir / (name + (f"-{shard_spec.split('/')[0]}" if shard_spec else ""))
    args = ["run", "premerge", "--host", "linux", "--as", "linux", "--skip-consumers", "--no-remote",
            "--run-dir", str(d), "--lane", name] + (["--shard", shard_spec] if shard_spec else [])
    return gate(root, *args, env_extra=env_extra), d


def all_lanes(root, lanes_dir, env_extra=None):
    out = {}
    for name, spec in (("build", None), ("unit", "1/2"), ("unit", "2/2"), ("rest", None)):
        r, d = lane(root, lanes_dir, name, spec, env_extra)
        out[d.name] = (r, d)
    return out


def verify(root, lanes_dir, needs=None):
    env = {"PALLADION_CI_NEEDS": json.dumps(needs)} if needs is not None else None
    return gate(root, "ci-verify", "--host", "linux", str(lanes_dir), env_extra=env)


def summary(d):
    return json.loads((d / "summary.json").read_text())


# ------------------------------------------------------------------ what a lane runs


def test_a_lane_runs_the_nodes_it_owns_and_what_they_need(repo, tmp_path):
    runs = all_lanes(repo, tmp_path / "lanes")
    for r, _ in runs.values():
        assert r.returncode == 0, r.stdout + r.stderr
    ran = {name: sorted((n["job"], n["status"]) for n in summary(d)["nodes"]) for name, (_, d) in runs.items()}
    assert ran == {
        "build": [("build", "pass")],
        "unit-1": [("build", "pass"), ("unit", "pass")],
        "unit-2": [("build", "pass"), ("unit", "pass")],
        # the lane without `jobs` owns the rest; `outside` is in no group, `elsewhere` on no linux
        "rest": [("build", "pass"), ("lint", "pass"), ("slow", "pass")],
    }
    s = summary(runs["unit-2"][1])
    assert (s["lane"], s["shard"], s["own"]) == ("unit", [2, 2], [["unit", "linux"]])
    assert (summary(runs["rest"][1])["own"]) == [["lint", "linux"], ["slow", "linux"]]
    assert "gate: lane unit shard 2/2 runs unit@linux; and what those need, build@linux" in runs["unit-2"][0].stdout
    # the shard reaches the lane's own node, never what it needs (that build is the whole build)
    d = runs["unit-2"][1] / "linux"
    assert (d / "unit/artifacts/shard.txt").read_text() == "2/2\n"
    assert (d / "build/artifacts/shard.txt").read_text() == "whole\n"
    assert json.loads((d / "unit/status.json").read_text())["shard"] == [2, 2]
    assert "shard" not in json.loads((d / "build/status.json").read_text())


def test_a_shard_set_outside_the_gate_never_reaches_a_job(repo, tmp_path):
    r, d = lane(repo, tmp_path / "lanes", "build", env_extra={"PALLADION_GATE_SHARD": "1",
                                                              "PALLADION_GATE_SHARDS": "2"})
    assert r.returncode == 0, r.stdout + r.stderr
    assert (d / "linux/build/artifacts/shard.txt").read_text() == "whole\n"


@pytest.mark.parametrize("args, message", [
    (["--lane", "unit"], "lane unit runs in 2 shards: give --shard K/2"),
    (["--lane", "unit", "--shard", "1/3"], "lane unit runs in 2 shards: give --shard K/2"),
    (["--lane", "unit", "--shard", "3/2"], "a shard K/N has 1 <= K <= N"),
    (["--lane", "build", "--shard", "1/2"], "lane build runs in 1 shard: give no --shard"),
    (["--lane", "nope"], "linux has no lane 'nope'; its lanes: build, unit, rest"),
    (["--shard", "1/2"], "--shard goes with --lane"),
])
def test_a_lane_asked_for_wrongly_is_refused(repo, tmp_path, args, message):
    r = gate(repo, "run", "premerge", "--host", "linux", "--as", "linux", "--skip-consumers", "--no-remote",
             "--run-dir", str(tmp_path / "run"), *args)
    assert r.returncode != 0 and message in r.stderr, r.stdout + r.stderr


def test_a_lane_runs_only_where_its_runner_is(repo, tmp_path):
    r = gate(repo, "run", "premerge", "--host", "linux", "--as", "linux", "--run-dir", str(tmp_path / "r"),
             "--lane", "build")
    assert r.returncode != 0 and "give --no-remote" in r.stderr
    r = gate(repo, "run", "premerge", "--host", "linux,mac", "--as", "linux", "--no-remote",
             "--run-dir", str(tmp_path / "r"), "--lane", "build")
    assert r.returncode != 0 and "name that host alone with --host" in r.stderr
    r = gate(repo, "run", "premerge", "--post", "--lane", "build")
    assert r.returncode != 0 and "--post runs exactly" in r.stderr  # a status says the whole of premerge ran


@pytest.mark.parametrize("lanes, message", [
    ('[]', "a list of lane tables"),
    ('[{ name = "a" }, { name = "b" }]', "exactly one lane has no `jobs`"),
    ('[{ name = "a", jobs = ["build"] }]', "exactly one lane has no `jobs`"),
    ('[{ name = "a" }, { name = "a", jobs = ["build"] }]', "lane names are distinct"),
    ('[{ name = "a" }, { name = "b", jobs = ["build"] }, { name = "c", jobs = ["build"] }]',
     "job 'build' is in lanes 'b' and 'c'"),
    ('[{ name = "a" }, { name = "b", jobs = ["nope"] }]', "lane 'b' names unknown job 'nope'"),
    ('[{ name = "a", shards = 0 }]', "shards is a whole number from 1 to 32"),
    ('[{ name = "a", after = "a" }]', "after names another lane"),
    ('[{ name = "a" }, { name = "b", jobs = ["build"], shards = 2 }, { name = "c", jobs = ["unit"], after = "b" }]',
     "neither sharded nor after another"),
    ('[{ name = "a", size = 2 }]', "a lane has a name and may have jobs, shards and after"),
])
def test_a_malformed_lane_is_refused(repo, lanes, message):
    text = LANES.replace(LANES[LANES.index("ci_lanes = ["):LANES.index("]\n[host.mac]") + 2], f"ci_lanes = {lanes}\n")
    write(repo, "ci/hosts.toml", text)
    r = gate(repo, "list")
    assert r.returncode != 0 and message in r.stderr, r.stderr


def test_lanes_need_a_hosted_check(repo):
    write(repo, "ci/hosts.toml", LANES.replace('ci = "ubuntu-22.04"\n', ""))
    r = gate(repo, "list")
    assert r.returncode != 0 and "has no `ci`" in r.stderr


# ------------------------------------------------------------------ the judge


def test_the_judge_passes_lanes_that_together_ran_all_of_premerge(repo, tmp_path):
    all_lanes(repo, tmp_path / "lanes")
    r = verify(repo, tmp_path / "lanes", needs={"linux-build": {"result": "success"}})
    assert r.returncode == 0, r.stdout + r.stderr
    assert "premerge (linux) passes" in r.stdout and "unit in 2 shards" in r.stdout


def test_the_judge_names_a_lane_job_that_did_not_succeed(repo, tmp_path):
    all_lanes(repo, tmp_path / "lanes")
    r = verify(repo, tmp_path / "lanes", needs={"linux-build": {"result": "success"},
                                               "linux-unit": {"result": "cancelled"}})
    assert r.returncode == 1 and "ci-verify: job linux-unit: cancelled" in r.stdout


def test_the_judge_fails_a_missing_shard_and_a_failed_node(repo, tmp_path):
    runs = all_lanes(repo, tmp_path / "lanes")
    shutil.rmtree(runs["unit-2"][1])
    s = summary(runs["rest"][1])
    for n in s["nodes"]:
        if n["job"] == "slow":
            n["status"], n["reason"] = "fail", "exit 1"
    (runs["rest"][1] / "summary.json").write_text(json.dumps(s))
    r = verify(repo, tmp_path / "lanes")
    assert r.returncode == 1
    assert "lane unit shard 2/2: no record of its gate run" in r.stdout
    assert "lane rest: slow@linux fail: exit 1" in r.stdout


def test_the_judge_fails_a_run_of_another_commit(repo, tmp_path):
    all_lanes(repo, tmp_path / "lanes")
    write(repo, "more.txt", "x")
    sh("git", "add", "-A", cwd=repo)
    sh("git", "commit", "-qm", "more", cwd=repo)
    r = verify(repo, tmp_path / "lanes")
    assert r.returncode == 1 and "lane build: ran" in r.stdout and ", not " in r.stdout


def rerun(runs, name, attempt_of_rest):
    """The lanes' records as a rerun of `name` leaves them: every record from attempt 1, and the
    rerun lane's new record from attempt 2 beside its first, which fails slow@linux when
    `attempt_of_rest` is the attempt that failed."""
    for _, d in runs.values():
        d.rename(d.with_name(d.name + "-a1"))
    first = runs[name][1].with_name(runs[name][1].name + "-a1")
    second = first.with_name(runs[name][1].name + "-a2")
    shutil.copytree(first, second)
    bad = first if attempt_of_rest == 1 else second
    s = summary(bad)
    for n in s["nodes"]:
        if n["job"] == "slow":
            n["status"], n["reason"] = "fail", "exit 1"
    (bad / "summary.json").write_text(json.dumps(s))


def test_the_judge_reads_a_rerun_lanes_latest_attempt(repo, tmp_path):
    rerun(all_lanes(repo, tmp_path / "lanes"), "rest", attempt_of_rest=1)
    r = verify(repo, tmp_path / "lanes")
    assert r.returncode == 0 and "two runs" not in r.stdout, r.stdout + r.stderr
    shutil.rmtree(tmp_path / "lanes")
    rerun(all_lanes(repo, tmp_path / "lanes"), "rest", attempt_of_rest=2)
    r = verify(repo, tmp_path / "lanes")
    assert r.returncode == 1 and "lane rest: slow@linux fail: exit 1" in r.stdout, r.stdout + r.stderr


def test_the_judge_reads_only_a_rerun_lanes_latest_record(repo, tmp_path):
    # an earlier attempt's broken summary is not read once a later attempt holds a good one
    rerun(all_lanes(repo, tmp_path / "lanes"), "rest", attempt_of_rest=1)
    (tmp_path / "lanes/rest-a1/summary.json").write_text("{")
    r = verify(repo, tmp_path / "lanes")
    assert r.returncode == 0, r.stdout + r.stderr
    # and a later attempt that left no summary is no gate run, whatever an earlier attempt passed
    shutil.rmtree(tmp_path / "lanes")
    rerun(all_lanes(repo, tmp_path / "lanes"), "rest", attempt_of_rest=1)
    shutil.rmtree(tmp_path / "lanes/rest-a1")
    shutil.copytree(tmp_path / "lanes/rest-a2", tmp_path / "lanes/rest-a1")
    (tmp_path / "lanes/rest-a2/summary.json").unlink()
    r = verify(repo, tmp_path / "lanes")
    assert r.returncode == 1 and "lane rest: no record of its gate run" in r.stdout, r.stdout + r.stderr


def test_the_judge_fails_two_runs_of_one_lane_in_one_attempt(repo, tmp_path):
    runs = all_lanes(repo, tmp_path / "lanes")
    shutil.copytree(runs["rest"][1], runs["rest"][1].with_name("rest-again"))
    r = verify(repo, tmp_path / "lanes")
    assert r.returncode == 1 and "lane rest shard 1: two runs" in r.stdout, r.stdout + r.stderr


def test_the_judge_fails_a_lane_that_left_a_node_out(repo, tmp_path):
    runs = all_lanes(repo, tmp_path / "lanes")
    s = summary(runs["rest"][1])
    s["own"] = [["lint", "linux"]]
    s["nodes"] = [n for n in s["nodes"] if n["job"] != "slow"]
    (runs["rest"][1] / "summary.json").write_text(json.dumps(s))
    r = verify(repo, tmp_path / "lanes")
    assert r.returncode == 1
    assert "lane rest: did not run slow@linux" in r.stdout


def test_the_judge_fails_shards_that_did_not_run_the_whole_suite(repo, tmp_path):
    all_lanes(repo, tmp_path / "lanes", env_extra={"TAMPER": "2"})  # shard 2 runs every test
    r = verify(repo, tmp_path / "lanes")
    assert r.returncode == 1 and "unit@linux: suite: run by two shards" in r.stdout


def test_the_judge_fails_a_sharded_job_that_wrote_no_manifest(repo, tmp_path):
    runs = all_lanes(repo, tmp_path / "lanes")
    for p in (runs["unit-1"][1] / "linux/unit/artifacts").glob("shard-*.json"):
        p.unlink()
    r = verify(repo, tmp_path / "lanes")
    assert r.returncode == 1 and "shard 1 of 2 wrote no manifest" in r.stdout


def test_the_committed_lanes_cover_every_premerge_node_of_the_hosted_role():
    """Each node the hosted runner used to run in one job is owned by exactly one lane, and every
    lane's own nodes are premerge nodes there: the split adds nothing and leaves nothing out."""
    import gate
    cfg = gate.load_config(REPO)
    lanes = cfg.hosts["linux"]["ci_lanes"]
    nodes = gate.plan(cfg, ["premerge"], ["linux"])
    owned = {}
    for lane in lanes:
        _, own = gate.lane_nodes(nodes, lanes, lane["name"])
        for k in own:
            assert k not in owned, k
            owned[k] = lane["name"]
    assert set(owned) == set(nodes)
    for lane in lanes:
        for j in lane.get("jobs", []):
            assert (j, "linux") in nodes, f"lane {lane['name']} names {j}, which premerge does not run on linux"


# ------------------------------------------------------------------ slices


@pytest.mark.parametrize("n", [1, 2, 3, 5])
def test_slices_are_disjoint_and_together_the_whole(n):
    names = [f"t{i:03}" for i in range(97)]
    weights = {"t005": 1200.0, "t017": 800.0, "t042": 780.0, "t050": 700.0}
    for pick in (lambda k: shard.by_hash(names, k, n), lambda k: shard.by_weight(names, weights, 2.0, k, n)):
        slices = [pick(k) for k in range(1, n + 1)]
        assert sorted(x for s in slices for x in s) == names
        assert [pick(k) for k in range(1, n + 1)] == slices  # a pure function of the list
        found = {k: [shard.manifest("s", k, n, names[::-1], s)] for k, s in enumerate(slices, 1)}
        assert shard.check(n, found) == []


def test_weighted_slices_put_the_heaviest_tests_apart():
    names = ["a", "b", "c", "d", "e", "f"]
    weights = {"a": 100, "b": 90, "c": 80, "d": 10, "e": 10, "f": 10}
    slices = [shard.by_weight(names, weights, 1, k, 3) for k in (1, 2, 3)]
    assert slices == [["a"], ["b", "e"], ["c", "d", "f"]]  # each to the lightest so far, the first on a tie


def test_check_names_what_shards_got_wrong():
    names = ["a", "b", "c"]
    good = {1: [shard.manifest("s", 1, 2, names, ["a", "b"])], 2: [shard.manifest("s", 2, 2, names, ["c"])]}
    assert shard.check(2, good) == []
    lost = {1: good[1], 2: [shard.manifest("s", 2, 2, names, [])]}
    assert shard.check(2, lost) == ["s: the shards ran 2 distinct tests, and the suite has 3"]
    other = {1: good[1], 2: [shard.manifest("s", 2, 2, ["a", "b", "c", "d"], ["c", "d"])]}
    assert shard.check(2, other) == ["s: the shards saw different lists of tests (3, 4 tests)"]
    half = {1: good[1] + [shard.manifest("t", 1, 2, ["x"], ["x"])], 2: good[2]}
    assert shard.check(2, half) == ["t: shard 2 of 2 did not run it"]
    assert "shard 2 of 2 wrote no manifest" in shard.check(2, {1: good[1], 2: []})[0]


@pytest.fixture
def fake_ctest(tmp_path):
    """A ctest that lists three tests and records how it was called."""
    bin_dir = tmp_path / "bin"
    bin_dir.mkdir()
    log = tmp_path / "calls"
    script = bin_dir / "ctest"
    script.write_text(textwrap.dedent(f"""\
        #!/bin/sh
        echo "$@" >> {log}
        case " $* " in
          *" --show-only=json-v1 "*) echo '{{"tests": [{{"name": "pld_big"}}, {{"name": "pld_a"}}, {{"name": "pld_b"}}]}}' ;;
          *" --tests-from-file "*) eval f=\\${{$#}}; cat "$f" >> {log} ;;
        esac
        """))
    script.chmod(script.stat().st_mode | stat.S_IXUSR)
    return bin_dir, log


def run_shard_ctest(fake_ctest, tmp_path, env_extra):
    bin_dir, log = fake_ctest
    env = {"PATH": f"{bin_dir}:{os.environ['PATH']}", "PALLADION_ARTIFACTS": str(tmp_path / "art"), **env_extra}
    r = subprocess.run([sys.executable, str(REPO / "tools/lib/shard.py"), "ctest", "--preset", "nope", "-LE", "gpu"],
                       env=env, capture_output=True, text=True)
    return r, log.read_text().splitlines()


def test_ctest_outside_a_shard_is_plain_ctest(fake_ctest, tmp_path):
    r, calls = run_shard_ctest(fake_ctest, tmp_path, {})
    assert r.returncode == 0, r.stderr
    assert calls == ["--preset nope -LE gpu -N --show-only=json-v1", "--preset nope -LE gpu"]  # what there is, and all of it
    assert not (tmp_path / "art").exists()


def test_ctest_in_a_shard_lists_with_the_same_filters_and_runs_its_slice(fake_ctest, tmp_path):
    seen = []
    for k in (1, 2):
        (tmp_path / "bin/../calls").unlink(missing_ok=True)
        r, calls = run_shard_ctest(fake_ctest, tmp_path, {"PALLADION_GATE_SHARD": str(k), "PALLADION_GATE_SHARDS": "2"})
        assert r.returncode == 0, r.stderr
        assert calls[0] == "--preset nope -LE gpu -N --show-only=json-v1"
        assert calls[1].startswith("--preset nope -LE gpu --tests-from-file ")
        seen.append(calls[2:])
        [m] = [json.loads(p.read_text()) for p in (tmp_path / "art").glob("shard-*.json")]
        assert (m["suite"], m["shard"], m["shards"], m["count"]) == ("ctest --preset nope -LE gpu", k, 2, 3)
        assert m["mine"] == sorted(calls[2:])
        assert f"shard {k}/2: {len(calls) - 2} of 3 tests" in r.stdout
    assert sorted(seen[0] + seen[1]) == ["pld_a", "pld_b", "pld_big"]


def test_pytest_shard_runs_a_slice_and_says_which(tmp_path):
    """The root conftest's --shard, in a copy of it beside a few tests."""
    root = tmp_path / "proj"
    (root / "tools/lib").mkdir(parents=True)
    shutil.copy(REPO / "conftest.py", root / "conftest.py")
    shutil.copy(REPO / "tools/lib/shard.py", root / "tools/lib/shard.py")
    (root / "pytest.ini").write_text("[pytest]\naddopts = -p no:cacheprovider\n")
    (root / "test_x.py").write_text("import pytest\n@pytest.mark.parametrize('i', range(20))\ndef test_i(i):\n    pass\n")
    ran = []
    for k in (1, 2, 3):
        art = tmp_path / f"art{k}"
        env = {k_: v for k_, v in os.environ.items() if not k_.startswith("PALLADION_")}
        env["PALLADION_ARTIFACTS"] = str(art)
        r = subprocess.run([sys.executable, "-m", "pytest", "-q", "--shard", f"{k}/3", "-rA"], cwd=root, env=env,
                           capture_output=True, text=True)
        assert r.returncode == 0, r.stdout + r.stderr
        passed = sorted(line.split()[1] for line in r.stdout.splitlines() if line.startswith("PASSED "))
        [m] = [json.loads(p.read_text()) for p in art.glob("shard-*.json")]
        assert (m["shard"], m["shards"], m["count"]) == (k, 3, 20) and m["mine"] == passed
        ran.append(passed)
    assert sorted(x for s in ran for x in s) == sorted(f"test_x.py::test_i[{i}]" for i in range(20))
    r = subprocess.run([sys.executable, "-m", "pytest", "-q", "--shard", "4/3"], cwd=root, capture_output=True,
                       text=True)
    assert r.returncode != 0


def test_a_hosted_role_without_lanes_runs_as_the_one_lane_the_workflow_names(repo, tmp_path):
    write(repo, "ci/hosts.toml", LANES[:LANES.index("ci_lanes = [")] + LANES[LANES.index("[host.mac]"):])
    sh("git", "commit", "-qam", "one lane", cwd=repo)
    r = gate(repo, "ci-workflow")
    assert r.returncode == 0, r.stderr
    assert "--lane all\n" in (repo / ".github/workflows/gate.yml").read_text()
    sh("git", "add", "-A", cwd=repo)
    sh("git", "commit", "-qm", "workflow", cwd=repo)
    r, d = lane(repo, tmp_path / "lanes", "all")
    assert r.returncode == 0, r.stdout + r.stderr
    assert sorted(n["job"] for n in summary(d)["nodes"]) == ["build", "lint", "slow", "unit"]
    r = verify(repo, tmp_path / "lanes")
    assert r.returncode == 0 and "its 1 lanes (all)" in r.stdout, r.stdout + r.stderr
