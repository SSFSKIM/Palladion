"""K3.c: palladiond as a process, through the Python client (C1 FD14, contract Y8).

ctest runs this with PALLADION_DAEMON naming the build's palladiond, so the sanitize
build runs every daemon here under its sanitizers. Each test starts its own daemons on
private sockets in a fresh directory, and waits on events (files a job creates, the
client's progress callbacks, a process's exit) rather than on guessed durations; where a
test must let time pass (a deadline that queue time must not consume), it waits a
margin past the deadline it tests.
"""

from __future__ import annotations

import json
import os
import random
import re
import shutil
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

import flatbuffers
import pytest

from palladion.client import (BuildMismatch, Client, DaemonDied, DaemonError, DeadlineExceeded, JobFailed, Math,
                              QueueTimeout, Roots, Text, build_id_of, protocol, socket_path)
from palladion.client import wire_fb as w
from palladion.client.client import encode_measure

DAEMON = Path(os.environ["PALLADION_DAEMON"]).resolve()
# Generous: the shared Mac runs at high load, and the sanitize build is several times slower.
WAIT = 120.0


def wait_for(predicate, what: str, timeout: float = WAIT, step: float = 0.005):
    end = time.monotonic() + timeout
    while not predicate():
        if time.monotonic() > end:
            raise AssertionError(f"timed out after {timeout} s waiting for {what}")
        time.sleep(step)


def alive(pid: int) -> bool:
    try:
        os.kill(pid, 0)
        return True
    except ProcessLookupError:
        return False


def wait_dead(pid: int) -> None:
    wait_for(lambda: not alive(pid), f"pid {pid} to exit")


class Runtime:
    """A private directory for sockets, logs and roots, and the clients a test makes."""

    def __init__(self, directory: Path):
        self.dir = directory
        self.socket = socket_path(build_id_of(DAEMON), directory)
        self.log = self.socket.with_name(self.socket.name + ".log")

    def roots(self, name: str) -> Roots:
        (self.dir / name).mkdir(exist_ok=True)
        return Roots(project=self.dir / name, cache=self.dir / name / "cache")

    def client(self, roots: Roots | None = None, *, daemon: Path = DAEMON, sock: Path | None = None,
               **kwargs) -> Client:
        events: list[str] = []
        c = Client(roots=roots or self.roots("default"), daemon=daemon, socket=sock or self.socket,
                   daemon_args=("--test-jobs", "--idle-exit", "900"), report=events.append, **kwargs)
        c.events = events
        return c

    def daemon_pids(self) -> set[int]:
        pids = set()
        for log in self.dir.glob("*.log"):
            pids |= {int(p) for p in re.findall(r"palladiond\[(\d+)\]: serving", log.read_text(errors="replace"))}
        return pids


@pytest.fixture
def rt():
    # A short path: a socket's path is limited to 103 bytes.
    directory = Path(tempfile.mkdtemp(prefix="pld-", dir="/tmp"))
    runtime = Runtime(directory)
    try:
        yield runtime
    finally:
        for pid in runtime.daemon_pids():
            if alive(pid):
                os.kill(pid, signal.SIGKILL)
        reports = []
        for log in directory.glob("*.log"):
            text = log.read_text(errors="replace")
            if re.search(r"AddressSanitizer|LeakSanitizer|UndefinedBehaviorSanitizer|runtime error:", text):
                reports.append(text[-4000:])
        shutil.rmtree(directory, ignore_errors=True)
        assert not reports, "a daemon's log holds a sanitizer report:\n" + "\n".join(reports)


def typeset_entries(roots: Roots) -> dict[str, bytes]:
    """Every finished entry under the cache root's typeset/, by key; a torn or misnamed
    entry fails the test."""
    out = {}
    base = roots.cache / "typeset"
    if not base.exists():
        return out
    for path in base.rglob("*"):
        if not path.is_file() or path.name.endswith(".tmp"):
            continue
        data = path.read_bytes()
        entry = w.TypesetCacheEntry.GetRootAs(data, 0)
        key = bytes(entry.Key(i) for i in range(entry.KeyLength())).hex()
        assert key == path.name and path.parent.name == key[:2], f"entry {path} names key {key}"
        assert entry.Result() is not None, f"entry {path} has no result"
        out[key] = data
    return out


# ---------------------------------------------------------------------------- measure


