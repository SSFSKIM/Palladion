"""palladiond's frames and messages on the Python side (C1 FD14, contract Y8; owner K3).

The layout is the daemon's (`cpp/daemon/ipc/include/palladion/daemon/ipc/frame.h`): an
8-byte header (body length as little-endian uint32, a type byte, three zero bytes) and a
body. A MESSAGE body is a FlatBuffers `Message` (`cpp/daemon/ipc/schema/daemon.fbs`,
generated here as `wire_fb.py`); a RESOURCE body is raw bytes a message announced.
Python has no FlatBuffers verifier: `parse` reads a message into plain values at once and
turns any failure to read it into `ProtocolError`.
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

HEADER = struct.Struct("<IB3x")
MESSAGE = 1
RESOURCE = 2
MAX_MESSAGE = 64 << 20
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
    if len(body) > 0xFFFFFFFF:
        raise ProtocolError(f"a frame of {len(body)} bytes is over 4 GiB")
    return HEADER.pack(len(body), kind) + body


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


def _str(value: bytes | None) -> str:
    return value.decode("utf-8") if value else ""


def _ubytes(table: Table, slot: int) -> bytes:
    """A [ubyte] field as bytes, sliced out of the buffer at once."""
    o = table.Offset(slot)
    if o == 0:
        return b""
    start = table.Vector(o)
    return bytes(table.Bytes[start:start + table.VectorLen(o)])


def parse(body: bytes) -> Welcome | Refused | Queued | Started | Result | ErrorMessage:
    """A daemon-to-client MESSAGE body as a plain value."""
    try:
        if len(body) < 8 or body[4:8] != IDENTIFIER:
            raise ProtocolError("a message without the file identifier PLDD")
        m = w.Message.GetRootAs(body, 0)
        kind, table = m.BodyType(), m.Body()
        if table is None:
            raise ProtocolError("a message with no body")
        if kind == w.Body.Welcome:
            t = w.Welcome()
            t.Init(table.Bytes, table.Pos)
            return Welcome(_str(t.BuildId()), _str(t.Protocol()), t.Pid(),
                           tuple(_str(t.Jobs(i)) for i in range(t.JobsLength())))
        if kind == w.Body.Refused:
            t = w.Refused()
            t.Init(table.Bytes, table.Pos)
            return Refused(_str(t.Reason()), _str(t.BuildId()), _str(t.Protocol()))
        if kind == w.Body.Queued:
            t = w.Queued()
            t.Init(table.Bytes, table.Pos)
            return Queued(t.Request(), t.Ahead())
        if kind == w.Body.Started:
            t = w.Started()
            t.Init(table.Bytes, table.Pos)
            return Started(t.Request())
        if kind == w.Body.Result:
            t = w.Result()
            t.Init(table.Bytes, table.Pos)
            return Result(t.Request(), t.Status(), _str(t.Message()), _ubytes(t._tab, 10),
                          tuple(t.Resources(i) for i in range(t.ResourcesLength())))
        if kind == w.Body.ProtocolError:
            t = w.ProtocolError()
            t.Init(table.Bytes, table.Pos)
            return ErrorMessage(_str(t.Message()))
        raise ProtocolError(f"a message of type {kind} the daemon does not send")
    except ProtocolError:
        raise
    except Exception as e:  # noqa: BLE001 - any failure to read the buffer is a malformed message
        raise ProtocolError(f"a message that cannot be read: {e!r}") from e
