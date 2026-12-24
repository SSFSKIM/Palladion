"""Solids cut open: `x.cut_by(cutter, ...)` and `cut_color` (C3's words; docs/doperpowers/specs/2026-12-24-solids-cut-open.md).

- **What cuts** is an object like any other: a `P.HalfSpace`, or a box, a ball or a cylinder of the SDK. Once it cuts, its
  node is a `CutterPlace`, which draws nothing, and below it lies a `Cutter` of the core for each statement that names it:
  so one shape may cut several things, each from a moment of its own on.
- **What is cut** names those Cutters: the nodes of `Node.cut_by`. That list holds for the whole film. When a cut begins
  or ends after a play, the Cutter's `visible` says it (`Blade.switch`), as one that is not visible takes nothing away.
- **It goes along** with what it cuts as the member of an owner of its own (`Holder`), whose node is a child of the node
  that is cut. A solid's node has a size along each axis (a box is a unit box, stretched), in which a turned cutter would
  lean: the holder takes that size back as it is at the statement, so what is drawn in it stands square, and still grows
  with the solid from there on.
- **Else it stands in the scene**, from the first frame: nothing an author adds brings it, so the hand-over does
  (`standing`)."""

from __future__ import annotations

import weakref
from dataclasses import dataclass, field

import numpy as np

from palladion.core import Node
from palladion.core.bodies import asked, breaks, firsts, is_cut
from palladion.core.nodes import Cutter, CutterPlace, ImagePaint
from palladion.core.scene import WIRE_CHECKS
from palladion.expr import call_site
from palladion.ir import schema_fb as fb

from . import stepping as _stepping
from .stepping import CALL
from .values import is_expr

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())
ANY = [False]  # whether something of this process is cut: a scene of nothing cut pays nothing
_BLADE = "_palladion_blade"
_COPIED = "_palladion_blade_copied"  # on the copy of a Cutter, until the whole copy is there: what is known of the original
MOST = 4  # Cutters that act on one surface (cpp/eval/src/validate.cpp, check_cuts)
_FLAT = {fb.NodeKind.Path2D: "a drawing", fb.NodeKind.Text: "words", fb.NodeKind.Equation: "a formula", fb.NodeKind.Glyph: "words",
         fb.NodeKind.VolumeField: "a density", fb.NodeKind.Copies: "one solid drawn many times"}


@dataclass(eq=False)
class Blade:
    """What the SDK knows of a Cutter: whose shape it is, the nodes that name it, and whether it cuts at the script's line."""

    cutter: object
    names: list = field(default_factory=list)
    on: bool = True
    switch: object = None  # the handle that shows and hides it


@dataclass(eq=False)
class Cut:
    """What the last `cut_by` of an object said: by which Cutters, and the nodes it wrote them on."""

    by: tuple
    on: tuple


def _refuse(message: str, code: str = "CUT_UNSUPPORTED"):
    from palladion.ir.diagnostics import DiagnosticError

    raise DiagnosticError(code, message, *call_site()[:2])


def blade(node: Cutter) -> Blade | None:
    return node.__dict__.get(_BLADE)


def is_cutter(h) -> bool:
    """Whether `h` only cuts: it is not drawn, counts in no group's box and takes no paint."""
    return isinstance(h.node, CutterPlace)


# -- what an author gives ----------------------------------------------------------------------------
def _listed(given) -> list:
    out = []
    for g in given:
        out += _listed(g) if isinstance(g, (list, tuple)) else [g]
    return out


def _shape(h) -> tuple:
    """`(shape, size)` of the Cutter that takes away what lies in `h`, below its node."""
    from palladion.three_d.cutting import HalfSpace
    from palladion.three_d.solids import Box, Cylinder, Sphere

    if isinstance(h, HalfSpace):
        return "half space", (1.0, 1.0, 1.0)
    if isinstance(h, Box):
        if h._HULL.ball:
            raise ValueError(f"cut_by({h!r}): a box with rounded edges does not cut yet: leave its bevel= out")
        return "box", (1.0, 1.0, 1.0)
    if isinstance(h, Sphere):  # whose mesh has a radius of 1
        return "ball", (2.0, 2.0, 2.0)
    if isinstance(h, Cylinder):
        return "cylinder", (2.0, 2.0, 1.0)
    from .handle import Mobject

    what = repr(h) if isinstance(h, Mobject) else f"a {type(h).__name__}"
    raise TypeError(f"cut_by({what}): what cuts is a P.HalfSpace, a P.Box, a P.Cube, a P.Prism, a P.Sphere or a P.Cylinder. "
                    "For a wedge take a box; for a shape made of several, give several: `x.cut_by(a, b)`")


