"""The layout measurement: the question a finished container asks, and a provider of recorded answers (C3 AD3; V8).

Python lays out no container (AD11): a read of a bound a finished container places asks
the measure provider (`palladion.mobject.measure_provider()`) for the layout of the
item's whole layout tree, `layout_boxes(request)`, beside the `ink_box(request)` a
typeset handle asks. The daemon provider projects the static tree
onto the build's own wire for the layout_boxes job. A provider of recorded
answers (`RecordedLayout`) can stand in for unit tests.

**The question** (`LayoutRequest`) is a tree in the build's terms, so the answer is the
build's own: node 0 is the root container (the outermost flex or grid above the item),
each node names its parent's index, in depth-first order (a container, then each of its
items with its subtree). A container node carries its members as the core container
has them, in units. A leaf is either a typeset item (its `TypesetRequest` and its em,
units per em: the provider typesets it), a box `(width, height, origin_x, origin_y)`:
its rest extent, before its own transform, and where its local origin falls from the
box's top-left corner (x right, y down), or a group (`GroupExtent`). A path item's box is
the bounds of its control points, strokes not included, as the build's layout stage takes
it. A `Group` item (a table, a matrix or a brace label under the group its container makes
for it, or any other owner's group node) is one box over its subtree, as the stage
measures it (`GroupExtent`): what it carries is already under the group's measured linear
part, so its `linear` is None. The request carries
every member that changes a box: a container's own (its size, a grid's tracks, areas,
padding and alignment), and what an item states (`ItemLayout`: its growth, shrink,
basis, alignment, placement and own size; None when it states nothing). An item out of
the flow has no slot and is not in the request: a read of it, or of anything inside it,
is refused.

**The answer** is one `LayoutBox` per node, in the request's order: `(x0, y0, x1, y1,
origin_x, origin_y, baseline)` in the parent container's local coordinates, units, y up,
where `origin` is where the node's local origin goes (the package's `LayoutBox`); the
root's box is centred on its own origin.

What has no one answer is refused, naming the item: a kind of item the request cannot
describe, a container or item whose sized inputs are expressions (its layout differs from
frame to frame, so the read is the engine's: `item.live`), an item out of the flow, and a
typeset that refuses to be laid out (`Typeset._check_layout_item`: a number that follows a
value, whose glyphs change with it).

The request is the base state's: a key pose declared on the timeline (`.animate` on a
container) changes what the engine draws from its time on, never what Python reads.
"""

from __future__ import annotations

import math
import weakref
from dataclasses import dataclass, fields
from typing import NamedTuple

from palladion.core import Equation, Flex, Grid, GridTrack, Node, Path, Text
from palladion.core.nodes import ITEM_ALIGN
from palladion.expr import Expr
from palladion.ir import schema_fb as fb
from palladion.mobject.membership import owner_of, reachable
from palladion.mobject.typeset import (MeasureProviderUnset, RecordedBoxes, Typeset, TypesetRequest, node_request,
                                       measure_provider)
from palladion.mobject.values import fold

_CONTAINERS = (fb.NodeKind.FlexContainer, fb.NodeKind.GridContainer)
_NAMES = {k: {v: n for n, v in table.items()} for k, table in
          (("direction", Flex.DIRECTIONS), ("align", Flex.ALIGN), ("justify", Flex.JUSTIFY), ("item", ITEM_ALIGN))}


@dataclass(frozen=True)
class FlexLayout:
    """A flex container's members, as the core `Flex` has them (lengths in units)."""

    direction: str = "row"
    wrap: bool = False
    align: str = "start"
    justify: str = "start"
    gap: float = 0.0
    padding: float = 0.0
    width: float | None = None  # None: sized to its items
    height: float | None = None


@dataclass(frozen=True)
class GridLayout:
    """A grid container's members, as the core `Grid` has them (lengths in units). Tracks,
    when given, are the tracks, and `columns`/`rows` are their count."""

    columns: int = 1
    rows: int = 0
    column_gap: float = 0.0
    row_gap: float = 0.0
    width: float | None = None
    height: float | None = None
    padding: float | None = None
    column_tracks: tuple[GridTrack, ...] | None = None
    row_tracks: tuple[GridTrack, ...] | None = None
    areas: tuple[str, ...] | None = None
    align: str = "stretch"  # absent: the schema's default, CSS's `normal`
    justify_items: str = "stretch"


