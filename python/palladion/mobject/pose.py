"""`x.placement`: where an object stands, how it is turned and how large, as a line of the script finds it. Given back,
`x.animate.set(placement=home)`, it undoes whatever moved the object since, however often and about whatever point.

An object's place, turn and size are its own: its node's transform, in what holds it. So nothing is measured, and what
has changed inside the object meanwhile stays as it is. A group has none of its own, and gives those of what it holds.

What a placement is for is one drawing, wherever it is: the object itself, a copy of it, or a shape alike, whatever
place, turn and size its author gave that. Points an author edited since are taken into the target (`_since`)."""

from __future__ import annotations

import contextlib
import math
from dataclasses import dataclass
from functools import lru_cache, partial, reduce
from typing import NamedTuple

import numpy as np

from palladion import expr as X
from palladion.core import LINEAR, PLACING
from palladion.expr import call_site
from palladion.timeline.animation import Change

from .frame import _decompose, add, is_live, less, matmul3, matrix, matrix_quaternion, mul, quaternion_matrix
from .handle import Mobject
from .values import fold, is_expr, pack

_UNTURNED = (0.0, 0.0, 0.0, 1.0)
_NEAR = 1e-6


class Drawn(NamedTuple):
    """What an object was drawn as by a play (`Transform`), or by a line that gives it another shape: the script state's."""

    by: int  # the animation, by its place among all that were made
    at: list  # the transforms of the drawing's parts as that left them
    whole: bool  # whether it is of other parts than the object, which stands as the whole of them then
    of: int | None = None  # `by` of the drawing it is, whose points lines of the script have edited since; None for `h`'s own


class _Part(NamedTuple):
    """What a placement holds of one node: the values of its transform (`PLACING`), and what is drawn under it."""

    handle: object
    shape: object  # the handle that draws: another than `handle`, a copy, where a play had drawn that anew
    outline: object
    at: dict
    middle: tuple  # where the middle of the whole object was, in the node's own coordinates
    above: object  # the node that held it, in whose coordinates `at` is; None for the scene
    by: int | None = None  # `Drawn.by`, of a part of what a play had drawn anew
    of: int | None = None  # `Drawn.of`


@dataclass(eq=False)
class _Unit:
    """The placement of what a play drew as another object, whose own node says nothing of where that drawing stands:
    `parts`, of the drawing. `begin` finds how they stand as the animation starts."""

    handle: object
    parts: list
    drawn: Drawn
    stands: list | None = None  # the transform of each then
    why: str = ""  # why that is not known at the script's line


class Pose:
    """An object's `placement`: give it to `set(placement=...)`."""

    def __init__(self, of, parts: list, site):
        self._of, self._parts, self._site = of, parts, site

    def __repr__(self) -> str:
        return f"the placement of {self._of!r} at {self._site[0]}:{self._site[1]}"


def taken(h) -> Pose:
    """`h.placement`, at the script's line."""
    from palladion.mobject import plain_reads

    from .handle import is_view

    if is_view(h):
        raise TypeError(f"the placement of {h._real!r} is what it is on a line of the script: write "
                        "`home = mob.placement` there, then `mob.animate.set(placement=home)`")
    middle = None
    with plain_reads.Off():
        stands = _standing(h)
    with contextlib.suppress(NotImplementedError, TypeError):  # of a turned text
        # Refused here where what the plays did to it is not known: asked of the parts where a play drew one anew, since a
        # group is not known by the members that such a one has.
        boxes = [h] if all(drawn is None or m is h for m, drawn, _ in stands) else [m for m, *_ in stands]
        low, high = (zip(*(x.get_critical_point(np.full(3, side)) for x in boxes)) for side in (-1.0, 1.0))
        middle = boxes[0].get_center() if len(boxes) == 1 else pack([
            (reduce(X.minimum, a) + reduce(X.maximum, b)) / 2 if is_live(*a, *b) else (min(a) + max(b)) / 2 for a, b in zip(low, high)])
    with plain_reads.Off():
        found = _drawings(stands)
        places = [place(x) for *_, x in found]
        if middle is None:
            middle = [sum(x) / len(places) if not is_live(*x) else 0.0 for x in zip(*(at["translation"] for at in places))] or [0.0] * 3
        parts = []
        for (m, drawn, x), at in zip(found, places, strict=True):
            x = m if drawn is None else x
            parts.append(_Part(m, x, _outline(x), at, _middle(x, at, middle, alone=len(found) == 1), _above(x.node),
                               drawn and drawn.by, drawn and drawn.of))
    return Pose(h, parts, call_site())


def _now(m):
    """`m` as the plays so far have left it."""
    from palladion.mobject import plain_reads

    state = plain_reads.HOOK[0]
    return m if state is None else state.state(m)


def _above(node):
    from .membership import _is_root

    return None if node.parent is None or _is_root(node.parent) else node.parent


def place(m) -> dict:
    """The values of the transform of `m`'s node."""
    return {p: _numbers(m.node.base(p)) for p in PLACING}


def _standing(h) -> list:
    """What stands in `h` at the script's line, a play's replacement of a member in its place: `(handle, None, [it as the
    plays left it])`, and for what a play drew as another object, a member, `h` or a group in it, `(handle, its Drawn, what
    draws it now)`."""
    from palladion.mobject import plain_reads

    state = plain_reads.HOOK[0]
    drawn = {} if state is None else state.drawn
    slots = getattr(state, "_occupants", None)
    root = h if slots is None or id(h) in drawn and drawn[id(h)].whole else slots.view(h)
    carriers, out, seen, stack = {id(m) for m in root._carriers()}, [], set(), [root]
    while stack:
        m = stack.pop()
        if id(m) in seen:
            continue
        seen.add(id(m))
        if (it := drawn.get(id(m))) is not None and it.whole:
            out.append((m, it, state.state(m)._carriers()))
            continue
        if id(m) in carriers:
            out.append((m, it, [_now(m)]))
            if m._owns_members() and m.RIGID:
                continue
        stack += reversed(m._geometry_children())
    return out


