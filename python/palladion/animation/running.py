"""The stepped bake's running views in concrete mode (M1's page, section 4; the amendment's
section (a), "What a step reads, and from where").

A baked step runs on head 1's views (`mobject.animate`'s, as the tracer makes them), whose
reads of the engine's state are numbers rather than traced expressions while the step runs:
`concrete(reads)` stands in for `Node.read`, `Node.read_box` and `Node.read_world` (as
`updaters._call_now` stands in for `Node.read`) and answers each from `reads`, a
`ConcreteReads` over the caller's read source. So the author's Python sees doubles (a branch
on a position, a `float()` of a size), and the edits the views record are of numbers.

The read source (`Source`) is the one door every read of a node's property goes through
(M1's acceptance 4): the loop's own working values in the first builder run, a test's
injected source, the stage under Y. A box or a world position is computed from the source's
transforms and the paths' own points, as the engine computes it (`reads.cpp`, `box_of`;
`scene.cpp`, `local_transform`), only where every node it reaches is a path whose points
Python holds or a node without geometry. Where the source gives no number (a value a clip
other than the bake writes, which varies with time), the read is the traced expression it
always was: a concrete use of it raises `TIME_VARYING_READ` through root `I1`'s guard, at the
author's line, and a write that carries it is refused when its value is taken (`evaluated`).
Within one call a read after the call's own write takes that write: the views hold the
call's edits on top of what they read."""

from __future__ import annotations

import contextlib
import math
import threading
from typing import Protocol

from palladion.core.properties import PLACING, linear_part
from palladion.expr import Expr
from palladion.mobject.membership import CARRIER


class Source(Protocol):
    """Where a baked step's reads of node properties come from: `read(node, prop)` the
    property's components as numbers at the call's start, or None where the value is not a
    number the source holds (it varies with time: the read stays traced)."""

    def read(self, node, prop: str) -> tuple | None: ...


class BoxUnavailable(ValueError):
    """A box a baked step reads whose geometry Python does not hold (a node the build draws:
    text, a surface, a path of expressions), facts only."""


