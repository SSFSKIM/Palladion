"""palladiond's frames and messages on the Python side (C1 FD14, contract Y8; owner K3).

The layout is the daemon's (`cpp/daemon/ipc/include/palladion/daemon/ipc/frame.h`): an
8-byte header (body length as little-endian uint32, a type byte, three zero bytes) and a
body. A MESSAGE body is a FlatBuffers `Message` (`cpp/daemon/ipc/schema/daemon.fbs`,
generated here as `wire_fb.py`); a RESOURCE body is raw bytes a message announced.
Every message, and every payload the client reads, is verified structurally against
the schema (verify.py) before it is read; `parse` then reads it into plain values.
"""

from __future__ import annotations

import hashlib
import struct
from dataclasses import dataclass
from functools import cache
from pathlib import Path

import flatbuffers
from flatbuffers.table import Table

from . import verify
from . import wire_fb as w

HEADER = struct.Struct("<IB3s")
RESERVED = b"\0\0\0"
MESSAGE = 1
RESOURCE = 2
MAX_MESSAGE = 64 << 20
MAX_RESOURCE = 0xFFFFFFFF
IDENTIFIER = b"PLDD"
SCHEMA_DIR = Path(__file__).resolve().parents[3] / "cpp" / "daemon" / "ipc" / "schema"


class ProtocolError(Exception):
    """A frame or message that breaks the protocol, from either side."""


@cache
def protocol_id() -> str:
    """SHA-256 of daemon.fbs then measure.fbs: what the daemon compiled in (Hello.protocol)."""
    return hashlib.sha256((SCHEMA_DIR / "daemon.fbs").read_bytes() + (SCHEMA_DIR / "measure.fbs").read_bytes()).hexdigest()


def header(kind: int, length: int) -> bytes:
    """The header of an outgoing frame; ProtocolError when the body is over its limit."""
    if kind == MESSAGE and length > MAX_MESSAGE:
        raise ProtocolError(f"a message of {length} bytes is over the limit of {MAX_MESSAGE}")
    if length > MAX_RESOURCE:
        raise ProtocolError(f"a frame of {length} bytes is over 4 GiB")
    return HEADER.pack(length, kind, RESERVED)


def frame(kind: int, body: bytes) -> bytes:
    return header(kind, len(body)) + body


def check_header(header: bytes, expect: tuple[int, int] | None = None) -> tuple[int, int]:
    """(length, type) of a frame header from the daemon, refused before its body is read
    when it is malformed, or not the resource frame of `expect` = (RESOURCE, size)."""
    length, kind, reserved = HEADER.unpack(header)
    if reserved != RESERVED:
        raise ProtocolError("a frame header whose reserved bytes are not zero")
    if kind not in (MESSAGE, RESOURCE):
        raise ProtocolError(f"a frame of type {kind}")
    if kind == MESSAGE and length > MAX_MESSAGE:
        raise ProtocolError(f"a message frame of {length} bytes, over the limit of {MAX_MESSAGE}")
    if expect is not None and (kind, length) != expect:
        raise ProtocolError(f"a frame of type {kind} and {length} bytes where the announced resource of "
                            f"{expect[1]} bytes was due")
    if expect is None and kind != MESSAGE:
        raise ProtocolError("a resource frame no message announced")
    return length, kind


def _message(builder: flatbuffers.Builder, body_type: int, body: int) -> bytes:
    w.MessageStart(builder)
    w.MessageAddBodyType(builder, body_type)
    w.MessageAddBody(builder, body)
    builder.Finish(w.MessageEnd(builder), file_identifier=IDENTIFIER)
    return frame(MESSAGE, bytes(builder.Output()))


def hello(build_id: str, client: str) -> bytes:
    b = flatbuffers.Builder(256)
    build, proto, who = b.CreateString(build_id), b.CreateString(protocol_id()), b.CreateString(client)
    w.HelloStart(b)
    w.HelloAddBuildId(b, build)
    w.HelloAddProtocol(b, proto)
    w.HelloAddClient(b, who)
    return _message(b, w.Body.Hello, w.HelloEnd(b))


