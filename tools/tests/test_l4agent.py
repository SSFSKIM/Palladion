"""tools/l4agent/l4agent.py: the L4's in-use check, holds, the idle clock and the post-resume check."""

import json
import os
import signal
import sys
from pathlib import Path

import pytest

from conftest import REPO

sys.path.insert(0, str(REPO / "tools/l4agent"))
import l4agent  # noqa: E402

T0 = 1_800_000_000.0
BOOT = "11111111-2222-3333-4444-555555555555"


def started(t):
    """A process's /proc start time (clock ticks since the staged boot, T0 - 3600) for one started at epoch t.
    Box.proc's default (100) is a process an hour old at T0."""
    return int((t - (T0 - 3600)) * l4agent.HZ)


class Box:
    """A staged machine: a /proc tree, a home, a state directory and an etc."""

    def __init__(self, tmp: Path):
        self.tmp = tmp
        self.paths = l4agent.Paths(home=str(tmp / "home"), state=str(tmp / "state"), proc=str(tmp / "proc"),
                                   run=str(tmp / "run"),
                                   etc=str(tmp / "etc"))
        (tmp / "proc/sys/kernel/random").mkdir(parents=True)
        (tmp / "proc/sys/kernel/random/boot_id").write_text(BOOT + "\n")
        (tmp / "proc/stat").write_text(f"cpu 1 2 3\nbtime {int(T0 - 3600)}\n")
        (tmp / "proc/locks").write_text("")
        (tmp / "home/locks").mkdir(parents=True)
        (tmp / "home/locks/measure").write_text("")
        (tmp / "etc").mkdir()
        self.pause_rc(0)
        # What FakeConns did and is told: (pid, signal) sent; a hook run on each; and the failures to act out.
        self.signals, self.on_signal = [], None
        self.refused, self.unopenable, self.unstoppable, self.open_errors = set(), set(), set(), set()

    def proc(self, pid, comm, cmdline, *, ppid=1, uid=1000, cpu=0, start=100, nvidia=False, cwd=None, reaped=0):
        d = self.tmp / "proc" / str(pid)
        (d / "fd").mkdir(parents=True, exist_ok=True)
        if cwd and not (d / "cwd").is_symlink():
            os.symlink(cwd, d / "cwd")
        fields = (["S", str(ppid)] + ["0"] * 6 + [str(reaped)] + ["0"] * 2 + [str(cpu), "0"] + ["0"] * 6 + [str(start)]
                  + ["0"] * 5)
        (d / "stat").write_text(f"{pid} ({comm}) {' '.join(fields)}\n")
        (d / "status").write_text(f"Name:\t{comm}\nUid:\t{uid}\t{uid}\t{uid}\t{uid}\n")
        (d / "cmdline").write_bytes(cmdline.replace(" ", "\0").encode() + b"\0")
        if nvidia and not (d / "fd/3").is_symlink():
            os.symlink("/dev/nvidia0", d / "fd/3")

    def gone(self, pid):
        import shutil
        shutil.rmtree(self.tmp / "proc" / str(pid))

    def hold_measure(self, waiter=False):
        st = os.stat(self.paths.measure)
        dev = f"{os.major(st.st_dev):02x}:{os.minor(st.st_dev):02x}:{st.st_ino}"
        line = f"1: -> FLOCK  ADVISORY  WRITE 99 {dev} 0 EOF" if waiter else f"1: FLOCK  ADVISORY  WRITE 99 {dev} 0 EOF"
        (self.tmp / "proc/locks").write_text(line + "\n")

    def pause_rc(self, rc, out="accepted"):
        p = self.paths.pause_cmd
        p.write_text(f"#!/bin/sh\necho {out}\necho called >> {self.tmp}/pause-calls\nexit {rc}\n")
        p.chmod(0o755)

    def pause_calls(self):
        f = self.tmp / "pause-calls"
        return len(f.read_text().splitlines()) if f.exists() else 0

    def clock(self):
        return json.loads(self.paths.clock.read_text())


class FakeFence:
    def __init__(self):
        self.closed, self.log = False, []

    def close(self, idle_s):
        self.closed = True
        self.log.append("close")

    def open(self):
        self.closed = False
        self.log.append("open")


class FakeConns:
    """Stands in for l4agent.CONNS, whose pids are real: a handle is the staged pid."""

    def __init__(self, box):
        self.box = box

    def open(self, pid, start):
        if pid in self.box.open_errors:
            raise OSError(24, "Too many open files")
        return None if pid in self.box.unopenable else pid

    def send(self, h, sig):
        self.box.signals.append((h, sig))
        if self.box.on_signal:
            self.box.on_signal(h, sig)
        return (h, sig) not in self.box.refused

    def stopped(self, pid, start):
        return pid not in self.box.unstoppable

    def close(self, h):
        pass


@pytest.fixture
def box(tmp_path, monkeypatch):
    b = Box(tmp_path)
    # Before a pause the agent signals the ssh connections it sees; staged pids are not processes to signal.
    monkeypatch.setattr(l4agent, "CONNS", FakeConns(b))
    return b


def no_gpu():
    return ""


def tick(box, now, fw=None, gpu=no_gpu, during_grace=None):
    fw = fw or FakeFence()

    def sleep(_s):
        if during_grace:
            during_grace(fw)

    return l4agent.tick(box.paths, now, fence=fw, gpu=gpu, sleep=sleep, clock_fn=lambda: now + l4agent.GRACE_S), fw


def minute_ticks(box, start, end, fw):
    """Tick once a minute after `start` up to `end`, as the timer does; every tick but the last must be
    "pausing". Returns the last tick's outcome."""
    t = start + 60
    while t < end:
        what, fw = tick(box, t, fw=fw)
        assert what == "pausing" and fw.closed, (t - start, what)
        t += 60
    return tick(box, end, fw=fw)


# ------------------------------------------------------------------ in use

def test_logged_in_sessions_count_and_internet_preauth_does_not(box):
    box.proc(10, "sshd", "sshd: root [priv]", uid=0)
    box.proc(11, "sshd", "sshd: root [net]", uid=105)
    assert l4agent.busy(box.paths, T0, {}, gpu=no_gpu) == []
    box.proc(20, "sshd", "sshd: dev [priv]", uid=0)
    box.proc(21, "sshd", "sshd: dev@notty", ppid=20)
    box.proc(22, "bash", "bash -c make", ppid=21, cpu=5000)  # inside the session: covered by it
    assert l4agent.busy(box.paths, T0, {}, gpu=no_gpu) == ["1 ssh session(s)"]


def test_a_childless_session_does_not_keep_the_machine_up(box):
    """A connection IAP left open after the client closed it, or an idle ControlMaster: logged in, nothing
    running in it. It does not count, and the pause goes ahead past it."""
    box.proc(20, "sshd", "sshd: dev [priv]", uid=0)
    box.proc(21, "sshd", "sshd: dev@notty", ppid=20)
    assert l4agent.busy(box.paths, T0, {}, gpu=no_gpu) == []
    now = idle_box(box)
    assert tick(box, now)[0] == "paused"
    assert box.signals == [(21, signal.SIGSTOP), (21, signal.SIGKILL)]  # ended before the call
    box.proc(22, "bash", "bash -c 'tools/gate run'", ppid=21)  # a command over that connection
    assert l4agent.busy(box.paths, now + 60, {}, gpu=no_gpu) == ["1 ssh session(s)"]


