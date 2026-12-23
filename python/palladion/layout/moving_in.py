"""`mob.animate.place_in(area)`: what `area.place(mob)` does at rest, as a motion.

The fit is `fitting.place`'s own, made on a copy of the object as it stands at the author's line, so
the size, the side, the area's type scale, the warnings and the refusals are the same. A motion then
takes the object there by one scale and one move, read against where the object is when it starts;
what no scale and move of the whole makes (a text on other lines, a container's items set out anew)
is refused by name. So is a motion whose object is, when it starts, no longer the one that was
fitted, only moved and scaled: a part changed after the line (`check`), or an updater may have moved
or sized one (`check_updaters`)."""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.animate import PLACED_AGAIN
from palladion.mobject.copying import shadowing
from palladion.mobject.frame import add, linear_of, matmul3
from palladion.mobject.membership import scene_affine, scene_linear
from palladion.mobject.typeset import Typeset
from palladion.mobject.values import is_expr

from . import fitting
from .areas import Area
from .breaking import TOUCH
from .containers import _Container
from .ink import pieces

_NEAR = 1e-6
_MARKS = "_area_scale", "_area_fit"


class Placed:
    """Where a call takes an object: the world scale and place of the first of its nodes that stands still
    by itself (`index` in its family), and what each member then knows of its fit (`_MARKS`). `stood`: the
    room of each of its parts at the author's line, `where`, the area, and `since`, the plays before that line."""

    def __init__(self, index: int, size: float, at, marks: list, stood: list, where: str, since: int):
        self.index, self.size, self.at, self.marks, self.stood, self.where = index, size, at, marks, stood, where
        self.since = since

    def settle(self, state, real) -> None:
        """Gives the script's state of the object, after the play, what a placement at rest leaves."""
        for h, marks in zip(real.get_family(), self.marks):
            now = state.state(h).__dict__
            for name in _MARKS:
                now.pop(name, None)
            now.update(marks)


def _world(h) -> tuple[float, np.ndarray] | None:
    """How long a unit along `h`'s own first axis is drawn, and where its origin is; None where either
    follows a value or it is drawn at no size."""
    node = h.node
    if any(is_expr(v) for name in ("translation", "scale", "angle", "rotation") for v in _each(node.base(name))):
        return None
    M, above = linear_of(node), scene_linear(h)
    M = np.asarray(M if above is None else matmul3(above, M))
    t, world = list(node.base("translation")), scene_affine(h)
    if world is not None:
        A, b = world
        t = [b[i] + sum(A[i, k] * t[k] for k in range(3)) for i in range(3)]
    if M.dtype == object and any(is_expr(v) for v in M.flat) or any(is_expr(v) for v in t):
        return None
    M = M.astype(float)
    size = float(np.hypot(M[0, 0], M[1, 0]))
    return (size, np.array(t, dtype=float)) if size > 0 else None


def _themselves(real, family) -> list:
    """The family of a copy, but for each member that an owner outside `real` draws (an item of a layout) that
    member as the script has it: its copy is on its own, drawn from another origin."""
    from palladion.mobject import plain_reads
    from palladion.mobject.membership import owner_of

    state, mine = plain_reads.HOOK[0], real.get_family()
    held = {id(h) for h in mine}
    out = []
    for h, copy in zip(mine, family, strict=True):
        top = h
        while (owner := owner_of(top)) is not None and id(owner) in held:
            top = owner
        out.append(copy if owner is None else h if state is None else state.state(h))
    return out


def _each(v):
    return v if isinstance(v, tuple) else (v,)


def _boxes(parts) -> list:
    out = []
    for h in parts:
        try:
            out.append(fitting._box(h))
        except (DiagnosticError, NotImplementedError, TypeError, ValueError):  # its edges follow a value: carried with the rest
            out.append(None)
    return out


def _drawn(copy) -> list:
    """Of a container what it holds: its own box is the area's width, which nothing draws."""
    return [p for p in pieces(copy) if not isinstance(p, _Container)]


def _rooms(parts) -> list:
    """The box of each part, of a number that changes that of its widest value; None where it is not known."""
    out = _boxes(parts)
    for i, h in enumerate(parts):
        if fitting._is_live(h):
            out[i] = None if h.value_range is None else fitting._kept_room(h)
    return out


def check(state, item, by=None) -> None:
    """Refuses a motion into an area whose object is, when it starts, not the one its size and place were
    worked out from, moved and scaled as one: as the leaves of the play `state` has carried out left it
    (`by`: one of the others, that may have changed it)."""
    from palladion.mobject.plain_reads import Off

    placed, real = vars(item)["_placed_in"][0], item.mobjects[0]
    with Off():
        copy = state.standing(real)
        now = None if copy is None else _rooms(_drawn(copy))
    if now is not None and len(now) == len(placed.stood) and _whole(placed.stood, now) is not None:
        return
    refuse_changed(item, by, known=now is not None)


