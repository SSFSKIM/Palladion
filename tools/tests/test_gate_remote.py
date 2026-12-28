"""tools/gate over "ssh": the remote path end to end, with ssh and rsync replaced by
stand-ins (fake_remote/) for which the remote machine is this one at a temporary $HOME."""

import contextlib
import json
import os
import shutil
import signal
import subprocess
import sys
from pathlib import Path

import pytest
from conftest import REPO, run_group, write

sys.path.insert(0, str(REPO / "tools/lib"))
import machine_queue  # noqa: E402

FAKES = Path(__file__).resolve().parent / "fake_remote"
# A machine that stops answering is given up on this many seconds after the last contact (the
# gate's 15 minutes would hold a test that long); a detached node nobody follows ends itself twice
# this long after its last follow.
RECONNECT_S = "8"
HOSTS = """
[host.r]
description = "a machine reached over ssh"
ssh = "fakehost"
[host.c]
description = "this machine"
"""


@pytest.fixture
def remote(checkout, tmp_path):
    home = tmp_path / "home"
    home.mkdir()
    write(checkout, "ci/hosts.toml", HOSTS)
    env = {k: v for k, v in os.environ.items() if not k.startswith(("PALLADION", "FAKE_"))}
    env.update(HOME=str(home), PATH=f"{FAKES}:{env['PATH']}", FAKE_REAL_RSYNC=shutil.which("rsync"),
               PALLADION_GATE_SLOTS_DIR=str(tmp_path / "slots"), PALLADION_GATE_RECONNECT_S=RECONNECT_S)
    sh = lambda *a: subprocess.run([str(checkout / "tools/env"), *a], cwd=checkout, env=env,  # noqa: E731
                                   capture_output=True, text=True, check=True).stdout.strip()
    install = home / ".local/share/palladion-deps" / sh("--platform") / sh("--lock-hash")
    install.mkdir(parents=True)
    (install / "env.sh").write_text("")
    return checkout, home, env, install


def run(checkout, tmp_path, env, *names, **extra):
    rd = tmp_path / "run"
    r = run_group([str(checkout / "tools/gate"), "run", *names, "--as", "c", "--run-dir", str(rd)],
                  cwd=checkout, env={**env, **extra})
    summary = json.loads((rd / "summary.json").read_text()) if (rd / "summary.json").exists() else {"nodes": []}
    return r, {(n["job"], n["host"]): (n["status"], n["reason"]) for n in summary["nodes"]}, rd


JOBS = """
[[job]]
name = "x"
hosts = ["r"]
run = 'echo made > "$PALLADION_ARTIFACTS/out.txt"'
[[job]]
name = "same-host"
hosts = ["r"]
needs = ["x"]
run = 'test -f "$PALLADION_ARTIFACTS/../../x/artifacts/out.txt"'
[[job]]
name = "consumer"
hosts = ["c"]
consumes = [{ job = "x", hosts = ["r"] }]
run = 'cat "$PALLADION_GATE_INPUTS/x/r/out.txt"'
"""


def test_a_remote_job_runs_and_its_artifacts_come_back(remote, tmp_path):
    checkout, home, env, _ = remote
    write(checkout, "ci/jobs.d/k0.toml", JOBS)
    r, status, rd = run(checkout, tmp_path, env, "consumer", "same-host")
    assert {k: s for k, (s, _) in status.items()} == {("x", "r"): "pass", ("same-host", "r"): "pass",
                                                      ("consumer", "c"): "pass"}, r.stdout + r.stderr
    assert (rd / "r/x/artifacts/out.txt").read_text() == "made\n"


def test_a_passed_job_whose_artifacts_do_not_come_back_is_unfetched(remote, tmp_path):
    checkout, home, env, _ = remote
    write(checkout, "ci/jobs.d/k0.toml", JOBS)
    r, status, rd = run(checkout, tmp_path, env, "consumer", "same-host", FAKE_RSYNC_FAIL_FETCH="1")
    assert status[("x", "r")][0] == "unfetched", r.stdout + r.stderr
    assert "its job passed; its artifacts (0.0 MiB) could not be fetched from fakehost" in status[("x", "r")][1]
    assert status[("same-host", "r")][0] == "unfetched"  # it ran: x's artifacts are on that machine
    assert status[("consumer", "c")] == ("skip", "needs x@r (unfetched)")
    assert r.returncode == 1 and "[UNFETCHED] x@r" in r.stdout and ", 2 unfetched;" in r.stdout, r.stdout


BIG = """
[[job]]
name = "big"
hosts = ["r", "c"]
run = 'truncate -s 129M "$PALLADION_ARTIFACTS/frames.raw"; printf "a last line without its newline"'
"""
OVER = "its artifacts are 129.0 MiB, over the cap of 128 MiB, so none are copied"


def test_artifacts_over_the_cap_fail_the_node_before_any_copy_and_stay_on_the_machine(remote, tmp_path):
    checkout, home, env, _ = remote
    write(checkout, "ci/jobs.d/k0.toml", BIG)
    r, status, rd = run(checkout, tmp_path, env, "big", GITHUB_ACTIONS="false")
    [there] = (home / ".local/share/palladion-gate/runs").glob("*/r/big/artifacts.over-cap")
    assert status == {
        ("big", "r"): ("fail", f"{OVER}; fakehost keeps them in ~/{there.relative_to(home)} for 14 days"),
        ("big", "c"): ("fail", f"{OVER}; this machine keeps them in {rd}/c/big/artifacts.over-cap for 14 days"),
    }, r.stdout + r.stderr
    assert "/artifacts/" not in (home / "rsync.log").read_text()
    assert list((rd / "c/big/artifacts").iterdir()) == []  # nothing left for CI to upload
    for kept in (there, rd / "c/big/artifacts.over-cap"):  # a measurement a named fetch can still read
        assert (kept / "frames.raw").stat().st_size == 129 * 2**20