def test_a_session_whose_only_child_is_sshd_does_not_count(box):
    """A user-owned sshd forked by the connection's (a session's child before it execs, an internal-sftp
    server) is part of that connection: it is not a session of its own, nor is it something running."""
    box.proc(20, "sshd", "sshd: dev [priv]", uid=0)
    box.proc(21, "sshd", "sshd: dev@notty", ppid=20)
    box.proc(23, "sshd", "sshd: dev@notty", ppid=21)
    assert l4agent.busy(box.paths, T0, {}, gpu=no_gpu) == []
    box.proc(24, "bash", "bash -c make", ppid=23)  # a command below the connection's sshd child
    assert l4agent.busy(box.paths, T0, {}, gpu=no_gpu) == ["1 ssh session(s)"]
    box.gone(24)
    box.proc(23, "sshd", "sshd: dev@internal-sftp", ppid=21)  # sshd serving sftp in its own fork: a transfer
    assert l4agent.busy(box.paths, T0, {}, gpu=no_gpu) == ["1 ssh session(s)"]


def test_open_connections_are_ended_before_the_call_and_a_command_racing_that_cancels_it(box):
    """Under the fence a connection already open is still a way in: a command sent over a ControlMaster is
    no login. `tools/l4 pause` skips the idle wait, so its own master is still usable when the tick pauses."""
    box.proc(20, "sshd", "sshd: dev [priv]", uid=0)
    box.proc(21, "sshd", "sshd: dev@notty", ppid=20)  # the master the request went through, idle now
    box.paths.state.mkdir()
    box.paths.clock.write_text(json.dumps({"boot_id": BOOT, "last_activity": T0}))
    l4agent.write_json(box.paths.request, {"at": T0, "by": "k0"})

    def racing(pid, sig):
        if sig == signal.SIGSTOP:  # a gate's preflight sent over the master just before it froze
            assert json.loads(box.paths.frozen.read_text()) == ["21:100"]  # listed before it is stopped
            box.proc(22, "bash", "bash -c 'tools/gate preflight'", ppid=21)

    box.on_signal = racing
    what, fw = tick(box, T0 + 60)
    assert what == "pause cancelled: 1 ssh session(s)" and box.pause_calls() == 0 and not fw.closed
    assert box.signals == [(21, signal.SIGSTOP), (21, signal.SIGCONT)]  # let go, not ended
    assert not box.paths.frozen.exists()

    box.gone(22)
    box.signals.clear()

    def before_the_call(pid, sig):
        assert box.pause_calls() == 0

    box.on_signal = before_the_call
    assert tick(box, T0 + 120)[0] == "paused"
    assert box.signals == [(21, signal.SIGSTOP), (21, signal.SIGKILL)] and not box.paths.frozen.exists()


def test_a_failure_while_connections_are_frozen_lets_them_go(box, monkeypatch):
    box.proc(20, "sshd", "sshd: dev [priv]", uid=0)
    box.proc(21, "sshd", "sshd: dev@notty", ppid=20)

    def broken_disk(*_a):
        raise OSError("I/O error")

    def frozen(pid, sig):
        if sig == signal.SIGSTOP:
            monkeypatch.setattr(l4agent, "holds", broken_disk)

    box.on_signal = frozen
    what, fw = tick(box, idle_box(box))
    assert what == "pause failed" and box.pause_calls() == 0 and not fw.closed
    assert box.signals == [(21, signal.SIGSTOP), (21, signal.SIGCONT)]


def test_a_connection_that_cannot_be_frozen_or_ended_holds_the_pause(box):
    box.proc(20, "sshd", "sshd: dev [priv]", uid=0)
    box.proc(21, "sshd", "sshd: dev@notty", ppid=20)
    box.proc(30, "sshd", "sshd: dev [priv]", uid=0)
    box.proc(31, "sshd", "sshd: dev@notty", ppid=30)
    stop, cont, kill = signal.SIGSTOP, signal.SIGCONT, signal.SIGKILL
    cases = [
        ("unopenable", {31}, "1 ssh connection(s) could not be frozen", [(21, stop), (21, cont)]),
        ("refused", {(31, stop)}, "an ssh connection could not be frozen", [(21, stop), (31, stop), (21, cont),
                                                                            (31, cont)]),
        ("unstoppable", {31}, "an ssh connection did not stop", [(21, stop), (31, stop), (21, cont), (31, cont)]),
        # one SIGKILL failed: the pause is off, and the one still there is let go
        ("refused", {(31, kill)}, "an ssh connection could not be ended", [(21, stop), (31, stop), (21, kill),
                                                                          (31, kill), (21, cont), (31, cont)]),
    ]
    for attr, value, why, sent in cases:
        box.signals.clear()
        box.refused, box.unopenable, box.unstoppable = set(), set(), set()
        setattr(box, attr, value)
        what, fw = tick(box, idle_box(box))
        assert what == "pause cancelled: " + why and box.pause_calls() == 0 and not fw.closed, attr
        assert box.signals == sent and not box.paths.frozen.exists(), attr


def test_connections_a_cut_off_tick_left_frozen_are_let_go(box):
    """A tick that dies holding frozen connections (killed by its unit, say) skips its own cleanup: the list
    in /run has the next tick let them go, and a SIGCONT that fails keeps its entry for the tick after."""
    box.proc(20, "sshd", "sshd: dev [priv]", uid=0)
    box.proc(21, "sshd", "sshd: dev@notty", ppid=20)
    box.proc(22, "bash", "bash -c make", ppid=21)
    box.paths.frozen.parent.mkdir(parents=True, exist_ok=True)
    box.paths.frozen.write_text(json.dumps(["21:100", "99:5"]))  # 99 is gone: the fake opens it, so refuse it
    box.unopenable = {99}
    box.refused = {(21, signal.SIGCONT)}
    assert tick(box, T0)[0].startswith("busy")
    assert box.signals == [(21, signal.SIGCONT)] and json.loads(box.paths.frozen.read_text()) == ["21:100"]
    box.refused, box.open_errors = set(), {21}  # not known to be gone: kept
    tick(box, T0 + 30)
    assert json.loads(box.paths.frozen.read_text()) == ["21:100"]
    box.open_errors = set()
    tick(box, T0 + 60)
    assert box.signals[-1] == (21, signal.SIGCONT) and not box.paths.frozen.exists()
    assert "let go 1 ssh connection(s) a cut-off tick had frozen" in box.paths.events.read_text()


def test_a_session_forked_but_not_yet_running_its_command_when_frozen_holds_the_pause(box):
    box.proc(20, "sshd", "sshd: dev [priv]", uid=0)
    box.proc(21, "sshd", "sshd: dev@notty", ppid=20)

    def forked(pid, sig):
        if sig == signal.SIGSTOP:  # the session's child, still sshd until it execs the command
            box.proc(23, "sshd", "sshd: dev@notty", ppid=21)

    box.on_signal = forked
    what, fw = tick(box, idle_box(box))
    assert what == "pause cancelled: 1 ssh session(s) starting" and box.pause_calls() == 0
    assert box.signals == [(21, signal.SIGSTOP), (21, signal.SIGCONT)]