def test_measure_answers_through_the_library_and_caches_by_content(rt):
    roots = rt.roots("a")
    c = rt.client(roots)
    items = [Math(r"\frac{a}{b} + x^2"), Text("Hello"), Text("bad", wrap_width=-1.0), Math(r"\notacommand{")]
    first = c.measure(items)
    assert first[0].ok and first[0].width > 1.0 and first[0].depth > 0.2
    assert first[1].ok and first[1].width > 1.0
    assert first[2].status == 1  # PLD_TS_ERR_INVALID
    assert not first[3].ok and first[3].message
    entries = typeset_entries(roots)
    assert len(entries) == 4
    assert c.measure(items) == first
    assert typeset_entries(roots) == entries
    assert c.started and {"measure", "shutdown", "test.echo", "test.hang", "test.hold"} <= set(c.jobs)


def test_requests_carry_resources_and_bad_requests_leave_the_connection_usable(rt):
    c = rt.client()
    blobs = [b"", bytes(range(256)) * 4096, b"x"]
    reply = c.call("test.echo", b"payload", blobs)
    assert reply.payload == b"payload" and reply.resources == tuple(blobs)
    with pytest.raises(JobFailed) as unknown:
        c.call("no.such.job")
    assert unknown.value.status == w.JobStatus.UnknownJob
    with pytest.raises(JobFailed) as bad:
        c.call("measure", b"not a flatbuffer")
    assert bad.value.status == w.JobStatus.BadPayload
    assert c.measure([Math("x")])[0].ok
    assert len(c.started) == 1


# --------------------------------------------------------------------------- identity


def other_build(rt) -> Path:
    other = rt.dir / "palladiond-other"
    shutil.copyfile(DAEMON, other)
    with open(other, "ab") as f:
        f.write(b"\0another build")
    other.chmod(0o755)
    assert build_id_of(other) != build_id_of(DAEMON)
    return other


def test_the_build_id_sidecar_is_used_only_while_it_matches_the_file(rt):
    sidecar = DAEMON.with_name(DAEMON.name + ".build-id")
    real_id, size, mtime_ns, inode = sidecar.read_text().split()
    st = DAEMON.stat()
    assert [int(size), int(mtime_ns), int(inode)] == [st.st_size, st.st_mtime_ns, st.st_ino]
    assert build_id_of(DAEMON) == real_id
    # A copy: same bytes, so the same id, computed by the binary since no sidecar matches it.
    copy = rt.dir / "palladiond-copy"
    shutil.copy2(DAEMON, copy)
    planted = copy.with_name(copy.name + ".build-id")
    planted.write_text(f"{real_id} {size} {mtime_ns} {inode}\n")  # the original's stat, not the copy's
    assert build_id_of(copy) == real_id
    # A sidecar that matches the copy's stat is believed (so the id is read, not hashed) ...
    cst = copy.stat()
    planted.write_text(f"{'e' * 64} {cst.st_size} {cst.st_mtime_ns} {cst.st_ino}\n")
    assert build_id_of(copy) == "e" * 64
    # ... until the file changes under it.
    os.utime(copy, ns=(cst.st_atime_ns, cst.st_mtime_ns + 1_000_000))
    assert build_id_of(copy) == real_id


def test_a_daemon_of_another_build_is_refused(rt):
    # A daemon of another build listening where this build's daemon belongs.
    stranger = rt.client(daemon=other_build(rt))
    stranger.connect()
    assert stranger.started
    mine = rt.client()
    with pytest.raises(BuildMismatch, match="expects build"):
        mine.connect()
    assert not mine.started and mine.pid is None
    assert alive(stranger.pid)  # refused, not killed
    assert stranger.measure([Math("x")])[0].ok


def read_frame(conn: socket.socket) -> bytes:
    head = b""
    while len(head) < 8:
        chunk = conn.recv(8 - len(head))
        assert chunk, "the peer closed the connection"
        head += chunk
    length, _kind = protocol.check_header(head)
    body = b""
    while len(body) < length:
        chunk = conn.recv(length - len(body))
        assert chunk, "the peer closed the connection mid-frame"
        body += chunk
    return body