@dataclass(frozen=True)
class ItemLayout:
    """What an item in the flow states (package.fbs LayoutItem), lengths in units; the
    schema's defaults where it states nothing."""

    order: int = 0
    grow: float = 0.0
    shrink: float = 0.0
    basis: float | None = None  # None: auto
    align_self: str = "auto"
    justify_self: str = "auto"
    area: str | None = None
    column: int = 0
    row: int = 0
    column_span: int = 1
    row_span: int = 1
    width: float | None = None  # None: its content's size
    height: float | None = None


_AFFINE_ID = ((1.0, 0.0, 0.0, 0.0), (0.0, 1.0, 0.0, 0.0), (0.0, 0.0, 1.0, 0.0))


def _mul(a, b) -> tuple:
    """`a * b` of two 3x4 affines (rows x, y, z; the last column the translation), summed
    in the order layout_items.cpp's `Affine::operator*` sums."""
    out = []
    for i in range(3):
        row = []
        for j in range(4):
            v = a[i][3] if j == 3 else 0.0
            for k in range(3):
                v = v + a[i][k] * b[k][j]
            row.append(v)
        out.append(tuple(row))
    return tuple(out)


def _planar_identity(a) -> bool:
    return a[0][0] == 1 and a[0][1] == 0 and a[0][3] == 0 and a[1][0] == 0 and a[1][1] == 1 and a[1][3] == 0


def _put(a, x: float, y: float) -> tuple[float, float]:
    """A point of the plane z = 0 under `a`, as `Items::Bounds::add` maps it."""
    if _planar_identity(a):
        return x, y
    return a[0][0] * x + a[0][1] * y + a[0][3], a[1][0] * x + a[1][1] * y + a[1][3]


@dataclass(frozen=True)
class GroupExtent:
    """A `Group` item's subtree in the group's measured frame, as the build's layout stage
    measures it (cpp/daemon/jobs/src/layout_items.cpp, `Items::measure` for a Group and
    `Items::contribute`): every node beneath the group under the group's measured linear
    part composed with each node's own transform down to it (translation included).

    `bounds` is `(x0, y0, x1, y1)` over every path's control points so mapped (None when
    no path has any); `typeset` is each text and equation beneath it as `(request, em,
    affine)`, its 3x4 affine into the frame (rows x, y, z), since its box is the
    provider's to typeset: the corners `(0, -depth)` to `(width, height)` of its typeset
    box go under that affine. A glyph, a tracker, an audio stem or a group beneath it adds
    nothing of its own. `extent` is the box the stage computes from them."""

    bounds: tuple[float, float, float, float] | None
    typeset: tuple[tuple[TypesetRequest, float, tuple], ...] = ()

    def extent(self, metrics=None) -> tuple[float, float, float, float]:
        """`(width, height, origin_x, origin_y)`, the stage's `Bounds::extent`: the box,
        with the point the group's local origin goes to measured from its top-left corner
        (x right, y down); an empty extent is a point at the origin. `metrics(request,
        em)` answers a typeset leaf's `(width, height, depth)` in units; needed only when
        the group holds one."""
        pts = [] if self.bounds is None else [(self.bounds[0], self.bounds[1]), (self.bounds[2], self.bounds[3])]
        if self.typeset and metrics is None:
            raise ValueError("a group holding a text or an equation is measured from its typeset boxes: give "
                             "metrics(request, em) -> (width, height, depth)")
        for request, em, a in self.typeset:
            w, h, d = metrics(request, em)
            pts.extend(_put(a, x, y) for x in (0.0, w) for y in (-d, h))
        if not pts:
            return (0.0, 0.0, 0.0, 0.0)
        x0, x1 = min(p[0] for p in pts), max(p[0] for p in pts)
        y0, y1 = min(p[1] for p in pts), max(p[1] for p in pts)
        return (x1 - x0, y1 - y0, -x0, y1)


