"""The layout measurement: the question a finished container asks, and a provider of recorded answers (C3 AD3; V8).

Python lays out no container (AD11): a read of a bound a finished container places asks
the measure provider (`palladion.mobject.measure_provider()`) for the layout of the
item's whole layout tree, `layout_boxes(request)`, beside the `ink_box(request)` a
typeset handle asks. The default provider is the daemon's `measure` once K9 wires a
layout request into it (C3 AD9, last bullet); until then, and in unit tests, a
provider of recorded answers (`RecordedLayout`) stands in.

**The question** (`LayoutRequest`) is a tree in the build's terms, so the answer is the
build's own: node 0 is the root container (the outermost flex or grid above the item),
each node names its parent's index, in depth-first order (a container, then each of its
items with its subtree). A container node carries its members as the core container
has them, in units. A leaf is either a typeset item (its `TypesetRequest` and its em,
units per em: the provider typesets it) or a box `(width, height, origin_x, origin_y)`:
its rest extent, before its own transform, and where its local origin falls from the
box's top-left corner (x right, y down). A path item's box is the bounds of its control
points, strokes not included, as the build's layout stage takes it. The members the
schema adds in M2 (a container's size, tracks and areas; an item's growth, basis,
alignment and placement) are fields added to these classes with absent defaults.

**The answer** is one `LayoutBox` per node, in the request's order: `(x0, y0, x1, y1,
origin_x, origin_y, baseline)` in the parent container's local coordinates, units, y up,
where `origin` is where the node's local origin goes (the package's `LayoutBox`); the
root's box is centred on its own origin.

What has no one answer is refused, naming the item: a kind of item the request cannot
describe, and a container whose sized inputs are expressions (its layout differs from
frame to frame, so the read is the engine's: `item.live`).
"""

from __future__ import annotations

import weakref
from dataclasses import dataclass
from typing import NamedTuple

from palladion.core import Equation, Flex, Grid, Node, Path, Text
from palladion.expr import Expr
from palladion.ir import schema_fb as fb
from palladion.mobject.membership import owner_of, reachable
from palladion.mobject.typeset import RecordedBoxes, Typeset, TypesetRequest, measure_provider
from palladion.mobject.values import fold

_CONTAINERS = (fb.NodeKind.FlexContainer, fb.NodeKind.GridContainer)
_NAMES = {k: {v: n for n, v in table.items()} for k, table in
          (("direction", Flex.DIRECTIONS), ("align", Flex.ALIGN), ("justify", Flex.JUSTIFY))}


@dataclass(frozen=True)
class FlexLayout:
    """A flex container's members, as the core `Flex` has them (lengths in units)."""

    direction: str = "row"
    wrap: bool = False
    align: str = "start"
    justify: str = "start"
    gap: float = 0.0
    padding: float = 0.0


@dataclass(frozen=True)
class GridLayout:
    """A grid container's members, as the core `Grid` has them (lengths in units)."""

    columns: int = 1
    rows: int = 0
    column_gap: float = 0.0
    row_gap: float = 0.0


@dataclass(frozen=True)
class LayoutNode:
    """One node of a request: a container, a typeset leaf (`typeset` with its `em`), or a
    box leaf (`box`, `(width, height, origin_x, origin_y)`)."""

    parent: int | None
    container: FlexLayout | GridLayout | None = None
    typeset: TypesetRequest | None = None
    em: float | None = None
    box: tuple[float, float, float, float] | None = None

    def __post_init__(self) -> None:
        if (self.container is not None) + (self.typeset is not None) + (self.box is not None) != 1:
            raise ValueError("a layout node is a container, a typeset leaf or a box")
        if (self.typeset is None) != (self.em is None):
            raise ValueError("a typeset leaf, and only one, carries its em")