def welcome_frame(build_id: str, pid: int) -> bytes:
    b = flatbuffers.Builder(128)
    build, proto = b.CreateString(build_id), b.CreateString(protocol.protocol_id())
    w.WelcomeStart(b)
    w.WelcomeAddBuildId(b, build)
    w.WelcomeAddProtocol(b, proto)
    w.WelcomeAddPid(b, pid)
    return protocol._message(b, w.Body.Welcome, w.WelcomeEnd(b))


def fake_daemon(path: Path, script):
    """A daemon played by this process: `script(conn)` speaks for it on one connection."""
    server = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    server.bind(str(path))
    server.listen(1)
    failures: list = []

    def serve():
        conn, _ = server.accept()
        with conn:
            conn.settimeout(WAIT)
            try:
                script(conn)
            except Exception as e:  # noqa: BLE001 - reported to the test
                failures.append(e)

    t = threading.Thread(target=serve)
    t.start()

    def done():
        t.join(WAIT)
        server.close()
        assert not failures, failures

    return done


def test_the_client_checks_the_build_the_daemon_announces(rt):
    # A daemon that accepts any Hello but announces another build: the client's own check.
    path = rt.dir / "liar.sock"
    done = fake_daemon(path, lambda conn: (read_frame(conn), conn.sendall(welcome_frame("0" * 64, os.getpid()))))
    c = rt.client(sock=path)
    with pytest.raises(BuildMismatch, match="is build 0000"):
        c.connect()
    done()
    assert not c.started


def test_the_client_checks_that_the_welcome_comes_from_the_socket_peer(rt):
    # The pid a client may kill is the Welcome's only when it is the socket's peer.
    path = rt.dir / "liar.sock"
    done = fake_daemon(path, lambda conn: (read_frame(conn), conn.sendall(welcome_frame(build_id_of(DAEMON), 1))))
    c = rt.client(sock=path)
    with pytest.raises(DaemonError, match="says it is pid 1, but the socket's peer is pid"):
        c.connect()
    done()
    assert c.pid is None


def test_the_runtime_directory_must_be_private_and_the_path_short(rt):
    wide = rt.dir / "wide"
    wide.mkdir()
    wide.chmod(0o755)
    with pytest.raises(DaemonError, match="has mode 755; it must be 700"):
        rt.client(sock=wide / "palladiond.sock").connect()
    # /tmp belongs to root (and is world-writable): never a runtime directory.
    with pytest.raises(DaemonError, match="belongs to uid 0|has mode 1777"):
        rt.client(sock=Path("/tmp/palladiond-k3-test.sock")).connect()
    deep = rt.dir / ("d" * 120)
    with pytest.raises(DaemonError, match="over this platform's limit .*PALLADION_RUNTIME_DIR"):
        rt.client(sock=deep / "palladiond.sock")
    assert not list(rt.dir.glob("*.log"))  # nothing was started


# ----------------------------------------------------------------- queue and deadlines


def test_two_clients_with_different_roots_share_one_daemon_and_neither_kills_the_other(rt):
    a_roots, b_roots = rt.roots("a"), rt.roots("b")
    a, b = rt.client(a_roots), rt.client(b_roots)
    a.measure([Math("a")])
    daemon = a.pid
    rt.client(b_roots).measure([Math("b_1"), Math("b_2"), Text("b")])
    release = rt.dir / "release"

    a_result: list = []
    ta = threading.Thread(target=lambda: a_result.append(a.call("test.hold", str(release).encode(), deadline=WAIT)))
    ta.start()
    wait_for(lambda: (rt.dir / "release.started").exists(), "A's long job to start")

    # B's job is answered from B's cache (warmed here), so it executes in milliseconds
    # and its deadline can be generous; what the test needs is a queue wait longer than
    # that deadline.
    b_deadline = 3.0
    b_items = [Math("b_1"), Math("b_2"), Text("b")]
    queued_at: list[float] = []
    started_at: list[float] = []

    def b_progress(what, ahead):
        (queued_at if what == "queued" else started_at).append(time.monotonic())

    b.progress = b_progress
    b_result: list = []
    tb = threading.Thread(target=lambda: b_result.append(b.measure(b_items, deadline=b_deadline)))
    tb.start()
    wait_for(lambda: queued_at, "B's job to be queued behind A's")
    # B's deadline passes while it waits in the queue: it must neither give up nor kill.
    wait_for(lambda: time.monotonic() - queued_at[0] > b_deadline + 1.0, "B to wait out its deadline", step=0.1)
    assert tb.is_alive() and not b_result and not started_at
    assert alive(daemon)

    release.touch()
    ta.join(WAIT)
    tb.join(WAIT)
    assert a_result and a_result[0].payload == b""
    assert b_result and all(m.ok for m in b_result[0])
    assert started_at[0] - queued_at[0] > b_deadline  # queue time beyond the deadline did not count
    assert a.pid == b.pid == daemon and alive(daemon)
    assert len(a.started) == 1 and not b.started
    assert not [e for e in a.events + b.events if "kill" in e]
    # Each client's jobs wrote under its own roots.
    assert len(typeset_entries(a_roots)) == 1
    assert len(typeset_entries(b_roots)) == 3


