"""K9: the native client (cpp/daemon/cli, what the `palladion` binary uses) held to contract Y8.

Each scenario is one of K3's (cpp/daemon/core/tests/py/test_daemon.py), run through
pld-client-probe instead of the Python client, against the same palladiond (`--test-jobs`) and
K3's fake daemons, so the two clients answer to the same cases. The native client sets no
deadline and no queue timeout, so K3's scenarios about those (the deadline kill, withdrawal)
have no counterpart here; it kills only in stop().
"""

from __future__ import annotations

import json
import os
import signal
import socket
import struct
import subprocess
import sys
import threading
from pathlib import Path

import flatbuffers
import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "core" / "tests" / "py"))
import test_daemon as k3  # noqa: E402  K3's runtime, fake daemons and helpers
from test_daemon import rt  # noqa: E402,F401  the fixture: a private directory, daemons killed after

from palladion.client import build_id_of, protocol  # noqa: E402
from palladion.client import wire_fb as w  # noqa: E402

PROBE = os.environ["PLD_CLIENT_PROBE"]
DAEMON, WAIT = k3.DAEMON, k3.WAIT
BUILD = build_id_of(DAEMON)


def argv(rt, *command, sock=None, daemon=DAEMON, project="native", hello=None, stall=None, start=None,
         replay=True, resources=(), zeros=(), payload_zeros=None, progress=None, progress_throw=None, go=None,
         daemon_args=()):
    (rt.dir / project).mkdir(exist_ok=True)
    a = [PROBE, "--socket", str(sock or rt.socket), "--daemon", str(daemon), "--project", str(rt.dir / project)]
    for x in ("--test-jobs", "--idle-exit", "900", *daemon_args):
        a += ["--daemon-arg", x]
    for flag, v in (("--hello", hello), ("--stall", stall), ("--start", start), ("--payload-zeros", payload_zeros),
                    ("--progress", progress), ("--progress-throw", progress_throw), ("--go", go)):
        if v is not None:
            a += [flag, str(v)]
    if not replay:
        a.append("--no-replay")
    for r in resources:
        a += ["--resource", r]
    for n in zeros:
        a += ["--resource-zeros", str(n)]
    return a + [str(c) for c in command]


class Probe:
    """The probe running one command in its own process."""

    def __init__(self, rt, *command, **kw):
        self.proc = subprocess.Popen(argv(rt, *command, **kw), stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                     text=True)

    def result(self, timeout=WAIT) -> dict:
        out, err = self.proc.communicate(timeout=timeout)
        assert self.proc.returncode == 0, err
        r = json.loads(out)
        r["payload"] = bytes.fromhex(r["payload"])
        return r


def probe(rt, *command, **kw) -> dict:
    return Probe(rt, *command, **kw).result()


def started(r: dict) -> list[str]:
    return [e for e in r["events"] if "started palladiond pid" in e]


def live_daemons(rt) -> set[int]:
    return {p for p in rt.daemon_pids() if k3.alive(p)}


def the_daemon(rt) -> int:
    k3.wait_for(lambda: len(live_daemons(rt)) == 1, "one live daemon")
    return next(iter(live_daemons(rt)))


# ------------------------------------------------------------- runtime directory, start lock


def test_the_runtime_directory_must_be_private_and_the_path_short(rt):
    wide = rt.dir / "wide"
    wide.mkdir()
    wide.chmod(0o755)
    r = probe(rt, "connect", sock=wide / "palladiond.sock")
    assert not r["ok"] and "has mode 755; it must be 700" in r["error"], r
    r = probe(rt, "connect", sock=Path("/tmp/palladiond-k9-test.sock"))
    assert not r["ok"] and ("belongs to uid 0" in r["error"] or "has mode 1777" in r["error"]), r
    r = probe(rt, "connect", sock=rt.dir / ("d" * 120) / "palladiond.sock")
    assert not r["ok"] and "over this platform's limit" in r["error"] and "PALLADION_RUNTIME_DIR" in r["error"], r
    assert not list(rt.dir.rglob("*.log"))  # nothing was started

    name = "palladiond.sock"
    longest = rt.dir / ("d" * (k3.MAX_SOCKET_PATH - len(os.fsencode(rt.dir)) - 2 - len(name))) / name
    assert len(os.fsencode(longest)) == k3.MAX_SOCKET_PATH
    longest.parent.mkdir(mode=0o700)
    r = probe(rt, "call", "test.echo", "x", sock=longest)
    assert r["ok"] and r["payload"] == b"x" and len(started(r)) == 1, r
    r = probe(rt, "connect", sock=longest.with_name(name + "x"))
    assert not r["ok"] and "over this platform's limit" in r["error"], r