def _check(x, given: tuple) -> list:
    cutters = _listed(given)
    if not cutters:
        raise TypeError("cut_by(): give it the shape to take away, `x.cut_by(P.HalfSpace(P.RIGHT))`, or None to make it whole")
    if None in [c if c is None else 0 for c in cutters]:
        raise TypeError("cut_by(None) makes a thing whole again, and stands alone")
    for i, c in enumerate(cutters):
        _shape(c)
        if any(c is o for o in cutters[:i]):
            raise ValueError(f"cut_by(...): {c!r} is given twice")
        if c is x:
            raise ValueError(f"cut_by(...): {x!r} cannot cut itself: give a copy of it")
        _free(x, c)
    return cutters


def _free(x, c) -> None:
    """Refuses to make a cutter of what the film shows."""
    from . import at_line
    from .handle import is_taken, is_view

    if is_view(c):
        raise TypeError("cut_by(x.live): give it the object itself, which cuts wherever it stands")
    if is_cutter(c):
        return
    state = at_line.script()
    if is_taken(c) or state is not None and state.holds(c) is not None:
        raise ValueError(f"cut_by({c!r}): the film shows it, and what cuts is not drawn: write `x.cut_by(shape.copy())`")


# -- what is cut ---------------------------------------------------------------------------------------
def _inside(n: Node) -> list:
    out, stack = [], [n]
    while stack:
        n = stack.pop()
        if isinstance(n, (Cutter, CutterPlace)):
            continue
        out.append(n)
        stack.extend(reversed(n.children))
    return out


def _tops(x) -> list:
    from .handle import own_nodes

    return [n for n in own_nodes([x], "cut_by") if not isinstance(n, CutterPlace)]


def _covered(x, leave) -> list:
    """The nodes to write the cut on: all that `x` holds but what `leave` names, by as few nodes as say it."""
    from .handle import Mobject, own_nodes

    tops = _tops(x)
    parts = [] if leave is None else _listed([leave])
    for p in parts:
        if not isinstance(p, Mobject):
            raise TypeError(f"cut_by(leave=...): a part of {x!r}, or several, not {type(p).__name__}")
    stay = {id(n) for n in own_nodes(parts, "cut_by(leave=...)")} if parts else set()
    held = {id(n) for t in tops for n in _inside(t)}
    for p in parts:
        if not {id(n) for n in own_nodes([p], "cut_by(leave=...)")} <= held or p.node is None and not p._submobjects:
            raise ValueError(f"cut_by(leave=...): {p!r} is no part of {x!r}")

    def cover(n: Node) -> list:
        if id(n) in stay:
            return []
        if not any(id(m) in stay for m in _inside(n)):
            return [n] if any(m.KIND == fb.NodeKind.Surface for m in _inside(n)) or _flat(n) is not None else []
        if n.KIND == fb.NodeKind.Surface:
            raise ValueError(f"cut_by(leave=...): what is to stay whole belongs to {_named(x, n)}, which is one solid")
        return [m for c in n.children for m in ([] if isinstance(c, (Cutter, CutterPlace)) else cover(c))]

    for t in tops:
        up = t.parent
        while up is not None:
            if up.KIND == fb.NodeKind.Copies:
                _copied(repr(x))
            up = up.parent
    out = [n for t in tops for n in cover(t)]
    for n in out:
        if (flat := _flat(n)) is not None:
            m, what = flat
            _refuse(f"cut_by(...): {_named(x, m)}{'' if m is getattr(x, "node", None) else f' in {x!r}'} is {what}, and only solids can be cut yet: "
                    + ("cut the solids of it, or leave it whole, `x.cut_by(..., leave=that)`" if m is not getattr(x, "node", None) else
                       "a drawing is shown in part by a layer, `P.Layer(x, clip=shape)`" if m.KIND not in (fb.NodeKind.Copies, fb.NodeKind.VolumeField)
                       else "cut what stands beside it"))
    if not any(m.KIND == fb.NodeKind.Surface for n in out for m in _inside(n)):
        raise ValueError(f"cut_by(...): {x!r} holds no solid{' but what leave= names' if stay else ''}")
    return out


def _copied(what: str) -> None:
    _refuse(f"{what} is drawn once for each row by P.Copies, and copies can't be cut yet: draw the one that is cut apart from "
            "them, `solid.copy().cut_by(...)`, or give P.Copies the solid whole")


