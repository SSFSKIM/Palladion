"""Exercise launch checks without invoking a scene, a GPU or a remote host."""
import os
import subprocess

import pytest

from perf.c11 import executor


def test_synced_checkout_requires_a_commit_not_a_worktree_or_parent_git(tmp_path):
    marker = tmp_path / ".pld-sync-commit"
    for unknown in ["worktree", "syncing", "a"*39]:
        marker.write_text(unknown)
        with pytest.raises(ValueError, match="commit"):
            executor.pin(tmp_path)
    marker.write_text("a"*40 + "\n")
    for name in ("palladion", "palladiond"):
        path = tmp_path / "build/release/bin" / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b"image")
    first = executor.pin(tmp_path)
    assert first["commit"] == "a"*40 and first["dirty"] is False
    path.write_bytes(b"changed")
    assert first["binary"] != executor.pin(tmp_path)["binary"]


def test_gate_binding_and_actual_layer_policy():
    env = dict(PALLADION_GATE_MACHINE="palladion-l4", PALLADION_GATE_RUN_ID="window",
               PALLADION_MEASURE_LOCK_FILE="lock", PALLADION_GATE_JOB="c11-revision-time",
               VK_INSTANCE_LAYERS="bad", VK_LOADER_LAYERS_ALLOW="*", VK_LOADER_LAYERS_ENABLE="*",
               VK_ADD_IMPLICIT_LAYER_PATH="bad", MTL_SHADER_VALIDATION="1")
    with pytest.raises(ValueError):
        executor.launch(env, "mini", "window")
    with pytest.raises(ValueError):
        executor.launch(env, "palladion-l4", "arbitrary")
    for k in (k for k in env if k.startswith("PALLADION_")):
        with pytest.raises(ValueError):
            executor.launch(dict(env, **{k: ""}), "palladion-l4", "window")
    actual = executor.launch(env, "palladion-l4", "window")
    assert not any(k in actual for k in env if k.startswith(("VK_", "MTL_")))
    assert actual["VK_LOADER_LAYERS_DISABLE"] == "~implicit~"


@pytest.mark.parametrize("host, system", [("mini", "Darwin"), ("palladion-l4", "Linux")])
def test_take_edge_refuses_palladion_or_unread_processes_but_not_own_load(tmp_path, monkeypatch, host, system):
    # The real mark.sh over stand-ins for the host's probes; a pause would fail.
    for name, body in dict(uname=f"echo {system}", sleep="exit 1",
                           ps='case "$2" in pid=,*) [ -z "$PS_FAIL" ] || exit 1;; esac\n'
                              'echo " 7 /sbin/launchd"\n[ -z "$APP" ] || echo " 71 /opt/$APP"',
                           ioreg="""echo '"Device Utilization %"=99'""",
                           **{"nvidia-smi": 'case "$1" in --query-gpu=*) echo "99, 1";; esac'}).items():
        (tmp_path/name).write_text(f"#!/bin/sh\n{body}\n")
        (tmp_path/name).chmod(0o755)
    monkeypatch.setenv("PATH", f"{tmp_path}:{os.environ['PATH']}")
    monkeypatch.delenv("APP", raising=False)
    monkeypatch.delenv("PS_FAIL", raising=False)
    monkeypatch.delenv("PALLADION_ARTIFACTS", raising=False)
    line = executor.marker(host)
    assert " pld none gpu 99" in line  # the sitting's residual load is recorded, never judged
    for name, value in (("APP", "palladiond"), ("APP", "pld-w3d"), ("PS_FAIL", "1")):
        with monkeypatch.context() as m:
            m.setenv(name, value)
            with pytest.raises(subprocess.CalledProcessError) as refused:
                executor.marker(host)
            assert refused.value.returncode == 76