def test_preauth_and_privsep_sshd_are_unaffected(box):
    """Root and privilege-separation sshd processes are never sessions, whatever runs below them, and the
    fence's drain still sees an unfinished handshake as one."""
    box.proc(80, "sshd", "sshd: /usr/sbin/sshd -D [listener] 1 of 10-100 startups", uid=0)
    box.proc(83, "sshd", "sshd: [accepted]", uid=0, ppid=80)
    box.proc(84, "sshd", "sshd: dev [net]", uid=110, ppid=83)
    assert l4agent.busy(box.paths, T0, {}, gpu=no_gpu) == []
    assert [p.pid for p in l4agent.preauth(l4agent.processes(box.paths))] == [83]
    box.gone(84)
    box.proc(85, "sshd", "sshd: dev@notty", ppid=83)  # authenticated; the monitor stays root
    box.proc(86, "bash", "bash -c make", ppid=85)
    assert l4agent.busy(box.paths, T0, {}, gpu=no_gpu) == ["1 ssh session(s)"]  # the monitor is not a second
    assert l4agent.preauth(l4agent.processes(box.paths)) == []


def test_a_command_that_ended_between_two_looks_counts_once(box):
    """A command too short for any tick to see running (over a ControlMaster, say) still restarts the idle
    clock: the connection's sshd reaped it, and its children's page faults grew."""
    box.proc(20, "sshd", "sshd: dev [priv]", uid=0)
    box.proc(21, "sshd", "sshd: dev@notty", ppid=20, reaped=900)
    clock = {}
    assert l4agent.busy(box.paths, T0, clock, gpu=no_gpu) == ["1 ssh session(s)"]  # first look: it ran some
    assert l4agent.busy(box.paths, T0 + 60, clock, gpu=no_gpu) == []
    box.proc(21, "sshd", "sshd: dev@notty", ppid=20, reaped=1300)  # `tools/on l4 true` came and went
    assert l4agent.busy(box.paths, T0 + 120, clock, gpu=no_gpu) == ["1 ssh session(s)"]
    assert l4agent.busy(box.paths, T0 + 180, clock, gpu=no_gpu) == []


def test_a_session_just_logged_in_counts_before_its_command_starts(box):
    box.proc(20, "sshd", "sshd: dev [priv]", uid=0)
    box.proc(21, "sshd", "sshd: dev@notty", ppid=20, start=started(T0))
    assert l4agent.busy(box.paths, T0 + 1, {}, gpu=no_gpu) == ["1 ssh session(s)"]
    assert l4agent.busy(box.paths, T0 + l4agent.SESSION_GRACE_S - 1, {}, gpu=no_gpu) == ["1 ssh session(s)"]
    assert l4agent.busy(box.paths, T0 + l4agent.SESSION_GRACE_S, {}, gpu=no_gpu) == []


def test_the_measurement_lock_is_read_never_taken_and_a_waiter_is_not_a_holder(box):
    box.hold_measure(waiter=True)
    assert l4agent.busy(box.paths, T0, {}, gpu=no_gpu) == []
    box.hold_measure()
    assert l4agent.busy(box.paths, T0, {}, gpu=no_gpu) == ["measurement lock held (GPU not sampled)"]


def test_gpu_utilisation_counts(box):
    assert l4agent.busy(box.paths, T0, {}, gpu=lambda: "37") == ["GPU utilisation 37%"]


def test_idle_helpers_count_only_while_they_work(box):
    pd = "/home/dev/c1/wt/build/release/bin/palladiond --socket s"
    box.proc(30, "exe", pd, cpu=3, nvidia=True, cwd="/")
    box.proc(33, "sccache", "/home/dev/.local/share/palladion-deps/x/sccache", cpu=7)
    box.proc(31, "systemd", "/lib/systemd/systemd --user", cpu=9999)
    box.proc(32, "cron", "/usr/sbin/cron -f", uid=0, cpu=9999)
    clock = {}
    first = l4agent.busy(box.paths, T0, clock, gpu=no_gpu)
    assert first == ["working outside a session: exe (GPU)", "working outside a session: sccache"]  # first sight
    assert l4agent.busy(box.paths, T0 + 60, clock, gpu=no_gpu) == []  # idle palladiond and sccache: not work
    box.proc(30, "exe", pd, cpu=3 + l4agent.ACTIVE_TICKS, nvidia=True)
    assert l4agent.busy(box.paths, T0 + 120, clock, gpu=no_gpu) == ["working outside a session: exe (GPU)"]
    box.proc(30, "exe", pd, cpu=3 + l4agent.ACTIVE_TICKS, start=999)  # same pid, a new process
    assert len(l4agent.busy(box.paths, T0 + 180, clock, gpu=no_gpu)) == 1


def test_detached_work_of_a_checkout_a_gate_run_or_on_the_gpu_counts_for_its_lifetime(box):
    box.proc(34, "python3", "python3 tools/lib/gate.py exec unit", cwd=str(box.paths.home / "c1/wt"))
    box.proc(35, "sleep", "sleep 600", cwd=str(box.paths.home / ".local/share/palladion-gate/runs/r1/l4/unit"))
    box.proc(36, "bench", "./bench", nvidia=True, cwd="/tmp")
    box.proc(37, "vim", "vim notes", cwd="/tmp")  # ours, not in a tree, idle after first sight
    clock = {}
    l4agent.busy(box.paths, T0, clock, gpu=no_gpu)
    assert l4agent.busy(box.paths, T0 + 3600, clock, gpu=no_gpu) == [
        "detached work: bench (GPU)", "detached work: python3", "detached work: sleep"]


def test_holds_expire_on_their_own_and_are_bounded(box):
    hid = l4agent.add_hold(box.paths, T0, T0 + 3600, "landing #58", "k0")
    assert l4agent.busy(box.paths, T0 + 10, {}, gpu=no_gpu)[0].startswith(f"hold {hid} until ")
    assert l4agent.busy(box.paths, T0 + 3600, {}, gpu=no_gpu) == []
    for until, reason in ((T0 - 1, "x"), (T0 + l4agent.MAX_HOLD_S + 1, "x"), (T0 + 60, " ")):
        with pytest.raises(SystemExit):
            l4agent.add_hold(box.paths, T0, until, reason, "k0")
    l4agent.sweep_holds(box.paths, T0 + 3600 + l4agent.SWEEP_AFTER_S)
    assert list(box.paths.holds.glob("*.json")) == []


# ------------------------------------------------------------------ the idle clock

def test_idle_for_the_whole_window_pauses_with_the_firewall_closed(box):
    box.paths.state.mkdir()
    box.paths.clock.write_text(json.dumps({"boot_id": BOOT, "last_activity": T0}))
    what, fw = tick(box, T0 + box.paths.idle_s - 60)
    assert what.startswith("idle ") and box.pause_calls() == 0
    what, fw = tick(box, T0 + l4agent.IDLE_S)
    assert what == "paused" and box.pause_calls() == 1 and fw.closed  # stays closed: going down
    assert json.loads(box.paths.fingerprint.read_text())["boot_id"] == BOOT
    what, _ = tick(box, T0 + l4agent.IDLE_S + 60)
    assert what == "pausing" and box.pause_calls() == 1