def refuse_copied(h) -> None:
    """Refuses to have a thing copied for rows that something cuts."""
    if ANY[0] and any(n.cut_by for t in _tops(h) for n in _inside(t)):
        _copied(repr(h))


def _flat(n: Node) -> tuple | None:
    """What a cut does not act on yet, in what `n` holds: `(its node, what it is)`."""
    for m in _inside(n):
        if m.KIND in _FLAT:
            return m, _FLAT[m.KIND]
    return None


def _named(x, n: Node) -> str:
    from .membership import reachable

    h = next((h for h in reachable([x]) if h.node is n), None)
    return f"{n.type_name}{'' if n.key is None else f' {n.key!r}'}" if h is None else repr(h)


def _surfaces(x, nodes: list) -> list:
    """The handles of the surfaces in `nodes`."""
    from .membership import reachable

    inside = {id(m) for n in nodes for m in _inside(n) if m.KIND == fb.NodeKind.Surface}
    return [h for h in reachable([x]) if id(h.node) in inside]


# -- the statement -------------------------------------------------------------------------------------
def whole(x, line: bool) -> list:
    """`x.cut_by(None)`: nothing cuts `x` or a part of it any more."""
    from .handle import Mobject

    tops = _tops(x)
    for t in tops:
        up = t.parent
        while up is not None:
            if any((b := blade(c)) is not None and b.on for c in up.cut_by):
                owner = up.__dict__.get("_palladion_owner")
                of = repr(owner) if isinstance(owner, Mobject) else up.type_name
                raise ValueError(f"cut_by(None): {x!r} is cut as a part of {of}: write `whole.cut_by(cutter, leave=part)`, or "
                                 "`whole.cut_by(None)` for all of it")
            up = up.parent
    x.__dict__.pop("_cut_said", None)
    return _lose({(id(c), id(n)): (c, n) for t in tops for n in _inside(t) for c in n.cut_by}, line)


def cut(x, given: tuple, cut_color, leave, goes_along: bool, line: bool) -> list:
    """Makes the statement, all of it or, where it is refused, nothing. `line`: the film holds `x`, so it begins with the
    items this gives, for the line to play."""
    if len(given) == 1 and given[0] is None:
        for name, v in (("cut_color", cut_color), ("leave", leave)):
            if v is not None:
                raise TypeError(f"cut_by(None, {name}=...): what is whole has no {name}")
        return whole(x, line)
    cutters = _check(x, given)
    nodes = _covered(x, leave)
    ids = {id(n) for n in nodes}
    said = x.__dict__.get("_cut_said")
    kept, lost = {}, {}
    for n in [*nodes, *(said.on if said is not None else ())]:
        for c in n.cut_by:
            b = blade(c)
            if b is None or id(n) not in ids and c not in said.by:
                continue
            # The same words again change nothing.
            if any(b.cutter is k for k in cutters) and b.on and {id(m) for m in b.names} == ids:
                kept[id(b.cutter)] = c
            else:
                lost[id(c), id(n)] = c, n
    lost = {k: v for k, v in lost.items() if v[0] not in kept.values()}
    fresh = [c for c in cutters if id(c) not in kept]
    _few(x, nodes, len(fresh), {} if line else lost, {} if not line else {id(c): _again(c, ids) for c in fresh})
    bodies = _bodies(_surfaces(x, nodes), whole=True) if cut_color is not None else []
    if cut_color is not None:
        cut_color = _color(cut_color)
        if not bodies:
            raise ValueError(f"cut_by(cut_color=...): {x!r} holds sheets alone, which have an edge and no face where they are cut. "
                             "One that does bound a body says so where it is made, `closed=True`")
    from palladion.glyphs.typeset import _restore, _snapshot

    along = [c for c in fresh if not _stands(c) and _home(x, c, goes_along, line)]
    own, L, t = _local(x, line) if along else (None,) * 3
    was = [_snapshot(c) for c in fresh]
    try:
        for c in fresh:
            _begin(x, c, line)
        for c in along:
            _join(x, c, L, t)
    except BaseException:
        for snap in was:
            _restore(snap)
        raise
    ANY[0] = True
    items = _lose(lost, line)
    for c in fresh:
        if not is_cutter(c):
            CutterPlace.of(c.node)
            c.node.children[:] = [n for n in c.node.children if not isinstance(n, ImagePaint)]
    for c in along:
        _hold(x, c, own, line)
    by = [*kept.values()]
    for c in fresh:
        node = _again(c, ids) if line else None
        if node is None:
            node = _made(c, nodes, on=not line)
        if line:
            items.append(_turn(node, True))
        by.append(node)
    x.__dict__["_cut_said"] = Cut(tuple(by), tuple(nodes))
    if line:
        from .handle import take_with

        take_with(x, *cutters)
    for h in bodies:
        if line:
            from . import at_line

            items.append(at_line.change(h, "cut_color", (cut_color,), setter=True))
        else:
            h.cut_color = cut_color
    return items