def _drawings(stands) -> list:
    """Of what `_standing` gives: `(handle, its Drawn, one of what draws it)`."""
    if again := next((m for m, drawn, shapes in stands if drawn is not None and len(drawn.at) != len(shapes)), None):
        raise _regrouped(again)
    return [(m, drawn, x) for m, drawn, shapes in stands for x in shapes]


def _regrouped(real) -> Exception:
    return NotImplementedError(f"placement: a play drew {real!r} as another object, and its members have been changed since: where "
                               "that stands is not followed yet. Use `ReplacementTransform(x, y)` there, and change the members "
                               "of `y` instead")


def _drawn_anew(real) -> Exception:
    return NotImplementedError(
        f"set(placement=...): {real!r} has been drawn as another object since (`Transform(x, y)`, `x.become(y)`), and where that "
        "stands and how large it is are its own. Take the placement after that change, or write it as "
        "`ReplacementTransform(x, y)` and then `y.animate.set(placement=...)`")


def _numbers(v) -> tuple:
    return tuple(fold(x) for x in (v if isinstance(v, tuple) else (v,)))


def _outline(m):
    from .typeset import Typeset
    from .vmobject import VMobject

    if isinstance(m, Typeset):
        return m.node.source
    return m._pts if isinstance(m, VMobject) else None


def _middle(m, at, middle, *, alone: bool) -> tuple:
    """The point about which it is seen to turn on its way: of a group the group's middle, so that its members keep
    together; its own where it stands alone, or is placed by a value or by what holds it."""
    if not alone and _above(m.node) is None and not is_live(*middle, *(v for p in PLACING for v in at[p])) and all(at["scale"]):
        M = np.asarray(_linear(at), dtype=float)
        return tuple(float(v) for v in np.linalg.solve(M, np.asarray(middle, dtype=float) - np.array(at["translation"], dtype=float)))
    return _own_middle(m)


def _own_middle(m) -> tuple:
    from .typeset import Typeset

    outline = _outline(m)
    if isinstance(m, Typeset):  # its ink's, however it is turned
        with contextlib.suppress(NotImplementedError):  # bent
            x0, y0, x1, y1 = m.ink_box()
            return (x0 + x1) / 2, (y0 + y1) / 2, 0.0
    if isinstance(outline, np.ndarray) and outline.dtype != object and len(outline):
        return tuple(float(v) for v in (outline.min(axis=0) + outline.max(axis=0)) / 2)
    return 0.0, 0.0, 0.0


def _linear(at) -> np.ndarray:
    """The matrix of a turn, a lean and a size, numbers or values."""
    q, (a,), (xy, xz, yz), s = at["rotation"], at["angle"], at["skew"], at["scale"]
    c, n = (X.cos(a), X.sin(a)) if is_expr(a) else (math.cos(a), math.sin(a))
    M = np.array([[c, mul(-1.0, n), 0.0], [n, c, 0.0], [0.0, 0.0, 1.0]], dtype=object)
    if is_live(*q) or any(q[:3]):
        M = matmul3(matrix(q) if is_live(*q) else quaternion_matrix(q), M)
    if is_live(xy, xz, yz) or any((xy, xz, yz)):
        M = matmul3(M, np.array([[1.0, xy, xz], [0.0, 1.0, yz], [0.0, 0.0, 1.0]], dtype=object))
    return matmul3(M, np.diag(np.array(s, dtype=object)))


def _parted(M) -> dict:
    """The turn, the lean and the size that make the numbers `M`."""
    q, angle, skew, scale = _decompose(M, "set(placement=...)")
    return {"rotation": q, "angle": (angle,), "skew": skew, "scale": scale}


def _dot(M, v) -> list:
    out = []
    for row in M:
        total = 0.0
        for a, b in zip(row, v, strict=True):
            total = add(total, mul(a, b))
        out.append(total)
    return out


# -- where each part of an object is to go -------------------------------------------------------

def _targets(real, pose) -> list:
    """`(a part's handle, its target)`, for a member that came into the group since `(its handle, None)`: it goes as the
    first of the others does."""
    if not isinstance(pose, Pose):
        raise TypeError(f"placement= takes a placement, `home = mob.placement`, not {pose!r}: to a point or an object it is "
                        "`move_to`, into an area `place_in`")
    held, stands = {}, _standing(real)
    for p in pose._parts:
        held.setdefault(id(p.handle), []).append(p)
    for box in real._carriers():  # a layout is one, though its items stand by themselves once a play replaced one of them
        if id(box) in held and getattr(box, "LAYS_OUT", False) and all(box is not m for m, *_ in stands):
            inside = {id(m) for m, *_ in _standing(box)}
            if inside <= {id(m) for m, *_ in stands}:
                stands = [(box, None, [_now(box)]), *(x for x in stands if id(x[0]) not in inside)]
    if any(id(m) in held for m, *_ in stands):
        found = []
        for m, drawn, shapes in stands:
            parts = held.get(id(m))
            if parts is not None and drawn is not None and parts[0].by != drawn.by and parts[0].of == drawn.of:
                parts = _edited(parts, drawn.by, shapes)
            if parts is None or parts[0].by != (drawn and drawn.by):
                found.append((m, None))  # it came since, or was drawn as another: it goes along with the others
            else:
                found.append((m, _since(m, _there(m, parts[0])) if drawn is None else _Unit(m, parts, drawn)))
    elif pose._of is real:
        if any(drawn is not None for _, drawn, _ in stands):
            raise _drawn_anew(real)
        raise ValueError(f"set(placement=...): {real!r} holds none of what it held when its placement was taken, and a group "
                         "stands where its members do: take the placement after the change")
    else:
        mine = _drawings(stands)
        if not mine or len(mine) != len(pose._parts):
            raise _unlike(real, pose)
        units = {}
        for (m, drawn, x), p in zip(mine, pose._parts):
            x = m if drawn is None else x
            target = _since(x, _alike(x, p, real, pose))._replace(handle=m, shape=x, by=drawn and drawn.by)
            units.setdefault(id(m), []).append(target)
        found = [(m, units[id(m)][0] if drawn is None else _Unit(m, units[id(m)], drawn)) for m, drawn, _ in stands]
    if all(target is None for _, target in found):
        raise _drawn_anew(real)
    return found


