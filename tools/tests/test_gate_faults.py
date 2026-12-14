"""The gate's fault matrix: every remote call site of a run, and at each a link that fails (ssh's
255, or rsync's 16 over a link ssh_relay saw break), one that stalls, a stop (SIGTERM to the driver
at that call), and the call replayed late, after a newer attempt of the run has begun there (a dead
driver's call still in flight). In every cell:

- once the driver has stopped or ended, the machine's gate slot is free, the run's line gone, and
  no node or job of the run runs, or starts a moment later;
- a machine that answers is never lost (every fault here is transient);
- no job ever runs beside another (each job looks for a live one as it starts), and the run's
  artifacts are exactly what its jobs made;
- a replayed call reaches the operation it was (it is made whole: an upload's payload, copied aside
  as it was first sent, made stale on purpose) and is either refused by name or lands where nothing
  of the newer attempt reads it; the newer attempt's node runs undisturbed to its pass, and the
  run's line stays up between its nodes.

The machine is this one at a home of its own (fake_remote/ssh and rsync, which inject the faults:
fake_remote/inject.py), with bounds shortened so that a stall costs seconds."""

import contextlib
import fcntl
import json
import os
import re
import shutil
import signal
import subprocess
import time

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
    "publish": ("ssh", "--publish"),
    "inputs": ("rsync", "/inputs."),
    "fetch": ("rsync", "/artifacts/"),
    "blobs": ("ssh", "tools/gate blobs receive"),
}
FAULTS = ("255", "stall", "signal", "replay")

# each job: no other job may be running as it starts (overlap.log says so), and jobs.log lists them,
# each with its start as tools/lib/gate.py started_at reads it, so the test signals only them
IDENT = ('ident() { tools/lib/py -c "import sys; sys.path.insert(0, sys.argv[2]); import gate; '
         'print(gate.started_at(int(sys.argv[1])))" "$1" tools/lib; }; ')
ENTER = (IDENT + '{ mkdir -p "$FAKE_MACHINES/running"; for f in "$FAKE_MACHINES"/running/*; do [ -e "$f" ] && '
         'kill -0 "${f##*/}" 2>/dev/null && echo "$PALLADION_GATE_JOB $$ beside ${f##*/}" >> "$FAKE_MACHINES/overlap.log"; '
         'done; touch "$FAKE_MACHINES/running/$$"; echo "$PALLADION_GATE_JOB $$ $(ident $$)" >> "$FAKE_MACHINES/jobs.log"; '
         '} || true; ')
LEAVE = 'rm -f "$FAKE_MACHINES/running/$$"'
JOBS = f"""
[[job]]
name = "make"
hosts = ["g"]
blobs = "ci/blobs/t.json"
run = '{ENTER}test "$(cat "$PALLADION_GATE_BLOBS/data.bin")" = hello-blob; echo made > "$PALLADION_ARTIFACTS/out.txt"; {LEAVE}'

[[job]]
name = "use"
hosts = ["x"]
consumes = [{{ job = "make", hosts = ["g"] }}]
run = '{ENTER}if [ -n "$FAIL_FIRST" ] && [ ! -e "$FAKE_MACHINES/again" ]; then touch "$FAKE_MACHINES/again"; echo old > "$PALLADION_ARTIFACTS/old.txt"; {LEAVE}; exit 1; fi; sleep "${{HOLD:-0}}"; cat "$PALLADION_GATE_INPUTS/make/g/out.txt" data/value.txt > "$PALLADION_ARTIFACTS/seen.txt"; {LEAVE}'

[[job]]
name = "tail"
hosts = ["x"]
needs = ["use"]
run = '{ENTER}echo tail > "$PALLADION_ARTIFACTS/tail.txt"; {LEAVE}'
"""
MADE = {"g/make": {"out.txt": "made\n"}, "x/use": {"seen.txt": "made\nfresh\n"}, "x/tail": {"tail.txt": "tail\n"}}
LOST_WORDS = ("[LOST]", "did not answer again within", "did not come back within", "was lost")