def race(rt) -> list[dict]:
    """Two native clients released at one instant into a connect."""
    go = rt.dir / "go"
    go.unlink(missing_ok=True)
    probes = [Probe(rt, "connect", go=go) for _ in range(2)]
    go.touch()
    return [p.result() for p in probes]


def test_two_clients_that_find_no_daemon_start_exactly_one(rt):
    first, second = race(rt)
    assert first["ok"] and second["ok"], (first, second)
    assert first["pid"] == second["pid"] and k3.alive(first["pid"])
    assert sorted([len(started(first)), len(started(second))]) == [0, 1]
    assert rt.daemon_pids() == {first["pid"]}


def test_two_clients_that_find_the_daemon_dead_start_exactly_one(rt):
    current = probe(rt, "connect")["pid"]
    seen = {current}
    for _ in range(3):
        os.kill(current, signal.SIGKILL)
        k3.wait_dead(current)
        assert rt.socket.exists()  # the stale socket a killed daemon leaves
        first, second = race(rt)
        current = first["pid"]
        assert second["pid"] == current and k3.alive(current) and current not in seen
        starters = [r for r in (first, second) if started(r)]
        assert len(starters) == 1, (first, second)
        assert any("found no daemon listening" in e for e in starters[0]["events"])
        seen.add(current)
        assert rt.daemon_pids() == seen


def test_a_starter_that_gives_up_does_not_let_a_second_daemon_start(rt):
    slow = probe(rt, "connect", start=0.5, daemon_args=("--test-delay-listen", "3"))
    assert not slow["ok"] and "did not listen within 0.5 s" in slow["error"], slow
    b = probe(rt, "connect")
    assert b["ok"] and not started(b), b
    assert rt.daemon_pids() == {b["pid"]}


# ------------------------------------------------------------------------------ handshake


def test_a_daemon_of_another_build_is_refused_and_not_stopped(rt):
    stranger = rt.client(daemon=k3.other_build(rt))
    stranger.connect()
    r = probe(rt, "connect")
    assert not r["ok"] and r["kind"] == "BuildMismatch" and "refused this client" in r["error"], r
    assert not started(r) and k3.alive(stranger.pid)
    r = probe(rt, "stop", WAIT)
    assert r["kind"] == "BuildMismatch" and f"is build {stranger.build_id}" in r["error"], r
    assert any(f"is build {stranger.build_id} and refused this client" in e for e in r["events"]), r
    assert k3.alive(stranger.pid) and not k3.kills(r["events"])


def test_the_client_checks_the_build_the_daemon_announces(rt):
    path = rt.dir / "liar.sock"
    done = k3.fake_daemon(path, lambda conn: (k3.read_frame(conn), conn.sendall(k3.welcome_frame("0" * 64, os.getpid()))))
    r = probe(rt, "connect", sock=path)
    done()
    assert r["kind"] == "BuildMismatch" and "is build 0000" in r["error"], r


def test_the_client_checks_that_the_welcome_comes_from_the_socket_peer(rt):
    path = rt.dir / "liar.sock"
    done = k3.fake_daemon(path, lambda conn: (k3.read_frame(conn), conn.sendall(k3.welcome_frame(BUILD, 1))))
    r = probe(rt, "connect", sock=path)
    done()
    assert not r["ok"] and "says it is pid 1, but the socket's peer is pid" in r["error"], r
    assert r["pid"] == 0


# ---------------------------------------------------------------------- loss and replay


def test_a_queued_job_whose_daemon_dies_is_sent_again_whatever_its_kind(rt):
    holder = rt.client(rt.roots("h"), replay=False)
    first, second = rt.dir / "first", rt.dir / "second"
    th, held = k3.in_thread(holder.call, "test.hold", str(first).encode())
    k3.wait_for((rt.dir / "first.started").exists, "the holder's job to start")
    victim = holder.pid
    marks = rt.dir / "marks"
    marks.mkdir()
    b = Probe(rt, "call", "test.hold_once", second, progress=marks)
    k3.wait_for((marks / "queued").exists, "the probe's job to be queued")
    assert not (rt.dir / "second.started").exists()
    os.kill(victim, signal.SIGKILL)
    k3.wait_for((rt.dir / "second.started").exists, "its job to run on the next daemon")
    second.touch()
    r = b.result()
    th.join(WAIT)
    assert r["ok"] and r["pid"] != victim, r
    assert any(f"palladiond pid {victim} went away while job test.hold_once was queued; it never started, so "
               "sending it again" in e for e in r["events"]), r


