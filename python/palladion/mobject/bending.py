"""A bending said once, over all that a group holds: `town.bent_by(f, stiff=[...])` (C3's words;
docs/doperpowers/specs/2026-12-25-bending.md).

- **What an author says:** `f(x, y, z)` gives the place where what is at x, y, z goes, in the scene's coordinates as the thing
  stands at that line. From there on the bending goes along with the thing: moved, turned and grown as it is.
- **What a handle holds**, on itself as its distance is (`world.py`), so that a copy has its own: `_bent_by`, a `Bend` for each
  statement, and in each a `share`, an ordinary value: 0 before its line, 1 from it on, what an `.animate` runs through and
  what `bent_by(None)` takes back to 0. A `P.Group` has no node, so it is given one that draws nothing, which every move of the
  group reaches as it reaches a member (`collection.Group._carries`): where that stands is where the group's space has gone.
- **What the package holds** is `Surface.bend`, of each surface by itself, and ordinary values: no node of it says "bend".
  `place` writes them once a compile, after every clip and before what is read is gathered, so that a frame built alone finds
  them too. Surfaces bend. Copies ride, by their table's places and turns; lamps, cameras, signs, glows, and what `stiff` names
  ride too, each in a group of its own that turns by the map's slope there. What is flat in the frame does neither, and what
  it reads of a bent thing, `view.label(words, at=ball)`, is where that is seen.
- **In order:** what is said of a part comes before what is said of the whole, and else the lines one after another."""

from __future__ import annotations

import math
from dataclasses import replace
from typing import NamedTuple

import numpy as np

from palladion import expr as X
from palladion.core import Camera as CameraNode
from palladion.core import Group as GroupNode
from palladion.core import Light, Node, PLACING, Surface
from palladion.core import meshes, shapes
from palladion.core.lighting import _Start, _Unknown
from palladion.core.nodes import Density
from palladion.core.tables import ColumnTarget, Copies
from palladion.expr import Expr, Op, call_site
from palladion.ir import schema_fb as fb

from . import at_line
from .frame import add, mul, multiplied
from .values import fold, is_expr

ANY = [False]  # whether something of this process is bent: a scene of none pays nothing
_MADE = [0]
_SELF = ((1.0, 0.0, 0.0, 0.0), (0.0, 1.0, 0.0, 0.0), (0.0, 0.0, 1.0, 0.0))
_FLAT = frozenset((fb.NodeKind.Path2D, fb.NodeKind.Text, fb.NodeKind.Equation, fb.NodeKind.Glyph))
_FAR = frozenset((fb.LightKind.Directional, fb.LightKind.Environment, fb.LightKind.Sky, fb.LightKind.Fill))  # they have no place
_FINE = 64  # how many edges of a mesh's triangles reach across all that is bent, at least


class Bend(NamedTuple):
    map: tuple  # x, y and z of param(0) to param(2)
    share: object  # ValueTracker
    stood: tuple | None  # from the space of the handle's node to the scene's, when it was said; None: they were one
    stiff: tuple  # handles
    site: tuple
    order: int


def _refuse(message: str, site=None):
    from palladion.ir.diagnostics import DiagnosticError

    raise DiagnosticError("BEND_UNSUPPORTED", message, *(call_site() if site is None else site)[:2])


# -- what an author says -----------------------------------------------------------------------------
def bent_by(h, f, stiff=None):
    from .handle import guard_family, is_view
    from .tracker import ValueTracker

    view = is_view(h)
    real = h._real if view else h
    if f is None:
        if stiff is not None:
            raise TypeError("bent_by(None, stiff=...): what is straight has nothing stiff in it")
        for b in list(real.__dict__.get("_bent_by", ())):
            if view:
                h._vs.view(b.share).set_value(0)
            else:
                guard_family(h)
                b.share.set_value(0)
        return h
    if not callable(f):
        raise TypeError(f"bent_by({f!r}): give it a function of a place that returns one, `lambda x, y, z: (x, y, z + .2*X.sin(x))`, "
                        "or None to make it straight again")
    if view and h._vs.builder is None:
        raise TypeError("bent_by of x.live: bend the object itself")
    if not view:
        guard_family(h)
    to = X.trace(f, 3)
    if len(to) != 3:
        raise ValueError(f"bent_by(f): f gives the place where what is at x, y, z goes, as x, y and z, and gives {len(to)} number"
                         f"{'' if len(to) == 1 else 's'}")
    parts = _stiff(real, stiff)
    stood = _stands(real)
    _MADE[0] += 1
    b = Bend(tuple(to), ValueTracker(0 if view else 1), stood, parts, call_site(), _MADE[0])
    ANY[0] = True
    real.__dict__["_bent_by"] = [*real.__dict__.get("_bent_by", ()), b]
    _in_shadow(real, b)
    for m in real.get_family()[1:]:  # which is what the film holds where `scene.add(*town)` is written: they keep it
        held = m.__dict__.setdefault("_bent_in", [])
        if all(x is not real for x in held):
            held.append(real)
    if view:
        h._vs.view(b.share).set_value(1)
    return h