def test_the_hosted_runner_keeps_no_over_cap_artifacts(remote, tmp_path):
    checkout, home, env, _ = remote
    write(checkout, "ci/jobs.d/k0.toml", BIG.replace('hosts = ["r", "c"]', 'hosts = ["c"]'))
    r, status, rd = run(checkout, tmp_path, env, "big", GITHUB_ACTIONS="true")
    assert status == {("big", "c"): ("fail", OVER)}, r.stdout + r.stderr
    assert sorted(x.name for x in (rd / "c/big").iterdir() if x.name.startswith("artifacts")) == ["artifacts"]


def test_a_machine_without_the_install_for_the_lock_runs_nothing(remote, tmp_path):
    checkout, home, env, install = remote
    (install / "env.sh").unlink()
    write(checkout, "ci/jobs.d/k0.toml", JOBS)
    r, status, rd = run(checkout, tmp_path, env, "x")
    assert status[("x", "r")][0] == "fail" and "no dependency install for this lock" in status[("x", "r")][1]
    assert "tools/on r tools/bootstrap" in status[("x", "r")][1]
    assert not (home / "c1").joinpath("wt").exists()  # nothing synced, nothing run


def test_the_runs_own_syncs_pass_under_its_hold_and_the_hold_ends_with_it(remote, tmp_path):
    checkout, home, env, _ = remote
    write(checkout, "ci/jobs.d/k0.toml", JOBS)
    r, status, rd = run(checkout, tmp_path, env, "x")
    assert status[("x", "r")][0] == "pass", r.stdout + r.stderr
    lock = home / ".local/share/palladion-gate/live/wt.lock"
    assert lock.read_text().split()[0] == "run" and lock.read_text().split()[2:] == ["fakehost"]
    r = run_group([str(checkout / "tools/on"), "r", "true"], cwd=checkout, env=env)
    assert r.returncode == 0, r.stderr  # free once the run ended


def test_a_run_whose_reader_goes_away_still_ends(remote, tmp_path):
    """A run printing to a reader that went away (the test or terminal that started it was
    killed) ends: the worker the broken pipe stops fails its machine's nodes, so the consumer's
    worker does not wait on them for ever."""
    checkout, _, env, _ = remote
    write(checkout, "ci/jobs.d/k0.toml", JOBS.replace("run = 'echo made", "run = 'sleep 2; echo made"))
    p = subprocess.Popen([str(checkout / "tools/gate"), "run", "consumer", "same-host", "--as", "c",
                          "--run-dir", str(tmp_path / "run")], cwd=checkout, env=env,
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT, start_new_session=True)
    try:
        assert any(x.startswith(b"gate: run ") for x in iter(p.stdout.readline, b""))  # on GitHub its line on memory may be first
        p.stdout.close()  # before any node reports
        assert p.wait(timeout=120) == 1  # a failure, never a pass or a loss
        summary = json.loads((tmp_path / "run/summary.json").read_text())  # and the run still recorded itself
        assert summary["gate_errors"] and "BrokenPipeError" in summary["gate_errors"][0]
    finally:
        with contextlib.suppress(ProcessLookupError):
            os.killpg(p.pid, signal.SIGKILL)


def test_a_landings_jobs_say_so_in_the_machines_queue(remote, tmp_path):
    """`--landing` reaches the node on the machine (a job reads its own slot's entry there), `hold`
    too, and `queue` reads that machine's."""
    checkout, home, env, _ = remote
    write(checkout, "ci/jobs.d/k0.toml", '[[job]]\nname = "x"\nhosts = ["r"]\ntimeout = 7\n'
          "run = 'cp \"$PALLADION_GATE_SLOTS_DIR/queue/running-0\" \"$PALLADION_ARTIFACTS/who\"'\n")
    for flags, landing in ((), False), (("--landing",), True):
        r, status, rd = run(checkout, tmp_path, env, "x", *flags)
        assert status[("x", "r")][0] == "pass", r.stdout + r.stderr
        who = json.loads((rd / "r/x/artifacts/who").read_text())
        assert (who["landing"], who["job"], who["limit_min"]) == (landing, "x", 7) and who["run"], who
        shutil.rmtree(rd)
    r = run_group([str(checkout / "tools/gate"), "hold", "r", "--landing", "--timeout", "3", "--",
                   'cat "$PALLADION_GATE_SLOTS_DIR/queue/running-0"'], cwd=checkout, env=env)
    assert r.returncode == 0 and '"job": "hold", "limit_min": 3.0, "landing": true' in r.stdout, r.stdout + r.stderr
    assert not (tmp_path / "slots/queue/landing").exists()  # neither left the machine kept for it
    q = machine_queue.Queue(tmp_path / "slots")
    with q.ticket(machine_queue.Who("a-run", "j", 4)):
        r = run_group([str(checkout / "tools/gate"), "queue", "r"], cwd=checkout, env=env)
    assert r.returncode == 0 and "running  nothing" in r.stdout and "j of a-run (limit 4 min)" in r.stdout, r