def test_a_replayable_job_whose_daemon_dies_runs_once_more_and_says_so(rt):
    release, marker = rt.dir / "release", rt.dir / "release.started"
    c = Probe(rt, "call", "test.hold", release)
    k3.wait_for(marker.exists, "the job to start")
    victim = the_daemon(rt)
    marker.unlink()
    os.kill(victim, signal.SIGKILL)
    k3.wait_for(marker.exists, "the job to run again")
    release.touch()
    r = c.result()
    assert r["ok"] and r["pid"] != victim and len(started(r)) == 2, r
    assert any(f"palladiond pid {victim} went away while running job test.hold, which may have executed; the job "
               "is replayable, so running it again" in e for e in r["events"]), r
    assert not k3.kills(r["events"])


def test_a_job_that_loses_a_second_daemon_is_not_run_a_third_time(rt):
    release, marker = rt.dir / "release", rt.dir / "release.started"
    c = Probe(rt, "call", "test.hold", release)
    victims = []
    for _ in range(2):
        k3.wait_for(marker.exists, "the job to start")
        marker.unlink()
        victims.append(the_daemon(rt))
        os.kill(victims[-1], signal.SIGKILL)
        k3.wait_dead(victims[-1])
    r = c.result()
    assert r["kind"] == "DaemonDied", r
    assert f"palladiond pid {victims[1]} went away while running job test.hold" in r["error"]
    assert f"palladiond pid {victims[0]} went away running" in r["error"]
    assert not marker.exists()  # not run a third time
    assert k3.alive(r["pid"]) and r["pid"] not in victims


@pytest.mark.parametrize("job, replay, why", [("test.hold_once", True, "the job is not replayable"),
                                              ("test.hold", False, "this client does not replay jobs")])
def test_a_job_that_may_not_be_replayed_is_not_run_again(rt, job, replay, why):
    release, marker = rt.dir / "release", rt.dir / "release.started"
    c = Probe(rt, "call", job, release, replay=replay)
    k3.wait_for(marker.exists, "the job to start")
    marker.unlink()
    victim = the_daemon(rt)
    os.kill(victim, signal.SIGKILL)
    r = c.result()
    assert r["kind"] == "DaemonDied" and f"not run again: {why}" in r["error"], r
    assert not marker.exists() and k3.alive(r["pid"]) and r["pid"] != victim


def test_a_shutdown_that_loses_its_daemon_has_what_it_asked_for(rt):
    holder = rt.client(rt.roots("h"), replay=False)
    release = rt.dir / "release"
    th, held = k3.in_thread(holder.call, "test.hold", str(release).encode())
    k3.wait_for((rt.dir / "release.started").exists, "the holder's job to start")
    victim = holder.pid
    marks = rt.dir / "marks"
    marks.mkdir()
    b = Probe(rt, "call", "shutdown", "", progress=marks)
    k3.wait_for((marks / "queued").exists, "the shutdown to be queued")
    os.kill(victim, signal.SIGKILL)
    r = b.result()
    th.join(WAIT)
    assert r["ok"] and not started(r), r
    assert any(f"palladiond pid {victim} went away while job shutdown was queued: it is down, as asked" in e
               for e in r["events"]), r


# ------------------------------------------------------------------ blocked and broken sends


def test_a_send_that_stops_making_progress_is_given_up_without_a_kill(rt):
    with k3.Fake(rt, "deaf") as fake:
        r = probe(rt, "call", "test.echo", "", sock=fake.path, stall=0.5, zeros=[8 << 20])
        assert r["kind"] == "OutcomeUnknown" and "stopped making progress for 0.5 s" in r["error"], r
        assert fake.proc.poll() is None and not k3.kills(r["events"]) and not started(r)


