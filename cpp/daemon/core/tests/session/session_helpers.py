"""Helpers of the bake session's tests (C3; contract Y8 as amended for the Python stepped bake).

The daemon here is pld-session-testd: palladiond with the fake daemon-side driver linked in
(`test.session`, `test.stall_loop`; cpp/daemon/core/tests/session_jobs.cpp states its script).
The fake builders are the real client with a handler (`Runtime.client(...).call(...,
on_call=...)`), and `Raw`, a peer that speaks frames byte by byte for the turns a well-behaved
client never sends. `FakeDaemon` plays the daemon in a process of its own for the client's
tests that need a daemon misbehaving (a process of its own, because the client's kill goes to
the pid the kernel names for its connection).
"""

from __future__ import annotations

import functools
import os
import re
import select
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

from palladion.client import Roots, build_id_of, protocol, socket_path
from palladion.client.client import Client

DAEMON = Path(os.environ["PALLADION_DAEMON"]).resolve()


@functools.cache
def daemon_build_id() -> str:
    """DAEMON's build id, hashed once per process. Hashing a sanitizer build of the daemon can
    take a second on a loaded runner; done inside a timed window (between a Raw's connect and its
    Hello, which the daemon's idle limit does not count as activity) it fails the test."""
    return build_id_of(DAEMON)


WAIT = 120.0
TEST_JOBS = ("--idle-exit", "900")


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
    try:
        os.kill(pid, signal.SIGKILL)
    except ProcessLookupError:
        pass


def in_thread(fn, *args, **kwargs) -> tuple[threading.Thread, list]:
    out: list = []

    def run():
        try:
            out.append(fn(*args, **kwargs))
        except BaseException as e:  # noqa: BLE001 - the test inspects it
            out.append(e)

    t = threading.Thread(target=run, daemon=True)
    t.start()
    return t, out


def script(*lines: str) -> bytes:
    return "\n".join(lines).encode()


def writes(data: bytes = b"") -> bytes:
    return b"W" + data


def rebuild(moves: bytes) -> bytes:
    return b"R" + moves


def transcript(reply_payload: bytes) -> list[str]:
    return reply_payload.decode().splitlines()


class Runtime:
    """A private directory for the daemon's socket and log, the scripts' files and roots."""

    def __init__(self, directory: Path):
        self.dir = directory
        self.socket = socket_path(daemon_build_id(), directory)
        self.log = self.socket.with_name(self.socket.name + ".log")

    def path(self, name: str) -> str:
        return str(self.dir / name)

    def client(self, *, idle_exit: str = "900", **kwargs) -> Client:
        (self.dir / "project").mkdir(exist_ok=True)
        events: list[str] = []
        c = Client(roots=Roots(project=self.dir / "project", cache=self.dir / "project" / "cache"), daemon=DAEMON,
                   socket=self.socket, daemon_args=("--test-jobs", "--idle-exit", idle_exit), report=events.append, **kwargs)
        c.events = events
        return c

    def daemon_pids(self) -> set[int]:
        pids = set()
        for log in self.dir.rglob("*.log"):
            pids |= {int(p) for p in re.findall(r"palladiond\[(\d+)\]: serving", log.read_text(errors="replace"))}
        return pids

    def log_text(self) -> str:
        return self.log.read_text(errors="replace") if self.log.exists() else ""

    def started_daemon(self) -> int:
        """Starts the daemon (through a client) and returns its pid."""
        c = self.client()
        c.connect()
        pid = c.pid
        c.close()
        return pid


def make_runtime():
    directory = Path(tempfile.mkdtemp(prefix="pld-s-", dir="/tmp"))
    return Runtime(directory)


def finish_runtime(runtime: Runtime) -> None:
    for pid in runtime.daemon_pids():
        end(pid)
    reports = []
    for log in runtime.dir.rglob("*.log"):
        text = log.read_text(errors="replace")
        if re.search(r"AddressSanitizer|LeakSanitizer|UndefinedBehaviorSanitizer|runtime error:", text):
            reports.append(text[-4000:])
    shutil.rmtree(runtime.dir, ignore_errors=True)
    assert not reports, "a daemon's log holds a sanitizer report:\n" + "\n".join(reports)