def _edited(parts, by, shapes) -> list | None:
    """`parts` for the drawing that a line, `by`, has made of them since by another set of points: a stretch of what stands
    turned, a shear. None where no move, turn or size takes those back."""
    if len(parts) != len(shapes) or not all(
            isinstance(outline, np.ndarray) for x, p in zip(shapes, parts) for outline in (p.outline, _outline(x))):
        return None
    try:
        return [_since(x, p)._replace(by=by) for x, p in zip(shapes, parts)]
    except ValueError:
        return None


def _there(m, part):
    """`part`, the placement of `m`, in the coordinates of what holds `m` now."""
    from palladion.core.nodes import _Container

    above = _above(m.node)
    if above is part.above:
        return part
    if not any(isinstance(n, _Container) for n in (above, part.above)) and not is_live(*(v for p in PLACING for v in part.at[p])):
        world = [_world(n) for n in (part.above, above)]
        if None not in world:
            (A, a), (B, b) = world
            M = np.linalg.solve(B, A)
            place = M @ np.array(part.at["translation"], dtype=float) + np.linalg.solve(B, a - b)
            return part._replace(at={"translation": tuple(place.tolist()), **_parted(M @ np.asarray(_linear(part.at), dtype=float))},
                                 above=above)
    holds = [f"in {_name(n)}" if n is not None else "by itself" for n in (part.above, above)]
    raise ValueError(f"set(placement=...): {m!r} stood {holds[0]} when its placement was taken and stands {holds[1]} now, and its "
                     "place is among what holds it: take the placement after the change")


def _world(node) -> tuple | None:
    """The linear part and the place of `node` in the scene, as authored, where they are numbers."""
    M, b = np.identity(3), np.zeros(3)
    while node is not None:
        at = {p: _numbers(node.base(p)) for p in PLACING}
        if is_live(*(v for vs in at.values() for v in vs)):
            return None
        L = np.asarray(_linear(at), dtype=float)
        M, b, node = L @ M, L @ b + np.array(at["translation"], dtype=float), _above(node)
    return M, b


def _name(node) -> str:
    from .membership import _OWNER

    return repr(getattr(node, _OWNER, None) or node)


def _alike(m, part, real, pose):
    """The placement of another object's part, for one drawn as it is."""
    from palladion.core.nodes import Glyph, _Container

    from .vmobject import VMobject

    mine, other, above = _outline(m), part.outline, _above(m.node)
    if above is not part.above:
        raise ValueError(f"set(placement=...): {real!r} and {pose._of!r} are not in one group, so where the one stands is "
                         "not where the other would: take the placement of a copy, `mob.copy().placement`")
    if isinstance(above, _Container) or isinstance(m.node, Glyph):
        raise ValueError(f"set(placement=...): {m!r} and {part.handle!r} have each a place of its own in {_name(above)}, and a "
                         "placement says how far from it one stands: `a.animate.move_to(b)` brings one to where the other is")
    alike = [type(x) for x in m.get_family()] == [type(x) for x in part.shape.get_family()] and (
        len(mine) == len(other) if isinstance(m, VMobject) else mine == other)
    if not alike:
        raise _unlike(real, pose)
    if is_live(*(v for p in PLACING for v in part.at[p])):
        raise ValueError(f"set(placement=...): {part.handle!r} follows a value, and {m!r} would not: to where it is as the "
                         "animation starts, `a.animate.move_to(b)`")
    if isinstance(mine, str) and (k := part.shape.node.style.font_size / m.node.style.font_size) != 1:
        part = part._replace(at={**part.at, "scale": tuple(mul(k, s) for s in part.at["scale"])},
                             middle=tuple(c / k for c in part.middle))
    return part


def _unlike(real, pose) -> ValueError:
    return ValueError(f"set(placement=...): {real!r} and {pose._of!r} are two drawings, and a turn and a size are those of one: "
                      "`a.animate.match_height(b).move_to(b)` puts one where the other is, as high")