@dataclass(frozen=True)
class LayoutNode:
    """One node of a request: a container, a typeset leaf (`typeset` with its `em`), or a
    box leaf (`box`, `(width, height, origin_x, origin_y)`)."""

    parent: int | None
    container: FlexLayout | GridLayout | None = None
    typeset: TypesetRequest | None = None
    em: float | None = None
    box: tuple[float, float, float, float] | None = None
    group: GroupExtent | None = None
    item: ItemLayout | None = None  # what it states as an item of its parent; None: nothing
    # Its constant base linear part as the stage measures it (`measured_linear`), rows of the
    # 3x3 matrix; None for the identity, and for the root, whose own transform places the
    # solved tree and changes no box in it.
    linear: tuple[tuple[float, float, float], ...] | None = None

    def __post_init__(self) -> None:
        if (self.container is not None) + (self.typeset is not None) + (self.box is not None) + \
                (self.group is not None) != 1:
            raise ValueError("a layout node is a container, a typeset leaf, a box or a group")
        if (self.typeset is None) != (self.em is None):
            raise ValueError("a typeset leaf, and only one, carries its em")


@dataclass(frozen=True)
class LayoutRequest:
    """A layout tree: node 0 the root container, every other node after its parent."""

    nodes: tuple[LayoutNode, ...]

    def __str__(self) -> str:
        def stated(x) -> str:
            """The members `x` states off its class's defaults."""
            return "".join(f", {f.name} {getattr(x, f.name)!r}" for f in fields(x)
                           if getattr(x, f.name) != f.default)

        def show(i: int) -> str:
            n = self.nodes[i]
            item = "" if n.item is None else f" as item({stated(n.item)[2:]})"
            if n.linear is not None:
                item += f" under {n.linear!r}"
            if n.box is not None:
                return f"box {n.box[0]:g}x{n.box[1]:g}{item}"
            if n.group is not None:
                return f"group({n.group.bounds!r}, {len(n.group.typeset)} typeset){item}"
            if n.typeset is not None:
                return f"{n.typeset.kind} {n.typeset.source!r}{item}"
            c = n.container
            kids = [show(k) for k, m in enumerate(self.nodes) if m.parent == i]
            return f"{type(c).__name__.removesuffix('Layout').lower()}({stated(c)[2:]}){item}[{', '.join(kids)}]"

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


def _length(node: Node, name: str, value=None, whose: str = "its") -> float | None:
    """A length member of `node` (`value` when given: an item's) as a number; None when
    absent; refused when it is an expression."""
    v = getattr(node, name) if value is None else value
    if v is None:
        return None
    v = fold(v[0])
    if isinstance(v, Expr):
        raise TypeError(f"{label(node)}: {whose} {name} is an expression, so its layout changes as the expression "
                        "does and Python has no one layout to read: read the item through the engine instead, as "
                        "`item.live` (and `a.always.next_to(item, ...)` to follow it), which the layout places on "
                        "every frame")
    return float(v)


def flowing(n: Node) -> bool:
    """Whether the node is in its container's flow on the base."""
    return n.layout_item is None or n.layout_item.get("in_flow", True)


_ITEM_LENGTHS = ("basis", "width", "height")
_FLEX_ONLY = ("grow", "shrink", "basis")  # a grid does not read them (CSS), nor does the stage


def _item(n: Node, in_grid: bool) -> ItemLayout | None:
    """What `n` states as an item of its parent (a grid where `in_grid`), in the request's
    terms; None when it states nothing the parent reads but its place in the flow."""
    stated = {k: v for k, v in (n.layout_item or {}).items()
              if k != "in_flow" and not (in_grid and k in _FLEX_ONLY)}
    if not stated:
        return None
    out = {}
    for k, v in stated.items():
        if k in _ITEM_LENGTHS:
            out[k] = _length(n, k, v, "its item member")
        elif k in ("align_self", "justify_self"):
            out[k] = _NAMES["item"][v]
        else:
            out[k] = v
    return ItemLayout(**out)


def _grid_align(v) -> str:
    """A grid's `align` or `justify_items`: absent is the schema's default, stretch."""
    return "stretch" if v is None else _NAMES["align"][v]


_IDENTITY = ((1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0))


def _reads_and_varies(v) -> tuple[bool, bool]:
    """Whether expression `v` reads the scene (a node's value), and whether it varies of
    itself: time, a runtime input, a parameter, or a loop variable free outside its loop
    (`has_loop` is scoped: a loop binds its own index and state). The stage's facts
    (layout_items.cpp, `base`: `has_read`; `has_time`, `has_runtime_input`, `free`,
    `params`)."""
    from palladion.expr import leaves

    varies = v.has_runtime_input or v.has_param or v.has_loop
    reads = False
    for x in leaves(v):
        if x.op == fb.ExprOp.Read:
            reads = True
        elif x.op == fb.ExprOp.Time:
            varies = True
    return reads, varies