def test_evidence_does_not_infer_quiet_from_low_load():
    gate = dict(hosts=["mac"], dirty=False, changed_during_run=False, gate_errors=[], run_id="run1",
                commit="a"*40, nodes=[dict(host="mac", machine="mini", status="pass", job="c11-revision-time")])
    rows = [dict(hold="run1", host="mini", commit="a"*40)]
    for changed in [dict(gate, dirty=True), dict(gate, run_id="run2"), dict(gate, nodes=[])]:
        with pytest.raises(ValueError):
            executor.attest(rows, changed, "run1")
    with pytest.raises(ValueError):
        executor.attest(rows, gate, "other")
    assert "alone" not in rows[0]
    executor.attest(rows, gate, "run1")
    assert rows[0]["alone"] is True


@pytest.fixture
def validation_host(monkeypatch):
    from perf.c11 import revision
    import os
    env = dict(PALLADION_GATE_MACHINE="mini", PALLADION_GATE_RUN_ID="window",
               PALLADION_GATE_JOB="c11-revision-check")
    clean = executor.launch(env, "mini", "window", validate=True)
    assert clean["MTL_DEBUG_LAYER"] == clean["MTL_SHADER_VALIDATION"] == "1"
    for k, v in env.items():
        monkeypatch.setenv(k, v)
    monkeypatch.setattr(executor, "pin", lambda root: dict(commit="a"*40, binary="b"*64, dirty=False))
    monkeypatch.setattr(executor, "warm_python", lambda *args: None)
    monkeypatch.setattr(executor, "marker", lambda *args: "quiet")
    monkeypatch.setattr(revision.sys, "platform", "darwin")
    monkeypatch.setattr(revision.subprocess, "check_output", lambda *a, **kw: b"boot")
    from types import SimpleNamespace
    monkeypatch.setattr(revision.shutil, "disk_usage", lambda p: SimpleNamespace(free=50*2**30))
    monkeypatch.setattr(os, "getloadavg", lambda: (0, 0, 0))
    ticks = iter([[0, 0, 0, 0], [0, 0, 1000, 0], [0, 0, 1000, 0], [0, 0, 2000, 0]])
    monkeypatch.setattr(revision, "_mach_ticks", lambda: (range(10), next(ticks)))
    monkeypatch.setattr(revision.time, "sleep", lambda seconds: None)
    actions = []
    monkeypatch.setattr(revision, "_take", lambda folder, job, env, validate:
                        actions.append((job["arm"], validate)) or {})
    return actions


@pytest.mark.parametrize("loads, expected_index", [([14, 8], 0), ([14, 8, 3, 9], 1)])
def test_only_initial_load_can_settle(tmp_path, monkeypatch, validation_host, loads, expected_index):
    import json
    from perf.c11 import pilot, revision

    monkeypatch.setenv("PALLADION_ARTIFACTS", str(tmp_path))
    # Simulate a build tail, then either persistent load or a new busy host mid-pair.
    ticks = iter([[0, 0, 0, 0], [0, 0, 1000, 0], [0, 0, 1000, 0], [800, 0, 1200, 0]])
    monkeypatch.setattr(revision, "_mach_ticks", lambda: (range(10), next(ticks)))
    samples = []
    clock = [0]
    def sleep(seconds):
        if seconds == 1:
            samples.append(len(validation_host))
            return
        assert seconds > 0 and not validation_host  # no cooling pauses between takes
        clock[0] += seconds
        assert clock[0] <= 180

    readings = iter(loads)
    monkeypatch.setattr(revision.time, "sleep", sleep)
    monkeypatch.setattr(revision.time, "monotonic", lambda: clock[0])
    monkeypatch.setattr(revision.os, "getloadavg", lambda: (next(readings, loads[-1]), 0, 0))
    with pytest.raises(ValueError, match="busy"):
        pilot.main()
    reason = json.loads((tmp_path / "failure.json").read_text())
    assert reason["error"] == "host-load" and reason["index"] == expected_index
    assert len(validation_host) == expected_index
    assert samples == ([0, 1] if expected_index else [])
    assert 0 < clock[0] <= 180
    assert not (tmp_path / "checked.json").exists()