def _few(x, nodes: list, more: int, lost: dict, again: dict) -> None:
    more -= sum(c is not None for c in again.values())
    for n in nodes:
        for m in _inside(n):
            if m.KIND != fb.NodeKind.Surface:
                continue
            by, up = set(), m
            while up is not None:
                by |= {id(c) for c in up.cut_by if (id(c), id(up)) not in lost}
                up = up.parent
            if len(by) + more > MOST:
                ended = " (one that ended earlier in the film counts too)" if again else ""
                _refuse(f"cut_by(...): {_named(x, m)} would be cut by {len(by) + more} shapes, and {MOST} can act on one "
                        f"solid{ended}: cut parts of it apart, or let one shape move and do the work of two")


def _made(c, nodes: list, on: bool) -> Cutter:
    shape, size = _shape(c)
    node = Cutter(shape)
    if size != (1.0, 1.0, 1.0):
        node.scale = size
    node.__dict__[_BLADE] = Blade(c, list(nodes), on)
    if not on:
        node.visible = 0.0
    c.node.add(node)
    for n in nodes:
        n.cut_by = (*n.cut_by, node)
    return node


def _again(c, ids: set) -> Cutter | None:
    """A Cutter of `c` that these nodes name and that cuts nothing any more: it begins again."""
    for node in c.node.children if is_cutter(c) else ():
        b = blade(node) if isinstance(node, Cutter) else None
        if b is not None and not b.on and {id(n) for n in b.names} == ids:
            return node
    return None


def _turn(node: Cutter, on: bool):
    """The item by which `node` begins to cut, or ends."""
    from . import at_line
    from .handle import Mobject

    b = blade(node)
    if b.switch is None:
        b.switch = Mobject(node)
    b.on = on
    return at_line.change(b.switch, "visible", (on,), setter=True)


def _lose(lost: dict, line: bool) -> list:
    """Has each node no longer cut by the Cutter it is paired with."""
    items, by = [], {}
    for c, n in lost.values():
        by.setdefault(id(c), (c, []))[1].append(n)
    for c, nodes in by.values():
        b = blade(c)
        if b is None or line and not b.on:
            continue
        gone = {id(n) for n in nodes}
        rest = [n for n in b.names if id(n) not in gone]
        if line:
            if rest:  # they go on, cut by one of their own
                _few_more(rest)
                items.append(_turn(_made(b.cutter, rest, on=False), True))
            items.append(_turn(c, False))
            continue
        b.names = rest
        for n in nodes:
            n.cut_by = tuple(o for o in n.cut_by if o is not c)
        if not rest:
            _drop(c, b)
    return items


def _few_more(nodes: list) -> None:
    for n in nodes:
        by, up = set(), n
        while up is not None:
            by |= set(map(id, up.cut_by))
            up = up.parent
        if len(by) + 1 > MOST:
            _refuse(f"cut_by(...): what was cut together ends apart, and {n.type_name} would be cut by {len(by) + 1} shapes over "
                    f"the film; {MOST} can act on one solid: cut them one by one from the start")


def _drop(node: Cutter, b: Blade) -> None:
    """Takes a Cutter that nothing names out of the tree, and, where it was the last of its shape, the shape from what it
    went along with."""
    from .membership import owner_of

    place = b.cutter.node
    place.children[:] = [n for n in place.children if n is not node]
    node.parent = None
    holder = owner_of(b.cutter)
    if isinstance(holder, _holder()) and not any(isinstance(n, Cutter) for n in place.children):
        x = holder.of()
        try:
            holder.remove(b.cutter)  # which stays where it was
        except (TypeError, ValueError):  # nothing says where that is, as what it stood in follows a value
            holder._filling = True
            holder.remove(b.cutter)
        if x is not None:
            x._cut_along.remove(holder)
            x.node.children[:] = [n for n in x.node.children if n is not holder.node]
            holder.node.parent = None
            _changed(x)