def _since(m, part) -> _Part:
    """`part` for the points its path has now: what its author's edits did to them since is taken off again."""
    now, then = _outline(m), part.outline
    if not isinstance(then, np.ndarray) or now is then or not len(now):
        return part
    if now.dtype == object or then.dtype == object:
        if now.shape == then.shape and all(a is b or not is_live(a, b) and a == b for a, b in zip(now.flat, then.flat)):
            return part
        raise ValueError(f"set(placement=...): the outline of {m!r} follows a value and has been edited since: take its "
                         "placement after the edit")
    if now.shape == then.shape and np.allclose(now, then, atol=1e-12):
        return part
    fit = _map(now, then) if now.shape == then.shape else None
    if fit is None and part.shape is m:
        raise ValueError(f"set(placement=...): the points of {m!r} have been changed since its placement was taken, and not "
                         "by a move, a turn or a size: take the placement after that")
    if fit is None:
        raise ValueError(f"set(placement=...): {m!r} is another shape than {part.handle!r}, so no place, turn and size make "
                         "it stand as that does: `a.animate.match_height(b).move_to(b)` puts one where the other is")
    L, b = fit
    if is_live(*(v for p in LINEAR for v in part.at[p])):
        raise ValueError(f"set(placement=...): {m!r} is turned or sized by a value and has been edited since: take its "
                         "placement after the edit")
    M = np.asarray(_linear(part.at), dtype=float)
    at = {"translation": tuple(add(t, v) for t, v in zip(part.at["translation"], (M @ b).tolist())), **_parted(M @ L)}
    return part._replace(handle=m, shape=m, outline=now, at=at, middle=tuple(np.linalg.solve(L, np.array(part.middle) - b).tolist()))


def _map(now, then) -> tuple | None:
    """The linear map and the move that take the points `now` to `then`: a turn and one size where that does it, else any;
    None where there is none."""
    from .at_line import _alike_under

    p, q = now - now.mean(axis=0), then - then.mean(axis=0)
    near = _NEAR * max(1.0, float(np.abs(then).max()))
    if np.abs(p).max() < 1e-9:
        return None
    maps = []
    if (alike := _alike_under(now, then, near)) is not None:
        maps.append(alike[0] * alike[1])
    if max(np.ptp(now[:, 2]), np.ptp(then[:, 2])) <= near and np.linalg.matrix_rank(p[:, :2], tol=near) == 2:
        A = np.identity(3)
        A[:2, :2] = np.linalg.lstsq(p[:, :2], q[:, :2], rcond=None)[0].T
        maps.append(A)
    elif np.linalg.matrix_rank(p, tol=near) == 3:
        maps.append(np.linalg.lstsq(p, q, rcond=None)[0].T)
    for L in maps:
        b = then.mean(axis=0) - L @ now.mean(axis=0)
        if np.abs(now @ L.T + b - then).max() <= near and abs(np.linalg.det(L)) > 1e-12:
            return L, b
    return None


# -- before the film ---------------------------------------------------------------------------

def give(h, pose) -> None:
    """`h.set(placement=pose)`: an edit of the object as it is made."""
    from .handle import _guard_edit
    from .slots import note_edit

    targets, edits, first = _targets(h, pose), [], None
    for m, _ in targets:  # asked first: where it stands before the film may be the very place, and nothing to write
        _guard_edit(m)
    for m, target in targets:
        if target is None:
            edits.append((m, None, None, None))
            continue
        now = {p: _numbers(m.node.current(p)) for p in PLACING}
        L, at = np.identity(3), now["translation"]
        if any(not _same(a, b) for p in LINEAR for a, b in zip(now[p], target.at[p])):
            if is_live(*(v for x in (now, target.at) for p in LINEAR for v in x[p])):
                raise ValueError(f"set(placement=...): a value turns or sizes {m!r}, which has been turned or sized since: give "
                                 "it back its turn and size by hand")
            M, T = (np.asarray(_linear(x), dtype=float) for x in (now, target.at))
            L = T @ np.linalg.inv(M)
        edits.append((m, L, at, [less(t, x) for t, x in zip(target.at["translation"], at)]))
        first = first if first is not None and not is_live(*first[1]) else edits[-1][1:]
    for m, L, at, v in edits:  # about where it stands, which may follow a value, and then to where it is to
        L, at, v = (L, at, v) if L is not None else first
        if np.abs(L - np.identity(3)).max() > 1e-12:
            at = np.array(at, dtype=object if is_live(*at) else float)
            note_edit(m, partial(m._affine_own, lambda points, L=L: points @ L.T, L, at), L=L)
        if any(is_expr(x) or abs(x) > 1e-12 for x in v):
            v = np.array(v, dtype=object if is_live(*v) else float)
            note_edit(m, partial(m._shift_own, v), v)


def _same(a, b) -> bool:
    return a is b or not is_expr(a) and not is_expr(b) and abs(a - b) < 1e-12


# -- in motion ----------------------------------------------------------------------------------

def record(view, pose) -> None:
    """`mob.animate.set(placement=pose)`."""
    from .animate import _SEQ

    chain, views, real = view._vs.builder, view._vs, view._real
    if chain is None:
        raise TypeError(f"`{real!r}.live` says where it is at each instant, and nothing is put there by it: `mob.set(placement=home)` "
                        "at a line, or `mob.animate.set(placement=home)`")
    given = chain.__dict__.setdefault("_placements", [])
    again, film = chain.__dict__.get("_placements_again", (None, None))
    # Recorded again on what the film has drawn for its objects by then: the targets the author's line found.
    targets = _targets(real, pose) if again is None else again[len(given)]
    given.append(targets)
    found, leads = _on_what_stands(real, targets, film) if again is not None else ([], {})
    for m, target in targets if again is None else ():
        if isinstance(target, _Unit) and target.drawn.whole:  # known to the film alone (`unsettled`)
            found += zip(m._carriers(), [*target.parts, *[None] * len(m._carriers())])
        else:  # what a play drew part by part the script's state holds as that drawing
            found.append((m, target.parts[0] if isinstance(target, _Unit) else target))
    first = next(((m, t) for m, t in found if t is not None), None)
    if first is None:
        raise _drawn_anew(chain.__dict__.get("_placements_of", real))
    for m, target in found:
        v = views.view(m)
        if v._ops:
            raise NotImplementedError(f"`.animate` moves {real!r} before `set(placement=...)` in one chain, which would put it "
                                      "back whatever that did: leave the move out, or write it as an animation of its own")
        v._ops.append(("pose", target, leads.get(id(m), first), next(_SEQ)))


