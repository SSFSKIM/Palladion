"""tools/gate: job files, plans, dependencies, cross-host consumption, failure."""

import json
import os
import subprocess

import pytest
from conftest import REPO, sh, write

HOSTS = """
[host.a]
description = "first"
[host.b]
description = "second"
[host.c]
description = "where comparisons run"
"""


def gate(root, *args, check=False):
    env = {k: v for k, v in os.environ.items() if not k.startswith("PALLADION_GATE")}
    env["PALLADION_GATE_SLOTS_DIR"] = str(root / ".slots")  # never wait on the machine's real slots
    return subprocess.run([str(root / "tools/gate"), *args], cwd=root, capture_output=True, text=True, env=env,
                          check=check)


def run(root, tmp_path, *args):
    rd = tmp_path / "run"
    r = gate(root, "run", *args, "--as", "a,b,c", "--run-dir", str(rd))
    summary = json.loads((rd / "summary.json").read_text()) if (rd / "summary.json").exists() else None
    status = {(n["job"], n["host"]): n["status"] for n in summary["nodes"]} if summary else {}
    return r, status, rd


@pytest.fixture
def repo(checkout):
    write(checkout, "ci/hosts.toml", HOSTS)
    return checkout


def test_list_shows_entries_from_several_files(repo):
    write(repo, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "unit"
        hosts = ["a"]
        run = "true"
        groups = ["premerge"]
    """)
    write(repo, "ci/jobs.d/k1.toml", """
        [[job]]
        name = "unit"
        hosts = ["a", "b"]
        run = "echo k1"
    """)
    r = gate(repo, "list", "--json", check=True)
    data = json.loads(r.stdout)
    assert [e["source"] for e in data["jobs"]["unit"]] == ["ci/jobs.d/k0.toml", "ci/jobs.d/k1.toml"]
    assert data["groups"] == {"premerge": ["unit"]}


def test_every_entry_of_a_job_runs_and_a_failure_fails_the_run(repo, tmp_path):
    write(repo, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "build"
        hosts = ["a"]
        run = 'echo built > "$PALLADION_ARTIFACTS/out.txt"'
        [[job]]
        name = "unit"
        hosts = ["a"]
        needs = ["build"]
        run = 'test -f "$PALLADION_ARTIFACTS/../../build/artifacts/out.txt"'
    """)
    write(repo, "ci/jobs.d/k1.toml", """
        [[job]]
        name = "unit"
        hosts = ["a"]
        run = "echo k1 ran; exit 3"
        [[job]]
        name = "after"
        hosts = ["a"]
        needs = ["unit"]
        run = "true"
    """)
    r, status, rd = run(repo, tmp_path, "unit", "after")
    assert r.returncode == 1, r.stdout + r.stderr
    assert status == {("build", "a"): "pass", ("unit", "a"): "fail", ("after", "a"): "skip"}
    log = (rd / "a" / "unit" / "log.txt").read_text()
    assert "k1 ran" in log  # the k0 entry passed, the k1 entry ran and failed
    assert "exit 3 (ci/jobs.d/k1.toml)" in r.stdout


def test_consumes_artifacts_of_one_job_from_two_hosts(repo, tmp_path):
    write(repo, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "produce"
        hosts = ["a", "b"]
        run = 'echo "$PALLADION_GATE_HOST" > "$PALLADION_ARTIFACTS/host.txt"'
        [[job]]
        name = "compare"
        hosts = ["c"]
        consumes = [{ job = "produce", hosts = ["a", "b"] }]
        groups = ["xbackend"]
        run = 'test "$(cat $PALLADION_GATE_INPUTS/produce/a/host.txt)" = a && test "$(cat $PALLADION_GATE_INPUTS/produce/b/host.txt)" = b'
    """)
    r, status, _ = run(repo, tmp_path, "xbackend")
    assert r.returncode == 0, r.stdout + r.stderr
    assert status == {("compare", "c"): "pass", ("produce", "a"): "pass", ("produce", "b"): "pass"}


def test_consumer_is_skipped_when_a_consumed_host_is_not_run(repo, tmp_path):
    write(repo, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "produce"
        hosts = ["a", "b"]
        run = "true"
        [[job]]
        name = "compare"
        hosts = ["c"]
        consumes = [{ job = "produce", hosts = ["a", "b"] }]
        run = "true"
    """)
    r, status, _ = run(repo, tmp_path, "compare", "--host", "a,c")
    assert status[("compare", "c")] == "skip"
    assert "b is not among the hosts run" in r.stdout
    r, status, _ = run(repo, tmp_path, "compare", "--host", "a,c", "--strict")
    assert r.returncode == 1