@pytest.fixture
def matrix(world, tmp_path):
    checkout, machines, env = world
    line = tmp_path / "ci-quiet.d/palladion"
    line.parent.mkdir()
    write(checkout, "ci/hosts.toml", HOSTS.replace('ssh = "main"\nslots = 2', 'ssh = "main"\nslots = 1\n'
                                                   f'announce_file = "{line}"'))
    write(checkout, "ci/jobs.d/k0.toml", JOBS)
    write(checkout, "data/value.txt", "fresh\n")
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
    p = subprocess.Popen([str(checkout / "tools/gate"), "run", "tail", "--as", "c", "--host", "g,x", "--machine",
                          "g=main", "--run-dir", str(rd), *extra], cwd=checkout, env=env,
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, start_new_session=True)
    (machines / "driver.pid").write_text(str(p.pid))
    return p


def stop(p) -> None:
    """End a process this test started, with its group (it leads one), only while that Popen has not
    been collected: once it has, its number may be another process's. Then collect it."""
    if p is None or p.poll() is not None:
        return
    with contextlib.suppress(ProcessLookupError, PermissionError):
        os.killpg(p.pid, signal.SIGKILL)
    p.wait()


def test_a_tests_cleanup_never_signals_a_process_it_has_collected(monkeypatch):
    sent = []
    real = os.killpg
    monkeypatch.setattr(os, "killpg", lambda pgid, sig: (sent.append(pgid), real(pgid, sig)))
    done = subprocess.Popen(["true"], start_new_session=True)
    done.wait()
    stop(done)
    live = subprocess.Popen(["sleep", "60"], start_new_session=True)
    stop(live)
    assert sent == [live.pid] and live.returncode == -signal.SIGKILL


def inject(machines, *rules):
    (machines / "inject.json").write_text(json.dumps(list(rules)))


def injected(machines) -> str:
    return (machines / "injected.log").read_text() if (machines / "injected.log").exists() else ""


def jobs_started(machines) -> list[str]:
    return (machines / "jobs.log").read_text().splitlines() if (machines / "jobs.log").exists() else []


def held(machines, line) -> list[str]:
    """What of the run is still held or running on the machine: its slot, its line, a node, a job."""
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
    for row in jobs_started(machines):
        if ours(row) and not gone(int(row.split()[1]), within=0.5):
            out.append(f"job {row}")
    return out


def ours(row: str) -> bool:
    """Whether the process a jobs.log row names is still that job's (its pid with its start)."""
    _, pid, start = (row.split(maxsplit=2) + ["", ""])[:3]
    return bool(start) and gate_lib().started_at(int(pid)) == start


def end_jobs(machines) -> None:
    """End, by pid and only once its start says it is still the job's, whatever job of the test runs."""
    for row in jobs_started(machines):
        if ours(row):
            with contextlib.suppress(ProcessLookupError):
                os.kill(int(row.split()[1]), signal.SIGKILL)


def settled(machines, line) -> list[str]:
    """held(), and nothing new started a moment later (a launch the stop did not cover)."""
    before = jobs_started(machines)
    time.sleep(3)
    late = jobs_started(machines)[len(before):]
    return held(machines, line) + [f"started after the run ended: {x}" for x in late]


def artifacts(rd) -> dict[str, dict[str, str]]:
    """Every file under each node's artifacts, by path, with its content."""
    out = {}
    for k in MADE:
        root = rd / k / "artifacts"
        out[k] = {str(p.relative_to(root)): p.read_text() for p in sorted(root.rglob("*")) if p.is_file()}
    return out


@pytest.mark.parametrize("fault", FAULTS)
@pytest.mark.parametrize("site", SITES)
def test_the_fault_matrix(matrix, tmp_path, site, fault):
    checkout, machines, env, line = matrix
    tool, needle = SITES[site]
    rd = tmp_path / "run"
    try:
        if fault == "replay":
            replay_cell(checkout, machines, env, line, rd, site)
            return
        inject(machines, {"tool": tool, "host": "main", "site": needle, "fault": fault})
        p = start_run(checkout, machines, env, rd)
        out, _ = p.communicate(timeout=600)
        assert f"{tool} main {fault} {needle}" in injected(machines), f"the fault never met its call site\n{out}"
        assert not any(w in out for w in LOST_WORDS), out  # a machine that answers is never lost
        if fault == "signal":
            assert p.returncode == 143, out
        else:  # a transient fault costs a retry, not the run, nor a byte of its artifacts
            s = json.loads((rd / "summary.json").read_text())
            assert p.returncode == 0 and not s["lost"], out
            assert [n["status"] for n in s["nodes"]] == ["pass"] * 3, out
            assert artifacts(rd) == MADE, out
            if fault == "stall" and tool == "rsync":  # the relay's end came, not the attempt's own bound
                assert "the link carried nothing" in out and "timed out after" not in out, out
        assert settled(machines, line) == [], out
        assert not (machines / "overlap.log").exists(), (machines / "overlap.log").read_text()
    finally:
        end_nodes(machines)
        end_jobs(machines)


