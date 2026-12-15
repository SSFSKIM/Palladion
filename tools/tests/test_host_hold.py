"""Host holds (tools/lib/host_hold.py): a machine held host-alone for a timed block. tools/on refuses
to sync or run there while one is live, unless the caller carries its token; the gate waits for it
as for a busy slot. ssh and rsync are the stand-ins (fake_remote/), whose machines are this one at
homes of their own."""

import ast
import json
import os
import subprocess
import sys
import threading
import time
from pathlib import Path

import pytest
from conftest import REPO, run_group, write
from test_gate_hosts import nodes, run, world  # noqa: F401  (the fixture)
from test_gate_announce import SlotClock, at, slot_env, timed_entry  # noqa: F401  (the fixture)
from test_on import machine  # noqa: F401  (the fixture)

sys.path.insert(0, str(REPO / "tools/lib"))
import host_hold  # noqa: E402

HOLD = ".local/share/palladion-gate/host-hold.json"


def hold_file(d: Path, token="t0k", holder="c3-lane", reason="timed block T4", until_in=600.0, text=None) -> Path:
    """A hold file as `take` writes it (or `text`), in directory `d`."""
    p = d / "host-hold.json"
    p.parent.mkdir(parents=True, exist_ok=True)
    now = time.time()
    p.write_text(text if text is not None else json.dumps(
        {"token": token, "holder": holder, "reason": reason, "since": now, "until": now + until_in}))
    return p


def put_hold(home: Path, **kw) -> Path:
    """The same, on the machine whose home is `home`."""
    return hold_file(home / Path(HOLD).parent, **kw)


# ------------------------------------------------------------------ the file and its rules

def test_the_module_runs_under_the_minis_python():
    """tools/on runs it under the machine's system python3, which is 3.9 on the mini."""
    ast.parse((REPO / "tools/lib/host_hold.py").read_text(), feature_version=(3, 9))


def test_a_hold_lasts_to_its_end_and_never_past_six_hours_after_it_was_written(tmp_path):
    d = str(tmp_path)
    p = hold_file(tmp_path, until_in=10 * 3600)
    h = host_hold.read(d)
    assert h is not None and h["until"] <= os.stat(p).st_mtime + host_hold.MAX_S  # capped at the file's write
    old = time.time() - host_hold.MAX_S - 1
    os.utime(p, (old, old))  # a forgotten hold, whatever its `until` says
    assert host_hold.read(d) is None
    hold_file(tmp_path, until_in=-1)
    assert host_hold.read(d) is None  # past its end


@pytest.mark.parametrize("text", ["{", "[]", '{"token": "x"}', '{"token": "x", "holder": "h", "reason": "r", '
                                  '"since": 1, "until": NaN}', '{"token": "x", "holder": "h", "reason": "r", '
                                  '"since": "now", "until": 1}', "\udcff"])
def test_a_file_that_is_not_a_hold_is_unreadable_never_free(tmp_path, text):
    p = tmp_path / "host-hold.json"
    p.write_bytes(text.encode("utf-8", "surrogateescape"))
    with pytest.raises(host_hold.Unreadable):
        host_hold.read(str(tmp_path))


# ------------------------------------------------------------------ tools/on

def on_env(env, token=None):
    return {**env, host_hold.ENV: token} if token else env


