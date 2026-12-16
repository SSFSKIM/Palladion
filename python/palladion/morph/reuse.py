"""A `ReplacementTransform`'s source used again after the replacement (C3 V5): refused
by name (`REPLACED_SOURCE_REUSED`), with the one form that draws what Manim draws.

Manim's `ReplacementTransform(s, t)` moves `s`'s own points and style onto a copy of
`t` taken when the play begins (`Transform.begin`'s `align_data`, then `interpolate`),
and its clean-up puts `t` in `s`'s place in the scene. `s` keeps the points and style
it was moved to: a later play that names `s` (morphs it, morphs into it, animates it,
adds it, or reads it as an argument) finds it in `t`'s shape. Here `s` is never changed
(`morphing.py`: the morph is a node of its own), so such a use would draw `s` as made.

A use is judged against the play by the timeline's structure (`Compiler.before`), then,
for two branches of a `Parallel`, by the solve's frames: refused where it begins after
the replacement begins (a later item of a `Sequential`, a later member of a
`Succession`, a branch that starts later); left alone where it begins with the play or
before it (a member of the same lagged group, a branch at the same start: what Manim
does there is the concurrent members' own, AD5's named difference). A use whose order
the build cannot tell (no solver) is refused, naming that. A pure removal (Manim's
`Scene.remove`, an instant that draws nothing) is not a use. A use of a group that
holds `s` is a use of `s`; a group that Manim's clean-up wrote `t` into is the owners'
refusal's (`timeline.owners`), asked before this.

Not refused: a use of what Manim's morph leaves as it was. Both ends as made (no item
before the play changing either), each member of the source the use reaches (all of them
where it names the source or a group holding it) aligned with a member of the target drawn
alike, the same points and paint, numbers the compile knows, neither end repeated nor a
point. Where the compile cannot read one of those, the message names it.

What Manim's `s` holds from then on is `t`'s points and style as they stand when the play
begins, with `s`'s own `z_index` (Manim's interpolation leaves it). Where no item before
the play changes `t`, that is a copy of `t` made before the timeline, which the message
names (with the `z_index` where the two differ); elsewhere it states the property only.
A use that begins while the play runs (a later branch of a `Parallel`) has no form here.
"""

from __future__ import annotations

from palladion.mobject.handle import Mobject
from palladion.mobject.membership import members_now
from palladion.timeline.animation import Animation, Parallel, Sequential, manim_flags
from palladion.timeline.composition import AnimationGroup, Succession

CODE = "REPLACED_SOURCE_REUSED"


def refuse(compiler, r) -> None:
    """Raises `REPLACED_SOURCE_REUSED` at the line of the first item of `compiler`'s
    timeline, in authored order, that uses `r`'s source again after `r` begins."""
    source = r.mobject
    family = _family_ids(source)
    for x in compiler.items:
        if x is r or not isinstance(x, Animation) or _removes_only(x):
            continue
        hit = next(((h, role) for h, role in _named(x) if _family_ids(h) & family), None)
        if hit is None:
            continue
        order = _order(compiler, r, x)
        if order is None:
            continue
        alike, unread = _alike(compiler, r, hit[0])
        if alike:  # Manim's morph leaves what this use reaches as it was: it draws as Manim's
            continue
        raise _error(compiler, r, x, *hit, order, unread)


# -- what an item names --------------------------------------------------------------
def _real(h):
    """A view's handle (`.animate`'s, `.live`'s), else `h`."""
    return h.__dict__.get("_real", h)


def _family_list(h) -> list:
    """`h` and every member it holds now, at any depth, in Manim's order (nothing declared)."""
    out, seen, stack = [], set(), [_real(h)]
    while stack:
        m = stack.pop()
        if id(m) in seen:
            continue
        seen.add(id(m))
        out.append(m)
        stack.extend(reversed(members_now(m)))
    return out


def _family_ids(h) -> set:
    """`_family_list(h)` by id."""
    return {id(m) for m in _family_list(h)}