def test_a_fresh_boot_starts_the_clock_at_boot(box):
    what, _ = tick(box, T0)  # boot was an hour ago and nobody came
    assert what == "paused"
    box2 = Box(box.tmp / "b")
    what, _ = tick(box2, T0 - 3600 + 60)
    assert what.startswith("idle 60")


def test_a_caller_racing_the_pause_cancels_it_and_the_clock_restarts(box):
    box.paths.state.mkdir()
    box.paths.clock.write_text(json.dumps({"boot_id": BOOT, "last_activity": T0}))
    now = T0 + l4agent.IDLE_S

    def login(fw):
        box.proc(40, "sshd", "sshd: dev@notty")  # logged in just before the fence went up
        box.proc(41, "bash", "bash -c make", ppid=40)

    what, fw = tick(box, now, during_grace=login)
    assert what == "pause cancelled: 1 ssh session(s)" and not fw.closed and box.pause_calls() == 0
    assert box.clock()["last_activity"] == now + l4agent.GRACE_S
    assert tick(box, now + 60)[0].startswith("busy") and box.clock()["last_activity"] == now + 60


def test_busy_resets_the_clock(box):
    box.paths.state.mkdir()
    box.paths.clock.write_text(json.dumps({"boot_id": BOOT, "last_activity": T0}))
    box.hold_measure()
    what, _ = tick(box, T0 + 7200)
    assert what == "busy: measurement lock held (GPU not sampled)" and box.clock()["last_activity"] == T0 + 7200


def test_a_failed_pause_keeps_the_machine_up_says_so_and_backs_off(box):
    box.paths.state.mkdir()
    box.paths.clock.write_text(json.dumps({"boot_id": BOOT, "last_activity": T0}))
    box.pause_rc(1, "provider API unreachable")
    now = T0 + l4agent.IDLE_S
    what, fw = tick(box, now)
    assert what == "pause failed" and not fw.closed
    c = box.clock()
    assert "provider API unreachable" in c["failures"][0]["error"]
    assert c["next_attempt"] == now + l4agent.GRACE_S + l4agent.BACKOFF_S[0]
    assert "PAUSE FAILED" in box.paths.events.read_text()
    what, _ = tick(box, now + 60)
    assert what == "idle; waiting to retry the pause" and box.pause_calls() == 1
    box.pause_rc(0)
    what, _ = tick(box, c["next_attempt"])
    assert what == "paused" and "failures" not in box.clock()
    st = l4agent.status(box.paths, c["next_attempt"], gpu=no_gpu)
    assert st["pause_failures"] == [] and st["uptime_token"] == BOOT


def test_a_pause_the_provider_accepted_but_never_did_reopens(box):
    box.paths.state.mkdir()
    box.paths.clock.write_text(json.dumps({"boot_id": BOOT, "last_activity": T0, "pause_requested_at": T0}))
    fw = FakeFence()
    fw.closed = True
    what, fw = tick(box, T0 + l4agent.PAUSE_SETTLE_S, fw=fw)
    assert what == "pause did not happen" and not fw.closed and box.clock()["failures"]


def test_a_pause_request_skips_the_wait_but_not_the_in_use_check(box):
    box.paths.state.mkdir()
    box.paths.clock.write_text(json.dumps({"boot_id": BOOT, "last_activity": T0}))
    l4agent.write_json(box.paths.request, {"at": T0, "by": "k0"})
    box.proc(50, "sshd", "sshd: dev@notty")
    box.proc(51, "bash", "bash -c make", ppid=50)
    what, _ = tick(box, T0 + 30)
    assert what.startswith("busy")
    box.gone(51)
    box.gone(50)
    what, _ = tick(box, T0 + 90)
    assert what == "paused" and not box.paths.request.exists()
    l4agent.write_json(box.paths.request, {"at": T0, "by": "k0"})
    box.paths.clock.write_text(json.dumps({"boot_id": BOOT, "last_activity": T0 + 600}))
    what, _ = tick(box, T0 + 600 + l4agent.REQUEST_TTL_S)  # lapsed
    assert what.startswith("idle ")


# ------------------------------------------------------------------ after a resume

def stage_install(box):
    h = box.paths.home
    for d in ("c1/wt-a", "c1/wt-b", ".local/share/palladion-deps/linux-x86_64/abc",
              ".local/share/palladion-deps/linux-x86_64/cache/sccache", ".local/share/palladion-gate/blobs/sha256"):
        (h / d).mkdir(parents=True, exist_ok=True)
    (h / ".local/share/palladion-gate/blobs/sha256/aa").write_text("x")
    box.paths.state.mkdir(exist_ok=True)
    box.paths.disk_token.write_text("tok\n")
    box.paths.expect.write_text(json.dumps({"gpu": "NVIDIA L4", "driver": "615.71.10", "vulkan": "1.4.351"}))


def same_gpu():
    return {"gpu": "NVIDIA L4", "driver": "615.71.10"}


def test_verify_passes_on_the_same_machine_and_names_each_difference(box):
    stage_install(box)
    l4agent.fingerprint(box.paths, T0)
    assert l4agent.verify(box.paths, gpu=same_gpu, vk=lambda h: "1.4.351") == []
    import shutil
    shutil.rmtree(box.paths.home / "c1/wt-b")
    box.paths.disk_token.write_text("other\n")
    f = l4agent.verify(box.paths, gpu=lambda: {"gpu": "NVIDIA L4", "driver": "580.196.07"}, vk=lambda h: "")
    assert any("driver is 580.196.07, pinned 615.71.10" in x for x in f)
    assert any("Vulkan API is unreadable" in x for x in f)
    assert not any("wt-b" in x for x in f)  # a checkout gone is a note, not a failure
    notes = []
    l4agent.verify(box.paths, gpu=same_gpu, vk=lambda h: "1.4.351", notes=notes)
    assert notes == ["c1: missing wt-b"]
    assert any("disk token differs" in x for x in f)


def test_verify_without_a_fingerprint_fails(box):
    stage_install(box)
    assert l4agent.verify(box.paths, gpu=same_gpu, vk=lambda h: "1.4.351") == ["no fingerprint from before the pause"]


def test_the_command_line_hold_round_trip(box, capsys):
    base = ["--home", str(box.paths.home), "--state", str(box.paths.state), "--etc", str(box.paths.etc)]
    import time
    assert l4agent.main(base + ["hold", "add", "--until", str(time.time() + 600), "--reason", "timed block"]) == 0
    hid = capsys.readouterr().out.strip()
    l4agent.main(base + ["hold", "list"])
    assert json.loads(capsys.readouterr().out)[0]["reason"] == "timed block"
    l4agent.main(base + ["hold", "release", hid])
    with pytest.raises(SystemExit):
        l4agent.main(base + ["hold", "release", "../../etc/passwd"])


def test_the_machine_local_file_sets_the_idle_period_and_the_hold_ceiling(box):
    (box.paths.etc / "config.json").write_text(json.dumps({"home": str(box.paths.home), "idle_s": 600,
                                                           "max_hold_s": 3600}))
    p = l4agent.Paths(state=str(box.paths.state), proc=str(box.paths.proc), etc=str(box.paths.etc),
                      run=str(box.tmp / "run"))
    assert p.idle_s == 600 and p.home == box.paths.home
    with pytest.raises(SystemExit):
        l4agent.add_hold(p, T0, T0 + 3601, "too long", "k0")
    box.paths = p
    box.paths.state.mkdir()
    box.paths.clock.write_text(json.dumps({"boot_id": BOOT, "last_activity": T0}))
    assert tick(box, T0 + 600)[0] == "paused"


