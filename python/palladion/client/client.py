"""The Python client of palladiond (C1 FD14, contract Y8; owner K3).

One `Client` talks to the daemon of one build. It finds the daemon at the socket path
its build id names, starts it when nobody is listening there (under a lock beside the
socket, so that two clients never start two), refuses a daemon of another build, and
runs jobs with a deadline that counts from the moment the daemon announces the job
started. When a job it owns passes its deadline, it kills the daemon, starts a new one
and raises `DeadlineExceeded`; a client whose job is only queued never kills anything.
"""

from __future__ import annotations

import enum
import errno
import fcntl
import os
import re
import select
import signal
import socket
import subprocess
import sys
import time
from collections.abc import Callable, Iterable, Sequence
from dataclasses import dataclass, field
from pathlib import Path

import flatbuffers

from . import protocol
from . import wire_fb as w
from .protocol import ProtocolError

REPO = Path(__file__).resolve().parents[3]


class DaemonError(Exception):
    """palladiond could not be reached, started or used."""


class BuildMismatch(DaemonError):
    """The daemon at the socket is of another build, or speaks another protocol."""


class JobFailed(DaemonError):
    """The daemon answered the job with a failure."""

    def __init__(self, job: str, status: int, message: str):
        name = {v: k for k, v in vars(w.JobStatus).items() if not k.startswith("_")}.get(status, str(status))
        super().__init__(f"job {job}: {name}: {message}")
        self.job, self.status, self.message = job, status, message


class DeadlineExceeded(DaemonError):
    """The job ran past its deadline; this client killed the daemon and started another."""


class DaemonDied(DaemonError):
    """The daemon went away while running this client's job; a new one was started."""


class QueueTimeout(DaemonError):
    """The job waited in the queue past `queue_timeout`; it was withdrawn, nothing killed."""


class _Timeout(Exception):
    pass


class _Lost(Exception):
    pass


def default_daemon() -> Path:
    """$PALLADION_DAEMON, else the release build's palladiond in this source tree."""
    env = os.environ.get("PALLADION_DAEMON")
    return Path(env) if env else REPO / "build" / "release" / "bin" / "palladiond"


_build_ids: dict[tuple, str] = {}


def build_id_of(daemon: Path) -> str:
    """The engine build id of a palladiond binary: BLAKE3-256 of its bytes, which the
    binary computes (`palladiond --print-build-id`)."""
    try:
        st = daemon.stat()
    except FileNotFoundError:
        raise DaemonError(f"no palladiond at {daemon}: build it (cmake --build --preset release) "
                          "or name one with $PALLADION_DAEMON") from None
    memo = (str(daemon), st.st_dev, st.st_ino, st.st_size, st.st_mtime_ns)  # this process only
    if memo not in _build_ids:
        out = subprocess.run([str(daemon), "--print-build-id"], capture_output=True, text=True, check=False)
        build_id = out.stdout.strip()
        if out.returncode != 0 or not re.fullmatch(r"[0-9a-f]{64}", build_id):
            raise DaemonError(f"{daemon} --print-build-id failed: {out.stderr.strip() or out.stdout.strip()}")
        _build_ids[memo] = build_id
    return _build_ids[memo]


def runtime_dir() -> Path:
    """$PALLADION_RUNTIME_DIR, else /tmp/palladion-<uid>: where daemons' sockets live."""
    env = os.environ.get("PALLADION_RUNTIME_DIR")
    return Path(env) if env else Path("/tmp") / f"palladion-{os.getuid()}"


def socket_path(build_id: str, directory: Path | None = None) -> Path:
    """The socket of the daemon of `build_id` for this user (FD14): the user's runtime
    directory and the first 128 bits of the build id; the handshake checks all 256."""
    return (directory or runtime_dir()) / f"palladiond-{build_id[:32]}.sock"