def replay_cell(checkout, machines, env, line, rd, site):
    """Attempt 1 runs whole, its first call at the site kept (with its payload); its consumer fails,
    so attempt 2 (a resume) runs that again, holding its slot a while, and then the last node. The
    kept call is replayed while attempt 2's consumer runs (a release, between attempt 2's nodes,
    while the line is up and the slot free), its payload made stale first. For a start, the call is
    one attempt 1 never got to make: kept, and its driver stopped."""
    tool, needle = SITES[site]
    env = {**env, "HOLD": "8", **({} if site == "start" else {"FAIL_FIRST": "1"})}
    if site == "start":
        inject(machines, {"tool": tool, "host": "main", "site": needle, "fault": "capture-drop+signal"})
    else:
        inject(machines, {"tool": tool, "host": "main", "site": needle, "fault": "capture"})
    p = start_run(checkout, machines, env, rd)
    out1, _ = p.communicate(timeout=600)
    call = json.loads((machines / "captured.json").read_text().splitlines()[0])
    if site == "start":  # stopped at its first start, which never reached the machine
        assert p.returncode == 143 and not pid_files(machines, "main", "g", "make"), out1
    else:  # its consumer failed, as meant; the rest as they would
        s1 = {(n["job"], n["host"]): n["status"] for n in json.loads((rd / "summary.json").read_text())["nodes"]}
        assert p.returncode == 1 and s1 == {("make", "g"): "pass", ("use", "x"): "fail", ("tail", "x"): "skip"}, out1
    stale(call, site)
    inject(machines, {"tool": "ssh", "host": "main", "site": "gate exec tail", "fault": "delay"})
    p = start_run(checkout, machines, env, rd, "--resume")
    g = gate_lib()
    try:
        if site == "release":  # attempt 2 between its nodes: its consumer done, its last node not begun
            assert wait_for(lambda: "delay gate exec tail" in injected(machines), 180), "attempt 2 never got there"
            assert line.exists()
        else:
            assert wait_for(lambda: any(g.epoch_of(f) == 2 and g.detached_running(f) and "=== started" in
                                        f.with_suffix(".out").read_text()
                                        for f in pid_files(machines, "main", "x", "use")), 180), "no attempt 2"
            assert line.exists()  # the line is up while its node runs
        marker = (machines / "main/c1/wt/.pld-sync-commit").read_text()
        late = replay(call, env, machines)
        effect(site, call, late, machines, rd)
        assert line.exists(), f"the late call took the line down: {late}"
        assert (machines / "main/c1/wt/.pld-sync-commit").read_text() == marker, late
        assert (machines / "main/c1/wt/data/value.txt").read_text() == "fresh\n", late
        out2, _ = p.communicate(timeout=600)
    finally:
        stop(p)
    s = json.loads((rd / "summary.json").read_text())
    ns = {(n["job"], n["host"]): n for n in s["nodes"]}
    assert p.returncode == 0 and ns[("use", "x")]["status"] == ns[("tail", "x")]["status"] == "pass", \
        f"{out2}\nthe late call said: {late}"
    assert not s["lost"] and not any(w in out2 for w in LOST_WORDS), out2
    assert artifacts(rd) == MADE, out2
    assert settled(machines, line) == [], out2
    assert not (machines / "overlap.log").exists(), (machines / "overlap.log").read_text()


def stale(call, site):
    """Make what a kept upload sends stale, so that a replay that landed where it must not shows."""
    keep = call["keep"]
    if site == "sync-copy":
        (open(os.path.join(keep, "src/data/value.txt"), "w")).write("stale-data\n")
    elif site == "inputs":
        (open(os.path.join(keep, "src/out.txt"), "w")).write("stale-data\n")