def test_a_leftover_fence_is_removed_whenever_no_pause_is_under_way(box):
    fw = FakeFence()
    fw.closed = True  # restored from somewhere, or left by a crash between close and pause
    box.proc(60, "sshd", "sshd: dev@notty")
    box.proc(61, "bash", "bash -c make", ppid=60)
    what, fw = tick(box, T0, fw=fw)
    assert what.startswith("busy") and not fw.closed


def test_only_the_accept_verb_moves_the_baseline_and_it_says_what_moved(box):
    stage_install(box)
    l4agent.fingerprint(box.paths, T0)
    newer = lambda: {"gpu": "NVIDIA L4", "driver": "620.1"}  # noqa: E731
    assert l4agent.verify(box.paths, gpu=newer, vk=lambda h: "1.4.351")  # refused
    with pytest.raises(SystemExit):
        l4agent.accept_baseline(box.paths, T0, " ", "k0", gpu=newer, vk=lambda h: "1.4.351")
    l4agent.accept_baseline(box.paths, T0, "driver update by the design session", "k0", gpu=newer,
                            vk=lambda h: "1.4.351")
    assert l4agent.verify(box.paths, gpu=newer, vk=lambda h: "1.4.351") == []
    assert "driver 615.71.10 -> 620.1" in box.paths.events.read_text()


def test_without_a_pause_command_it_only_observes(box):
    box.paths.pause_cmd.unlink()
    box.paths.state.mkdir()
    box.paths.clock.write_text(json.dumps({"boot_id": BOOT, "last_activity": T0}))
    what, fw = tick(box, T0 + l4agent.IDLE_S)
    assert what == "idle; would pause (observing)" and fw.log == ["open"]  # never closed
    tick(box, T0 + l4agent.IDLE_S + 60)
    assert box.paths.events.read_text().count("would pause now") == 1


def test_every_decision_is_logged_and_the_summary_counts_episodes_and_reasons(box):
    box.paths.pause_cmd.unlink()  # observing
    box.paths.state.mkdir()
    box.paths.clock.write_text(json.dumps({"boot_id": BOOT, "last_activity": T0}))
    box.proc(70, "sshd", "sshd: dev@notty")
    box.proc(71, "bash", "bash -c make", ppid=70)
    tick(box, T0 + 60)
    hid = l4agent.add_hold(box.paths, T0, T0 + 200, "timed block", "k0")
    tick(box, T0 + 120)
    box.gone(71)
    box.gone(70)
    tick(box, T0 + 180)
    tick(box, T0 + 200 + l4agent.IDLE_S)  # would pause
    tick(box, T0 + 260 + l4agent.IDLE_S)  # same episode
    s = l4agent.summary(box.paths)
    assert s["ticks"] == 5 and s["pause_episodes"] == 1
    assert s["outcomes"] == {"busy": 3, "idle; would pause (observing)": 2}
    assert s["reasons_by_ticks"] == {"N ssh session(s)": 2, "hold: timed block": 2}
    assert hid not in json.dumps(s)


def test_the_pause_relay_worker():
    import shutil
    import subprocess
    node = shutil.which("node")
    if not node:
        pytest.skip("no node on this machine")
    r = subprocess.run([node, "--test", str(REPO / "tools/l4agent/pause-worker/worker.test.mjs")],
                       capture_output=True, text=True, timeout=120)
    assert r.returncode == 0, r.stdout[-3000:] + r.stderr[-2000:]


def test_a_connection_with_nothing_running_in_it_does_not_count_and_status_ignores_its_own(box):
    box.proc(80, "sshd", "sshd: /usr/sbin/sshd -D [listener] 0 of 10-100 startups", uid=0)
    box.proc(81, "sshd", "sshd: dev [priv]", uid=0, ppid=80)
    box.proc(82, "sshd", "sshd: dev", ppid=81)  # ssh -N: authenticated, no session channel
    assert l4agent.busy(box.paths, T0, {}, gpu=no_gpu) == []
    assert l4agent.preauth(l4agent.processes(box.paths)) == []
    box.proc(90, "python3", "python3 l4agent.py status", ppid=82)  # status asked over that connection
    assert l4agent.busy(box.paths, T0, {}, gpu=no_gpu, me=90, observer=True) == []
    assert l4agent.busy(box.paths, T0, {}, gpu=no_gpu, me=90) == ["1 ssh session(s)"]


def test_handshakes_accepted_before_the_fence_are_drained(box):
    box.proc(80, "sshd", "sshd: /usr/sbin/sshd -D [listener] 1 of 10-100 startups", uid=0)
    box.paths.state.mkdir()
    box.paths.clock.write_text(json.dumps({"boot_id": BOOT, "last_activity": T0}))
    now = T0 + l4agent.IDLE_S

    def accepted(fw):
        box.proc(83, "sshd", "sshd: [accepted]", uid=0, ppid=80)
        box.proc(84, "sshd", "sshd: dev [net]", uid=110, ppid=83)

    sleeps = []

    accepted(None)  # under way when the fence goes up

    def sleep(s):
        sleeps.append(s)
        if len(sleeps) == 3:  # it authenticates while the agent waits; its command has not started yet
            box.proc(85, "sshd", "sshd: dev@notty", ppid=83, start=started(now + 7))
            box.gone(84)

    fw = FakeFence()
    what = l4agent.tick(box.paths, now, fence=fw, gpu=no_gpu, sleep=sleep, clock_fn=lambda: now + 8)
    assert what == "pause cancelled: 1 ssh session(s)" and box.pause_calls() == 0 and not fw.closed

    box.gone(85)
    box.paths.clock.write_text(json.dumps({"boot_id": BOOT, "last_activity": T0}))
    sleeps.clear()
    what = l4agent.tick(box.paths, now, fence=fw, gpu=no_gpu, sleep=lambda s: sleeps.append(s),
                        clock_fn=lambda: now + 40)  # a scanner that never finishes inside the drain
    assert what == "pause cancelled: 1 ssh handshake(s) still unfinished" and box.pause_calls() == 0
    assert len(sleeps) == 1 + l4agent.DRAIN_S and box.clock()["last_activity"] == T0


def test_an_unknown_pause_outcome_keeps_ssh_fenced_then_reopens(box):
    box.paths.state.mkdir()
    box.paths.clock.write_text(json.dumps({"boot_id": BOOT, "last_activity": T0}))
    box.pause_rc(2, "relay: unreachable")
    now = T0 + l4agent.IDLE_S
    what, fw = tick(box, now)
    assert what == "pause outcome unknown" and fw.closed
    what, fw = minute_ticks(box, now, now + 5 + l4agent.PAUSE_SETTLE_S, fw)
    assert what == "pause did not happen" and not fw.closed and box.clock()["failures"]