def test_a_hanging_job_ends_with_the_daemon_restarted_and_the_next_job_served(rt):
    holder, a, b = rt.client(rt.roots("h")), rt.client(rt.roots("a")), rt.client(rt.roots("b"))
    b_roots = b.roots
    release = rt.dir / "release"
    # The holder's job keeps the queue busy until A's hang and B's measure are both queued
    # behind it, so B is queued behind the hang when A's deadline kills the daemon.
    th = threading.Thread(target=lambda: holder.call("test.hold", str(release).encode(), deadline=WAIT))
    th.start()
    wait_for(lambda: (rt.dir / "release.started").exists(), "the holder's job to start")
    hung = holder.pid

    a_queued, b_queued = threading.Event(), threading.Event()
    a.progress = lambda what, ahead: a_queued.set() if what == "queued" else None
    b.progress = lambda what, ahead: b_queued.set() if what == "queued" and ahead >= 2 else None
    a_error: list = []
    b_result: list = []

    def run_a():
        try:
            a.call("test.hang", deadline=1.0)
        except DeadlineExceeded as e:
            a_error.append(e)

    ta = threading.Thread(target=run_a)
    ta.start()
    assert a_queued.wait(WAIT)
    tb = threading.Thread(target=lambda: b_result.append(b.measure([Math("y")], deadline=WAIT)))
    tb.start()
    assert b_queued.wait(WAIT), "B was not queued behind the hang"
    release.touch()
    th.join(WAIT)
    ta.join(WAIT)
    tb.join(WAIT)

    assert a_error, "the hanging job did not end in DeadlineExceeded"
    wait_dead(hung)
    assert any(f"killing palladiond pid {hung}" in e for e in a.events)
    assert a.pid != hung and alive(a.pid)
    # B killed nothing; its queued request went to the daemon that replaced the hung one.
    assert not [e for e in b.events if "kill" in e]
    assert any("was queued; sending it again" in e for e in b.events)
    assert b_result and b_result[0][0].ok and b.pid == a.pid
    assert len(typeset_entries(b_roots)) == 1
    assert a.measure([Math("z")])[0].ok
    assert rt.daemon_pids() == {hung, a.pid}


def test_a_client_that_gives_up_while_queued_withdraws_and_kills_nothing(rt):
    a, b = rt.client(rt.roots("a")), rt.client(rt.roots("b"))
    release = rt.dir / "release"
    ta = threading.Thread(target=lambda: a.call("test.hold", str(release).encode(), deadline=WAIT))
    ta.start()
    wait_for(lambda: (rt.dir / "release.started").exists(), "A's long job to start")
    daemon = a.pid
    # QueueTimeout is raised only on the daemon's word that the request was withdrawn
    # under its admission lock, so A's job is released only after that.
    with pytest.raises(QueueTimeout, match="withdrawn before it started"):
        b.call("measure", encode_measure([Math("never measured")]), queue_timeout=1.0)
    release.touch()
    ta.join(WAIT)
    assert a.measure([Math("a")])[0].ok  # the queue is empty again: this runs at once
    assert typeset_entries(b.roots) == {}  # B's request never ran
    assert b.measure([Math("b")])[0].ok and b.pid == daemon  # on the same connection
    assert len(typeset_entries(b.roots)) == 1
    assert a.pid == daemon and alive(daemon)
    assert not [e for e in a.events + b.events if "kill" in e]


