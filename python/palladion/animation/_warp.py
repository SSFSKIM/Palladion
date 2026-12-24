"""What the warps of this package share (C3 V5, M4; AD8): the depth a traced map reads,
the check that it keeps z, and each drawn member's handle settings.

- **Depth.** A map is traced with the point's `z` as its own parameter (`Z`, param 3).
  The engine's warp hands the map a point's two coordinates in the node's embedding; where
  the map reads `z`, that is the point's depth as it stood when the clip started: its
  points' own depth (Python's: on screen the depth is not drawn, as Manim's camera drops
  it, so the engine's points have none) through the node's world transform captured then
  (`depth`), so a shape at a depth, or one turned out of the plane by an earlier clip, is
  mapped as Manim maps its points. The points must lie at one depth; what writes them on
  the timeline is a warp, which holds z, so their depth is Python's throughout. On an
  in-world card (`InWorld`) the warp hands the map the card's own coordinates, not the
  scene's, and the depth there is not read yet: a map that reads z on a card is refused.
- **z kept.** A node's warp holds each point's z. A map whose `z'` is not 0 by its form
  at `z = 0` moves z: refused at the author's line, as the settled ruling has it. One whose
  `z'` is 0 there but not `z` itself by its form (a flow's z velocity that is not 0, a
  matrix that scales z) keeps z only on the plane z = 0: each member must be known to lie
  there when the animation starts (`on_plane`, asked in the compile's check), else it is
  refused.
- **Handles.** Manim's `VMobject.apply_function` pulls each handle to
  `pre_function_handle_to_anchor_scale_factor` of its distance (0.01), maps it, and pushes
  it back; where `make_smooth_after_applying_functions` is set it then smooths the
  handles. Both settings are the receiver's, for its whole family: a `Homotopy` applies
  the function to each member (`member_smooths`), a transform or a flow to the subject
  (`receiver_smooths`). A receiver that is not a `VMobject` (a `Group`) maps handles as
  points (`Mobject.apply_function`), which equals carrying them only for an affine map.
  The engine carries handles by 0.01 and smooths by the clip's flag; another factor is
  refused.
- **Geometry.** A warp maps a shape's points. A drawn member whose node has none (a layout
  container, whose items are the shapes; an in-world card, whose node draws its members;
  a surface, whose geometry the build samples from its function) is refused at the
  author's line when the animation is handed over, naming the form that builds
  (`warped`).
"""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.ir.diagnostics import DiagnosticError

Z = X.param(3)


def bind(roots, params: dict) -> tuple:
    """`roots` with domain parameter `i` replaced by `params[i]`, all at once (C1's
    `substitute`), for the parameters `roots` read: a value for one they do not read is
    not asked of them (a warp's progress where its map never reads it may be any value,
    a boolean rate's included)."""
    used = {i: v for i, v in params.items() if reads(roots, i)}
    return X.substitute(roots, used) if used else tuple(roots)


def zero(e) -> bool:
    """Whether `e` is 0 by its form: a constant 0, a product with one, a sum of them."""
    if not isinstance(e, X.Expr):
        return e == 0
    if e.op == X.Op.Const:
        return e.value == 0.0
    if e.op == X.Op.Mul:
        return zero(e.args[0]) or zero(e.args[1])
    if e.op in (X.Op.Add, X.Op.Sub):
        return zero(e.args[0]) and zero(e.args[1])
    if e.op in (X.Op.Neg, X.Op.Div):
        return zero(e.args[0])
    return False


def neutral(e):
    """`e` with its neutral operations taken off: `a + 0`, `0 + a`, `a - 0`, `a * 1`,
    `1 * a`, `a / 1`, `--a` (what numpy's arithmetic on a point leaves, `p + RIGHT`'s z)."""
    while isinstance(e, X.Expr):
        op, args = e.op, e.args
        if op == X.Op.Add and _const(args[1], 0.0):
            e = args[0]
        elif op == X.Op.Add and _const(args[0], 0.0):
            e = args[1]
        elif op == X.Op.Sub and _const(args[1], 0.0):
            e = args[0]
        elif op == X.Op.Mul and _const(args[1], 1.0):
            e = args[0]
        elif op == X.Op.Mul and _const(args[0], 1.0):
            e = args[1]
        elif op == X.Op.Div and _const(args[1], 1.0):
            e = args[0]
        elif op == X.Op.Neg and args[0].op == X.Op.Neg:
            e = args[0].args[0]
        else:
            return e
    return e


