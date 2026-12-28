"""K3.c: palladiond as a process, through the Python client (C1 FD14, contract Y8).

ctest runs this with PALLADION_DAEMON naming the build's palladiond, so the sanitize
build runs every daemon here under its sanitizers. Each test starts its own daemons on
private sockets in a fresh directory, and waits on events (files a job creates, the
client's progress callbacks, a process's exit) rather than on guessed durations; where a
test must let time pass (a deadline that queue time must not consume), it waits a
margin past the deadline it tests.
"""

from __future__ import annotations

import fcntl
import json
import os
import random
import re
import select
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

from palladion.client import (AnswerStalled, BuildMismatch, Client, DaemonDied, DaemonError, DeadlineExceeded,
                              JobFailed, Math, OutcomeUnknown, ProtocolError, QueueTimeout, Roots, Text, build_id_of,
                              protocol, socket_path)
from palladion.client.client import MAX_SOCKET_PATH
from palladion.client import wire_fb as w
from palladion.client.client import encode_measure

DAEMON = Path(os.environ["PALLADION_DAEMON"]).resolve()
# Generous: the shared Mac runs at high load, and the sanitize build is several times slower.
WAIT = 120.0
# Each test is bounded as a whole too (conftest.py, daemon_test_bound.py).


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


def end(pid: int) -> None:
    """SIGKILLs pid, by its pid alone. A process that has already gone is no error: it may exit
    between any look at it and the kill, so the kill itself is the only look."""
    try:
        os.kill(pid, signal.SIGKILL)
    except ProcessLookupError:
        pass


def wait_dead(pid: int) -> None:
    wait_for(lambda: not alive(pid), f"pid {pid} to exit")


def read_line(proc: subprocess.Popen, timeout: float = WAIT) -> str:
    """The next line `proc` writes to its stdout pipe, read from the descriptor itself (never
    mix with proc.stdout's own reads, whose buffer this does not see); a failure after
    `timeout` s without the line's end, and "" or a partial line at the end of the stream."""
    fd, line, end_at = proc.stdout.fileno(), b"", time.monotonic() + timeout
    while not line.endswith(b"\n"):
        left = end_at - time.monotonic()
        if left <= 0 or not select.select([fd], [], [], left)[0]:
            raise AssertionError(f"pid {proc.pid} wrote no whole line within {timeout} s (so far {line!r})")
        chunk = os.read(fd, 1)
        if not chunk:
            break
        line += chunk
    return line.decode()


def kills(events: list[str]) -> list[str]:
    return [e for e in events if e.startswith("killed palladiond")]


def in_thread(fn, *args, **kwargs) -> tuple[threading.Thread, list]:
    """Runs fn in a thread; the list gets its return value or what it raised. A daemon thread:
    one a failed test leaves blocked (a call on a daemon that never answers) must not keep the
    interpreter from exiting after the suite."""
    out: list = []

    def run():
        try:
            out.append(fn(*args, **kwargs))
        except Exception as e:  # noqa: BLE001 - the test inspects it
            out.append(e)

    t = threading.Thread(target=run, daemon=True)
    t.start()
    return t, out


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
               processors: int = 0, **kwargs) -> Client:
        # `processors`: how many jobs of Lane::Processor the daemon runs at once, if this client starts it.
        events: list[str] = []
        lanes = ("--test-processors", str(processors)) if processors else ()
        c = Client(roots=roots or self.roots("default"), daemon=daemon, socket=sock or self.socket,
                   daemon_args=("--test-jobs", "--idle-exit", "900", *lanes), report=events.append, **kwargs)
        c.events = events
        return c

    def daemon_pids(self) -> set[int]:
        pids = set()
        for log in self.dir.rglob("*.log"):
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
            end(pid)
        reports = []
        for log in directory.rglob("*.log"):
            text = log.read_text(errors="replace")
            if re.search(r"AddressSanitizer|LeakSanitizer|ThreadSanitizer|UndefinedBehaviorSanitizer|runtime error:", text):
                reports.append(text[-4000:])
        shutil.rmtree(directory, ignore_errors=True)
        assert not reports, "a daemon's log holds a sanitizer report:\n" + "\n".join(reports)


# A pid no process can hold (above Linux's and macOS's pid_max): a process already gone.
GONE = 2**31 - 1


def test_ending_a_process_that_has_gone_since_it_was_seen_raises_nothing(monkeypatch):
    # The teardown's view of a daemon is a moment old: the daemon may exit between that look and
    # the kill (a passing run once failed in teardown with ProcessLookupError). The look is made
    # to see GONE alive, as it saw the daemon an instant before its exit.
    monkeypatch.setitem(globals(), "alive", lambda pid: True)
    end(GONE)


BLOCKED_CONFTEST = r"""
import sys
sys.path.insert(0, {core!r})
import daemon_test_bound
daemon_test_bound.TEST_BOUND = 3.0
from daemon_test_bound import pytest_runtest_call, pytest_runtest_setup, pytest_runtest_teardown
"""
BLOCKED_TEST = r"""
import socket, threading
LEFT, MAIN = socket.socketpair(), socket.socketpair()  # held: a closed peer would end the reads


def test_leaves_a_thread_blocked():
    threading.Thread(target=LEFT[0].recv, args=(1,), daemon=True, name="left-blocked").start()


def test_waits_for_ever():
    MAIN[0].recv(1)


def test_after_it():
    pass
"""


def test_a_test_that_waits_for_ever_fails_by_name_and_the_suite_still_ends(tmp_path):
    # The bound at 3 s, in a pytest of its own; neither the blocked test nor the thread another
    # test left blocked keeps the run from ending.
    (tmp_path / "conftest.py").write_text(BLOCKED_CONFTEST.format(core=str(Path(__file__).resolve().parent)))
    (tmp_path / "test_blocked.py").write_text(BLOCKED_TEST)
    env = {k: v for k, v in os.environ.items() if k != "PYTEST_ADDOPTS"}  # the run asserted on is this one
    run = subprocess.run([sys.executable, "-m", "pytest", "-q", "--color=no", "-p", "no:cacheprovider", str(tmp_path)],
                         capture_output=True, text=True, timeout=WAIT, cwd=tmp_path, env=env)
    assert run.returncode == 1 and "1 failed, 2 passed" in run.stdout, run.stdout + run.stderr
    assert "test_blocked.py::test_waits_for_ever: still running after 3 s" in run.stdout, run.stdout
    assert "MAIN[0].recv(1)" in run.stdout, run.stdout  # the stack shows where it waited
    assert "test_blocked.py::test_leaves_a_thread_blocked: left 1 thread(s) running: left-blocked" in run.stdout, \
        run.stdout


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


def test_measure_returns_a_results_structure_when_asked_and_nothing_else_changes(rt):
    roots = rt.roots("structure")
    c = rt.client(roots)
    src = r"x + \frac{x}{2}"
    plain = [Math(src), Text("aba")]
    before = c.measure(plain)
    assert all(m.ok and m.structure is None for m in before)
    entries = typeset_entries(roots)
    m, t = c.measure([Math(src, structure=True), Text("aba", structure=True)])
    # The box is the same; the structure comes with it, and its entries are new ones.
    assert (m.width, m.height, m.depth, m.ink) == (before[0].width, before[0].height, before[0].depth, before[0].ink)
    after = typeset_entries(roots)
    assert set(entries) < set(after) and all(after[k] == v for k, v in entries.items())
    assert c.measure(plain) == before
    # Math: a tree whose root is node 0; one item per glyph or rule, the two x's sharing a
    # signature and the fraction bar a rule.
    st = m.structure
    assert st.nodes[0].parent is None and st.nodes[0].source == (0, len(src))
    assert all(n.parent < i for i, n in enumerate(st.nodes) if i)
    xs = [it for it in st.items if it.source and src[it.source[0]:it.source[1]] == "x"]
    assert len(xs) == 2 and xs[0].signature == xs[1].signature and xs[0].origin != xs[1].origin
    assert sum(it.rule for it in st.items) == 1
    assert all(len(it.signature) == 32 for it in st.items)
    # The items' ink boxes are the library's: their union is the result's ink, exactly.
    inks = [it.ink for it in st.items if it.ink is not None]
    assert (min(k[0] for k in inks), min(k[1] for k in inks), max(k[2] for k in inks), max(k[3] for k in inks)) == m.ink
    # Text: no nodes, and no node on any item; the two a's share a signature.
    assert t.structure.nodes == () and all(it.node is None for it in t.structure.items)
    a1, b, a2 = t.structure.items
    assert a1.signature == a2.signature != b.signature and a1.source == (0, 1) and a2.source == (2, 3)
    # Answered again from the cache, the same.
    assert c.measure([Math(src, structure=True), Text("aba", structure=True)]) == [m, t]


def test_a_measure_reply_too_large_for_a_frame_names_the_item(rt):
    c = rt.client(rt.roots("large"))
    text = "a" * 60000  # a structure of about 4.6 MB (76-byte items)
    assert c.measure([Text(text, structure=True)])[0].ok
    with pytest.raises(JobFailed, match="at request item 14 "):
        c.measure([Text(text, structure=True)] * 20)
    assert c.measure([Math("x")])[0].ok  # and the daemon serves on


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