def submit(request: int, job: str, roots: dict[str, str], payload: bytes, resource_sizes: list[int]) -> bytes:
    # The limits first, before anything is encoded: the payload, the strings and the sizes
    # alone are a lower bound on the message (the frame check after encoding is exact).
    floor = (len(payload) + len(job.encode()) + sum(len(v.encode()) for v in roots.values() if v)
             + 8 * len(resource_sizes))
    if floor > MAX_MESSAGE:
        raise ProtocolError(f"a message of at least {floor} bytes is over the limit of {MAX_MESSAGE}")
    for size in resource_sizes:
        if size > MAX_RESOURCE:
            raise ProtocolError(f"a resource of {size} bytes is over 4 GiB")
    b = flatbuffers.Builder(256 + len(payload))
    strings = {k: b.CreateString(v) for k, v in roots.items() if v}
    w.RootsStart(b)
    for name, add in (("project", w.RootsAddProject), ("cache", w.RootsAddCache),
                      ("blobs", w.RootsAddBlobs), ("output", w.RootsAddOutput)):
        if name in strings:
            add(b, strings[name])
    roots_off = w.RootsEnd(b)
    job_off = b.CreateString(job)
    payload_off = b.CreateByteVector(payload)
    w.SubmitStartResourcesVector(b, len(resource_sizes))
    for size in reversed(resource_sizes):
        b.PrependUint64(size)
    sizes_off = b.EndVector()
    w.SubmitStart(b)
    w.SubmitAddRequest(b, request)
    w.SubmitAddJob(b, job_off)
    w.SubmitAddRoots(b, roots_off)
    w.SubmitAddPayload(b, payload_off)
    w.SubmitAddResources(b, sizes_off)
    return _message(b, w.Body.Submit, w.SubmitEnd(b))


def withdraw(request: int) -> bytes:
    b = flatbuffers.Builder(64)
    w.WithdrawStart(b)
    w.WithdrawAddRequest(b, request)
    return _message(b, w.Body.Withdraw, w.WithdrawEnd(b))


def turn(request: int, call: int, grant: int, payload: bytes,
         query: tuple[int, bytes, str] | None = None, *, selector: bytes | None = None) -> bytes:
    """A session's Turn: the answer to call `call`, or with `query` = (index, read, state) a
    read query in it; `grant` echoes the latest grant the daemon sent in that call."""
    if selector is not None and query is None:
        raise ValueError("a selector belongs to a query, not an answer")
    floor = len(payload) + len(selector or b"") + (len(query[1]) + len(query[2].encode()) if query else 0)
    if floor > MAX_MESSAGE:
        raise ProtocolError(f"a message of at least {floor} bytes is over the limit of {MAX_MESSAGE}")
    b = flatbuffers.Builder(256 + floor)
    query_off = None
    if query is not None:
        index, read, state = query
        read_off = b.CreateByteVector(read)
        state_off = b.CreateString(state)
        selector_off = b.CreateByteVector(selector) if selector is not None else None
        w.QueryStart(b)
        w.QueryAddIndex(b, index)
        w.QueryAddRead(b, read_off)
        w.QueryAddState(b, state_off)
        if selector_off is not None:
            w.QueryAddSelector(b, selector_off)
        query_off = w.QueryEnd(b)
    payload_off = b.CreateByteVector(payload)
    w.TurnStart(b)
    w.TurnAddRequest(b, request)
    w.TurnAddCall(b, call)
    w.TurnAddGrant(b, grant)
    if query_off is not None:
        w.TurnAddQuery(b, query_off)
    w.TurnAddPayload(b, payload_off)
    return _message(b, w.Body.Turn, w.TurnEnd(b))


@dataclass(frozen=True)
class Welcome:
    build_id: str
    protocol: str
    pid: int
    jobs: tuple[str, ...]
    replayable: tuple[str, ...]


@dataclass(frozen=True)
class Refused:
    reason: str
    build_id: str
    protocol: str