def _base(node: Node, prop: str, unset: tuple, *, refuse: bool = False) -> tuple:
    """A property's constant base value (`Node.base`: authored, never evaluated); `unset`
    where it varies or is FROM_CURRENT: the stage measures only the constant part, and a
    value that varies acts as a clip does. With `refuse`, the property is classified whole,
    as the stage's `Items::base` classifies its outputs: unset when any component varies;
    else refused when any component reads the scene (constant only through a read, it
    cannot be evaluated before layout). The stage measures such a read as varying when a
    clip animates the node it reads; Python, asking before the timeline exists, cannot tell
    the two apart, so it refuses both."""
    v = node.base(prop)
    comps = v if isinstance(v, tuple) else (v,)
    if refuse:
        facts = [_reads_and_varies(c) for c in comps if isinstance(c, Expr)]
        if any(varies for _, varies in facts):
            return unset
        if any(reads for reads, _ in facts):
            raise TypeError(f"{label(node)}: its base {prop} is read from the scene (another node's value), which "
                            "the build cannot evaluate before layout, so the room it takes is unknown: write the "
                            "value itself, or read the item through the engine, as `item.live`")
    out = tuple(fold(c) for c in comps)
    return out if all(isinstance(c, float) for c in out) else unset


def measured_linear(node: Node, *, refuse: bool = False) -> tuple[tuple[float, float, float], ...]:
    """`node`'s base linear part as the build's layout stage measures it, R · Rz(angle) · S
    (cpp/daemon/jobs/src/layout_items.cpp, `Items::transform` without the translation),
    as the rows of a 3x3 matrix. A rotation is normalized as the evaluator's is; one of
    no finite length is the identity."""
    x, y, z, w = _base(node, "rotation", (0.0, 0.0, 0.0, 1.0), refuse=refuse)
    norm = math.sqrt(x * x + y * y + z * z + w * w)
    if math.isfinite(norm) and norm > 0:
        x, y, z, w = x / norm, y / norm, z / norm, w / norm
    else:
        x, y, z, w = 0.0, 0.0, 0.0, 1.0
    (a,) = _base(node, "angle", (0.0,), refuse=refuse)
    s = _base(node, "scale", (1.0, 1.0, 1.0), refuse=refuse)
    r = ((1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)),
         (2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)),
         (2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)))
    rz = ((math.cos(a), -math.sin(a), 0.0), (math.sin(a), math.cos(a), 0.0), (0.0, 0.0, 1.0))
    return tuple(tuple((r[i][0] * rz[0][j] + r[i][1] * rz[1][j] + r[i][2] * rz[2][j]) * s[j] for j in range(3))
                 for i in range(3))


def uniform_scale(m) -> float | None:
    """The positive uniform scale `m` acts as in the plane, to the stage's relative
    tolerance (layout_items.cpp, `uniform_scale`); None where it is not one."""
    k = max(abs(m[0][0]), abs(m[0][1]), abs(m[1][0]), abs(m[1][1]))
    tol = 1e-12 * k
    if not (m[0][0] > 0 and m[1][1] > 0 and math.isfinite(k) and abs(m[0][1]) <= tol and abs(m[1][0]) <= tol
            and abs(m[0][0] - m[1][1]) <= tol):
        return None
    return m[0][0]


def _affine(node: Node) -> tuple:
    """`node`'s base T · R · Rz(angle) · S as the stage measures it (`Items::transform` with
    the translation), a 3x4 affine; a translation that varies acts as unset."""
    m = measured_linear(node, refuse=True)
    t = _base(node, "translation", (0.0, 0.0, 0.0), refuse=True)
    return tuple((*m[i], t[i]) for i in range(3))