def test_stale_ticks_are_not_a_failed_render(tmp_path, monkeypatch, validation_host):
    import json
    from perf.c11 import pilot, revision

    monkeypatch.setenv("PALLADION_ARTIFACTS", str(tmp_path))
    monkeypatch.setattr(revision, "_mach_ticks", lambda: (range(10), [3, 2, 1, 0]))
    with pytest.raises(ValueError):
        pilot.main()
    assert not validation_host
    assert json.loads((tmp_path / "failure.json").read_text())["error"] == "cpu-sample"


def test_mini_samples_current_use_not_the_last_minute(monkeypatch):
    from perf.c11 import revision

    # Darwin tick order is user, system, idle, nice (not Linux's).
    readings = iter([[0, 0, 0, 0], [100, 150, 700, 50], [100, 150, 700, 50], [300, 250, 1300, 150]])
    monkeypatch.setattr(revision, "_mach_ticks", lambda: (range(10), next(readings)))
    waits = []
    monkeypatch.setattr(revision.time, "sleep", waits.append)
    monkeypatch.setattr(revision.os, "getloadavg", lambda: (4.61, 0, 0))
    sample = revision._quiet_sample("mini", 4, first=False)
    assert sample == dict(load=4.61, busy_cpus=3, cpu_ticks=[100, 150, 700, 50], cpu_count=10)
    with pytest.raises(revision.HostLoad):
        revision._quiet_sample("mini", 4, first=False)
    assert waits == [1, 1]


def test_linux_distinguishes_prior_takes_from_current_contention(monkeypatch):
    from perf.c11 import revision

    # 16 CPUs, 100 ticks each. Guest ticks are already counted in user.
    cpus = "".join(f"cpu{i} 0 0 0 0 0 0 0 0\n" for i in range(16))
    start = "cpu 0 0 0 0 0 0 0 0 0 0\n" + cpus
    readings = iter([start, "cpu 300 0 0 1300 0 0 0 0 200 0\n" + cpus,
                     start, "cpu 300 0 0 1200 40 0 0 60 0 0\n" + cpus,
                     start, start])
    waits = []
    monkeypatch.setattr(revision.Path, "read_text", lambda self: next(readings))
    monkeypatch.setattr(revision.time, "sleep", waits.append)
    monkeypatch.setattr(revision.os, "getloadavg", lambda: (4.47, 0, 0))
    sample = revision._quiet_sample("palladion-l4", 4, first=False)
    assert sample["load"] == 4.47 and sample["busy_cpus"] == 3
    with pytest.raises(revision.HostLoad):
        revision._quiet_sample("palladion-l4", 4, first=False)
    with pytest.raises(ValueError):
        revision._quiet_sample("palladion-l4", 4, first=False)
    assert waits == [1, 1, 1]


def test_validation_job_without_numbers_and_foreign_activity(tmp_path, validation_host):
    from perf.c11 import revision, evidence
    actions = validation_host
    plan = evidence.make_plan(revision.spec("mini", "vertex_form", "preview"))
    revision.run(plan, tmp_path/"caps", "window", 4, validate=True)
    assert actions == [("redraw", True), ("write-cache", True)]
    assert "wall_ns" not in (tmp_path/"caps/1/take.json").read_text()
    with pytest.raises(ValueError):
        revision.run(plan, tmp_path/"wrong", "window", 4)
    assert len(actions) == 2