def test_a_hold_refuses_the_sync_and_the_command_until_its_holder_or_its_end(machine):
    checkout, home, env, _ = machine
    on = lambda *a, token=None: run_group([str(checkout / "tools/on"), "fakehost", *a], cwd=checkout,  # noqa: E731
                                          env=on_env(env, token), timeout=120)
    r = on("--hold", "--for", "30m", "--holder", "c3-lane", "--reason", "timed block T4")
    assert r.returncode == 0, r.stdout + r.stderr
    token = next(x.split("=", 1)[1] for x in r.stdout.splitlines() if x.startswith(f"{host_hold.ENV}="))
    assert "held host-alone by c3-lane until" in r.stdout and "--hold-release " + token in r.stdout, r.stdout

    write(checkout, "new.txt", "x")
    r = on("true")  # the sync
    assert r.returncode == host_hold.HELD, r.stdout + r.stderr
    said = r.stderr
    assert "fakehost is held host-alone by c3-lane until" in said and "timed block T4" in said, said
    assert "Ask the coordinating session for a slot" in said and "Nothing was synced or run" in said, said
    assert not (home / "c1/wt/new.txt").exists()
    r = on("--no-sync", "touch ran")  # the command alone
    assert r.returncode == host_hold.HELD and "held host-alone by c3-lane" in r.stderr, r.stderr
    assert not (home / "c1/wt/ran").exists()

    r = on("--hold-status")
    assert r.returncode == 0 and r.stdout.startswith("fakehost: held host-alone by c3-lane until"), r.stdout
    assert token not in r.stdout + r.stderr  # the status never shows the token

    r = on("echo \"$PALLADION_HOST_HOLD\"", token=token)  # the holder: synced and run, the token passed on
    assert r.returncode == 0 and r.stdout.strip() == token, r.stdout + r.stderr
    assert (home / "c1/wt/new.txt").exists()

    r = on("--hold-release", "not-the-token")
    assert r.returncode == 1 and "not its token" in r.stderr, r.stderr
    r = on("--hold-release", token)
    assert r.returncode == 0 and "released fakehost" in r.stdout, r.stdout + r.stderr
    assert on("--hold-status").stdout.strip() == "none"
    r = on("--no-sync", "echo free")
    assert r.returncode == 0 and r.stdout.strip() == "free", r.stderr
    log = (home / ".local/share/palladion-gate/host-hold.log").read_text().splitlines()
    assert len(log) == 2 and "took a hold" in log[0] and "release: fakehost" in log[1], log


def test_the_check_rides_in_the_connection_that_does_the_work(machine):
    checkout, home, env, on = machine
    log = home / "ssh.log"
    before = len(log.read_text().splitlines())
    assert on("fakehost", "--no-sync", "true").returncode == 0
    assert len(log.read_text().splitlines()) == before + 1


def test_take_refuses_another_hold_and_more_than_six_hours_and_renews_its_own(machine):
    checkout, home, env, on = machine
    put_hold(home, token="theirs")
    r = on("fakehost", "--hold", "--for", "1h", "--holder", "me", "--reason", "mine")
    assert r.returncode == host_hold.HELD and "already held host-alone by c3-lane" in r.stderr, r.stderr
    (home / HOLD).unlink()
    r = on("fakehost", "--hold", "--for", "6h30m", "--holder", "me", "--reason", "too long")
    assert r.returncode == 2 and "at most 6 h" in r.stderr and not (home / HOLD).exists(), r.stderr
    r = on("fakehost", "--hold", "--until", "2020-01-01T00:00Z", "--holder", "me", "--reason", "past")
    assert r.returncode == 2 and "ended already" in r.stderr, r.stderr
    r = on("fakehost", "--hold", "--for", "10m", "--holder", "me", "--reason", "block")
    token = json.loads((home / HOLD).read_text())["token"]
    first = json.loads((home / HOLD).read_text())["until"]
    r = run_group([str(checkout / "tools/on"), "fakehost", "--hold", "--for", "2h", "--holder", "me", "--reason",
                   "block, longer"], cwd=checkout, env=on_env(env, token), timeout=120)
    rec = json.loads((home / HOLD).read_text())
    assert r.returncode == 0 and rec["token"] == token and rec["until"] > first + 3600, r.stdout + r.stderr
    assert "is still held host-alone" in r.stdout


def test_an_unreadable_hold_refuses_and_the_override_goes_on_logged(machine):
    checkout, home, env, on = machine
    put_hold(home, text="{not json")
    r = on("fakehost", "--no-sync", "touch ran")
    assert r.returncode == host_hold.HELD and "cannot be read" in r.stderr and "is not JSON" in r.stderr, r.stderr
    assert "--hold-release --force" in r.stderr and "--ignore-unreadable-hold" in r.stderr
    assert not (home / "c1/wt/ran").exists()
    r = on("fakehost", "--hold-status")
    assert r.returncode == 1 and "cannot be read" in r.stdout, r.stdout
    r = on("fakehost", "--ignore-unreadable-hold", "touch ran")  # a sync and the command
    assert r.returncode == 0 and (home / "c1/wt/ran").exists(), r.stderr
    log = (home / ".local/share/palladion-gate/host-hold.log").read_text()
    assert log.count("went on past an unreadable hold") == 2, log  # the sync's check and the command's
    assert on("fakehost", "--hold-release").returncode == host_hold.HELD
    r = on("fakehost", "--hold-release", "--force")
    assert r.returncode == 0 and not (home / HOLD).exists(), r.stdout + r.stderr
    assert "release --force: fakehost: removed an unreadable hold" in \
        (home / ".local/share/palladion-gate/host-hold.log").read_text()