def test_the_real_fence_writes_a_tagged_nologin_and_removes_only_its_own(tmp_path):
    f = l4agent.Fence(tmp_path / "nologin")
    f.close(1200)
    text = (tmp_path / "nologin").read_text()
    assert "20 minutes" in text and "again in a minute" in text and f.is_closed()
    f.open()
    assert not (tmp_path / "nologin").exists()
    (tmp_path / "nologin").write_text("System is booting up.\n")  # systemd's: not ours
    f.open()
    assert (tmp_path / "nologin").exists()


def test_the_in_flight_marker_lives_exactly_as_long_as_the_pause_call(box):
    box.paths.state.mkdir()
    box.paths.clock.write_text(json.dumps({"boot_id": BOOT, "last_activity": T0}))
    box.pause_rc(1, "relay: refused")
    what, fw = tick(box, T0 + l4agent.IDLE_S)
    assert what == "pause failed" and not box.paths.pausing.exists() and not fw.closed
    box.pause_rc(0)
    what, fw = tick(box, T0 + l4agent.IDLE_S + l4agent.BACKOFF_S[0] + 10)
    assert what == "paused" and box.paths.pausing.exists() and fw.closed


def test_the_pause_request_is_not_part_of_the_fingerprint(box):
    stage_install(box)
    l4agent.write_json(box.paths.request, {"at": T0, "by": "k0"})
    l4agent.fingerprint(box.paths, T0)
    box.paths.request.unlink()
    assert l4agent.verify(box.paths, gpu=same_gpu, vk=lambda h: "1.4.351") == []


def new_boot(box, n):
    (box.tmp / "proc/sys/kernel/random/boot_id").write_text(f"{n:08d}-0000-4000-8000-000000000000\n")


def lose_a_blob(box):
    store = box.paths.blob_store / "sha256/ab"
    store.mkdir(parents=True, exist_ok=True)
    (store / "cdef").write_text("x")
    return store / "cdef"


def test_a_refused_or_unchecked_boot_keeps_the_last_trusted_fingerprint(box):
    stage_install(box)
    blob = lose_a_blob(box)
    l4agent.fingerprint(box.paths, T0)  # taken before a pause
    new_boot(box, 2)  # resumed
    blob.unlink()
    fails = l4agent.verify(box.paths, gpu=same_gpu, vk=lambda h: "1.4.351")
    l4agent.record_verify(box.paths, T0, fails)
    l4agent.fingerprint(box.paths, T0 + 60)  # the refused machine idles and pauses again
    assert l4agent.verify(box.paths, gpu=same_gpu, vk=lambda h: "1.4.351") == ["blob store: 1 blob(s) missing"]
    new_boot(box, 3)  # resumed again, and nobody ran the check this time
    l4agent.fingerprint(box.paths, T0 + 120)
    assert l4agent.verify(box.paths, gpu=same_gpu, vk=lambda h: "1.4.351") == ["blob store: 1 blob(s) missing"]
    l4agent.record_verify(box.paths, T0, [])  # a boot that passed may move it
    l4agent.fingerprint(box.paths, T0 + 180)
    assert l4agent.verify(box.paths, gpu=same_gpu, vk=lambda h: "1.4.351") == []


def test_split_process_sshd_titles_count_with_a_command_in_them(box):
    """OpenSSH 9.8 on: the root monitor and the user's process are both sshd-session; the command is the
    user's process's child, as with "sshd:" before."""
    box.proc(80, "sshd", "sshd: /usr/sbin/sshd -D [listener] 0 of 10-100 startups", uid=0)
    box.proc(81, "sshd-session", "sshd-session: dev [priv]", uid=0, ppid=80)
    box.proc(82, "sshd-session", "sshd-session: dev@notty", ppid=81)
    assert l4agent.busy(box.paths, T0, {}, gpu=no_gpu) == []
    box.proc(83, "bash", "bash -c make", ppid=82, cpu=5000)  # inside the session: covered by it
    assert l4agent.busy(box.paths, T0, {}, gpu=no_gpu) == ["1 ssh session(s)"]


def test_a_system_nologin_is_never_replaced_or_removed(box, tmp_path):
    f = l4agent.Fence(tmp_path / "nologin")
    (tmp_path / "nologin").write_text("System is going down.\n")
    with pytest.raises(FileExistsError):
        f.close(1200)
    box.paths.state.mkdir()
    box.paths.clock.write_text(json.dumps({"boot_id": BOOT, "last_activity": T0}))
    what = l4agent.tick(box.paths, T0 + l4agent.IDLE_S, fence=f, gpu=no_gpu, sleep=lambda s: None,
                        clock_fn=lambda: T0 + l4agent.IDLE_S)
    assert what.startswith("not pausing: a nologin that is not ours") and box.pause_calls() == 0
    assert (tmp_path / "nologin").read_text() == "System is going down.\n"


def test_a_pause_call_from_an_interrupted_tick_keeps_the_fence(box):
    box.paths.state.mkdir()
    box.paths.clock.write_text(json.dumps({"boot_id": BOOT, "last_activity": T0}))
    box.paths.pausing.write_text(BOOT + "\n")  # the call went out; the tick died before recording it
    os.utime(box.paths.pausing, (T0, T0))
    now = T0 + 30
    fw = FakeFence()
    fw.closed = True
    what, fw = tick(box, now, fw=fw)
    assert what == "pausing" and fw.closed and box.paths.pausing.exists()
    what, fw = minute_ticks(box, now, T0 + l4agent.PAUSE_SETTLE_S, fw)
    assert what == "pause did not happen" and not fw.closed and not box.paths.pausing.exists()


def test_handshakes_that_begin_after_the_fence_do_not_hold_the_pause(box):
    box.proc(80, "sshd", "sshd: /usr/sbin/sshd -D [listener] 1 of 10-100 startups", uid=0)
    box.paths.state.mkdir()
    box.paths.clock.write_text(json.dumps({"boot_id": BOOT, "last_activity": T0}))
    n = [0]

    def sleep(_s):  # a scanner opens a new pre-auth connection every second
        n[0] += 1
        box.proc(200 + n[0], "sshd", "sshd: [accepted]", uid=0, ppid=80)

    what = l4agent.tick(box.paths, T0 + l4agent.IDLE_S, fence=FakeFence(), gpu=no_gpu, sleep=sleep,
                        clock_fn=lambda: T0 + l4agent.IDLE_S + 5)
    assert what == "paused"


def test_blobs_are_compared_by_id(box):
    stage_install(box)
    store = box.paths.blob_store / "sha256"
    (store / "ab").mkdir(parents=True)
    (store / "ab" / "cdef").write_text("x")
    l4agent.fingerprint(box.paths, T0)
    (store / "ab" / "cdef").unlink()
    (store / "ab" / "0000").write_text("y")  # a different blob does not stand in for the lost one
    assert l4agent.verify(box.paths, gpu=same_gpu, vk=lambda h: "1.4.351") == ["blob store: 1 blob(s) missing"]


def test_a_hold_that_is_not_a_regular_file_is_ignored(box):
    box.paths.holds.mkdir(parents=True)
    os.mkfifo(box.paths.holds / "stall.json")
    os.symlink("/etc/passwd", box.paths.holds / "link.json")
    assert l4agent.holds(box.paths, T0) == []
    l4agent.sweep_holds(box.paths, T0)