def test_the_build_id_names_the_bytes_beside_the_client_at_each_call(rt):
    exe = rt.dir / "palladiond-x"
    shutil.copy2(DAEMON, exe)
    assert build_id_of(exe) == build_id_of(DAEMON)
    # Replaced by other bytes under the same name, with its mtime put back. The new bytes
    # go to a new file renamed over the old: macOS may kill an exec of a signed image that
    # was rewritten in place after it ran. It also runs an image only with a valid
    # signature, so there the other bytes are a new ad hoc signature under another
    # identifier; elsewhere one byte is appended.
    before = exe.stat()
    other = rt.dir / "palladiond-x.new"
    shutil.copyfile(exe, other)
    if sys.platform == "darwin":
        subprocess.run(["codesign", "--force", "--sign", "-", "--identifier", "pld.test.other-bytes", str(other)],
                       check=True, capture_output=True)
    else:
        with open(other, "ab") as f:
            f.write(b"B")
    assert other.read_bytes() != exe.read_bytes()
    other.chmod(before.st_mode)
    os.replace(other, exe)
    os.utime(exe, ns=(before.st_atime_ns, before.st_mtime_ns))
    assert build_id_of(exe) != build_id_of(DAEMON)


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
    # Nor does stop kill it: it reads the refusal and reports it.
    with pytest.raises(BuildMismatch, match=f"is build {stranger.build_id}"):
        mine.stop(wait=WAIT)
    assert any(f"is build {stranger.build_id} and refused this client" in e for e in mine.events), mine.events
    assert alive(stranger.pid) and not kills(mine.events)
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


def welcome_frame(build_id: str, pid: int, proto_id: str | None = None) -> bytes:
    b = flatbuffers.Builder(128)
    build, proto = b.CreateString(build_id), b.CreateString(proto_id or protocol.protocol_id())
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

    t = threading.Thread(target=serve, daemon=True)  # as in_thread's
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
    # /tmp belongs to root (and is world-writable): never a runtime directory. Run as
    # root, the directory is this user's, and its mode refuses it (reported without its
    # sticky bit).
    owner = "has mode 777" if os.getuid() == 0 else "belongs to uid 0"
    with pytest.raises(DaemonError, match=owner):
        rt.client(sock=Path("/tmp/palladiond-k3-test.sock")).connect()
    with pytest.raises(DaemonError, match=owner):
        rt.client(sock=Path("/tmp/palladiond-k3-test.sock")).stop(wait=1.0)
    # A daemon of another uid at a socket in a directory of this user's cannot be made
    # without a second user (or root), so the peer-uid checks of connect() and stop()
    # ("runs as uid", "which process of this user") have no test here.
    deep = rt.dir / ("d" * 120)
    with pytest.raises(DaemonError, match="over this platform's limit .*PALLADION_RUNTIME_DIR"):
        rt.client(sock=deep / "palladiond.sock")
    assert not list(rt.dir.rglob("*.log"))  # nothing was started

    # The limit is the daemon's own: a path of exactly that many bytes serves.
    name = "palladiond.sock"
    longest = rt.dir / ("d" * (MAX_SOCKET_PATH - len(os.fsencode(rt.dir)) - 2 - len(name))) / name
    assert len(os.fsencode(longest)) == MAX_SOCKET_PATH
    longest.parent.mkdir(mode=0o700)
    c = rt.client(sock=longest)
    assert c.measure([Math("x")])[0].ok and c.started == [c.pid]
    with pytest.raises(DaemonError, match="over this platform's limit"):
        rt.client(sock=longest.with_name(name + "x"))
    c.shutdown()
    wait_dead(c.pid)


# ----------------------------------------------------------------- queue and deadlines


def test_two_clients_with_different_roots_share_one_daemon_and_neither_kills_the_other(rt):
    a_roots, b_roots = rt.roots("a"), rt.roots("b")
    a, b = rt.client(a_roots, processors=1), rt.client(b_roots)
    a.measure([Math("a")])
    daemon = a.pid
    rt.client(b_roots).measure([Math("b_1"), Math("b_2"), Text("b")])
    release = rt.dir / "release"

    a_result: list = []
    ta = threading.Thread(daemon=True, target=lambda: a_result.append(a.call("test.processor.hold", str(release).encode(), deadline=WAIT)))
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
    tb = threading.Thread(daemon=True, target=lambda: b_result.append(b.measure(b_items, deadline=b_deadline)))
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
    assert not kills(a.events + b.events)
    # Each client's jobs wrote under its own roots.
    assert len(typeset_entries(a_roots)) == 1
    assert len(typeset_entries(b_roots)) == 3


def test_a_reply_does_not_wait_for_what_its_job_does_after_it_and_the_next_job_does(rt):
    a, b = rt.client(), rt.client()
    release = rt.dir / "release"
    a.call("test.hold_after", str(release).encode(), deadline=WAIT)  # returns while the worker is held
    wait_for(lambda: (rt.dir / "release.started").exists(), "what the job left for later to start")
    queued, started = [], []
    b.progress = lambda what, ahead: (queued if what == "queued" else started).append(ahead)
    t, out = in_thread(b.call, "test.echo", b"next", deadline=WAIT)
    wait_for(lambda: queued, "the next job to be queued")
    time.sleep(0.2)
    assert queued == [1] and not started and not out
    release.touch()
    t.join(WAIT)
    assert out[0].payload == b"next"
    # What it throws is only the log's.
    assert "job test.hold_after, after its reply: test.hold_after was released" in rt.log.read_text()


def test_a_master_waits_while_an_author_edits_and_goes_on_after(rt):
    # The rule itself is tests/job_queue_test.cpp's; here the connections are real ones, which hang up.
    master, first, second = (rt.client(rt.roots(n)) for n in ("m", "a", "b"))
    log = rt.dir / "chunks"
    over = threading.Event()

    def make_the_film():
        while not over.is_set():
            master.call("test.patient", str(log).encode(), deadline=WAIT)

    def chunks() -> int:
        return len(log.read_text().splitlines()) if log.exists() else 0

    tm, failed = in_thread(make_the_film)
    wait_for(lambda: chunks() == 1, "the master's first chunk to start")
    for edit in (first, second):  # one edit is several requests, with the author's own work between them
        before, asked = chunks(), []
        for n in range(4):
            asked.append(time.monotonic())
            assert edit.call("test.echo", b"%d" % n, deadline=WAIT).payload == b"%d" % n
            time.sleep(0.05)
        after = chunks()
        # (A machine so busy that this client was away for the time a quiet one is waited for shows nothing.)
        if max(b - a for a, b in zip(asked, [*asked[1:], time.monotonic()])) < 1.5:
            assert after == before, "a chunk started in the middle of an edit"
        edit.close()
        wait_for(lambda: chunks() > after, "the next chunk to start once the author's client has gone")
    over.set()
    log.with_name(log.name + ".release").touch()
    tm.join(WAIT)
    assert not tm.is_alive() and not [e for e in failed if e is not None]
    assert not kills(master.events + first.events + second.events)


def test_a_hanging_job_ends_with_the_daemon_restarted_and_the_next_job_served(rt):
    holder, a, b = (rt.client(rt.roots(n), processors=1) for n in "hab")
    b_roots = b.roots
    release = rt.dir / "release"
    # The holder's job keeps the queue busy until A's hang and B's measure are both queued
    # behind it, so B is queued behind the hang when A's deadline kills the daemon.
    th = threading.Thread(daemon=True, target=lambda: holder.call("test.processor.hold", str(release).encode(), deadline=WAIT))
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
            a.call("test.processor.hang", deadline=1.0)
        except DeadlineExceeded as e:
            a_error.append(e)

    ta = threading.Thread(daemon=True, target=run_a)
    ta.start()
    assert a_queued.wait(WAIT)
    tb = threading.Thread(daemon=True, target=lambda: b_result.append(b.measure([Math("y")], deadline=WAIT)))
    tb.start()
    assert b_queued.wait(WAIT), "B was not queued behind the hang"
    release.touch()
    th.join(WAIT)
    ta.join(WAIT)
    tb.join(WAIT)

    assert a_error, "the hanging job did not end in DeadlineExceeded"
    wait_dead(hung)
    assert any(f"killed palladiond pid {hung}" in e for e in a.events)
    assert a.pid != hung and alive(a.pid)
    # B killed nothing; its queued request went to the daemon that replaced the hung one.
    assert not kills(b.events)
    assert any("was queued; it never started, so sending it again" in e for e in b.events)
    assert b_result and b_result[0][0].ok and b.pid == a.pid
    assert len(typeset_entries(b_roots)) == 1
    assert a.measure([Math("z")])[0].ok
    assert rt.daemon_pids() == {hung, a.pid}


