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
import time
from pathlib import Path

import flatbuffers
import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "core" / "tests" / "py"))
import test_daemon as k3  # noqa: E402  K3's runtime, fake daemons and helpers
from test_daemon import rt  # noqa: E402,F401  the fixture: a private directory, daemons killed after

from palladion.client import build_id_of, protocol  # noqa: E402
from palladion.client import wire_fb as w  # noqa: E402
from palladion.runner import jobs_fb as J  # noqa: E402

PROBE = os.environ["PLD_CLIENT_PROBE"]
DAEMON, WAIT = k3.DAEMON, k3.WAIT
BUILD = build_id_of(DAEMON)


def argv(rt, *command, sock=None, daemon=DAEMON, project="native", raw_project=None, hello=None, stall=None,
         start=None, replay=True, resources=(), zeros=(), payload_zeros=None, progress=None, progress_throw=None,
         hold_after_throw=None, go=None, between=None, at_stop_expiry=None, out=None, notes=False, daemon_args=()):
    (rt.dir / project).mkdir(exist_ok=True)
    a = [PROBE, "--socket", str(sock or rt.socket), "--daemon", str(daemon), "--project", str(rt.dir / project)]
    for x in ("--test-jobs", "--idle-exit", "900", *daemon_args):
        a += ["--daemon-arg", x]
    for flag, v in (("--hello", hello), ("--stall", stall), ("--start", start), ("--payload-zeros", payload_zeros),
                    ("--progress", progress), ("--progress-throw", progress_throw),
                    ("--hold-after-throw", hold_after_throw), ("--go", go), ("--between", between),
                    ("--at-stop-expiry", at_stop_expiry),
                    ("--out", out), ("--raw-project", raw_project)):
        if v is not None:
            a += [flag, str(v)]
    if not replay:
        a.append("--no-replay")
    if notes:
        a.append("--notes")
    for r in resources:
        a += ["--resource", r]
    for n in zeros:
        a += ["--resource-zeros", str(n)]
    return a + [str(c) for c in command]


class Probe:
    """The probe running its commands in its own process. `closed` names standard descriptors
    (0, 1, 2) the probe starts with closed; `cwd` is its working directory."""

    def __init__(self, rt, *command, closed=(), cwd=None, **kw):
        self.out = kw.get("out")
        a = argv(rt, *command, **kw)
        if closed:
            a = ["/bin/sh", "-c", 'exec "$@" ' + " ".join(f"{fd}<&-" if fd == 0 else f"{fd}>&-" for fd in closed),
                 "sh", *a]
        self.proc = subprocess.Popen(a, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, cwd=cwd)

    def result(self, timeout=WAIT) -> dict:
        try:
            out, err = self.proc.communicate(timeout=timeout)
        except subprocess.TimeoutExpired:
            self.proc.kill()  # not communicate(): a daemon it started may hold its pipes
            self.proc.wait()
            raise AssertionError(f"the probe did not finish within {timeout} s") from None
        assert self.proc.returncode == 0, err
        r = json.loads(Path(self.out).read_text() if self.out else out)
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


def protocol_error_frame(text: str) -> bytes:
    b = flatbuffers.Builder(128)
    message = b.CreateString(text)
    w.ProtocolErrorStart(b)
    w.ProtocolErrorAddMessage(b, message)
    return protocol._message(b, w.Body.ProtocolError, w.ProtocolErrorEnd(b))


def started_frame(request: int = 1) -> bytes:
    b = flatbuffers.Builder(64)
    w.StartedStart(b)
    w.StartedAddRequest(b, request)
    return protocol._message(b, w.Body.Started, w.StartedEnd(b))


def queued_frame(request: int = 1) -> bytes:
    b = flatbuffers.Builder(64)
    w.QueuedStart(b)
    w.QueuedAddRequest(b, request)
    return protocol._message(b, w.Body.Queued, w.QueuedEnd(b))


def result_frame(payload: bytes = b"", resources: tuple[int, ...] = (), request: int = 1) -> bytes:
    b = flatbuffers.Builder(256)
    data = b.CreateByteVector(payload)
    w.ResultStartResourcesVector(b, len(resources))
    for size in reversed(resources):
        b.PrependUint64(size)
    sizes = b.EndVector()
    w.ResultStart(b)
    w.ResultAddRequest(b, request)
    w.ResultAddStatus(b, w.JobStatus.Ok)
    w.ResultAddPayload(b, data)
    w.ResultAddResources(b, sizes)
    return protocol._message(b, w.Body.Result, w.ResultEnd(b))


def greet(conn) -> None:
    """A fake daemon's handshake: reads the Hello and answers it as this build, from this pid."""
    k3.read_frame(conn)
    conn.sendall(k3.welcome_frame(BUILD, os.getpid()))