def test_a_late_tick_on_the_same_boot_is_no_resume_the_fence_waits_for_the_settle(box):
    box.paths.state.mkdir()
    box.paths.clock.write_text(json.dumps({"boot_id": BOOT, "last_activity": T0}))
    now = T0 + l4agent.IDLE_S
    what, fw = tick(box, now)
    assert what == "paused" and fw.closed
    what, fw = tick(box, now + 301, fw=fw)  # the timer ran late: a resume would have been a new boot
    assert what == "pausing" and fw.closed and box.paths.pausing.exists()
    what, fw = tick(box, now + l4agent.GRACE_S + l4agent.PAUSE_SETTLE_S, fw=fw)
    assert what == "pause did not happen" and not fw.closed and not box.paths.pausing.exists()


def test_an_empty_or_late_system_nologin_is_not_replaced(tmp_path):
    f = l4agent.Fence(tmp_path / "nologin")
    (tmp_path / "nologin").write_text("")  # maintenance, empty
    with pytest.raises(FileExistsError):
        f.close(1200)
    assert (tmp_path / "nologin").read_text() == ""
    (tmp_path / "nologin").unlink()
    f.close(1200)
    f.close(1200)  # ours already: fine
    assert f.is_closed() and not (tmp_path / "nologin.palladion").exists()


def test_a_pause_marker_from_an_earlier_boot_is_discarded(box):
    box.paths.state.mkdir()
    box.paths.clock.write_text(json.dumps({"boot_id": "old-boot", "last_activity": T0}))
    box.paths.pausing.write_text("old-boot\n")
    what, fw = tick(box, box.paths.pausing.stat().st_mtime + 60)
    assert not what.startswith("pausing") and not box.paths.pausing.exists()


def test_nothing_queries_the_gpu_while_the_measurement_lock_is_held(box):
    def forbidden():
        raise AssertionError("nvidia-smi during a timed run")

    box.hold_measure()
    assert l4agent.busy(box.paths, T0, {}, gpu=forbidden) == ["measurement lock held (GPU not sampled)"]
    box.paths.state.mkdir()
    box.paths.clock.write_text(json.dumps({"boot_id": BOOT, "last_activity": T0}))
    assert tick(box, T0 + 7200, gpu=forbidden)[0] == "busy: measurement lock held (GPU not sampled)"
    st = l4agent.status(box.paths, T0, gpu=forbidden)
    assert st["busy"] == ["measurement lock held (GPU not sampled)"]


def test_a_pause_call_on_a_boot_whose_clock_was_never_saved_keeps_the_fence(box):
    box.paths.state.mkdir()  # no clock.json: the first tick of this boot called the pause and died
    box.paths.pausing.write_text(BOOT + "\n")
    os.utime(box.paths.pausing, (T0, T0))
    fw = FakeFence()
    fw.closed = True
    what, fw = tick(box, T0 + 30, fw=fw)
    assert what == "pausing" and fw.closed and box.paths.pausing.exists()


def test_the_hold_ceiling_runs_from_when_the_file_was_written_whoever_wrote_it(box):
    box.paths.holds.mkdir(parents=True)
    name = "20261209-070000-run-abc1234-1"
    f = box.paths.holds / f"{name}.json"
    payload = json.dumps({"until": T0 + 10 * 24 * 3600, "reason": "gate run", "by": "gate", "created": T0})
    f.write_text(payload)  # a writer with no ceiling of its own, or a wrong clock
    ceiling = box.paths.max_hold_s
    os.utime(f, (T0 - 13 * 3600, T0 - 13 * 3600))  # written 13 h ago: past the ceiling
    assert l4agent.holds(box.paths, T0) == []
    l4agent.sweep_holds(box.paths, T0)
    assert not f.exists()
    tmp = box.paths.holds / f"{name}.tmp"  # the gate's write-and-rename
    tmp.write_text(payload)
    os.utime(tmp, (T0, T0))
    os.replace(tmp, f)
    [h] = l4agent.holds(box.paths, T0 + 60)
    assert h["until"] == T0 + ceiling and h["id"] == name
    tmp.write_text(payload)  # a refresh 5 min later moves the expiry
    os.utime(tmp, (T0 + 300, T0 + 300))
    os.replace(tmp, f)
    [h] = l4agent.holds(box.paths, T0 + 360)
    assert h["until"] == T0 + 300 + ceiling
    assert l4agent.holds(box.paths, T0 + 300 + ceiling) == []


def test_a_hold_without_a_real_expiry_neither_keeps_the_machine_up_nor_lingers(box):
    box.paths.holds.mkdir(parents=True)
    f = box.paths.holds / "20261209-070000-nan.json"
    f.write_text('{"until": NaN, "reason": "a writer that wrote NaN"}')  # Python's json reads it as a float
    os.utime(f, (T0, T0))
    assert l4agent.holds(box.paths, T0) == []
    l4agent.sweep_holds(box.paths, T0)
    assert not f.exists()


def test_a_slow_pause_call_keeps_the_fence(box):
    box.paths.state.mkdir()
    box.paths.clock.write_text(json.dumps({"boot_id": BOOT, "last_activity": T0}))
    now = T0 + l4agent.IDLE_S
    times = iter([now + 35, now + 35, now + 35 + 240])  # the drain; the last check; a 4-min pause call
    fw = FakeFence()
    what = l4agent.tick(box.paths, now, fence=fw, gpu=no_gpu, sleep=lambda _s: None, clock_fn=lambda: next(times))
    assert what == "paused" and fw.closed
    what, fw = tick(box, now + 35 + 240 + 65, fw=fw)  # the next tick, a minute after that one ended
    assert what == "pausing" and fw.closed


def test_an_unknown_outcome_keeps_the_fence_as_long_as_an_accepted_pause(box):
    box.paths.state.mkdir()
    box.paths.clock.write_text(json.dumps({"boot_id": BOOT, "last_activity": T0}))
    box.pause_rc(2, "relay: no answer")  # the provider may have taken it, and pausing takes minutes
    now = T0 + l4agent.IDLE_S
    what, fw = tick(box, now)
    assert what == "pause outcome unknown" and fw.closed
    what, fw = minute_ticks(box, now, now + 5 + l4agent.PAUSE_SETTLE_S, fw)  # pausing at every tick before
    assert what == "pause did not happen" and not fw.closed
    assert "had an unknown outcome" in box.paths.events.read_text()


# ------------------------------------------------------------------ the armed paths (review before Window 2)

def idle_box(box):
    box.paths.state.mkdir(exist_ok=True)
    box.paths.clock.write_text(json.dumps({"boot_id": BOOT, "last_activity": T0}))
    return T0 + l4agent.IDLE_S


def test_the_settle_runs_from_when_the_pause_command_returned(box):
    now = idle_box(box)
    times = iter([now + 35, now + 35, now + 35 + 120])  # the drain; the last check; a call that took 2 min
    what = l4agent.tick(box.paths, now, fence=FakeFence(), gpu=no_gpu, sleep=lambda _s: None,
                        clock_fn=lambda: next(times))
    assert what == "paused" and box.clock()["pause_requested_at"] == now + 155