@dataclass(frozen=True)
class LayoutRequest:
    """A layout tree: node 0 the root container, every other node after its parent."""

    nodes: tuple[LayoutNode, ...]

    def __str__(self) -> str:
        def show(i: int) -> str:
            n = self.nodes[i]
            if n.box is not None:
                return f"box {n.box[0]:g}x{n.box[1]:g}"
            if n.typeset is not None:
                return f"{n.typeset.kind} {n.typeset.source!r}"
            c = n.container
            if isinstance(c, FlexLayout):
                head = f"flex({c.direction}, gap {c.gap:g}, padding {c.padding:g})"
            else:
                head = f"grid({c.columns}x{c.rows}, gaps {c.column_gap:g} {c.row_gap:g})"
            kids = [show(k) for k, m in enumerate(self.nodes) if m.parent == i]
            return f"{head}[{', '.join(kids)}]"

        return show(0)


class LayoutBox(NamedTuple):
    """A node's solved box in its parent container's local coordinates (units, y up), and
    where its local origin goes; the root's is centred on its own origin."""

    x0: float
    y0: float
    x1: float
    y1: float
    origin_x: float
    origin_y: float
    baseline: float


def label(node: Node) -> str:
    return node.type_name if node.key is None else f"{node.type_name} {node.key!r}"


def is_container(handle) -> bool:
    return handle is not None and handle.node is not None and handle.node.KIND in _CONTAINERS


def chain(container) -> list:
    """`container` and the containers above it whose layout tree it is in, innermost first:
    the last is the tree's root."""
    out = [container]
    while is_container(o := owner_of(out[-1])):
        out.append(o)
    return out


def _length(node: Node, name: str) -> float:
    v = fold(getattr(node, name)[0])
    if isinstance(v, Expr):
        raise TypeError(f"{label(node)}: its {name} is an expression, so its layout changes as the expression does "
                        "and Python has no one layout to read: read the item through the engine instead, as "
                        "`item.live` (and `a.always.next_to(item, ...)` to follow it), which the layout places on "
                        "every frame")
    return float(v)


def _node_request(n: Node) -> TypesetRequest:
    """A typeset node's request from the node itself, for a node no `Typeset` handle stands
    for (a core node wrapped as a `Mobject`): what `Typeset._request` reads, from the same node."""
    kind = "math" if isinstance(n, Equation) else "text"
    engine = "tex" if getattr(n, "engine", fb.TexEngine.Typst) == fb.TexEngine.Tex else "typst"
    st = n.style
    return TypesetRequest(kind, n.source, engine, st.font_family, st.weight, st.italic)


def _describe(root) -> tuple[LayoutRequest, list[Node]]:
    """The request for the tree whose root container is the handle `root`, with each request
    node's core node. A typeset leaf's request is its handle's own (`Typeset._request`), the
    one its ink box is asked with, or its node's where no typeset handle stands for it."""
    out: list[LayoutNode] = []
    nodes: list[Node] = []
    found: dict | None = None

    def typeset_handles() -> dict:
        nonlocal found
        if found is None:
            found = {id(h.node): h for h in reachable([root]) if isinstance(h, Typeset)}
        return found

    def visit(n: Node, parent: int | None, container: Node | None) -> None:
        me = len(out)
        nodes.append(n)
        out.append(None)  # its place, before its subtree
        if isinstance(n, Flex):
            out[me] = LayoutNode(parent, container=FlexLayout(
                _NAMES["direction"][n.direction], n.wrap, _NAMES["align"][n.align], _NAMES["justify"][n.justify],
                _length(n, "gap"), _length(n, "padding")))
        elif isinstance(n, Grid):
            out[me] = LayoutNode(parent, container=GridLayout(
                n.columns, n.rows, _length(n, "column_gap"), _length(n, "row_gap")))
        elif isinstance(n, (Equation, Text)):
            h = typeset_handles().get(id(n))
            out[me] = LayoutNode(parent, typeset=_node_request(n) if h is None else h._request(),
                                 em=float(n.style.font_size))
        elif isinstance(n, Path):
            p = n.points.reshape(-1, 2)
            if len(p):
                (x0, y0), (x1, y1) = p.min(axis=0), p.max(axis=0)
                box = (float(x1 - x0), float(y1 - y0), float(-x0), float(y1))
            else:
                box = (0.0, 0.0, 0.0, 0.0)
            out[me] = LayoutNode(parent, box=box)
        else:
            raise TypeError(f"{label(n)}, an item of {label(container)}, is not one the layout can measure: a layout "
                            "item is a text, an equation, a path, or a flex or grid container; put it in one of "
                            "those forms, or place it by its transform outside the container")
        if out[me].container is not None:
            for c in n.children:
                visit(c, me, n)

    visit(root.node, None, None)
    return LayoutRequest(tuple(out)), nodes