def _const(e, v: float) -> bool:
    return isinstance(e, X.Expr) and e.op == X.Op.Const and e.value == v


def keeps_z(z_out, what: str, kind: str = "its function", *, velocity: bool = False) -> bool:
    """Refuses `z'` (a velocity's z with `velocity`) that is not 0 by its form at `z = 0`
    (it would move z); returns whether it keeps z only on the plane z = 0: `z'` not `z`
    by its form (a velocity's z not 0)."""
    z_out = X.lift(z_out)
    at0 = bind((z_out,), {3: 0.0})[0]
    if not zero(at0):
        raise NotImplementedError(f"{what}: {kind} moves z (z' = {at0!r} at z = 0); a node's warp maps the two "
                                  "coordinates of its plane: keep z")
    return not zero(z_out) if velocity else neutral(z_out) is not Z


def own_depth(member):
    """The one depth of `member`'s own points as Python holds them, or None where they lie
    at several depths or one follows a value. (On screen the depth is not drawn, as
    Manim's camera drops it: the engine's points have none, so a map reads it from here.)"""
    get = getattr(member, "_own_depths", None)
    if get is None:
        return 0.0
    try:
        d = np.asarray(get(), dtype=float).reshape(-1)
    except TypeError:
        return None
    if len(d) == 0:
        return 0.0
    return float(d[0]) if np.all(d == d[0]) else None


def on_plane(compiler, member, at) -> bool:
    """Whether `member` is known, when `at` starts, to lie on the plane z = 0: its own
    points at depth 0, and its node and every node above it holding a translation with z
    0 and a turn about z alone, numbers the compile knows (`compiler.held`)."""
    if own_depth(member) != 0:
        return False
    n = member.node
    while n is not None:
        t, q = compiler.held(n, "translation", at=at), compiler.held(n, "rotation", at=at)
        if t is None or q is None or t[2] != 0 or q[0] != 0 or q[1] != 0:
            return False
        n = n.parent
    return True


def turns_in_plane(compiler, node, at) -> bool:
    """Whether `node` and every node above it are known, when `at` starts, to turn about z
    alone, and to lean only in it (`compiler.held`): its z then stays out of the x and y it is drawn at."""
    n = node
    while n is not None:
        q, lean = compiler.held(n, "rotation", at=at), compiler.held(n, "skew", at=at)
        if q is None or lean is None or any((*q[:2], *lean[1:])):
            return False
        n = n.parent
    return True


def check_depth(animation, compiler, what: str, kind: str, *, reads_z: bool, plane_only: bool) -> None:
    """The compile's check of a warp whose map reads z (`reads_z`) or keeps z only on the
    plane z = 0 (`plane_only`). Reading z, a member whose points lie at a depth of their
    own must be known to turn about z alone: the engine draws its points without that
    depth, so where a turn brings it into x and y the map would read another point than
    Manim's (`depth`). Keeping z only on z = 0, each member lies there when it starts. (A
    member's own depth is Python's throughout: what writes a node's points on the timeline
    is a warp, which holds z.)"""
    if not (reads_z or plane_only):
        return
    for m in animation.mobject.family_members_with_points():
        if reads_z and not turns_in_plane(compiler, m.node, animation):
            earlier = [w for w in compiler.writers(m.node, "geometry")
                       if w is not animation and not compiler.before(animation, w)]
            if earlier:
                raise NotImplementedError(
                    f"{what}: {kind} reads z, and {type(earlier[0]).__name__} warps {m!r} before it on a node that "
                    "is, or may be, turned out of the plane: the engine keeps a warped point in the node's plane, "
                    "where Manim keeps its z, so the depth read here is not Manim's; turn the node about z alone, "
                    "or write the map without z")
        if reads_z and own_depth(m) not in (0.0, None) and not turns_in_plane(compiler, m.node, animation):
            raise NotImplementedError(
                f"{what}: {kind} reads z, and {m!r}'s points lie at a depth of their own ({own_depth(m)}) on a node "
                "that is, or may be, turned out of the plane when it starts: the engine draws and warps them without "
                "that depth, so the map would read x and y that are not Manim's; give the shape its depth by a node "
                "that is not turned, or turn it about z alone")
        if plane_only and not on_plane(compiler, m, animation):
            raise NotImplementedError(
                f"{what}: {kind} keeps z only on the plane z = 0, and {m!r} is not known to lie there when it "
                "starts (a depth, a turn out of the plane, or a place the compile does not know): Manim would move "
                "its points in z, which a node's warp cannot; give the map z' = z (a velocity with z 0), or play it "
                "on a shape on the plane")