# A daemon played by another process (so a client that wrongly kills it kills only it), on the
# connection stop() makes: it reads the pipelined Hello and Submit, then answers by its mode.
# argv: the socket path, the build id, the mode and its arguments.
STOP_FAKE = r"""
import os, socket, struct, sys, time
import flatbuffers
from palladion.client import protocol
from palladion.client import wire_fb as w

path, build_id, mode = sys.argv[1], sys.argv[2], sys.argv[3]


def read_frame(conn):
    data = b""
    while len(data) < 8:
        chunk = conn.recv(8 - len(data))
        assert chunk, "the client closed the connection"
        data += chunk
    n = struct.unpack_from("<I", data)[0]
    body = b""
    while len(body) < n:
        chunk = conn.recv(n - len(body))
        assert chunk, "the client closed the connection mid-frame"
        body += chunk
    return body


def welcome(build, pid):
    b = flatbuffers.Builder(256)
    bid, proto = b.CreateString(build), b.CreateString(protocol.protocol_id())
    w.WelcomeStart(b)
    w.WelcomeAddBuildId(b, bid)
    w.WelcomeAddProtocol(b, proto)
    w.WelcomeAddPid(b, pid)
    return protocol._message(b, w.Body.Welcome, w.WelcomeEnd(b))


def queued():
    b = flatbuffers.Builder(64)
    w.QueuedStart(b)
    w.QueuedAddRequest(b, 1)
    return protocol._message(b, w.Body.Queued, w.QueuedEnd(b))


server = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
server.bind(path)
server.listen(8)
print("ready", flush=True)
conn = server.accept()[0]
read_frame(conn)  # Hello
read_frame(conn)  # Submit(shutdown), pipelined
if mode == "welcome":  # a Welcome stop may not use (argv: its build, its pid or "self"), then silence
    conn.sendall(welcome(sys.argv[4], os.getpid() if sys.argv[5] == "self" else int(sys.argv[5])))
elif mode == "flood":  # a Welcome, then Queued frames as fast as it can, for ever
    conn.setsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF, 4 << 20)
    conn.sendall(welcome(build_id, os.getpid()))
    blob = queued() * 25000
    try:
        while True:
            conn.sendall(blob)
    except OSError:
        pass  # the client closed
elif mode == "at-expiry":  # a Welcome, silence, then at the test's word (its `send` file in the
    # directory argv[4]), while the client waits at the stop's expiry, what argv[5] names:
    # "more" fills the client's side past its drain bound; "partial" is the first bytes of a frame.
    gate, what = sys.argv[4], sys.argv[5]
    conn.setsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF, 1 << 20)
    conn.sendall(welcome(build_id, os.getpid()))
    while not os.path.exists(os.path.join(gate, "send")):
        time.sleep(0.001)
    data = queued() * (128000 // len(queued()) + 1) if what == "more" else queued()[:5]
    conn.setblocking(False)  # what fits now, never a wait: the client is not reading
    sent = 0
    try:
        while sent < len(data):
            sent += conn.send(data[sent:sent + 16384])
    except BlockingIOError:
        pass
    # Sent on a Unix socket is in the client's receive queue: there is no wire in between.
    with open(os.path.join(gate, "sent.tmp"), "w") as f:
        f.write(str(sent))
    os.rename(os.path.join(gate, "sent.tmp"), os.path.join(gate, "sent"))
while True:
    time.sleep(60)
"""


class StopFake(k3.Fake):
    def __init__(self, rt, mode: str, *args: str):
        self.path = rt.dir / f"stop-{mode}.sock"
        self.proc = subprocess.Popen([sys.executable, "-c", STOP_FAKE, str(self.path), BUILD, mode, *args],
                                     stdout=subprocess.PIPE, text=True)
        self.ready()


# ------------------------------------------------------------- runtime directory, start lock


def test_the_runtime_directory_must_be_private_and_the_path_short(rt):
    wide = rt.dir / "wide"
    wide.mkdir()
    wide.chmod(0o755)
    r = probe(rt, "connect", sock=wide / "palladiond.sock")
    assert not r["ok"] and "has mode 755; it must be 700" in r["error"], r
    r = probe(rt, "connect", sock=Path("/tmp/palladiond-k9-test.sock"))
    # /tmp is root's, mode 1777: another user's directory to a user; to root its own, and too wide
    # (the client shows the permission bits, 777).
    expected = "has mode 777; it must be 700" if os.getuid() == 0 else "belongs to uid 0"
    assert not r["ok"] and expected in r["error"], r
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


def test_a_relative_socket_is_taken_from_the_working_directory(rt):
    # Its runtime directory is the working directory: checked, and a daemon started there.
    wide = rt.dir / "wide"
    wide.mkdir()
    wide.chmod(0o755)
    r = probe(rt, "connect", sock="s.sock", cwd=wide)
    assert not r["ok"] and f"the runtime directory {wide.resolve()} has mode 755" in r["error"], r
    private = rt.dir / "private"
    private.mkdir(mode=0o700)
    r = probe(rt, "call", "test.echo", "x", sock="s.sock", cwd=private)
    assert r["ok"] and r["payload"] == b"x" and len(started(r)) == 1, r
    assert (private / "s.sock").is_socket()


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