def in_tree(container, root) -> bool:
    """Whether `container` is in the layout tree whose root container is `root`: `root`
    itself, or reached from it through containers alone."""
    n = container.node
    while n is not None:
        if n is root.node:
            return True
        n = n.parent
        if n is None or n.KIND not in _CONTAINERS:
            return False
    return False


def layout_request(container) -> LayoutRequest:
    """The question `container`'s layout tree asks the measurement (the tree of its root
    container); raises, naming the item, what the request cannot describe."""
    return _describe(chain(container)[-1])[0]


# The last answer per root container: (provider, request, boxes). A tree asks again when
# its request differs (a member added or removed, an item's geometry edited) or the
# provider changed. Held beside the handle, so neither a copy nor a pickle carries it.
_SOLVED: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()


def solve(container, subject: str) -> dict[int, LayoutBox]:
    """The solved box of every node in `container`'s layout tree, by `id` of the core node,
    asked of the measure provider once per state of the tree. `subject` names what is read,
    for the message when there is no provider to ask."""
    root = chain(container)[-1]
    request, nodes = _describe(root)
    provider = measure_provider()
    cached = _SOLVED.get(root)
    if cached is not None and cached[0] is provider and cached[1] == request:
        boxes = cached[2]
    else:
        boxes = _ask(provider, request, root, subject)
        _SOLVED[root] = (provider, request, boxes)
    return {id(n): b for n, b in zip(nodes, boxes, strict=True)}


def _ask(provider, request: LayoutRequest, root, subject: str) -> tuple[LayoutBox, ...]:
    where = (f"reading {subject} asks the layout measurement of the finished container {label(root.node)} (a layout "
             "container: the build places its items), and ")
    to_set = ("palladion.mobject.set_measure_provider(provider) (the daemon's measure once K9 wires a layout request "
              "into it; palladion.layout.measure.RecordedLayout in tests)")
    if provider is None:
        raise TypeError(where + f"no measure provider is set: set one with {to_set} that answers "
                        "layout_boxes(request)")
    ask = getattr(provider, "layout_boxes", None)
    if not callable(ask):
        raise TypeError(where + f"the measure provider {type(provider).__name__} does not answer "
                        f"layout_boxes(request): set one that does with {to_set}")
    answer = [LayoutBox(*(float(v) for v in b)) for b in ask(request)]
    if len(answer) != len(request.nodes):
        raise ValueError(f"{label(root.node)}: the layout of {len(request.nodes)} nodes was answered with "
                         f"{len(answer)} box{'es' if len(answer) != 1 else ''}")
    return tuple(answer)


class RecordedLayout(RecordedBoxes):
    """Layouts recorded beforehand, by request (`layouts`, or `record`), for unit tests;
    asking for one that was not recorded raises, naming it. It answers `ink_box` as
    `RecordedBoxes` does (`ink`, `ink_default`), so one provider serves a scene with text.
    `asked` lists the layout requests in the order they were asked."""

    def __init__(self, layouts: dict | None = None, *, ink: dict | None = None, ink_default=None):
        super().__init__(ink, default=ink_default)
        self.layouts = dict(layouts or {})
        self.asked: list[LayoutRequest] = []

    def record(self, request: LayoutRequest, boxes) -> None:
        self.layouts[request] = boxes

    def layout_boxes(self, request: LayoutRequest):
        self.asked.append(request)
        if request not in self.layouts:
            raise KeyError(f"no recorded layout for {request}")
        return self.layouts[request]


__all__ = ["FlexLayout", "GridLayout", "LayoutNode", "LayoutRequest", "LayoutBox", "RecordedLayout",
           "layout_request"]