@dataclass(frozen=True)
class Roots:
    """The roots a job carries (FD14). Absolute paths; None is a root not given."""

    project: Path | None = None
    cache: Path | None = None
    blobs: Path | None = None
    output: Path | None = None

    @classmethod
    def for_project(cls, project: str | os.PathLike, **others: str | os.PathLike | None) -> Roots:
        """The project root, and the cache root by FD14: $PALLADION_CACHE_DIR, else
        .palladion-cache/ at the project root."""
        project = Path(project).resolve()
        cache = Path(os.environ.get("PALLADION_CACHE_DIR") or project / ".palladion-cache").resolve()
        return cls(project=project, cache=cache, **{k: Path(v).resolve() if v else None for k, v in others.items()})

    def wire(self) -> dict[str, str]:
        out = {}
        for name in ("project", "cache", "blobs", "output"):
            value = getattr(self, name)
            if value is not None:
                if not Path(value).is_absolute():
                    raise ValueError(f"root {name} is not absolute: {value}")
                out[name] = str(value)
        return out


@dataclass(frozen=True)
class Reply:
    payload: bytes
    resources: tuple[bytes, ...] = ()


class MeasureStatus(enum.IntEnum):
    """The typesetting library's statuses (PLD_TS_* of palladion_typeset.h)."""

    OK = 0
    INVALID = 1
    CONVERT = 2
    COMPILE = 3
    LIMIT = 4
    INTERNAL = 5
    GLYPH = 6


@dataclass(frozen=True)
class Math:
    """A LaTeX math body, set in display style as Manim's MathTex."""

    source: str


@dataclass(frozen=True)
class Text:
    source: str
    font: str = ""          # a bundled family; empty is the default text family
    weight: int = 0         # CSS weight 100-900; 0 is 400
    italic: bool = False
    wrap_width: float = 0.0  # em; 0 sets the text on one line


@dataclass(frozen=True)
class Measurement:
    """An item's box in em of the 10 pt base size: width, height above and depth below
    the first baseline, and the ink bounds (x0, y0, x1, y1; y up)."""

    status: int
    message: str
    width: float
    height: float
    depth: float
    ink: tuple[float, float, float, float]

    @property
    def ok(self) -> bool:
        return self.status == MeasureStatus.OK


def encode_measure(items: Sequence[Math | Text]) -> bytes:
    b = flatbuffers.Builder(1024)
    offsets = []
    for item in items:
        if not isinstance(item, (Math, Text)):
            raise TypeError(f"measure takes Math and Text, not {type(item).__name__}")
        source = b.CreateString(item.source)
        font = b.CreateString(item.font) if isinstance(item, Text) and item.font else None
        w.MeasureItemStart(b)
        w.MeasureItemAddSource(b, source)
        if isinstance(item, Text):
            w.MeasureItemAddKind(b, w.MeasureKind.Text)
            if font is not None:
                w.MeasureItemAddFont(b, font)
            w.MeasureItemAddWeight(b, item.weight)
            w.MeasureItemAddItalic(b, item.italic)
            w.MeasureItemAddWrapWidth(b, item.wrap_width)
        else:
            w.MeasureItemAddKind(b, w.MeasureKind.Math)
        offsets.append(w.MeasureItemEnd(b))
    w.MeasureRequestStartItemsVector(b, len(offsets))
    for off in reversed(offsets):
        b.PrependUOffsetTRelative(off)
    items_off = b.EndVector()
    w.MeasureRequestStart(b)
    w.MeasureRequestAddItems(b, items_off)
    b.Finish(w.MeasureRequestEnd(b))
    return bytes(b.Output())


def decode_measure(payload: bytes) -> list[Measurement]:
    try:
        reply = w.MeasureReply.GetRootAs(payload, 0)
        out = []
        for i in range(reply.ResultsLength()):
            r = reply.Results(i)
            ink = r.Ink()
            out.append(Measurement(r.Status(), (r.Message() or b"").decode("utf-8"), r.Width(), r.Height(),
                                   r.Depth(), (ink.X0(), ink.Y0(), ink.X1(), ink.Y1()) if ink else (0.0,) * 4))
        return out
    except Exception as e:  # noqa: BLE001 - any failure to read the buffer is a malformed reply
        raise ProtocolError(f"a measure reply that cannot be read: {e!r}") from e


def _stderr_report(line: str) -> None:
    print(f"palladion: {line}", file=sys.stderr, flush=True)