@dataclass(frozen=True)
class Queued:
    request: int
    ahead: int


@dataclass(frozen=True)
class Started:
    request: int


@dataclass(frozen=True)
class Result:
    request: int
    status: int
    message: str
    payload: bytes
    resources: tuple[int, ...]


@dataclass(frozen=True)
class ErrorMessage:
    message: str


@dataclass(frozen=True)
class Call:
    """A session job's call to its client (daemon.fbs, Call)."""
    request: int
    call: int
    grant: int
    payload: bytes


@dataclass(frozen=True)
class Value:
    """The value of a session's read query (daemon.fbs, Value)."""
    request: int
    call: int
    index: int
    read: bytes
    state: str
    grant: int
    payload: bytes


def verified(body: bytes, root: str, identifier: bytes | None = None) -> None:
    """Raises ProtocolError unless `body` is a well-formed FlatBuffer of root table `root`
    (verify.py): nothing reads a buffer from the daemon before this."""
    try:
        verify.verify(body, root, verify.daemon_schema(SCHEMA_DIR), identifier)
    except verify.VerifyError as e:
        raise ProtocolError(f"a malformed {root}: {e}") from None


def _ubytes(table: Table, slot: int) -> bytes:
    """A [ubyte] field of a verified table, as bytes."""
    o = table.Offset(slot)
    if o == 0:
        return b""
    start = table.Vector(o)
    return bytes(table.Bytes[start:start + table.VectorLen(o)])


def _text(value: bytes | None) -> str:
    return (value or b"").decode("utf-8")


def parse(body: bytes) -> Welcome | Refused | Queued | Started | Result | ErrorMessage | Call | Value:
    """A daemon-to-client MESSAGE body as a plain value, verified before it is read."""
    verified(body, "Message", IDENTIFIER)
    try:
        m = w.Message.GetRootAs(body, 0)
        kind, t = m.BodyType(), m.Body()
        if t is None:
            raise ProtocolError("a message with no body")
        if kind == w.Body.Welcome:
            x = w.Welcome()
            x.Init(t.Bytes, t.Pos)
            return Welcome(_text(x.BuildId()), _text(x.Protocol()), x.Pid(),
                           tuple(_text(x.Jobs(i)) for i in range(x.JobsLength())),
                           tuple(_text(x.Replayable(i)) for i in range(x.ReplayableLength())))
        if kind == w.Body.Refused:
            x = w.Refused()
            x.Init(t.Bytes, t.Pos)
            return Refused(_text(x.Reason()), _text(x.BuildId()), _text(x.Protocol()))
        if kind == w.Body.Queued:
            x = w.Queued()
            x.Init(t.Bytes, t.Pos)
            return Queued(x.Request(), x.Ahead())
        if kind == w.Body.Started:
            x = w.Started()
            x.Init(t.Bytes, t.Pos)
            return Started(x.Request())
        if kind == w.Body.Result:
            x = w.Result()
            x.Init(t.Bytes, t.Pos)
            return Result(x.Request(), x.Status(), _text(x.Message()), _ubytes(t, 10),
                          tuple(x.Resources(i) for i in range(x.ResourcesLength())))
        if kind == w.Body.ProtocolError:
            x = w.ProtocolError()
            x.Init(t.Bytes, t.Pos)
            return ErrorMessage(_text(x.Message()))
        if kind == w.Body.Call:
            x = w.Call()
            x.Init(t.Bytes, t.Pos)
            return Call(x.Request(), x.Call(), x.Grant(), _ubytes(t, 10))
        if kind == w.Body.Value:
            x = w.Value()
            x.Init(t.Bytes, t.Pos)
            return Value(x.Request(), x.Call(), x.Index(), _ubytes(t, 10), _text(x.State()), x.Grant(),
                         _ubytes(t, 16))
        raise ProtocolError(f"a message of type {kind} the daemon does not send")
    except ProtocolError:
        raise
    except UnicodeDecodeError as e:
        raise ProtocolError(f"a message with a string that is not UTF-8: {e}") from None
