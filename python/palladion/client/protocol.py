"""palladiond's frames and messages on the Python side (C1 FD14, contract Y8; owner K3).

The layout is the daemon's (`cpp/daemon/ipc/include/palladion/daemon/ipc/frame.h`): an
8-byte header (body length as little-endian uint32, a type byte, three zero bytes) and a
body. A MESSAGE body is a FlatBuffers `Message` (`cpp/daemon/ipc/schema/daemon.fbs`,
generated here as `wire_fb.py`); a RESOURCE body is raw bytes a message announced.
Python has no FlatBuffers verifier: `parse` reads a message into plain values at once,
checking that every string and vector it reads lies inside the buffer, and turns any
failure to read it into `ProtocolError`.
"""

from __future__ import annotations

import hashlib
import struct
from dataclasses import dataclass
from functools import cache
from pathlib import Path

import flatbuffers
from flatbuffers.table import Table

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


def frame(kind: int, body: bytes) -> bytes:
    if kind == MESSAGE and len(body) > MAX_MESSAGE:
        raise ProtocolError(f"a message of {len(body)} bytes is over the limit of {MAX_MESSAGE}")
    if len(body) > MAX_RESOURCE:
        raise ProtocolError(f"a frame of {len(body)} bytes is over 4 GiB")
    return HEADER.pack(len(body), kind, RESERVED) + body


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


@dataclass(frozen=True)
class Welcome:
    build_id: str
    protocol: str
    pid: int
    jobs: tuple[str, ...]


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


def _span(table: Table, slot: int, elem: int) -> tuple[int, int]:
    """(start, count) of a vector or string field, refused unless it lies inside the buffer."""
    o = table.Offset(slot)
    if o == 0:
        return 0, 0
    buf = table.Bytes
    at = o + table.Pos
    if at + 4 > len(buf):
        raise ProtocolError("a field offset past the end of the message")
    start, count = table.Vector(o), table.VectorLen(o)
    if start < 0 or start + count * elem > len(buf):
        raise ProtocolError("a vector or string that runs past the end of the message")
    return start, count


def _string(table: Table, slot: int) -> str:
    start, count = _span(table, slot, 1)
    return bytes(table.Bytes[start:start + count]).decode("utf-8")


def _ubytes(table: Table, slot: int) -> bytes:
    start, count = _span(table, slot, 1)
    return bytes(table.Bytes[start:start + count])


def _u64s(table: Table, slot: int) -> tuple[int, ...]:
    start, count = _span(table, slot, 8)
    return struct.unpack_from(f"<{count}Q", table.Bytes, start)


def _strings(table: Table, slot: int) -> tuple[str, ...]:
    start, count = _span(table, slot, 4)
    buf, out = table.Bytes, []
    for i in range(count):
        at = start + 4 * i
        s = at + struct.unpack_from("<I", buf, at)[0]
        if s + 4 > len(buf):
            raise ProtocolError("a string offset past the end of the message")
        n = struct.unpack_from("<I", buf, s)[0]
        if s + 4 + n > len(buf):
            raise ProtocolError("a string that runs past the end of the message")
        out.append(bytes(buf[s + 4:s + 4 + n]).decode("utf-8"))
    return tuple(out)


def parse(body: bytes) -> Welcome | Refused | Queued | Started | Result | ErrorMessage:
    """A daemon-to-client MESSAGE body as a plain value."""
    try:
        if len(body) < 8 or body[4:8] != IDENTIFIER:
            raise ProtocolError("a message without the file identifier PLDD")
        m = w.Message.GetRootAs(body, 0)
        kind, table = m.BodyType(), m.Body()
        if table is None:
            raise ProtocolError("a message with no body")
        # Field slots are 4 + 2 * (the field's index in daemon.fbs).
        t = table
        if kind == w.Body.Welcome:
            pid = w.Welcome()
            pid.Init(t.Bytes, t.Pos)
            return Welcome(_string(t, 4), _string(t, 6), pid.Pid(), _strings(t, 10))
        if kind == w.Body.Refused:
            return Refused(_string(t, 4), _string(t, 6), _string(t, 8))
        if kind == w.Body.Queued:
            q = w.Queued()
            q.Init(t.Bytes, t.Pos)
            return Queued(q.Request(), q.Ahead())
        if kind == w.Body.Started:
            st = w.Started()
            st.Init(t.Bytes, t.Pos)
            return Started(st.Request())
        if kind == w.Body.Result:
            r = w.Result()
            r.Init(t.Bytes, t.Pos)
            return Result(r.Request(), r.Status(), _string(t, 8), _ubytes(t, 10), _u64s(t, 12))
        if kind == w.Body.ProtocolError:
            return ErrorMessage(_string(t, 4))
        raise ProtocolError(f"a message of type {kind} the daemon does not send")
    except ProtocolError:
        raise
    except Exception as e:  # noqa: BLE001 - any failure to read the buffer is a malformed message
        raise ProtocolError(f"a message that cannot be read: {e!r}") from e