def test_a_failure_before_the_pause_call_reopens_logins_and_backs_off(box, monkeypatch):
    now = idle_box(box)

    def full_disk(*_a, **_k):
        raise OSError(28, "No space left on device")

    monkeypatch.setattr(l4agent, "fingerprint", full_disk)
    what, fw = tick(box, now)
    assert what == "pause failed" and not fw.closed and box.pause_calls() == 0
    assert not box.paths.pausing.exists() and "No space left" in box.clock()["failures"][0]["error"]
    what, fw = tick(box, now + 60, fw=fw)
    assert what == "idle; waiting to retry the pause" and not fw.closed and box.pause_calls() == 0


def test_work_that_starts_while_the_fingerprint_is_taken_cancels_the_pause(box, monkeypatch):
    now = idle_box(box)
    real = l4agent.fingerprint

    def slow_fingerprint(paths, t, **k):
        l4agent.add_hold(paths, t, t + 3600, "a gate run's first sync", "gate")  # lands meanwhile
        return real(paths, t, **k)

    monkeypatch.setattr(l4agent, "fingerprint", slow_fingerprint)
    what, fw = tick(box, now)
    assert what.startswith("pause cancelled: hold ") and box.pause_calls() == 0 and not fw.closed
    assert not box.paths.pausing.exists() and box.clock()["last_activity"] == now + l4agent.GRACE_S


def test_a_hold_renewed_as_it_expires_is_not_swept(box):
    hid = l4agent.add_hold(box.paths, T0, T0 + 600, "a gate run", "gate")
    l4agent.sweep_holds(box.paths, T0 + 900)  # expired 5 min ago: left for its writer to renew
    assert (box.paths.holds / f"{hid}.json").exists() and l4agent.holds(box.paths, T0 + 900) == []
    l4agent.sweep_holds(box.paths, T0 + 600 + 3601)
    assert not (box.paths.holds / f"{hid}.json").exists()


def test_real_work_found_at_the_recheck_restarts_the_idle_clock(box):
    now = idle_box(box)

    def login(fw):
        box.proc(40, "sshd", "sshd: dev@notty")
        box.proc(41, "bash", "bash -c make", ppid=40)

    what, fw = tick(box, now, during_grace=login)
    assert what == "pause cancelled: 1 ssh session(s)" and box.clock()["last_activity"] == now + l4agent.GRACE_S
    box.gone(41)  # it finished before the next tick
    box.gone(40)
    assert tick(box, now + 60)[0].startswith("idle ")


def test_a_handshake_on_either_side_of_the_fence_going_up_is_drained(box):
    """A login that arrives just before the fence is linked can pass PAM's account check and still be a
    pre-auth process when the agent looks: anything seen right after publication is waited for."""
    for side in ("before", "after"):
        box.proc(80, "sshd", "sshd: /usr/sbin/sshd -D [listener] 1 of 10-100 startups", uid=0)
        now = idle_box(box)

        class ArrivingFence(FakeFence):
            def close(self, idle_s):
                if side == "before":
                    box.proc(90, "sshd", "sshd: [accepted]", uid=0, ppid=80)  # past the account check, slow
                super().close(idle_s)
                if side == "after":
                    box.proc(90, "sshd", "sshd: [accepted]", uid=0, ppid=80)

        fw = ArrivingFence()
        what = l4agent.tick(box.paths, now, fence=fw, gpu=no_gpu, sleep=lambda _s: None, clock_fn=lambda: now + 5)
        assert what == "pause cancelled: 1 ssh handshake(s) still unfinished", side
        assert box.pause_calls() == 0 and not fw.closed and box.clock()["last_activity"] == T0  # clock kept
        # A handshake that never finishes (a scanner's) must not bring the fence back up every minute.
        fw2 = ArrivingFence()
        what = l4agent.tick(box.paths, now + 60, fence=fw2, gpu=no_gpu, sleep=lambda _s: None,
                            clock_fn=lambda: now + 65)
        assert what == "idle; waiting to retry the pause" and "close" not in fw2.log, side
        box.gone(90)
        box.paths.clock.unlink()


def test_a_pause_request_does_not_skip_the_failure_backoff(box):
    now = idle_box(box)
    box.pause_rc(1, "relay: refused")
    l4agent.write_json(box.paths.request, {"at": now - 10, "by": "k0"})
    assert tick(box, now)[0] == "pause failed"
    assert tick(box, now + 60)[0] == "idle; waiting to retry the pause" and box.pause_calls() == 1


def test_a_pause_request_from_before_a_boot_is_dropped(box):
    boot = T0 - 3600  # the staged /proc/stat's btime
    l4agent.write_json(box.paths.request, {"at": boot - 30, "by": "k0"})  # made just before the pause
    what, _ = tick(box, boot + 60)  # the resumed boot's first tick, a minute after boot
    assert what.startswith("idle 60") and not box.paths.request.exists() and box.pause_calls() == 0


def test_a_pause_request_made_on_this_boot_before_its_first_tick_is_kept(box):
    boot = T0 - 3600
    l4agent.write_json(box.paths.request, {"at": boot + 20, "by": "k0"})  # after the boot, before any tick
    what, _ = tick(box, boot + 60)
    assert what == "paused" and box.pause_calls() == 1


def test_a_full_state_disk_does_not_fence_every_tick(box, monkeypatch):
    """Neither the fingerprint nor the clock can be written: the retry deadline is kept under /run."""
    now = idle_box(box)
    real_write = l4agent.write_json

    def full_disk(*_a, **_k):
        raise OSError(28, "No space left on device")

    def write_json(p, v):
        if p == box.paths.clock:
            full_disk()
        real_write(p, v)

    monkeypatch.setattr(l4agent, "fingerprint", full_disk)
    monkeypatch.setattr(l4agent, "write_json", write_json)
    what, fw = tick(box, now)
    assert what == "pause failed" and not fw.closed and box.pause_calls() == 0
    what, fw = tick(box, now + 60, fw=fw)
    assert what == "idle; waiting to retry the pause" and fw.log.count("close") == 1 and not fw.closed
    assert box.pause_calls() == 0


def test_the_last_check_restarts_the_idle_clock_at_its_own_time(box, monkeypatch):
    now = idle_box(box)
    real = l4agent.fingerprint

    def slow_fingerprint(paths, t, **k):  # two minutes, and a gate run's hold lands meanwhile
        l4agent.add_hold(paths, t, t + 3600, "a gate run's first sync", "gate")
        return real(paths, t, **k)

    monkeypatch.setattr(l4agent, "fingerprint", slow_fingerprint)
    times = iter([now + 5, now + 125])
    what = l4agent.tick(box.paths, now, fence=FakeFence(), gpu=no_gpu, sleep=lambda _s: None,
                        clock_fn=lambda: next(times))
    assert what.startswith("pause cancelled: hold ") and box.clock()["last_activity"] == now + 125


def test_a_post_fence_scan_that_raises_takes_the_fence_down(box):
    now = idle_box(box)
    fw = FakeFence()

    def procs():
        if fw.closed:  # the scan right after the fence is linked meets an odd /proc entry
            raise UnicodeDecodeError("utf-8", b"\xff", 0, 1, "a /proc name")
        return l4agent.processes(box.paths)

    what = l4agent.tick(box.paths, now, fence=fw, gpu=no_gpu, sleep=lambda _s: None, clock_fn=lambda: now + 5,
                        procs_fn=procs)
    assert what == "pause failed" and not fw.closed and box.pause_calls() == 0