def begin(chain, state) -> None:
    """Finds, as `chain` starts, how what earlier plays drew as another object stands that it puts back."""
    from palladion.mobject import plain_reads

    for unit in (t for targets in chain._placements for _, t in targets if isinstance(t, _Unit)):
        h = unit.handle
        lost = state.unknown.get(id(h))
        if lost is not None and lost.refuses("get_center", h, h):
            unit.stands, unit.why = None, lost.why
            continue
        with plain_reads.Off():
            unit.stands = [place(x) for x in (state.state(h)._carriers() if unit.drawn.whole else [state.state(h)])]


def unlike_its_node(chain) -> bool:
    """Whether `chain` puts anything back whose node does not say where the drawing of it stands."""
    return any(isinstance(t, _Unit) for targets in chain._placements for _, t in targets)


def unsettled(chain) -> str:
    """Why where `chain` puts an object is not known at the script's line, or "" where it is."""
    several = [m for targets in chain._placements for m, t in targets if isinstance(t, _Unit) and t.drawn.whole]
    return f"puts back {several[0]!r}, which an earlier play drew as another object" if several else ""


def _on_what_stands(real, targets, film) -> tuple:
    """`targets` of what is drawn by then in the place of an object, `real` (`timeline.lens`). What a play drew as another
    object goes the way that drawing goes (`_Back`), with all that draws it; what a layout holds goes with the layout
    (`Beside`). Gives those, and by id what each goes along with."""
    known, leads, at, stack = {id(m): t for m, t in targets}, {}, {}, [(real, None, None)]
    while stack:
        m, lead, whole = stack.pop()
        target = known.get(id(m))
        if isinstance(target, _Unit):
            at[id(m)] = back = lru_cache(partial(_back, target, *film)) if film else target.parts[0]  # (once the clips before it are written)
            lead, whole = lead or (m, back), back if target.drawn.whole else None
        elif target is None and whole is not None:
            at[id(m)] = whole
        elif (beside := vars(m).get("_beside")) is not None and (target := known.get(id(beside.layout))) is not None:
            at[id(beside)] = target = partial(beside.target, target)
            lead = beside, target
        if lead is not None:
            leads[id(m)] = lead
        stack += [(c, lead, whole) for c in m._geometry_children()]
    return [(m, at.get(id(m), known.get(id(m)))) for m in real._carriers()], leads


class _Back(NamedTuple):
    """The way back of a drawing that stands where the plays before have brought it: from there its points go by the map `by`
    about a point that itself goes straight, from `start` to `end`. In the scene's coordinates."""

    start: tuple
    end: tuple
    by: np.ndarray
    of: object
    film: tuple  # the compiler, and the animation


def _back(unit: _Unit, compiler, item) -> _Back:
    """The way of `unit` from how it stands as the animation starts."""
    x, ways = unit.handle, []
    for part, now in zip(unit.parts, unit.stands or _moved_since(unit, compiler, item)):
        if part.above is not None or _above(part.shape.node) is not None or is_live(*(v for at in (now, part.at) for p in PLACING for v in at[p])):
            raise NotImplementedError(f"set(placement=...): an earlier play drew {x!r} as another object, and that follows a value "
                                      "or stands inside another object: it is not put back yet. Use `ReplacementTransform` there, "
                                      "and put its target back")
        (M, a), (S, b) = map(_affine, (part.at, now))
        ways.append((M @ np.linalg.inv(S), S @ part.middle + b, M @ part.middle + a))
    L, start, end = ways[0]
    if any(np.abs(N - L).max() > _NEAR or np.abs(L @ (s - start) + end - e).max() > _NEAR for N, s, e in ways[1:]):
        raise NotImplementedError(f"set(placement=...): parts of {x!r}, which an earlier play drew as another object, have gone "
                                  "different ways since: put each back by itself")
    return _Back(tuple(start.tolist()), tuple(end.tolist()), L, x, (compiler, item))


def _affine(at) -> tuple:
    return np.asarray(_linear(at), dtype=float), np.array(at["translation"], dtype=float)


def _held(compiler, node, item) -> dict | None:
    """The transform that the clips before `item` leave `node`, but for the way of a change of shape, which adds to its place
    and is written last (`timeline.shapes`)."""
    if compiler.stands.unwritten(node):
        return None
    at = {p: compiler.held(node, p, at=item) for p in PLACING}
    return None if None in at.values() else at


def _moved_since(unit: _Unit, compiler, item) -> list:
    """How the parts of `unit` stand as `item` starts, by what its own nodes have gone since the play that drew it: every
    part of what a play drew as other parts goes with them."""
    play = next((it for it in compiler.items if it._made_seq == unit.drawn.by), None)
    for node in () if play is None else (m.node for m in unit.handle._carriers()):
        if _above(node) is None and None not in (ends := [_held(compiler, node, x) for x in (play, item)]):
            (S, b), (M, a) = map(_affine, ends)
            L = M @ np.linalg.inv(S)
            return [{"translation": tuple((L @ (np.array(at["translation"]) - b) + a).tolist()),
                     **_parted(L @ np.asarray(_linear(at), dtype=float))} for at in unit.drawn.at]
    raise NotImplementedError(f"set(placement=...): an earlier play drew {unit.handle!r} as another object, and how far that has gone "
                              "since only the film knows" + (f", for what an animation did {unit.why}" if unit.why else "") +
                              ". Put it back before that, or use `ReplacementTransform` there and put its target back")