class Raw:
    """A builder that speaks frames itself: Hello, then Submits and Turns of its choosing."""

    def __init__(self, rt: Runtime, path: Path | None = None):
        # Built before connecting, so that the Hello follows the connect at once.
        hello = protocol.hello(daemon_build_id(), "session test raw builder")
        self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.sock.connect(str(path or rt.socket))
        self.buf = bytearray()
        self.send(hello)
        assert isinstance(self.recv(), protocol.Welcome)

    def send(self, data: bytes) -> None:
        self.sock.sendall(data)

    def submit(self, request: int, job: str, payload: bytes) -> None:
        self.send(protocol.submit(request, job, {}, payload, []))

    def frame(self, timeout: float = WAIT) -> bytes | None:
        """A whole frame's body, or None at the end of the stream."""
        end_at = time.monotonic() + timeout
        while True:
            if len(self.buf) >= 8:
                length, _ = protocol.check_header(bytes(self.buf[:8]))
                if len(self.buf) >= 8 + length:
                    body = bytes(self.buf[8:8 + length])
                    del self.buf[:8 + length]
                    return body
            left = end_at - time.monotonic()
            if left <= 0 or not select.select([self.sock], [], [], left)[0]:
                raise AssertionError(f"no whole frame within {timeout} s (buffered {len(self.buf)} bytes)")
            try:
                chunk = self.sock.recv(1 << 20)
            except ConnectionResetError:
                chunk = b""
            if not chunk:
                if self.buf:
                    raise AssertionError(f"the stream ended mid-frame ({len(self.buf)} bytes)")
                return None
            self.buf += chunk

    def take(self, n: int, timeout: float = WAIT) -> bytes:
        """The next `n` bytes of the stream, read with as few reads as gets them (each of at
        most 64 KiB), left in the buffer."""
        end_at = time.monotonic() + timeout
        while len(self.buf) < n:
            left = end_at - time.monotonic()
            if left <= 0 or not select.select([self.sock], [], [], left)[0]:
                raise AssertionError(f"{n} bytes did not arrive within {timeout} s (have {len(self.buf)})")
            chunk = self.sock.recv(1 << 16)
            if not chunk:
                raise AssertionError(f"the stream ended after {len(self.buf)} of {n} bytes")
            self.buf += chunk
        return bytes(self.buf[:n])

    def recv(self, timeout: float = WAIT):
        body = self.frame(timeout)
        return None if body is None else protocol.parse(body)

    def until(self, kind, timeout: float = WAIT):
        """The next message of `kind`, skipping Queued and Started."""
        while True:
            m = self.recv(timeout)
            if isinstance(m, kind):
                return m
            assert isinstance(m, (protocol.Queued, protocol.Started)), f"{m!r} where {kind.__name__} was due"

    def silent(self, seconds: float) -> bool:
        """True when nothing arrives for `seconds`."""
        return not self.buf and not select.select([self.sock], [], [], seconds)[0]

    def eof(self, timeout: float = WAIT) -> None:
        """Reads until the daemon closes the connection, dropping what it sent."""
        end_at = time.monotonic() + timeout
        while True:
            left = end_at - time.monotonic()
            if left <= 0 or not select.select([self.sock], [], [], left)[0]:
                raise AssertionError(f"the connection stayed open {timeout} s")
            try:
                if not self.sock.recv(1 << 20):
                    return
            except ConnectionResetError:
                return

    def close(self) -> None:
        self.sock.close()


def answer(request: int, call: protocol.Call | protocol.Value, payload: bytes, call_number: int | None = None) -> bytes:
    """The answer turn to `call`, echoing the grant of `call` (the Call, or the last Value)."""
    return protocol.turn(request, call_number if call_number is not None else call.call, call.grant, payload)


def query(request: int, call: protocol.Call | protocol.Value, index: int, read: bytes, state: str,
          call_number: int | None = None) -> bytes:
    return protocol.turn(request, call_number if call_number is not None else call.call, call.grant, b"",
                         (index, read, state))


def package_is_whole(data: bytes, size: int) -> bool:
    """Whether `data` is a whole publication of the fake driver (session_jobs.cpp, package()):
    `size` bytes whose every byte follows from the first eight."""
    if len(data) != size or size < 8:
        return False
    h = [data[i] ^ ((i * 131) & 0xFF) for i in range(8)]
    return all(data[i] == (h[i % 8] ^ ((i * 131) & 0xFF)) for i in range(size))


