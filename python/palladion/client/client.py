"""The Python client of palladiond (C1 FD14, contract Y8; owner K3).

One `Client` talks to the daemon of one build. It finds the daemon at the socket path
its build id names, starts it when nobody is listening there (under a lock beside the
socket, which the new daemon holds until it listens, so that two clients never start
two), refuses a daemon of another build or another user, and runs jobs with a deadline
that counts from the moment the daemon announces the job started. When a job it owns
passes its deadline and its socket holds no answer, it kills the daemon, starts a new
one and raises `DeadlineExceeded`; a client whose job is only queued never kills.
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
import struct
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


def build_id_of(daemon: Path) -> str:
    """The engine build id of a palladiond binary: BLAKE3-256 of its image. Read from the
    sidecar the build writes beside it (`<binary>.build-id`: id, size, mtime_ns, inode)
    while all three still match the file, else computed by the binary itself."""
    try:
        st = daemon.stat()
    except FileNotFoundError:
        raise DaemonError(f"no palladiond at {daemon}: build it (cmake --build --preset release) "
                          "or name one with $PALLADION_DAEMON") from None
    try:
        fields = daemon.with_name(daemon.name + ".build-id").read_text().split()
        if len(fields) == 4 and [int(f) for f in fields[1:]] == [st.st_size, st.st_mtime_ns, st.st_ino] \
                and re.fullmatch(r"[0-9a-f]{64}", fields[0]):
            return fields[0]
    except (OSError, ValueError):
        pass
    out = subprocess.run([str(daemon), "--print-build-id"], capture_output=True, text=True, check=False)
    build_id = out.stdout.strip()
    if out.returncode != 0 or not re.fullmatch(r"[0-9a-f]{64}", build_id):
        raise DaemonError(f"{daemon} --print-build-id failed: {out.stderr.strip() or out.stdout.strip()}")
    return build_id


def runtime_dir() -> Path:
    """$PALLADION_RUNTIME_DIR, else /tmp/palladion-<uid>: where daemons' sockets live."""
    env = os.environ.get("PALLADION_RUNTIME_DIR")
    return Path(env) if env else Path("/tmp") / f"palladion-{os.getuid()}"


# sockaddr_un's path, less its terminating NUL.
MAX_SOCKET_PATH = 103 if sys.platform == "darwin" else 107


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
            out.append(Measurement(r.Status(), protocol._string(r._tab, 6), r.Width(), r.Height(),
                                   r.Depth(), (ink.X0(), ink.Y0(), ink.X1(), ink.Y1()) if ink else (0.0,) * 4))
        return out
    except Exception as e:  # noqa: BLE001 - any failure to read the buffer is a malformed reply
        raise ProtocolError(f"a measure reply that cannot be read: {e!r}") from e


def _stderr_report(line: str) -> None:
    print(f"palladion: {line}", file=sys.stderr, flush=True)