def test_timeout_fails_the_job(repo, tmp_path):
    write(repo, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "slow"
        hosts = ["a"]
        timeout = 0.02
        run = "sleep 30"
    """)
    r, status, _ = run(repo, tmp_path, "slow")
    assert r.returncode == 1 and status[("slow", "a")] == "fail"
    assert "timed out" in r.stdout


def test_a_deadline_fails_the_job_even_when_the_shell_exits_zero(repo, tmp_path):
    write(repo, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "leaky"
        hosts = ["a"]
        timeout = 0.03
        run = "(sleep 30) & exit 0"
    """)
    r, status, _ = run(repo, tmp_path, "leaky")
    assert r.returncode == 1 and status[("leaky", "a")] == "fail" and "timed out" in r.stdout


def test_group_membership_is_per_entry(repo, tmp_path):
    write(repo, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "unit"
        hosts = ["a"]
        run = "echo premerge-entry"
        groups = ["premerge"]
    """)
    write(repo, "ci/jobs.d/k1.toml", """
        [[job]]
        name = "unit"
        hosts = ["a"]
        run = "echo outside-entry"
    """)
    r, status, rd = run(repo, tmp_path, "premerge")
    log = (rd / "a" / "unit" / "log.txt").read_text()
    assert "premerge-entry" in log and "outside-entry" not in log
    r, status, rd = run(repo, tmp_path, "unit")
    assert "outside-entry" in (rd / "a" / "unit" / "log.txt").read_text()


def test_a_job_named_beside_its_group_runs_every_entry_and_dependencies_run_whole(repo, tmp_path):
    write(repo, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "build"
        hosts = ["a"]
        run = "echo build-k0"
        groups = ["premerge"]
        [[job]]
        name = "unit"
        hosts = ["a"]
        needs = ["build"]
        run = "echo unit-k0"
        groups = ["premerge"]
    """)
    write(repo, "ci/jobs.d/k1.toml", """
        [[job]]
        name = "build"
        hosts = ["a"]
        run = "echo build-k1"
    """)
    r, status, rd = run(repo, tmp_path, "premerge")
    assert "build-k1" in (rd / "a" / "build" / "log.txt").read_text()  # needed by unit: the whole job


def test_post_refuses_filters_and_dirty_trees(repo):
    write(repo, "ci/jobs.d/k0.toml", '[[job]]\nname = "u"\nhosts = ["a"]\nrun = "true"\ngroups = ["premerge"]\n')
    r = gate(repo, "run", "premerge", "--post", "--skip-consumers")
    assert r.returncode != 0 and "no filter or resume" in r.stderr
    r = gate(repo, "run", "premerge", "--post")
    assert r.returncode != 0 and "clean worktree" in r.stderr