# ------------------------------------------------------------------ the gate

def until_said(cmd, cwd, env, line, then, timeout=240) -> str:
    """Run `cmd` until it prints a line containing `line`, call `then`, and return all it printed; past
    `timeout`, its process group is ended (and the test fails on what it printed)."""
    p = subprocess.Popen(cmd, cwd=cwd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                         start_new_session=True)
    end = threading.Timer(timeout, lambda: os.killpg(p.pid, 9))
    end.start()
    out = []
    try:
        for x in p.stdout:
            out.append(x)
            if line in x:
                then()
        p.wait()
    finally:
        end.cancel()
        if p.poll() is None:
            os.killpg(p.pid, 9)
    return "".join(out)


def test_a_run_waits_for_a_hold_on_its_machine_as_for_a_slot_then_runs(world, tmp_path):
    checkout, machines, env = world
    hold = put_hold(machines / "cpu")
    out = until_said([str(checkout / "tools/gate"), "run", "build", "--host", "lin", "--as", "c", "--run-dir",
                      str(tmp_path / "run")], checkout, {**env, "PALLADION_GATE_HOLD_POLL_S": "1"},
                     "waiting for it to end", hold.unlink)
    assert "gate: lin: cpu is held host-alone by c3-lane until" in out and "as for a busy slot" in out, out
    assert "cpu: the host hold has ended; going on" in out, out
    s = json.loads((tmp_path / "run/summary.json").read_text())
    assert nodes(s)[("build", "lin")]["status"] == "pass", out


def test_a_run_carrying_the_holds_token_goes_on_at_once(world, tmp_path):
    checkout, machines, _ = world
    put_hold(machines / "cpu", token="tok-1", until_in=600)
    r, s, _ = run(world, tmp_path, "build", "--host", "lin", extra={host_hold.ENV: "tok-1"})
    assert nodes(s)[("build", "lin")]["status"] == "pass", r.stdout + r.stderr
    assert "waiting" not in r.stdout, r.stdout


def test_a_preferred_machine_held_by_another_is_passed_over(world, tmp_path):
    checkout, machines, _ = world
    put_hold(machines / "pref", until_in=600)
    r, s, _ = run(world, tmp_path, "gpu-test", "--host", "g")
    p = s["picks"][0]
    assert p["machine"] == "main" and "pref: held host-alone by c3-lane" in p["reason"], r.stdout + r.stderr


def test_a_node_already_started_waits_out_a_hold_taken_before_its_slot(tmp_path, monkeypatch):
    import gate as gate_lib
    monkeypatch.setenv("PALLADION_GATE_SLOTS_DIR", str(tmp_path / "slots"))
    monkeypatch.setenv("PALLADION_GATE_HOLD_POLL_S", "1")
    monkeypatch.delenv(host_hold.ENV, raising=False)
    now = time.time()
    hold = hold_file(tmp_path / "slots", holder="h", until_in=2)
    said = []
    with gate_lib.holding_slot({"slots": 1}, [], "r1", said.append) as held:
        assert held == {} and time.time() >= now + 2
    assert said[0].startswith("this machine is held host-alone by h until") and "waiting" in said[0], said
    hold.write_text("{")
    with gate_lib.holding_slot({"slots": 1}, [], "r1", said.append) as held:
        assert "host hold cannot be read" in held["refused"] and "nothing ran" in held["refused"], held