def live_reads(roots) -> list:
    """The Read leaves of `roots` not captured, and the scene's time, each once."""
    out, seen, stack = [], set(), list(roots)
    while stack:
        e = stack.pop()
        if not isinstance(e, X.Expr) or id(e) in seen:
            continue
        seen.add(id(e))
        if e.op == X.Op.Time or (e.op == X.Op.Read and not e.owner.captured):
            out.append(e)
        stack.extend(e.args)
    return out


def captured(roots) -> tuple:
    """`roots` with each live read taken at the clip's start (`captured=True`); the
    scene's time, which no capture holds, stays."""
    from dataclasses import replace as copied

    return X.replace_leaves(roots, lambda e: X.read(copied(e.owner, captured=True))
                            if e.op == X.Op.Read and not e.owner.captured else None)


def reads(roots, index: int) -> bool:
    """Whether `roots` read domain parameter `index`."""
    seen, stack = set(), list(roots)
    while stack:
        e = stack.pop()
        if id(e) in seen or not isinstance(e, X.Expr):
            continue
        seen.add(id(e))
        if e.op == X.Op.Param and e.index == index:
            return True
        stack.extend(e.args)
    return False


def depth(member, x, y, what: str):
    """The depth of the point drawn at `(x, y)` of `member`'s node's embedding when the
    clip started: the point `(u, v, w)` of the node's own coordinates, `w` its points' one
    depth (`own_depth`), through the captured world transform (column-major `e`): `z = e2·u
    + e6·v + e10·w + e14`, `(u, v)` solved from `(x, y)` by the affine the engine draws and
    warps with, the x and y rows at `w = 0` (`path_ops.cpp`'s `apply_warp`). Where the node
    turns its z into x or y and `w` is not 0, that `(x, y)` is not Manim's: refused in the
    compile's check (`check_depth`). Refused on an in-world card, whose embedding is the
    card's own, and where the points lie at several depths (the module's docstring)."""
    from palladion.core import Node
    from palladion.mobject.embed import _card_above

    node = member.node

    if node.embedding == Node.EMBEDDINGS["planar_in_world"] or _card_above(node) is not None:
        raise NotImplementedError(f"{what}: its map reads z, and the {node.type_name} it warps is drawn on an "
                                  "in-world card (InWorld), where the warp hands the map the card's own coordinates "
                                  "and the depth is not read yet: write the map without z, or warp the shape as "
                                  "screen content")
    w = own_depth(member)
    if w is None:
        raise NotImplementedError(f"{what}: its map reads z, and {member!r}'s points lie at several depths (or one "
                                  "follows a value): a map of a point's x and y cannot read each one's z")
    e0, e1, e2, e4, e5, e6, e10, e12, e13, e14 = (node.read_world(i, captured=True)
                                                  for i in (0, 1, 2, 4, 5, 6, 10, 12, 13, 14))
    dx, dy = x - e12, y - e13
    det = e0 * e5 - e4 * e1
    u, v = (e5 * dx - e4 * dy) / det, (e0 * dy - e1 * dx) / det
    z = e2 * u + e6 * v + e14
    return z if w == 0 else z + e10 * w


def point_map(roots, member, x, y, more: dict, what: str) -> tuple:
    """`roots` (x', y' of params 0, 1, the depth 3 and what `more` binds) at the point
    `(x, y)` of `member`: the depth bound only where the map reads it."""
    params = {0: x, 1: y, **more}
    if reads(roots, 3):
        params[3] = depth(member, x, y, what)
    return bind(roots, params)


def member_smooths(member, what: str) -> bool:
    """Whether Manim's `apply_function` smooths `member`'s handles after its map; refuses a
    handle factor the engine does not carry by."""
    from .fading import shown, unwrapped

    factor = unwrapped(getattr(member, "pre_function_handle_to_anchor_scale_factor", 0.01))
    if isinstance(factor, X.Expr) or factor != 0.01:  # an expression is refused as such, not by its `!=`
        raise NotImplementedError(f"{what}: {member!r} pulls its handles to {shown(factor)} of their distance before "
                                  "the map; the warp carries them at Manim's 0.01")
    return bool(getattr(member, "make_smooth_after_applying_functions", False))