class Beside(Mobject):
    """What says where a layout is once a morph has changed one of its items. The layout is then drawn as its items, each
    of which a move of the whole moves (`timeline.lens`), and its own node stays behind: this one, which draws nothing,
    is moved with them, so the two together are where the layout is. Made only for one that a `set(placement=...)` puts
    back."""

    def __init__(self, layout, compiler):
        from palladion.core import Group

        super().__init__(Group(type_name="Beside"))
        self.layout, self.compiler, self.with_it = layout, compiler, []
        self.node.visible = False
        compiler.core.root.add(self.node)

    def _carries(self) -> bool:
        return True

    def _reads_own(self, anchors: bool = True) -> bool:
        return False

    def _point_groups(self, anchors: bool) -> list:
        return []

    def stand_beside(self, view, item) -> None:
        """`view`, the items `item` finds drawn in the layout's place, goes with this one."""
        view._beside = self
        view._geometry_children = lambda: [*view._submobjects, self]
        self.with_it.append((item, [m.node for m in view._carriers() if m is not self]))

    def target(self, part) -> _Part:
        """Where this one is to be for the layout to be at `part`."""
        node = self.layout.node
        turned = [p for p in ("rotation", "skew") if node.clips(p) or any(is_expr(x) or abs(x) > 1e-12 for at in (
            part.at[p], _numbers(node.base(p))) for x in at[:3])]
        if turned or _above(node) is not None or is_live(*(v for p in PLACING for v in part.at[p])):
            why = "a value places it" if not turned and _above(node) is None else "it stands inside another object" if not turned \
                else "it is turned in space"
            raise NotImplementedError(
                f"set(placement=...): a play has changed an item of {self.layout!r} into another since, and {why}: that is not "
                "put back yet. Put it back before that play")
        now = {p: _numbers(node.base(p)) if not node.clips(p) else tuple(
            node.read(p, i, captured=True) for i in range(getattr(type(node), p).components)) for p in PLACING}
        angle = less(part.at["angle"][0], now["angle"][0])
        size = tuple(a / b if a is not b else 1.0 for a, b in zip(part.at["scale"], now["scale"]))
        at = {"rotation": _UNTURNED, "angle": (angle,), "skew": (0.0, 0.0, 0.0), "scale": size}
        at["translation"] = tuple(less(t, v) for t, v in zip(part.at["translation"], _dot(_linear(at), now["translation"])))
        middle = [add(t, v) for t, v in zip(now["translation"], _dot(_linear(now), part.middle))]
        return part._replace(handle=self, at=at, middle=tuple(middle))

    def check(self, item) -> None:
        """Refuses `item`, which puts the layout back, after a play that moved it and not this one, and after an uneven size."""
        c = self.compiler
        for other, nodes in self.with_it:
            if other is item or not c.before(other, item):
                continue
            if not any(w is other for p in PLACING for w in c.writers(self.node, p)) and any(
                    w is other for n in nodes for p in PLACING for w in c.writers(n, p)):
                raise NotImplementedError(
                    f"set(placement=...): {self.layout!r} was moved by {type(other).__name__} at {other.site[0]}:{other.site[1]} "
                    "after a play had changed one of its items into another, and that is not put back yet: move it by "
                    "`.animate` there, or put it back before")
        for node in (self.node, self.layout.node):
            held = c.held(node, "scale", at=item)
            if held is not None and max(held) - min(held) > 1e-9 * max(map(abs, held)):
                raise NotImplementedError(
                    f"set(placement=...): {self.layout!r} was stretched, and a play has changed one of its items into another "
                    "since: that is not put back yet. Undo the stretch (`stretch(1 / k, 0)`), or put it back before that play")


def turns_in_space(target) -> bool:
    """Whether what goes to `target` may be turned out of the picture's plane by it."""
    return isinstance(target, _Part) and any(is_expr(x) or abs(x) > 1e-12 for x in target.at["rotation"][:2])


def _on_its_points(m, target):
    """`target` for the points that `m` has once it lies in a plane of its own, which its node turns (`spin.stand_apart`)."""
    return _since(m, target) if isinstance(target, _Part) and "_laid_flat" in vars(m.node) else target


def check(chain, compiler) -> None:
    """Of a chain that puts something back, once every clip is written."""
    for v in chain._views.views.values():
        if not v._ops or v._ops[0][0] != "pose":
            continue
        _, target, (lead, to), _ = v._ops[0]
        if isinstance(v._real, Beside):
            v._real.check(chain)
        elif target is None and isinstance(to, _Part) and not is_live(*to.at["scale"]):
            held = compiler.held(lead.node, "scale", at=chain)
            sizes = [t / h for t, h in zip(to.at["scale"], held)] if held is not None and all(held) else [1.0]
            if max(sizes) - min(sizes) > 1e-9 * max(map(abs, sizes)):
                raise NotImplementedError(
                    f"set(placement=...): {v._real!r} came into the group since the placement was taken, or was drawn as another "
                    f"object, and goes along with {lead!r}, which has been stretched since: undo the stretch first "
                    "(`stretch(1 / k, 0)`), or put each back by itself")


def changes(v, node, r_of) -> list[Change]:
    """The changes of `node`'s transform: its size and its turn, the short way round, about a middle that goes straight."""
    _, target, (first, there), _ = v._ops[0]
    target, there = (t() if callable(t) else _on_its_points(m, t) for m, t in ((v._real, target), (first, there)))
    chain, captured = v._vs.builder, v._vs.captured
    film = vars(chain).get("_film")
    if target is None or isinstance(target, _Back):
        way = _Goes(target or there, r_of) if isinstance(target or there, _Back) else _Lead(first.node, there, r_of, captured, film)
        if target is None or not way.leaves:
            return _along(v, node, way, goes_itself=target is not None)
        target = _bent(v, node, target)
    way = _Way(node, target, r_of, captured, film)
    props = ["translation", "scale", *["angle"] * way.spins, *["rotation"] * way.turned, *["skew"] * way.leans]
    there = fold(r_of(1.0)) == 1.0  # it ends there, wherever it comes from: known also where that is not
    return [Change(node, p, getattr(way, p), chain=chain, places=True, keeps=tuple(filter(is_expr, target.at[p])),
                   level=p == "skew" and all(_same(x, 0.0) for x in target.at[p][1:]),
                   destination=tuple(target.at[p]) if there and not is_live(*target.at[p]) else None) for p in props]