def _named(x) -> list:
    """`(handle, role)` of each handle item `x` names: a lagged group only what its own
    constructor names (its members are items of their own)."""
    from palladion.timeline.owners import _operands

    if isinstance(x, AnimationGroup):
        g = getattr(x, "group", None)
        out = [(_real(g), "group")] if isinstance(g, Mobject) else []
        return out + [(h, "subject") for h in _operands(x) if h is not g]
    target = getattr(x, "target_mobject", None)
    subjects = {id(_real(m)) for m in x.mobjects if isinstance(m, Mobject)}
    introducer = manim_flags(x)[0]
    out, seen = [], set()
    for h in x._handles():
        if not isinstance(h, Mobject):
            continue
        h = _real(h)
        if id(h) in seen:
            continue
        seen.add(id(h))
        if target is not None and h is _real(target):
            role = "target"
        elif target is not None and h is _real(x.mobject):
            role = "source"
        elif id(h) in subjects:
            role = "added" if introducer and type(x).__name__ == "Add" else "subject"
        else:
            role = "argument"
        out.append((h, role))
    return out


def _removes_only(x) -> bool:
    """Whether `x` draws nothing of what it names: an instant that only takes its subjects
    off (Manim's `Scene.remove`), or a call Manim makes between plays that changes no list
    (`add_updater` and its kin, `scenelist._no_play`: an updater on an object off the scene
    is never called)."""
    from palladion.timeline.scenelist import _no_play

    if _no_play(x):
        return True
    return manim_flags(x) == (False, True) and x.run_time == 0 and not tuple(x.introduces())


# -- order -------------------------------------------------------------------------------
def _path(compiler, item) -> list:
    """`(item, its index in its parent)` from the root down to `item`."""
    out, x = [], item
    while x is not None:
        place = compiler.places[id(x)]
        out.append((x, place.index))
        x = place.parent
    return out[::-1]


def _order(compiler, r, x) -> str | None:
    """How `x` stands against the replacement `r`: "after" (it begins once `r` has
    ended), "during" (it begins while `r` plays), "unordered" (the build cannot tell),
    or None (it begins no later than `r`: before it, or with it in one play)."""
    if compiler.before(x, r):
        return None
    if compiler.before(r, x):
        return "after"
    pr, px = _path(compiler, r), _path(compiler, x)
    k = 0
    while k < min(len(pr), len(px)) and pr[k][0] is px[k][0]:
        k += 1
    if k == len(pr) or k == len(px):
        return None  # one holds the other
    common = pr[k - 1][0]
    if _at_start(px[k - 1:]):
        return None
    if isinstance(common, AnimationGroup) and not isinstance(common, Succession):
        return "during"  # a later member of a Succession inside the lagged group that holds both
    if not isinstance(common, Parallel):
        return "during"
    return _by_frames(compiler, pr[k:], px[k:])


def _at_start(path: list) -> bool:
    """Whether the last item of `path` (from a common ancestor down) begins when the
    ancestor does: no pin on the way, and no earlier item before it in a Sequential or a
    Succession (a lagged group begins every member at its start, as Manim's does)."""
    for (parent, _), (child, index) in zip(path, path[1:]):
        if child._at is not None or child._until is not None:
            return False
        if isinstance(parent, (Sequential, Succession)) and index > 0:
            return False
    return True


def _by_frames(compiler, rp: list, xp: list) -> str | None:
    """Two branches of a `Parallel`, ordered by the solve's start frames of the deepest
    item of each path that has an interval of its own."""
    from palladion.timeline import solve

    def start(path):
        it = next(it for it, _ in reversed(path) if id(it) in compiler.intervals)
        return compiler.solved_frame(it, "start"), compiler.solved_frame(it, "end")

    try:
        (r0, r1), (x0, _) = start(rp), start(xp)
    except solve.NoSolverAnswered:
        raise
    except (solve.SolverMissing, NotImplementedError, StopIteration):
        return "unordered"
    if x0 <= r0:
        return None
    return "after" if x0 >= r1 else "during"


