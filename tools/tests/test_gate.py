"""tools/gate: job files, plans, dependencies, cross-host consumption, failure."""

import json
import os
import subprocess
import sys
import time
from pathlib import Path

import pytest
from conftest import REPO, run_group, sh, write

HOSTS = """
[host.a]
description = "first"
[host.b]
description = "second"
[host.c]
description = "where comparisons run"
"""


def gate(root, *args, check=False):
    # not the gate run or the GitHub runner these tests may run inside (GITHUB_ACTIONS sets the
    # hosted runner's own free-space floor: a test that wants it says so)
    env = {k: v for k, v in os.environ.items() if not k.startswith("PALLADION_GATE") and k != "GITHUB_ACTIONS"}
    env["PALLADION_GATE_SLOTS_DIR"] = str(root / ".slots")  # never wait on the machine's real slots
    return run_group([str(root / "tools/gate"), *args], cwd=root, env=env, check=check)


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


def test_a_jobs_python_writes_bytecode_to_the_runs_runtime_directory_not_the_checkout(repo, tmp_path):
    """The gate's own scripts run under PYTHONDONTWRITEBYTECODE (tools/lib/py); a job does not
    inherit it (issue #293): its bytecode goes under the run's runtime directory, which stays
    mode 700 for the daemons' sockets, and the checkout gets none."""
    write(repo, "probe_mod.py", "X = 1\n")
    write(repo, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "unit"
        hosts = ["a"]
        run = '''python3 -c "import probe_mod" && test -z "${PYTHONDONTWRITEBYTECODE:-}" &&
          test "$PYTHONPYCACHEPREFIX" = "$PALLADION_RUNTIME_DIR/pycache" &&
          ls "$PYTHONPYCACHEPREFIX$(pwd -P)"/probe_mod.*.pyc && test ! -e __pycache__ &&
          python3 -c "import os; print(oct(os.stat(os.environ[\'PALLADION_RUNTIME_DIR\']).st_mode & 0o777))" > "$PALLADION_ARTIFACTS/mode.txt"'''
    """)
    r, status, rd = run(repo, tmp_path, "unit", "--host", "a")
    assert status == {("unit", "a"): "pass"}, r.stdout + r.stderr + (rd / "a/unit/log.txt").read_text()
    assert (rd / "a/unit/artifacts/mode.txt").read_text().strip() == "0o700"
    run_id = json.loads((rd / "summary.json").read_text())["run_id"]
    sys.path.insert(0, str(REPO / "tools/lib"))
    import on as on_mod
    assert not Path(f"/tmp/pld-run-{on_mod.run_tag(run_id)}").exists()  # gone with the run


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


FILTERED = {"ci/jobs.d/k0.toml": """
        [[job]]
        name = "unit"
        hosts = ["a", "b"]
        run = "true"
        groups = ["premerge"]
        [[job]]
        name = "examples"
        hosts = ["b", "c"]
        run = "true"
        groups = ["premerge"]
    """, "ci/jobs.d/k1.toml": """
        [[job]]
        name = "unit"
        hosts = ["c"]
        run = "true"
        groups = ["premerge"]
    """}


def test_a_named_job_with_no_entry_on_the_chosen_hosts_is_refused(repo, tmp_path):
    for path, text in FILTERED.items():
        write(repo, path, text)
    r, status, rd = run(repo, tmp_path, "unit", "examples", "--host", "a")
    assert r.returncode != 0 and not (rd / "summary.json").exists(), r.stdout + r.stderr
    assert "examples has no entry on a: its entries run on b, c" in r.stderr


def test_a_job_whose_entries_the_host_filter_leaves_out_names_them(repo, tmp_path):
    for path, text in FILTERED.items():
        write(repo, path, text)
    r, status, rd = run(repo, tmp_path, "unit", "--host", "a")
    assert r.returncode == 0, r.stdout + r.stderr
    assert status == {("unit", "a"): "pass"}
    assert "1 left out by --host (unit from ci/jobs.d/k1.toml on c)" in r.stdout
    left = json.loads((rd / "summary.json").read_text())["left_out"]
    assert left == [{"job": "unit", "entry": "ci/jobs.d/k1.toml", "hosts": ["c"]}]
    # with every host of the job chosen, nothing is left out and nothing is said
    r, _, rd = run(repo, tmp_path, "unit", "--host", "a,c")
    assert "left out" not in r.stdout
    assert json.loads((rd / "summary.json").read_text())["left_out"] == []


def test_a_group_narrowed_by_the_host_filter_reports_what_it_left_out(repo, tmp_path):
    for path, text in FILTERED.items():
        write(repo, path, text)
    r, status, rd = run(repo, tmp_path, "premerge", "--host", "a")
    assert r.returncode == 0, r.stdout + r.stderr  # a narrowed group is not a failure
    assert status == {("unit", "a"): "pass"}
    assert (r.stdout.splitlines()[-1] ==
            "gate: 2 left out by --host (unit from ci/jobs.d/k1.toml on c; examples from ci/jobs.d/k0.toml on b, c)")
    left = json.loads((rd / "summary.json").read_text())["left_out"]
    assert {(e["job"], e["entry"]) for e in left} == {("unit", "ci/jobs.d/k1.toml"), ("examples", "ci/jobs.d/k0.toml")}


def test_a_group_that_the_host_filter_empties_still_ends_on_what_it_left_out(repo, tmp_path):
    for path, text in FILTERED.items():
        write(repo, path, text)
    write(repo, "ci/jobs.d/k2.toml", '[[job]]\nname = "late"\nhosts = ["c"]\nrun = "true"\ngroups = ["xb"]\n')
    r, status, _ = run(repo, tmp_path, "xb", "--host", "a")
    assert r.returncode == 0 and status == {}, r.stdout + r.stderr
    assert r.stdout.splitlines()[-1] == "gate: 1 left out by --host (late from ci/jobs.d/k2.toml on c)"


def test_the_hosted_runner_keeps_its_own_free_space_floor(repo, tmp_path):
    write(repo, "ci/hosts.toml", HOSTS.replace("[host.b]", 'machine = "big"\n[machine.big]\nssh = "nowhere"\n'
                                               'min_free_gb = 1000000\n[host.b]'))
    write(repo, "ci/jobs.d/k0.toml", '[[job]]\nname = "build"\nhosts = ["a"]\nrun = "true"\n')
    r, status, _ = run(repo, tmp_path, "build")
    assert status[("build", "a")] == "fail" and "needs 1e+06" in r.stdout  # here, a's machine's floor
    env = {"GITHUB_ACTIONS": "true"}
    rd = tmp_path / "hosted"
    r = run_group([str(repo / "tools/gate"), "run", "build", "--as", "a", "--no-remote", "--run-dir", str(rd)],
                  cwd=repo,
                  env={**{k: v for k, v in os.environ.items() if not k.startswith("PALLADION_GATE")}, **env,
                       "PALLADION_GATE_SLOTS_DIR": str(repo / ".slots")})
    assert r.returncode == 0, r.stdout + r.stderr  # on GitHub's runner, the runner's own floor


def test_a_hosted_run_says_what_fills_the_machine(repo, tmp_path):
    proc = tmp_path / "proc"
    write(proc, "meminfo", "MemTotal: 16777216 kB\nMemAvailable: 1572864 kB\nSwapTotal: 4194304 kB\nSwapFree: 1048576 kB\nHugePages_Total: 0\n")
    for pid, name, anon, shared in (1, "init", 9000, 0), (7, "pld_fold", 11534336, 0), (8, "python3", 524288, 0), (9, "python3", 262144, 262144):
        write(proc, f"{pid}/status", f"Name:\t{name}\nVmRSS:\t9 kB\nRssAnon:\t{anon} kB\nRssShmem:\t{shared} kB\n")
    write(proc, "11/status", "Name:\tkthread\n")
    sys.path.insert(0, str(REPO / "tools/lib"))
    import gate as lib
    assert lib.memory_says(proc) == "14.5 of 16.0 GB in use, 3.0 GB swapped; pld_fold 11.0, python3 1.0"
    write(repo, "ci/jobs.d/k0.toml", '[[job]]\nname = "build"\nhosts = ["a"]\nrun = "sleep 1"\n')
    for hosted in (False, True):
        r = run_group([str(repo / "tools/gate"), "run", "build", "--as", "a", "--no-remote", "--run-dir", str(tmp_path / f"r{hosted}")], cwd=repo,
                      env={**{k: v for k, v in os.environ.items() if not k.startswith("PALLADION_GATE") and k != "GITHUB_ACTIONS"},
                           **({"GITHUB_ACTIONS": "true"} if hosted else {}), "PALLADION_GATE_SLOTS_DIR": str(repo / ".slots")})
        assert r.returncode == 0 and ("gate: memory: " in r.stdout) == (hosted and Path("/proc/meminfo").is_file()), r.stdout + r.stderr


def test_a_later_run_in_the_same_directory_leaves_no_earlier_pass_to_resume(repo, tmp_path):
    write(repo, "ci/jobs.d/k0.toml", '[[job]]\nname = "build"\nhosts = ["a"]\nrun = "true"\n')
    r, status, rd = run(repo, tmp_path, "build")
    assert status[("build", "a")] == "pass"
    write(repo, "ci/hosts.toml", HOSTS.replace("[host.b]", "min_free_gb = 1000000\n[host.b]"))
    r, status, rd = run(repo, tmp_path, "build")  # fails before it runs: nothing of its own is written
    assert status[("build", "a")] == "fail"
    write(repo, "ci/hosts.toml", HOSTS)
    r, status, rd = run(repo, tmp_path, "build", "--resume")
    assert status[("build", "a")] == "pass" and "resumed" not in r.stdout, r.stdout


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
    assert r.returncode != 0 and "no other filter goes with it" in r.stderr
    r = gate(repo, "run", "premerge", "--post")
    assert r.returncode != 0 and "clean worktree" in r.stderr


@pytest.mark.parametrize("ends", ["true", "false"])
def test_a_job_ahead_of_others_goes_before_them_in_a_run_of_both_and_a_fault_of_it_skips_them(repo, tmp_path, ends):
    write(repo, "ci/jobs.d/k0.toml", f"""
        [[job]]
        name = "draw"
        hosts = ["a", "b"]
        run = "date +%s%N > $PALLADION_ARTIFACTS/at"
        groups = ["premerge"]
        [[job]]
        name = "other"
        hosts = ["a"]
        run = "true"
        groups = ["premerge"]
        [[job]]
        name = "check"
        hosts = ["a"]
        run = "sleep 0.1; date +%s%N > $PALLADION_ARTIFACTS/at; {ends}"
        groups = ["premerge"]
        ahead_of = ["draw"]
    """)
    r, status, rd = run(repo, tmp_path, "premerge")
    well = ends == "true"
    assert status == {("draw", "a"): "pass" if well else "skip", ("draw", "b"): "pass", ("other", "a"): "pass",
                      ("check", "a"): "pass" if well else "fail"}, r.stdout
    if well:
        assert (rd / "a/check/artifacts/at").read_text() < (rd / "a/draw/artifacts/at").read_text()
    r, status, _ = run(repo, tmp_path / "alone", "draw")
    assert status == {("draw", "a"): "pass", ("draw", "b"): "pass"}, r.stdout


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
    ('[[job]]\nname = "x"\nhosts = ["a"]\nrun = "true"\nahead_of = ["nope"]\n', "is ahead of 'nope', no job of its hosts"),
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


def test_land_reads_another_revisions_hosts_and_the_gate_only_its_own(repo):
    import sys
    sys.path.insert(0, str(REPO / "tools/lib"))
    import gate as gate_mod
    old = HOSTS.replace('description = "first"', 'description = "first"\nnice = 10\nquiet_file = "~/q"')
    cfg = gate_mod.load_config(repo, {"ci/hosts.toml": old})  # how land reads trunk's and the candidate's
    assert set(cfg.hosts) == {"a", "b", "c"}
    write(repo, "ci/hosts.toml", old)
    assert "keys ['nice', 'quiet_file']" in gate(repo, "list").stderr


def test_a_run_id_is_one_word(repo):
    r = gate(repo, "exec", "x", "--host", "a", "--run-id", "r1\n")
    assert r.returncode != 0 and "bad run id" in r.stderr


def test_timed_is_a_boolean(repo):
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


def test_the_compile_cache_server_gets_a_fixed_temporary_directory_of_its_own(tmp_path):
    """The server keeps the TMPDIR of the compile that starts it. A caller's TMPDIR that its
    run later removes would strand the server, so the launcher sets one beside the cache
    directory of the server the compile goes to, and creates it."""
    cache = tmp_path / "sccache"
    for nice, want in (({}, f"{cache}-tmp"), ({"PALLADION_SCCACHE_NICE": "10"}, f"{cache}-nice10-tmp")):
        env = {"PATH": os.environ["PATH"], "SCCACHE_DIR": str(cache), "SCCACHE_SERVER_PORT": "4271",
               "PALLADION_SCCACHE_BIN": "/usr/bin/env", "TMPDIR": str(tmp_path / "gone"), **nice}
        r = subprocess.run([str(REPO / "cmake/sccache-launch")], env=env, capture_output=True, text=True)
        assert r.returncode == 0, r.stderr
        assert f"TMPDIR={want}" in r.stdout.splitlines()
        assert os.path.isdir(want)


def test_a_gate_run_niced_sends_its_compiles_to_a_niced_server_and_fails_a_timed_job(repo, tmp_path):
    """Jobs run at the gate's own priority. Started niced by hand, the gate passes its
    niceness to the compiler cache (cmake/sccache-launch) and refuses to time anything."""
    probe = 'env SCCACHE_DIR=/c SCCACHE_SERVER_PORT=4271 PALLADION_SCCACHE_BIN=/usr/bin/env {} sh -c ' \
            '"echo \\$SCCACHE_DIR \\$SCCACHE_SERVER_PORT \\$(ps -o nice= -p \\$\\$)"'.format(REPO / "cmake/sccache-launch")
    write(repo, "ci/jobs.d/k0.toml", f"""
        [[job]]
        name = "build"
        hosts = ["a"]
        run = '{probe} > "$PALLADION_ARTIFACTS/server.txt"'
        [[job]]
        name = "bench"
        hosts = ["a"]
        timed = true
        run = '{probe} > "$PALLADION_ARTIFACTS/server.txt"'
    """)
    env = {**os.environ, "PALLADION_SCCACHE_NICE": "5",  # inherited, and not ours to keep
           "PALLADION_GATE_SLOTS_DIR": str(repo / ".slots")}
    seen, levels = {}, {}
    for extra in (0, 10):
        rd = tmp_path / f"run{extra}"
        r = run_group(["nice", "-n", str(extra), str(repo / "tools/gate"), "run", "build", "bench", "--as", "a",
                       "--run-dir", str(rd)], cwd=repo, env=env)
        level = min(os.nice(0) + extra, 19)
        server = (rd / "a/build/artifacts/server.txt").read_text().split()
        if level <= 0:  # GitHub's macOS runner starts its jobs at -10: raised, not niced
            assert server == ["/c", "4271", str(level)], r.stdout + r.stderr
            assert (rd / "a/bench/artifacts/server.txt").read_text().split() == ["/c", "4271", str(level)]
        else:
            assert server == [f"/c-nice{level}", str(4271 + level), str(level)], r.stdout + r.stderr
            assert "a timed job runs at normal priority" in r.stdout
        seen[extra], levels[extra] = server, level
    # Run by hand at nice 19 (palladion-cpu's rule), both runs are capped at 19 and the same.
    assert (seen[0] != seen[10]) == (levels[0] != levels[10])


def test_the_preflight_finds_the_install_for_the_runs_lock(tmp_path, monkeypatch):
    """The remote half of the check before a machine's first job, run here in a shell."""
    import sys
    sys.path.insert(0, str(REPO / "tools/lib"))
    import gate as gate_mod
    home = tmp_path / "home"
    (home / ".local/share/palladion-deps/linux-x86_64/abc123").mkdir(parents=True)
    # The fake machine's own boot id, so the answer does not depend on whether this host has one.
    monkeypatch.setattr(gate_mod, "BOOT_ID", "$HOME/boot_id")
    cmd = gate_mod.preflight_command("abc123")

    def probe(**env):
        r = subprocess.run(["bash", "-c", cmd], capture_output=True, text=True, check=True,
                           env={"PATH": os.environ["PATH"], "HOME": str(home), **env})
        return r.stdout.splitlines()

    lines = probe()
    assert len(lines[0].split()) >= 4 and lines[1:] == []  # the directory, but no published install
    (home / "boot_id").write_text("b-1\n")
    assert probe()[1:] == ["boot b-1"]
    (home / ".local/share/palladion-deps/linux-x86_64/abc123/env.sh").write_text("")
    assert probe()[1:] == ["install-ok", "boot b-1"]
    assert probe(PALLADION_DEPS=str(tmp_path / "elsewhere"))[1:] == ["boot b-1"]
    runs = home / ".local/share/palladion-gate/runs"  # a run past KEEP_RUNS_DAYS goes before the disk is read
    for name, age_days in (("old", gate_mod.KEEP_RUNS_DAYS + 1), ("new", gate_mod.KEEP_RUNS_DAYS - 1)):
        (runs / name / "h/j/artifacts.over-cap").mkdir(parents=True)
        t = time.time() - age_days * 86400
        os.utime(runs / name, (t, t))
    probe()
    assert sorted(x.name for x in runs.iterdir()) == ["new"]
    with pytest.raises(SystemExit):
        gate_mod.preflight_command("abc; rm -rf ~")


def test_a_remote_machine_without_the_install_fails_before_any_job(monkeypatch):
    import sys
    sys.path.insert(0, str(REPO / "tools/lib"))
    import gate as gate_mod
    df = "/dev/disk 100000000 1 90000000 1% /home/x/c1\n"
    for out, want in ((df + "install-ok\n", ("", "")),
                      (df, ("fail", "l4 has no dependency install for this lock (abc123): run `tools/on l4 tools/bootstrap`")),
                      ("/dev/disk 1 1 1000 1% /x\ninstall-ok\n", ("fail", "some-alias has 0 GB free, needs 20"))):
        monkeypatch.setattr(gate_mod, "bounded", lambda cmd, t, out=out: subprocess.CompletedProcess(cmd, 0, out, ""))
        kind, why = gate_mod.Machine("some-alias", "some-alias").preflight(20, "l4", "abc123", reach="l4")
        assert kind == want[0] and why.startswith(want[1]) and (want[1] or why == ""), why


def test_a_sync_is_refused_while_a_gate_run_uses_the_worktrees_checkouts(repo, tmp_path):
    import fcntl
    home = tmp_path / "home"
    lock = home / ".local/share/palladion-gate/live" / f"{repo.name}.lock"
    lock.parent.mkdir(parents=True)
    write(repo, "ci/hosts.toml", HOSTS.replace('description = "first"', 'description = "first"\nssh = "nowhere.invalid"'))
    write(repo, "ci/jobs.d/k0.toml", '[[job]]\nname = "x"\nhosts = ["a"]\nrun = "true"\n')
    env = {k: v for k, v in os.environ.items() if not k.startswith("PALLADION_GATE")}
    env["HOME"] = str(home)

    def on(*args, **extra):
        return run_group([str(repo / "tools/on"), *args], cwd=repo, env={**env, **extra}, timeout=120)

    with open(lock, "w") as f:
        fcntl.flock(f, fcntl.LOCK_EX)
        f.write("run 20261208-000000-wt-abc-1 nowhere.invalid")
        f.flush()
        for args in (("a", "true"), ("a", "--commit", "HEAD", "true"), ("nowhere.invalid", "true")):
            r = on(*args)
            assert r.returncode != 0 and "run 20261208-000000-wt-abc-1 is using ~/c1/wt on" in r.stderr, r.stderr
        # a machine the run does not use, --no-sync, and the run's own syncs go ahead (and then fail to
        # reach the made-up machine)
        assert "is using" not in on("elsewhere.invalid", "true").stderr
        assert "is using" not in on("a", "--no-sync", "true").stderr
        assert "is using" not in on("a", "true", PALLADION_GATE_LIVE_RUN="20261208-000000-wt-abc-1").stderr
        # a second gate run from this worktree is refused before it reaches any machine
        r = run_group([str(repo / "tools/gate"), "run", "x", "--run-dir", str(tmp_path / "run")], cwd=repo,
                      env={**env, "PALLADION_GATE_SLOTS_DIR": str(repo / ".slots")})
        assert r.returncode != 0 and "run 20261208-000000-wt-abc-1 is using this worktree's checkouts" in r.stderr
    r = on("a", "true")  # free again: the sync starts (and cannot reach the machine)
    assert r.returncode != 0 and "is using" not in r.stderr


def test_an_unfetched_job_counts_as_passed_on_its_hosts_status(monkeypatch):
    import sys
    from types import SimpleNamespace
    sys.path.insert(0, str(REPO / "tools/lib"))
    import gate as gate_mod
    cfg = SimpleNamespace(hosts={"l4": {"status": "premerge (l4)"}, "cross": {"status": "premerge (cross)"}})
    n = lambda job, host, status: SimpleNamespace(job=job, host=host, status=status, reason="")  # noqa: E731
    nodes = {1: n("build", "l4", "pass"), 2: n("replay", "l4", "unfetched"), 3: n("compare", "cross", "skip")}
    posted = []
    monkeypatch.setattr(gate_mod.subprocess, "run", lambda cmd, **k: posted.append(cmd) or
                        subprocess.CompletedProcess(cmd, 0, "", ""))
    gate_mod.post_statuses(cfg, nodes, ["l4", "cross"], [], "abc")
    got = {next(a[8:] for a in c if a.startswith("context=")): (next(a[6:] for a in c if a.startswith("state=")),
                                                                next(a[12:] for a in c if a.startswith("description=")))
           for c in posted}
    assert got == {"premerge (l4)": ("success", "2 job(s) passed; artifacts of replay not fetched"),
                   "premerge (cross)": ("failure", "failed: compare")}


def test_a_stopped_run_kills_its_transfers_in_flight(tmp_path):
    import sys
    import threading
    import time
    sys.path.insert(0, str(REPO / "tools/lib"))
    import gate as gate_mod
    out = {}
    # The stop comes once the transfer's child is running: a group signalled while its shell is
    # still forking can miss the new child (seen on macOS under load), which then holds the pipes.
    started = tmp_path / "started"
    t = threading.Thread(target=lambda: out.setdefault("r", gate_mod.bounded(
        ["sh", "-c", 'sleep 60 & : > "$1"; wait', "-", str(started)], 120)))
    t0 = time.time()
    t.start()
    while not (gate_mod.IN_FLIGHT and started.exists()) and time.time() - t0 < 10:
        time.sleep(0.01)
    gate_mod.stop_in_flight()
    t.join(10)
    assert not t.is_alive() and out["r"].returncode != 0 and time.time() - t0 < 10
    try:  # and nothing starts after it
        assert gate_mod.bounded(["true"], 10).stderr == "the run is stopping\n"
    finally:
        gate_mod.STOPPING.clear()


def test_a_tool_under_test_leaves_nothing_of_its_group_behind(tmp_path):
    pid_file = tmp_path / "pid"
    with pytest.raises(subprocess.TimeoutExpired):
        run_group(["bash", "-c", f'sleep 60 & echo $! > "{pid_file}"; wait'], timeout=2)
    pid = int(pid_file.read_text())
    for _ in range(100):
        try:
            os.kill(pid, 0)
        except ProcessLookupError:
            return
        time.sleep(0.05)
    raise AssertionError(f"the tool's child {pid} outlived its call")
