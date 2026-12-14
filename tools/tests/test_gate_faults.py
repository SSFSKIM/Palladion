"""The gate's fault matrix: every remote call site of a run, and at each a link that fails (ssh's
255, or rsync's 16 over a link ssh_relay saw break), one that stalls, a stop (SIGTERM to the driver
at that call), and the call replayed late, after a newer attempt of the run has begun there (a dead
driver's call still in flight). Three invariants hold in every cell:

- once the driver has stopped or ended, the machine's gate slot is free and the run's line gone;
- a machine that answers is never lost (every fault here is transient);
- no node runs after its stop, or beside a newer attempt's (whose node a late call never ends).

The machine is this one at a home of its own (fake_remote/ssh and rsync, which inject the faults:
fake_remote/inject.py), with bounds shortened so that a stall costs seconds."""

import contextlib
import fcntl
import json
import os
import shutil
import signal
import subprocess

import pytest
from conftest import REPO, run_group, write
from test_gate_hosts import HOSTS, commit_all, end_nodes, gate_lib, gone, pid_files, wait_for, world  # noqa: F401, F811

SITES = {  # where a run reaches the machine: the tool, and what only that call's command line holds
    "start": ("ssh", "--detach"),
    "follow": ("ssh", "tools/gate follow"),
    "reap": ("ssh", "tools/gate reap"),
    "release": ("ssh", "tools/gate release"),
    "sync-probe": ("ssh", "bash -s"),
    "sync-copy": ("rsync", "--files-from"),
    "manifest": ("ssh", ".pld-sync-manifest.new"),
    "inputs": ("rsync", "/inputs/"),
    "fetch": ("rsync", "/artifacts/"),
    "blobs": ("ssh", "tools/gate blobs receive"),
}
FAULTS = ("255", "stall", "signal", "replay")

JOBS = """
[[job]]
name = "make"
hosts = ["g"]
blobs = "ci/blobs/t.json"
run = 'test "$(cat "$PALLADION_GATE_BLOBS/data.bin")" = hello-blob; echo made > "$PALLADION_ARTIFACTS/out.txt"'

[[job]]
name = "use"
hosts = ["x"]
consumes = [{ job = "make", hosts = ["g"] }]
run = 'if [ -n "$FAIL_FIRST" ] && [ ! -e "$FAKE_MACHINES/again" ]; then touch "$FAKE_MACHINES/again"; exit 1; fi; echo $$ >> "$FAKE_MACHINES/jobs.pid"; sleep "${HOLD:-0}"; cat "$PALLADION_GATE_INPUTS/make/g/out.txt" > "$PALLADION_ARTIFACTS/seen.txt"'
"""


@pytest.fixture
def matrix(world, tmp_path):
    checkout, machines, env = world
    line = tmp_path / "ci-quiet.d/palladion"
    line.parent.mkdir()
    write(checkout, "ci/hosts.toml", HOSTS.replace('ssh = "main"\nslots = 2', 'ssh = "main"\nslots = 1\n'
                                                   f'announce_file = "{line}"'))
    write(checkout, "ci/jobs.d/k0.toml", JOBS)
    shutil.copytree(REPO / "python/palladion_materializer/src/palladion_materializer",
                    checkout / "python/palladion_materializer/src/palladion_materializer",
                    ignore=shutil.ignore_patterns("__pycache__"))
    env = {**env, "PALLADION_BLOB_ROOT": str(tmp_path / "local-store"), "PALLADION_GATE_RECONNECT_S": "30",
           "PALLADION_GATE_ATTEMPT_S": "15"}
    src = tmp_path / "data.bin"
    src.write_bytes(b"hello-blob")
    r = run_group([str(checkout / "tools/gate"), "blobs", "add", "ci/blobs/t.json", "data.bin", str(src)],
                  cwd=checkout, env=env)
    assert r.returncode == 0, r.stderr
    commit_all(checkout, env)  # a clean run: its nodes check the commit their checkout carries
    return checkout, machines, env, line


def start_run(checkout, machines, env, rd, *extra):
    p = subprocess.Popen([str(checkout / "tools/gate"), "run", "use", "--as", "c", "--host", "g,x", "--machine",
                          "g=main", "--run-dir", str(rd), *extra], cwd=checkout, env=env,
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, start_new_session=True)
    (machines / "driver.pid").write_text(str(p.pid))
    return p