# -- where a cutter stands ---------------------------------------------------------------------------------
def _holder():
    from palladion.three_d.cutting import Holder

    return Holder


def _stands(c) -> bool:
    """Whether where `c` belongs is settled: something is cut by it already, or it is the member of a group."""
    from .membership import owner_of

    return is_cutter(c) and any(isinstance(n, Cutter) for n in c.node.children) or owner_of(c) is not None or any(
        (p := r()) is not None and any(m is c for m in p._submobjects) for r in c._parents.values())


def _home(x, c, goes_along: bool, line: bool) -> bool:
    """Whether `c` goes along with `x`."""
    from .at_line import script
    from .handle import Mobject, is_taken

    if not goes_along or x.node is None or x._owns_members() and not x.RIGID:
        return False
    if type(x)._placed_members is not Mobject._placed_members or not hasattr(x, "_member_groups"):
        raise NotImplementedError(f"cut_by(...): what cuts {x!r} cannot go along with it yet: write goes_along=False, and move the "
                                  "two together, or cut the solids it holds")
    state = script()
    if line and is_taken(c) or state is not None and state.holds(c) is not None:
        raise ValueError(f"cut_by({c!r}): it stands in the scene since an earlier line, and goes along with nothing from here on: "
                         f"write goes_along=False, or give a copy, `x.cut_by(shape.copy())`")
    return True


def _middle(x, line: bool) -> list:
    """The middle of `x` at this line, as numbers."""
    from palladion.three_d.facing import starts

    from . import plain_reads
    from .at_line import script

    state = script() if line else None
    try:
        seen = x if state is None else state.answer(x, "get_center") or x
        with plain_reads.Off():
            at = seen.get_center()
        at = [float(v) if not is_expr(v) else None for v in at] if line else starts(at)
    except TypeError:
        at = None
    if at is None or None in at:
        raise ValueError(f"cut_by(P.HalfSpace(...)): where the middle of {x!r} is, is not known here: say where the half space "
                         "begins, `P.HalfSpace(direction, at=point)`")
    return at


def _begin(x, c, line: bool) -> None:
    """A half space that was not told where to begin begins in the middle of `x`."""
    from .values import as_point

    if c.__dict__.pop("_begins_in_middle", False):
        c._shift_own(as_point([a - b for a, b in zip(_middle(x, line), c.node.base("translation"))]))


def _local(x, line: bool) -> tuple:
    """What goes along with `x`: `(the scale of its Holder, L, t)`, by which it goes from the scene's coordinates to the
    holder's and stays where it is."""
    from palladion.three_d.facing import starts

    from .at_line import script
    from .frame import even
    from .layer import _down
    from .membership import register_owner

    state = script() if line else None
    if state is not None:
        state.answer(x, "get_center")  # refuses where it is not known here
    seen = x if state is None else state.state(x)
    register_owner(seen)
    A, b = _down(seen, None)
    size = seen.node.base("scale")
    square = even(seen.node)
    values = [*np.asarray(A).flat, *b, *size]
    live = any(is_expr(v) for v in values)
    found = None if live and line else starts(values)
    if found is None:
        raise ValueError(f"cut_by(...): {x!r} goes by a value, and where it stands here is not known, so nothing can be made to go "
                         "along with it: write goes_along=False, or cut it before that value moves it")
    A, b, size = np.reshape(found[:9], (3, 3)), np.array(found[9:12]), found[12:]
    if not all(size) or abs(np.linalg.det(A)) <= 1e-12 * np.abs(A).max() ** 3:
        raise ValueError(f"cut_by(...): {x!r} has no size here, so nothing can go along with it: cut it where it has one, or write "
                         "goes_along=False")
    own = (1.0, 1.0, 1.0) if square else tuple(1.0 / v for v in size)
    Li = np.linalg.inv(A @ np.diag(own))
    return own, Li, -Li @ b


def _join(x, c, L, t) -> None:
    """Takes `c` from the scene's coordinates to those of what goes along with `x`."""
    from palladion.glyphs.typeset import _apply
    from palladion.three_d.cutting import HalfSpace

    try:
        _apply(c, L, t)
    except TypeError as e:
        if "shear" not in str(e):
            raise
        if not isinstance(c, HalfSpace) or not c._leans(L, t):
            raise ValueError(f"cut_by({c!r}): {x!r} lies in something that is stretched one way more than another, in which a "
                             "turned shape would lean: write goes_along=False, or cut the whole that is stretched") from None