def replay(call, env, machines) -> str:
    """The kept call, made now as it was then (a publish's stage made whole again first)."""
    if "--publish" in " ".join(call["argv"]):
        stage = re.search(r"c1/\.stage\.[A-Za-z0-9._-]+", " ".join(call["argv"]))[0]
        if not (machines / "main" / stage).is_dir():
            shutil.copytree(machines / "main/c1/wt", machines / "main" / stage, symlinks=True)
    stdin = call["stdin"].encode("latin-1") if call["stdin"] is not None else b""
    r = subprocess.run(call["argv"], input=stdin, cwd=call["cwd"], env=env, capture_output=True, timeout=120)
    return f"exit {r.returncode}\n" + (r.stdout + r.stderr).decode(errors="replace")


def effect(site, call, late, machines, rd):
    """What the replay must have done: been refused by name, or landed where nothing reads it."""
    argv = " ".join(call["argv"])
    if site == "start":
        token = re.search(r"--token ([0-9a-f]+)", argv)[1]
        assert f"=== refused {token}: its run was stopped here" in late, late
        assert not [f for f in pid_files(machines, "main", "g", "make") if f.name == f".exec-{token}.pid"
                    and gate_lib().detached_running(f)]
    elif site == "follow":
        assert re.search(r"=== follow [0-9a-f]+ 0\n", late) and late.rstrip().endswith("E"), late[-300:]
    elif site in ("reap", "release"):
        assert "attempt 2 of the run works here now" in late and "gate-reap: " not in late, late
    elif site == "sync-probe":  # it ran: made a stage, or refused the checkout attempt 2's job works in
        assert re.search(r"^stage c1/\.stage\.", late, re.M) or (late.startswith("exit 3") and "\nproc\t" in late), late
    elif site == "sync-copy":
        stage = re.search(r"main:(c1/\.stage\.[A-Za-z0-9._-]+)/", argv)[1]
        assert late.startswith("exit 0") and (machines / "main" / stage / "data/value.txt").read_text() == \
            "stale-data\n", late
    elif site == "publish":
        assert late.startswith("exit 5") and "so this sync of its attempt 1 changed nothing" in late, late
    elif site == "inputs":
        dst = re.search(r"main:(\S+/inputs\.1/make/g)/", argv)[1]
        assert late.startswith("exit 0") and (machines / "main" / dst / "out.txt").read_text() == "stale-data\n", late
    elif site == "fetch":
        dst = re.search(r"(\S+/\.fetch\.1\.[0-9a-f]+)/$", argv)[1]
        assert late.startswith("exit 0") and os.path.isdir(dst), late
    elif site == "blobs":
        assert late.startswith("exit 0"), late


DEATH_JOBS = f"""
[[job]]
name = "die"
hosts = ["g"]
run = '{ENTER}(cd / && exec sleep 60) & touch "$FAKE_MACHINES/running/$!"; echo "die-member $! $(ident $!)" >> "$FAKE_MACHINES/jobs.log"; {LEAVE}; kill -9 $PPID; exit 0'

[[job]]
name = "next"
hosts = ["g"]
run = '{ENTER}echo next > "$PALLADION_ARTIFACTS/next.txt"; {LEAVE}'
"""


def test_the_fault_matrix_a_node_killed_under_its_job(matrix, tmp_path):
    """The matrix's last row: a node killed outright while its job runs on, a process of the job left
    working outside the checkout. The machine's next node must not start beside it, and nothing of it
    may outlive the run."""
    checkout, machines, env, line = matrix
    write(checkout, "ci/jobs.d/k0.toml", DEATH_JOBS)
    commit_all(checkout, env)
    rd = tmp_path / "run"
    try:
        r = run_group([str(checkout / "tools/gate"), "run", "die", "next", "--as", "c", "--host", "g", "--machine",
                       "g=main", "--run-dir", str(rd)], cwd=checkout, env=env, timeout=600)
        ns = {n["job"]: n for n in json.loads((rd / "summary.json").read_text())["nodes"]}
        assert ns["die"]["status"] == "fail" and "ended with no verdict" in ns["die"]["reason"], r.stdout
        assert ns["next"]["status"] == "pass" and (rd / "g/next/artifacts/next.txt").read_text() == "next\n", r.stdout
        assert not (machines / "overlap.log").exists(), (machines / "overlap.log").read_text()
        assert settled(machines, line) == [], r.stdout
    finally:
        end_nodes(machines)
        end_jobs(machines)