def check_updaters(state, leaf, order) -> None:
    """Refuses the same where an updater runs between that line and the start of the motion, and says where a part
    of it is, or how large."""
    from palladion.mobject.plain_reads import Off
    from palladion.timeline.script_state import _where

    item = leaf.item
    placed, real = vars(item)["_placed_in"][0], item.mobjects[0]
    with Off():
        got = state.moved_by(real, state.updated_since(real, placed.since, leaf, order))
    if got is not None:
        what = "moves or sizes" if got[-1] else "may move or size"
        raise ValueError(
            f"place_in({fitting.label(real)}) at {_where(item.site)}: its size and place in {placed.where} were worked out "
            f"from how its parts stood at that line, and {_attached(got)} runs before it starts and {what} "
            f"{fitting.label(got[0])}, so it could end outside. {_PLACE_FIRST}")


_PLACE_FIRST = ("Place it first and attach the updater after it: `scene.play(mob.animate.place_in(area))`, then "
                "`scene.play(AddUpdater(part, fn))`")


def _attached(got) -> str:
    """An updater, and the line that attached it (`ScriptState.moved_by`'s)."""
    from palladion.animation.updaters import _updater_name
    from palladion.timeline.script_state import _where

    return f"{_updater_name(got[1])}, attached at {_where(got[2])},"


def refuse_changed(item, by, *, known: bool) -> None:
    from palladion.timeline.script_state import _where, _written

    placed = vars(item)["_placed_in"][0]
    since = "" if by is None else f" (the {_written(by)} at {_where(by.site)} comes first or beside it)"
    how = "they do not stand so when it starts" if known else "how they stand when it starts is not known here"
    raise ValueError(
        f"place_in({fitting.label(item.mobjects[0])}) at {_where(item.site)}: its size and place in {placed.where} were worked "
        f"out from how its parts stood at that line, and {how}{since}, so it could end outside. Play the change of a part "
        "first, in a play of its own, and write the `place_in` after it: `scene.play(change)`, then "
        "`scene.play(mob.animate.place_in(area))`")


def check_timeline(scene) -> None:
    """The same of a declared `scene.timeline`, which no play has carried out."""
    from palladion.timeline.script_state import ScriptState

    stack = [scene._timeline]
    while stack:
        item = stack.pop()
        if vars(item).get("_placed_in"):
            ScriptState(scene).played(scene._timeline)
            return
        stack += [*getattr(item, "items", ()), *getattr(item, "animations", ())]


def _settle(real, before: list, area, align, breaks) -> Placed:
    """Places a copy as it stands now, after the chain's calls so far, and tells the motion there."""
    copy, since = _as_it_stands(real, area)
    family, drawn = copy.get_family(), _drawn(copy)
    then, stood = _boxes(drawn), _rooms(drawn)
    still = [(i, w) for i, h in enumerate(_themselves(real, family)) if h.node is not None and h._carries()
             and (w := _world(h)) is not None]
    for name, args, kwargs in before:
        getattr(copy, name)(*args, **kwargs)
    chained = _boxes(drawn)
    fitting.place(area, copy, align, breaks)
    if (misfit := copy.__dict__.get("_area_misfit")) is not None:
        raise fitting.misfit_error([misfit], _smaller(copy, area, misfit))
    if not still:
        raise ValueError(f"place_in({fitting.label(real)}): every part of it follows a value, so there is nothing its "
                         "size can be told by: animate the value, or place in the area what stands still")
    index, (size, at) = still[0]
    now = _boxes(drawn)
    _inside(real, copy, area, drawn, now)
    _whole(chained, now) or _refuse(real, area)
    if (whole := _whole(then, now)) is None:
        raise NotImplementedError(f"`.animate.place_in` of {real!r} after a stretch in the same chain: write the stretch as an "
                                  "animation of its own before this one")
    k, b = whole
    return Placed(index, k * size, k * at[:2] + b, [{k: h.__dict__[k] for k in _MARKS if k in h.__dict__} for h in family],
                  stood, area._label(), since)


def _as_it_stands(real, area) -> tuple:
    """A copy of `real` as the script's line finds it, to be measured, and how many plays are before that line."""
    from palladion.mobject import plain_reads

    state, got = plain_reads.HOOK[0], None
    if state is not None and state.plays:
        with plain_reads.Off():
            if state.has_updaters(real):
                got = state.moved_by(real, state.updated_since(real, 0))
                if got is None and (copy := state.standing(real)) is not None:
                    return copy, state.plays  # they have only painted it
    try:
        with shadowing():
            return real.copy(), 0 if state is None else state.plays
    except DiagnosticError as e:
        if got is None or e.code != "PLAY_READ_UNKNOWN":
            raise
        raise ValueError(
            f"place_in({fitting.label(real)}): its size and place in {area._label()} go by how its parts stand at this line, "
            f"which is not known here: {_attached(got)} {'has' if got[-1] else 'may have'} moved or sized "
            f"{fitting.label(got[0])} in a play before it. {_PLACE_FIRST}") from None