def _peer(sock: socket.socket) -> tuple[int, int]:
    """(pid, uid) of the process at the other end of a connected Unix socket."""
    if sys.platform == "darwin":
        sol_local, local_peercred, local_peerpid = 0, 0x001, 0x002
        pid = struct.unpack("<i", sock.getsockopt(sol_local, local_peerpid, 4))[0]
        uid = struct.unpack_from("<II", sock.getsockopt(sol_local, local_peercred, 76))[1]  # xucred
        return pid, uid
    pid, uid, _gid = struct.unpack("<3i", sock.getsockopt(socket.SOL_SOCKET, socket.SO_PEERCRED, 12))
    return pid, uid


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
        if len(os.fsencode(self.socket)) > MAX_SOCKET_PATH:
            raise DaemonError(f"the socket path {self.socket} is {len(os.fsencode(self.socket))} bytes, over this "
                              f"platform's limit of {MAX_SOCKET_PATH}: set PALLADION_RUNTIME_DIR to a shorter "
                              "directory")
        self.pid: int | None = None          # the daemon's: its Welcome's, checked against the socket's peer
        self.jobs: tuple[str, ...] = ()      # the jobs it serves
        self.started: list[int] = []         # pids of daemons this client started
        self._sock: socket.socket | None = None
        self._request = 0

    # -------------------------------------------------------------- connection

    def connect(self) -> Client:
        """Connects to the daemon, starting it if nobody listens. Idempotent."""
        self._check_runtime_dir(create=False)
        for _ in range(5):
            if self._sock is not None:
                return self
            sock = self._try_connect() or self._start()
            if sock is not None and self._handshake(sock):
                return self
            time.sleep(0.05)  # it died between listening and answering; look again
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

    def _check_runtime_dir(self, create: bool) -> None:
        directory = self.socket.parent
        if create:
            directory.mkdir(mode=0o700, parents=True, exist_ok=True)
        try:
            st = directory.stat()
        except FileNotFoundError:
            return  # nobody has started a daemon here yet
        if st.st_uid != os.getuid():
            raise DaemonError(f"the runtime directory {directory} belongs to uid {st.st_uid}, not to this user: a "
                              "daemon there is not ours to use (set PALLADION_RUNTIME_DIR)")
        if st.st_mode & 0o077:
            raise DaemonError(f"the runtime directory {directory} has mode {st.st_mode & 0o777:o}; it must be 700, "
                              "since other users could reach the sockets in it (chmod 700 it, or set "
                              "PALLADION_RUNTIME_DIR)")

    def _try_connect(self) -> socket.socket | None:
        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        try:
            s.connect(str(self.socket))
        except OSError as e:
            s.close()
            if e.errno in (errno.ENOENT, errno.ECONNREFUSED):
                return None
            raise DaemonError(f"cannot connect to {self.socket}: {e}") from e
        _pid, uid = _peer(s)
        if uid != os.getuid():
            s.close()
            raise DaemonError(f"the daemon at {self.socket} runs as uid {uid}, not as this user")
        return s

    def _start(self) -> socket.socket | None:
        """Starts a daemon unless another client did first. None when the new daemon
        vanished right after saying it was ready, so the caller looks again."""
        self._check_runtime_dir(create=True)
        with open(self.socket.with_name(self.socket.name + ".lock"), "a") as lock:
            fcntl.flock(lock, fcntl.LOCK_EX)
            sock = self._try_connect()
            if sock is not None:
                return sock  # another client started it while we waited for the lock
            stale = os.path.lexists(self.socket)
            if stale:
                os.unlink(self.socket)
            pid = self._spawn(lock.fileno())
            self.started.append(pid)
            found = f"found no daemon listening at {self.socket} (removed its stale socket); " if stale else ""
            self.report(f"{found}started palladiond pid {pid} (build {self.build_id[:16]}) at {self.socket}")
            return self._try_connect()

    def _spawn(self, lock_fd: int) -> int:
        """Starts `palladiond --detach` holding the start lock: the child keeps the locked
        descriptor until its socket listens, so the lock passes to it and is released by
        publication or by its death, not by this process giving up."""
        r, wfd = os.pipe()
        try:
            with open(self._log_path(), "ab") as log:
                proc = subprocess.Popen(
                    [str(self.daemon), "--socket", str(self.socket), "--detach", "--ready-fd", str(wfd),
                     "--lock-fd", str(lock_fd), *self.daemon_args],
                    stdin=subprocess.DEVNULL, stdout=log, stderr=log, pass_fds=(wfd, lock_fd),
                    start_new_session=True)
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
            peer_pid, _uid = _peer(sock)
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
        if answer.pid != peer_pid:
            self.close()
            raise DaemonError(f"the daemon at {self.socket} says it is pid {answer.pid}, but the socket's peer is "
                              f"pid {peer_pid}")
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

    def _recv_frame(self, end: float | None, expect: tuple[int, int] | None = None) -> bytes:
        """A frame's body; its header is checked (and must be `expect`, a resource of a
        given size, when given, else a message) before the body is read."""
        length, _kind = protocol.check_header(self._recv_exact(protocol.HEADER.size, end), expect)
        return self._recv_exact(length, end)

    def _recv_message(self, end: float | None):
        return protocol.parse(self._recv_frame(end))

    def _answer_waiting(self) -> bool:
        """Whether the daemon has written anything (an answer, or its end) to our socket."""
        assert self._sock is not None
        return bool(select.select([self._sock], [], [], 0)[0])

    # --------------------------------------------------------------------- jobs

    def call(self, job: str, payload: bytes = b"", resources: Iterable[bytes] = (), *,
             deadline: float | None = None, queue_timeout: float | None = None) -> Reply:
        """Runs a job and returns its reply.

        deadline       seconds from the daemon's announcement that the job started; past
                       it, unless its answer is already on the socket, this client kills
                       the daemon, starts another and raises DeadlineExceeded. None waits
                       for ever.
        queue_timeout  seconds the job may wait in the queue; past it the request is
                       withdrawn and QueueTimeout raised once the daemon confirms it never
                       started (if it started meanwhile, it runs on under `deadline`).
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
                # Lost before the job started: sending it again is safe, since a job's
                # effects are content-addressed (jobs.h).
                self.close()
                lost_while_queued += 1
                if lost_while_queued > 3:
                    raise DaemonError(f"the daemon at {self.socket} went away {lost_while_queued} times "
                                      f"before job {job} started; see {self._log_path()}") from None
                self.report(f"palladiond pid {self.pid} went away while job {job} was queued; sending it again")

    def _await(self, job: str, request: int, deadline: float | None, queue_timeout: float | None) -> Reply:
        """Waits for the job's answer. Raises _Lost only while the job has not started."""
        queued_until = time.monotonic() + queue_timeout if queue_timeout is not None else None
        withdrawing = False
        while True:
            try:
                msg = self._recv_message(None if withdrawing else queued_until)
            except _Lost:
                if not withdrawing:
                    raise
                self.close()  # it never started, and its client has given up on it
                raise QueueTimeout(f"job {job} waited in the queue for {queue_timeout} s; the daemon went away "
                                   "before it started") from None
            except _Timeout:
                self._send(protocol.withdraw(request))  # the daemon decides: Withdrawn, or Started
                withdrawing = True
                continue
            if isinstance(msg, protocol.Queued) and msg.request == request:
                if self.progress:
                    self.progress("queued", msg.ahead)
                continue
            if isinstance(msg, protocol.Started) and msg.request == request:
                started_at = time.monotonic()  # the deadline runs from here, whatever the callback does
                if self.progress:
                    self.progress("started", 0)
                return self._await_started(job, request, deadline, started_at)
            if isinstance(msg, protocol.Result) and msg.request == request:
                if msg.status == w.JobStatus.Withdrawn:
                    raise QueueTimeout(f"job {job} waited in the queue for {queue_timeout} s; withdrawn before it "
                                       "started")
                return self._finish(job, msg, None)
            self._unexpected(msg, request)

    def _await_started(self, job: str, request: int, deadline: float | None, started_at: float) -> Reply:
        run_until = started_at + deadline if deadline is not None else None
        try:
            while True:
                try:
                    msg = self._recv_message(run_until)
                except _Timeout:
                    if self._answer_waiting():
                        # The answer (or the daemon's end) arrived as the deadline passed:
                        # the job is over, and whatever runs now is not ours to kill.
                        run_until = None
                        continue
                    self._kill(f"job {job} passed its deadline of {deadline} s after it started")
                    raise DeadlineExceeded(f"job {job} passed its deadline of {deadline} s; palladiond pid "
                                           f"{self.pid} replaces the one killed") from None
                if isinstance(msg, protocol.Result) and msg.request == request:
                    return self._finish(job, msg, run_until)
                self._unexpected(msg, request)
        except _Lost:
            dead = self.pid
            self.close()
            self.report(f"palladiond pid {dead} went away while running job {job}")
            self.connect()
            raise DaemonDied(f"palladiond pid {dead} went away while running job {job}; see "
                             f"{self._log_path()}") from None

    def _finish(self, job: str, msg: protocol.Result, end: float | None) -> Reply:
        # The job is over: its resources follow with no deadline of their own.
        resources = tuple(self._recv_frame(None, (protocol.RESOURCE, size)) for size in msg.resources)
        if msg.status != w.JobStatus.Ok:
            raise JobFailed(job, msg.status, msg.message)
        return Reply(msg.payload, resources)

    def _unexpected(self, msg, request: int):
        if isinstance(msg, protocol.ErrorMessage):
            raise ProtocolError(f"the daemon refused request {request}: {msg.message}")
        raise ProtocolError(f"unexpected {msg!r} while waiting for request {request}")

    def _kill(self, why: str) -> None:
        """Kills the daemon running this client's job, waits until it is gone, and starts
        another. Reached only with the connection open and nothing on it, so the pid (the
        Welcome's, matched to the socket's peer) is the daemon still running our job."""
        pid = self.pid
        self.report(f"killing palladiond pid {pid}: {why}")
        try:
            os.kill(pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        try:
            while True:
                self._recv_frame(time.monotonic() + 30.0)  # until the connection closes
        except (_Lost, ProtocolError):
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
        except (_Lost, _Timeout, ProtocolError):
            pass
        self.close()