def held(machines, line) -> list[str]:
    """What of the run is still held on the machine: its slot, its line, a node or a job."""
    out = []
    slot = machines / "main/.local/share/palladion-gate/slots/0.lock"
    if slot.exists():
        with open(slot) as f:
            try:
                fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError:
                out.append("the slot")
    if line.exists():
        out.append(f"the line: {line.read_text()!r}")
    g = gate_lib()
    for p in machines.glob("main/.local/share/palladion-gate/runs/*/*/*/.exec-*.pid"):
        if g.detached_running(p):
            out.append(f"node {p}")
    jobs = machines / "jobs.pid"
    for pid in (jobs.read_text().split() if jobs.exists() else []):
        if not gone(int(pid), within=10):
            out.append(f"job {pid}")
    return out


LOST_WORDS = ("[LOST]", "did not answer again within", "did not come back within", "was lost")


@pytest.mark.parametrize("fault", FAULTS)
@pytest.mark.parametrize("site", SITES)
def test_the_fault_matrix(matrix, tmp_path, site, fault):
    checkout, machines, env, line = matrix
    tool, needle = SITES[site]
    rd = tmp_path / "run"
    rule = {"tool": tool, "host": "main", "site": needle, "fault": "capture" if fault == "replay" else fault}
    (machines / "inject.json").write_text(json.dumps([rule]))
    try:
        if fault == "replay":
            replay_cell(checkout, machines, env, line, rd, site)
            return
        p = start_run(checkout, machines, env, rd)
        out, _ = p.communicate(timeout=600)
        injected = (machines / "injected.log").read_text() if (machines / "injected.log").exists() else ""
        assert f"{tool} main {rule['fault']} {needle}" in injected, f"the fault never met its call site\n{out}"
        assert not any(w in out for w in LOST_WORDS), out  # a machine that answers is never lost
        if fault == "signal":
            assert p.returncode == 143, out
        else:  # a transient fault costs a retry, not the run
            s = json.loads((rd / "summary.json").read_text())
            assert p.returncode == 0 and not s["lost"], out
            assert [n["status"] for n in s["nodes"]] == ["pass", "pass"], out
        assert held(machines, line) == [], out
    finally:
        end_nodes(machines)
        jobs = machines / "jobs.pid"
        for pid in (jobs.read_text().split() if jobs.exists() else []):
            with contextlib.suppress(ProcessLookupError, ValueError):
                os.kill(int(pid), signal.SIGKILL)


def replay_cell(checkout, machines, env, line, rd, site):
    """Attempt 1 runs whole, its call at the site kept; its consumer fails, so attempt 2 (a resume)
    runs that again, and holds its slot a while. The kept call is replayed then: attempt 2's node
    must run on undisturbed to its pass, and nothing of either attempt may be left running."""
    env = {**env, "FAIL_FIRST": "1", "HOLD": "8"}
    p = start_run(checkout, machines, env, rd)
    out1, _ = p.communicate(timeout=600)
    captured = machines / "captured.json"
    assert captured.exists(), f"attempt 1 never made the call\n{out1}"
    call = json.loads(captured.read_text().splitlines()[0])
    (machines / "inject.json").write_text("[]")
    p = start_run(checkout, machines, env, rd, "--resume")
    g = gate_lib()
    try:
        assert wait_for(lambda: any(g.epoch_of(f) == 2 and g.detached_running(f) and "=== started" in
                                    f.with_suffix(".out").read_text()
                                    for f in pid_files(machines, "main", "x", "use")), 180), "attempt 2 never started"
        stdin = call["stdin"].encode("latin-1") if call["stdin"] is not None else b""
        late = subprocess.run(call["argv"], input=stdin, cwd=call["cwd"], env=env, capture_output=True, timeout=120)
        out2, _ = p.communicate(timeout=600)
    finally:
        with contextlib.suppress(ProcessLookupError, PermissionError):
            os.killpg(p.pid, signal.SIGKILL)
    s = json.loads((rd / "summary.json").read_text())
    ns = {(n["job"], n["host"]): n for n in s["nodes"]}
    late_said = (late.stdout + late.stderr).decode(errors="replace")
    assert p.returncode == 0 and ns[("use", "x")]["status"] == "pass", f"{out2}\nthe late call said: {late_said}"
    assert not s["lost"] and not any(w in out2 for w in LOST_WORDS), out2
    assert held(machines, line) == [], out2