def _group_extent(n: Node, item_of: Node, typeset_handles) -> GroupExtent:
    """The stage's measure of Group item `n` (`Items::measure` for a Group, and
    `Items::contribute` beneath it), refusing what the stage refuses beneath a group."""
    m = tuple((*row, 0.0) for row in measured_linear(n, refuse=True))  # the measured linear part, no translation
    xs: list[float] = []
    ys: list[float] = []
    typeset: list = []
    arranged: list = []  # the numbers, and the ink of every other typeset beside them
    stack = [(c, m) for c in reversed(n.children)]  # each node with its parent's affine into the frame
    while stack:
        c, above = stack.pop()
        if isinstance(c, (Equation, Text)):
            h = typeset_handles().get(id(c))
            if h is not None:
                h._check_layout_item(item_of)
            if h is not None and h.__dict__.get("_external_tex"):
                h._check_page()
            if h is not None and h._centring_pending():
                h._hand_over()  # as the hand-over will: centred on its ink, where the stage measures it
        a = _mul(above, _affine(c))
        if isinstance(c, (Equation, Text)):
            typeset.append((_node_request(c) if h is None else h._request(), float(c.style.font_size), a))
            if h is not None:
                arranged.append((h, a))
        elif isinstance(c, Path):
            for x, y in c.points.reshape(-1, 2):
                px, py = _put(a, float(x), float(y))
                xs.append(px)
                ys.append(py)
        elif c.KIND not in (fb.NodeKind.Group, fb.NodeKind.Glyph, fb.NodeKind.Tracker, fb.NodeKind.AudioStemNode):
            what = (", a container, whose size is the layout's to solve" if c.KIND in _CONTAINERS else
                    " (a path the layout reads no path data of)" if c.KIND == fb.NodeKind.Path2D else "")
            raise TypeError(f"{label(n)}, an item of {label(item_of)}, is laid out as one box over the paths, texts "
                            f"and groups beneath it, and {label(c)} beneath it is not one of those{what}: make it an "
                            "item of its own, or place the group by its transform outside the container")
        stack.extend((k, a) for k in reversed(c.children))
    bounds = (min(xs), min(ys), max(xs), max(ys)) if xs else None
    _check_arranged(n, item_of, bounds, arranged)
    return GroupExtent(bounds, tuple(typeset))


def _box_under(a, box) -> tuple[float, float, float, float]:
    pts = [_put(a, x, y) for x in (box[0], box[2]) for y in (box[1], box[3])]
    return _union([(x, y, x, y) for x, y in pts])


def _union(boxes) -> tuple[float, float, float, float]:
    x0, y0, x1, y1 = zip(*boxes)
    return min(x0), min(y0), max(x1), max(y1)


def _check_arranged(n: Node, item_of: Node, bounds, typesets) -> None:
    """Refuses group item `n` where the stage would give it another box than the one it
    draws: beneath a group it adds each number's typeset box (`Items::contribute`), not
    its arranged digits (`Typeset._layout_room`). A box that lies within the rest of the
    group (a cell inside its table's lines) changes nothing."""
    if all(h._layout_room() is None for h, _ in typesets):
        return
    rest = [] if bounds is None else [bounds]
    numbers = []
    for h, a in typesets:
        if (room := h._layout_room()) is None:
            rest.append(_box_under(a, h._ink_box()))
        else:
            numbers.append((h, _box_under(a, room.raw), _box_under(a, room.ink)))
    taken, drawn = (_union(rest + [x[i] for x in numbers]) for i in (1, 2))
    if max(abs(p - q) for p, q in zip(taken, drawn)) <= 1e-6:
        return

    def beyond(x) -> float:
        return max(max(d - t if i < 2 else t - d, 0.0) for i, (t, d) in enumerate(zip(x[1], drawn)))

    h = max(numbers, key=beyond)[0]
    raise NotImplementedError(
        f"{type(h).__name__} showing {h._describe()}: it is beneath {label(n)}, which {label(item_of)} lays out as one "
        "box, and the layout would count the number as its equation typesets it, not where its digits are arranged, so "
        f"the box would not be the one {label(n)} draws: place {label(n)} by the container instead with next_to, give "
        "these entries as MathTex (a `Matrix` or `MathTable`), or take it out of the flow (`row.layout(item, "
        "in_flow=False)`)")


