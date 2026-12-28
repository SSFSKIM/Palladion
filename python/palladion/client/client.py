"""The Python client of palladiond (C1 FD14, contract Y8; owner K3; the session, C3).

One `Client` talks to the daemon of one build. It finds the daemon at the socket path
its build id names, starts it when nobody is listening there (under a lock beside the
socket, which the new daemon holds until it listens, so that two clients never start
two), refuses a daemon of another build or another user, and runs jobs with a deadline
that runs only while the daemon holds the turn: from the moment the daemon announces the
job started, and from the end of each turn this client sends in a session job's calls
(`on_call`), to the first byte of the daemon's next frame. When the deadline passes with
no byte of that frame received, it kills the daemon, starts a new one and raises
`DeadlineExceeded`; a client whose job is only queued, or whose next frame has begun,
never kills. `stop()` is the explicit way to end a daemon, hung or not. Contract Y8
states the rules whole.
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
import stat
import struct
import subprocess
import sys
import time
from collections.abc import Callable, Iterable, Sequence
from dataclasses import dataclass, field
from pathlib import Path
from typing import TYPE_CHECKING

import flatbuffers

from . import protocol
from . import wire_fb as w
from .protocol import ProtocolError

if TYPE_CHECKING:
    from . import vector  # imports numpy, which most uses of a client don't need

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
    """The daemon went away while running this client's job, which was not run again (it
    is not replayable, was withdrawn, or had already been replayed once); a new daemon
    was started."""


class QueueTimeout(DaemonError):
    """The job waited in the queue past `queue_timeout`; it was withdrawn, or its daemon
    went away first, and it ran nothing; nothing killed."""


class OutcomeUnknown(DaemonError):
    """The client cannot tell whether the job ran (its connection failed in a way other
    than the daemon's end of stream, or it gave up on a daemon that answered nothing);
    the job was not sent again."""


class AnswerStalled(DaemonError):
    """The job's answer began to arrive and then stopped for `stall_timeout`; the job is
    over, so this client killed nothing."""


class ReentrantCall(DaemonError):
    """A call made on a client whose connection is reserved for a call already in flight (a
    session's handler, or a progress callback, calling its own client): refused here, before
    anything is sent; the call in flight goes on. Use a separate Client."""


class SessionEnded(DaemonError):
    """A session job's session ended on this client's side after the job started: its
    handler raised, a turn could not be written or stalled, or the daemon's frame broke the
    session's rules. The connection was closed, which ends the session in the daemon; the
    job is not sent again."""


class _SessionAbort(BaseException):
    """Carries an error out of a session handler that must not be able to swallow it (a
    BaseException, as KeyboardInterrupt is): the session is over whatever the handler does."""

    def __init__(self, error: BaseException):
        super().__init__()
        self.error = error


class _ResultArrived(Exception):
    """The job's Result came where a query's value was awaited (the daemon ended the job)."""

    def __init__(self, result: protocol.Result):
        super().__init__()
        self.result = result


class _Timeout(Exception):
    pass


class _Lost(Exception):
    """The daemon's end of stream, after every byte it sent was read."""


class _Broken(Exception):
    """A connection failure other than the end of stream: what was sent is unknown."""


class _SendFailed(Exception):
    """A write failed: the peer may have read the request, run it and gone."""


class _SendStalled(Exception):
    """A write made no progress for stall_timeout."""


class _Stalled(Exception):
    pass


class _LostRunning(Exception):
    """The daemon went away after the job's Started (`turned`: after this client took a
    turn in the job's session, when the job is never sent again, whatever its registration)."""

    def __init__(self, withdrawn: bool, turned: bool = False):
        super().__init__()
        self.withdrawn = withdrawn
        self.turned = turned


class SessionCall:
    """A call of a session job to this client (contract Y8, as amended for the Python
    stepped bake), handed to the `on_call` handler of Client.call. `number` counts the job's
    calls from 1; `payload` is the job's own. Before returning its answer, the handler may
    ask read queries: `query(read, state)` sends one and returns its value's payload. The
    client's deadline runs only while the daemon holds the turn, so the handler's own time
    is never on it. The answer the handler returns is sent, and the call is over."""

    def __init__(self, client: Client, job: str, request: int, call: protocol.Call, deadline: float | None):
        self.number = call.call
        self.payload = call.payload
        self._client, self._job, self._request = client, job, request
        self._grant = call.grant
        self._deadline = deadline
        self._index = 0
        self.answered = False

    def query(self, read: bytes, state: str, payload: bytes = b"") -> bytes:
        """Reads (read, state) from the job's state as of this call. `read` is the job's own
        encoding of what is read, `state` a tag of its closed set; the returned value echoes
        both, and one that does not ends the session. Whatever ends the session here (the
        daemon's Result, a lost or stalled connection, the deadline) ends the handler too: it
        is raised as a BaseException the handler cannot swallow, and reported by the call."""
        if self.answered:
            raise DaemonError(f"call {self.number} of job {self._job} is answered: it takes no more queries")
        if not read or not state:
            raise ValueError("a query names a read and a state, both not empty")
        index, c = self._index, self._client
        try:
            c._send_turn(self._job, protocol.turn(self._request, self.number, self._grant, payload,
                                                   (index, bytes(read), state)))
            msg = c._await_daemon_turn(self._job, self._deadline, time.monotonic())
        except BaseException as e:  # noqa: BLE001 - carried out of the handler whole
            raise _SessionAbort(e) from None
        if isinstance(msg, protocol.Result) and msg.request == self._request:
            raise _SessionAbort(_ResultArrived(msg))  # the job ended before this query's value
        if not isinstance(msg, protocol.Value) or msg.request != self._request:
            raise _SessionAbort(c._session_broken(self._job, f"query {index} of call {self.number} was answered "
                                                             f"with {msg!r}"))
        if (msg.call, msg.index, msg.read, msg.state) != (self.number, index, bytes(read), state) or not msg.grant:
            raise _SessionAbort(c._session_broken(
                self._job, f"the value of query {index} of call {self.number} echoes call {msg.call}, index "
                           f"{msg.index}, read {msg.read.hex()} and state {msg.state!r}, where it asked for "
                           f"{bytes(read).hex()} in state {state!r}"))
        self._index += 1
        self._grant = msg.grant
        return msg.payload


def default_daemon() -> Path:
    """$PALLADION_DAEMON, else the release build's palladiond in this source tree."""
    env = os.environ.get("PALLADION_DAEMON")
    return Path(env) if env else REPO / "build" / "release" / "bin" / "palladiond"


def idle_limit(seconds: bytes | None, source: bytes | None) -> str:
    """The start line's tail naming a daemon's idle limit and its source, from its ready line
    (empty for a daemon whose ready line names none)."""
    if seconds is None:
        return ""
    n = int(seconds)
    return f", idle exit {'never' if n == 0 else f'{n} s'} ({source.decode(errors='replace')})"


def build_id_of(daemon: Path) -> str:
    """The engine build id of a palladiond binary: BLAKE3-256 of its image, computed by the
    binary itself (`--print-build-id`), or the id remembered for those same bytes.

    Hashing a release binary takes tens of milliseconds, and a build asks for the id more than
    once, so the id is remembered in the runtime directory (see below): an entry per binary,
    named by its resolved path, trusted only while the binary is provably the file that was
    hashed. A stale id would pick the socket of a daemon still running the old bytes, whose
    hello matches, so every doubt is a miss that hashes again."""
    if not daemon.exists():
        raise DaemonError(f"no palladiond at {daemon}: build it (cmake --build --preset release) "
                          "or name one with $PALLADION_DAEMON")
    # An accepted limit: on a case-insensitive volume, Path.resolve keeps a spelling the disk does
    # not hold, where the native client's realpath gives the disk's; such a path gets one entry
    # from each client, each correct, and only their sharing is lost.
    resolved = daemon.resolve()
    directory = runtime_dir()
    remembered = _remembered_id(resolved, directory)
    if remembered is not None:
        return remembered
    entry = _EntryWrite.begin(resolved, directory)  # before the hash: its stamp dates the hash's start
    try:
        before = _binary_key(resolved)
        # the resolved path, whose key is the one recorded: a symbolic link switched meanwhile
        # cannot make another binary's id stand for this one
        out = subprocess.run([str(resolved), "--print-build-id"], capture_output=True, text=True, check=False)
        build_id = out.stdout.strip()
        if out.returncode != 0 or not re.fullmatch(r"[0-9a-f]{64}", build_id):
            if out.returncode < 0:
                names = {s.value: s.name for s in signal.Signals}
                how = f"killed by signal {-out.returncode} ({names.get(-out.returncode, 'unnamed')})"
            else:
                how = f"exit status {out.returncode}" + ("" if out.returncode else ", no build id")
            said = out.stderr.strip() or out.stdout.strip()
            raise DaemonError(f"{daemon} --print-build-id failed ({how})" + (f": {said}" if said else ""))
        if entry is not None:
            entry.publish(before, _binary_key(resolved), build_id)
    finally:
        if entry is not None:
            entry.discard()
    return build_id


# The remembered build id (shared with the native client, cpp/daemon/cli/src/client.cpp, which
# reads and writes the same entries by the same rule). One entry per binary in the runtime
# directory, `build-id-<FNV-1a 64 of the binary's resolved path, 16 hex>`, holding one line:
#
#     palladion-build-id 1 <st_dev> <st_ino> <st_size> <st_mtime_ns> <st_ctime_ns> <id> <resolved path>
#
# An entry is written (an exclusive temporary, renamed over the entry) only when the binary's
# five-field key read the same before and after the hash, and the binary's mtime and ctime were
# both older by RACY_MARGIN_NS than the temporary's creation, which happens before the hash
# starts. It is trusted only when all of these hold, and anything else is a miss that hashes
# again:
#   - the runtime directory is this user's and mode 700, and the entry a regular file of this
#     user's (an entry another user could write would pick the socket);
#   - the line parses, its path is the binary's resolved path (two checkouts never share one,
#     whatever their names hash to) and its id is 64 lowercase hex;
#   - the binary's key now is the one recorded;
#   - the binary's mtime and ctime are both older than the entry's own mtime by the margin.
#
# The margin is git's racy-timestamp rule. A write to the binary within the timestamp tick of
# its last change leaves the key unchanged (Linux stamps from a clock of 1 to 4 ms ticks; some
# file systems keep 1 or 2 s), so an unchanged key proves nothing about a binary changed within
# a tick of the hash. Requiring the change to be older than the margin when the hash starts
# means any later write falls in a later tick and changes the key; checking it again on read
# keeps that true of an entry this code did not write.
#
# Both sides of each comparison are file-system stamps: the kernel's, set when it created the
# temporary or wrote the entry, never a clock this process reads. A kernel stamps its local file
# systems from its one real-time clock, so the comparison is sound for a binary on a local file
# system. A clock stepped backwards gives a later change of the binary a different key unless
# that change lands in the very tick of its previous stamp; an entry written after such a step is
# stamped early, so it stays a miss (both stamps it compares are fixed) until a miss rewrites it.
# The limits this rule accepts are each stated where the code meets them: _binary_key (a network
# file system), _remembered_id's margin check (a clock stepped back into the same tick), and
# build_id_of's resolution (case on a case-insensitive volume).
RACY_MARGIN_NS = 2_000_000_000
_ENTRY_MAGIC = b"palladion-build-id 1"


def _binary_key(path: Path) -> tuple[int, int, int, int, int] | None:
    """The binary's key as this kernel reports it. An accepted limit: on a network file system the
    key is the server's stamps, at its clock and granularity (the margin bounds the skew it
    tolerates), and a client caching the server's attributes may report the old key for a binary
    another host rebuilt until that cache expires; build trees and runtime directories are local
    to each host."""
    try:
        st = os.stat(path)
    except OSError:
        return None
    return st.st_dev, st.st_ino, st.st_size, st.st_mtime_ns, st.st_ctime_ns


def _entry_path(resolved: Path, directory: Path) -> Path:
    h = 0xCBF29CE484222325
    for b in os.fsencode(resolved):
        h = ((h ^ b) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return directory / f"build-id-{h:016x}"


def _private(directory: Path) -> bool:
    try:
        st = os.stat(directory)
    except OSError:
        return False
    return stat.S_ISDIR(st.st_mode) and st.st_uid == os.getuid() and not st.st_mode & 0o077


def _remembered_id(resolved: Path, directory: Path) -> str | None:
    if not _private(directory):
        return None
    entry = _entry_path(resolved, directory)
    try:
        # O_NONBLOCK: a FIFO planted at the name must not block the open
        fd = os.open(entry, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK | getattr(os, "O_CLOEXEC", 0))
    except OSError:
        return None
    try:
        st = os.fstat(fd)
        if not stat.S_ISREG(st.st_mode) or st.st_uid != os.getuid() or st.st_size > 8192:
            return None
        data = os.read(fd, 8193)
    except OSError:
        return None
    finally:
        os.close(fd)
    if not data.endswith(b"\n"):
        return None
    fields = data[:-1].split(b" ", 8)  # the path, last, may hold spaces
    if len(fields) != 9 or b" ".join(fields[:2]) != _ENTRY_MAGIC or fields[8] != os.fsencode(resolved):
        return None
    if not re.fullmatch(rb"[0-9a-f]{64}", fields[7]):
        return None
    now = _binary_key(resolved)  # compared as the decimal text both clients write, so they agree
    if now is None or fields[2:7] != [str(v).encode() for v in now]:
        return None
    # The one ordering this cannot see, an accepted limit: the clock stepped back into the exact
    # tick of the binary's last change, then a same-size rewrite in place within that tick, which
    # leaves all five fields as recorded (linkers write a new file and rename it: a new inode).
    if max(now[3], now[4]) + RACY_MARGIN_NS > st.st_mtime_ns:
        return None
    return fields[7].decode("ascii")


class _EntryWrite:
    """An entry being written: its temporary, created before the hash, whose creation stamp
    dates the hash's start; published by a rename, or discarded."""

    def __init__(self, resolved: Path, entry: Path, tmp: Path, fd: int, started_ns: int):
        self.resolved, self.entry, self.tmp, self.fd, self.started_ns = resolved, entry, tmp, fd, started_ns

    @classmethod
    def begin(cls, resolved: Path, directory: Path) -> _EntryWrite | None:
        """None when the runtime directory is not ours or cannot be written: the id is then
        simply hashed next time too."""
        try:
            directory.mkdir(mode=0o700, parents=True, exist_ok=True)
        except OSError:
            return None
        if not _private(directory):
            return None
        entry = _entry_path(resolved, directory)
        tmp = entry.with_name(f"{entry.name}.tmp.{os.getpid()}.{time.monotonic_ns()}")
        try:
            fd = os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_EXCL | getattr(os, "O_CLOEXEC", 0), 0o600)
        except OSError:
            return None
        try:
            started_ns = os.fstat(fd).st_mtime_ns
        except OSError:
            cls(resolved, entry, tmp, fd, 0).discard()
            return None
        return cls(resolved, entry, tmp, fd, started_ns)

    def publish(self, before, after, build_id: str) -> None:
        if before is None or after != before or max(before[3], before[4]) + RACY_MARGIN_NS > self.started_ns:
            return
        line = b" ".join([_ENTRY_MAGIC, *(str(v).encode() for v in before), build_id.encode(),
                          os.fsencode(self.resolved)]) + b"\n"
        try:
            view = memoryview(line)
            while view:
                view = view[os.write(self.fd, view):]
            fd, self.fd = self.fd, -1  # detached first: a close that fails is never retried
            os.close(fd)
            os.replace(self.tmp, self.entry)
            self.tmp = None
        except OSError:
            pass

    def discard(self) -> None:
        if self.fd >= 0:
            fd, self.fd = self.fd, -1
            try:
                os.close(fd)
            except OSError:
                pass
        if self.tmp is not None:
            try:
                os.unlink(self.tmp)
            except OSError:
                pass
            self.tmp = None


def runtime_dir() -> Path:
    """$PALLADION_RUNTIME_DIR, else /tmp/palladion-<uid>: where daemons' sockets live."""
    env = os.environ.get("PALLADION_RUNTIME_DIR")
    return Path(env) if env else Path("/tmp") / f"palladion-{os.getuid()}"


# The longest socket path in bytes: sockaddr_un's, less its terminating NUL (the
# daemon's kMaxSocketPath, cpp/daemon/ipc/include/palladion/daemon/ipc/socket.h).
MAX_SOCKET_PATH = 103 if sys.platform == "darwin" else 107


def socket_path(build_id: str, directory: Path | None = None) -> Path:
    """The socket of the daemon of `build_id` for this user (FD14): the user's runtime
    directory, what the daemon draws with and the first 128 bits of the build id; the handshake checks all 256."""
    return (directory or runtime_dir()) / f"palladiond-{_frame_path()}{build_id[:32]}.sock"


def _frame_path() -> str:
    """The part of a daemon's socket name for what it draws with, by $PALLADION_FRAME_PATH: "loop-" for the frame loop
    alone, and "" for the daemon of everything else (cpp/daemon/ipc's frame_path.h, the same rule)."""
    return "loop-" if renderer_asked() == "loop" else ""


def renderer_asked() -> str:
    """$PALLADION_FRAME_PATH, which a request that draws carries as its `renderer`: "loop", "present", or "" for the
    daemon's choice."""
    path = os.environ.get("PALLADION_FRAME_PATH", "")
    if path in ("", "present", "loop"):
        return path
    raise DaemonError(f"PALLADION_FRAME_PATH={path[:40]}{'...' if len(path) > 40 else ''} names no renderer: \"loop\" is "
                      "the frame loop, \"present\" the present renderer, and unset leaves it to the command")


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
    """A LaTeX math body, set in display style as Manim's MathTex. `structure` asks for
    the result's Structure too."""

    source: str
    structure: bool = False


@dataclass(frozen=True)
class Text:
    source: str
    font: str = ""          # a linked family, or an author's files by digest (palladion_typeset.h, Fonts); empty is the default
    weight: int = 0         # CSS weight 100-900; 0 is 400
    italic: bool = False
    wrap_width: float = 0.0  # em; 0 sets the text on one line
    structure: bool = False  # also return the result's Structure


@dataclass(frozen=True)
class TexParagraph:
    """A Manim Tex's string, set as LaTeX sets it: a paragraph of text mode with $...$
    mathematics in text style, in `environment` as Manim writes it ("center", "" for
    tex_environment=None, "minipage}{14.5cm", ...), with Manim's group markers at
    `markers`, sorted byte offsets in the source's UTF-8. `structure` asks for the
    result's Structure too."""

    source: str
    environment: str = "center"
    markers: tuple[int, ...] = ()
    structure: bool = False


@dataclass(frozen=True)
class SyntaxNode:
    """A node of a math request's syntax tree: its parent's index (None for the root),
    its byte range in the request's source (None when the library reports it unknown)
    and the library parser's name for its kind."""

    parent: int | None
    source: tuple[int, int] | None
    kind: str


@dataclass(frozen=True)
class Item:
    """A typeset item, in em with y up from the first baseline (MeasuredItem in
    cpp/daemon/ipc/schema/measure.fbs states each field): its syntax node's index and
    source byte range (None when unknown), its origin, its ink box (None when it draws
    nothing), whether it is a rule, its shape signature (32 bytes; an equality key),
    whether its outline is a plain rectangle, and, for a TexParagraph, its line from 0 at
    the top (None for the other kinds)."""

    node: int | None
    source: tuple[int, int] | None
    origin: tuple[float, float]
    ink: tuple[float, float, float, float] | None
    rule: bool
    signature: bytes
    rectangle: bool
    line: int | None = None


@dataclass(frozen=True)
class Structure:
    """A result's structure: its syntax nodes (parents first, children in written order;
    empty for Text; a TexParagraph's paragraph, runs, words and formulas) and every item the
    library emitted, in its emission order (the order the engine's key ordinals count in;
    for a TexParagraph, display order: line by line, each left to right)."""

    nodes: tuple[SyntaxNode, ...]
    items: tuple[Item, ...]


@dataclass(frozen=True)
class Measurement:
    """An item's box in em of the 10 pt base size: width, height above and depth below
    the first baseline, and the ink bounds (x0, y0, x1, y1; y up); and its Structure
    when the item asked for it and succeeded."""

    status: int
    message: str
    width: float
    height: float
    depth: float
    ink: tuple[float, float, float, float]
    structure: Structure | None = None

    @property
    def ok(self) -> bool:
        return self.status == MeasureStatus.OK


def measure_item(request, structure: bool = False) -> Math | Text | TexParagraph:
    """The measure item that asks a typeset request's question (a
    `palladion.mobject.typeset.TypesetRequest`, or anything with its `kind`, `source`,
    `font_family`, `weight` and `italic`, and for "tex" its `environment` and `markers`): a
    math request's source as `Math`; a text request's source, family, weight and slant as
    `Text`, set on one line; a tex request's source, environment and markers as
    `TexParagraph`. Both providers of an author's structure ask with it
    (`palladion.runner.measure.DaemonMeasure` through the daemon,
    `palladion.glyphs.structure.TypesetToolProvider` through `pld-measure`), so they ask one
    question. A math or tex request's engine is the caller's to check. ValueError for
    another kind."""
    if request.kind == "math":
        return Math(request.source, structure=structure)
    if request.kind == "text":
        return Text(request.source, font=request.font_family, weight=request.weight, italic=request.italic,
                    structure=structure)
    if request.kind == "tex":
        return TexParagraph(request.source, request.environment, tuple(request.markers), structure=structure)
    raise ValueError(f"a measure request is math, text or tex, not {request.kind!r}")


def encode_measure(items: Sequence[Math | Text | TexParagraph]) -> bytes:
    b = flatbuffers.Builder(1024)
    offsets = []
    for item in items:
        if not isinstance(item, (Math, Text, TexParagraph)):
            raise TypeError(f"measure takes Math, Text and TexParagraph, not {type(item).__name__}")
        source = b.CreateString(item.source)
        font = b.CreateString(item.font) if isinstance(item, Text) and item.font else None
        environment = markers = None
        if isinstance(item, TexParagraph):
            if item.environment:
                environment = b.CreateString(item.environment)
            if item.markers:
                if not all(isinstance(m, int) and 0 <= m < 2**32 for m in item.markers):
                    raise ValueError(f"a TexParagraph's markers are uint32 byte offsets, not {item.markers!r}")
                w.MeasureItemStartMarkersVector(b, len(item.markers))
                for m in reversed(item.markers):
                    b.PrependUint32(m)
                markers = b.EndVector()
        w.MeasureItemStart(b)
        w.MeasureItemAddSource(b, source)
        if isinstance(item, TexParagraph):
            w.MeasureItemAddKind(b, w.MeasureKind.TexParagraph)
            if environment is not None:
                w.MeasureItemAddEnvironment(b, environment)
            if markers is not None:
                w.MeasureItemAddMarkers(b, markers)
        elif isinstance(item, Text):
            w.MeasureItemAddKind(b, w.MeasureKind.Text)
            if font is not None:
                w.MeasureItemAddFont(b, font)
            w.MeasureItemAddWeight(b, item.weight)
            w.MeasureItemAddItalic(b, item.italic)
            w.MeasureItemAddWrapWidth(b, item.wrap_width)
        else:
            w.MeasureItemAddKind(b, w.MeasureKind.Math)
        if item.structure:  # unset otherwise: the item is the bytes it was before the flag
            w.MeasureItemAddStructure(b, True)
        offsets.append(w.MeasureItemEnd(b))
    w.MeasureRequestStartItemsVector(b, len(offsets))
    for off in reversed(offsets):
        b.PrependUOffsetTRelative(off)
    items_off = b.EndVector()
    w.MeasureRequestStart(b)
    w.MeasureRequestAddItems(b, items_off)
    b.Finish(w.MeasureRequestEnd(b))
    return bytes(b.Output())


_NONE = 0xFFFFFFFF  # PLD_TS_NONE: no parent, no node, an unknown range
_NODE = struct.Struct("<IIII")  # SyntaxNode
_ITEM = struct.Struct("<IIIff???xffff32sI")  # MeasuredItem


def _structs(table, slot: int, layout: struct.Struct) -> list[tuple]:
    """The elements of a verified table's vector of structs at vtable `slot`, unpacked in
    one pass (a test checks each layout against the schema's)."""
    o = table.Offset(slot)
    if o == 0:
        return []
    start, count = table.Vector(o), table.VectorLen(o)
    return list(layout.iter_unpack(table.Bytes[start:start + count * layout.size]))


def _range(start: int, end: int, what: str) -> tuple[int, int] | None:
    if start == _NONE and end == _NONE:
        return None
    if _NONE in (start, end):
        raise ProtocolError(f"a measure reply whose {what} has a range unknown at one end only")
    return start, end


def _structure(st) -> Structure:
    """A verified MeasureStructure read into values, refused where its indices break what
    the schema states (a kind, a parent or an item's node that names no earlier entry)."""
    t = st._tab
    o = t.Offset(4)
    if o:  # each kind is a string of its own: their lengths cannot sum past the buffer
        start, total = t.Vector(o), 0
        for j in range(t.VectorLen(o)):
            at = start + 4 * j
            total += struct.unpack_from("<I", t.Bytes, at + struct.unpack_from("<I", t.Bytes, at)[0])[0]
            if total >= len(t.Bytes):
                raise ProtocolError("a measure reply whose kind names share their bytes")
    try:
        kinds = [st.Kinds(i).decode("utf-8") for i in range(st.KindsLength())]
    except UnicodeDecodeError as e:
        raise ProtocolError(f"a measure reply with a node kind that is not UTF-8: {e}") from None
    nodes = []
    for i, (parent, start, end, kind) in enumerate(_structs(t, 6, _NODE)):
        if kind >= len(kinds):
            raise ProtocolError(f"a measure reply whose syntax node {i} names kind {kind} of {len(kinds)}")
        if (parent != _NONE) if i == 0 else (parent >= i):
            raise ProtocolError(f"a measure reply whose syntax node {i} does not name an earlier node as its parent")
        nodes.append(SyntaxNode(None if parent == _NONE else parent, _range(start, end, f"syntax node {i}"),
                                kinds[kind]))
    items = []
    for i, (node, start, end, x, y, rule, rectangle, inked, x0, y0, x1, y1, sig, line) in enumerate(
            _structs(t, 8, _ITEM)):
        if node != _NONE and node >= len(nodes):
            raise ProtocolError(f"a measure reply whose item {i} names syntax node {node} of {len(nodes)}")
        items.append(Item(None if node == _NONE else node, _range(start, end, f"item {i}"), (x, y),
                          (x0, y0, x1, y1) if inked else None, rule, sig, rectangle, None if line == _NONE else line))
    return Structure(tuple(nodes), tuple(items))


def decode_measure(payload: bytes) -> list[Measurement]:
    protocol.verified(payload, "MeasureReply")
    reply = w.MeasureReply.GetRootAs(payload, 0)
    out = []
    for i in range(reply.ResultsLength()):
        r = reply.Results(i)
        ink = r.Ink()
        try:
            message = (r.Message() or b"").decode("utf-8")
        except UnicodeDecodeError as e:
            raise ProtocolError(f"a measure reply with a message that is not UTF-8: {e}") from None
        st = r.Structure()
        out.append(Measurement(r.Status(), message, r.Width(), r.Height(), r.Depth(),
                               (ink.X0(), ink.Y0(), ink.X1(), ink.Y1()) if ink else (0.0,) * 4,
                               _structure(st) if st is not None else None))
    return out


# The most stop's last read takes: far more than a daemon's whole reply to a stop
# (Welcome, Queued, Started, Result: a few KiB), so a peer still sending past it is not
# answering the stop.
_LAST_READ = 64 << 10
_DRAWS_WITH = "palladiond: drawing with the package's shaders "  # cpp/daemon/jobs/src/loop_request.cpp


def _above_stdio(fd: int) -> int:
    """`fd`, moved above 2 when it is one of 0-2 (the original closed once moved): a
    child's stdio setup overwrites 0-2, so no descriptor a child inherits may sit there."""
    if fd > 2:
        return fd
    moved = fcntl.fcntl(fd, fcntl.F_DUPFD_CLOEXEC, 3)
    os.close(fd)
    return moved


def _ended(e: OSError) -> Exception:
    """A receive error as _Lost or _Broken. Linux reports ECONNRESET on a Unix socket
    whose peer closed with input unread, and only once every byte it sent has been
    read: an end of stream like EOF."""
    return _Lost() if e.errno == errno.ECONNRESET else _Broken()


def _attested_peer(sock: socket.socket) -> int | None:
    """The pid the kernel records for the other end of a connected Unix socket (the
    process that listened), or None when it names none: the only pid this client
    signals."""
    try:
        pid, _uid = _peer(sock)
    except OSError:
        return None
    return pid if pid > 0 else None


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


# The protocol id (protocol.protocol_id) of the builds before C3's layout_boxes changed
# measure.fbs: the one protocol whose age relative to this client is known. Ids are hashes and
# carry no order, so any other id that is not this client's may be older or newer
# (the daemon's twin is kPredecessorProtocol in cpp/daemon/core/src/server.cpp).
PREDECESSOR_PROTOCOL = "2d3fa6d745aa92912f4f01fe96870b8cbb2533537e8b8d496e59d04c98e0fc78"
PREDECESSOR_NAME = "the protocol from before layout_boxes"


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
    hello_timeout  seconds a daemon has to answer Hello or Withdraw (its loop answers both
                 at once, whatever job runs); one that does not is hung, and only stop()
                 recovers it
    stall_timeout  seconds an answer that has begun may pause before AnswerStalled
    replay       run a replayable job again, once, when its daemon dies running it (call)
    progress     receives ("queued", jobs ahead) and ("started", 0) for each job
    no_edit      nobody waits for a picture of what this client asks for: no master gives way to it
    """

    roots: Roots = field(default_factory=Roots)
    daemon: Path = field(default_factory=default_daemon)
    socket: Path | None = None
    daemon_args: Sequence[str] = ()
    report: Callable[[str], None] = _stderr_report
    start_timeout: float = 60.0
    hello_timeout: float = 30.0
    stall_timeout: float = 30.0
    replay: bool = True
    progress: Callable[[str, int], None] | None = None
    no_edit: bool = False

    def __post_init__(self) -> None:
        self.daemon = Path(self.daemon).resolve()
        self.build_id = build_id_of(self.daemon)
        self.socket = Path(self.socket) if self.socket else socket_path(self.build_id)
        if len(os.fsencode(self.socket)) > MAX_SOCKET_PATH:
            raise DaemonError(f"the socket path {self.socket} is {len(os.fsencode(self.socket))} bytes, over this "
                              f"platform's limit of {MAX_SOCKET_PATH}: set PALLADION_RUNTIME_DIR to a shorter "
                              "directory")
        self.pid: int | None = None          # the daemon's, from the handshake: for reports only
        self.jobs: tuple[str, ...] = ()      # the jobs it serves
        self.replayable: tuple[str, ...] = ()  # those it may run again after dying (jobs.h Replay)
        self.started: list[int] = []         # pids of daemons this client started
        self._sock: socket.socket | None = None
        self._rbuf = bytearray()  # bytes received and not yet taken as a whole frame
        self._request = 0
        self._in_flight: str | None = None  # the job whose call holds the connection

    # -------------------------------------------------------------- connection

    def connect(self) -> Client:
        """Connects to the daemon, starting it if nobody listens. Idempotent."""
        self._check_runtime_dir(create=False)
        for _ in range(5):
            if self._sock is not None:
                return self
            sock = self._try_connect() or self._start()
            if sock is None:
                time.sleep(0.05)  # it died between listening and answering; look again
                continue
            answered = self._handshake(sock)
            if answered is None:
                raise DaemonError(f"{self._unresponsive('Hello')}; nothing was killed") from None
            if not answered:
                time.sleep(0.05)
        raise DaemonError(f"no daemon answered at {self.socket}; see {self._log_path()}")

    def close(self) -> None:
        if self._sock is not None:
            self._sock.close()
            self._sock = None
        self._rbuf.clear()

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
        """A connection to the socket, None when nobody listens there. A listener that
        accepts nothing within hello_timeout (its backlog is full: on Linux a connect
        then waits, or fails with EAGAIN) is unresponsive, not dead: DaemonError."""
        end = time.monotonic() + self.hello_timeout
        while True:
            left = end - time.monotonic()
            if left <= 0:
                raise DaemonError(f"{self._unresponsive('a connection')}; nothing was killed")
            s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            try:
                s.settimeout(left)
                s.connect(str(self.socket))
                s.settimeout(None)
                break
            except TimeoutError:
                s.close()
            except BlockingIOError:
                s.close()
                time.sleep(min(0.02, left))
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
        lock_path = self.socket.with_name(self.socket.name + ".lock")
        lock = os.open(lock_path, os.O_WRONLY | os.O_CREAT | os.O_APPEND | os.O_CLOEXEC, 0o600)
        try:
            lock = _above_stdio(lock)
            fcntl.flock(lock, fcntl.LOCK_EX)
            sock = self._try_connect()
            if sock is not None:
                return sock  # another client started it while we waited for the lock
            stale = os.path.lexists(self.socket)
            if stale:
                os.unlink(self.socket)
            pid, limit = self._spawn(lock)
            self.started.append(pid)
            found = f"found no daemon listening at {self.socket} (removed its stale socket); " if stale else ""
            self.report(f"{found}started palladiond pid {pid} (build {self.build_id[:16]}) at {self.socket}{limit}")
            return self._try_connect()
        finally:
            os.close(lock)

    def _spawn(self, lock_fd: int) -> tuple[int, str]:
        """Starts `palladiond --detach` holding the start lock: the child keeps the locked
        descriptor until its socket listens, so the lock passes to it and is released by
        publication or by its death, not by this process giving up. Returns the daemon's pid
        and, for the start line, the idle limit its ready line names, with its source."""
        r, wfd = os.pipe()
        try:
            wfd = _above_stdio(wfd)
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
            m = re.fullmatch(rb"ready (\d+)(?: idle-exit (\d+) (\S+))?\n", line)
            if not m:
                raise DaemonError(f"palladiond's ready line is {line!r}")
            return int(m.group(1)), idle_limit(m.group(2), m.group(3))
        finally:
            os.close(r)
            if wfd >= 0:
                os.close(wfd)

    def _log_tail(self) -> str:
        try:
            return self._log_path().read_text(errors="replace")[-2000:].strip()
        except OSError:
            return "(no log)"

    def _lost_the_gpu(self) -> str:
        """Where the daemon that just went away wrote that its GPU was lost: that, and the shaders of the
        author's that it drew with, which may have asked too much of it. Or that its work stood still there, and why."""
        drew = lost = ""
        stalled: list[str] = []
        for line in self._log_tail().splitlines():
            if ": serving build " in line:
                drew = lost = ""
                stalled = []
            if line.startswith(_DRAWS_WITH):
                drew = f" while it drew with the shaders {line[len(_DRAWS_WITH):]}"
            if line.startswith("[gpu] device lost: "):
                lost = line
            if line.startswith("[gpu][") and ("] watchdog: " in line or "] the machine is short of memory" in line):
                stalled.append(line)
        if stalled and not lost:
            return f"; its work on the GPU stood still{drew} ({' '.join(stalled)})"
        return f"; it lost the GPU{drew} ({lost})" if lost else ""

    def _handshake(self, sock: socket.socket) -> bool | None:
        """True when connected; False when the daemon vanished mid-handshake; None when
        it did not answer within hello_timeout."""
        self._sock = sock
        try:
            peer_pid, _uid = _peer(sock)
            self._send(protocol.hello(self.build_id, f"python pid {os.getpid()}", self.no_edit))
            answer = self._recv_message(time.monotonic() + self.hello_timeout)
        except ProtocolError:
            self.close()
            raise
        except (_Lost, _Broken, _SendFailed):
            self.close()
            return False
        except (_Timeout, _SendStalled):
            self.close()
            return None
        if isinstance(answer, protocol.Refused):
            self.close()
            raise BuildMismatch(f"the daemon at {self.socket} refused this client: {answer.reason}"
                                + self._skew(answer.build_id, answer.protocol))
        if not isinstance(answer, protocol.Welcome):
            self.close()
            raise ProtocolError(f"the daemon answered Hello with {answer!r}")
        if answer.build_id != self.build_id or answer.protocol != protocol.protocol_id():
            self.close()
            raise BuildMismatch(f"the daemon at {self.socket} is build {answer.build_id}, protocol "
                                f"{answer.protocol}; this client wants build {self.build_id}, protocol "
                                f"{protocol.protocol_id()}" + self._skew(answer.build_id, answer.protocol))
        if answer.pid != peer_pid:
            self.close()
            raise DaemonError(f"the daemon at {self.socket} says it is pid {answer.pid}, but the socket's peer is "
                              f"pid {peer_pid}")
        self.pid, self.jobs, self.replayable = answer.pid, answer.jobs, answer.replayable
        return True

    def _skew(self, their_build: str, their_protocol: str) -> str:
        """What to do about a daemon whose protocol is not this client's, appended to the
        refusal ("" when the protocols agree and only the builds differ). The side that is
        older is named only for the known predecessor; for any other id it cannot be told."""
        mine = protocol.protocol_id()
        if their_protocol == mine:
            return ""
        if their_protocol == PREDECESSOR_PROTOCOL:
            where = (f"{self.daemon} is that older build (its binary predates this client's schemas): rebuild "
                     f"palladiond from this checkout (cmake --build --preset release) or set $PALLADION_DAEMON to "
                     "one built from it"
                     if their_build == self.build_id else
                     f"use a palladiond built from this client's checkout (this client's is {self.daemon})")
            return (f". It speaks {PREDECESSOR_NAME} ({their_protocol}) and this client speaks {mine}, so the "
                    f"daemon is the older side: {where}, and restart the daemon from that build: a new Client "
                    "without a socket override starts it at that build's own socket (this Client keeps the old "
                    "build's id and socket; the old daemon is left as it is)")
        return (f". It speaks protocol {their_protocol} and this client speaks {mine}; neither is a protocol whose "
                "age this client knows, so it cannot tell which side is older: use a client and a palladiond "
                "from the same checkout and build, and restart the daemon from that build")

    def _unresponsive(self, what: str) -> str:
        """Names a daemon that does not answer, and what recovers it."""
        return (f"palladiond at {self.socket} (build {self.build_id}) did not answer {what} within "
                f"{self.hello_timeout} s: its loop is hung, a daemon defect (see {self._log_path()}). Only an "
                "explicit stop recovers it: Client.stop(), or `palladion daemon stop`")

    # ------------------------------------------------------------------- frames

    def _send(self, data: bytes) -> None:
        """Writes all of `data`; each write may wait stall_timeout for progress
        (_SendStalled), and a failed write raises _SendFailed. Nothing is written for
        empty data."""
        assert self._sock is not None
        view, sent = memoryview(data), 0
        self._sock.settimeout(self.stall_timeout)
        try:
            while sent < len(view):
                sent += self._sock.send(view[sent:])
        except TimeoutError:
            raise _SendStalled() from None
        except OSError as e:
            raise _SendFailed() from e

    def _fill(self, need: int, end: float | None, stall: float | None = None) -> None:
        """Receives until `need` bytes are buffered. Past `end` raises _Timeout; with no
        byte for `stall` seconds raises _Stalled; at the end of the stream _Lost, on any
        other failure _Broken. What arrived stays buffered either way."""
        assert self._sock is not None
        while len(self._rbuf) < need:
            if end is not None:
                left = end - time.monotonic()
                if left <= 0:
                    raise _Timeout()
                self._sock.settimeout(left)
            else:
                self._sock.settimeout(stall)
            try:
                chunk = self._sock.recv(min(max(need - len(self._rbuf), 1 << 16), 1 << 24))
            except TimeoutError:
                raise (_Timeout() if end is not None else _Stalled()) from None
            except OSError as e:
                raise _ended(e) from e
            if not chunk:
                raise _Lost()
            self._rbuf += chunk

    def _recv_frame(self, end: float | None, expect: tuple[int, int] | None = None,
                    stall: float | None = None) -> bytes:
        """A whole frame's body, taken from the buffer only once complete. Its header is
        checked (and must be `expect`, a resource of a given size, when given, else a
        message) before its body is waited for."""
        self._fill(protocol.HEADER.size, end, stall)
        length, _kind = protocol.check_header(bytes(self._rbuf[:protocol.HEADER.size]), expect)
        self._fill(protocol.HEADER.size + length, end, stall)
        body = bytes(self._rbuf[protocol.HEADER.size:protocol.HEADER.size + length])
        del self._rbuf[:protocol.HEADER.size + length]
        return body

    def _recv_message(self, end: float | None, stall: float | None = None):
        return protocol.parse(self._recv_frame(end, None, stall))

    def _answer_begun(self) -> bool:
        """The deadline rule, on bytes: any byte past the last complete frame taken (the
        Started, or the frame before this client's last turn) means the daemon's next frame
        has begun, since the daemon sends nothing while this client holds the turn. One read
        without blocking decides, so a peer that never stops sending cannot hold the check;
        the rest is read as the frame. End of stream with nothing buffered raises _Lost."""
        assert self._sock is not None
        self._sock.setblocking(False)
        try:
            chunk = self._sock.recv(1 << 16)
        except BlockingIOError:
            return bool(self._rbuf)
        except OSError as e:
            if self._rbuf:
                return True
            raise _ended(e) from e
        finally:
            self._sock.setblocking(True)
        if not chunk and not self._rbuf:
            raise _Lost()
        self._rbuf += chunk  # what arrived is the Result's beginning; a loss shows when it is read
        return True

    # --------------------------------------------------------------------- jobs

    def call(self, job: str, payload: bytes = b"", resources: Iterable[bytes] = (), *,
             deadline: float | None = None, queue_timeout: float | None = None,
             on_call: Callable[[SessionCall], bytes] | None = None) -> Reply:
        """Runs a job and returns its reply.

        deadline       seconds the daemon may hold the turn: from its announcement that the
                       job started, and from the end of each turn this client sends in the
                       job's session, to the first byte of the daemon's next frame. Past it,
                       unless a byte of that frame has arrived, this client kills the daemon,
                       starts another and raises DeadlineExceeded. A handler's own time is
                       never on it. None waits for ever.
        queue_timeout  seconds the job may wait in the queue; past it the request is
                       withdrawn and QueueTimeout raised once the daemon confirms it never
                       started (if it started meanwhile, it runs on under `deadline`).
        on_call        answers the calls of a job that calls its client (a session job,
                       contract Y8): given a SessionCall, it may ask queries and returns the
                       answer's bytes. If it raises, the session is ended by closing the
                       connection, and SessionEnded is raised from what it raised.

        A job whose daemon goes away before its Started ran nothing and is sent again. One
        whose daemon goes away after its Started is run again once if it is replayable
        (jobs.h, Replay::Yes), was not withdrawn and made no call to this client; otherwise,
        or when it loses a second daemon, DaemonDied. Every restart and every replay is
        reported. While a call is in flight this client's connection is its own: a call made
        on it meanwhile (from a handler or a progress callback) raises ReentrantCall here,
        and the call in flight goes on.
        """
        reply = self._call(job, payload, tuple(resources), deadline, queue_timeout, lost_is_done=False,
                           on_call=on_call)
        assert reply is not None
        return reply

    def _call(self, job: str, payload: bytes, resources: tuple[bytes, ...], deadline: float | None,
              queue_timeout: float | None, *, lost_is_done: bool,
              on_call: Callable[[SessionCall], bytes] | None = None) -> Reply | None:
        if self._in_flight is not None:
            raise ReentrantCall(f"job {job} was asked of this client while its job {self._in_flight} is in flight: "
                                "the connection is reserved for that job until its Result. Nothing was sent; use a "
                                "separate Client")
        self._in_flight = job
        try:
            return self._call_reserved(job, payload, resources, deadline, queue_timeout, lost_is_done=lost_is_done,
                                       on_call=on_call)
        finally:
            self._in_flight = None

    def _call_reserved(self, job: str, payload: bytes, resources: tuple[bytes, ...], deadline: float | None,
                       queue_timeout: float | None, *, lost_is_done: bool,
                       on_call: Callable[[SessionCall], bytes] | None) -> Reply | None:
        roots = self.roots.wire()
        lost_queued = 0
        died_running: list[int | None] = []  # the daemons that went away while running this job
        while True:
            self.connect()
            self._request += 1
            request = self._request
            # Encoded before anything is sent: a request over the limits raises ProtocolError
            # here, plainly, and was never sent.
            submit = protocol.submit(request, job, roots, payload, [len(r) for r in resources])
            headers = [protocol.header(protocol.RESOURCE, len(r)) for r in resources]
            try:
                try:
                    self._send(submit)
                    for h, r in zip(headers, resources):
                        self._send(h)
                        self._send(r)
                except _SendFailed:
                    self._after_failed_send(job, request)  # raises _Lost when it ran nothing
                return self._await(job, request, deadline, queue_timeout, on_call)
            except _SendStalled:
                self.close()
                self.report(f"sending job {job} to palladiond at {self.socket} stopped making progress for "
                            f"{self.stall_timeout} s; nothing was killed")
                raise OutcomeUnknown(f"sending job {job} to palladiond at {self.socket} (build {self.build_id}) "
                                     f"stopped making progress for {self.stall_timeout} s: the daemon is not reading. "
                                     "Whether the job ran is unknown; it is not sent again, and nothing was killed. "
                                     "If the daemon is hung, an explicit stop recovers it: Client.stop(), or "
                                     "`palladion daemon stop`") from None
            except ProtocolError as e:
                self.close()
                raise OutcomeUnknown(f"palladiond broke the protocol while job {job} was in flight ({e}); whether it "
                                     "ran is unknown, and it is not sent again") from e
            except _Broken:
                self.close()
                raise OutcomeUnknown(f"the connection to palladiond failed while job {job} was in flight (not the "
                                     "daemon's end of stream); whether it ran is unknown, and it is not sent "
                                     "again") from None
            except DeadlineExceeded as e:
                if died_running:
                    raise DeadlineExceeded(f"{e}; this was its replay after palladiond pid {died_running[0]} went "
                                           "away running it") from None
                raise
            except (_Lost, _LostRunning) as e:
                dead = self.pid
                self.close()
                ran = isinstance(e, _LostRunning)
                if lost_is_done:
                    self.report(f"palladiond pid {dead} went away while job {job} {'ran' if ran else 'was queued'}: "
                                "it is down, as asked")
                    return None
                if not ran:
                    lost_queued += 1
                    if lost_queued > 3:
                        raise DaemonError(f"the daemon at {self.socket} went away {lost_queued} times before job "
                                          f"{job} started; see {self._log_path()}") from None
                    self.report(f"palladiond pid {dead} went away while job {job} was queued; it never started, so "
                                "sending it again")
                    continue
                died_running.append(dead)
                lost = self._lost_the_gpu()
                if (len(died_running) == 1 and self.replay and job in self.replayable and not e.withdrawn
                        and not e.turned):
                    self.report(f"palladiond pid {dead} went away while running job {job}, which may have executed; "
                                f"the job is replayable, so running it again{lost}")
                    continue
                self.connect()  # the daemon others need; its start is reported
                if len(died_running) > 1:
                    why = f"it was the replay of a run that palladiond pid {died_running[0]} went away running"
                elif e.turned:
                    why = "it had called this client, and a job that has called its client is never sent again"
                elif e.withdrawn:
                    why = "its caller had withdrawn it"
                elif not self.replay:
                    why = "this client does not replay jobs"
                else:
                    why = "the job is not replayable"
                raise DaemonDied(f"palladiond pid {dead} went away while running job {job}{lost}; not run again: {why}; "
                                 f"see {self._log_path()}") from None

    def _await(self, job: str, request: int, deadline: float | None, queue_timeout: float | None,
               on_call: Callable[[SessionCall], bytes] | None = None) -> Reply:
        """Waits for the job's answer. Raises _Lost if the stream ends before the job's
        Started, when it ran nothing (the daemon runs a job only once its Started is on
        the socket), and _LostRunning if it ends after."""
        queued_until = time.monotonic() + queue_timeout if queue_timeout is not None else None
        withdrawing = False
        while True:
            try:
                msg = self._recv_message(queued_until)
            except _Lost:
                if not withdrawing:
                    raise
                self.close()
                self.connect()
                raise QueueTimeout(f"job {job} waited in the queue for {queue_timeout} s and was withdrawn; the "
                                   "daemon went away before it started, so it ran nothing, and it is not sent "
                                   "again") from None
            except _Timeout:
                if not withdrawing:
                    try:
                        self._send(protocol.withdraw(request))  # the daemon decides: Withdrawn, or Started
                    except (_SendFailed, _SendStalled):
                        pass  # what it sent before is still to be read; the wait below is bounded
                    withdrawing = True
                    queued_until = time.monotonic() + self.hello_timeout
                    continue
                self.close()  # if the daemon ever reads again, this withdraws what it still has queued
                raise OutcomeUnknown(f"job {job} was being withdrawn; {self._unresponsive('the Withdraw')}. Whether "
                                     "the job ran is unknown; it is not sent again, and nothing was killed")
            if isinstance(msg, protocol.Queued) and msg.request == request:
                self._progress("queued", msg.ahead)
                continue
            if isinstance(msg, protocol.Started) and msg.request == request:
                started_at = time.monotonic()  # the deadline runs from here, whatever the callback does
                self._progress("started", 0)
                return self._await_started(job, request, deadline, started_at, withdrawing, on_call)
            if isinstance(msg, protocol.Result) and msg.request == request:
                if msg.status == w.JobStatus.Withdrawn:
                    raise QueueTimeout(f"job {job} waited in the queue of palladiond at {self.socket} (build "
                                       f"{self.build_id}) for {queue_timeout} s; withdrawn before it started. If the "
                                       "job ahead of it is hung, an explicit stop recovers the daemon: "
                                       "Client.stop(), or `palladion daemon stop`")
                return self._finish(job, msg)
            self._unexpected(msg, request)

    def _progress(self, what: str, ahead: int) -> None:
        """Calls the progress callback. If it raises, or is interrupted, the call is
        abandoned: its connection is closed (which withdraws a job still queued; a
        started job runs on unanswered), and nothing is sent again."""
        if self.progress is None:
            return
        try:
            self.progress(what, ahead)
        except BaseException:
            self.close()
            raise

    def _after_failed_send(self, job: str, request: int) -> None:
        """A write failed while the request was being sent. The daemon may have had the
        whole request (a final empty resource completes it at its header), run it and
        gone. Drains what it sent: a drained end of stream with nothing but the request's
        Queued in it means it ran nothing (_Lost, so it is resent); anything else (its
        Started, then its Result; any other message, before or after the Started; a
        protocol error from either side; a drain cut short) is OutcomeUnknown, with the
        protocol error as its cause, and it is not sent again."""
        started = False
        cause: ProtocolError | None = None
        try:
            while True:
                msg = self._recv_message(time.monotonic() + self.stall_timeout)
                ours = getattr(msg, "request", None) == request
                if not started and ours and isinstance(msg, protocol.Queued):
                    continue
                if not started and ours and isinstance(msg, protocol.Started):
                    started = True
                    continue
                if started and ours and isinstance(msg, protocol.Result):
                    break  # the job is over; its answer, unread, cannot be told from a loss
                if isinstance(msg, protocol.ErrorMessage):
                    cause = ProtocolError(f"the daemon refused request {request}: {msg.message}")
                else:
                    cause = ProtocolError(f"unexpected {msg!r} while waiting for request {request}")
                break
        except _Lost:
            if not started:
                raise
        except (_Timeout, _Broken):
            pass
        except ProtocolError as e:
            cause = e
        self.close()
        if started:
            seen = "the job had started" + (f", and then the daemon broke the protocol ({cause})" if cause else "")
        elif cause is not None:
            seen = f"what the daemon sent broke the protocol ({cause})"
        else:
            seen = "what the daemon sent could not be read to its end"
        self.report(f"a write to palladiond at {self.socket} failed while job {job} was being sent, and {seen}")
        raise OutcomeUnknown(f"a write to palladiond at {self.socket} failed while job {job} was being sent, and "
                             f"{seen}; whether it ran is unknown, and it is not sent again") from cause

    def _await_started(self, job: str, request: int, deadline: float | None, started_at: float,
                       withdrawn: bool, on_call: Callable[[SessionCall], bytes] | None = None) -> Reply:
        """From the job's Started to its Result. A session job's calls arrive in between:
        each is handed to `on_call`, whose answer is sent back. Started is irreversible
        here: every loss from now on reports a started job, which is never sent as one that
        ran nothing; and once a call has arrived the job is never sent again at all."""
        turned = False
        try:
            held_from = started_at  # the daemon holds the turn from here
            expected = 1
            try:
                while True:
                    msg = self._await_daemon_turn(job, deadline, held_from)
                    if isinstance(msg, protocol.Result) and msg.request == request:
                        return self._finish(job, msg)
                    if not (isinstance(msg, protocol.Call) and msg.request == request):
                        self._unexpected(msg, request)
                    turned = True
                    if msg.call != expected or not msg.grant:
                        raise self._session_broken(job, f"the daemon sent call {msg.call} (grant {msg.grant}) where "
                                                        f"call {expected} was due")
                    if on_call is None:
                        raise self._session_broken(job, f"job {job} called its client (call {msg.call}), and this call "
                                                        "has no on_call handler to answer it")
                    expected += 1
                    call = SessionCall(self, job, request, msg, deadline)
                    try:
                        answer = on_call(call)
                    except _SessionAbort as abort:
                        if isinstance(abort.error, _ResultArrived):
                            return self._finish(job, abort.error.result)
                        raise abort.error from None
                    except Exception as e:
                        raise self._session_broken(job, f"the handler of call {msg.call} raised {e!r} before it "
                                                        "answered") from e
                    finally:
                        call.answered = True  # whatever ended the handler, the call takes no more queries
                    if not isinstance(answer, (bytes, bytearray, memoryview)):
                        raise self._session_broken(job, f"the handler of call {msg.call} returned "
                                                        f"{type(answer).__name__}, not bytes")
                    self._send_turn(job, protocol.turn(request, msg.call, call._grant, bytes(answer)))
                    held_from = time.monotonic()  # the daemon holds the turn again
            except _Stalled:
                raise self._stalled(job) from None
            except _Lost:
                raise _LostRunning(withdrawn, turned) from None
            except _SendFailed:
                return self._after_failed_turn(job, request)
            except _Broken:
                if not turned:
                    raise
                raise self._session_broken(job, "the connection failed (not the daemon's end of stream)") from None
            except _SendStalled:
                raise self._session_broken(job, f"a turn made no progress for {self.stall_timeout} s: the daemon is "
                                                "not reading") from None
            except ProtocolError as e:
                if not turned:
                    raise
                raise self._session_broken(job, f"the daemon broke the protocol ({e})") from e
        except BaseException:
            if turned:  # the session failed after a call: a late turn of it must never meet the next job
                self.close()
            raise

    def _await_daemon_turn(self, job: str, deadline: float | None, held_from: float):
        """The daemon's next frame, while the daemon holds the turn. FD14's rule, on bytes:
        the deadline, counted from `held_from` (Started, or the end of this client's last
        turn), bounds the wait for the frame's first byte; with none received at the
        deadline the job is still ours, and this client kills. Once a byte has arrived the
        rest is bounded only by stall_timeout without progress (AnswerStalled), and
        nothing is killed."""
        run_until = held_from + deadline if deadline is not None else None
        try:
            self._fill(1, run_until)
        except _Timeout:
            if not self._answer_begun():
                self._kill(f"job {job} passed its deadline of {deadline} s while the daemon held the turn")
                raise DeadlineExceeded(f"job {job} passed its deadline of {deadline} s while the daemon held the "
                                       f"turn; palladiond pid {self.pid} replaces the one killed") from None
        return self._recv_message(None, self.stall_timeout)

    def _send_turn(self, job: str, data: bytes) -> None:
        """Writes a turn whole. Its failures (_SendFailed, _SendStalled) are a started job's:
        _await_started reports them so, and never as a job that ran nothing."""
        self._send(data)

    def _session_broken(self, job: str, why: str) -> SessionEnded:
        """Closes the connection, which ends the session in the daemon, and names why."""
        pid = self.pid
        self.close()
        self.report(f"ended the session of job {job} on palladiond pid {pid}: {why}")
        return SessionEnded(f"the session of job {job} ended: {why}. The job had started; it is not sent again, and "
                            "nothing was killed")

    def _after_failed_turn(self, job: str, request: int) -> Reply:
        """A turn could not be written after the job started. The daemon may have answered
        first (a turn it refused ends the job, and its Result says why): what it sent is
        read, and its Result for this request, if there, is the outcome. Otherwise the
        session is over, reported as a started job's."""
        try:
            while True:
                msg = self._recv_message(time.monotonic() + self.stall_timeout)
                if isinstance(msg, protocol.Result) and msg.request == request:
                    try:
                        return self._finish(job, msg)
                    finally:
                        self.close()  # a write on it failed: the connection is not used again
        except (_Lost, _Broken, _Timeout, _Stalled, ProtocolError):
            pass
        raise self._session_broken(job, "a turn could not be written (the connection failed) and no Result followed")

    def _finish(self, job: str, msg: protocol.Result) -> Reply:
        # The job is over, so no deadline applies to its resources: only the stall bound.
        try:
            resources = tuple(self._recv_frame(None, (protocol.RESOURCE, size), self.stall_timeout)
                              for size in msg.resources)
        except _Stalled:
            raise self._stalled(job) from None
        if msg.status != w.JobStatus.Ok:
            raise JobFailed(job, msg.status, msg.message)
        return Reply(msg.payload, resources)

    def _stalled(self, job: str) -> AnswerStalled:
        pid = self.pid
        self.close()
        self.report(f"job {job}'s answer from palladiond pid {pid} began and then stopped for "
                    f"{self.stall_timeout} s; the job is over, so nothing was killed")
        return AnswerStalled(f"job {job}'s answer began and then stopped for {self.stall_timeout} s; nothing was "
                             "killed")

    def _unexpected(self, msg, request: int):
        if isinstance(msg, protocol.ErrorMessage):
            raise ProtocolError(f"the daemon refused request {request}: {msg.message}")
        raise ProtocolError(f"unexpected {msg!r} while waiting for request {request}")

    def _kill(self, why: str) -> None:
        """Kills the daemon running this client's job, waits until it is gone, and starts
        another. Reached only with the connection open and not a byte of the Result
        received, so the process at the other end of this connection (the kernel names
        it; no message can redirect the signal) is the daemon still running our job: it
        admits the next job only once the Result's first byte is written. Nothing runs
        between that check and the signal; the report follows."""
        assert self._sock is not None
        pid = _attested_peer(self._sock)
        if pid is None:
            self.close()
            raise DaemonError(f"job past its deadline on palladiond at {self.socket}, but the kernel does not name "
                              "the process at the other end of the connection: nothing was killed")
        try:
            os.kill(pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        self.report(f"killed palladiond pid {pid}: {why}")
        try:
            while True:
                self._recv_frame(time.monotonic() + 30.0)  # until the connection closes
        except (_Lost, _Broken, ProtocolError):
            pass
        except _Timeout:
            raise DaemonError(f"palladiond pid {pid} still holds the connection 30 s after SIGKILL") from None
        self.close()
        self.connect()

    def stop(self, wait: float = 10.0) -> None:
        """Stops the daemon at this client's socket, responsive or hung, within one budget
        of `wait` seconds for connecting, asking and waiting. It asks the daemon to shut
        down (after the jobs queued ahead) on a connection of its own; that connection's
        end of stream means the daemon exited, and is reported. If the budget runs out
        with the connection still open, it kills the process at the other end of it, as
        the kernel names it, at once. A daemon of another build refuses, and is reported,
        not killed; so is a peer that welcomes the stop as another build, protocol or pid,
        and a process the kernel does not name is not killed either. It starts nothing.
        An explicit act of whoever runs it, so FD14's deadline rule does not bind it;
        whatever it interrupts loses its daemon (contract Y8)."""
        if self._in_flight is not None:
            raise ReentrantCall(f"stop was asked of this client while its job {self._in_flight} is in flight; "
                                "nothing was sent: use a separate Client")
        self.close()
        self._check_runtime_dir(create=False)
        end = time.monotonic() + wait
        sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        try:
            sock.settimeout(wait)
            sock.connect(str(self.socket))
        except (FileNotFoundError, ConnectionRefusedError):
            sock.close()
            self.report(f"no palladiond listens at {self.socket}: nothing to stop")
            return
        except OSError as e:
            sock.close()
            raise DaemonError(f"cannot connect to {self.socket} within {wait} s to stop it ({e}); nothing was "
                              "killed") from None
        self._sock = sock
        try:
            pid = _attested_peer(sock)
            if pid is None or _peer(sock)[1] != os.getuid():
                raise DaemonError(f"cannot tell which process of this user listens at {self.socket}; nothing was "
                                  "killed")
            left = end - time.monotonic()
            if left > 0:
                try:  # pipelined: a hung loop reads neither, and the wait below still ends
                    sock.settimeout(left)
                    sock.sendall(protocol.hello(self.build_id, f"python pid {os.getpid()} (stop)")
                                 + protocol.submit(1, "shutdown", {}, b"", []))
                except OSError:
                    pass  # timed out, or the peer is gone: what it sent and its end of stream are read below
            if self._stop_answers(pid, end):
                self.report(f"stopped palladiond pid {pid} at {self.socket}")
                return
            self._stop_at_expiry(pid, wait)
        finally:
            self.close()

    def _stop_answers(self, pid: int, end: float) -> bool:
        """Takes the daemon's answers to stop until `end`: True at its drained end of
        stream (it exited), False when the time is up. A refusal, or a Welcome of another
        build or protocol, raises BuildMismatch; a Welcome whose pid is not the attested
        `pid`, a protocol error or a broken connection DaemonError; nothing is killed."""
        while True:
            try:
                msg = self._recv_message(end)
            except _Lost:
                return True
            except _Timeout:
                return False
            except (_Broken, ProtocolError) as e:
                raise DaemonError(f"the connection to palladiond pid {pid} at {self.socket} failed while stopping "
                                  f"it ({e!r}); nothing was killed") from None
            if isinstance(msg, protocol.Refused):
                self.report(f"palladiond pid {pid} at {self.socket} is build {msg.build_id} and refused this "
                            f"client: {msg.reason}; nothing was killed")
                raise BuildMismatch(f"palladiond at {self.socket} is build {msg.build_id}, not this client's "
                                    f"{self.build_id}: {msg.reason}; it was not stopped"
                                    + self._skew(msg.build_id, msg.protocol))
            if isinstance(msg, protocol.ErrorMessage):
                raise DaemonError(f"palladiond pid {pid} at {self.socket} refused the stop: {msg.message}; nothing "
                                  "was killed")
            if isinstance(msg, protocol.Welcome):  # checked as _handshake checks it
                if msg.build_id != self.build_id or msg.protocol != protocol.protocol_id():
                    self.report(f"palladiond pid {pid} at {self.socket} is build {msg.build_id}, protocol "
                                f"{msg.protocol}; nothing was killed")
                    raise BuildMismatch(f"palladiond at {self.socket} is build {msg.build_id}, protocol "
                                        f"{msg.protocol}; this client wants build {self.build_id}, protocol "
                                        f"{protocol.protocol_id()}; it was not stopped"
                                        + self._skew(msg.build_id, msg.protocol))
                if msg.pid != pid:
                    self.report(f"the process at {self.socket} (pid {pid}) says it is pid {msg.pid}; nothing was "
                                "killed")
                    raise DaemonError(f"the daemon at {self.socket} says it is pid {msg.pid}, but the socket's peer "
                                      f"is pid {pid}; nothing was killed")

    def _stop_at_expiry(self, pid: int, wait: float) -> None:
        """The budget is spent and the connection is open. What arrived last is taken
        without blocking and answered as above; an incomplete reply left over is reported
        and kills nothing, as does a peer still sending past _LAST_READ bytes; only
        genuine silence on the open connection, with nothing left unread, whose peer the
        kernel still names as `pid`, earns the SIGKILL."""
        assert self._sock is not None
        ended = broken = False
        took = 0
        self._sock.setblocking(False)
        try:
            while took < _LAST_READ:
                chunk = self._sock.recv(min(1 << 16, _LAST_READ - took))
                if not chunk:
                    ended = True
                    break
                self._rbuf += chunk
                took += len(chunk)
        except (BlockingIOError, InterruptedError):
            pass
        except OSError as e:
            ended, broken = e.errno == errno.ECONNRESET, e.errno != errno.ECONNRESET
        finally:
            self._sock.setblocking(True)
        self._stop_answers(pid, time.monotonic())  # what is complete in the buffer: a refusal raises
        if took >= _LAST_READ:
            self.report(f"palladiond pid {pid} at {self.socket} was still sending when the stop expired (over "
                        f"{_LAST_READ} bytes): its response is indeterminate; nothing was killed")
            raise DaemonError(f"palladiond at {self.socket} was still sending when the stop expired: its response "
                              "is indeterminate; nothing was killed")
        if self._rbuf:
            self.report(f"palladiond pid {pid} at {self.socket} left an incomplete reply to the stop "
                        f"({len(self._rbuf)} bytes): its response is indeterminate; nothing was killed")
            raise DaemonError(f"the reply of palladiond at {self.socket} to the stop is incomplete; nothing was "
                              "killed")
        if ended:
            self.report(f"stopped palladiond pid {pid} at {self.socket}")
            return
        if broken:
            self.report(f"the connection to palladiond pid {pid} at {self.socket} failed as the stop expired: its "
                        "peer is no longer attested; nothing was killed")
            raise DaemonError(f"cannot attest the process at {self.socket} to stop it; nothing was killed")
        try:
            os.kill(pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        self.report(f"killed palladiond pid {pid} at {self.socket}: it did not stop within {wait} s (stop)")
        try:
            while True:
                self._recv_frame(time.monotonic() + 30.0)  # until the connection closes
        except (_Lost, _Broken, ProtocolError):
            pass
        except _Timeout:
            raise DaemonError(f"palladiond pid {pid} still holds the connection 30 s after SIGKILL") from None

    def measure(self, items: Sequence[Math | Text | TexParagraph], *, deadline: float | None = 60.0) -> list[Measurement]:
        """Intrinsic sizes through the typesetting library, cached under the cache root."""
        if self.roots.cache is None:
            raise ValueError("measure needs a cache root: Client(roots=Roots.for_project(...))")
        return decode_measure(self.call("measure", encode_measure(items), deadline=deadline).payload)

    def import_svg(self, file: bytes, *, width: float | None = None, height: float | None = None,
                   deadline: float | None = 150.0) -> vector.SvgPicture:
        """The parts of an SVG file (its bytes; compressed or not), as nodes to make objects of. What it draws
        is made as wide as `width` or as high as `height`, in scene units, and 2 high with neither, as
        Manim's SVGMobject. JobFailed whose message begins with "SVG_UNREADABLE: " where the file can't be
        read, or draws nothing that has the size asked for."""
        from . import vector

        return vector.decode_import(self.call("import_svg", vector.encode_import(width, height), (file,),
                                              deadline=deadline).resources)

    def trace_picture(self, file: bytes, labels: bytes | None = None, *, deadline: float | None = 150.0, **how) -> bytes:
        """A picture file (PNG, JPEG, WebP or GIF; its bytes) as an SVG file: its areas closed, its lines as strokes
        along their middle. `labels` is another picture of its size, and `how` what `vector.encode_trace` takes. JobFailed
        whose message begins with "PICTURE_UNREADABLE: " where there is nothing to trace."""
        from . import vector

        given = (file,) if labels is None else (file, labels)
        return vector.decode_trace(self.call("trace_picture", vector.encode_trace(**how), given, deadline=deadline).resources)

    def shape(self, op: str, paths: Sequence[vector.Path], *, distance: float = 0.0, join: str = "round",
              miter_limit: float = 4.0, radii: float | Sequence[float] = (),
              deadline: float | None = 150.0) -> vector.Shape:
        """An operation on filled paths, with exact curves. `op` is "union", "intersection", "difference" (the
        first without the others) or "exclusion" of any number of them; or, of one, "outset" by
        `distance` (inward below 0), with `join` "round", "bevel" or "miter" at the corners that open; or
        "round", its corners by `radii`: one for all, or one for each of `Shape.corners` in their order.
        JobFailed whose message begins with "SHAPE_OP_FAILED: " where no result holds up against the paths."""
        from . import vector

        payload = vector.encode_shape(op, paths, distance=distance, join=join, miter_limit=miter_limit, radii=radii)
        return vector.decode_shape(self.call("shape", payload, deadline=deadline).resources)

    def shutdown(self) -> None:
        """Stops the daemon after the jobs queued ahead of this request. A daemon that
        goes away first has done what was asked: nothing is restarted."""
        if self._call("shutdown", b"", (), None, None, lost_is_done=True) is None:
            return
        try:
            while True:
                self._recv_frame(time.monotonic() + 30.0)
        except (_Lost, _Broken, _Timeout, ProtocolError):
            pass
        self.close()