class _Way:
    """How a node goes from where it is as the animation starts to `target`."""

    def __init__(self, node, target, r_of, captured, film=None):
        self.node, self.r_of, self.to, self.middle, self.film = node, r_of, target.at, target.middle, film
        self.now = {p: tuple(node.read(p, i, captured=captured) for i in range(getattr(type(node), p).components))
                    for p in PLACING}
        # Written only where there may be one: a stretch of what a play has turned is refused, whatever that left.
        self.spins, self.turned, self.leans = map(self._may_be_any, ("angle", "rotation", "skew"))
        if not self.spins:
            self.now["angle"] = 0.0,
        if not self.turned:
            self.now["rotation"] = _UNTURNED
        if not self.leans:
            self.now["skew"] = 0.0, 0.0, 0.0

    def _may_be_any(self, prop) -> bool:
        """Whether any of the first three of `prop` may be other than 0, now or at the end."""
        from palladion.mobject import plain_reads

        node, state = self.node, plain_reads._CUT[0]
        if state is not None:  # at the script's line no clip is written, and the script's state holds what the plays left
            node = state.state(state.cut.handles[id(node)]).node
        return bool(self.node.clips(prop)) or self.film is not None and prop in self.film[0].stands.unwritten(self.node) or any(is_expr(x) or abs(x) > 1e-12 for at in (
            self.to[prop], _numbers(node.base(prop))) for x in at[:3])

    def _between(self, p, prop, cur):
        r = self.r_of(p)
        return tuple(add(c, mul(r, less(t, c))) for c, t in zip(cur, self.to[prop], strict=True))

    def scale(self, p, cur):
        return self._between(p, "scale", cur)

    def skew(self, p, cur):
        return self._between(p, "skew", cur)

    def angle(self, p, cur):
        """It ends on the target's own angle, and starts whole turns from where it is, the nearest way."""
        return (add(self.to["angle"][0], mul(less(1.0, self.r_of(p)), self.off(cur))),) if self.spins else cur

    def off(self, cur):
        """How far it is turned from its target as it starts."""
        off = less(cur[0], self.to["angle"][0])
        return less(off, mul(math.tau, X.floor(add(off / math.tau, .5))))

    def rotation(self, p, cur):
        r, to = self.r_of(p), self.to["rotation"]
        same = 0.0
        for a, b in zip(cur, to):
            same = add(same, mul(a, b))
        side = X.where(X.lift(same) < 0.0, -1.0, 1.0)  # the two quaternions of one turn: the nearer
        return tuple(add(mul(mul(less(1.0, r), side), c), mul(r, t)) for c, t in zip(cur, to))

    def linear(self, p) -> np.ndarray:
        return _linear({"scale": self.scale(p, self.now["scale"]), "angle": self.angle(p, self.now["angle"]),
                        "skew": self.skew(p, self.now["skew"]) if self.leans else self.now["skew"],
                        "rotation": self.rotation(p, self.now["rotation"]) if self.turned else _UNTURNED})

    def starts(self, cur) -> list:
        """Where its middle is as it starts."""
        return [add(c, v) for c, v in zip(cur, _dot(_linear(self.now), self.middle))]

    def middle_at(self, p, cur) -> list:
        start = self.starts(cur)
        end = [add(c, v) for c, v in zip(self.to["translation"], _dot(_linear(self.to), self.middle))]
        r = self.r_of(p)
        return [add(a, mul(r, less(b, a))) for a, b in zip(start, end)]

    def translation(self, p, cur):
        if not is_live(*self.middle) and not any(self.middle):
            return self._between(p, "translation", cur)
        return tuple(less(a, b) for a, b in zip(self.middle_at(p, cur), _dot(self.linear(p), self.middle)))


def _bent(v, node, back: _Back) -> _Part:
    """`back`, of a drawing that has been stretched or leaned since, as where `node` goes: its turn, its lean and its size are
    then to be known, since each is said by all of them."""
    at = _held(back.film[0], node, back.film[1])
    if at is None or _above(node) is not None:
        raise NotImplementedError(f"set(placement=...): {back.of!r}, which an earlier play drew as another object, has been "
                                  "stretched or leaned since, and how it is turned only the film knows: undo that first "
                                  "(`stretch(1 / k, 0)`)")
    M = np.asarray(_linear(at), dtype=float)
    here = [less(s, node.read("translation", i, captured=v._vs.captured)) for i, s in enumerate(back.start)]
    middle, to = _dot(np.linalg.inv(M), here), _parted(back.by @ M)
    return _Part(v._real, v._real, None, {"translation": tuple(map(less, back.end, _dot(back.by, here))), **to}, tuple(middle), None)