@pytest.mark.parametrize("closed", [(), (0,), (0, 1, 2)], ids=["stdio open", "stdin closed", "stdio closed"])
def test_a_starter_that_gives_up_does_not_let_a_second_daemon_start(rt, closed):
    # With the starter's standard descriptors closed, the lock and the ready pipe would take
    # their numbers; the daemon must still be handed the lock, not /dev/null in its place.
    out = rt.dir / "slow.json" if 1 in closed else None
    slow = Probe(rt, "connect", start=0.5, daemon_args=("--test-delay-listen", "3"), closed=closed,
                 out=out).result()
    assert not slow["ok"] and "did not listen within 0.5 s" in slow["error"], slow
    b = probe(rt, "connect")
    assert b["ok"] and not started(b), b
    assert rt.daemon_pids() == {b["pid"]}


def test_a_client_with_stdout_closed_reads_the_build_id_and_starts_a_daemon(rt):
    out = rt.dir / "probe.json"
    r = Probe(rt, "call", "test.echo", "x", closed=(1,), out=out).result()
    assert r["ok"] and r["payload"] == b"x" and len(started(r)) == 1, r


def test_a_daemon_log_that_cannot_be_opened_starts_nothing(rt):
    # Without its log the daemon would inherit the starter's stdout and stderr.
    home = rt.dir / "nolog"
    home.mkdir(mode=0o700)
    sock = home / "palladiond.sock"
    log = home / "palladiond.sock.log"
    log.mkdir()
    try:
        r = Probe(rt, "connect", sock=sock).result(timeout=30)
        assert not r["ok"] and f"cannot open the daemon's log {log}" in r["error"], r
        assert "palladiond was not started" in r["error"] and not started(r) and not sock.exists()
    finally:
        log.rmdir()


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
    for end in ("[gpu] device lost: vulkan x (y/-4)", "[gpu][metal] the machine is short of memory: x\n[gpu][metal] watchdog: y"):
        k3.wait_for(marker.exists, "the job to start")
        marker.unlink()
        victims.append(the_daemon(rt))
        for log in rt.dir.rglob("*.log"):
            with open(log, "a") as f:
                f.write(f"palladiond: drawing with the package's shaders Grade, Paper\n{end}\n")
        os.kill(victims[-1], signal.SIGKILL)
        k3.wait_dead(victims[-1])
    r = c.result()
    assert r["kind"] == "DaemonDied", r
    assert "; its work on the GPU stood still while it drew with the shaders Grade, Paper ([gpu][metal] the machine is short of memory: x [gpu][metal] watchdog: y)" in r["error"]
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


def test_what_the_daemon_says_of_a_running_job_reaches_a_client_that_asks(rt):
    release = rt.dir / "release"
    release.touch()
    told = probe(rt, "call", "test.note", release, notes=True)
    assert told["ok"] and [e for e in told["events"] if e.startswith("note")] == ["note: waits: for its release"], told
    # One that doesn't ask gets none: after Started the first byte is its answer's.
    assert probe(rt, "call", "test.note", release)["ok"]
    assert rt.client(rt.roots("python")).call("test.note", str(release).encode(), deadline=WAIT).payload == b""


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


@pytest.mark.parametrize("answer, why", [
    (protocol_error_frame("refused"), "the daemon answered with ProtocolError: refused"),
    (started_frame(request=2), "sent a Started message"),
    (protocol.submit(1, "test.echo", {}, b"", []), "sent a Submit message"),
], ids=["ProtocolError", "Started of another request", "a client's message"])
def test_a_send_that_fails_on_a_protocol_error_is_not_sent_again(rt, answer, why):
    # The daemon answers the request's first bytes and closes while the client still writes.
    # Only a Queued for the request may come before a drained end that means "ran nothing";
    # anything else is the cause, so the job's fate is unknown and it is not sent again.
    path = rt.dir / "strict.sock"

    def script(conn):
        greet(conn)
        conn.recv(8)
        conn.sendall(answer)

    done = k3.fake_daemon(path, script)
    r = probe(rt, "call", "test.echo", "", sock=path, hello=2, zeros=[8 << 20])
    done()
    assert r["kind"] == "OutcomeUnknown" and "not sent again" in r["error"] and why in r["error"], r


def test_a_job_whose_write_fails_at_a_drained_end_is_resent_at_most_three_times(rt):
    # Each connection is greeted, takes a few bytes of the Submit and ends, with no Started,
    # while the client still writes: a failed write, then a clean end. The job ran nothing, so
    # it is sent again, three times, and then the client gives up.
    path = rt.dir / "drop.sock"
    server = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    server.bind(str(path))
    server.listen(8)
    server.settimeout(0.05)
    served, failures, stop = [], [], threading.Event()

    def serve():
        while not stop.is_set():
            try:
                conn, _ = server.accept()
            except TimeoutError:
                continue
            with conn:
                conn.settimeout(WAIT)
                try:
                    greet(conn)
                    conn.recv(64)
                    served.append(1)
                except Exception as e:  # noqa: BLE001 - reported to the test
                    failures.append(e)

    t = threading.Thread(daemon=True, target=serve)
    t.start()
    try:
        r = probe(rt, "call", "test.echo", "", sock=path, hello=5, zeros=[8 << 20])
    finally:
        stop.set()
        t.join(WAIT)
        server.close()
    assert not failures, failures
    assert len(served) == 4, (served, r)
    assert r["kind"] == "DaemonError" and "went away 4 times before job test.echo started" in r["error"], r
    assert len([e for e in r["events"] if "was queued; it never started, so sending it again" in e]) == 3, r