def _hold(x, c, own: tuple, line: bool) -> None:
    """Puts `c` in a holder of its own below the node of `x`, where it stands."""
    from .at_line import script
    from .handle import settling
    from .membership import register_owner

    holder = _holder()(x, own)
    holder._filling = True  # it is in its coordinates already
    try:
        holder.add(c)
    finally:
        del holder._filling
    register_owner(x)
    x.__dict__.setdefault("_cut_along", []).append(holder)
    holder._parents[id(x)] = weakref.ref(x)
    with settling():
        if not x._owns_members():  # an owner's node takes it as it settles
            x.node.add(holder.node)
        _changed(x)
    state = script() if line else None
    if state is not None and state.shadowed(x):
        _in_shadow(state, x, holder, c)


def _changed(x) -> None:
    from .handle import MEMBERSHIP, note_change

    MEMBERSHIP[0] += 1
    note_change(x)
    x._members_changed()
    MEMBERSHIP[0] += 1


def _in_shadow(state, x, holder, c) -> None:
    """The copy of `x` that says how the plays so far left it holds what goes along with it from here on."""
    from .copying import _copy_handle, copy_node, shadowing
    from .plain_reads import Off

    with Off(), shadowing():
        copy_node(holder.node, state.memo)
        new, seen = _copy_handle(holder, state.memo), state.state(x)
    seen.__dict__["_cut_along"] = [*seen.__dict__.get("_cut_along", ()), new]
    new._parents[id(seen)] = weakref.ref(seen)
    new.of = weakref.ref(seen)
    seen.node.add(new.node)
    state.pinned.extend((holder, c))


def held_square(chain: list) -> list:
    """The nodes above another, innermost first, as they size what is in it: a `Holder` takes back the size of the solid
    below which it hangs, so the two are one node."""
    from palladion.core import Group

    from .frame import mul
    from .membership import _OWNER

    if not any(isinstance(n, CutterPlace) for n in chain):
        return chain
    out, i = [], 0
    while i < len(chain):
        n = chain[i]
        if isinstance(n, CutterPlace) and i + 1 < len(chain):
            i += 1
            up, both = chain[i], Group()
            both.rotation, both.angle = up.current("rotation"), up.current("angle")
            both.scale = tuple(mul(a, b) for a, b in zip(up.current("scale"), n.current("scale")))
            setattr(both, _OWNER, getattr(up, _OWNER, None))
            n = both
        out.append(n)
        i += 1
    return out


# -- what else has to know ------------------------------------------------------------------------------------
def cutters_of(node: Node) -> list:
    """The objects that cut `node` by a statement of its own."""
    return [b.cutter for c in node.cut_by if (b := blade(c)) is not None]


def standing(handles: list, also: list) -> list:
    """The cutters that stand in the scene by themselves and that none of `handles`, which are on it, brings."""
    from .membership import owner_of, reachable

    if not ANY[0]:
        return []
    on, out = reachable(handles), {}
    here = {id(h) for h in on}
    for h in reachable([*on, *also]):
        if h.node is None:
            continue
        for n in _inside(h.node):
            for c in cutters_of(n) if n.cut_by else ():
                if id(c) not in here and owner_of(c) is None:
                    out[id(c)] = c
    return list(out.values())