def test_a_client_that_gives_up_while_queued_withdraws_and_kills_nothing(rt):
    a, b = rt.client(rt.roots("a"), processors=1), rt.client(rt.roots("b"))
    release = rt.dir / "release"
    ta = threading.Thread(daemon=True, target=lambda: a.call("test.processor.hold", str(release).encode(), deadline=WAIT))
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
    assert not kills(a.events + b.events)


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
    a_paused, wake_a = threading.Event(), threading.Event()

    def pause(what, ahead):
        if what == "started":
            a_paused.set()
            wake_a.wait(WAIT)

    a.progress = pause
    a_out: list = []
    ta = threading.Thread(daemon=True, target=lambda: a_out.append(a.call("test.echo", b"a", deadline=0.5)))
    ta.start()
    assert a_paused.wait(WAIT), "A's job did not start"
    paused_at = time.monotonic()  # A's deadline ends 0.5 s after a moment before this
    release = rt.dir / "release"
    b_out: list = []
    tb = threading.Thread(daemon=True, target=lambda: b_out.append(b.call("test.hold", str(release).encode(), deadline=WAIT)))
    tb.start()
    wait_for(lambda: (rt.dir / "release.started").exists(), "B's job to start after A's")
    time.sleep(max(0.0, paused_at + 1.0 - time.monotonic()))  # A's deadline is over, B's job runs
    wake_a.set()
    ta.join(WAIT)
    assert a_out and a_out[0].payload == b"a"
    assert alive(daemon) and not kills(a.events)
    release.touch()
    tb.join(WAIT)
    assert b_out and b.pid == daemon


# ------------------------------------------------- answers, hung daemons and withdrawal

# A daemon played by another process, so that a client that wrongly kills it kills only
# it: argv is the socket path, the build id to announce, a mode and its argument.
FAKE = r"""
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


def welcome():
    b = flatbuffers.Builder(256)
    bid, proto = b.CreateString(build_id), b.CreateString(protocol.protocol_id())
    w.WelcomeStart(b)
    w.WelcomeAddBuildId(b, bid)
    w.WelcomeAddProtocol(b, proto)
    w.WelcomeAddPid(b, os.getpid())
    return protocol._message(b, w.Body.Welcome, w.WelcomeEnd(b))


def queued():
    b = flatbuffers.Builder(64)
    w.QueuedStart(b)
    w.QueuedAddRequest(b, 1)
    w.QueuedAddAhead(b, 3)
    return protocol._message(b, w.Body.Queued, w.QueuedEnd(b))


def started(request=1):
    b = flatbuffers.Builder(64)
    w.StartedStart(b)
    w.StartedAddRequest(b, request)
    return protocol._message(b, w.Body.Started, w.StartedEnd(b))


def protocol_error(text):
    b = flatbuffers.Builder(256)
    msg = b.CreateString(text)
    w.ProtocolErrorStart(b)
    w.ProtocolErrorAddMessage(b, msg)
    return protocol._message(b, w.Body.ProtocolError, w.ProtocolErrorEnd(b))


def result(status, payload):
    b = flatbuffers.Builder(256)
    data = b.CreateByteVector(payload)
    w.ResultStart(b)
    w.ResultAddRequest(b, 1)
    w.ResultAddStatus(b, status)
    w.ResultAddPayload(b, data)
    return protocol._message(b, w.Body.Result, w.ResultEnd(b))


server = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
server.bind(path)
server.listen(0 if mode == "backlog" else 8)
print("ready", flush=True)
while mode == "backlog":  # listens, and accepts nothing
    time.sleep(60)
held = [server.accept()[0]]
conn = held[0]
if mode == "deaf":  # greets, then reads nothing more
    read_frame(conn)  # Hello
    conn.sendall(welcome())
if mode == "started-close":  # runs the job at its Submit, then goes away
    read_frame(conn)  # Hello
    conn.sendall(welcome())
    read_frame(conn)  # Submit; its resource is never read
    conn.sendall(queued() + started())
    conn.close()
    sys.exit(0)
if mode in ("error-close", "garbage-close", "other-started-close", "started-error-close"):  # answers wrongly
    # while the Submit's resource is still being sent, then goes away
    read_frame(conn)  # Hello
    conn.sendall(welcome())
    read_frame(conn)  # Submit; its resource is never read
    if mode == "error-close":
        conn.sendall(protocol_error("the fake refuses this submission"))
    elif mode == "garbage-close":  # a message frame no verifier accepts
        conn.sendall(protocol.HEADER.pack(8, protocol.MESSAGE, protocol.RESERVED) + bytes(8))
    elif mode == "other-started-close":  # a Started for a request this connection never sent
        conn.sendall(started(request=2))
    else:  # starts the job, then refuses it
        conn.sendall(queued() + started() + protocol_error("the fake refuses after starting"))
    conn.close()
    sys.exit(0)
if mode == "drop-submit":  # on every connection: reads the Submit, not its resource, and goes away
    for n in range(1, 6):
        read_frame(conn)  # Hello
        conn.sendall(welcome())
        read_frame(conn)  # Submit
        print("submit", flush=True)
        if n == 5:  # a retry past the client's cap ends at once, not at the suite's timeout
            conn.sendall(protocol_error("a fifth submission"))
        conn.close()
        conn = server.accept()[0]
if mode == "flood":  # welcomes the stop, then sends Queued without end
    read_frame(conn)  # Hello
    conn.sendall(welcome())
    frames = queued() * 1024
    try:
        while True:
            conn.sendall(frames)
    except OSError:  # the client closed: wait for the test to end this process
        while True:
            time.sleep(60)
if not mode.startswith("mute") and mode != "deaf":
    read_frame(conn)  # Hello
    conn.sendall(welcome())
    read_frame(conn)  # Submit
    if mode in ("late", "stall"):
        answer = result(w.JobStatus.Ok, b"late answer")
        conn.sendall(started() + answer[:5])  # the Result has begun ...
        if mode == "late":
            go = sys.argv[4]
            while not os.path.exists(go):  # ... and the rest waits for the test
                time.sleep(0.005)
            conn.sendall(answer[5:])
    elif mode == "split-queued":
        frame = queued()
        conn.sendall(frame[:3])  # part of a frame; the client's queue timeout passes ...
        assert w.Message.GetRootAs(read_frame(conn), 0).BodyType() == w.Body.Withdraw
        conn.sendall(frame[3:])  # ... and the rest arrives after its Withdraw
        conn.sendall(result(w.JobStatus.Withdrawn, b""))
if mode == "mute-welcome":  # welcomes as another build, protocol or pid, then answers nothing
    read_frame(conn)  # Hello
    kind = sys.argv[4]
    b = flatbuffers.Builder(256)
    bid = b.CreateString("e" * 64 if kind == "build" else build_id)
    proto = b.CreateString("another protocol" if kind == "protocol" else protocol.protocol_id())
    w.WelcomeStart(b)
    w.WelcomeAddBuildId(b, bid)
    w.WelcomeAddProtocol(b, proto)
    w.WelcomeAddPid(b, os.getpid() + 1 if kind == "pid" else os.getpid())
    conn.sendall(protocol._message(b, w.Body.Welcome, w.WelcomeEnd(b)))
if mode == "mute-exit":  # hung, then gone on its own
    time.sleep(float(sys.argv[4]))
    sys.exit(0)
if mode == "mute-after-queued":
    read_frame(conn)  # Hello
    conn.sendall(welcome())
    read_frame(conn)  # Submit
    conn.sendall(queued())
while True:  # hold every connection; answer nothing more
    held.append(server.accept()[0])
"""


class Fake:
    def __init__(self, rt, mode: str, *args: str):
        self.path = rt.dir / f"{mode}.sock"
        self.proc = subprocess.Popen([sys.executable, "-c", FAKE, str(self.path), build_id_of(DAEMON), mode, *args],
                                     stdout=subprocess.PIPE, text=True)
        self.ready()

    def ready(self) -> None:
        """Waits for the fake's "ready"; a fake that never says it is ended here, as no
        __exit__ will."""
        try:
            assert read_line(self.proc).strip() == "ready"
        except BaseException:
            self.__exit__()
            raise

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.proc.kill()
        self.proc.wait()
        self.proc.stdout.close()


def test_a_deadline_that_falls_inside_the_answer_kills_nothing(rt):
    # Started and the Result's first bytes arrive together; the rest is held until well
    # past the deadline: the job is over, so the client takes the answer whole.
    go = rt.dir / "go"
    with Fake(rt, "late", str(go)) as fake:
        c = rt.client(sock=fake.path)
        started = threading.Event()
        c.progress = lambda what, ahead: started.set() if what == "started" else None
        t, out = in_thread(c.call, "test.echo", deadline=0.2)
        assert started.wait(WAIT)  # the deadline runs from here
        time.sleep(1.0)  # the deadline is the scenario: let it pass
        go.touch()
        t.join(WAIT)
        assert out and not isinstance(out[0], Exception) and out[0].payload == b"late answer", out
        assert fake.proc.poll() is None and not kills(c.events)


def test_an_answer_that_begins_and_stalls_is_given_up_without_a_kill(rt):
    # With no deadline at all: the first Result byte starts the no-progress timer.
    with Fake(rt, "stall") as fake:
        c = rt.client(sock=fake.path, stall_timeout=1.0)
        with pytest.raises(AnswerStalled, match="nothing was killed"):
            c.call("test.echo", deadline=None)
        assert fake.proc.poll() is None and not kills(c.events)
        assert c._sock is None


def test_a_frame_split_across_the_queue_timeout_is_read_whole(rt):
    with Fake(rt, "split-queued") as fake:
        c = rt.client(sock=fake.path)
        aheads: list = []
        c.progress = lambda what, ahead: aheads.append((what, ahead))
        with pytest.raises(QueueTimeout, match="withdrawn before it started"):
            c.call("test.echo", queue_timeout=0.3, deadline=WAIT)
        assert aheads == [("queued", 3)]