def test_only_explicit_standbys_are_eligible_and_use_linux_validation(tmp_path, monkeypatch):
    host = "standby-gpu"
    config = tmp_path/"hosts.toml"
    config.write_text('[host.l4]\nmachine="palladion-l4"\nothers=["other"]\nprefer=["pref"]\n')
    monkeypatch.setattr(executor, "HOSTS_FILE", config)
    assert executor.pilot_hosts() == ("mini", "palladion-l4")
    config.write_text(config.read_text() + 'standby=["standby-gpu"]\n')
    assert executor.pilot_hosts() == ("mini", "palladion-l4", host)
    env = dict(PALLADION_GATE_MACHINE=host, PALLADION_GATE_RUN_ID="ticket",
               PALLADION_GATE_JOB="c11-revision-check")
    clean = executor.launch(env, host, "ticket", validate=True)
    assert clean["PALLADION_GPU_VALIDATION"] == "1"
    with pytest.raises(ValueError):
        executor.launch(env, "palladion-l4", "ticket", validate=True)
    with pytest.raises(ValueError):
        executor.launch(dict(env, PALLADION_GATE_MACHINE="other"), "other", "ticket", validate=True)
    env.update(PALLADION_GATE_JOB="c11-revision-time", PALLADION_MEASURE_LOCK_FILE="lock")
    assert executor.launch(env, host, "ticket")["VK_LOADER_LAYERS_DISABLE"] == "~implicit~"


def test_standby_cannot_reuse_a_check_after_preemption():
    host = "standby-gpu"
    row = dict(host=host, boot="a"*64)
    executor.check_boot(row, dict(row))
    for bad in (dict(host=host), dict(row, boot="b"*64)):
        with pytest.raises(ValueError, match="boot"):
            executor.check_boot(row, bad)


def test_foreign_process_stops_the_run(monkeypatch):
    monkeypatch.setattr(executor.subprocess, "check_output", lambda *a, **kw: "Runner.Worker\n")
    with pytest.raises(ValueError, match="busy"):
        executor.marker("mini")
    monkeypatch.setattr(executor.subprocess, "check_output", lambda *a, **kw: "gpu 0,0 apps 122:process:42\n")
    with pytest.raises(ValueError, match="busy"):
        executor.marker("palladion-l4")
    with pytest.raises(ValueError, match="busy"):
        executor.marker("standby-gpu")

@pytest.mark.skipif(not hasattr(os, "pidfd_open"), reason="Linux daemon exit protocol")
def test_socket_close_is_not_process_exit(tmp_path):
    import sys
    # A private process acknowledges the stop, then performs teardown.
    # Only the last step leaves a marker on disk.
    cli = tmp_path/"stop"
    cli.write_text("#!/bin/sh\ntouch \"$PALLADION_RUNTIME_DIR/stop-sent\"\n")
    cli.chmod(0o755)
    sock = tmp_path/"palladiond-private.sock"
    sock.touch()
    env = dict(os.environ, PALLADION_RUNTIME_DIR=str(tmp_path))
    with subprocess.Popen([sys.executable, "-I", "-c", """
from pathlib import Path
import time
while not Path("stop-sent").exists():
    time.sleep(.01)
time.sleep(.15)
Path("released").touch()
"""], cwd=tmp_path) as child:
        try:
            (tmp_path/"palladiond-private.sock.log").write_text(
                f"palladiond[{child.pid}]: serving build {'a'*64} at {sock}, idle exit 0 s\n")
            executor.stop_private(cli, env)
            assert (tmp_path/"released").is_file()
            assert child.poll() == 0
        finally:
            (tmp_path/"stop-sent").touch()


@pytest.mark.parametrize("probe,category", [
    ("pld none gpu 7,551 apps 456:private:551", "gpu-client"),
    ("pld none gpu 0,0 apps ?", "gpu-probe"),
    ("pld none gpu ? apps none", "gpu-probe"),
    ("pld 123:palladiond gpu 0,0 apps none", "pld-process"),
])
def test_refused_edge_has_a_reason_not_a_failed_edit_or_raw_process_names(tmp_path, probe, category):
    from perf.c11 import pilot
    job = dict(index=0, arm="redraw")
    take = tmp_path/"0"
    take.mkdir()
    exc = subprocess.CalledProcessError(76, ["perf/tools/mark.sh", "--edge"], output="stamp "+probe+"\n")
    for phase in ["before", "after"]:
        assert pilot.failure(tmp_path, [job], exc) == dict(job, phase=phase, error=category)
        (take/"edit.log").touch()