@pytest.mark.skipif(sys.platform == "darwin", reason="on macOS a write to a peer that shut its read half succeeds "
                                                     "(the bytes are dropped), so no write fails")
def test_the_drain_after_a_failed_write_is_bounded_by_the_stall_timeout(rt):
    # The peer stops reading for good but keeps its write half open: the write fails and the
    # drain that follows waits stall_timeout, not hello_timeout.
    path = rt.dir / "halfshut.sock"
    release = threading.Event()

    def script(conn):
        greet(conn)
        conn.recv(64)
        conn.shutdown(socket.SHUT_RD)
        release.wait(WAIT)

    done = k3.fake_daemon(path, script)
    begun = time.monotonic()
    r = probe(rt, "call", "test.echo", "", sock=path, hello=60, stall=0.5, zeros=[8 << 20])
    elapsed = time.monotonic() - begun
    release.set()
    done()
    assert r["kind"] == "OutcomeUnknown" and "did not end within 0.5 s" in r["error"], r
    assert elapsed < 30, elapsed


# --------------------------------------------------------------------------- answers


def test_an_answer_that_begins_and_stalls_is_given_up_without_a_kill(rt):
    with k3.Fake(rt, "stall") as fake:
        r = probe(rt, "call", "test.echo", "", sock=fake.path, stall=1.0)
        assert r["kind"] == "AnswerStalled" and "nothing was killed" in r["error"], r
        assert fake.proc.poll() is None and not k3.kills(r["events"])


@pytest.mark.parametrize("frame, why", [
    (struct.pack("<IB3x", 4, 3) + b"xxxx", "a frame of type 3"),
    (struct.pack("<IB3B", 4, 1, 0, 1, 0) + b"xxxx", "non-zero reserved bytes"),
    (struct.pack("<IB3x", (64 << 20) + 1, 1), "an oversized message"),  # judged before its body
    (struct.pack("<IB3x", 8, 1) + b"PLDDjunk", "without the file identifier"),  # PLDD belongs at 4..7
    (struct.pack("<IB3x", 8, 1) + struct.pack("<I", 1000) + b"PLDD", "fails FlatBuffers verification"),
], ids=["unknown type", "reserved bytes", "oversize", "identifier misplaced", "root offset out of the buffer"])
def test_a_malformed_answer_is_a_protocol_error_and_the_outcome_unknown(rt, frame, why):
    path = rt.dir / "malformed.sock"

    def script(conn):
        greet(conn)
        k3.read_frame(conn)  # Submit
        conn.sendall(started_frame())
        conn.sendall(frame)
        conn.recv(1)  # until the client closes

    done = k3.fake_daemon(path, script)
    r = probe(rt, "call", "test.echo", "", sock=path)
    done()
    assert r["kind"] == "OutcomeUnknown" and "broke the protocol" in r["error"] and why in r["error"], r


@pytest.mark.parametrize("second", [started_frame(), queued_frame()], ids=["Started", "Queued"])
def test_after_started_only_the_result_may_come(rt, second):
    path = rt.dir / "twice.sock"

    def script(conn):
        greet(conn)
        k3.read_frame(conn)  # Submit
        conn.sendall(started_frame() + second + result_frame(b"answer"))
        conn.recv(1)  # until the client closes

    done = k3.fake_daemon(path, script)
    r = probe(rt, "call", "test.echo", "", sock=path)
    done()
    assert r["kind"] == "OutcomeUnknown" and "broke the protocol" in r["error"], r
    assert "after its Started" in r["error"] and "not sent again" in r["error"] and not started(r), r


def call_frame(request: int = 1, call: int = 1) -> bytes:
    b = flatbuffers.Builder(64)
    payload = b.CreateByteVector(b"step")
    w.CallStart(b)
    w.CallAddRequest(b, request)
    w.CallAddCall(b, call)
    w.CallAddGrant(b, 7)
    w.CallAddPayload(b, payload)
    return protocol._message(b, w.Body.Call, w.CallEnd(b))


def test_a_call_from_a_session_job_is_refused_by_name_and_ends_the_session(rt):
    # The native client submits no job that calls its client and answers no calls (Y8's
    # session): a Call is refused by name, and the connection closed, which ends the session.
    path = rt.dir / "session.sock"
    closed = []

    def script(conn):
        greet(conn)
        k3.read_frame(conn)  # Submit
        conn.sendall(queued_frame() + started_frame() + call_frame())
        closed.append(conn.recv(1) == b"")  # the client answers nothing and closes

    done = k3.fake_daemon(path, script)
    r = probe(rt, "call", "test.echo", "", sock=path)
    done()
    assert r["kind"] == "OutcomeUnknown" and "called its client (call 1)" in r["error"], r
    assert "answers no calls" in r["error"] and "not sent again" in r["error"], r
    assert closed == [True]