class ConcreteReads:
    """The numbers a step's reads take from `source`: properties as the source gives them,
    and the world transform and box of a node computed from the source's transforms and
    the paths' points, as the engine composes them. Memoised for one call: the source does
    not change while a call runs (the call's own edits are the views')."""

    def __init__(self, source: Source):
        self.source = source
        self._read: dict = {}
        self._locals: dict = {}
        self._boxes: dict = {}  # (id(node), anchors, id(frame)) -> its box: this call's only (read finding 3)

    def prop(self, node, prop: str):
        key = (id(node), prop)
        if key not in self._read:
            v = self.source.read(node, prop)
            self._read[key] = None if v is None else tuple(float(c) for c in v)
        return self._read[key]

    def local(self, node):
        """`node`'s local transform (column-major, as `scene.cpp`'s `local_transform`), or None
        where a component of it is not a number."""
        if id(node) in self._locals:
            return self._locals[id(node)]
        t, q, a, k, s = (self.prop(node, p) for p in PLACING)
        m = None if None in (t, q, a, k, s) else _placed(t, linear_part(q, a[0], k, s))
        self._locals[id(node)] = m
        return m

    def world(self, node, frame=None):
        """`node`'s transform in world coordinates, or in `frame`'s (`node` or an ancestor of
        it): the product of the local transforms below `frame` down to `node`; None where one
        of them is not a number."""
        chain = []
        x = node
        while x is not None and x is not frame:
            chain.append(x)
            x = x.parent
        if frame is not None and x is None:
            raise ValueError(f"{frame!r} is not {node!r} or an ancestor of it")
        out = None
        for n in reversed(chain):
            m = self.local(n)
            if m is None:
                return None
            out = m if out is None else multiply(out, m)
        return IDENTITY if out is None else out

    def box(self, node, anchors: bool, frame=None):
        """The box of the anchors (or every control point) of `node` and its descendants, in
        world coordinates or `frame`'s, as the engine's `box_of` takes it; None where a
        transform it needs is not a number. A node whose geometry Python does not hold is
        refused (`BoxUnavailable`)."""
        key = (id(node), anchors, id(frame))
        if key not in self._boxes:  # a refusal is not kept: it is raised again at each read
            self._boxes[key] = self._box(node, anchors, frame)
        return self._boxes[key]

    def _box(self, node, anchors: bool, frame):
        from palladion.core import nodes as N

        lo, hi = [math.inf] * 3, [-math.inf] * 3
        stack = [node]
        while stack:
            m = stack.pop()
            stack.extend(reversed(m.children))
            geometry = type(m) is N.Path
            if not geometry:
                if isinstance(m, (N._Shape, N.Surface)):  # the build makes its geometry
                    raise BoxUnavailable(f"{m.type_name} node{_key(m)}, whose geometry the build makes")
                continue
            if any(c.prop.name in ("geometry", "trim_start", "trim_end", "dash_offset") for c in m.clips()) or redrawn(self, m):
                return None  # a warp, a trim or a change of shape: its points vary
            w = self.world(m, frame)
            if w is None:
                return None
            pts = m.points
            for k in _anchor_indices(m.verbs) if anchors else range(len(pts) // 2):
                if 2 * k + 1 >= len(pts):
                    continue
                x, y = float(pts[2 * k]), float(pts[2 * k + 1])
                p = (w[0] * x + w[4] * y + w[12], w[1] * x + w[5] * y + w[13], w[2] * x + w[6] * y + w[14])
                if all(math.isfinite(c) for c in p):
                    lo = [min(a, b) for a, b in zip(lo, p, strict=True)]
                    hi = [max(a, b) for a, b in zip(hi, p, strict=True)]
        if not lo[0] <= hi[0]:
            return (0.0,) * 6  # Manim's empty box
        return (*lo, *hi)


def redrawn(reads: ConcreteReads, node) -> bool:
    """Whether `node` draws another outline than its own as the call runs."""
    from palladion.core.nodes import own_drawing

    return bool(getattr(node, "drawings", ())) and reads.prop(node, "choice") != (own_drawing(node),)


def node_text(node) -> str:
    """`node` in a refusal."""
    if (time := getattr(node, CARRIER, None)) is not None:
        return f"what {time.what!r} goes along with (`attach_to`)"
    return f"{node.type_name}[{node.key!r}]" if getattr(node, "key", None) else node.type_name


def _key(node) -> str:
    return f" {node.key!r}" if getattr(node, "key", None) else ""


def _anchor_indices(verbs):
    from palladion.ir import schema_fb as fb

    at = 0
    for v in verbs:
        v = int(v)
        count = (0 if v == fb.PathVerb.Close else 2 if v == fb.PathVerb.QuadTo else
                 3 if v == fb.PathVerb.CubicTo else 1)
        if count:
            yield at + count - 1
        at += count


IDENTITY = (1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0)


def _placed(t, linear) -> tuple:
    """The local transform of the rows `linear` at the place `t`, column-major."""
    return (*(c for col in zip(*linear, strict=True) for c in (*col, 0.0)), *t, 1.0)


def multiply(a, b) -> tuple:
    """`scene.cpp`'s `multiply` of two column-major 4x4 matrices, in its order."""
    out = [0.0] * 16
    for c in range(4):
        for r in range(4):
            s = 0.0
            for k in range(4):
                s = s + (a[k * 4 + r] * b[c * 4 + k])
            out[c * 4 + r] = s
    return tuple(out)


# -- the concrete mode ----------------------------------------------------------------------

_ACTIVE = threading.local()


@contextlib.contextmanager
def concrete(reads: ConcreteReads):
    """While it is open, `Node.read`, `Node.read_box` and `Node.read_world` answer with the
    numbers `reads` gives, and with the traced read where it gives none. Not re-entrant:
    one baked call at a time."""
    from palladion.core.nodes import Node

    if getattr(_ACTIVE, "reads", None) is not None:
        raise RuntimeError("internal: a baked call inside a baked call")
    real = (Node.read, Node.read_box, Node.read_world)

    def at_start(node):  # a captured read (`at_start`) in a call: no animation start to capture at
        from palladion.mobject.stepping import CALL

        if (call := CALL.get()) is not None:
            call.refuse_captured(node)

    def read(node, prop, component=0, *, captured=False):
        if captured:
            at_start(node)
        v = reads.prop(node, prop)
        if v is None:
            return real[0](node, prop, component, captured=captured)
        node._prop(prop)  # its own refusal of a name it has no property of
        return v[component]

    def read_box(node, which, component, *, captured=False, frame=None):
        if which not in ("anchor", "points") or not 0 <= component < 6:
            return real[1](node, which, component, captured=captured, frame=frame)
        if captured:
            at_start(node)
        b = reads.box(node, which == "anchor", frame)
        return real[1](node, which, component, captured=captured, frame=frame) if b is None else b[component]

    def read_world(node, element, *, captured=False, frame=None):
        if not 0 <= element < 16:
            return real[2](node, element, captured=captured, frame=frame)
        if captured:
            at_start(node)
        m = reads.world(node, frame)
        return real[2](node, element, captured=captured, frame=frame) if m is None else m[element]

    _ACTIVE.reads = reads
    Node.read, Node.read_box, Node.read_world = read, read_box, read_world
    try:
        yield reads
    finally:
        Node.read, Node.read_box, Node.read_world = real
        _ACTIVE.reads = None


def varies(v) -> bool:
    """Whether `v`, a component a step computed, still carries a traced read or time."""
    return isinstance(v, Expr) and v.has_time