SLOT_JOBS = f"""
[[job]]
name = "hold"
hosts = ["g"]
run = '{ENTER}touch "$FAKE_MACHINES/holding"; while [ ! -e "$FAKE_MACHINES/barrier" ]; do sleep 0.2; done; {LEAVE}; touch "$FAKE_MACHINES/released"'
"""


def test_the_fault_matrix_the_slot_is_the_nodes_alone_while_it_runs(matrix, tmp_path):
    """The matrix's slot row: a node held at a barrier has the machine's one gate slot; it cannot be
    taken, and an independent hold of the slot there waits until the node has let it go."""
    checkout, machines, env, line = matrix
    write(checkout, "ci/jobs.d/k0.toml", SLOT_JOBS)
    commit_all(checkout, env)
    rd = tmp_path / "run"
    p = subprocess.Popen([str(checkout / "tools/gate"), "run", "hold", "--as", "c", "--host", "g", "--machine",
                          "g=main", "--run-dir", str(rd)], cwd=checkout, env=env, stdout=subprocess.PIPE,
                         stderr=subprocess.STDOUT, text=True, start_new_session=True)
    there = machines / "main/c1/wt"
    contender = None
    try:
        assert wait_for(lambda: (machines / "holding").exists(), 180), "the node never got its slot"
        with open(machines / "main/.local/share/palladion-gate/slots/0.lock", "w") as f:
            with pytest.raises(BlockingIOError):
                fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
        contender = subprocess.Popen(
            [str(there / "tools/gate"), "hold", "g", "--here", "--",
             '[ -e "$FAKE_MACHINES/released" ] && echo after > "$FAKE_MACHINES/contender" || '
             'echo before > "$FAKE_MACHINES/contender"'],
            cwd=there, env={**env, "HOME": str(machines / "main")}, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            text=True, start_new_session=True)
        time.sleep(4)
        assert not (machines / "contender").exists(), "the hold took the slot the node held"
        (machines / "barrier").touch()
        out, _ = p.communicate(timeout=300)
        said, _ = contender.communicate(timeout=120)
        assert p.returncode == 0, out
        assert (machines / "contender").read_text() == "after\n", said
        assert settled(machines, line) == [], out
    finally:
        (machines / "barrier").touch()
        for x in (p, contender):
            stop(x)
        end_nodes(machines)
        end_jobs(machines)


def test_the_fault_matrix_a_late_publish_of_the_same_attempt(matrix, tmp_path):
    """The matrix's same-attempt row: a sync's last step kept and never made (its connection failed,
    and the driver synced again), arriving after the attempt's node has started, from a stage whose
    files are older than the published ones. It is refused by name; the checkout stays the newer."""
    checkout, machines, env, line = matrix
    env = {**env, "HOLD": "8"}
    inject(machines, {"tool": "ssh", "host": "main", "site": "--publish", "fault": "capture-drop"})
    rd = tmp_path / "run"
    p = start_run(checkout, machines, env, rd)
    g = gate_lib()
    try:
        assert wait_for(lambda: any(g.detached_running(f) and "=== started" in f.with_suffix(".out").read_text()
                                    for f in pid_files(machines, "main", "x", "use")), 180), "use never started"
        call = json.loads((machines / "captured.json").read_text().splitlines()[0])
        stage = re.search(r"c1/\.stage\.[A-Za-z0-9._-]+", " ".join(call["argv"]))[0]
        (machines / "main" / stage / "data/value.txt").write_text("stale-data\n")  # the older upload's
        late = replay(call, env, machines) if (machines / "main" / stage).is_dir() else "the stage is gone"
        assert late.startswith("exit 5") and "has started a node here" in late, late
        assert (machines / "main/c1/wt/data/value.txt").read_text() == "fresh\n", late
        out, _ = p.communicate(timeout=600)
        assert p.returncode == 0 and artifacts(rd) == MADE, out
        assert settled(machines, line) == [], out
        assert not (machines / "overlap.log").exists(), (machines / "overlap.log").read_text()
    finally:
        stop(p)
        end_nodes(machines)
        end_jobs(machines)