def test_a_withdraw_that_meets_a_started_job_does_not_withdraw_it(rt):
    c = rt.client()
    c.connect()
    release = rt.dir / "release"
    s = raw_connect(rt)
    s.sendall(hello_frame())
    assert isinstance(read_message(s), protocol.Welcome)
    s.sendall(protocol.submit(7, "test.hold", {}, str(release).encode(), []))
    assert isinstance(read_message(s), protocol.Queued)
    assert read_message(s) == protocol.Started(7)
    s.sendall(protocol.withdraw(7))
    release.touch()
    result = read_message(s)
    assert isinstance(result, protocol.Result) and result.status == w.JobStatus.Ok, result


def test_a_client_whose_withdrawal_loses_to_admission_runs_the_job(rt):
    # The daemon admitted the job as the client withdrew it: the client must take the
    # Started that follows and wait for the answer, not report a withdrawal.
    path = rt.dir / "racing.sock"

    def script(conn):
        read_frame(conn)  # Hello
        conn.sendall(welcome_frame(build_id_of(DAEMON), os.getpid()))
        read_frame(conn)  # Submit
        b = flatbuffers.Builder(64)
        w.QueuedStart(b)
        w.QueuedAddRequest(b, 1)
        conn.sendall(protocol._message(b, w.Body.Queued, w.QueuedEnd(b)))
        m = w.Message.GetRootAs(read_frame(conn), 0)
        assert m.BodyType() == w.Body.Withdraw, m.BodyType()
        b = flatbuffers.Builder(64)
        w.StartedStart(b)
        w.StartedAddRequest(b, 1)
        conn.sendall(protocol._message(b, w.Body.Started, w.StartedEnd(b)))
        b = flatbuffers.Builder(64)
        payload = b.CreateByteVector(b"ran")
        w.ResultStart(b)
        w.ResultAddRequest(b, 1)
        w.ResultAddPayload(b, payload)
        conn.sendall(protocol._message(b, w.Body.Result, w.ResultEnd(b)))

    done = fake_daemon(path, script)
    c = rt.client(sock=path)
    assert c.call("test.echo", queue_timeout=0.2, deadline=WAIT).payload == b"ran"
    done()


def test_a_former_owner_paused_past_its_deadline_does_not_kill_the_next_job(rt):
    # A is descheduled right after its job's Started (its progress callback blocks), with
    # its deadline running. Its job finishes; the next job, B's, starts. When A wakes
    # past its deadline it must find its answer on its socket and kill nothing.
    a, b = rt.client(rt.roots("a")), rt.client(rt.roots("b"))
    a.connect()
    daemon = a.pid
    wake_a = threading.Event()
    a.progress = lambda what, ahead: wake_a.wait(WAIT) if what == "started" else None
    a_out: list = []
    ta = threading.Thread(target=lambda: a_out.append(a.call("test.echo", b"a", deadline=0.5)))
    ta.start()
    release = rt.dir / "release"
    b_out: list = []
    tb = threading.Thread(target=lambda: b_out.append(b.call("test.hold", str(release).encode(), deadline=WAIT)))
    tb.start()
    wait_for(lambda: (rt.dir / "release.started").exists(), "B's job to start after A's")
    time.sleep(1.0)  # A's deadline, 0.5 s from its Started, is over
    wake_a.set()
    ta.join(WAIT)
    assert a_out and a_out[0].payload == b"a"
    assert alive(daemon) and not [e for e in a.events if "kill" in e]
    release.touch()
    tb.join(WAIT)
    assert b_out and b.pid == daemon


# ------------------------------------------------------------------ dead daemon, races

RACER = r"""
import json, os, sys, time
from pathlib import Path
from palladion.client import Client
d = Path(sys.argv[1])
events = []
c = Client(daemon=Path(os.environ["PALLADION_DAEMON"]), socket=Path(sys.argv[2]),
           daemon_args=("--test-jobs", "--idle-exit", "900"), report=events.append)
assert c._try_connect() is None, "the daemon was not dead when this client looked"
(d / ("ready-" + sys.argv[3])).touch()  # it has seen the daemon dead; now both race to start one
while not (d / "go").exists():
    time.sleep(0.001)
c.connect()
print(json.dumps({"pid": c.pid, "started": c.started, "events": events}))
"""