def test_a_resource_header_unlike_its_announcement_is_refused_before_its_body(rt):
    # The Result announces one resource of 4 bytes; the header that follows says 5, and no body
    # comes. The header is judged at once: no wait for the body (that would last stall_timeout).
    path = rt.dir / "resource.sock"

    def script(conn):
        greet(conn)
        k3.read_frame(conn)  # Submit
        conn.sendall(started_frame() + result_frame(b"", (4,)) + struct.pack("<IB3x", 5, 2))
        conn.recv(1)  # until the client closes

    done = k3.fake_daemon(path, script)
    begun = time.monotonic()
    r = probe(rt, "call", "test.echo", "", sock=path, stall=60)
    elapsed = time.monotonic() - begun
    done()
    assert r["kind"] == "OutcomeUnknown" and "a resource of another length than announced" in r["error"], r
    assert elapsed < 30, elapsed


def test_resources_travel_whole_and_in_order(rt):
    r = probe(rt, "call", "test.echo", "p", resources=("ab", "", "cdef"))
    assert r["ok"] and r["payload"] == b"p", r
    assert r["resources"] == [2, 0, 4] and r["resources_hex"] == ["6162", "", "63646566"], r


@pytest.mark.parametrize("payload", [protocol.MAX_MESSAGE + 1, protocol.MAX_MESSAGE - 64],
                         ids=["payload over the limit", "payload under it, request over it"])
def test_a_request_over_the_limits_fails_plainly_and_is_never_sent(rt, payload):
    # The fake daemon greets and records every byte that follows the Hello until the client
    # closes. Both requests are refused before the client connects at all, so neither can start
    # a daemon or meet a connection failure first.
    path = rt.dir / "count.sock"
    server = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    server.bind(str(path))
    server.listen(1)
    server.settimeout(0.05)
    after_hello, failures, stop = [], [], threading.Event()

    def serve():
        while not stop.is_set():
            try:
                conn, _ = server.accept()
            except TimeoutError:
                continue
            with conn:
                conn.settimeout(WAIT)
                try:
                    greet(conn)
                    n = 0
                    while chunk := conn.recv(1 << 16):
                        n += len(chunk)
                    after_hello.append(n)
                except Exception as e:  # noqa: BLE001 - reported to the test
                    failures.append(e)
            return

    t = threading.Thread(daemon=True, target=serve)
    t.start()
    try:
        r = probe(rt, "call", "test.echo", "", sock=path, payload_zeros=payload)
    finally:
        stop.set()
        t.join(WAIT)
        server.close()
    assert not failures, failures
    assert r["kind"] == "ProtocolError" and "over the limit" in r["error"] and "nothing was sent" in r["error"], r
    assert after_hello == [], after_hello


def test_a_root_that_is_not_absolute_is_refused_and_nothing_is_sent(rt):
    r = probe(rt, "call", "test.echo", "x", raw_project="relative/project")
    assert r["kind"] == "ProtocolError" and "the project root of job test.echo is not absolute" in r["error"], r
    assert "nothing was sent" in r["error"] and not started(r) and not rt.daemon_pids(), r


def test_a_progress_callback_that_throws_closes_the_call_and_nothing_is_replayed(rt):
    holder = rt.client(rt.roots("h"))
    hold = rt.dir / "hold"
    th, _ = k3.in_thread(holder.call, "test.hold", str(hold).encode(), deadline=WAIT)
    k3.wait_for((rt.dir / "hold.started").exists, "the holder's job to start")
    # Thrown while queued: the probe keeps its client alive until `release`, so only the
    # client's own close can withdraw the job, not the process's exit.
    queued, release = rt.dir / "queued", rt.dir / "release"
    p = Probe(rt, "call", "test.hold_once", queued, progress_throw="queued", hold_after_throw=release)
    k3.wait_for(Path(f"{release}.waiting").exists, "the callback to throw")
    hold.touch()
    th.join(WAIT)
    # Had the job still been queued, it would be admitted now, ahead of this echo.
    nxt = rt.client(rt.roots("n"))
    te, echoed = k3.in_thread(nxt.call, "test.echo", b"next")
    k3.wait_for(lambda: echoed or (rt.dir / "queued.started").exists(), "the echo, or the queued job to start")
    admitted = (rt.dir / "queued.started").exists()
    queued.touch()
    te.join(WAIT)
    assert not admitted and echoed[0].payload == b"next", echoed  # closing withdrew it
    release.touch()
    r = p.result()
    assert r["kind"] == "Interrupted", r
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


def test_running_on_a_reused_client_asks_the_daemon_again(rt):
    between = rt.dir / "between"
    between.mkdir()
    p = Probe(rt, "connect", "running", between=between)
    k3.wait_for((between / "done-0").exists, "the connect")
    daemon = the_daemon(rt)
    os.kill(daemon, signal.SIGKILL)
    k3.wait_dead(daemon)
    (between / "go-0").touch()
    r = p.result()
    assert r["ok"] and r["payload"] == b"\x00", r