def _in_shadow(h, b: Bend) -> None:
    """The copy of `h` that says how the plays so far left it, from which a copy at a later line is made, has the bending too."""
    from .copying import _copy_value, copy_node, shadowing
    from .plain_reads import Off

    if (state := at_line.script()) is None or not state.shadowed(h):
        return
    seen = state.state(h)
    with Off(), shadowing():
        if seen.node is None and h.node is not None:
            seen.node = copy_node(h.node, state.memo)
        seen.__dict__["_bent_by"] = [*seen.__dict__.get("_bent_by", ()), _copy_value(b, state.memo)]


def _stiff(h, stiff) -> tuple:
    from .handle import Mobject, own_nodes

    out, stack = [], [stiff] if stiff is not None else []
    while stack:
        s = stack.pop(0)
        if isinstance(s, (list, tuple)):
            stack[:0] = s
        elif not isinstance(s, Mobject):
            raise TypeError(f"bent_by(stiff=...): parts of {h!r} that go along in one piece, not {type(s).__name__}")
        else:
            out.append(s)
    if out:
        inside = {id(n) for t in own_nodes([h], "bent_by") for n in _below(t)}
        for s in out:
            if s is h:
                raise ValueError(f"bent_by(stiff=...): {h!r} is all that is bent: name a part of it")
            if not {id(n) for n in own_nodes([s], "bent_by(stiff=...)")} <= inside:
                raise ValueError(f"bent_by(stiff=...): {s!r} is no part of {h!r}")
    return tuple(out)


def _below(n: Node) -> list:
    out = [n]
    for m in out:
        out.extend(m.children)
    return out


def _stands(h) -> tuple | None:
    """How the node of `h` stands in the scene at this line, which is the space that `f` speaks of; it is given one where it is a
    collection."""
    if h.node is None:
        from .collection import Group

        if not isinstance(h, Group):
            raise TypeError(f"bent_by: {h!r} holds nothing that is bent: say it of a P.Group")
        h.node = GroupNode()
        return None
    if h.node.KIND in _FLAT:
        raise TypeError(f"bent_by: {h!r} is a drawing: `x.apply_function(f)` bends the points of one. A thing in space is bent, "
                        "or a group of them")
    state = at_line.script()
    node = (h if state is None else state.state(h)).node
    out, start = np.eye(4), _Start()
    try:
        while node is not None:
            out = start.placed(node) @ out
            node = node.parent
    except _Unknown:
        raise NotImplementedError(f"bent_by: where {h!r} stands at this line follows a value, so the script cannot say which place "
                                  "x, y, z is: bend a group that holds it, `P.Group(x).bent_by(f)`") from None
    return None if np.array_equal(out, np.eye(4)) else tuple(map(tuple, out[:3].tolist()))


class BendMixin:
    """What every object says of being bent."""

    def bent_by(self, f, *, stiff=None):
        """Bends all that is in it, now or later, from this line on: `f(x, y, z)` gives the place where what is at x, y, z goes.

            quake = lambda x, y, z: (x, y, z + .3 * X.exp(-x*x) * X.sin(6*x - 9*P.time()))
            town.bent_by(quake, stiff=[lighthouse, bridge])

        x, y and z are the scene's, as the thing stands at this line; afterwards the bending goes along with it when it is moved,
        turned or grown. It may read the time, trackers and where things are, as any formula. Surfaces and solids bend. What a
        `P.Copies` draws goes along instead, each copy in its shape, turned as the ground there is, and so do lamps, cameras,
        signs (`P.InWorld`) and lights in the air, without a word, and `stiff=` names what else is to go along in one piece.
        A colour by x, y or z, an image and a material stay with the matter.

        A second line bends what the first has bent. `town.bent_by(None)` makes it straight again. `town.animate.bent_by(f)`
        goes there straight from how it stands, and `town.animate.bent_by(None)` back. For a bending that grows, let `f` read a
        tracker. Its size and place as the script reads them, `town.get_center()`, are the unbent thing's; what follows it in
        the film, `view.label(words, at=ball)`, follows the bent one."""
        return bent_by(self, f, stiff)


class ReadBeforeBentWarning(UserWarning):
    """A copy's place was read as numbers before anything was bent (`BENT_AFTER_READ`)."""