def test_a_daemon_that_does_not_answer_hello_is_named_and_left_alone(rt):
    # A hung loop is a daemon defect: no client kills it on its own, and the error says
    # which daemon it is and what recovers it.
    with Fake(rt, "mute") as fake:
        c = rt.client(sock=fake.path, hello_timeout=0.3)
        with pytest.raises(DaemonError) as e:
            c.connect()
        assert str(fake.path) in str(e.value) and c.build_id in str(e.value) and "Client.stop()" in str(e.value)
        assert "nothing was killed" in str(e.value)
        assert fake.proc.poll() is None and not kills(c.events) and not c.started


def test_a_daemon_that_does_not_answer_a_withdrawal_is_named_and_left_alone(rt):
    with Fake(rt, "mute-after-queued") as fake:
        c = rt.client(sock=fake.path, hello_timeout=0.3)
        with pytest.raises(OutcomeUnknown) as e:
            c.call("test.echo", queue_timeout=0.3)
        assert str(fake.path) in str(e.value) and c.build_id in str(e.value) and "Client.stop()" in str(e.value)
        assert fake.proc.poll() is None and not kills(c.events) and not c.started and c._sock is None


def test_stop_kills_only_the_process_at_the_other_end_of_its_connection(rt):
    with Fake(rt, "mute") as fake:
        c = rt.client(sock=fake.path)
        reaper, _ = in_thread(fake.proc.wait)  # the fake is this process's child: reap it as init reaps a daemon
        c.stop(wait=0.5)
        reaper.join(WAIT)
        assert fake.proc.returncode == -signal.SIGKILL
        assert any(e.startswith(f"killed palladiond pid {fake.proc.pid}") and "(stop)" in e for e in c.events)
        assert not c.started


def test_stop_reports_a_daemon_that_exits_on_its_own_and_kills_nothing(rt):
    with Fake(rt, "mute-exit", "0.5") as fake:
        c = rt.client(sock=fake.path)
        c.stop(wait=WAIT)
        assert fake.proc.wait(WAIT) == 0
        assert c.events == [f"stopped palladiond pid {fake.proc.pid} at {fake.path}"], c.events


WRONG_WELCOME = [("build", BuildMismatch, "is build eeee"), ("protocol", BuildMismatch, "protocol another protocol"),
                 ("pid", DaemonError, "says it is pid")]


@pytest.mark.parametrize("kind, error, says", WRONG_WELCOME)
def test_stop_kills_nothing_that_welcomes_as_another_daemon(rt, kind, error, says):
    # A peer that welcomes the stop as another build, protocol or pid than the kernel
    # attests, and then goes silent past the budget, is not the daemon to kill.
    with Fake(rt, "mute-welcome", kind) as fake:
        c = rt.client(sock=fake.path)
        with pytest.raises(error, match=says) as e:
            c.stop(wait=WAIT)  # a mis-welcome raises at once; the budget only bounds a descheduled fake
        assert type(e.value) is error
        assert fake.proc.poll() is None and not kills(c.events) and not c.started
        assert any(str(fake.path) in line and f"pid {fake.proc.pid}" in line and "nothing was killed" in line
                   for line in c.events), c.events


@pytest.mark.parametrize("kind, error, says", WRONG_WELCOME)
def test_the_last_read_of_a_stop_kills_nothing_that_welcomes_as_another_daemon(rt, kind, error, says):
    # The same Welcome taken by the read at the budget's expiry.
    victim = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(600)"])
    ours, theirs = socket.socketpair(socket.AF_UNIX, socket.SOCK_STREAM)
    try:
        c = rt.client()
        theirs.sendall(welcome_frame("e" * 64 if kind == "build" else c.build_id,
                                     victim.pid + 1 if kind == "pid" else victim.pid,
                                     "another protocol" if kind == "protocol" else None))
        c._sock = ours
        with pytest.raises(error, match=says) as e:
            c._stop_at_expiry(victim.pid, 0.0)
        assert type(e.value) is error and victim.poll() is None and not kills(c.events)
    finally:
        victim.kill()
        victim.wait()
        ours.close()
        theirs.close()


def test_a_request_over_the_limits_fails_plainly_and_is_never_sent(rt):
    c = rt.client()
    c.connect()
    with pytest.raises(ProtocolError, match="over the limit") as e:
        c.call("test.echo", bytes(protocol.MAX_MESSAGE + 1))
    assert not isinstance(e.value, OutcomeUnknown)
    assert c.call("test.echo", b"x").payload == b"x" and len(c.started) == 1


def test_a_request_over_the_limits_reaches_no_peer(rt):
    # Observed at the peer: after the Hello, not a byte of the refused request arrives.
    path = rt.dir / "watcher.sock"
    received = bytearray()

    def script(conn):
        read_frame(conn)  # Hello
        conn.sendall(welcome_frame(build_id_of(DAEMON), os.getpid()))
        while chunk := conn.recv(1 << 16):
            received.extend(chunk)

    done = fake_daemon(path, script)
    c = rt.client(sock=path)
    c.connect()
    with pytest.raises(ProtocolError, match="over the limit"):
        c.call("test.echo", bytes(protocol.MAX_MESSAGE + 1))
    c.close()
    done()
    assert received == b""


def test_stop_bounds_its_last_read_of_a_peer_that_never_stops_sending(rt):
    # The flood end to end: the stop ends. What its last read meets depends on scheduling:
    # the cap, or a partial frame (indeterminate, nothing killed), or a moment with
    # nothing in flight, which is silence on the attested peer and earns the SIGKILL as
    # any stop's expiry does. (The cap itself: the socket-pair test after this one.)
    with Fake(rt, "flood") as fake:
        c = rt.client(sock=fake.path)
        t, out = in_thread(c.stop, 0.5)
        t.join(20)
        stuck, flooding = t.is_alive(), fake.proc.poll() is None
        fake.proc.kill()  # releases a stop that never ended
        t.join(WAIT)
        assert not stuck, "the stop's last read never ended"
        assert out, out
        if out[0] is None:
            assert [e.split(" at ")[0] for e in kills(c.events)] == [f"killed palladiond pid {fake.proc.pid}"], c.events
        else:
            assert type(out[0]) is DaemonError and "nothing was killed" in str(out[0]), out
            assert flooding and not kills(c.events), c.events


def queued_frame() -> bytes:
    b = flatbuffers.Builder(64)
    w.QueuedStart(b)
    w.QueuedAddRequest(b, 1)
    w.QueuedAddAhead(b, 0)
    return protocol._message(b, w.Body.Queued, w.QueuedEnd(b))