@pytest.mark.parametrize("wait", ["-1", "nan", "inf", "1e300"])
def test_stop_refuses_a_wait_it_cannot_keep_before_it_sends_anything(rt, wait):
    with k3.Fake(rt, "mute") as fake:
        r = probe(rt, "stop", wait, sock=fake.path)
        assert r["kind"] == "DaemonError" and "Nothing was sent" in r["error"], r
        assert fake.proc.poll() is None and not k3.kills(r["events"]) and not r["events"], r


@pytest.mark.parametrize("build, pid, kind, text", [
    ("0" * 64, "self", "BuildMismatch", "is build 0000"),
    (BUILD, "1", "DaemonError", "says it is pid 1, but the socket's peer is pid"),
], ids=["another build", "another pid"])
def test_stop_kills_nothing_whose_welcome_it_may_not_use(rt, build, pid, kind, text):
    with StopFake(rt, "welcome", build, pid) as fake:
        r = probe(rt, "stop", 1.0, sock=fake.path)
        assert r["kind"] == kind and text in r["error"] and "nothing was killed" in r["error"], r
        assert fake.proc.poll() is None and not k3.kills(r["events"]), r


def test_stop_is_not_held_past_its_budget_by_a_peer_that_keeps_sending(rt):
    # What the client finds when the budget ends depends on how far the sender got, which the
    # scheduler decides: 64 KiB or more waiting, part of a frame, or (the sender descheduled at
    # a frame boundary) nothing, which is a silent peer and is killed. Each is checked
    # deterministically below; here only the bound, and that the outcome is one of those.
    with StopFake(rt, "flood") as fake:
        begun = time.monotonic()
        r = Probe(rt, "stop", 0.5, sock=fake.path).result(timeout=30)
        elapsed = time.monotonic() - begun
        assert elapsed < 20, elapsed
        if k3.kills(r["events"]):
            assert r["ok"] and any(e.startswith(f"killed palladiond pid {fake.proc.pid}") for e in r["events"]), r
        else:
            assert r["kind"] == "DaemonError" and "nothing was killed" in r["error"], r
            assert "still sending" in r["error"] or "incomplete" in r["error"], r
            assert fake.proc.poll() is None, r


@pytest.mark.parametrize("send, text", [("more", "was still sending when the stop's budget ran out"),
                                        ("partial", "to the stop is incomplete")])
def test_what_is_waiting_when_the_stop_expires_is_named_and_kills_nothing(rt, send, text):
    # The probe holds the client at the budget's end while the fake writes: 64 KiB or more
    # waiting (the drain's bound reached) or part of a frame, never a scheduler's choice.
    gate = rt.dir / f"gate-{send}"
    gate.mkdir()
    with StopFake(rt, "at-expiry", str(gate), send) as fake:
        p = Probe(rt, "stop", 0.3, sock=fake.path, at_stop_expiry=gate)
        try:
            k3.wait_for((gate / "expired").exists, "the stop's budget to run out")
            (gate / "send").touch()
            k3.wait_for((gate / "sent").exists, "the fake to write")
            sent = int((gate / "sent").read_text())
            assert sent > 64 << 10 if send == "more" else sent == 5, f"the fake could write only {sent} bytes"
        except BaseException:
            p.proc.kill()  # held at the barrier, it would wait for `drain` for ever
            p.proc.wait()
            raise
        (gate / "drain").touch()
        r = p.result(timeout=30)
        assert r["kind"] == "DaemonError" and text in r["error"] and "nothing was killed" in r["error"], r
        assert fake.proc.poll() is None and not k3.kills(r["events"]), r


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


def test_the_native_client_starts_the_daemon_with_the_machines_idle_limit(rt, monkeypatch):
    """`palladion`'s client passes no --idle-exit; the daemon it starts takes the variable it
    inherits, and the start line says so."""
    monkeypatch.setenv("PALLADION_DAEMON_IDLE_EXIT", "300")
    a = argv(rt, "connect")
    for i in range(len(a) - 1, 0, -1):  # the harness's --idle-exit 900, which would win
        if a[i - 1:i + 1] == ["--daemon-arg", "--idle-exit"]:
            del a[i - 1:i + 3]
    p = subprocess.run(a, capture_output=True, text=True, timeout=WAIT)
    assert p.returncode == 0, p.stderr
    [line] = started(json.loads(p.stdout))
    assert line.endswith(", idle exit 300 s (PALLADION_DAEMON_IDLE_EXIT)"), line


# ------------------------------------------------------- the remembered build id (Y8)