class WarpRefused(DiagnosticError, NotImplementedError):
    """A warp's subject whose handles Manim moves otherwise than the warp would
    (MANIM_FORM_UNSUPPORTED)."""


def receiver_smooths(receiver, what: str, *, affine: bool = False, site=None) -> bool:
    """Whether Manim's `receiver.apply_function` smooths the handles of `receiver`'s whole
    family after the map; refuses a receiver whose handles the engine would not carry as
    Manim does (the module's docstring), at `site` (the animation's line) where given."""
    if not hasattr(receiver, "make_smooth_after_applying_functions"):
        if affine:
            return False
        file, line = site if site is not None and site[1] > 0 else X.call_site()
        raise WarpRefused(
            "MANIM_FORM_UNSUPPORTED",
            f"{what}: {receiver!r} is not a VMobject, so Manim's apply_function maps its members' handles as points, "
            "where the warp carries each with its anchor (the two agree for an affine map only): give the members in "
            "a VGroup, `VGroup(*mob.submobjects)` for the group `mob`", file, line)
    return member_smooths(receiver, what)


def smoothing_keeps(members) -> bool:
    """Whether Manim's `make_smooth` leaves every one of `members` (a receiver's family with
    points) as it is: each a path whose control points Python holds as numbers and whose
    handles are already the smooth ones of its anchors (a straight line's, at thirds; a
    plane's grid lines). Smoothing commutes with an affine map (the handles are affine
    combinations of the anchors), so under one Manim's smoothed target is the mapped
    subject itself, and the warp that carries each handle is Manim's. A member whose points
    are expressions, or that the build draws (a typeset glyph), is not known to: False."""
    from palladion.mobject.vmobject import VMobject

    for m in members:
        if not getattr(m, "_PATH", False):
            return False
        pts = np.asarray(m.points)
        if pts.dtype == object or len(pts) == 0:
            return False
        probe = VMobject()
        probe._set_points(np.array(pts, dtype=float))
        probe.make_smooth()
        scale = max(1.0, float(np.max(np.abs(pts))))
        if np.asarray(probe.points).shape != pts.shape or not np.allclose(probe.points, pts, rtol=0,
                                                                            atol=1e-9 * scale):
            return False
    return True


FINE = 0.5  # scene units: a line cut into pieces no longer than this bends the same smoothed or not


def finely_cut_lines(members) -> bool:
    """Whether every one of `members` (a receiver's family with points) is a straight line cut
    into curves no longer than `FINE`, as `NumberPlane.prepare_for_nonlinear_transform` leaves a
    plane's lines. Manim's smoothing after the map has no corner to round there: its handles are
    those of a spline through points of the bent line that stand this close, which the map's own
    handles follow within a part of a pixel."""
    for m in members:
        if not getattr(m, "_PATH", False):
            return False
        pts = np.asarray(m.points)
        if pts.dtype == object or len(pts) < 8 or len(pts) % 4:
            return False
        a, b = pts[0::4], pts[3::4]
        along = pts[-1] - pts[0]
        length = float(np.linalg.norm(along))
        if length == 0 or float(np.max(np.linalg.norm(b - a, axis=1))) > FINE \
                or float(np.max(np.linalg.norm(np.cross(pts - pts[0], along / length), axis=1))) > 1e-9 * max(1.0, length):
            return False
    return True


def affine_map(roots) -> bool:
    """Whether the traced map `roots` (expressions of the point's parameters 0, 1 and 3) is
    affine in the point: each a sum of the coordinates times values that do not read them,
    plus such a value, by its form (a product of two coordinates, a division by one or a
    function of one is not)."""
    inf = float("inf")
    memo: dict[int, float] = {}
    Op = X.Op
    leaf = {Op.Const, Op.Time, Op.Read, Op.LoopIndex, Op.LoopState}

    def degree(e) -> float:
        if not isinstance(e, X.Expr):
            return 0
        got = memo.get(id(e))
        if got is not None:
            return got
        if e.op == Op.Param:
            d = 1 if e.index in (0, 1, 3) else 0
        elif e.op in leaf:
            d = 0
        else:
            args = [degree(a) for a in e.args]
            if e.op in (Op.Add, Op.Sub):
                d = max(args)
            elif e.op == Op.Neg:
                d = args[0]
            elif e.op == Op.Mul:
                d = sum(args)
            elif e.op == Op.Div:
                d = args[0] if args[1] == 0 else inf
            elif e.op == Op.Select:
                d = max(args[1], args[2]) if args[0] == 0 else inf
            else:
                d = 0 if all(a == 0 for a in args) else inf
        memo[id(e)] = d
        return d

    return all(degree(r) <= 1 for r in roots)