# -- the message ---------------------------------------------------------------------------
def _where(site) -> str:
    return f"{site[0].rsplit('/', 1)[-1]}:{site[1]}" if site and site[1] else "an unknown line"


def _handle(h) -> str:
    from palladion.timeline.owners import made_at

    key = f" {h.key!r}" if getattr(h, "key", None) is not None else ""
    site = made_at(h)
    return f"the {type(h).__name__}{key} made at {_where(site)}" if site else f"the {type(h).__name__}{key}"


def _item(x) -> str:
    if type(x).__name__ == "AnimationBuilder":
        calls = "".join(f".{n}(...)" for n, _, _ in x._calls)
        return f"the .animate{calls} at {_where(x.site)}"
    return f"the {type(x).__name__} at {_where(x.site)}"


_ROLES = {"source": "as its source", "target": "as its target", "subject": "as what it animates",
          "added": "as what it puts on screen", "argument": "as an argument it reads", "group": "as its group"}


def _z(h):
    """The one number `z_index` holds over `h`'s family's nodes, else None."""
    from palladion.mobject.handle import family_nodes

    values = [n.base("z_index") for n in family_nodes([h], "ReplacementTransform")]
    if not values or not all(isinstance(v, (int, float)) and not isinstance(v, bool) for v in values):
        return None
    return float(values[0]) if len(set(values)) == 1 else None


def _touched_before(compiler, r, h):
    """The first item, in authored order, that may begin before `r` begins and animates,
    edits or restyles `h` or a member of it (as its subject, a morph's source or its
    group), else None: where there is none, `h` stands as made when `r` begins. Being a
    morph's target, read as an argument, put on screen by `Add` or taken off by a removal
    changes nothing; an updater attached to it may; so may a morph of it, but for
    `TransformFromCopy`, which morphs a copy of its source."""
    from .kin import TransformFromCopy

    family = _family_ids(h)
    for x in compiler.items:
        if x is r or not isinstance(x, Animation) or compiler.before(r, x):
            continue
        if manim_flags(x) == (False, True) and x.run_time == 0 and not tuple(x.introduces()):
            continue
        changes = ("subject", "group") if isinstance(x, TransformFromCopy) else ("subject", "source", "group")
        if any(role in changes and _family_ids(m) & family for m, role in _named(x)):
            return x
    return None


_DRAW = ("fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width")


def _numbers(v):
    """`v`'s components as floats, else None (an expression, or a value taken at a start)."""
    comps = (v,) if isinstance(v, (int, float)) else v
    try:
        comps = tuple(comps)
    except TypeError:
        return None
    if not all(isinstance(c, (int, float)) and not isinstance(c, bool) for c in comps):
        return None
    return tuple(float(c) for c in comps)


def _own(m):
    """`m`'s own points in the scene and the numbers of its paint and node opacity; or, where
    one is not a number the compile knows, the words naming it."""
    import numpy as np

    names = (*_DRAW, "opacity")
    try:
        node = m.node
        paint = [_numbers(node.base(p)) for p in names]
        pts = np.asarray(m.points)
    except Exception:  # noqa: BLE001  a value the compile cannot read now (a layout, a provider)
        return f"the points or paint of {_handle(m)}"
    bad = next((p for p, v in zip(names, paint, strict=True) if v is None), None)
    if bad is not None:
        return f"the {bad} of {_handle(m)}"
    if pts.dtype == object:
        return f"the points of {_handle(m)}"
    return pts, paint