def test_the_two_clients_remember_build_ids_by_one_rule_in_one_format(rt, monkeypatch):
    """Each client accepts the entry the other wrote, writes the very bytes the other writes,
    rewrites on a miss an entry the other then accepts, and remembers nothing of a binary changed
    within the margin (client.py, after build_id_of, states the rule). The margin is the real one:
    the test waits it out once."""
    from palladion.client import client as py

    runtime = rt.dir / "bid"
    runtime.mkdir(mode=0o700)
    monkeypatch.setenv("PALLADION_RUNTIME_DIR", str(runtime))
    the_id = "c" * 64
    exe, calls = rt.dir / "fake palladiond", rt.dir / "calls"  # a space: the path ends the entry's line

    def install() -> None:
        exe.write_text(f'#!/bin/sh\necho run >> "{calls}"\nprintf "%s\\n" {the_id}\n')
        exe.chmod(0o755)

    def rebuild() -> None:
        with open(exe, "ab") as f:
            f.write(b"# rebuilt\n")

    install()
    entry = py._entry_path(exe.resolve(), runtime)

    def runs() -> int:
        return len(calls.read_text().splitlines()) if calls.exists() else 0

    def native() -> str:
        out = subprocess.run([PROBE, "--build-id-of", str(exe)], capture_output=True, text=True, check=True,
                             env={**os.environ, "PALLADION_RUNTIME_DIR": str(runtime)}, timeout=WAIT)
        return out.stdout.strip()

    def settled() -> bool:
        probe = rt.dir / "now"
        probe.write_bytes(b"")
        st = exe.stat()
        return probe.stat().st_ctime_ns > max(st.st_mtime_ns, st.st_ctime_ns) + py.RACY_MARGIN_NS

    def kept() -> bytes | None:
        return entry.read_bytes() if entry.exists() else None

    def changed(write) -> None:
        """Neither client remembers a binary that `write` has just changed. Only a try that ended within the margin says so:
        a full machine can take longer over the two, and then remembering it is right."""
        before = kept()
        for _ in range(10):
            write()
            calls.unlink(missing_ok=True)
            assert native() == the_id and build_id_of(exe) == the_id
            if not settled():
                assert runs() == 2 and kept() == before
                calls.unlink()
                return
            entry.unlink(missing_ok=True) if before is None else entry.write_bytes(before)
        pytest.fail("ten times the two clients took longer than the margin")

    def corrupt() -> None:
        entry.write_text(entry.read_text().replace(the_id, the_id.upper()))

    # just written: neither remembers it
    changed(install)
    assert not entry.exists()
    while not settled():
        time.sleep(0.05)
    # Python writes, C++ reads
    assert build_id_of(exe) == the_id and runs() == 1
    written_by_python = entry.read_bytes()
    assert native() == the_id and runs() == 1
    # C++ writes the same bytes, Python reads
    entry.unlink()
    assert native() == the_id and runs() == 2
    assert entry.read_bytes() == written_by_python
    assert build_id_of(exe) == the_id and runs() == 2
    # a miss in either rewrites an entry the other accepts
    corrupt()
    assert native() == the_id and runs() == 3
    assert build_id_of(exe) == the_id and runs() == 3
    corrupt()
    assert build_id_of(exe) == the_id and runs() == 4
    assert native() == the_id and runs() == 4
    # a rebuild in place: each hashes again, and neither remembers the fresh binary; the stale entry stays, refused by its key
    changed(rebuild)


# ------------------------------------------------------------- palladion storyboard


def test_the_storyboard_is_of_one_package_and_clears_only_its_own_pages(rt):
    """`palladion storyboard` against a daemon played here: the text and every page name the
    package read first, though the file is rebuilt in between, and of an earlier run's files only
    the pages of this stem go."""
    from palladion.runner import jobs_fb as J

    def reply(kind: str, frames) -> bytes:
        b = flatbuffers.Builder(64)
        J.OutcomeStart(b)
        J.OutcomeAddOk(b, True)
        ok = J.OutcomeEnd(b)
        getattr(J, f"{kind}StartFramesVector")(b, len(frames))
        for f in reversed(frames):
            b.PrependInt64(f)
        fv = b.EndVector()
        getattr(J, f"{kind}Start")(b)
        getattr(J, f"{kind}AddOutcome")(b, ok)
        getattr(J, f"{kind}AddFrames")(b, fv)
        if kind == "StoryboardReply":
            J.StoryboardReplyAddPage(b, 12)
        b.Finish(getattr(J, f"{kind}End")(b))
        return bytes(b.Output())

    package = rt.dir / "a[b].pldn"

    def build(digit: int) -> None:  # a built package's header: its hash is all the client reads
        package.write_bytes(b"PLDN" + bytes(4) + b"\x01" + bytes(39) + bytes([digit]) * 32)

    named = []

    def script(conn):
        greet(conn)
        for request, kind in enumerate(("Storyboard", "Sheet", "Sheet"), start=1):
            body = w.Message.GetRootAs(k3.read_frame(conn), 0).Body()
            submit = w.Submit()
            submit.Init(body.Bytes, body.Pos)
            q = getattr(J, f"{kind}Request").GetRootAs(submit.PayloadAsNumpy().tobytes(), 0)
            named.append(q.PackageHash().decode())
            build(request + 1)
            conn.sendall(started_frame(submit.Request()) +
                         result_frame(reply(f"{kind}Reply", list(range(20))), request=submit.Request()))

    build(1)
    out = rt.dir / "out"
    out.mkdir()
    gone = ["a[b].storyboard.3.png", "a[b].storyboard.3.png.json", "a[b].storyboard.12.png"]
    kept = ["a[b].storyboard.png", "a[b].storyboard.x.png", "a[b].storyboard.3.png.bak", "a[b].storyboard.3x.png",
            "a[b].storyboard.notes.png.txt", "ab.storyboard.3.png"]
    for name in gone + kept:
        (out / name).write_bytes(b"an earlier file")
    (out / "a[b].storyboard.4.png").mkdir()
    done = k3.fake_daemon(rt.socket, script)
    ran = subprocess.run([DAEMON.with_name("palladion"), "storyboard", package, "--out", out], capture_output=True,
                         text=True, env={**os.environ, "PALLADION_RUNTIME_DIR": str(rt.dir)}, timeout=WAIT)
    done()
    assert ran.returncode == 0, ran.stderr
    assert named == ["01" * 32] * 3
    assert sorted(p.name for p in out.iterdir()) == sorted([*kept, "a[b].storyboard.4.png"])