def _tell_read(site) -> None:
    from palladion.ir.diagnostics import warn_at

    warn_at(ReadBeforeBentWarning("BENT_AFTER_READ: where this copy stands is read before the line that bends the copies, so what stands or "
                                  "looks there stays where the copy would be unbent: write that line first"), *site[:2])


# -- what the package holds --------------------------------------------------------------------------
class _Act(NamedTuple):
    map: tuple
    share: object  # a number, or an expression
    node: Node  # whose space it is, after `stood`
    stood: tuple | None
    stiff: frozenset  # ids of nodes
    things: tuple  # those of each thing that is stiff
    site: tuple


def _bent(compiler) -> list:
    """The handles of the film that are bent or are in what is, those of a part before those of the whole."""
    from .world import _handles

    out, seen, stack = [], set(), list(_handles(compiler))
    while stack:
        h = stack.pop()
        if id(h) in seen:
            continue
        seen.add(id(h))
        if h.__dict__.get("_bent_by"):
            out.append(h)
        stack.extend(h.__dict__.get("_bent_in", ()))
        stack.extend(up for ref in h.__dict__.get("_parents", {}).values() if (up := ref()) is not None)
    return out


def place(compiler) -> None:
    """Writes what is bent into the scene's tree (the module's docstring)."""
    if ANY[0] and (handles := _bent(compiler)):
        _Placing(compiler.core, handles).run()


def _product(A, B) -> tuple:
    """`A` after `B`, both three rows of four."""
    out = []
    for r in A:
        row = [0.0] * 4
        for k in range(3):
            for j in range(4):
                row[j] = add(row[j], mul(r[k], B[k][j]))
        row[3] = add(row[3], r[3])
        out.append(tuple(row))
    return tuple(out)


def _at(A, p) -> tuple:
    if A is _SELF:
        return tuple(p)
    return tuple(add(add(add(mul(r[0], p[0]), mul(r[1], p[1])), mul(r[2], p[2])), r[3]) for r in A)


def _cross(a, b) -> tuple:
    return tuple(add(mul(a[i], b[j]), mul(-1.0, mul(a[j], b[i]))) for i, j in ((1, 2), (2, 0), (0, 1)))


def _dot(a, b):
    return add(add(mul(a[0], b[0]), mul(a[1], b[1])), mul(a[2], b[2]))


def _inverse(A) -> tuple:
    if A is _SELF:
        return A
    if not any(is_expr(v) for r in A for v in r):
        M = np.vstack([np.array(A, dtype=float), [0, 0, 0, 1]])
        if abs(np.linalg.det(M)) < 1e-300:
            return tuple((*[0.0] * 3, -r[3]) for r in A)
        return tuple(map(tuple, np.linalg.inv(M)[:3].tolist()))
    columns = [tuple(A[i][j] for i in range(3)) for j in range(3)]
    rows = [_cross(columns[1], columns[2]), _cross(columns[2], columns[0]), _cross(columns[0], columns[1])]
    det, off = _dot(rows[0], columns[0]), tuple(A[i][3] for i in range(3))
    rows = [tuple(fold(v / det) for v in r) for r in rows]
    return tuple((*r, mul(-1.0, _dot(r, off))) for r in rows)


def _root(v):
    return X.sqrt(v) if is_expr(v) else math.sqrt(v)


def _slope(to: tuple) -> list:
    """How `to`, x, y and z of param(0) to param(2), changes along each: three columns."""
    from palladion.plot._derivative import derivative

    out = []
    for k in range(3):
        swap = {0: X.param(k), k: X.param(0)}
        try:
            d = to if k == 0 else X.substitute(to, swap)
            d = derivative(d)
            d = d if k == 0 else X.substitute(d, swap)
        except NotImplementedError:  # through a loop or a table: by two places near it
            h = 1e-3
            a, b = (X.substitute(to, {k: X.param(k) + s}) for s in (h, -h))
            d = tuple((p - q) / (2 * h) for p, q in zip(a, b, strict=True))
        out.append(tuple(map(fold, d)))
    return out


