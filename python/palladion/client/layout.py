"""The layout_boxes measurement job (resource 0: the static tree's wire)."""

from __future__ import annotations

import json
import math
from dataclasses import dataclass, field

import flatbuffers

from . import protocol, wire_fb as w
from .protocol import ProtocolError


@dataclass(frozen=True)
class LayoutQuery:
    """What the answer follows from, by its name (`layout.projection.inputs_name`), with the protocol
    and statically linked typesetter identity. Equality is also the SDK's per-root cache key."""

    nodes: range
    name: bytes
    protocol_id: str
    build_id: str
    write: list = field(compare=False, repr=False)  # what gives `(wire, node indices)`, until it is asked


def encode(nodes: tuple[int, ...]) -> bytes:
    b = flatbuffers.Builder(128)
    w.LayoutRequestStartNodesVector(b, len(nodes))
    for index in reversed(nodes):
        b.PrependUint32(index)
    order = b.EndVector()
    w.LayoutRequestStart(b)
    w.LayoutRequestAddNodes(b, order)
    b.Finish(w.LayoutRequestEnd(b))
    return bytes(b.Output())


def decode(payload: bytes, nodes: tuple[int, ...]):
    protocol.verified(payload, "LayoutReply")
    reply = w.LayoutReply.GetRootAs(payload)
    errors = []
    for i in range(reply.DiagnosticsLength()):
        try:
            d = json.loads(reply.Diagnostics(i))
        except (ValueError, TypeError) as e:
            raise ProtocolError(f"invalid layout diagnostic: {e}") from e
        if (not isinstance(d, dict) or d.get("severity") not in ("error", "warning", "info")
                or not isinstance(d.get("code"), str) or not isinstance(d.get("message"), str)):
            raise ProtocolError("invalid layout diagnostic fields")
        if d["severity"] == "error":
            errors.append(d)
    expected = 0 if errors else len(nodes)
    if reply.BoxesLength() != expected:
        raise ProtocolError(f"layout returned {reply.BoxesLength()} boxes, expected {expected}")
    boxes = []
    for i in range(expected):
        b = reply.Boxes(i)
        box = (b.X0(), b.Y0(), b.X1(), b.Y1(), b.OriginX(), b.OriginY(), b.Baseline())
        if not all(map(math.isfinite, box)) or box[0] > box[2] or box[1] > box[3]:
            raise ProtocolError(f"invalid layout box at index {i}")
        boxes.append(box)
    slots = {node: i for i, node in enumerate(nodes)}
    inks = {}
    for i in range(reply.TextInkLength()):
        item = reply.TextInk(i)
        slot = slots.get(item.Node())
        ink = (item.X0(), item.Y0(), item.X1(), item.Y1())
        if (errors or not slot or slot in inks or not all(map(math.isfinite, ink))
                or ink[0] > ink[2] or ink[1] > ink[3]):
            raise ProtocolError(f"invalid text ink at index {i}")
        inks[slot] = ink
    return boxes, inks, errors