def test_a_send_that_fails_after_started_is_not_sent_again(rt):
    with k3.Fake(rt, "started-close") as fake:
        r = probe(rt, "call", "test.echo", "", sock=fake.path, zeros=[8 << 20])
        assert r["kind"] == "OutcomeUnknown" and "not sent again" in r["error"], r
        assert fake.proc.wait(WAIT) == 0
        assert not k3.kills(r["events"])


def protocol_error_frame(text: str) -> bytes:
    b = flatbuffers.Builder(128)
    message = b.CreateString(text)
    w.ProtocolErrorStart(b)
    w.ProtocolErrorAddMessage(b, message)
    return protocol._message(b, w.Body.ProtocolError, w.ProtocolErrorEnd(b))


def test_a_send_that_fails_on_a_protocol_error_is_not_sent_again(rt):
    # The daemon answers the request's first bytes with ProtocolError and closes while the
    # client still writes: the error is the cause, so the job's fate is unknown, not "lost".
    path = rt.dir / "strict.sock"

    def script(conn):
        k3.read_frame(conn)  # Hello
        conn.sendall(k3.welcome_frame(BUILD, os.getpid()))
        conn.recv(8)
        conn.sendall(protocol_error_frame("refused"))

    done = k3.fake_daemon(path, script)
    r = probe(rt, "call", "test.echo", "", sock=path, hello=2, zeros=[8 << 20])
    done()
    assert r["kind"] == "OutcomeUnknown" and "not sent again" in r["error"], r


# --------------------------------------------------------------------------- answers


def test_an_answer_that_begins_and_stalls_is_given_up_without_a_kill(rt):
    with k3.Fake(rt, "stall") as fake:
        r = probe(rt, "call", "test.echo", "", sock=fake.path, stall=1.0)
        assert r["kind"] == "AnswerStalled" and "nothing was killed" in r["error"], r
        assert fake.proc.poll() is None and not k3.kills(r["events"])


@pytest.mark.parametrize("frame", [
    struct.pack("<IB3x", 4, 3) + b"xxxx",  # an unknown frame type
    struct.pack("<IB3B", 4, 1, 0, 1, 0) + b"xxxx",  # reserved bytes that are not zero
    struct.pack("<IB3x", (64 << 20) + 1, 1),  # a message over the limit, judged before its body
    struct.pack("<IB3x", 8, 1) + b"PLDDjunk",  # a body that does not verify
])
def test_a_malformed_answer_is_a_protocol_error_and_the_outcome_unknown(rt, frame):
    path = rt.dir / "malformed.sock"

    def script(conn):
        k3.read_frame(conn)  # Hello
        conn.sendall(k3.welcome_frame(BUILD, os.getpid()))
        k3.read_frame(conn)  # Submit
        conn.sendall(started_frame())
        conn.sendall(frame)
        conn.recv(1)  # until the client closes

    done = k3.fake_daemon(path, script)
    r = probe(rt, "call", "test.echo", "", sock=path)
    done()
    assert r["kind"] == "OutcomeUnknown" and "broke the protocol" in r["error"], r


def started_frame() -> bytes:
    b = flatbuffers.Builder(64)
    w.StartedStart(b)
    w.StartedAddRequest(b, 1)
    return protocol._message(b, w.Body.Started, w.StartedEnd(b))


def test_a_request_over_the_limits_fails_plainly_and_is_never_sent(rt):
    r = probe(rt, "call", "test.echo", "", payload_zeros=protocol.MAX_MESSAGE + 1)
    assert r["kind"] == "ProtocolError" and "over the limit" in r["error"] and "nothing was sent" in r["error"], r
    again = probe(rt, "call", "test.echo", "x")
    assert again["ok"] and again["payload"] == b"x" and rt.daemon_pids() == {again["pid"]}


def test_a_progress_callback_that_throws_closes_the_call_and_nothing_is_replayed(rt):
    holder = rt.client(rt.roots("h"))
    hold = rt.dir / "hold"
    th, _ = k3.in_thread(holder.call, "test.hold", str(hold).encode(), deadline=WAIT)
    k3.wait_for((rt.dir / "hold.started").exists, "the holder's job to start")
    queued = rt.dir / "queued"
    r = probe(rt, "call", "test.hold_once", queued, progress_throw="queued")
    assert r["kind"] == "Interrupted", r
    hold.touch()
    th.join(WAIT)
    assert probe(rt, "call", "test.echo", "next")["payload"] == b"next"
    assert not (rt.dir / "queued.started").exists()  # closing withdrew it
    started_ = rt.dir / "started"
    r = probe(rt, "call", "test.hold_once", started_, progress_throw="started")
    assert r["kind"] == "Interrupted", r
    k3.wait_for((rt.dir / "started.started").exists, "the job to run")
    (rt.dir / "started.started").unlink()
    started_.touch()
    after = probe(rt, "call", "test.echo", "after")
    assert after["payload"] == b"after" and not (rt.dir / "started.started").exists()
    assert not k3.kills(r["events"] + after["events"])