def turned(columns: list) -> tuple:
    """The turn, x, y, z and w, nearest to a slope: its polar part, a mirror's taken back."""
    out = []
    for k, c in enumerate(columns):  # a map that leaves a direction out, a sheet's through its thickness: across the other two
        a, b = columns[(k + 1) % 3], columns[(k + 2) % 3]
        size, least = _dot(c, c), mul(1e-12, add(add(_dot(a, a), _dot(b, b)), 1e-30))
        if is_expr(size) or is_expr(least) or size <= least:
            n = _cross(a, b)
            by = X.sqrt(X.maximum(_root(_dot(a, a)) * _root(_dot(b, b)), 1e-30))
            flat = size <= least
            c = tuple(fold(X.where(flat, v / by, c[i])) if is_expr(fold(flat)) else fold(v / by) if flat else c[i] for i, v in enumerate(n))
        out.append(c)
    m = out
    for step in range(5):
        rows = [_cross(m[1], m[2]), _cross(m[2], m[0]), _cross(m[0], m[1])]  # of its inverse, turned over: its columns, times det
        det = _dot(rows[0], m[0])
        if step == 0:  # to a size of 1, and out of the mirror
            one = X.exp(X.log(X.maximum(abs(X.lift(det)), 1e-30)) / -3) * X.where(X.lift(det) < 0, -1, 1)
            m = [tuple(mul(one, v) for v in c) for c in m]
            rows = [tuple(mul(one * one, v) for v in r) for r in rows]
            det = fold(det * one * one * one)
        m = [tuple(fold(mul(.5, add(v, fold(w / det)))) for v, w in zip(c, r, strict=True)) for c, r in zip(m, rows, strict=True)]
    r = [[m[j][i] for j in range(3)] for i in range(3)]
    ways = (  # by whichever of the four is the largest
        (fold(1 + r[0][0] + r[1][1] + r[2][2]), (r[2][1] - r[1][2], r[0][2] - r[2][0], r[1][0] - r[0][1], None)),
        (fold(1 + r[0][0] - r[1][1] - r[2][2]), (None, r[0][1] + r[1][0], r[0][2] + r[2][0], r[2][1] - r[1][2])),
        (fold(1 + r[1][1] - r[0][0] - r[2][2]), (r[0][1] + r[1][0], None, r[1][2] + r[2][1], r[0][2] - r[2][0])),
        (fold(1 + r[2][2] - r[0][0] - r[1][1]), (r[0][2] + r[2][0], r[1][2] + r[2][1], None, r[1][0] - r[0][1])))
    best, size = [ways[0][0] if v is None else v for v in ways[0][1]], ways[0][0]
    for t, q in ways[1:]:
        more = X.lift(t) > size
        best = [X.where(more, t if v is None else v, was) for v, was in zip(q, best, strict=True)]
        size = X.where(more, t, size)
    long = X.sqrt(sum((X.lift(v) * v for v in best[1:]), X.lift(best[0]) * best[0]))
    return tuple(fold(v / long) for v in best)


def _matrix(q) -> list:
    """The rows of a turn of length 1."""
    x, y, z, w = q
    two = lambda a, b, c, d: mul(2.0, add(mul(a, b), mul(c, d)))  # noqa: E731
    minus = lambda v: mul(-1.0, v)  # noqa: E731
    return [(add(1.0, minus(two(y, y, z, z))), two(x, y, minus(z), w), two(x, z, y, w)),
            (two(x, y, z, w), add(1.0, minus(two(x, x, z, z))), two(y, z, minus(x), w)),
            (two(x, z, minus(y), w), two(y, z, x, w), add(1.0, minus(two(x, x, y, y))))]