@dataclass
class Client:
    """A connection to the daemon of one build. Not for use from several threads at once.

    roots        the roots every job of this client carries
    daemon       the palladiond binary (default_daemon())
    socket       the socket path (default socket_path(build id))
    daemon_args  extra arguments for a daemon this client starts (tests: --test-jobs)
    report       receives one line for each thing this client does to a daemon:
                 starting one, finding one dead, killing one (default: stderr)
    start_timeout  seconds a starting daemon has to listen
    progress     receives ("queued", jobs ahead) and ("started", 0) for each job
    """

    roots: Roots = field(default_factory=Roots)
    daemon: Path = field(default_factory=default_daemon)
    socket: Path | None = None
    daemon_args: Sequence[str] = ()
    report: Callable[[str], None] = _stderr_report
    start_timeout: float = 60.0
    progress: Callable[[str, int], None] | None = None

    def __post_init__(self) -> None:
        self.daemon = Path(self.daemon).resolve()
        self.build_id = build_id_of(self.daemon)
        self.socket = Path(self.socket) if self.socket else socket_path(self.build_id)
        self.pid: int | None = None          # the daemon's, from its Welcome
        self.jobs: tuple[str, ...] = ()      # the jobs it serves
        self.started: list[int] = []         # pids of daemons this client started
        self._sock: socket.socket | None = None
        self._request = 0

    # -------------------------------------------------------------- connection

    def connect(self) -> Client:
        """Connects to the daemon, starting it if nobody listens. Idempotent."""
        for _ in range(5):
            if self._sock is not None:
                return self
            sock = self._try_connect() or self._start()
            if self._handshake(sock):
                return self
            time.sleep(0.05)  # it died between accepting and answering; look again
        raise DaemonError(f"no daemon answered at {self.socket}; see {self._log_path()}")

    def close(self) -> None:
        if self._sock is not None:
            self._sock.close()
            self._sock = None

    def __enter__(self) -> Client:
        return self

    def __exit__(self, *exc) -> None:
        self.close()

    def _log_path(self) -> Path:
        return self.socket.with_name(self.socket.name + ".log")

    def _try_connect(self) -> socket.socket | None:
        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        try:
            s.connect(str(self.socket))
            return s
        except OSError as e:
            s.close()
            if e.errno in (errno.ENOENT, errno.ECONNREFUSED):
                return None
            raise DaemonError(f"cannot connect to {self.socket}: {e}") from e

    def _start(self) -> socket.socket:
        directory = self.socket.parent
        directory.mkdir(mode=0o700, parents=True, exist_ok=True)
        if directory.stat().st_uid != os.getuid():
            raise DaemonError(f"{directory} belongs to another user")
        with open(self.socket.with_name(self.socket.name + ".lock"), "a") as lock:
            fcntl.flock(lock, fcntl.LOCK_EX)
            sock = self._try_connect()
            if sock is not None:
                return sock  # another client started it while we waited for the lock
            stale = os.path.lexists(self.socket)
            if stale:
                os.unlink(self.socket)
            pid = self._spawn()
            sock = self._try_connect()
            if sock is None:
                raise DaemonError(f"palladiond pid {pid} said it was ready but {self.socket} refuses connections")
            self.started.append(pid)
            found = f"found no daemon listening at {self.socket} (removed its stale socket); " if stale else ""
            self.report(f"{found}started palladiond pid {pid} (build {self.build_id[:16]}) at {self.socket}")
            return sock

    def _spawn(self) -> int:
        r, wfd = os.pipe()
        try:
            with open(self._log_path(), "ab") as log:
                proc = subprocess.Popen(
                    [str(self.daemon), "--socket", str(self.socket), "--detach", "--ready-fd", str(wfd),
                     *self.daemon_args],
                    stdin=subprocess.DEVNULL, stdout=log, stderr=log, pass_fds=(wfd,), start_new_session=True)
            os.close(wfd)
            wfd = -1
            if proc.wait(timeout=self.start_timeout) != 0:
                raise DaemonError(f"palladiond exited with status {proc.returncode}: {self._log_tail()}")
            line = b""
            end = time.monotonic() + self.start_timeout
            while not line.endswith(b"\n"):
                left = end - time.monotonic()
                if left <= 0 or not select.select([r], [], [], left)[0]:
                    raise DaemonError(f"palladiond did not listen within {self.start_timeout} s: {self._log_tail()}")
                chunk = os.read(r, 64)
                if not chunk:
                    raise DaemonError(f"palladiond exited before it listened: {self._log_tail()}")
                line += chunk
            m = re.fullmatch(rb"ready (\d+)\n", line)
            if not m:
                raise DaemonError(f"palladiond's ready line is {line!r}")
            return int(m.group(1))
        finally:
            os.close(r)
            if wfd >= 0:
                os.close(wfd)

    def _log_tail(self) -> str:
        try:
            return self._log_path().read_text(errors="replace")[-2000:].strip()
        except OSError:
            return "(no log)"

    def _handshake(self, sock: socket.socket) -> bool:
        """True when connected; False when the daemon vanished mid-handshake."""
        self._sock = sock
        try:
            self._send(protocol.hello(self.build_id, f"python pid {os.getpid()}"))
            answer = self._recv_message(time.monotonic() + 30.0)
        except _Lost:
            self.close()
            return False
        except _Timeout:
            self.close()
            raise DaemonError(f"the daemon at {self.socket} did not answer the handshake in 30 s") from None
        if isinstance(answer, protocol.Refused):
            self.close()
            raise BuildMismatch(f"the daemon at {self.socket} refused this client: {answer.reason}")
        if not isinstance(answer, protocol.Welcome):
            self.close()
            raise ProtocolError(f"the daemon answered Hello with {answer!r}")
        if answer.build_id != self.build_id or answer.protocol != protocol.protocol_id():
            self.close()
            raise BuildMismatch(f"the daemon at {self.socket} is build {answer.build_id}, protocol "
                                f"{answer.protocol}; this client wants build {self.build_id}, protocol "
                                f"{protocol.protocol_id()}")
        self.pid, self.jobs = answer.pid, answer.jobs
        return True

    # ------------------------------------------------------------------- frames

    def _send(self, data: bytes) -> None:
        assert self._sock is not None
        try:
            self._sock.settimeout(None)
            self._sock.sendall(data)
        except OSError as e:
            raise _Lost() from e

    def _recv_exact(self, n: int, end: float | None) -> bytes:
        assert self._sock is not None
        buf = bytearray()
        while len(buf) < n:
            if end is not None:
                left = end - time.monotonic()
                if left <= 0:
                    raise _Timeout()
                self._sock.settimeout(left)
            else:
                self._sock.settimeout(None)
            try:
                chunk = self._sock.recv(min(n - len(buf), 1 << 20))
            except TimeoutError:
                raise _Timeout() from None
            except OSError as e:
                raise _Lost() from e
            if not chunk:
                raise _Lost()
            buf += chunk
        return bytes(buf)

    def _recv_frame(self, end: float | None) -> tuple[int, bytes]:
        length, kind = protocol.HEADER.unpack(self._recv_exact(protocol.HEADER.size, end))
        if kind not in (protocol.MESSAGE, protocol.RESOURCE) or (kind == protocol.MESSAGE and length > protocol.MAX_MESSAGE):
            raise ProtocolError(f"a frame of type {kind} and {length} bytes from the daemon")
        return kind, self._recv_exact(length, end)

    def _recv_message(self, end: float | None):
        kind, body = self._recv_frame(end)
        if kind != protocol.MESSAGE:
            raise ProtocolError("a resource frame where a message was due")
        return protocol.parse(body)

    # --------------------------------------------------------------------- jobs

    def call(self, job: str, payload: bytes = b"", resources: Iterable[bytes] = (), *,
             deadline: float | None = None, queue_timeout: float | None = None) -> Reply:
        """Runs a job and returns its reply.

        deadline       seconds from the daemon's announcement that the job started; past
                       it this client kills the daemon, starts another and raises
                       DeadlineExceeded. None waits for ever.
        queue_timeout  seconds the job may wait in the queue; past it the request is
                       withdrawn (QueueTimeout) and nothing is killed. None waits for ever.
        """
        resources = tuple(resources)
        roots = self.roots.wire()
        lost_while_queued = 0
        while True:
            self.connect()
            self._request += 1
            request = self._request
            try:
                self._send(protocol.submit(request, job, roots, payload, [len(r) for r in resources]))
                for r in resources:
                    self._send(protocol.frame(protocol.RESOURCE, r))
                return self._await(job, request, deadline, queue_timeout)
            except ProtocolError:
                self.close()
                raise
            except _Lost:
                # Lost before the job started: it never ran, so it is safe to send again.
                self.close()
                lost_while_queued += 1
                if lost_while_queued > 3:
                    raise DaemonError(f"the daemon at {self.socket} went away {lost_while_queued} times "
                                      f"before job {job} started; see {self._log_path()}") from None
                self.report(f"palladiond pid {self.pid} went away while job {job} was queued; sending it again")

    def _await(self, job: str, request: int, deadline: float | None, queue_timeout: float | None) -> Reply:
        queued_until = time.monotonic() + queue_timeout if queue_timeout is not None else None
        run_until: float | None = None
        started = False
        while True:
            try:
                msg = self._recv_message(run_until if started else queued_until)
            except _Timeout:
                if not started:
                    self.close()  # closing the connection withdraws the queued request
                    raise QueueTimeout(f"job {job} waited in the queue for {queue_timeout} s; withdrawn") from None
                self._kill(f"job {job} passed its deadline of {deadline} s after it started")
                raise DeadlineExceeded(f"job {job} passed its deadline of {deadline} s; palladiond pid "
                                       f"{self.pid} replaces the one killed") from None
            except _Lost:
                if not started:
                    raise
                dead = self.pid
                self.close()
                self.report(f"palladiond pid {dead} went away while running job {job}")
                self.connect()
                raise DaemonDied(f"palladiond pid {dead} went away while running job {job}; "
                                 f"see {self._log_path()}") from None
            if isinstance(msg, protocol.Queued) and msg.request == request:
                if self.progress:
                    self.progress("queued", msg.ahead)
                continue
            if isinstance(msg, protocol.Started) and msg.request == request:
                started = True
                run_until = time.monotonic() + deadline if deadline is not None else None
                if self.progress:
                    self.progress("started", 0)
                continue
            if isinstance(msg, protocol.Result) and msg.request == request:
                try:
                    # The job is over: its resources arrive with no deadline.
                    resources = tuple(self._recv_resource(size, None) for size in msg.resources)
                except _Lost:
                    self.close()
                    raise DaemonDied(f"palladiond went away while sending job {job}'s reply") from None
                if msg.status != w.JobStatus.Ok:
                    raise JobFailed(job, msg.status, msg.message)
                return Reply(msg.payload, resources)
            if isinstance(msg, protocol.ErrorMessage):
                self.close()
                raise ProtocolError(f"the daemon refused job {job}'s request: {msg.message}")
            self.close()
            raise ProtocolError(f"unexpected {msg!r} while waiting for request {request}")

    def _recv_resource(self, size: int, end: float | None) -> bytes:
        kind, body = self._recv_frame(end)
        if kind != protocol.RESOURCE or len(body) != size:
            raise ProtocolError(f"expected a resource frame of {size} bytes")
        return body

    def _kill(self, why: str) -> None:
        """Kills the daemon running this client's job, waits until it is gone, and starts
        another. Only reached while the connection is open, so the pid is the daemon's."""
        pid = self.pid
        self.report(f"killing palladiond pid {pid}: {why}")
        try:
            os.kill(pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        try:
            while True:
                self._recv_frame(time.monotonic() + 30.0)  # until the connection closes
        except _Lost:
            pass
        except _Timeout:
            raise DaemonError(f"palladiond pid {pid} still holds the connection 30 s after SIGKILL") from None
        self.close()
        self.connect()

    def measure(self, items: Sequence[Math | Text], *, deadline: float | None = 60.0) -> list[Measurement]:
        """Intrinsic sizes through the typesetting library, cached under the cache root."""
        if self.roots.cache is None:
            raise ValueError("measure needs a cache root: Client(roots=Roots.for_project(...))")
        return decode_measure(self.call("measure", encode_measure(items), deadline=deadline).payload)

    def shutdown(self) -> None:
        """Stops the daemon after the jobs queued ahead of this request."""
        self.call("shutdown")
        try:
            while True:
                self._recv_frame(time.monotonic() + 30.0)
        except (_Lost, _Timeout):
            pass
        self.close()