def test_resume_skips_nodes_that_already_passed(repo, tmp_path):
    write(repo, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "once"
        hosts = ["a"]
        run = 'echo x >> "$HOME_COUNTER"'
    """)
    counter = tmp_path / "count"
    os.environ["HOME_COUNTER"] = str(counter)
    try:
        run(repo, tmp_path, "once")
        r, status, _ = run(repo, tmp_path, "once", "--resume")
    finally:
        del os.environ["HOME_COUNTER"]
    assert status[("once", "a")] == "pass"
    assert counter.read_text().count("x") == 1


@pytest.mark.parametrize("text, message", [
    ('[[job]]\nname = "x"\nhosts = ["a"]\nrun = "true"\ntimout = 3\n', "unknown keys"),
    ('[[job]]\nname = "x"\nhosts = ["zz"]\nrun = "true"\n', "unknown host"),
    ('[[job]]\nname = "x"\nhosts = ["a"]\nrun = "true"\nneeds = ["nope"]\n', "needs unknown job"),
    ('[[job]]\nname = "x"\nhosts = ["a"]\nrun = "true"\nconsumes = [{job = "x", hosts = ["b"]}]\n', "does not run"),
    ('[[job]]\nname = "premerge"\nhosts = ["a"]\nrun = "true"\ngroups = ["premerge"]\n', "both a group and a job"),
    ('[[job]]\nname = "y"\nhosts = ["b"]\nrun = "true"\n[[job]]\nname = "x"\nhosts = ["a"]\nrun = "true"\n'
     'needs = ["y"]\n', "which does not run on a"),
])
def test_job_file_mistakes_are_named(repo, text, message):
    write(repo, "ci/jobs.d/bad.toml", text)
    r = gate(repo, "list")
    assert r.returncode != 0 and message in r.stderr


def test_committed_workflow_matches_the_generator():
    r = subprocess.run([str(REPO / "tools/gate"), "ci-workflow", "--check"], capture_output=True, text=True)
    assert r.returncode == 0, r.stderr


def test_real_job_files_load():
    r = subprocess.run([str(REPO / "tools/gate"), "list", "--json"], capture_output=True, text=True, check=True)
    data = json.loads(r.stdout)
    for job in ("build", "build-sanitize", "unit", "unit-sanitize", "examples"):
        assert job in data["jobs"]
    assert set(data["groups"]["premerge"]) >= {"build", "build-sanitize", "unit", "unit-sanitize", "examples"}


def test_a_host_without_the_free_space_fails_fast(repo, tmp_path):
    write(repo, "ci/hosts.toml", HOSTS.replace('[host.b]', 'min_free_gb = 1000000\n[host.b]'))
    write(repo, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "build"
        hosts = ["a"]
        run = 'touch "$PALLADION_ARTIFACTS/ran"'
    """)
    r, status, rd = run(repo, tmp_path, "build")
    assert r.returncode == 1 and status[("build", "a")] == "fail"
    assert "host a has" in r.stdout and "needs 1e+06" in r.stdout
    assert not (rd / "a/build/artifacts/ran").exists()


def test_a_free_space_floor_that_is_not_a_number_is_refused(repo):
    write(repo, "ci/hosts.toml", HOSTS.replace('[host.b]', 'min_free_gb = "15 GB"\n[host.b]'))
    write(repo, "ci/jobs.d/k0.toml", '[[job]]\nname = "x"\nhosts = ["a"]\nrun = "true"\n')
    r = gate(repo, "list")
    assert r.returncode != 0 and "min_free_gb is a number" in r.stderr