# The registry's code for a subject whose points are not there to use (`warped`).
NO_GEOMETRY = "SUBJECT_GEOMETRY_UNAVAILABLE"


def shapes_form(h, name: str) -> str | None:
    """How a refusal spells the shapes `h` (named `name` in the message) holds, each checked on
    `h` itself: `VGroup(*name.submobjects)` where a VGroup takes every member and each draws
    a shape; else the VMobjects of its family with points, where a VGroup takes them, each
    draws a shape and none is drawn by another of them; else None (no form that applies)."""
    def shapes(ms) -> bool:
        return bool(ms) and all(m._VECTOR and m.family_members_with_points() and
                                all(hasattr(k.node, "warp") for k in m.family_members_with_points()) for m in ms)

    if shapes(h.submobjects):
        return f"VGroup(*{name}.submobjects)"
    from palladion.mobject.vmobject import VMobject

    picked = [m for m in h.family_members_with_points() if isinstance(m, VMobject)]
    ids = {id(m) for m in picked}
    if shapes(picked) and not any(id(k) in ids for m in picked for k in m.get_family()[1:]):
        return f"VGroup(*[m for m in {name}.family_members_with_points() if isinstance(m, VMobject)])"
    return None


def _value(m) -> str:
    """The form a refusal names for a tracker node: its value animated, where it is a
    ValueTracker; else a ValueTracker to hold the value."""
    from palladion.mobject.tracker import ValueTracker

    if isinstance(m, ValueTracker):
        return "animate its value instead: t.animate.set_value(v)"
    return "hold the value in a ValueTracker instead, and animate that: ValueTracker(v).animate.set_value(w)"


def warped(animation, members: list) -> list:
    """`members` (the drawn members a warp maps), refused at `animation`'s line where one's
    node has no geometry to warp, naming the form that builds for its kind: the shapes it
    holds warped instead, the map written into a surface's function or a mesh's vertices,
    or a tracker's value animated."""
    bare = [m for m in members if not hasattr(m.node, "warp")]
    if not bare:
        return members
    from palladion.core import Surface, Tracker
    from palladion.ir.diagnostics import DiagnosticError

    what, m = type(animation).__name__, bare[0]
    kind = m.node.type_name
    a = "an" if kind[:1] in "AEIOU" else "a"
    if isinstance(m.node, Tracker):
        message = f"{m!r} is {a} {kind} node, which holds a value, not points to warp; {_value(m)}"
    elif isinstance(m.node, Surface) and m.node.mesh is not None:
        message = (f"{m!r} is {a} {kind} node drawn from a mesh, whose vertices are given when it is made, with no "
                   "points of its own for a warp to map; transform its vertices instead and make the surface from "
                   "them (for an affine map, apply the matrix to positions)")
    elif isinstance(m.node, Surface):
        message = (f"{m!r} is {a} {kind} node, whose geometry the build samples from its function, with no points of "
                   "its own to warp; write the map into that function instead, its progress a ValueTracker's value "
                   "(ParametricSurface(lambda u, v: ... t.live.get_value() ...)), and animate the tracker "
                   "(t.animate.set_value(1))")
    elif m.submobjects:
        subject = m is animation.mobject
        form = shapes_form(m, "subject" if subject else "x")
        place = "as the subject" if subject else f"in its place, x being {m!r}"
        message = f"{m!r} is {a} {kind} node holding its members, with no points of its own to warp; "
        if form is None:
            message += "it holds no shapes for a warp to map; warp a shape instead"
        elif form.endswith(".submobjects)"):
            message += f"warp the members instead: give {form} {place}"
        else:
            message += f"warp the shapes it holds instead: give {form} {place}"
    else:
        message = f"{m!r} is {a} {kind} node, which draws no points for a warp to map; warp a shape instead"
    raise DiagnosticError(NO_GEOMETRY, f"{what}: {message}.", *animation.site)


__all__ = ["NO_GEOMETRY", "WarpRefused", "Z", "affine_map", "bind", "captured", "check_depth", "depth", "keeps_z", "live_reads",
           "member_smooths", "smoothing_keeps",
           "neutral", "on_plane", "own_depth", "point_map", "reads", "receiver_smooths", "shapes_form",
           "turns_in_plane", "warped", "zero"]