def race(rt) -> list[dict]:
    """Two client processes that connect at the same instant."""
    for f in rt.dir.glob("ready-*"):
        f.unlink()
    (rt.dir / "go").unlink(missing_ok=True)
    procs = [subprocess.Popen([sys.executable, "-c", RACER, str(rt.dir), str(rt.socket), str(i)],
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True) for i in range(2)]
    wait_for(lambda: all((rt.dir / f"ready-{i}").exists() for i in range(2)), "both clients to be ready")
    (rt.dir / "go").touch()
    out = []
    for p in procs:
        stdout, stderr = p.communicate(timeout=WAIT)
        assert p.returncode == 0, stderr
        out.append(json.loads(stdout))
    return out


def test_two_clients_that_find_no_daemon_start_exactly_one(rt):
    first, second = race(rt)
    assert first["pid"] == second["pid"] and alive(first["pid"])
    assert sorted([len(first["started"]), len(second["started"])]) == [0, 1]
    assert rt.daemon_pids() == {first["pid"]}


def test_two_clients_that_find_the_daemon_dead_start_exactly_one(rt):
    c = rt.client()
    c.connect()
    current = c.pid
    seen = {current}
    for _ in range(3):
        os.kill(current, signal.SIGKILL)
        wait_dead(current)
        assert rt.socket.exists()  # the stale socket a killed daemon leaves
        first, second = race(rt)
        current = first["pid"]
        assert second["pid"] == current and alive(current) and current not in seen
        starters = [r for r in (first, second) if r["started"]]
        assert len(starters) == 1
        assert any("found no daemon listening" in e for e in starters[0]["events"])
        seen.add(current)
        assert rt.daemon_pids() == seen


def test_a_starter_that_gives_up_does_not_let_a_second_daemon_start(rt):
    # The first starter's daemon takes 3 s to listen; the starter gives up after 0.5 s.
    # Its daemon holds the start lock until it listens, so the next client waits for it
    # and connects to it instead of starting another.
    slow = rt.client(start_timeout=0.5)
    slow.daemon_args = (*slow.daemon_args, "--test-delay-listen", "3")
    with pytest.raises(DaemonError, match="did not listen"):
        slow.connect()
    b = rt.client()
    b.connect()
    assert not b.started, b.events
    assert rt.daemon_pids() == {b.pid}


# --------------------------------------------------------------- kill at a random instant


def test_a_kill_at_a_random_instant_loses_no_cache_entry(rt):
    seed = int(os.environ.get("PLD_KILL_SEED", time.time_ns() % 1_000_000))
    rng = random.Random(seed)
    roots = rt.roots("k")
    c = rt.client(roots)
    base = [Math(rf"x_{{{i}}}^2 + \frac{{{i}}}{{y}}") for i in range(32)]
    base_values = c.measure(base, deadline=WAIT)
    kept = typeset_entries(roots)
    assert len(kept) == len(base)

    # Size the long job to about half a second in this build.
    t0 = time.monotonic()
    c.measure([Math(rf"\sqrt{{{i}}} + q_{{{i}}}") for i in range(128)], deadline=WAIT)
    per_item = (time.monotonic() - t0) / 128
    n = max(256, min(6000, int(0.6 / per_item)))

    killed = 0
    for round_ in range(40):
        if killed == 2:
            break
        kept = typeset_entries(roots)
        items = [Math(rf"\sum_{{k={round_}}}^{{{i}}} k^{{{i % 7}}} \cdot z_{{{i}}}") for i in range(n)]
        started = threading.Event()
        c.progress = lambda what, ahead: started.set() if what == "started" else None
        outcome: list = []

        def run():
            try:
                outcome.append(c.measure(items, deadline=WAIT))
            except DaemonDied as e:
                outcome.append(e)

        t = threading.Thread(target=run)
        t.start()
        assert started.wait(WAIT)
        victim = c.pid
        time.sleep(rng.uniform(0.0, n * per_item * 0.9))
        os.kill(victim, signal.SIGKILL)
        t.join(WAIT)
        c.progress = None
        if not isinstance(outcome[0], DaemonDied):
            continue  # the job finished before the kill landed; draw again
        killed += 1
        wait_dead(victim)
        # Every entry left is whole and names its own key, and every earlier entry survives.
        entries = typeset_entries(roots)
        assert all(entries.get(k) == v for k, v in kept.items()), f"seed {seed}: an earlier entry changed or vanished"
        assert len(entries) <= len(kept) + n
        # The next job is served, from what survived and what it computes, with the
        # values a daemon with an empty cache computes.
        assert c.measure(base, deadline=WAIT) == base_values
        fresh = rt.client(Roots(cache=rt.dir / f"fresh-{killed}"))
        sample = rng.sample(items, 64)
        assert c.measure(sample, deadline=WAIT) == fresh.measure(sample, deadline=WAIT), f"seed {seed}"
    assert killed == 2, f"seed {seed}: the job finished before every kill in 40 rounds"