@pytest.mark.parametrize("first", ["", "refused", "welcome"])
def test_the_last_read_of_a_stop_takes_a_bounded_amount(rt, first):
    # At the budget's expiry the peer's connection already holds more than a daemon's
    # reply to a stop could be (whole frames, the connection open): the last read takes
    # a bounded amount and calls the rest indeterminate; nothing is killed. A refusal,
    # or a Welcome of another build, complete in what it took still says so.
    victim = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(600)"])
    ours, theirs = socket.socketpair(socket.AF_UNIX, socket.SOCK_STREAM)
    try:
        theirs.setsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF, 1 << 20)
        ours.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 20)
        frame = queued_frame()
        theirs.setblocking(False)
        lead = {"": b"", "refused": refused_frame(), "welcome": welcome_frame("e" * 64, victim.pid)}[first]
        theirs.sendall(lead + frame * ((128 << 10) // len(frame) + 1))  # all of it buffered, or this raises
        c = rt.client()
        c._sock = ours
        error, says = (DaemonError, "indeterminate; nothing was killed") if not first else (BuildMismatch, "is build")
        with pytest.raises(error, match=says) as e:
            c._stop_at_expiry(victim.pid, 0.0)
        assert type(e.value) is error and victim.poll() is None and not kills(c.events), c.events
    finally:
        victim.kill()
        victim.wait()
        ours.close()
        theirs.close()


def test_the_deadline_check_after_started_reads_a_bounded_amount(rt):
    # At the deadline the connection already holds more than one read takes: the check
    # needs one byte to know the answer has begun, so it takes one read and leaves the
    # rest to be read as the answer. (Reading until the connection is empty would hold a
    # client whose peer never stops sending past its deadline.)
    ours, theirs = socket.socketpair(socket.AF_UNIX, socket.SOCK_STREAM)
    try:
        theirs.setsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF, 1 << 20)
        ours.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 20)
        frame = queued_frame()
        theirs.setblocking(False)
        theirs.sendall(frame * ((128 << 10) // len(frame) + 1))  # all of it buffered, or this raises
        c = rt.client()
        c._sock = ours
        assert c._answer_begun()
        assert 0 < len(c._rbuf) <= 1 << 16, len(c._rbuf)
    finally:
        ours.close()
        theirs.close()


def refused_frame() -> bytes:
    b = flatbuffers.Builder(256)
    reason, bid, proto = b.CreateString("another build"), b.CreateString("f" * 64), b.CreateString(protocol.protocol_id())
    w.RefusedStart(b)
    w.RefusedAddReason(b, reason)
    w.RefusedAddBuildId(b, bid)
    w.RefusedAddProtocol(b, proto)
    return protocol._message(b, w.Body.Refused, w.RefusedEnd(b))


@pytest.mark.parametrize("sent, closed, outcome", [
    ("whole", False, "refused"), ("whole", True, "refused"), ("prefix", False, "incomplete"),
    ("prefix", True, "incomplete"), ("", True, "stopped"), ("", False, "killed")])
def test_the_last_read_of_a_stop_decides_on_what_it_read(rt, sent, closed, outcome):
    # The deadline has passed and the peer's last bytes, if any, are on the connection:
    # a Refused sent just at the deadline, or only its first half, with and without the
    # connection closed, an end of stream alone, or silence. Only silence on an open
    # connection, with nothing left unread, earns the signal. (A peer whose bytes come after this read was silent when it was taken.)
    victim = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(600)"])
    ours, theirs = socket.socketpair(socket.AF_UNIX, socket.SOCK_STREAM)
    try:
        if sent:
            frame = refused_frame()
            theirs.sendall(frame if sent == "whole" else frame[:len(frame) // 2])
        if closed:
            theirs.close()
        else:  # as a killed daemon's connection closes
            closer = threading.Thread(daemon=True, target=lambda: (victim.wait(), theirs.close()))
            closer.start()
        c = rt.client()
        c._sock = ours
        if outcome == "refused":
            with pytest.raises(BuildMismatch, match="is build ffff"):
                c._stop_at_expiry(victim.pid, 0.0)
        elif outcome == "incomplete":
            with pytest.raises(DaemonError, match="incomplete; nothing was killed"):
                c._stop_at_expiry(victim.pid, 0.0)
        else:
            c._stop_at_expiry(victim.pid, 0.0)
        assert c.events[-1].startswith({"refused": f"palladiond pid {victim.pid}", "stopped": "stopped palladiond",
                                        "killed": "killed palladiond",
                                        "incomplete": f"palladiond pid {victim.pid}"}[outcome]), c.events
        assert outcome != "incomplete" or "incomplete reply" in c.events[-1]
        assert (victim.poll() is None) == (outcome != "killed")
    finally:
        victim.kill()
        victim.wait()
        ours.close()
        theirs.close()


def test_stop_shuts_a_responsive_daemon_down(rt):
    a, b = rt.client(rt.roots("a")), rt.client(rt.roots("b"))
    a.connect()
    daemon = a.pid
    b.stop()
    wait_dead(daemon)  # its end of stream came as it exited
    assert not kills(b.events) and not b.started
    assert any(e == f"stopped palladiond pid {daemon} at {rt.socket}" for e in b.events), b.events
    b.stop()
    assert b.events[-1] == f"no palladiond listens at {rt.socket}: nothing to stop"
    assert a.measure([Math("x")])[0].ok and a.pid != daemon  # the next client starts another


def test_stop_kills_a_daemon_hung_in_a_job(rt):
    owner, b = rt.client(rt.roots("a"), replay=False), rt.client(rt.roots("b"))
    started = threading.Event()
    owner.progress = lambda what, ahead: started.set() if what == "started" else None
    t, out = in_thread(owner.call, "test.hang")  # no deadline: nobody else would ever end it
    assert started.wait(WAIT)
    daemon = owner.pid
    b.stop(wait=0.5)
    wait_dead(daemon)
    assert any(e.startswith(f"killed palladiond pid {daemon} at {rt.socket}: it did not stop within 0.5 s")
               for e in b.events), b.events
    t.join(WAIT)
    assert out and isinstance(out[0], DaemonDied), out
    assert not kills(owner.events)


def test_a_send_that_stops_making_progress_is_given_up_without_a_kill(rt):
    with Fake(rt, "deaf") as fake:
        c = rt.client(sock=fake.path, stall_timeout=0.5)
        t, out = in_thread(c.call, "test.echo", bytes(8 << 20))
        t.join(30)
        assert not t.is_alive(), "the send never gave up"
        assert out and isinstance(out[0], OutcomeUnknown) and "stopped making progress" in str(out[0]), out
        assert fake.proc.poll() is None and not kills(c.events) and not c.started and c._sock is None


def test_a_send_that_fails_after_started_is_not_sent_again(rt):
    # The daemon announced Started and went away while the client was still writing:
    # whether the job ran is unknown, so it is not resent.
    with Fake(rt, "started-close") as fake:
        c = rt.client(sock=fake.path)
        with pytest.raises(OutcomeUnknown, match="not sent again"):
            c.call("test.echo", b"", [bytes(8 << 20)])
        assert fake.proc.wait(WAIT) == 0
        assert not c.started and not kills(c.events)


@pytest.mark.parametrize("mode, cause", [("error-close", "the fake refuses this submission"),
                                         ("garbage-close", "a malformed Message"),
                                         ("other-started-close", "unexpected Started(request=2)"),
                                         ("started-error-close", "the fake refuses after starting")])
def test_a_protocol_error_read_after_a_failed_send_is_not_sent_again(rt, mode, cause):
    # The daemon answered the half-sent request with a protocol error (its own, or a frame
    # that breaks the protocol) and went away: no Started was seen, but the request is
    # not known to have run nothing, so it is not resent, and the error is the cause.
    with Fake(rt, mode) as fake:
        c = rt.client(sock=fake.path)
        with pytest.raises(OutcomeUnknown, match="not sent again") as e:
            c.call("test.echo", b"", [bytes(8 << 20)])
        assert isinstance(e.value.__cause__, ProtocolError) and cause in str(e.value.__cause__), e.value.__cause__
        assert fake.proc.wait(WAIT) == 0
        assert not c.started and not kills(c.events) and c._sock is None


def test_a_job_whose_daemon_goes_away_while_it_is_sent_is_sent_again_three_times(rt):
    # The daemon reads each Submit and goes away before reading its resource: the write
    # fails, the drain finds the end of stream with no Started, so the job ran nothing
    # and is sent again; after three such losses the fourth gives up.
    with Fake(rt, "drop-submit") as fake:
        c = rt.client(sock=fake.path)
        with pytest.raises(DaemonError, match="went away 4 times before job test.echo started") as e:
            c.call("test.echo", b"", [bytes(8 << 20)])
        assert not isinstance(e.value, OutcomeUnknown)
        assert [read_line(fake.proc) for _ in range(4)] == ["submit\n"] * 4
        assert sum("never started, so sending it again" in line for line in c.events) == 3, c.events
        assert fake.proc.poll() is None and not c.started and not kills(c.events)


def test_a_job_whose_daemon_dies_at_its_final_empty_resource_runs_once(rt):
    # A Replay::No job whose last resource is empty: the daemon has the whole submission
    # at that resource's header, runs the job and dies; the client's write fails after.
    c = rt.client()
    c.connect()
    release, marker = rt.dir / "release", rt.dir / "release.started"
    died = threading.Event()
    send = c._send

    def send_after_death(data: bytes) -> None:
        if not data:
            assert died.wait(WAIT)
        send(data)

    c._send = send_after_death
    t, out = in_thread(c.call, "test.hold_once", str(release).encode(), [b"x", b""], deadline=WAIT)
    wait_for(marker.exists, "the job to start")
    marker.unlink()
    victim = c.pid
    os.kill(victim, signal.SIGKILL)
    wait_dead(victim)
    died.set()
    t.join(5)
    ran_again = marker.exists() or t.is_alive()
    release.touch()
    t.join(WAIT)
    assert not ran_again, "the job ran a second time"
    assert out and isinstance(out[0], DaemonDied) and "not replayable" in str(out[0]), out


@pytest.mark.skipif(sys.platform == "darwin", reason="macOS refuses a connect to a full backlog like an absent "
                                                     "listener (contract Y8)")
def test_a_listener_whose_backlog_is_full_is_named_and_left_alone(rt):
    with Fake(rt, "backlog") as fake:
        pending = []
        while len(pending) < 64:  # fill its backlog
            s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            s.setblocking(False)
            try:
                s.connect(str(fake.path))
            except BlockingIOError:
                s.close()
                break
            pending.append(s)
        assert pending, "the backlog took no connection"
        c = rt.client(sock=fake.path, hello_timeout=0.5)
        try:
            t, out = in_thread(c.connect)
            t.join(30)
            assert not t.is_alive(), "connect never gave up"
            assert out and isinstance(out[0], DaemonError), out
            assert str(fake.path) in str(out[0]) and c.build_id in str(out[0]) and "Client.stop()" in str(out[0])
            assert fake.proc.poll() is None and not kills(c.events) and not c.started
        finally:
            for s in pending:
                s.close()


def test_a_progress_callback_that_raises_closes_the_call_and_nothing_is_replayed(rt):
    holder, b = rt.client(rt.roots("h")), rt.client(rt.roots("b"))
    hold = rt.dir / "hold"
    th, _ = in_thread(holder.call, "test.hold", str(hold).encode(), deadline=WAIT)
    wait_for((rt.dir / "hold.started").exists, "the holder's job to start")

    class Interrupt(Exception):
        pass

    def raise_on(when):
        def progress(what, ahead):
            if what == when:
                raise Interrupt(what)
        return progress

    # Raised while queued: the connection closes, which withdraws the job.
    queued = rt.dir / "queued"
    b.progress = raise_on("queued")
    with pytest.raises(Interrupt):
        b.call("test.hold_once", str(queued).encode(), deadline=WAIT)
    assert b._sock is None
    hold.touch()
    th.join(WAIT)
    b.progress = None
    assert b.call("test.echo", b"next").payload == b"next"
    assert not (rt.dir / "queued.started").exists()
    # Raised at Started: the job runs on its own; the client is free, nothing is resent.
    started = rt.dir / "started"
    b.progress = raise_on("started")
    with pytest.raises(Interrupt):
        b.call("test.hold_once", str(started).encode(), deadline=WAIT)
    assert b._sock is None
    wait_for((rt.dir / "started.started").exists, "the job to run")
    (rt.dir / "started.started").unlink()
    started.touch()
    b.progress = None
    assert b.call("test.echo", b"after").payload == b"after"
    assert not (rt.dir / "started.started").exists() and not kills(b.events)


def test_a_verifier_that_throws_fails_only_its_submission(rt):
    c = rt.client()
    c.connect()
    daemon = c.pid
    with pytest.raises(JobFailed, match="threw: test.throwing_verifier refuses everything") as e:
        c.call("test.throwing_verifier", b"x")
    assert e.value.status == w.JobStatus.BadPayload
    assert c.call("test.echo", b"y").payload == b"y" and c.pid == daemon and alive(daemon)


def test_a_diagnostic_holding_nul_is_kept_whole(rt):
    c = rt.client()
    [m] = c.measure([Math("\\\x00 x")])
    assert not m.ok and "\x00" in m.message, repr(m.message)
    [again] = c.measure([Math("\\\x00 x")])  # from the cache entry
    assert again.message == m.message


def test_the_daemon_refuses_a_runtime_directory_that_is_not_private(rt):
    wide = rt.dir / "wide"
    wide.mkdir()
    wide.chmod(0o755)
    out = subprocess.run([str(DAEMON), "--socket", str(wide / "d.sock")], capture_output=True, text=True,
                         timeout=WAIT)
    assert out.returncode == 1 and "mode 755" in out.stderr, out.stderr
    assert not (wide / "d.sock").exists()
    with pytest.raises(DaemonError, match="has mode 755; it must be 700"):
        rt.client(sock=wide / "d.sock").stop(wait=1.0)


def descriptor_target(pid: int, fd: int) -> str:
    if sys.platform == "linux":
        return os.readlink(f"/proc/{pid}/fd/{fd}")
    out = subprocess.run(["lsof", "-a", "-p", str(pid), "-d", str(fd), "-Fn"], capture_output=True, text=True,
                         timeout=WAIT).stdout
    return next((line[1:] for line in out.splitlines() if line.startswith("n")), "")


def test_a_daemon_started_with_stdin_closed_holds_dev_null_there(rt):
    # `palladiond --detach` run with a standard descriptor closed still starts the daemon,
    # which always holds 0, 1 and 2: /dev/null stands in for the closed one.
    r, wfd = os.pipe()
    try:
        with open(rt.log, "ab") as log:
            out = subprocess.run(["/bin/sh", "-c", 'exec "$@" <&-', "sh", str(DAEMON), "--socket", str(rt.socket),
                                  "--detach", "--ready-fd", str(wfd), "--test-jobs", "--idle-exit", "900"],
                                 stdout=log, stderr=log, pass_fds=(wfd,), timeout=WAIT)
        os.close(wfd)
        assert out.returncode == 0, rt.log.read_text(errors="replace")
        line = b""
        while select.select([r], [], [], WAIT)[0] and (chunk := os.read(r, 64)):
            line += chunk
    finally:
        os.close(r)
    m = re.fullmatch(rb"ready (\d+) idle-exit 900 --idle-exit\n", line)
    assert m, (line, rt.log.read_text(errors="replace"))
    pid = int(m.group(1))
    assert descriptor_target(pid, 0) == "/dev/null"
    c = rt.client()
    assert c.call("test.echo", b"x").payload == b"x" and c.pid == pid and not c.started


CLIENT_WITH_CLOSED = r"""
import os, sys
from pathlib import Path
from palladion.client import Client, Roots
closed, said, daemon, sock, start_timeout, *args = sys.argv[1:]
for fd in map(int, closed.split(",")):
    os.close(fd)
c = Client(roots=Roots(), daemon=Path(daemon), socket=Path(sock), daemon_args=tuple(args),
           start_timeout=float(start_timeout), report=lambda line: None)
try:
    c.connect()
    Path(said).write_text(f"connected {c.pid}")
except Exception as e:
    Path(said).write_text(f"gave up: {type(e).__name__}: {e}")
"""


def client_with_closed(rt, closed: str, start_timeout: float, *args: str) -> str:
    """A client process whose descriptors `closed` (say "0,1,2") are closed before it
    starts a daemon; what it says."""
    said = rt.dir / "said"
    subprocess.run([sys.executable, "-c", CLIENT_WITH_CLOSED, closed, str(said), str(DAEMON), str(rt.socket),
                    str(start_timeout), "--test-jobs", "--idle-exit", "900", *args], timeout=WAIT, check=True)
    return said.read_text()


def lock_is_free(path: Path) -> bool:
    fd = os.open(path, os.O_WRONLY)
    try:
        fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
        return True
    except BlockingIOError:
        return False
    finally:
        os.close(fd)


def test_a_start_lock_opened_where_stdin_was_still_passes_to_the_daemon(rt):
    # With stdin closed the lock file would open as descriptor 0, which the starter's own
    # stdin replaces. The client gives up while its daemon is still starting (it listens
    # only when the test ends it, far past the client's wait); the daemon must hold the
    # lock, so that a next client waits for it instead of starting a second daemon.
    said = client_with_closed(rt, "0", 5.0, "--test-delay-listen", "600")
    assert said.startswith("gave up: "), said
    waiting = re.compile(r"palladiond\[(\d+)\]: waiting 600 s before it listens")
    # The daemon names itself in its log before its wait; the client may have given up
    # before the daemon was spawned at all.
    wait_for(lambda: rt.log.exists() and waiting.search(rt.log.read_text(errors="replace")), "the daemon's pid")
    daemons = waiting.findall(rt.log.read_text(errors="replace"))
    assert len(daemons) == 1, daemons
    pid = int(daemons[0])
    lock = rt.socket.with_name(rt.socket.name + ".lock")
    try:
        assert not lock_is_free(lock), "the client gave up and the starting daemon does not hold the start lock"
    finally:
        end(pid)
        wait_dead(pid)
    # The daemon was what held it (its starter, which held the same lock, exits on its own
    # once the daemon is spawned).
    wait_for(lambda: lock_is_free(lock), "the start lock to be free once the daemon is gone")


def test_a_client_with_its_standard_descriptors_closed_starts_its_daemon(rt):
    # With 0, 1 and 2 closed the start lock and the ready pipe would sit where the
    # starter's stdin, stdout and stderr go.
    said = client_with_closed(rt, "0,1,2", WAIT)
    assert said.startswith("connected "), said
    assert rt.daemon_pids() == {int(said.split()[1])}


@pytest.mark.skipif(sys.platform != "darwin", reason="XPC is macOS's")
def test_a_started_daemon_can_reach_xpc_services(rt):
    # A daemon started by a client (--detach) is a process exec'd from its image, not
    # forked from the starter's: it reaches Metal's compiler service over XPC.
    c = rt.client()
    assert c.call("test.xpc").payload == b"reached"
    assert c.started == [c.pid]


# --------------------------------------------------------------------------- replay


def test_a_replayable_job_whose_daemon_dies_runs_once_more_and_says_so(rt):
    c = rt.client()
    release = rt.dir / "release"
    marker = rt.dir / "release.started"
    out: list = []
    t = threading.Thread(daemon=True, target=lambda: out.append(c.call("test.hold", str(release).encode(), deadline=WAIT)))
    t.start()
    wait_for(marker.exists, "the job to start")
    victim = c.pid
    marker.unlink()
    os.kill(victim, signal.SIGKILL)
    wait_for(marker.exists, "the job to run again")
    release.touch()
    t.join(WAIT)
    assert out and c.pid != victim and c.started == [victim, c.pid]
    assert any(f"palladiond pid {victim} went away while running job test.hold, which may have executed; the job "
               "is replayable, so running it again" in e for e in c.events), c.events
    assert not kills(c.events)


def test_a_job_that_loses_a_second_daemon_is_not_run_a_third_time(rt):
    c = rt.client()
    release = rt.dir / "release"
    marker = rt.dir / "release.started"
    out: list = []

    def run():
        try:
            c.call("test.hold", str(release).encode(), deadline=WAIT)
        except DaemonDied as e:
            out.append(e)

    t = threading.Thread(daemon=True, target=run)
    t.start()
    victims = []
    for end in ("[gpu][metal] the machine is short of memory: x\n[gpu][metal] watchdog: y", "[gpu] device lost: vulkan x (y/-4)"):
        wait_for(marker.exists, "the job to start")
        marker.unlink()
        victims.append(c.pid)
        with open(c._log_path(), "a") as log:
            log.write(f"palladiond: drawing with the package's shaders Grade, Paper\n{end}\n")
        os.kill(victims[-1], signal.SIGKILL)
        wait_for(lambda: c.pid != victims[-1] or not t.is_alive(), "the client to see the daemon gone")
    t.join(WAIT)
    assert out, "the second death was replayed"
    gone = "; it lost the GPU while it drew with the shaders Grade, Paper ([gpu] device lost: vulkan x (y/-4))"
    still = "; its work on the GPU stood still while it drew with the shaders Grade, Paper ([gpu][metal] the machine is short of memory: x [gpu][metal] watchdog: y)"
    assert gone in str(out[0]) and any(e.endswith(still) for e in c.events), (out, c.events)
    assert f"palladiond pid {victims[1]} went away while running job test.hold" in str(out[0])
    assert f"palladiond pid {victims[0]} went away running" in str(out[0])
    assert not marker.exists()  # not run a third time
    assert alive(c.pid) and c.pid not in victims


def test_a_job_that_is_not_replayable_is_not_run_again(rt):
    c = rt.client()
    release = rt.dir / "release"
    marker = rt.dir / "release.started"
    out: list = []

    def run():
        try:
            c.call("test.hold_once", str(release).encode(), deadline=WAIT)
        except DaemonDied as e:
            out.append(e)

    t = threading.Thread(daemon=True, target=run)
    t.start()
    wait_for(marker.exists, "the job to start")
    marker.unlink()
    victim = c.pid
    os.kill(victim, signal.SIGKILL)
    t.join(WAIT)
    assert out and "not run again: the job is not replayable" in str(out[0])
    assert not marker.exists() and alive(c.pid) and c.pid != victim


def test_a_job_runs_only_once_its_started_is_on_the_socket(rt):
    # A client that has not read a long answer leaves no room on its socket for the
    # next job's Started: that job is admitted but does not run until the client reads,
    # and never runs if the client goes away first.
    c = rt.client()
    c.connect()
    big = bytes(32 << 20)

    def read_frames(s: socket.socket, until) -> list:
        seen, sizes = [], []
        while not seen or not until(seen[-1]):
            length, kind = protocol.check_header(read_exact(s, 8), (protocol.RESOURCE, sizes[0]) if sizes else None)
            body = read_exact(s, length)
            if kind == protocol.RESOURCE:
                seen.append(sizes.pop(0))
                continue
            seen.append(protocol.parse(body))
            if isinstance(seen[-1], protocol.Result):
                sizes = list(seen[-1].resources)
        return seen

    def blocked(release: Path) -> tuple[socket.socket, threading.Thread, list]:
        s = raw_connect(rt)
        s.sendall(hello_frame())
        assert isinstance(read_message(s), protocol.Welcome)
        s.sendall(protocol.submit(1, "test.echo", {}, b"", [len(big)]) + protocol.frame(protocol.RESOURCE, big))
        # The barrier: the first Result's envelope is read and its resource left unread.
        assert isinstance(read_frames(s, lambda m: isinstance(m, protocol.Result))[-1], protocol.Result)
        s.sendall(protocol.submit(2, "test.hold", {}, str(release).encode(), []))
        # Another client's job queued behind job 2 shows the daemon has job 2; nothing
        # but job 2's unwritten Started keeps it from running now.
        while True:
            queued, aheads = threading.Event(), []
            c.progress = lambda what, ahead: (aheads.append(ahead), queued.set()) if what == "queued" else None
            t, out = in_thread(c.call, "test.echo", b"c", deadline=WAIT)
            assert queued.wait(WAIT)
            if aheads[0] >= 1:
                break
            t.join(WAIT)  # it went ahead of job 2: queue another
        time.sleep(0.5)  # a job that began would have made its marker by now
        assert not release.with_name(release.name + ".started").exists(), "the job ran before its Started was out"
        assert t.is_alive()
        return s, t, out

    dropped = rt.dir / "dropped"
    s, t, out = blocked(dropped)
    s.close()
    t.join(WAIT)
    assert out and out[0].payload == b"c"  # the queue moved on without job 2 ...
    assert not (rt.dir / "dropped.started").exists()  # ... which never ran

    release = rt.dir / "release"
    s, t, out = blocked(release)
    assert protocol.check_header(read_exact(s, 8), (protocol.RESOURCE, len(big)))[0] == len(big)
    assert read_exact(s, len(big)) == big  # the first Result's resource ...
    read_frames(s, lambda m: m == protocol.Started(2))  # ... then job 2's Queued and Started
    wait_for(lambda: (rt.dir / "release.started").exists(), "the job to run once its Started was read")
    release.touch()
    assert isinstance(read_message(s), protocol.Result)
    t.join(WAIT)
    assert out and out[0].payload == b"c"
    s.close()


def test_a_queued_job_whose_daemon_dies_is_sent_again_whatever_its_kind(rt):
    # A job lost before its Started ran nothing (the daemon runs a job only once its
    # Started is written), so even one that is not replayable is sent again.
    holder, b = rt.client(rt.roots("h"), replay=False), rt.client(rt.roots("b"))
    first, second = rt.dir / "first", rt.dir / "second"
    th, held = in_thread(holder.call, "test.hold", str(first).encode())
    wait_for(lambda: (rt.dir / "first.started").exists(), "the holder's job to start")
    victim = holder.pid
    queued = threading.Event()
    b.progress = lambda what, ahead: queued.set() if what == "queued" else None
    out: list = []
    tb = threading.Thread(daemon=True, target=lambda: out.append(b.call("test.hold_once", str(second).encode(), deadline=WAIT)))
    tb.start()
    assert queued.wait(WAIT)
    assert not (rt.dir / "second.started").exists()
    os.kill(victim, signal.SIGKILL)
    wait_for(lambda: (rt.dir / "second.started").exists(), "B's job to run on the next daemon")
    second.touch()
    tb.join(WAIT)
    th.join(WAIT)
    assert isinstance(held[0], DaemonDied)
    assert out and b.pid != victim
    assert any(f"palladiond pid {victim} went away while job test.hold_once was queued; it never started, so "
               "sending it again" in e for e in b.events), b.events


def test_a_shutdown_that_loses_its_daemon_has_what_it_asked_for(rt):
    holder, b = rt.client(rt.roots("h"), replay=False), rt.client(rt.roots("b"))
    release = rt.dir / "release"
    th, held = in_thread(holder.call, "test.hold", str(release).encode())
    wait_for(lambda: (rt.dir / "release.started").exists(), "the holder's job to start")
    victim = holder.pid
    queued = threading.Event()
    b.progress = lambda what, ahead: queued.set() if what == "queued" else None
    tb, out = in_thread(b.shutdown)
    assert queued.wait(WAIT)
    os.kill(victim, signal.SIGKILL)
    tb.join(WAIT)
    th.join(WAIT)
    assert isinstance(held[0], DaemonDied)
    assert out == [None] and not b.started and b._sock is None
    assert any(f"palladiond pid {victim} went away while job shutdown was queued: it is down, as asked" in e
               for e in b.events), b.events


# ------------------------------------------------------------------ dead daemon, races

RACER = r"""
import json, os, sys, time
from pathlib import Path
from palladion.client import Client
d = Path(sys.argv[1])
events = []
c = Client(daemon=Path(os.environ["PALLADION_DAEMON"]), socket=Path(sys.argv[2]),
           daemon_args=("--test-jobs", "--idle-exit", "900"), report=events.append)
probe = c._try_connect


def first_probe():
    # connect()'s own first look: it must find no daemon, and both clients wait here
    # until both have, so both go on to start one.
    global probe
    c._try_connect = probe
    assert probe() is None, "the daemon was not dead when this client looked"
    (d / ("ready-" + sys.argv[3])).touch()
    while not (d / "go").exists():
        time.sleep(0.001)
    return None


c._try_connect = first_probe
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
    c = rt.client(roots, replay=False)  # the cache a kill leaves, not what a replay adds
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

        t = threading.Thread(daemon=True, target=run)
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
    c = rt.client(roots, replay=False)  # the cache a kill leaves, not what a replay adds
    base = [Math(rf"x_{{{i}}} + w") for i in range(10)]
    base_values = c.measure(base, deadline=WAIT)
    measured = list(base)  # everything the cache root has been asked for
    for skip in (0, 70):  # the first store, and one in the second library chunk of 64
        kept = typeset_entries(roots)
        items = [Math(rf"\sum_{{k={skip}}}^{{{i}}} z_{{{i}}}") for i in range(100)]
        marker = rt.dir / f"paused-{skip}"
        c.call("test.pause_store", f"{stage} {skip} {marker}".encode())
        started = threading.Event()
        c.progress = lambda what, ahead: started.set() if what == "started" else None
        out: list = []

        def run():
            try:
                out.append(c.measure(items, deadline=WAIT))
            except DaemonDied as e:
                out.append(e)

        t = threading.Thread(daemon=True, target=run)
        t.start()
        assert started.wait(WAIT), "the measure job did not start"
        wait_for(marker.exists, "the store to stop at its stage")
        c.progress = None
        entry = Path(marker.read_text().strip())
        victim = c.pid
        os.kill(victim, signal.SIGKILL)
        t.join(WAIT)
        assert isinstance(out[0], DaemonDied), out
        wait_dead(victim)

        entries = typeset_entries(roots)  # every one whole, under its own key
        assert all(entries.get(k) == v for k, v in kept.items()), "an earlier entry changed or vanished"
        new = set(entries) - set(kept)
        assert len(new) == skip + (stage == 2), (len(new), skip, stage)
        assert (entry.name in entries) == (stage == 2)
        temporaries = [p for p in entry.parent.iterdir() if p.name.startswith(f".{entry.name}.")]
        assert len(temporaries) == (stage == 1)
        # Every entry the kill left holds the bytes a daemon with an empty cache stores.
        measured += items
        fresh_roots = Roots(cache=rt.dir / f"fresh-{stage}-{skip}")
        fresh = rt.client(fresh_roots)
        assert fresh.measure(measured, deadline=WAIT)[:len(base)] == base_values
        fresh_entries = typeset_entries(fresh_roots)
        assert {k: fresh_entries.get(k) for k in entries} == entries
        # The next jobs are served, with those values.
        assert c.measure(items, deadline=WAIT) == fresh.measure(items, deadline=WAIT)
        assert c.measure(base, deadline=WAIT) == base_values


# --------------------------------------------------------------------- malformed frames


def read_exact(s: socket.socket, n: int) -> bytes:
    data = bytearray()
    while len(data) < n:
        chunk = s.recv(min(n - len(data), 1 << 20))
        assert chunk, "the daemon closed the connection"
        data += chunk
    return bytes(data)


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


PREDECESSOR_PROTOCOL = "2d3fa6d745aa92912f4f01fe96870b8cbb2533537e8b8d496e59d04c98e0fc78"  # before layout_boxes


def hello_speaking(build_id: str, proto: str) -> bytes:
    """A Hello as a client of another protocol sends it."""
    b = flatbuffers.Builder(256)
    bid, p, who = b.CreateString(build_id), b.CreateString(proto), b.CreateString("raw test, another protocol")
    w.HelloStart(b)
    w.HelloAddBuildId(b, bid)
    w.HelloAddProtocol(b, p)
    w.HelloAddClient(b, who)
    return protocol._message(b, w.Body.Hello, w.HelloEnd(b))


@pytest.mark.parametrize("client, build", [("predecessor", "same"), ("predecessor", "other"),
                                           ("unknown", "same"), ("unknown", "other")])
def test_a_client_of_another_protocol_is_refused_and_told_which_side_is_older(rt, client, build):
    # A client of another protocol is refused at Hello, before any job, with a reason that says
    # what to do: the known predecessor is named the older side; of any other id, ids being
    # unordered hashes, the daemon says it cannot tell. The daemon keeps serving.
    mine = protocol.protocol_id()
    if client == "predecessor" and mine == PREDECESSOR_PROTOCOL:
        pytest.skip("this daemon is itself of the predecessor protocol (the tree before layout_boxes)")
    theirs = PREDECESSOR_PROTOCOL if client == "predecessor" else "c" * 64
    c = rt.client()
    c.connect()
    daemon = c.pid
    s = raw_connect(rt)
    s.sendall(hello_speaking(c.build_id if build == "same" else "f" * 64, theirs)
              + submit_frame())  # a job sent at once never starts
    refused = read_message(s)
    assert isinstance(refused, protocol.Refused), refused
    assert refused.protocol == mine and refused.build_id == c.build_id
    said = refused.reason
    assert theirs in said and mine in said, said
    if client == "predecessor":
        assert "client is the older side" in said and "before layout_boxes" in said, said
        assert "cannot tell" not in said, said
    else:
        assert "cannot tell which side is older" in said and "older side" not in said, said
    assert "restart the daemon from that build" in said, said
    assert ("expects build ffff" in said) == (build == "other"), said
    assert read_message(s) is None  # and the connection is closed
    s.close()
    assert c.measure([Math("x")])[0].ok and c.pid == daemon and alive(daemon)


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


# ----------------------------------------------------------------- the idle limit

IDLE_VAR = "PALLADION_DAEMON_IDLE_EXIT"


def started_by_client(rt, monkeypatch, value: str | None, *args: str) -> tuple[Client, str]:
    """A daemon started as a scene's `run` starts one: by a client that finds none, here passing
    no --idle-exit unless `args` does, with $PALLADION_DAEMON_IDLE_EXIT `value` (None: unset)."""
    if value is None:
        monkeypatch.delenv(IDLE_VAR, raising=False)
    else:
        monkeypatch.setenv(IDLE_VAR, value)
    events: list[str] = []
    c = Client(roots=rt.roots("idle"), daemon=DAEMON, socket=rt.socket, daemon_args=("--test-jobs", *args),
               report=events.append).connect()
    [line] = [e for e in events if "started palladiond pid" in e]
    return c, line


def test_the_idle_limit_is_the_machines_variable_when_no_flag_names_one(rt, monkeypatch):
    """Started by the client `palladion.run` makes (`Runner.connect`, the daemon's default
    arguments, its default socket in the runtime directory), the daemon's limit is the
    variable's, and it is in force: unused, it ends itself. (A daemon's idle clock runs from its
    start until a first job; on a loaded host a one-second daemon may end before the client's
    handshake, and the client starts another, which says the same.)"""
    from palladion.runner import Runner

    monkeypatch.setenv(IDLE_VAR, "1")
    monkeypatch.setenv("PALLADION_DAEMON", str(DAEMON))
    monkeypatch.setenv("PALLADION_RUNTIME_DIR", str(rt.dir))
    (rt.dir / "scene").mkdir()
    runner = Runner(out=rt.dir / "scene" / "out", stem="scene", project=rt.dir / "scene")
    c = runner.connect()
    assert c.socket == rt.socket
    lines = runner.report["client"]
    assert lines and all(line.endswith(", idle exit 1 s (PALLADION_DAEMON_IDLE_EXIT)") for line in lines), lines
    c.close()
    pids = rt.daemon_pids()
    assert pids
    for pid in pids:
        wait_dead(pid)
        assert f"palladiond[{pid}]: exiting on the idle limit" in rt.log.read_text(errors="replace")


@pytest.mark.parametrize("value, args, want", [
    ("1", ("--idle-exit", "900"), ", idle exit 900 s (--idle-exit)"),  # the flag wins
    ("0", (), ", idle exit never (PALLADION_DAEMON_IDLE_EXIT)"),
    ("", (), ", idle exit 3600 s (default)"),  # empty is unset
    (None, (), ", idle exit 3600 s (default)"),
], ids=["flag", "never", "empty", "unset"])
def test_the_start_line_names_the_limit_in_force_and_its_source(rt, monkeypatch, value, args, want):
    c, line = started_by_client(rt, monkeypatch, value, *args)
    assert line.endswith(want), line
    c.stop()


def test_the_frame_loop_alone_has_a_daemon_of_its_own(rt, monkeypatch):
    """One build and one runtime directory: $PALLADION_FRAME_PATH=loop has a daemon of its own, every other value shares
    one, and each says in its log which it is."""
    monkeypatch.setenv("PALLADION_RUNTIME_DIR", str(rt.dir))
    clients = {}
    for path in ("", "present", "loop"):
        monkeypatch.setenv("PALLADION_FRAME_PATH", path)
        c = clients[path] = Client(roots=rt.roots(path or "unset"), daemon=DAEMON, daemon_args=("--test-jobs",), report=lambda _: None)
        c.connect()
        assert c.socket.name == f"palladiond-{'loop-' if path == 'loop' else ''}{c.build_id[:32]}.sock"
        log = c.socket.with_name(c.socket.name + ".log").read_text(errors="replace")
        [line] = [x for x in log.splitlines() if f"palladiond[{c.pid}]: serving build {c.build_id} at {c.socket}, " in x]
        assert line.endswith(f", frame path {path if path == 'loop' else 'each request\'s'}"), line
    assert clients["present"].pid == clients[""].pid != clients["loop"].pid
    monkeypatch.setenv("PALLADION_FRAME_PATH", "fast")
    with pytest.raises(DaemonError, match="PALLADION_FRAME_PATH=fast names no renderer"):
        Client(roots=rt.roots("other"), daemon=DAEMON)
    with pytest.raises(DaemonError, match="PALLADION_FRAME_PATH=fast names no renderer.*the daemon was not started"):
        Client(roots=rt.roots("other"), daemon=DAEMON, socket=rt.dir / "other.sock", report=lambda _: None).connect()
    for c in clients.values():
        c.stop()


@pytest.mark.parametrize("value", ["5m", "-1", " 300", "1e3", "9999999999", "7" * 5000])
def test_a_variable_that_is_not_whole_seconds_refuses_the_start(rt, monkeypatch, value):
    """A mistyped limit must not leave the hour's default in force unnoticed; however long the
    value, the error the client shows (the log's tail) names the variable."""
    with pytest.raises(DaemonError) as e:
        started_by_client(rt, monkeypatch, value)
    shown = value if len(value) <= 40 else value[:40] + "..."
    assert f"{IDLE_VAR}={shown} is not a whole number of seconds" in str(e.value), str(e.value)
    assert not rt.daemon_pids()
    # The build id is still read (a client asks it before it starts anything).
    assert re.fullmatch(r"[0-9a-f]{64}", build_id_of(DAEMON))