def check_group_numbers(container, entering: set[int] | None = None) -> None:
    """`_check_arranged` of `container`'s group items in the flow on the base, or among those
    `entering` it in a pose, whether or not anything read the layout."""
    groups = [n for n in container.node.children if n.KIND == fb.NodeKind.Group
              and (flowing(n) if entering is None else id(n) in entering)]
    if not groups:
        return
    found = {id(h.node): h for h in reachable([container]) if isinstance(h, Typeset)}
    for n in groups:
        stack = list(n.children)
        while stack:
            c = stack.pop()
            if (h := found.get(id(c))) is not None and h._layout_room() is not None:
                _group_extent(n, container.node, lambda: found)
                break
            stack.extend(c.children)


def _node_request(n: Node) -> TypesetRequest:
    """A typeset node's request from the node itself, for a node no `Typeset` handle stands
    for (a core node wrapped as a `Mobject`): what `Typeset._request` reads, from the same node."""
    return node_request(n, "math" if isinstance(n, Equation) else "text")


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
        if isinstance(n, (Equation, Text)) and (h := typeset_handles().get(id(n))) is not None:
            h._check_layout_item(container)
        item = None if parent is None else _item(n, isinstance(container, Grid))
        if isinstance(n, Equation):
            h = typeset_handles().get(id(n))
            if h is not None and h.__dict__.get("_external_tex"):
                h._check_page()  # a locked page may settle deferred size options
        linear = None if parent is None else measured_linear(n, refuse=True)
        if linear == _IDENTITY:
            linear = None
        if isinstance(n, Flex):
            out[me] = LayoutNode(parent, container=FlexLayout(
                _NAMES["direction"][n.direction], n.wrap, _NAMES["align"][n.align], _NAMES["justify"][n.justify],
                _length(n, "gap"), _length(n, "padding"), _length(n, "width"), _length(n, "height")), item=item, linear=linear)
        elif isinstance(n, Grid):
            out[me] = LayoutNode(parent, container=GridLayout(
                n.columns, n.rows, _length(n, "column_gap"), _length(n, "row_gap"), _length(n, "width"),
                _length(n, "height"), _length(n, "padding"), n.column_tracks, n.row_tracks, n.areas,
                _grid_align(n.align), _grid_align(n.justify_items)), item=item, linear=linear)
        elif isinstance(n, (Equation, Text)):
            h = typeset_handles().get(id(n))
            out[me] = LayoutNode(parent, typeset=_node_request(n) if h is None else h._request(),
                                 em=float(n.style.font_size), item=item, linear=linear)
        elif isinstance(n, Path):
            p = n.points.reshape(-1, 2)
            if len(p):
                (x0, y0), (x1, y1) = p.min(axis=0), p.max(axis=0)
                box = (float(x1 - x0), float(y1 - y0), float(-x0), float(y1))
            else:
                box = (0.0, 0.0, 0.0, 0.0)
            out[me] = LayoutNode(parent, box=box, item=item, linear=linear)
        elif n.KIND == fb.NodeKind.Group and parent is not None:
            out[me] = LayoutNode(parent, group=_group_extent(n, container, typeset_handles), item=item)
        else:
            raise TypeError(f"{label(n)}, an item of {label(container)}, is not one the layout can measure: a layout "
                            "item is a text, an equation, a path, a group of those, or a flex or grid container; "
                            "put it in one of "
                            "those forms, or place it by its transform outside the container")
        if out[me].container is not None:
            for c in n.children:
                if flowing(c):  # out of the flow: no slot, so not asked for
                    visit(c, me, n)

    visit(root.node, None, None)
    return LayoutRequest(tuple(out)), nodes


def laid_out_by(node: Node, *, entering: set[int] | None = None) -> Node | None:
    """The container whose layout measures `node` on the base (or among the items
    entering flow in one pose, by node id): the nearest container above it, where the
    item in the flow that holds it is `node` itself or a group (the stage measures a
    group item as one box over its whole subtree, through equations and paths too);
    else None."""
    n = node
    while n.parent is not None and n.parent.KIND not in _CONTAINERS:
        n = n.parent
    if n.parent is None:
        return None
    if n is not node and n.KIND != fb.NodeKind.Group:
        return None  # the item is a text or equation, measured as itself, not over what is inside it
    if entering is not None:
        return n.parent if id(n) in entering else None
    return n.parent if flowing(n) else None