class _Placing:
    def __init__(self, core, handles: list):
        self.core, self.root = core, core.root
        said = sorted(((len(h.get_family()), b.order, h, b) for h in handles for b in h._bent_by), key=lambda s: s[:2])
        self.acts: list[_Act] = []
        self.on: dict[int, list] = {}  # by a node, the acts that are said of it
        for _, _, h, b in said:
            self._say(h, b)
        self.bends: dict[int, tuple] = {}  # by a node, those that act on it, whether it bends or rides
        self.rides: dict[int, tuple] = {}  # by a group that this puts in, those that it rides by
        self.places: dict = {}
        self.spaces: dict = {}
        self.slopes: dict = {}
        self.fine: dict = {}
        self.rest: dict[int, Node] = {}  # by a node, what stands where it would unbent
        self.formulas: list = []
        self.shapes: set[int] = set()  # and those that have their shape there too
        self.more: dict = {}  # by a table, how many columns it will have
        self.moved: dict = {}  # by a table and its column of places or turns, the column of them bent

    def _say(self, h, b: Bend) -> None:
        from .collection import Group as Collection
        from .handle import own_nodes

        share = b.share.node
        s = b.share.base if not share.clips() else None
        s = share.read("value") if s is None or is_expr(s) else float(s)
        if not is_expr(s) and s == 0:
            return
        things = tuple(frozenset(id(n) for n in own_nodes([x], "bent_by(stiff=...)")) for x in b.stiff)
        for n in own_nodes([h], "bent_by"):
            if n is not h.node or not isinstance(h, Collection):
                self.on.setdefault(id(n), []).append(len(self.acts))
        self.acts.append(_Act(b.map, s, h.node, b.stood, frozenset().union(*things), things, b.site))

    # -- what is bent ---------------------------------------------------------------------------------
    def run(self) -> None:
        if not self.acts:
            return
        surfaces, copies, riders = [], [], []
        stack = [(self.root, ())]
        while stack:
            n, acts = stack.pop()
            if (own := self.on.get(id(n))) is not None:
                acts = tuple(sorted({*acts, *own}))
            if not acts:
                stack.extend((c, ()) for c in n.children)
                continue
            kind, sign = n.KIND, n.embedding == Node.EMBEDDINGS["planar_in_world"]
            if n.embedding == Node.EMBEDDINGS["curve_3d"]:
                _refuse(f"bent_by: {n.type_name} is a line drawn in space, which does not bend yet: give it a thickness, which makes "
                        "it a solid, or leave it out of the group", self.acts[acts[0]].site)
            if kind in _FLAT and not sign or isinstance(n, Light) and n.light_kind in _FAR:
                continue
            self.bends[id(n)] = acts
            rides = acts if sign or isinstance(n, (Light, CameraNode, Density)) or kind == fb.NodeKind.VolumeField else \
                tuple(k for k in acts if id(n) in self.acts[k].stiff)
            if rides:
                riders.append((n, rides))
                acts = tuple(k for k in acts if k not in rides)
            if isinstance(n, Copies):
                if acts:
                    if (site := n.__dict__.get("read_as_numbers")) is not None:
                        _tell_read(site)
                    copies.append((n, acts))
                    self._name(n)
                    self.bends.setdefault(id(n.table), acts)
                continue
            if isinstance(n, Surface) and acts:
                surfaces.append((n, acts))
            stack.extend((c, acts) for c in n.children)
        for n, _ in riders:
            self._below(n)
        self._others()
        self._tell()
        wrapped = [(n, rides, self._wrap(n, rides)) for n, rides in riders]
        for n, acts in surfaces:
            self._bend(n, acts)
        for n, acts in copies:
            self._copies(n, acts)
        self._ride(wrapped)

    def _name(self, n: Copies) -> None:
        """Which columns of its table will say where a copy of `n` has gone (`_copies`), for who reads one of them."""
        names = [c.name for c in n.table.columns]
        at = self.more.get(id(n.table), len(names))
        self.more[id(n.table)] = at + 2
        for k, word in enumerate(("place", "turn")):
            if n.by[word] is not None:
                self.moved.setdefault((id(n.table), names.index(n.by[word])), at + k)

    def _below(self, n: Node) -> None:
        """What a thing that rides holds goes with it."""
        for m in _below(n)[1:]:
            self.bends.setdefault(id(m), self.bends[id(n)])

    def _wrap(self, n: Node, rides: tuple) -> Node:
        w, up = GroupNode(), n.parent
        w.site, w.parent = n.site, up
        up.children[next(i for i, c in enumerate(up.children) if c is n)] = w
        w.children, n.parent = [n], w
        self.rides[id(w)] = rides
        for known in (self.places, self.spaces, self.slopes):
            known.clear()
        return w

    # -- where things stand ---------------------------------------------------------------------------
    def _still(self, n: Node) -> tuple | None:
        """The place of `n` in what holds it, where it is one of numbers for the whole film."""
        got = self.places.get(id(n), self)
        if got is self:
            got = None
            stated = {k: v for k, v in n.stated_properties().items() if k in PLACING}
            if id(n) not in self.rides and not any(n.clips(p) for p in PLACING) and all(
                    type(v) is tuple and not any(isinstance(x, Expr) for x in v) for v in stated.values()):
                got = tuple(map(tuple, _Start().placed(n)[:3].tolist())) if stated else _SELF
                got = _SELF if got == _SELF else got
            self.places[id(n)] = got
        return got

    def _reach(self, n: Node, top: Node | None) -> tuple:
        """The place of `n` in the space of `top`, which holds it, or in the scene."""
        out, m = _SELF, n
        while m is not None and m is not top:
            if (at := self._still(m)) is None:
                read = lambda i, j: n.read_world(4 * j + i, frame=top)  # noqa: E731
                return tuple(tuple(read(i, j) for j in range(4)) for i in range(3))
            out = out if at is _SELF else at if out is _SELF else _product(at, out)
            m = m.parent
        return out

    def _world(self, n: Node, k: int) -> tuple:
        """The place of `n` in the scene when the act `k` comes: what rides by later ones has not yet."""
        out, at = _SELF, n
        while True:
            top = at
            while top is not None and not (id(top) in self.rides and min(self.rides[id(top)]) > k):
                top = top.parent
            if at is not top:
                out = _product(self._reach(at, top), out)
            if top is None:
                return out
            at = top.parent

    def _space(self, n: Node, k: int) -> tuple:
        """From the space of `n` to that which the act `k` speaks of, and back."""
        got = self.spaces.get((id(n), k))
        if got is not None:
            return got
        act, m, out = self.acts[k], n, None
        while m is not None and m is not act.node:
            if id(m) in self.rides and min(self.rides[id(m)]) > k:
                m = None
                break
            m = m.parent
        out = self._reach(n, m) if m is act.node else _product(_inverse(self._world(act.node, k)), self._world(n, k))
        if act.stood is not None:
            out = _product(act.stood, out)
        if not any(is_expr(v) for r in out for v in r) and np.allclose(np.array(out), np.array(_SELF), atol=1e-14):
            out = _SELF
        got = self.spaces[id(n), k] = out, _inverse(out)
        return got

    def _map(self, n: Node, acts) -> tuple:
        """Where what is at param(0) to param(2) in the space of `n` goes there."""
        at = tuple(X.param(i) for i in range(3))
        for k in acts:
            act, (there, back) = self.acts[k], self._space(n, k)
            p = tuple(map(X.lift, _at(there, at)))
            to = X.substitute(act.map, dict(enumerate(p)))
            if is_expr(act.share) or act.share != 1:
                # Not a + share (b - a), whose bounds over a box count a's width three times.
                to = tuple(add(mul(add(1.0, mul(-1.0, act.share)), a), mul(act.share, b)) for a, b in zip(p, to, strict=True))
            at = tuple(map(X.lift, _at(back, to)))
        return at

    def _with_slope(self, n: Node, acts) -> tuple:
        key = id(n), tuple(acts)
        got = self.slopes.get(key)
        if got is None:
            to = self._map(n, acts)
            got = self.slopes[key] = to, _slope(to)
        return got

    # -- what others read of it -----------------------------------------------------------------------
    def _others(self) -> None:
        """The nodes that are read and in no tree yet, a tracker that follows a thing, are changed with the rest."""
        from palladion.timeline.view import _exprs_of

        self.tops, seen, stack = [self.root], {id(self.root)}, [self.root]
        while stack:
            for n in _below(stack.pop()):
                for e in _reads(_exprs_of(n)):
                    top = e.owner.node if e.op == Op.Read else e.owner.table
                    while top.parent is not None:
                        top = top.parent
                    if id(top) not in seen and isinstance(top, Node):
                        seen.add(id(top))
                        self.tops.append(top)
                        stack.append(top)
        self.core.enroll(*(t for t in self.tops if t is not self.root))

    def _tell(self) -> None:
        """Has what reads where a bent thing is read where it is seen from there. The engine answers with the bent thing for a box,
        and for the place of what rides, and with the place at rest for that of a surface or a group. What bends together with
        the thing it reads takes that at rest (`_at_rest`), since it is bent afterwards itself."""
        from palladion.timeline.view import replace_reads

        made: dict = {}

        def of_node(m: Node):
            mine = self.bends.get(id(m), ())

            def leaf(e):
                if e.op != Op.Read or isinstance(e.owner.node, Copies):
                    return None
                r = e.owner
                box = r.channel in ("points_box", "anchor_box")
                if not box and r.channel != "world" or (theirs := self.bends.get(id(r.node), ())) == ():
                    return None
                seen = box or self._rides(r.node)  # as it is drawn
                acts = tuple(k for k in theirs if k not in mine)
                if len(acts) == len(theirs):
                    if seen or r.captured or r.frame not in (None, self.root):
                        return None
                elif not seen and (not acts or r.captured or r.frame not in (None, self.root)):
                    return None
                key = r, acts
                if key not in made:
                    got = e
                    if seen:
                        frame = None if r.frame is None or r.frame is self.root else self._at_rest(r.frame)
                        got = Expr(e.op, e.type, e.args, e.value, e.index, replace(r, node=self._at_rest(r.node, whole=box), frame=frame))
                    whole = r.captured or r.frame not in (None, self.root)
                    made[key] = got if not acts or whole else self._seen(got, acts)
                return made[key]

            return leaf

        def of_one_row(exprs: list, m: Node) -> dict | None:
            """`field[17]`: where that copy has gone."""
            out = {}
            for e in _reads(exprs) if self.moved else ():
                if e.op == Op.Column and e.args and self.bends.get(id(m), ()) != self.bends.get(id(e.owner.table), ()):
                    at = self.moved.get((id(e.owner.table), e.owner.column))
                    if at is not None and e.owner.component < 4:
                        out[id(e)] = Expr(e.op, e.type, e.args, e.value, e.index, ColumnTarget(e.owner.table, at, e.owner.component))
            return out

        for top in self.tops:
            replace_reads(top, of_node=of_node, known=of_one_row)
        if self.rest:
            for shape, n in self.formulas:  # as they were just told
                shape.components = n.components[:3]
            self.root.add(self.rest[id(self.root)])

    def _at_rest(self, n: Node, whole: bool = False) -> Node:
        """A node that stands where `n` would if nothing were bent, and is not drawn; `whole`, with the shapes of all that `n`
        holds, for its box."""
        got = self.rest.get(id(n))
        if got is None:
            if n is self.root:
                got = GroupNode(key="at rest, unbent")
                got.visible = 0.0
            else:
                got = GroupNode()
                self._at_rest(n.parent).add(got)
                for name in PLACING:
                    if name in n.stated_properties() or n.clips(name):
                        v = n.base(name)
                        v = v if isinstance(v, tuple) else (v,)
                        now = tuple(n.read(name, k) for k in range(len(v))) if n.clips(name) or any(map(is_expr, v)) else v
                        setattr(got, name, now if len(now) > 1 else now[0])
            self.rest[id(n)] = got
        if whole and id(n) not in self.shapes:
            self.shapes.add(id(n))
            if isinstance(n, Surface):
                shape = Surface(mesh=n.mesh) if n.mesh is not None else Surface(lambda u, v: (u, v, 0.0), u_range=n.u_range, v_range=n.v_range,
                                                                                samples=n.samples)
                if n.shape is not None:
                    shape.shape, shape.sample_time = n.shape, n.read("sample_time")
                got.add(shape)
                self.formulas += [(shape, n)] if n.mesh is None else []
            for c in n.children:
                self._at_rest(c, whole=True)
        return got

    def _rides(self, n: Node) -> bool:
        """Whether where `n` is needs no word: it goes with a group that this puts in."""
        while n is not None and id(n) in self.bends:
            if n.embedding == Node.EMBEDDINGS["planar_in_world"] or isinstance(n, (Light, CameraNode, Density)) or \
                    any(id(n) in self.acts[k].stiff for k in self.bends[id(n)]):
                return True
            n = n.parent
        return False

    def _seen(self, e: Expr, acts: tuple):
        """Where the acts put a place that `e` reads a part of, or a box about it, whose size it keeps."""
        r = e.owner
        part = lambda c: Expr(e.op, e.type, e.args, e.value, e.index, replace(r, component=c))  # noqa: E731
        to, slope = self._with_slope(self.root, acts)
        if r.channel == "world":
            if r.component % 4 == 3:
                return e
            at = {i: part(12 + i) for i in range(3)}
            j, i = divmod(r.component, 4)
            if j == 3:
                return X.substitute((to[i],), at)[0]
            return X.substitute((X.lift(_dot(tuple(c[i] for c in slope), [part(4 * j + q) for q in range(3)])),), at)[0]
        i = r.component % 3
        at = {q: (part(q) + part(q + 3)) / 2 for q in range(3)}
        return X.substitute((to[i],), at)[0] + (e - at[i])

    # -- what is written ------------------------------------------------------------------------------
    def _bend(self, n: Surface, acts: tuple) -> None:
        if n.mesh is not None and n.shape is None:
            self._sampled(n)
        n.bend = self._map(n, acts)

    def _sampled(self, n: Surface) -> None:
        """A mesh that keeps its shape as one of a single moment, whose triangles are small enough to bend."""
        if n.uvs2 is not None and any(m.uv_set for m in n.maps):
            _refuse(f"bent_by: {n.type_name} has an image that lies by a second set of coordinates, and what bends has one yet", n.site)
        most = self._edge(n)
        arrays = (*n.mesh, n.uvs, n.colors, n.values)
        key = (*map(id, arrays), round(8 * math.log2(most)) if most > 0 else None)
        got = self.fine.get(key)
        if got is None:
            points, corners, normals = (a.reshape(-1, 3) for a in n.mesh)
            more = [None if a is None else np.asarray(a, dtype=np.float64).reshape(len(points), -1)
                    for a in (normals if normals.size else None, n.uvs, n.colors, n.values)]
            points, corners, (normals, uvs, colors, values) = meshes.divided(points, corners, more, most)
            c = shapes.constant(points, corners, normals="flat" if normals is None else "given", crease=None, uvs=uvs, colors=colors)
            c.shares = None if normals is not None else c.shares
            moment = {"place": points, "values": [] if values is None else [values[:, 0]]}
            if normals is not None:
                moment["normal"] = normals
            written = shapes.write_blocks([moment], c, 1.0, exact=True, sliding=True)
            shape = shapes.Shape(c, written, self.core.frame, False, () if values is None else ("value",))
            got = self.fine[key] = shape, points, values, arrays
        n.shape, points, values, _ = got
        n.shape_value = "value" if values is not None else None
        n.sample_time = 0.0
        by = n.color_by
        if by is not None and by.range is None:
            v = values[:, 0] if by.value == "vertex" else points[:, "xyz".index(by.value)]
            low, high = map(float, np.quantile(v, (.03, .97)))
            n.color_by = replace(by, range=(low, high if high > low else low + 1))

    def _edge(self, n: Surface) -> float:
        """How long an edge of a triangle of `n` may be in its own space."""
        if (across := self.__dict__.get("_across")) is None:
            across = self._across = self._extent()
        size = 1.0
        while n is not None:  # by how much it is drawn larger, as it stands first
            try:
                size *= float(np.linalg.norm(_Start().linear(n), 2))
            except _Unknown:
                pass
            n = n.parent
        return across / _FINE / size if size > 0 else math.inf

    def _extent(self) -> float:
        """How far what is bent reaches when the film starts, across all of it."""
        low, high, start = np.full(3, np.inf), np.full(3, -np.inf), _Start()
        stack = [(self.root, np.eye(4))]
        while stack:
            n, M = stack.pop()
            try:
                M = M @ start.placed(n)
            except _Unknown:
                pass
            if id(n) in self.bends and isinstance(n, Surface) and n.mesh is not None and n.mesh[0].size:
                p = n.mesh[0].reshape(-1, 3)
                p = np.array(np.meshgrid(*zip(p.min(0), p.max(0), strict=True))).reshape(3, -1).T @ M[:3, :3].T + M[:3, 3]
                low, high = np.minimum(low, p.min(0)), np.maximum(high, p.max(0))
            stack.extend((c, M) for c in n.children)
        return float(np.linalg.norm(high - low)) if (high >= low).all() else 0.0

    def _copies(self, n: Copies, acts: tuple) -> None:
        table = n.table
        if table.parent is None:
            self.core.enroll(table)
        by = dict(n.by)
        at = tuple(table.read(by["place"], i) for i in range(3)) if by["place"] is not None else (0.0,) * 3
        to, slope = self._with_slope(n, acts)
        flat = X.substitute((*to, *(v for c in slope for v in c)), dict(enumerate(at)))
        q = turned([flat[3 + 3 * j: 6 + 3 * j] for j in range(3)])
        if by["turn"] is not None:
            q = multiplied(q, [table.read(by["turn"], i) for i in range(4)])
        names = {c.name for c in table.columns}
        for word, value in (("place", flat[:3]), ("turn", q)):
            name = next(x for i in range(len(names) + 1) if (x := f"{word}, bent{f' {i + 1}' if i else ''}") not in names)
            table.formula(name, tuple(value), kind=word)
            by[word] = name
        n.by = by

    def _ride(self, wrapped: list) -> None:
        together: dict = {}  # what is one thing: the nodes that one act names and one node holds
        for n, rides, w in wrapped:
            named = tuple(k for k in rides if id(n) in self.acts[k].stiff)
            whole = next((i for k in named for i, s in enumerate(self.acts[k].things) if id(n) in s), None)
            key = id(n) if whole is None else (id(w.parent), named, whole)
            together.setdefault(key, []).append((n, rides, w))
        for ones in together.values():
            up, rides = ones[0][2].parent, ones[0][1]
            middles = [_at(self._reach(n, w), self._middle(n)) for n, _, w in ones]
            c = [fold(mul(1 / len(middles), X.lift(0) + sum((m[i] for m in middles), 0.0))) for i in range(3)]
            to, slope = self._with_slope(up, rides)
            flat = X.substitute((*to, *(v for s in slope for v in s)), dict(enumerate(c)))
            q = turned([flat[3 + 3 * j: 6 + 3 * j] for j in range(3)])
            back = [_dot(r, c) for r in _matrix(q)]
            for _, _, w in ones:
                w.rotation = q
                w.translation = tuple(add(a, mul(-1.0, b)) for a, b in zip(flat[:3], back, strict=True))

    def _middle(self, n: Node) -> tuple:
        """The middle of what a thing draws, in its own space, which is where it is held."""
        if isinstance(n, (Light, CameraNode, Density)):
            return (0.0, 0.0, 0.0)
        if isinstance(n, Surface) and n.mesh is not None and n.shape is None and not n.children:
            p = n.mesh[0].reshape(-1, 3)
            return tuple(((p.min(0) + p.max(0)) / 2).tolist())
        return tuple((n.read_box("points", i, frame=n) + n.read_box("points", i + 3, frame=n)) / 2 for i in range(3))


def _reads(exprs) -> list:
    """The distinct leaves under `exprs` that read a node or a table."""
    out, seen, stack = [], set(), list(exprs)
    while stack:
        e = stack.pop()
        if id(e) in seen or not isinstance(e, Expr):
            continue
        seen.add(id(e))
        if e.op in (Op.Read, Op.Column):
            out.append(e)
        stack.extend(e.args)
    return out