def copied(memo: dict, shadow: bool) -> None:
    """What a copy cuts and is cut by: by the copy of a cutter that is copied with it, as the script's line has it, else by
    the cutter of the original."""
    from .handle import Mobject
    from .plain_reads import HOOK

    if not ANY[0]:
        return
    made = {id(v): v for v in memo.values()}
    state = HOOK[0]  # a copy reads what the objects hold, so `at_line.script` answers None here
    at_line = state is not None and bool(getattr(state, "plays", 0)) and state._scene() is not None

    def cutter(c):  # one copied with the shape it belongs to; the copy that says how a play left it (`Blade.switch`) is none
        new = memo.get(id(c), c)
        return new if new.parent is not None else c

    for n in made.values():
        if isinstance(n, Node) and n.cut_by:
            n.cut_by = tuple(map(cutter, n.cut_by))
    for h in [h for h in made.values() if isinstance(h, Mobject)]:
        if (said := h.__dict__.get("_cut_said")) is not None:
            h.__dict__["_cut_said"] = Cut(tuple(map(cutter, said.by)), tuple(memo.get(id(n), n) for n in said.on))
        for holder in h.__dict__.get("_cut_along", ()):
            holder._parents[id(h)] = holder.of = weakref.ref(h)
        if h.node is None or not is_cutter(h):
            continue
        for c in [c for c in h.node.children if isinstance(c, Cutter) and blade(c) is None]:
            was = c.__dict__.pop(_COPIED, None)
            c.__dict__[_BLADE] = Blade(h, [], was.on if was is not None else c.base("visible") != 0)
            if was is not None and at_line and not shadow:
                c.visible = 1.0 if was.on else 0.0
    if shadow:
        return
    if at_line:  # what cut it earlier in the film cuts the copy no more
        still = lambda c: (b := blade(c)) is None or b.on  # noqa: E731
        for n in made.values():
            if isinstance(n, Node) and n.cut_by:
                n.cut_by = tuple(filter(still, n.cut_by))
            elif isinstance(n, Mobject) and (said := n.__dict__.get("_cut_said")) is not None:
                n.__dict__["_cut_said"] = Cut(tuple(filter(still, said.by)), said.on)
    for n in made.values():
        for c in n.cut_by if isinstance(n, Node) else ():
            if (b := blade(c)) is not None and all(m is not n for m in b.names):
                b.names.append(n)
    for h in [h for h in made.values() if isinstance(h, Mobject) and h.node is not None and is_cutter(h)]:
        for c in [c for c in h.node.children if isinstance(c, Cutter)]:
            b = blade(c)
            if not b.names or at_line and not b.on:  # it cut what was not copied with it, or no longer cuts
                _lose({(id(c), id(n)): (c, n) for n in list(b.names)}, False)
                if c.parent is not None:
                    h.node.children[:] = [n for n in h.node.children if n is not c]
                    c.parent = None


def node_copied(new: Node) -> None:
    """A copy of a node: what the SDK knows of a Cutter is the original's."""
    if (was := new.__dict__.pop(_BLADE, None)) is not None:
        new.__dict__[_COPIED] = was


# -- a body of several surfaces ------------------------------------------------------------------------------------
def _apart(scene) -> None:
    """Tells of a solid that is cut without a face because one of the surfaces that bound it together, a face of a polyhedron
    or a part of a mesh in one material, moves, comes or goes by itself."""
    from palladion.core.nodes import Surface
    from palladion.ir.diagnostics import warn_at
    from palladion.three_d.coloring import NotClosedWarning

    stack, seen = [scene.root] if ANY[0] else [], set()
    while stack:
        n = stack.pop()
        stack.extend(n.children)
        if not isinstance(n, Surface) or n.skin is None or (at := (id(n.parent), id(n.skin))) in seen:
            continue
        seen.add(at)
        for b in asked(n):
            m = breaks(b, scene) if not n.skin.told and is_cut(b.surfaces[0]) else None
            if m is not None:
                n.skin.told = True
                warn_at(NotClosedWarning(
                    f"{n.parent.type_name}{'' if n.parent.key is None else f' {n.parent.key!r}'}: {len(b.surfaces)} surfaces bound "
                    f"one solid, and {m.type_name}{'' if m.key is None else f' {m.key!r}'} moves, comes or goes by itself, so all "
                    "of them are cut as sheets, without a face: move them together, or cut a copy that stays in one piece"), *m.site[:2])


WIRE_CHECKS.append(_apart)


# -- its colour -----------------------------------------------------------------------------------------------
def _color(value) -> object:
    from palladion.theme.colors import Color
    from palladion.theme.colors import color as made

    from .style import _paint_color

    c = _paint_color(value)
    if not isinstance(c, (Color, tuple)) or any(is_expr(v) for v in c):
        raise NotImplementedError(f"cut_color={value!r}: the faces of a cut have one colour, which does not follow a value yet: "
                                  "animate it, `x.animate.set(cut_color=...)`")
    return made(c)


def from_own(h) -> None:
    """Has the colour of the faces of `h`, which none was said for, be said to be its own, so that it can change from there."""
    from .at_line import script

    if "cut_color" in h.node.stated_properties():
        return
    if any(m.kind == "color" for m in h.node.maps):
        raise NotImplementedError(f"{h!r}: the colour of its cut faces is the middle colour of its image, from which none can change "
                                  "yet: give it one where it is made, `cut_color=`")
    state = script()
    now = h if state is None else state.state(h)
    own = h.node.base("base_color")
    if now.node.base("base_color") != own:
        raise NotImplementedError(f"{h!r}: its cut faces have its own colour, which has changed in the film, and none changes from "
                                  "there yet: give it `cut_color=` where it is made")
    for m in {id(m.node): m for m in (h, now)}.values():
        m.node.cut_color = own