# ------------------------------------------------------------------- connect and stop


def test_a_daemon_that_does_not_answer_hello_is_named_and_left_alone(rt):
    with k3.Fake(rt, "mute") as fake:
        r = probe(rt, "connect", sock=fake.path, hello=0.3)
        assert r["kind"] == "DaemonError", r
        assert str(fake.path) in r["error"] and BUILD in r["error"] and "palladion daemon stop" in r["error"]
        assert "nothing was killed" in r["error"]
        assert fake.proc.poll() is None and not k3.kills(r["events"]) and not started(r)


@pytest.mark.skipif(sys.platform == "darwin", reason="macOS refuses a connect to a full backlog like an absent "
                                                     "listener (contract Y8)")
def test_a_listener_whose_backlog_is_full_is_named_and_left_alone(rt):
    with k3.Fake(rt, "backlog") as fake:
        pending = []
        while len(pending) < 64:
            s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            s.setblocking(False)
            try:
                s.connect(str(fake.path))
            except BlockingIOError:
                s.close()
                break
            pending.append(s)
        assert pending, "the backlog took no connection"
        try:
            r = probe(rt, "connect", sock=fake.path, hello=0.5)
            assert r["kind"] == "DaemonError" and str(fake.path) in r["error"] and BUILD in r["error"], r
            assert "palladion daemon stop" in r["error"] and "nothing was killed" in r["error"]
            assert fake.proc.poll() is None and not k3.kills(r["events"]) and not started(r)
        finally:
            for s in pending:
                s.close()


def test_stop_kills_only_the_process_at_the_other_end_of_its_connection(rt):
    with k3.Fake(rt, "mute") as fake:
        reaper, _ = k3.in_thread(fake.proc.wait)
        r = probe(rt, "stop", 0.5, sock=fake.path)
        reaper.join(WAIT)
        assert fake.proc.returncode == -signal.SIGKILL, r
        assert any(e.startswith(f"killed palladiond pid {fake.proc.pid}") and "(stop)" in e for e in r["events"]), r
        assert not started(r)


def test_stop_reports_a_daemon_that_exits_on_its_own_and_kills_nothing(rt):
    with k3.Fake(rt, "mute-exit", "0.5") as fake:
        r = probe(rt, "stop", WAIT, sock=fake.path)
        assert fake.proc.wait(WAIT) == 0
        assert r["ok"] and r["events"] == [f"stopped palladiond pid {fake.proc.pid} at {fake.path}"], r


def test_stop_shuts_a_responsive_daemon_down(rt):
    daemon = probe(rt, "connect")["pid"]
    r = probe(rt, "stop", 10)
    k3.wait_dead(daemon)
    assert r["ok"] and r["events"] == [f"stopped palladiond pid {daemon} at {rt.socket}"], r
    r = probe(rt, "stop", 10)
    assert r["events"] == [f"no palladiond listens at {rt.socket}: nothing to stop"], r
    again = probe(rt, "call", "test.echo", "x")
    assert again["ok"] and again["pid"] != daemon and len(started(again)) == 1


def test_stop_kills_a_daemon_hung_in_a_job_and_its_native_owner_kills_nothing(rt):
    marks = rt.dir / "marks"
    marks.mkdir()
    owner = Probe(rt, "call", "test.hang", "", replay=False, progress=marks)
    k3.wait_for((marks / "started").exists, "the hung job to start")
    daemon = the_daemon(rt)
    r = probe(rt, "stop", 0.5, project="b")
    k3.wait_dead(daemon)
    assert any(e.startswith(f"killed palladiond pid {daemon} at {rt.socket}: it did not stop within 0.5 s")
               for e in r["events"]), r
    o = owner.result()
    assert o["kind"] == "DaemonDied" and not k3.kills(o["events"]), o