def test_a_host_that_sets_nice_runs_its_jobs_niced_and_a_timed_job_at_normal_priority(repo, tmp_path):
    write(repo, "ci/hosts.toml", HOSTS.replace('description = "first"', 'description = "first"\nnice = 10'))
    write(repo, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "work"
        hosts = ["a", "b"]
        run = 'sh -c "ps -o nice= -p \\$\\$" > "$PALLADION_ARTIFACTS/nice.txt"'
        [[job]]
        name = "bench"
        hosts = ["a"]
        timed = true
        run = 'sh -c "ps -o nice= -p \\$\\$" > "$PALLADION_ARTIFACTS/nice.txt"'
    """)
    r, status, rd = run(repo, tmp_path, "work", "bench")
    base = os.nice(0)  # the gate's own `unit` job runs this test niced
    seen = {(h, j): int((rd / h / j / "artifacts/nice.txt").read_text()) for h, j in (("a", "work"), ("b", "work"))}
    # a grandchild of the job is at the host's niceness (or ours if higher); the other host's at ours
    assert seen == {("a", "work"): max(base, 10), ("b", "work"): base}
    assert f"(nice {max(base, 10)})" in (rd / "a/work/log.txt").read_text()
    if base == 0:
        assert status[("bench", "a")] == "pass" and int((rd / "a/bench/artifacts/nice.txt").read_text()) == 0
    else:  # a timed job never runs below normal priority
        assert status[("bench", "a")] == "fail"
        assert "a timed job runs at normal priority" in (rd / "a/bench/log.txt").read_text() or \
            "normal priority" in r.stdout + r.stderr


def test_nice_is_a_niceness_and_timed_a_boolean(repo):
    write(repo, "ci/hosts.toml", HOSTS.replace('description = "first"', 'description = "first"\nnice = 25'))
    assert "nice is an integer from 0 to 19" in gate(repo, "list").stderr
    write(repo, "ci/hosts.toml", HOSTS)
    write(repo, "ci/jobs.d/k0.toml", '[[job]]\nname = "x"\nhosts = ["a"]\nrun = "true"\ntimed = "yes"\n')
    assert "timed is true or false" in gate(repo, "list").stderr


def test_the_compile_launcher_keeps_environment_names_that_are_not_shell_identifiers():
    """Cargo passes rustc CARGO_BIN_EXE_<binary>, and a binary's name may hold a hyphen. A
    launcher run by dash drops such a variable, and env!() then fails the compile."""
    name = "CARGO_BIN_EXE_pld-some-tool"
    for nice in ({}, {"PALLADION_SCCACHE_NICE": "10"}):
        env = {"PATH": os.environ["PATH"], "SCCACHE_DIR": "/c", "SCCACHE_SERVER_PORT": "4271",
               "PALLADION_SCCACHE_BIN": "/usr/bin/env", name: "/some/where", **nice}
        r = subprocess.run([str(REPO / "cmake/sccache-launch")], env=env, capture_output=True, text=True)
        assert r.returncode == 0, r.stderr
        assert f"{name}=/some/where" in r.stdout.splitlines()


def test_a_niced_entry_sends_its_compiles_to_a_niced_server_of_its_own(repo, tmp_path):
    write(repo, "ci/hosts.toml", HOSTS.replace('description = "first"', 'description = "first"\nnice = 10'))
    probe = 'env SCCACHE_DIR=/c SCCACHE_SERVER_PORT=4271 PALLADION_SCCACHE_BIN=/usr/bin/env {} sh -c ' \
            '"echo \\$SCCACHE_DIR \\$SCCACHE_SERVER_PORT"'.format(REPO / "cmake/sccache-launch")
    write(repo, "ci/jobs.d/k0.toml", f"""
        [[job]]
        name = "build"
        hosts = ["a", "b"]
        run = '{probe} > "$PALLADION_ARTIFACTS/server.txt"'
        [[job]]
        name = "bench"
        hosts = ["a"]
        timed = true
        run = '{probe} > "$PALLADION_ARTIFACTS/server.txt"'
    """)
    env = {**os.environ, "PALLADION_SCCACHE_NICE": "5"}  # inherited, and not ours to keep
    rd = tmp_path / "run"
    subprocess.run([str(repo / "tools/gate"), "run", "build", "bench", "--as", "a,b,c", "--run-dir", str(rd)],
                   cwd=repo, env={**env, "PALLADION_GATE_SLOTS_DIR": str(repo / ".slots")}, capture_output=True)
    seen = {(h, j): (rd / h / j / "artifacts/server.txt").read_text().split()
            for h, j in (("a", "build"), ("b", "build"), ("a", "bench")) if (rd / h / j / "artifacts/server.txt").exists()}
    level = max(10, os.nice(0))
    assert seen[("a", "build")] == [f"/c-nice{level}", str(4271 + level)]
    if os.nice(0) == 0:  # a gate that is itself niced routes every untimed entry to a niced server
        assert seen[("b", "build")] == ["/c", "4271"]
        assert seen[("a", "bench")] == ["/c", "4271"]