def test_a_run_under_way_is_not_cut_off_by_a_hold_taken_mid_node(world, tmp_path):
    """Its follow, reap and release still get through: only work that starts after the hold waits."""
    checkout, machines, env = world
    write(checkout, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "slow"
        hosts = ["lin"]
        run = 'sleep 4; echo done'
    """)
    rd = tmp_path / "run"
    p = subprocess.Popen([str(checkout / "tools/gate"), "run", "slow", "--as", "c", "--run-dir", str(rd)],
                         cwd=checkout, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                         start_new_session=True)
    try:
        deadline = time.time() + 120
        logs = machines / "cpu/.local/share/palladion-gate/runs"
        while not any("=== started" in x.read_text() for x in logs.glob("*/lin/slow/log.txt")):
            assert time.time() < deadline and p.poll() is None, "the node never started"
            time.sleep(0.1)
        put_hold(machines / "cpu", until_in=600)
        out, _ = p.communicate(timeout=180)
    finally:
        if p.poll() is None:
            os.killpg(p.pid, 9)
    s = json.loads((rd / "summary.json").read_text())
    assert nodes(s)[("slow", "lin")]["status"] == "pass", out


def test_gate_hold_waits_for_a_hold_then_runs(world):
    checkout, machines, env = world
    hold = put_hold(machines / "cpu")
    out = until_said([str(checkout / "tools/gate"), "hold", "lin", "--", "echo held-ran"], checkout,
                     {**env, "PALLADION_GATE_HOLD_POLL_S": "1"}, "waiting for it to end", hold.unlink)
    assert "gate: lin: cpu is held host-alone by c3-lane" in out and "going on" in out, out
    assert "held-ran" in out and "gate: hold pass" in out, out


def test_a_run_meeting_an_unreadable_hold_fails_its_nodes_there_naming_the_fix(world, tmp_path):
    checkout, machines, _ = world
    put_hold(machines / "cpu", text="{")
    r, s, _ = run(world, tmp_path, "build", "--host", "lin")
    n = nodes(s)[("build", "lin")]
    assert n["status"] == "fail" and "host hold cannot be read" in n["reason"], r.stdout + r.stderr
    assert "tools/on cpu --hold-release --force" in n["reason"], n["reason"]
    assert not (machines / "cpu/c1").exists() or not any((machines / "cpu/c1").iterdir())  # nothing synced


def test_a_hold_taken_while_a_timed_node_settles_refuses_the_measurement(slot_env, monkeypatch):
    """The settle (and a foreign job's wait) comes after the slot: a hold taken meanwhile stops the node."""
    gate_lib, path = slot_env
    monkeypatch.delenv(host_hold.ENV, raising=False)
    path.parent.mkdir()
    clock = SlotClock(at("2026-12-08T03:10:00"))
    slots = Path(os.environ["PALLADION_GATE_SLOTS_DIR"])

    def sleep(s):  # another session takes a hold while the line settles
        hold_file(slots, holder="c4-lane", reason="timed block T9")
        clock.sleep(s)
    with gate_lib.holding_slot({"announce_file": str(path), "slots": 1}, [timed_entry()], "r1", lambda s: None,
                               now=clock.now, sleep=sleep, foreign=clock.foreign) as held:
        assert clock.slept == [90.0], clock.slept
        assert "became held host-alone by c4-lane" in held["refused"] and "nothing ran" in held["refused"], held


def test_the_drivers_wait_leaves_a_machine_gone_silent_to_the_reconnect_budget(monkeypatch):
    """Not the hours its last hold had left: the sync's own contact then says the machine was lost."""
    import gate as gate_lib
    monkeypatch.setenv("PALLADION_GATE_RECONNECT_S", "2")
    monkeypatch.setenv("PALLADION_GATE_HOLD_POLL_S", "1")
    held = "host-hold " + json.dumps({"state": "held", "holder": "h", "reason": "r", "since": time.time(),
                                      "until": time.time() + 3600, "mine": False})
    answers = [subprocess.CompletedProcess([], 0, held + "\n", "")]
    gone = subprocess.CompletedProcess([], 255, "", "ssh: connect to host m port 22: Connection timed out\n")
    monkeypatch.setattr(gate_lib, "bounded", lambda cmd, t: answers.pop(0) if answers else gone)
    said, t0 = [], time.time()
    assert gate_lib.await_host_hold("m", "m", said.append) == ("", True)
    assert time.time() - t0 < 10 and "m is held host-alone by h" in said[0], said
    refused = subprocess.CompletedProcess([], 255, "", "m: Permission denied (publickey).\n")
    monkeypatch.setattr(gate_lib, "bounded", lambda cmd, t: refused)
    assert gate_lib.await_host_hold("m", "m", said.append) == ("", False)  # the contact reports the refusal