def _alike(compiler, r, h) -> tuple[bool, str | None]:
    """Whether Manim's morph `r` leaves what the use's handle `h` reaches of the source as it
    was: both ends as made (no item before `r` changes either), and each member of the
    source that `h` reaches (all of them where `h` is the source or holds it, else `h`'s
    family) aligned with a member of the target drawn alike (the same points and paint),
    none of them repeated or a point on either side (Manim's padding adds or collapses a
    member). Else False, and, where nothing compared differs but the compile cannot read
    something it needs, the words naming it."""
    import numpy as np

    if _touched_before(compiler, r, r.target_mobject) is not None:
        return False, None  # the remedy names the change
    s = r.mobject
    reached = _family_ids(s) if id(_real(s)) in _family_ids(h) else _family_ids(h)
    try:
        pairs = r._families()
    except Exception:  # noqa: BLE001  what the morph refuses is its own refusal, asked at its line
        return False, f"the alignment of {_handle(s)} with {_handle(r.target_mobject)}"
    unread = None
    for a, b in pairs:
        if a.handle is not None and id(a.handle) not in reached:
            continue
        if a.handle is None or a.faded or a.point or b.handle is None or b.faded or b.point:
            return False, None
        got, want = _own(a.handle), _own(b.handle)
        if isinstance(got, str) or isinstance(want, str):
            unread = unread or (got if isinstance(got, str) else want)
            continue
        (pa, ca), (pb, cb) = got, want
        if ca != cb or pa.shape != pb.shape or not np.array_equal(pa, pb):
            return False, None
    x = _touched_before(compiler, r, s)
    if x is not None:  # alike as made, and changed before the play
        return False, f"{_item(x)} changes {_handle(s)} before that play"
    return unread is None, unread


def _error(compiler, r, x, h, role: str, order: str, unread: str | None):
    from palladion.ir.diagnostics import DiagnosticError

    s, t = r.mobject, r.target_mobject
    S, T, R = _handle(s), _handle(t), _item(r)
    if h is s:
        used = S
    elif id(s) in _family_ids(h):
        used = f"{_handle(h)}, which holds {S},"
    elif id(h) in _family_ids(s):
        used = f"{_handle(h)}, a member of {S},"
    else:  # the two share a member
        shared = _family_ids(h) & _family_ids(s)
        m = next(m for m in _family_list(h) if id(m) in shared)
        used = f"{_handle(h)}, which holds {_handle(m)}, a member of {S},"
    when = {"after": "after that play", "during": "while that play runs",
            "unordered": "in a branch this build cannot order against that play without the build's solve"}[order]
    facts = (f"{R} replaces {S} with {T}, and {_item(x)} uses {used} {when}, {_ROLES[role]}. Manim's "
             f"ReplacementTransform turns its source's own points and style into {T}'s and leaves them so, so from "
             f"that play on Manim draws {S} in the shape of {T}; this build would draw it as made.")
    if unread is not None:
        facts += f" This build cannot tell whether the two are drawn alike when that play begins: {unread}."
    if order == "unordered":
        return DiagnosticError(CODE, f"{facts} Build with the solver (set PALLADION_PLD_IR to a pld-ir), which orders "
                               "the two branches, and apply what it then says.", *x.site)
    if order == "during":
        return DiagnosticError(CODE, f"{facts} No form of this builds yet: Manim's {S} is moved by this use and by "
                               "that play's morph in the same frames, which this build does not draw.", *x.site)
    zs, zt = _z(s), _z(t)
    z = (f", with its z_index set to {zs:g} ({S}'s own, which Manim's morph leaves as it was)"
         if zs is not None and zt is not None and zs != zt else "")
    changed = _touched_before(compiler, r, t)
    if changed is not None:  # the target may not stand as made: the property, no concrete copy
        remedy = (f"In place of {S}, in this use and every later one, use a copy of {T} as it stands when {R} "
                  f"begins{z} ({_item(changed)} changes {T} before then).")
    else:
        remedy = (f"Make a copy of {T} with .copy() before the timeline{z}, and give the copy in place of {S} in this "
                  "use and every later one.")
    return DiagnosticError(CODE, f"{facts} {remedy}", *x.site)


__all__ = ["CODE", "refuse"]