# A daemon played by a process of its own: it greets, takes one Submit, sends Queued and
# Started and then what `mode` says. argv: socket path, build id, mode.
FAKE = r'''
import os, socket, struct, sys, time
sys.path.insert(0, os.environ["PYTHONPATH"].split(os.pathsep)[0])
import flatbuffers
from palladion.client import protocol
from palladion.client import wire_fb as w

path, build_id, mode = sys.argv[1], sys.argv[2], sys.argv[3]

def read_frame(conn):
    data = b""
    while len(data) < 8:
        chunk = conn.recv(8 - len(data))
        if not chunk:
            return None
        data += chunk
    n = struct.unpack_from("<I", data)[0]
    body = b""
    while len(body) < n:
        chunk = conn.recv(n - len(body))
        if not chunk:
            return None
        body += chunk
    return body

def msg(kind, build):
    b = flatbuffers.Builder(256)
    return protocol._message(b, getattr(w.Body, kind), build(b))

def welcome(b):
    bid, proto = b.CreateString(build_id), b.CreateString(protocol.protocol_id())
    w.WelcomeStart(b); w.WelcomeAddBuildId(b, bid); w.WelcomeAddProtocol(b, proto); w.WelcomeAddPid(b, os.getpid())
    return w.WelcomeEnd(b)

def queued(b):
    w.QueuedStart(b); w.QueuedAddRequest(b, 1); return w.QueuedEnd(b)

def started(b):
    w.StartedStart(b); w.StartedAddRequest(b, 1); return w.StartedEnd(b)

def call(b, payload=b"step", grant=77):
    p = b.CreateByteVector(payload)
    w.CallStart(b); w.CallAddRequest(b, 1); w.CallAddCall(b, 1); w.CallAddGrant(b, grant); w.CallAddPayload(b, p)
    return w.CallEnd(b)

def value(b, read, state, grant=78):
    r, s, p = b.CreateByteVector(read), b.CreateString(state), b.CreateByteVector(b"v")
    w.ValueStart(b); w.ValueAddRequest(b, 1); w.ValueAddCall(b, 1); w.ValueAddIndex(b, 0); w.ValueAddRead(b, r)
    w.ValueAddState(b, s); w.ValueAddGrant(b, grant); w.ValueAddPayload(b, p)
    return w.ValueEnd(b)

def result(b):
    p = b.CreateByteVector(b"done")
    w.ResultStart(b); w.ResultAddRequest(b, 1); w.ResultAddStatus(b, 0); w.ResultAddPayload(b, p)
    return w.ResultEnd(b)

server = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
server.bind(path)
server.listen(8)
print("ready", flush=True)
conn = server.accept()[0]
read_frame(conn)  # Hello
conn.sendall(msg("Welcome", welcome))
read_frame(conn)  # Submit
conn.sendall(msg("Queued", queued) + msg("Started", started) + msg("Call", call))
if mode == "partial-then-silent":  # takes the answer, then half a Result, and nothing more
    read_frame(conn)
    r = msg("Result", result)
    conn.sendall(r[: len(r) // 2])
    print("half", flush=True)
    time.sleep(3600)
if mode == "wrong-state":  # answers the query with another state
    turn = read_frame(conn)
    conn.sendall(msg("Value", lambda b: value(b, b"r1", "other")))
    read_frame(conn)
    time.sleep(3600)
if mode == "close-at-query":  # takes the query, and goes away before its value
    read_frame(conn)
    print("query", flush=True)
    conn.close()
    time.sleep(3600)
if mode == "deaf":  # reads nothing more
    print("deaf", flush=True)
    time.sleep(3600)
'''


class FakeDaemon:
    def __init__(self, rt: Runtime, mode: str):
        self.path = rt.dir / f"fake-{mode}.sock"
        env = dict(os.environ)
        self.proc = subprocess.Popen([sys.executable, "-c", FAKE, str(self.path), daemon_build_id(), mode],
                                     stdout=subprocess.PIPE, text=True, env=env)
        assert self.line() == "ready"

    def line(self, timeout: float = WAIT) -> str:
        fd, line, end_at = self.proc.stdout.fileno(), b"", time.monotonic() + timeout
        while not line.endswith(b"\n"):
            left = end_at - time.monotonic()
            if left <= 0 or not select.select([fd], [], [], left)[0]:
                raise AssertionError(f"the fake daemon wrote no whole line within {timeout} s (so far {line!r})")
            chunk = os.read(fd, 1)
            if not chunk:
                break
            line += chunk
        return line.decode().strip()

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.proc.kill()
        self.proc.wait()
        self.proc.stdout.close()