class _Goes:
    """How the points of a drawing go back (`_Back`) that is as it was but for its place, its turn and its size."""

    within = None  # its points are the scene's

    def __init__(self, back: _Back, r_of):
        self.back, self.r_of, self.start, L = back, r_of, back.start, back.by
        self.k = float(abs(np.linalg.det(L))) ** (1 / 3)
        flat = max(abs(L[i, j]) for i, j in ((0, 2), (1, 2), (2, 0), (2, 1))) < 1e-9 * self.k
        if flat:  # (in depth a drawing has no size)
            self.k = math.hypot(L[0, 0], L[1, 0])
            L = L * [[1, 1, 0]] + np.diag([0, 0, self.k * np.sign(L[2, 2])])
        Q = L / self.k
        self.leaves = np.linalg.det(Q) < 0 or np.abs(Q @ Q.T - np.identity(3)).max() > 1e-7
        self.a = math.atan2(Q[1, 0], Q[0, 0]) if flat else 0.0
        self.q = None if flat or self.leaves else matrix_quaternion(Q)
        self.spins = abs(self.a) > 1e-12

    def middle_at(self, p) -> list:
        r = self.r_of(p)
        return [add(a, mul(r, less(b, a))) for a, b in zip(self.start, self.back.end)]

    def turn(self, p):
        return mul(self.r_of(p), self.a)

    def tilt(self, p) -> tuple | None:
        """The quaternion, of whatever length, of the turn so far in space."""
        if self.q is None:
            return None
        r, side = self.r_of(p), -1.0 if self.q[3] < 0 else 1.0
        return tuple(add(mul(less(1.0, r), one), mul(r, side * c)) for one, c in zip(_UNTURNED, self.q))

    def size(self, p):
        return add(1.0, mul(self.r_of(p), self.k - 1.0))


class _Lead(_Way):
    """How the points of what goes along with another, `node`, go: as that goes back."""

    def __init__(self, node, target, r_of, captured, film):
        super().__init__(node, target, r_of, captured, film)
        self.within, self.leaves = _above(node), self.turned or self.leans
        self.start = self.starts(self.now["translation"])  # (not what the rate gives at 0, which may be another place)

    def middle_at(self, p, cur=None) -> list:
        return super().middle_at(p, self.now["translation"] if cur is None else cur)

    def turn(self, p):
        return mul(-self.r_of(p), self.off(self.now["angle"])) if self.spins else 0.0

    def tilt(self, p) -> None:
        return None

    def size(self, p):
        return self.scale(p, self.now["scale"])[0] / self.now["scale"][0]


def _along(v, node, way, *, goes_itself: bool) -> list[Change]:
    """The changes of what goes back as `way` does: what a play drew as another object, or a member that came into the group
    since."""
    chain, captured = v._vs.builder, v._vs.captured
    within, above = way.within, _above(node)
    inside = above
    while inside is not None and inside is not within:
        inside = _above(inside)
    tilts = way.tilt(1.0) is not None
    if way.leaves or inside is not within or tilts and (above is not None or not goes_itself):
        raise NotImplementedError(f"set(placement=...): {v._real!r} came into the group since the placement was taken, or was "
                                  "drawn as another object, and goes along with the others only where they turn in the "
                                  "picture's plane and stand in one group: take it out, or put it back by itself")

    def goes(p, at) -> list:
        """Where a point goes, in the coordinates of what holds the lead."""
        k = way.size(p)
        away = [mul(k, less(c, s)) for c, s in zip(at, way.start)]
        if tilts:
            away = _dot(matrix(way.tilt(p)), away)
        else:
            (x, y, z), a = away, way.turn(p)
            c, s = (X.cos(a), X.sin(a)) if is_expr(a) else (math.cos(a), math.sin(a))
            away = [less(mul(c, x), mul(s, y)), add(mul(s, x), mul(c, y)), z]
        return [add(m, d) for m, d in zip(way.middle_at(p), away)]

    hand = 1.0
    if above is within:
        def translation(p, cur):
            return tuple(goes(p, cur))
    else:  # what holds it has a place of its own there, a layout its items
        A = [[above.read_world(4 * j + i, captured=captured, frame=within) for j in range(3)] for i in range(3)]
        det = less(mul(A[0][0], A[1][1]), mul(A[0][1], A[1][0]))
        hand = X.where(det < 0.0, -1.0, 1.0)
        here = [node.read_world(12 + i, captured=captured, frame=within) for i in range(3)]

        def translation(p, cur):
            x, y, z = (less(b, a) for a, b in zip(here, goes(p, here)))
            step = (less(mul(A[1][1], x), mul(A[0][1], y)) / det, less(mul(A[0][0], y), mul(A[1][0], x)) / det, z / A[2][2])
            return tuple(add(c, v) for c, v in zip(cur, step))

    out = [Change(node, "translation", translation, chain=chain)]
    if tilts:
        out.append(Change(node, "rotation", lambda p, cur: _after(way.tilt(p), cur), rigid=True, chain=chain))
    elif way.spins:
        out.append(Change(node, "angle", lambda p, cur: (add(cur[0], mul(hand, way.turn(p))),), chain=chain))
    return [*out, Change(node, "scale", lambda p, cur: tuple(mul(c, way.size(p)) for c in cur), chain=chain)]


def _after(a, b) -> tuple:
    """The quaternion of the turn `b` and then `a`."""
    (x, y, z, w), (i, j, k, r) = a, b
    rows = ((w, i, 1), (x, r, 1), (y, k, 1), (z, j, -1)), ((w, j, 1), (y, r, 1), (z, i, 1), (x, k, -1)), \
        ((w, k, 1), (z, r, 1), (x, j, 1), (y, i, -1)), ((w, r, 1), (x, i, -1), (y, j, -1), (z, k, -1))
    out = []
    for row in rows:
        total = 0.0
        for p, q, sign in row:
            total = add(total, mul(sign, mul(p, q)))
        out.append(total)
    return tuple(out)


__all__ = ["Beside", "Drawn", "Pose", "begin", "changes", "check", "give", "place", "record", "taken", "unlike_its_node", "unsettled"]