@pytest.mark.parametrize("stage", [0, 1, 2], ids=["before-write", "written", "renamed"])
def test_a_kill_at_each_point_of_cache_publication_loses_no_entry(rt, stage):
    roots = rt.roots("k")
    c = rt.client(roots)
    base = [Math(rf"x_{{{i}}} + w") for i in range(10)]
    base_values = c.measure(base, deadline=WAIT)
    for skip in (0, 70):  # the first store, and one in the second library chunk of 64
        kept = typeset_entries(roots)
        items = [Math(rf"\sum_{{k={skip}}}^{{{i}}} z_{{{i}}}") for i in range(100)]
        marker = rt.dir / f"paused-{skip}"
        c.call("test.pause_store", f"{stage} {skip} {marker}".encode())
        out: list = []

        def run():
            try:
                out.append(c.measure(items, deadline=WAIT))
            except DaemonDied as e:
                out.append(e)

        t = threading.Thread(target=run)
        t.start()
        wait_for(marker.exists, "the store to stop at its stage")
        entry = Path(marker.read_text().strip())
        victim = c.pid
        os.kill(victim, signal.SIGKILL)
        t.join(WAIT)
        assert isinstance(out[0], DaemonDied)
        wait_dead(victim)

        entries = typeset_entries(roots)  # every one whole, under its own key
        assert all(entries.get(k) == v for k, v in kept.items()), "an earlier entry changed or vanished"
        new = set(entries) - set(kept)
        assert len(new) == skip + (stage == 2), (len(new), skip, stage)
        assert (entry.name in entries) == (stage == 2)
        temporaries = [p for p in entry.parent.iterdir() if p.name.startswith(f".{entry.name}.")]
        assert len(temporaries) == (stage == 1)
        # The next jobs are served, and every value the cache kept is the one a daemon with
        # an empty cache computes.
        fresh = rt.client(Roots(cache=rt.dir / f"fresh-{stage}-{skip}"))
        assert c.measure(items, deadline=WAIT) == fresh.measure(items, deadline=WAIT)
        assert c.measure(base, deadline=WAIT) == base_values


# --------------------------------------------------------------------- malformed frames


def raw_connect(rt) -> socket.socket:
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.connect(str(rt.socket))
    s.settimeout(WAIT)
    return s


def read_message(s: socket.socket):
    """The next message, or None when the daemon closed the connection."""
    head = b""
    while len(head) < 8:
        chunk = s.recv(8 - len(head))
        if not chunk:
            return None
        head += chunk
    length, kind = protocol.check_header(head)
    body = b""
    while len(body) < length:
        chunk = s.recv(length - len(body))
        assert chunk, "the daemon closed the connection mid-frame"
        body += chunk
    assert kind == protocol.MESSAGE
    return protocol.parse(body)


def hello_frame(build_id: str | None = None) -> bytes:
    return protocol.hello(build_id or build_id_of(DAEMON), "raw test")


def submit_frame(job="test.echo", payload=b"", sizes=()) -> bytes:
    return protocol.submit(1, job, {}, payload, list(sizes))


def message_frame(body: bytes) -> bytes:
    return struct.pack("<IB3x", len(body), protocol.MESSAGE) + body


def unknown_body_message() -> bytes:
    b = flatbuffers.Builder(64)
    w.StartedStart(b)
    w.StartedAddRequest(b, 1)
    body = w.StartedEnd(b)
    w.MessageStart(b)
    w.MessageAddBodyType(b, 200)
    w.MessageAddBody(b, body)
    b.Finish(w.MessageEnd(b), file_identifier=protocol.IDENTIFIER)
    return protocol.frame(protocol.MESSAGE, bytes(b.Output()))


def queued_frame() -> bytes:
    b = flatbuffers.Builder(64)
    w.QueuedStart(b)
    w.QueuedAddRequest(b, 1)
    return protocol._message(b, w.Body.Queued, w.QueuedEnd(b))