def out_of_flow(node: Node, subject: str) -> TypeError:
    """The refusal of a read of `node` when it, or a container it is inside, is out of the
    flow: it has no slot, so the layout gives no place for Python to read."""
    n = node
    while n.parent is not None and flowing(n):
        n = n.parent
    inside = "" if n is node else f", and {label(node)} is inside it"
    return TypeError(f"reading {subject}: {label(n)} is out of the flow of {label(n.parent)}{inside}, so it has no "
                     "slot in the layout and Python has no place to read: put it in the flow (`layout(item, "
                     "in_flow=True)` on its container) and read it then, or read it through the engine, as "
                     "`item.live`, which the layout places from the pose that puts it in the flow")


def check_flow(node: Node, subject: str) -> None:
    """Refuses a read of `node` when it, or a container it is inside, is out of the flow."""
    n = node
    while n.parent is not None and n.parent.KIND in _CONTAINERS:
        if not flowing(n):
            raise out_of_flow(node, subject)
        n = n.parent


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


class LayoutResult(NamedTuple):
    boxes: tuple
    # Node-local ink for text that the layout re-set, keyed by request slot.
    text_ink: dict[int, tuple[float, float, float, float]]


# The last answer per root container: (provider, request, result). A tree asks again when
# its request differs (a member added or removed, an item's geometry edited) or the
# provider changed. Held beside the handle, so neither a copy nor a pickle carries it.
_SOLVED: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()


def solve(container, subject: str) -> dict[int, LayoutBox]:
    """The solved box of every node in `container`'s layout tree, by `id` of the core node,
    asked of the measure provider once per state of the tree. `subject` names what is read,
    for the message when there is no provider to ask."""
    nodes, result = _solved(container, subject)
    return {id(n): b for n, b in zip(nodes, result.boxes, strict=True)}


def placed_ink(text):
    """The first-baseline-local ink of text set again at its slot width.
    Never overwrite its intrinsic ink: a different layout may undo the wrap."""
    parent = owner_of(text)
    if not is_container(parent):
        return None
    from .reach import width_reaches
    if width_reaches(text) is None:
        return None
    nodes, result = _solved(parent, f"the ink of {label(text.node)}")
    return result.text_ink.get(nodes.index(text.node))


def _solved(container, subject):
    root = chain(container)[-1]
    request, nodes = _describe(root)
    try:
        provider = measure_provider()
    except MeasureProviderUnset:  # neither set nor registered: the refusal names the layout question
        provider = None
    # A turned path's rest AABB alone is lossy. The daemon needs, and
    # caches against, the actual wire with every contributing control.
    prepare = getattr(provider, "_prepare_layout", None)
    if prepare is not None:
        request = prepare(request, nodes)
    cached = _SOLVED.get(root)
    if cached is not None and cached[0] is provider and cached[1] == request:
        return nodes, cached[2]
    result = _ask(provider, request, root, subject)
    _SOLVED[root] = (provider, request, result)
    return nodes, result


def _ask(provider, request, root, subject: str) -> LayoutResult:
    where = (f"reading {subject} asks the layout measurement of the finished container {label(root.node)} (a layout "
             "container: the build places its items), and ")
    to_set = ("palladion.mobject.set_measure_provider(provider) (the daemon provider, or "
              "palladion.layout.measure.RecordedLayout in tests)")
    if provider is None:
        raise TypeError(where + f"no measure provider is set: set one with {to_set} that answers "
                        "layout_boxes(request)")
    ask = getattr(provider, "layout_boxes", None)
    if not callable(ask):
        raise TypeError(where + f"the measure provider {type(provider).__name__} does not answer "
                        f"layout_boxes(request): set one that does with {to_set}")
    raw = ask(request)
    if not isinstance(raw, LayoutResult):
        raw = LayoutResult(raw, {})  # an ordinary boxes-only provider
    answer = [LayoutBox(*(float(v) for v in b)) for b in raw.boxes]
    if len(answer) != len(request.nodes):
        raise ValueError(f"{label(root.node)}: the layout of {len(request.nodes)} nodes was answered with "
                         f"{len(answer)} box{'es' if len(answer) != 1 else ''}")
    return LayoutResult(tuple(answer), raw.text_ink)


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


__all__ = ["FlexLayout", "GridLayout", "GroupExtent", "ItemLayout", "LayoutNode", "LayoutRequest", "LayoutBox", "RecordedLayout",
           "layout_request"]