@pytest.mark.parametrize("given, asked", [
    ([], ([], 0, -1, 12, False)),
    (["--frames", "30-90"], ([], 30, 90, 12, True)),
    (["--frames", "30-90", "--cells", "6"], ([], 30, 90, 6, True)),
    (["--frames", "5,9,30"], ([5, 9, 30], 0, -1, 12, True)),
    (["--frames", "5,6,7", "--cells", "2"], ([5, 6, 7], 0, -1, 2, True)),
])
def test_a_sheet_of_a_run_of_frames_or_of_a_list(rt, given, asked):
    from palladion.runner import jobs_fb as J

    package = rt.dir / "scene.pldn"
    package.write_bytes(b"PLDN" + bytes(4) + b"\x01" + bytes(39) + bytes([1]) * 32)
    got = []

    def script(conn):
        greet(conn)
        body = w.Message.GetRootAs(k3.read_frame(conn), 0).Body()
        submit = w.Submit()
        submit.Init(body.Bytes, body.Pos)
        q = J.SheetRequest.GetRootAs(submit.PayloadAsNumpy().tobytes(), 0)
        got.append(([q.Frames(i) for i in range(q.FramesLength())], q.FirstFrame(), q.LastFrame(), q.Cells(), q.Captions()))
        assert q.Renderer() == b"present"
        b = flatbuffers.Builder(64)
        J.OutcomeStart(b)
        J.OutcomeAddOk(b, True)
        ok = J.OutcomeEnd(b)
        J.SheetReplyStart(b)
        J.SheetReplyAddOutcome(b, ok)
        b.Finish(J.SheetReplyEnd(b))
        conn.sendall(started_frame(submit.Request()) + result_frame(bytes(b.Output()), request=submit.Request()))

    done = k3.fake_daemon(rt.socket, script)
    ran = subprocess.run([DAEMON.with_name("palladion"), "sheet", package, *given], capture_output=True, text=True,
                         env={**os.environ, "PALLADION_RUNTIME_DIR": str(rt.dir), "PALLADION_FRAME_PATH": "present"},
                         timeout=WAIT)
    done()
    assert ran.returncode == 0, ran.stderr
    assert got == [asked]


# --------------------------------------------------------------------------- the command line


@pytest.mark.parametrize("command", ["frame", "chunks"])
@pytest.mark.parametrize("said, name, grain, samples", [
    ([], "", 0, 0),
    (["--light", "quick"], "quick", 0, 0),
    (["--light", "near"], "near", 0, 0),
    (["--light", "all"], "", 2, 0),
    (["--light", "all", "--light-grain", "3", "--light-samples", "64"], "", 3, 64),
])
def test_a_picture_and_a_video_are_asked_for_with_the_light_that_was_said(rt, command, said, name, grain, samples):
    """A video's request is written elsewhere than a picture's, and a light that is left out there makes an ordinary video without a word."""
    package = rt.dir / "scene.pldn"
    package.write_bytes(b"PLDN" + bytes(4) + b"\1" + bytes(119))  # the header of a built one, which the hash is read from
    asked = []

    def script(conn):
        greet(conn)
        submit = w.Message.GetRootAs(k3.read_frame(conn), 0)
        of = w.Submit()
        of.Init(submit.Body().Bytes, submit.Body().Pos)
        asked.append((of.Job().decode(), of.PayloadAsNumpy().tobytes()))

    done = k3.fake_daemon(rt.socket, script)
    out = ["--frame", '{"v": 1, "frame": 0}', "--png", rt.dir / "a.png"] if command == "frame" else ["--out", rt.dir / "chunks"]
    subprocess.run([Path(DAEMON).with_name("palladion"), command, package, "--preset", "preview", *out, *said],
                   env={**os.environ, "PALLADION_RUNTIME_DIR": str(rt.dir), "PALLADION_DAEMON": str(DAEMON)}, capture_output=True, timeout=WAIT)
    done()
    job, payload = asked[0]
    kinds = {"frame": J.FrameRequest, "chunk_plan": J.ChunkPlanRequest}
    settings = kinds[job].GetRootAs(payload, 0).Settings()
    assert ((settings.Light() or b"").decode(), settings.LightGrain(), settings.LightSamples()) == (name, grain, samples)