def _inside(real, copy, area, drawn, now) -> None:
    """Refuses a part that ends outside: a layout gives as its size the room of its items, which one that a
    play has enlarged or moved leaves."""
    from palladion.mobject.membership import members_now

    edges = np.array([area.x0, area.y0, area.x1, area.y1])
    past = [(max(*(edges[:2] - b[:2]), *(b[2:] - edges[2:])) - TOUCH * fitting._em(h), i)  # letters pass their line a little
            for i, (h, b) in enumerate(zip(drawn, now)) if b is not None]
    over, i = max(past, default=(0., 0))
    if over <= fitting._SLACK or not any(isinstance(h, _Container) for h in copy.get_family()):
        return
    items = "*mob" if isinstance(copy, _Container) or len(members_now(copy)) > 1 else "*mob[0]"
    raise ValueError(f"place_in({fitting.label(real)}): {fitting.label(drawn[i])} in it would end {over:.2f} past {area._label()}: a "
                     "play has enlarged or moved it out of the room its layout keeps for it. Take the items as they stand, "
                     f"`P.Group({items}).animate.place_in(area)`, or put it back first")


def _smaller(copy, area, misfit) -> list:
    """What to write for a drawing that is to go there though its type is then smaller than an area sets it."""
    if misfit.needs is not None or isinstance(copy, (Typeset, _Container)):
        return []
    x0, y0, x1, y1 = fitting._kept_room(copy)
    k = copy.__dict__.get("_area_scale", 1.) * min(area.width / (x1 - x0), area.height / (y1 - y0))
    return [f"  To take it there all the same, with its type smaller: `{area._call().format(math.floor(k * 100) / 100)}`."]


def _whole(then, now) -> tuple[float, np.ndarray] | None:
    """The one scale and move that take every part from where it was to where it is; None where none does."""
    both = [(p, q) for p, q in zip(then, now) if p is not None and q is not None]
    if not both:
        return 1., np.zeros(2)
    p, q = (np.concatenate([np.min([x[i][:2] for x in both], axis=0), np.max([x[i][2:] for x in both], axis=0)]) for i in (0, 1))
    size, new = p[2:] - p[:2], q[2:] - q[:2]
    wide = int(size[1] > size[0])
    k = float(new[wide] / size[wide]) if size[wide] > 0 else 1.
    b = q[:2] - k * p[:2]
    if all(np.all(np.abs(x * k + [*b, *b] - y) <= _NEAR * max(1., np.abs(y).max())) for x, y in both):
        return k, b
    return None


def _refuse(real, area) -> None:
    what, where = fitting.label(real), area._label()
    if isinstance(real, Typeset):
        change = "ReplacementTransform" if getattr(real, "text", None) else "TransformMatchingTex"
        raise ValueError(f"place_in({what}): in {where} it stands on other lines, and type does not break again in "
                         f"motion: place a new one there and change to it, `new = area.place(...)`, "
                         f"`scene.play(P.{change}(old, new))`; or give it the same lines in both places")
    raise ValueError(f"place_in({what}): {where} sets its parts out anew, and a motion takes it whole: as it stands, "
                     "`P.Group(mob).animate.place_in(area)`; or place a new one there and change to it, `new = "
                     "area.place(...)`, `scene.play(P.ReplacementTransform(old, new))`")


def record(view, area, align, breaks) -> None:
    """`.animate.place_in(...)` on the view of an object."""
    real, chain = view._real, view._vs.builder
    if not isinstance(area, Area):
        raise TypeError(f"place_in({area!r}): an area, as `page.area(\"math\")` or `P.Area(x0, y0, x1, y1)`; to a point or "
                        "an object it is `move_to`")
    if view._vs.turning or any(m._turned for m in view._carriers()):
        raise NotImplementedError(f"`.animate.place_in` of {real!r} after a turn in the same chain: write the turn as an "
                                  "animation of its own before this one")
    again, placed = PLACED_AGAIN.get(), chain.__dict__.setdefault("_placed_in", [])
    now = again[len(placed)] if len(placed) < len(again) else _settle(real, chain._calls, area, align, breaks)
    placed.append(now)
    ref = view._vs.view(real.get_family()[now.index])
    # Where that node is as the animation starts, and then after the chain's edits before this one.
    node, held = ref._real.node, view._vs.captured
    size = X.sqrt(node.read_world(0, captured=held) ** 2 + node.read_world(1, captured=held) ** 2)
    at = [node.read_world(12 + i, captured=held) for i in range(3)]
    for op in ref._ops:
        if op[0] == "shift":
            at = [add(at[i], op[1][i]) for i in range(3)]
        else:
            L, about = op[1], op[2]
            at = [add(about[i], L[i, i] * add(at[i], -about[i])) for i in range(3)]
            size = size * X.lift(L[0, 0])
    f = X.where(X.eq(size, 0.), 1., now.size / X.where(X.eq(size, 0.), 1., size))  # as `rescale_to_fit` has it
    L = np.diag(np.array([f, f, f], dtype=object))
    for m in view._carriers():
        m._affine_own(*m._affine_in(lambda points: points, L, at))
    view.shift([add(float(now.at[i]), -at[i]) for i in range(2)] + [0.])


__all__ = ["check", "check_timeline", "record", "refuse_changed"]