class CutsMixin:
    """What every object says of being cut open."""

    def cut_by(self, *cutter, cut_color=None, leave=None, goes_along: bool = True):
        """Takes away what lies inside `cutter`, and closes what is left with a face: `heart.cut_by(P.HalfSpace(P.RIGHT))`
        opens it down its middle, all to the right gone. A `P.HalfSpace`, or an ordinary `P.Box`, `P.Cube`, `P.Prism`,
        `P.Sphere` or `P.Cylinder`, which is then not drawn, and is moved, turned, sized and animated like any object. With
        several, `x.cut_by(a, b)`, what lies in any of them is gone; four can act on one solid.

        It says all that cuts `x`: what an earlier `x.cut_by(...)` said ends, so that `x.copy().cut_by(P.HalfSpace(P.LEFT))` is
        the other half. `x.cut_by(None)` makes it whole. After a play the line acts at that moment.

        `cut_color=` is the colour of the faces, each body's own without it. `leave=` names parts that stay whole, one or
        several. The cutter goes along with `x`; with `goes_along=False` it stands in the scene, as it does for a `P.VGroup`,
        which has no place of its own. One that cuts several things goes along with the first, and one that is in a group
        moves with that."""
        from .handle import guard_family, is_view

        if is_view(self):
            raise NotImplementedError("`.animate.cut_by(...)`: a cut begins at a moment: write x.cut_by(cutter) on a line of its own "
                                      "after a play, or P.Do(x.cut_by, cutter) in one. To open it bit by bit, move what cuts it: "
                                      "`cutter.animate.shift(...)`")
        if _IN_CALL and (call := CALL.get()) is not None:
            call.refuse_edit(self, "what cuts it")
        guard_family(self)
        cut(self, cutter, cut_color, leave, goes_along, False)
        return self

    @property
    def cut_color(self):
        """The colour of the faces where it is cut open, or None where they have its own."""
        from palladion.theme.colors import linear_to_srgb, srgb_to_linear

        for h in _of_paint(self):
            v, said = h.node.stated_properties().get("cut_color"), h._style.get("cut_color")
            if v is None or any(is_expr(c) for c in v):
                return None
            return said if said is not None and srgb_to_linear(said) == tuple(v) else linear_to_srgb(v)
        return None

    @cut_color.setter
    def cut_color(self, value) -> None:
        from .handle import _guard_edit, guard_family, is_view

        color, view = _color(value), is_view(self)
        if _IN_CALL and (call := CALL.get()) is not None:
            call.refuse_edit(self, "the colour where it is cut")
        if not view:
            guard_family(self)
        found = _of_paint(self)
        if not found:
            raise ValueError(f"cut_color: {self._real if view else self!r} holds no closed solid, which alone has a face where it is "
                             "cut. A surface that is one says so where it is made, `closed=True`; one side of a solid has none "
                             "of its own: say it of the whole")
        for h in found:
            if view:
                h._put_cut_color(color)
            else:
                _guard_edit(h)
                h._put_cut_color(color)


def _of_paint(h) -> list:
    """The bodies whose faces `h.cut_color` speaks of."""
    from .style import drawn

    out, stack = [], drawn(h)[::-1]
    while stack:
        m = stack.pop()
        if hasattr(m, "_put_cut_color") and hasattr(type(m.node), "cut_color"):
            out.append(m)
        elif m._owns_members():
            stack += [x for s in list(m.submobjects)[::-1] for x in drawn(s)[::-1]]
    return _bodies(out)


def _bodies(surfaces: list, whole: bool = False) -> list:
    """Of the handles of surfaces, those that say how the cut faces of a body look: the first of several that bound one,
    `whole`, that are all here."""
    ids = {id(n) for n in firsts([h.node for h in surfaces], whole)}
    return [h for h in surfaces if id(h.node) in ids]


def line(x, *cutter, cut_color=None, leave=None, goes_along: bool = True):
    """What `x.cut_by(...)` plays at a line after a play (`at_line.change`)."""
    from palladion.animation.add import _Say
    from palladion.timeline.animation import Parallel

    items = [i for i in cut(x, cutter, cut_color, leave, goes_along, True) if i is not None]
    return _Say(x) if not items else items[0] if len(items) == 1 else Parallel(*items)