MALFORMED = {
    "frame type 0": (False, struct.pack("<IB3x", 4, 0) + b"abcd"),
    "frame type 9": (False, struct.pack("<IB3x", 4, 9) + b"abcd"),
    "reserved bytes": (False, struct.pack("<IBBBB", 4, 1, 0, 7, 0) + b"abcd"),
    "oversized message": (False, struct.pack("<IB3x", protocol.MAX_MESSAGE + 1, 1)),
    "garbage body": (False, message_frame(os.urandom(64))),
    "empty body": (False, message_frame(b"")),
    "foreign identifier": (False, message_frame(b"\x10\x00\x00\x00XXXX" + bytes(24))),
    "unknown body type": (False, unknown_body_message()),
    "submit before hello": (False, submit_frame()),
    "resource before hello": (False, protocol.frame(protocol.RESOURCE, b"x")),
    "unannounced resource": (True, protocol.frame(protocol.RESOURCE, b"x")),
    # Headers only: the daemon must refuse these before any body arrives.
    "resource of the wrong size": (True, submit_frame(sizes=[10]) + struct.pack("<IB3x", 5, 2)),
    "message where a resource is due": (True, submit_frame(sizes=[3]) + struct.pack("<IB3x", 40, 1)),
    "unannounced resource header": (True, struct.pack("<IB3x", 1 << 20, 2)),
    "a second hello": (True, hello_frame()),
    "a daemon's message from a client": (True, queued_frame()),
}


@pytest.mark.parametrize("case", sorted(MALFORMED))
def test_malformed_frames_are_rejected_without_a_crash(rt, case):
    c = rt.client()
    c.connect()
    daemon = c.pid
    greet, data = MALFORMED[case]
    s = raw_connect(rt)
    if greet:
        s.sendall(hello_frame())
        assert isinstance(read_message(s), protocol.Welcome)
    s.sendall(data)
    answer = read_message(s)
    assert isinstance(answer, protocol.ErrorMessage), answer
    assert read_message(s) is None  # and the daemon closed the connection
    s.close()
    assert alive(daemon)
    assert c.measure([Math("x")])[0].ok and c.pid == daemon and len(c.started) == 1


def test_truncated_frames_and_abrupt_closes_leave_the_daemon_serving(rt):
    c = rt.client()
    c.connect()
    daemon = c.pid
    for data in (struct.pack("<IB3x", 100, 1) + b"short", b"\x01\x02\x03", hello_frame()[:20],
                 hello_frame() + submit_frame(sizes=[1 << 20]) + struct.pack("<IB3x", 1 << 20, 2) + bytes(1000)):
        s = raw_connect(rt)
        s.sendall(data)
        s.close()
    # A connection whose client never reads: the daemon still serves everyone else.
    silent = raw_connect(rt)
    silent.sendall(hello_frame() + submit_frame(payload=bytes(4 << 20)))
    assert c.measure([Math("x")])[0].ok and c.pid == daemon
    silent.close()
    s = raw_connect(rt)
    s.sendall(hello_frame("f" * 64))
    refused = read_message(s)
    assert isinstance(refused, protocol.Refused) and "expects build ffff" in refused.reason
    assert read_message(s) is None
    assert c.measure([Math("y")])[0].ok and c.pid == daemon and alive(daemon)


def test_the_daemon_refuses_relative_roots(rt):
    c = rt.client()
    c.connect()
    s = raw_connect(rt)
    s.sendall(hello_frame() + protocol.submit(5, "measure", {"cache": "relative/cache"},
                                              encode_measure([Math("x")]), []))
    assert isinstance(read_message(s), protocol.Welcome)
    result = read_message(s)
    assert isinstance(result, protocol.Result) and result.status == w.JobStatus.BadPayload
    assert "not absolute" in result.message
    s.close()


# --------------------------------------------------------------------------- shutdown


def test_shutdown_stops_the_daemon_and_the_next_client_starts_another(rt):
    c = rt.client()
    c.connect()
    first = c.pid
    c.shutdown()
    wait_dead(first)
    assert not rt.socket.exists()
    assert "exiting on the shutdown job" in rt.log.read_text()
    d = rt.client()
    assert d.measure([Math("x")])[0].ok and d.pid != first and d.started == [d.pid]
