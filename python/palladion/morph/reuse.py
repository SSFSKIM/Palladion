"""A `ReplacementTransform`'s source used again after the replacement (C3 V5): refused
by name (`REPLACED_SOURCE_REUSED`) unless Manim's morph provably leaves the source as it
was, with the one form that draws what Manim draws where that form is proved.

Manim's `ReplacementTransform(s, t)` aligns `s`'s family with a copy of `t` taken when the
play begins (`Transform.begin`'s `align_data`: a member with points facing a group is pushed
into a member of itself, the shorter side is padded with faded copies, curves are
subdivided), moves `s`'s points and style onto the copy's (`interpolate`, exact at the
terminal alpha 1), and its clean-up puts `t` in `s`'s place (`Scene.replace`, which swaps
`s` alone). `s` keeps what it was moved to. Here `s` is never changed (`morphing.py`: the
morph is a node of its own), so anything that draws or reads `s` after the play would see
it as made. A use is any of:

- an item that may begin after the play begins and names `s`, a member of it or a group
  holding one, in any role (a morph's source or target, an animated subject, an
  introducer, a group, an argument it reads); an updater call (Manim never calls it on an
  object off the scene) and a pure removal (it draws nothing) are not uses;
- `s`, or a member of it, still on Manim's lists after the play's clean-up through an
  entry other than `s` (listed on its own, held by another group, or `s` listed twice, as
  the foreground does), as the scene-list model plays the timeline (`Compiler.on_lists`);
  where the model cannot say and something put a member on the lists apart from `s`, that
  read is refused;
- a live or captured read of a node of `s`'s family that an expression evaluates at a
  frame after the play (an `always` placement, a `.live` value captured for a later clip).

The last two are uses only where a frame follows the play's clean-up. Nothing is judged
past the point where the scene-list model stops because Manim raises (C3's ruling): Manim
renders no picture there to differ from.

A use is admitted only where the morph is an identity for what it reaches: the two
families have one shape (no push, no padding: Manim's alignment changes nothing), neither
end was aligned by an earlier morph (Manim keeps an alignment; `TransformFromCopy`'s
source is a copy), and each pair the use reaches (every one, for every handle of the use
that reaches the source) has the same points, and the same paint, placement and value of
every property a clip writes on either end when the play begins (`Compiler.held`, a node
no clip writes giving its base), unless that pair's terminal alpha (`get_sub_alpha` at 1,
lag and reversal included) is proved 0 and the alignment leaves its source's own points as
they are. What the build cannot prove is named in the refusal.

The remedy is a copy of the target made before the timeline, given in place of the
source, only where Manim leaves the source drawn as the target was when the play began
(every pair's terminal alpha 1, neither end aligned before), the use names the source
itself and nothing changes the target before the play; elsewhere no form builds yet.
"""

from __future__ import annotations

from dataclasses import dataclass

from palladion.mobject.handle import Mobject
from palladion.mobject.membership import members_now
from palladion.timeline.animation import Animation, Parallel, Sequential, manim_flags
from palladion.timeline.composition import AnimationGroup, Succession

CODE = "REPLACED_SOURCE_REUSED"


@dataclass(frozen=True)
class _Why:
    """Why a use is not admitted: `differs` (Manim's source is drawn otherwise than as
    made) or what the build cannot prove (`text`)."""

    differs: bool
    text: str | None = None


def refuse(compiler, r) -> None:
    """At `r`'s plan: raises `REPLACED_SOURCE_REUSED` at the first item of the timeline, in
    authored order, that uses `r`'s source after `r` begins, unless the morph provably
    leaves what it reaches as it was. What only the written clips can prove is kept for
    `check`."""
    kept = r.__dict__["_reuse_kept"] = []
    for x, h, role, order in _uses(compiler, r):
        if _past_raise(compiler, r) or _past_raise(compiler, x):
            continue  # Manim raises before this use's play: no picture of Manim's there to differ from
        if order in ("during", "unordered"):
            raise _error(compiler, r, x, h, role, order, None)
        why = _identity(compiler, r, h, held=False, use=x)
        if why is not None:
            raise _error(compiler, r, x, h, role, order, why)
        kept.append((x, h, role, order))


def check(compiler, r) -> None:
    """At `r`'s check, every clip written: the uses `refuse` kept, read with the values the
    clips leave when the play begins; then `r`'s source on Manim's lists after its clean-up,
    and the live reads of it at later frames."""
    if "_reuse_kept" not in r.__dict__:
        return  # no plan of this compile began it
    for x, h, role, order in r.__dict__["_reuse_kept"]:
        why = _identity(compiler, r, h, held=True, use=x)
        if why is not None:
            raise _error(compiler, r, x, h, role, order, why)
    play = _play(compiler, r)
    if _past_raise(compiler, play, cleanup=True):
        return  # Manim raises at or before that play's clean-up: it draws nothing after it
    if not _observed_after(compiler, play):
        return  # no frame follows the clean-up: nothing draws or reads the source there
    for h, entry in _listed_after(compiler, r, play):
        why = _identity(compiler, r, h, held=True, use="listed") if entry is not None else None
        if entry is None or why is not None:
            raise _listed_error(compiler, r, h, why, entry)
    for node, read, x in _live_reads(compiler, r, play):
        h = _handle_of(r, read.node)
        why = _identity(compiler, r, h, held=True, use=read)
        if why is not None:
            raise _read_error(compiler, r, h, node, read, x, why)


def _past_raise(compiler, item, cleanup: bool = False) -> bool:
    """Whether `item` is past the point where Manim raises (an empty group played, a replace
    that finds no source), as the owners' table's run of the scene-list model met it
    (`Owners.stopped`, a `scenelist.ManimRaises` with its event; the table is made before any
    plan): in a later root child than the raising play's, or in that root child where Manim
    raises as it begins, or (`cleanup`, for a play's clean-up) where it raises at all. Manim
    renders nothing from its raise on, so no picture of it there exists to differ from."""
    from palladion.timeline import scenelist as SL

    stopped = getattr(compiler.__dict__.get("_owners"), "stopped", None)
    event = getattr(stopped, "event", None)
    raising = getattr(getattr(event, "play", None), "item", None)
    if not isinstance(stopped, SL.ManimRaises) or raising is None:
        return False
    k = compiler._child_index(compiler.root_child(raising), "the play where Manim raises")
    i = compiler._child_index(compiler.root_child(item), "a use")
    return i > k or (i == k and (cleanup or event.kind == "begin"))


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


def _uses(compiler, r):
    """`(item, handle, role, order)` for every handle of each item that reaches `r`'s source
    or a member of it (an item naming several gives each), in authored order, whose order
    against `r` is not "before or with it"."""
    family = _family_ids(r.mobject)
    for x in compiler.items:
        if x is r or not isinstance(x, Animation) or _removes_only(x):
            continue
        hits = [(h, role) for h, role in _named(x) if _family_ids(h) & family]
        order = _order(compiler, r, x) if hits else None
        if order is not None:
            for h, role in hits:
                yield x, h, role, order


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


def _play(compiler, r):
    """The item whose clean-up is `r`'s: `r`, or the outermost lagged group that holds it
    (Manim cleans a group's members up at the group's end)."""
    x, out = r, r
    while True:
        parent = compiler.places[id(x)].parent
        if not isinstance(parent, AnimationGroup):
            return out
        x = out = parent


def _observed_after(compiler, play) -> bool:
    """Whether a frame follows `play`'s clean-up. On the default clock, by the solved frames:
    the timeline ends after the play does. Where they cannot say (Manim's frame clock, or no
    frame proved), an item that may run past it (a later one, or a branch beside it that ends
    later) with a duration, or with an elastic one, which counts as reaching past it."""
    from palladion.timeline import solve

    if not compiler._manim_clock():
        try:
            return compiler.solved_frame(compiler.root_item, "end") > compiler.solved_frame(play, "end")
        except solve.NoSolverAnswered:
            raise
        except (solve.SolverMissing, ValueError, KeyError):
            pass
    for x in compiler.items:
        if x is play or not isinstance(x, Animation) or isinstance(x, AnimationGroup):
            continue
        if ((x.run_time or 0) > 0 or x.length[0] == "elastic") and _past(compiler, play, x, "end"):
            return True
    return False


def _root_child(compiler, item):
    """Under Manim's frame clock, the play `item` belongs to: the child of the timeline's
    root `Sequential` that holds it (`item` itself where it is one), else the root."""
    path = [item]
    while (parent := compiler.places[id(path[-1])].parent) is not None:
        path.append(parent)
    root = path[-1]
    return path[-2] if isinstance(root, Sequential) and len(path) > 1 else root


def _past(compiler, play, x, at: str) -> bool:
    """Whether item `x`'s `at` ("start": at or after; "end": after) falls past `play`'s
    clean-up: `x` begins once the play has ended; a branch beside it, by the solved frames
    (under Manim's frame clock a branch of the same play ends with it, as Manim cleans a play
    up at its end); where neither can say, it counts (the use is then refused)."""
    from palladion.timeline import solve

    if x is play or compiler._holds(play, x) or compiler._holds(x, play) or compiler.before(x, play):
        return False
    if compiler.before(play, x):
        return True
    if compiler._manim_clock():
        return _root_child(compiler, x) is not _root_child(compiler, play)
    try:
        end = compiler.solved_frame(play, "end")
        return compiler.solved_frame(x, at) >= end if at == "start" else compiler.solved_frame(x, at) > end
    except solve.NoSolverAnswered:
        raise
    except (solve.SolverMissing, NotImplementedError, ValueError, KeyError):
        return True


# -- the identity ---------------------------------------------------------------------------
_DRAW = ("fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width", "opacity")
_NOT_DRAWN = frozenset({"visible", "z_index", "paint_rank"})  # presence and order: Manim's morph leaves them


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


def _shape(a, b) -> str | None:
    """Where Manim's `align_data` changes two families (`family.tree`s): "push" (a member
    with points faces one without), "pad" (member counts differ), else None."""
    if a.points != b.points:
        return "push"
    if len(a.kids) != len(b.kids):
        return "pad"
    for x, y in zip(a.kids, b.kids, strict=True):
        got = _shape(x, y)
        if got is not None:
            return got
    return None


def _leaf(m):
    """The member with points a chain of one-member groups ends in (`m` itself where it has
    points and no members), else None."""
    while not m.points and len(m.kids) == 1:
        m = m.kids[0]
    return m if m.points and not m.kids else None


def _push_text(r) -> str:
    return (f"Manim's alignment moves the own points of a member of {_handle(r.mobject)} or "
            f"{_handle(r.target_mobject)} into a new member of it (one end draws points where the other is a group), "
            "which this build does not draw")


def _kept_paint(h) -> tuple:
    """The paint a handle keeps in Python and no clip writes (its background stroke, its
    sheen), which Manim's morph interpolates with the rest."""
    import numpy as np

    bg = getattr(h, "_background", None)
    return (tuple(sorted((k, repr(v)) for k, v in bg.items())) if isinstance(bg, dict) else None,
            repr(h.get_sheen_factor()) if hasattr(h, "get_sheen_factor") else None,
            repr(np.asarray(getattr(h, "sheen_direction", ())).tolist()))


def _updated(compiler, s):
    """A member of `s`'s family that an updater moves (an expression it states, a step clip,
    or an updater item that names it), else None: Manim's push copies a member with its
    updaters, and its update then runs them on the copy as well."""
    from palladion.timeline.presence import _stated_exprs
    from palladion.timeline.scenelist import _no_play

    family = _family_list(s)
    ids = {id(m) for m in family}
    for m in family:
        node = getattr(m, "node", None)
        if node is not None and (_stated_exprs(node) or any(c.kind == "step" for c in node.clips())):
            return m
    for x in compiler.items:
        if isinstance(x, Animation) and _no_play(x):
            for h, _ in _named(x):
                if _family_ids(h) & ids:
                    return h
    return None


_BOX = ("anchor_box", "points_box")  # a read of the family's points (its centre, size, edges)


def _pushed(compiler, r, a, b, use, held: bool) -> _Why | None:
    """A push (`align_data`'s `push_self_into_submobjects`: a member with points facing a
    group gives its points to a new member of its own) that pairs member `a` of the source
    with member `b` of the target through one-member groups. Manim's new member takes `b`'s
    points and paint, so the picture stands where the two are exactly equal when the play
    begins; but the pushed member keeps no points of its own, its family has one member more,
    a container's own paint moves toward the other end's, and the copy carries its updaters.
    So it is admitted only with no updater on the source's family, and for a use that reads
    the family's points alone: a fade-out (of the source, a group holding it or a member of
    it), its drawing (as the group that replaces it holds it) or a read of its box."""
    import numpy as np

    push = _push_text(r)
    owned = _owned(a, b)
    if owned is not None:
        return owned
    moved = _updated(compiler, r.mobject)
    if moved is not None:
        return _Why(False, f"{push}, and {_handle(moved)} carries an updater, which Manim's push copies into that new "
                    "member, so Manim's update runs it there too")
    got = _points(a, b)
    if isinstance(got, _Why):
        return got
    pa, pb = got
    touched = not held and (_touched_before(compiler, r, r.mobject) is not None
                            or _touched_before(compiler, r, r.target_mobject) is not None)
    if touched:
        return None  # the check reads the values the clips leave
    unlike = pa.shape != pb.shape or not np.array_equal(pa, pb) or _unlike(compiler, r, a, b, held)
    if unlike is True:
        return _Why(True) if _all_one(r) else _Why(False, push)
    if not (use == "listed" or type(use).__name__ == "FadeOut" or getattr(use, "channel", None) in _BOX):
        # refused whatever the values are
        return _Why(False, f"{push}, and this use may read the points, members or paint that the push changes "
                    "(only drawing it, a fade-out or a read of its box is proved alike)")
    if unlike:
        return _Why(False, f"{push}, and {_unread(unlike, ' when that play begins')}")
    return None


def _aligned_before(compiler, r):
    """`(item, handle)` of the first item that may begin before `r` ends and aligns a member
    of `r`'s source or target with another family (Manim keeps that alignment): a morph's
    source, `TransformFromCopy`'s target (it morphs its target from a copy of its source),
    `TransformMatchingShapes`' source and `FadeTransformPieces`' source; else None."""
    from .fade import FadeTransform, FadeTransformPieces
    from .kin import TransformFromCopy
    from .matching import TransformMatchingShapes
    from .morphing import Morphing

    ends = _family_ids(r.mobject) | _family_ids(r.target_mobject)
    for x in compiler.items:
        if x is r or not isinstance(x, Animation) or compiler.before(r, x):
            continue
        if isinstance(x, TransformFromCopy):
            roles = ("target",)
        elif isinstance(x, (Morphing, TransformMatchingShapes, FadeTransformPieces)):
            roles = ("source",)
        else:
            continue
        if isinstance(x, FadeTransform) and not isinstance(x, FadeTransformPieces):
            continue  # restores its source at its clean-up (`Mobject.restore`): no alignment kept
        for h, role in _named(x):
            if role in roles and _family_ids(h) & ends:
                return x, h
    return None


def _count(r) -> int | None:
    """How many aligned pairs `r`'s morph has (Manim's `get_sub_alpha` count), else None."""
    try:
        return len(r._families())
    except ValueError:
        return None


def _alphas(r, n: int | None) -> list:
    """The terminal alpha of each of `r`'s `n` aligned pairs: Manim's finish interpolates at 1,
    and pair `i` takes `get_sub_alpha(1, i, n)`, which a lag puts past the rate function's
    end for every pair but the last, unclipped, and a reversed rate reads from the other end
    (`ManimAnimation.alpha`); each None where it is not a number this build knows."""
    from numbers import Real

    if n is None:
        return [None]
    out = []
    for i in range(n):
        try:
            v = r._progress(1.0, i, n)
        except Exception:  # noqa: BLE001  a rate reading a tracker or the time
            v = None
        out.append(float(v) if isinstance(v, Real) and not isinstance(v, bool) else None)
    return out


def _all_one(r) -> bool:
    """Whether every pair of `r`'s morph ends at alpha 1 (where Manim copies the aligned
    target's points and style exactly)."""
    return all(a == 1.0 for a in _alphas(r, _count(r)))


def _owner_node(node):
    """The node with one of its own that draws `node` (an owner: a text, a card, axes), else None."""
    from palladion.mobject.membership import _is_root

    p = node.parent
    if p is None or _is_root(p) or p.type_name in ("Morphs", "MorphPoints"):
        return None
    return p


_PLACE = ("translation", "rotation", "angle", "scale", "stroke_scale", "trim_start", "trim_end", "dash_offset")


def _unlike(compiler, r, a, b, held: bool):
    """Whether the aligned members `a` and `b` are drawn otherwise when `r` begins, by their
    values: the paint and the placement, and every property a clip writes on either node,
    each read on both (a node no clip writes it on gives its base), at the check as the clips
    leave it (`Compiler.held`), at the plan as made; and the paint each keeps in Python.
    True or False; else `(prop, handle, other)` for the first value this build cannot read
    there: not a number (`other` None), or a property `other`'s node has none of."""
    from .transform import _clipped

    na, nb = a.node, b.node
    at = r.__dict__.get("_held_at") or r
    unlike = _kept_paint(a) != _kept_paint(b)
    for p in dict.fromkeys([*_DRAW, *_PLACE, *_clipped(na), *_clipped(nb)]):
        has = hasattr(type(na), p), hasattr(type(nb), p)
        if p in _NOT_DRAWN or has == (False, False):
            continue
        if has != (True, True):
            return (p, a, b) if has[0] else (p, b, a)
        x, y = ((compiler.held(n, p, at=at) if held else _numbers(n.base(p))) for n in (na, nb))
        if x is None or y is None:
            return p, a if x is None else b, None
        unlike = unlike or x != y
    return unlike


def _unread(u, when: str) -> str:
    """The words for `_unlike`'s unread value `u`, `when` after a value not a number."""
    p, who, other = u
    if other is not None:
        return f"the {p} of {_handle(who)}, which {_handle(other)} has none of"
    return f"the {p} of {_handle(who)}{when}"


def _owned(a, b) -> _Why | None:
    """Why not, where `a` or `b` is drawn inside an owner with a node of its own."""
    for e in (a, b):
        owner = _owner_node(e.node)
        if owner is not None:
            return _Why(False, f"{_handle(e)} is drawn inside {owner.type_name}, an owner with a node of its own, "
                        "whose place this build does not compare")
    return None


def _points(a, b):
    """`(points of a, points of b)` as numbers, else why not."""
    import numpy as np

    try:
        pa, pb = np.asarray(a.points), np.asarray(b.points)
    except Exception:  # noqa: BLE001  a value the compile cannot read now (a layout, a provider)
        return _Why(False, f"the points of {_handle(a)} or {_handle(b)}")
    if pa.dtype == object or pb.dtype == object:
        return _Why(False, f"the points of {_handle(a)} or {_handle(b)}")
    return pa, pb


def _reached(s, h, pairs) -> list:
    """`(index, source end, target end)` of every aligned pair whose source member the use's
    handle `h` reaches: every pair where `h` holds the source, else each of a member `h` holds."""
    reached = _family_ids(s) if id(_real(s)) in _family_ids(h) else _family_ids(h)
    return [(i, a, b) for i, (a, b) in enumerate(pairs) if a.handle is not None and id(a.handle) in reached]


def _identity(compiler, r, h, *, held: bool, use=None) -> _Why | None:
    """None where Manim's morph `r` provably leaves what the use's handle `h` reaches of the
    source as it was; else why not. At the plan (`held` False) it reads values as made and
    leaves to the check what a clip before the play may change; at the check it reads the
    values the clips leave when the play begins (`Compiler.held`). `use`: the later item, "listed"
    (on the lists after the clean-up) or the `ReadTarget` read, which a push admits only some of."""
    import numpy as np

    from .family import tree

    s, t = r.mobject, r.target_mobject
    what = type(r).__name__
    try:
        ts, tt = tree(s, what), tree(t, what)
        shape = _shape(ts, tt)
    except ValueError:
        return _Why(False, f"how Manim's alignment pairs {_handle(s)} with {_handle(t)}")
    leaves = (_leaf(ts), _leaf(tt)) if shape == "push" else None
    if leaves is not None and None in leaves:
        return _Why(False, _push_text(r))
    early = _aligned_before(compiler, r)
    if early is not None:
        x, e = early
        return _Why(False, f"{_item(x)} aligns {_handle(e)} with another family before that play, and Manim keeps "
                    "that alignment, which this build does not track")
    if leaves is not None:
        return _pushed(compiler, r, leaves[0].handle, leaves[1].handle, use, held)
    if shape == "pad":
        return _Why(True)
    pairs = r._families()
    alphas = _alphas(r, len(pairs))
    touched = held or _touched_before(compiler, r, s) is not None or _touched_before(compiler, r, t) is not None
    unlike = []  # the terminal alpha of each pair reached whose two ends are drawn otherwise
    for i, a, b in _reached(s, h, pairs):
        if a.faded or a.point or b.handle is None or b.faded or b.point:
            return _Why(True)
        why = _owned(a.handle, b.handle)
        got = why or _points(a.handle, b.handle)
        if isinstance(got, _Why):
            return got
        pa, pb = got
        if alphas[i] == 0.0:  # Manim's morph leaves this member where it began, unless its points are subdivided
            if len(pa) < len(pb):
                return _Why(False, f"Manim's alignment adds curves to {_handle(a.handle)} (its pair has more), which "
                            "a later morph of it reads")
            continue
        if pa.shape != pb.shape or not np.array_equal(pa, pb):
            unlike.append(alphas[i])
            continue
        u = _unlike(compiler, r, a.handle, b.handle, held)
        if isinstance(u, tuple):
            if held:
                return _Why(False, _unread(u, " when that play begins (an expression, a spring, or a clip the "
                                              "timeline does not order against it)"))
            if touched:
                return None  # the check reads the values the clips leave
            return _Why(False, _unread(u, ", which is not a number this build knows"))
        if u:
            unlike.append(alphas[i])
    if not unlike:
        return None
    if touched and not held:
        return None  # the check reads the values the clips leave
    if None in unlike:
        return _Why(False, f"where Manim's morph leaves its source: the rate function of {_item(r)} at its end is not "
                    "a number this build knows")
    return _Why(True)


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


# -- on the lists after the clean-up ----------------------------------------------------------
def _listed_after(compiler, r, play) -> list:
    """`(handle, entry)` of `r`'s source and of every member of it on Manim's lists after
    `play`'s clean-up (`entry` the words naming how), as the scene-list model plays the
    timeline; `(handle, None)` where the model cannot say (it stopped before the clean-up) and
    something put that handle on the lists apart from the source before."""
    from palladion.timeline import listpresence as LP

    s = r.mobject
    known = compiler.__dict__.get("_declaration_begun") and compiler.model_reached(play, "end")
    out = []
    for m in _family_list(s):
        if not known:
            if _apart(compiler, r, m):
                out.append((m, None))
            continue
        for span in compiler.on_lists(m).spans:
            if not _by_end(compiler, play, span.on):
                continue
            off = span.off
            if off is LP.STOPPED:
                if _apart(compiler, r, m):
                    out.append((m, None))
                    break
                continue
            if off is not None and (off.item is play and off.at == "end" or not compiler.before(play, off.item)):
                continue
            out.append((m, "listed twice (the foreground too)" if m is s else
                        "on the lists on its own or in another group"))
            break
    return out


def _by_end(compiler, play, edge) -> bool:
    """Whether the list edge `edge` is at or before `play`'s clean-up (an item the compile
    does not place counts as before: the read is then refused where it matters)."""
    item = edge.item
    if item is play:
        return True
    try:
        return compiler._holds(play, item) or compiler._holds(item, play) or compiler.before(item, play)
    except KeyError:
        return True


def _apart(compiler, r, m) -> bool:
    """Whether something put `m` on Manim's lists apart from `r`'s source before `r` ends, so
    that it may still be listed after the clean-up: the source listed twice (as the
    foreground lists it), another group or owner that holds `m` (an entry of the lists
    before the timeline, or one an earlier item introduces or morphs into), or `m` listed
    on its own where the source is already on the lists (else Manim's add of the source when
    the play begins takes such an entry off: `Scene.add` restructures the lists)."""
    from palladion.timeline.listpresence import initial_lists

    s = r.mobject
    mine = _family_ids(s)
    try:
        sl = initial_lists(compiler.s)
        entries = list(sl.mobjects) + list(sl.foreground_mobjects)
    except Exception:  # noqa: BLE001  the lists cannot be read: what they hold is not known
        return True
    put = []  # (handle, how): what the lists or an earlier item hold apart from the source
    for x in compiler.items:
        if x is r or not isinstance(x, Animation) or compiler.before(r, x):
            continue
        put += [(h, "item") for h, role in _named(x) if role in ("target", "added")]
        put += [(h, "item") for h in x.introduces() if isinstance(h, Mobject)]
    listed = sum(1 for e in entries if e is s)  # the foreground lists it again (an item adding it twice does not)
    if listed > 1 and id(m) in mine:
        return True
    s_on = any(id(s) in _family_ids(e) for e in entries) or any(id(s) in _family_ids(h) for h, _ in put)
    for h in [*entries, *(h for h, _ in put)]:
        if h is s or id(m) not in _family_ids(h):
            continue
        if id(h) not in mine or s_on:
            return True
    return False


# -- live reads at later frames -----------------------------------------------------------------
def _live_reads(compiler, r, play):
    """`(node, read, item)` of each live or captured read of a node of `r`'s source's family
    that an expression evaluates at a frame after `play`'s clean-up: an expression a node
    states (it is evaluated at every frame), or one a clip holds whose item may run then
    (`item` the clip's, None for a stated one)."""
    from palladion.timeline.presence import _read_targets, _stated_exprs, _subtree
    from palladion.timeline.view import _exprs

    family = [m for m in _family_list(r.mobject) if getattr(m, "node", None) is not None]
    nodes = {id(m.node) for m in family}
    own = nodes | {id(n) for n in getattr(r, "_nodes", ())}
    roots = [compiler.core.root]
    if (view := compiler.s.__dict__.get("_view")) is not None:
        roots.append(view)
    out = []
    for root in roots:
        for node in _subtree(root):
            if id(node) in own or (node.parent is not None and node.parent.type_name == "MorphPoints"):
                continue
            for read in _read_targets(_stated_exprs(node)):
                if id(read.node) in nodes:
                    out.append((node, read, None))
            for clip in node.clips():
                item = compiler.item_of.get(id(clip.interval))
                if item is r:
                    continue
                fields = (clip.start, clip.end, clip.rate, clip.expr, clip.spring)
                for read in _read_targets(_exprs(fields, [])):
                    # a captured read is taken when its clip begins, a live one at each frame it runs
                    if id(read.node) in nodes and (item is None or _past(compiler, play, item,
                                                                          "start" if read.captured else "end")):
                        out.append((node, read, item))
    return out


def _handle_of(r, node):
    """The handle of `r`'s source's family whose node `node` is."""
    return next(m for m in _family_list(r.mobject) if getattr(m, "node", None) is node)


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
_NO_FORM = "No form of this builds yet."


def _z(h):
    """The one number `z_index` holds over `h`'s family's nodes, else None."""
    from palladion.mobject.handle import family_nodes

    values = [n.base("z_index") for n in family_nodes([h], "ReplacementTransform")]
    if not values or not all(isinstance(v, (int, float)) and not isinstance(v, bool) for v in values):
        return None
    return float(values[0]) if len(set(values)) == 1 else None


def _used(s, h) -> str:
    S = _handle(s)
    if h is s:
        return S
    if id(s) in _family_ids(h):
        return f"{_handle(h)}, which holds {S},"
    if id(h) in _family_ids(s):
        return f"{_handle(h)}, a member of {S},"
    shared = _family_ids(h) & _family_ids(s)
    m = next(m for m in _family_list(h) if id(m) in shared)
    return f"{_handle(h)}, which holds {_handle(m)}, a member of {S},"


def _manim(r) -> str:
    T, S = _handle(r.target_mobject), _handle(r.mobject)
    return (f"Manim's ReplacementTransform turns its source's own points and style into {T}'s and leaves them so, so "
            f"from that play on Manim draws {S} in the shape of {T}; this build would draw it as made.")


def _cannot(why: _Why | None) -> str:
    if why is None or why.differs or why.text is None:
        return ""
    return f" This build cannot prove that Manim's morph leaves it as it was: {why.text}."


def _copy_stands(compiler, r) -> bool:
    """Whether a copy of `r`'s target made before the timeline draws what Manim leaves of
    the source: the terminal alpha of every pair is 1 (Manim's `interpolate` there copies the
    aligned target's points and style exactly, and the padding its alignment adds is faded),
    neither end was aligned before, and nothing changes the target before the play."""
    return (_all_one(r) and _aligned_before(compiler, r) is None
            and _touched_before(compiler, r, r.target_mobject) is None)


def _error(compiler, r, x, h, role: str, order: str, why: _Why | None):
    from palladion.ir.diagnostics import DiagnosticError

    s, t = r.mobject, r.target_mobject
    S, T, R = _handle(s), _handle(t), _item(r)
    when = {"after": "after that play", "during": "while that play runs",
            "unordered": "in a branch this build cannot order against that play without the build's solve"}[order]
    facts = f"{R} replaces {S} with {T}, and {_item(x)} uses {_used(s, h)} {when}, {_ROLES[role]}. {_manim(r)}"
    facts += _cannot(why)
    if order == "unordered":
        return DiagnosticError(CODE, f"{facts} Build with the solver (set PALLADION_PLD_IR to a pld-ir), which orders "
                               "the two branches, and apply what it then says.", *x.site)
    if order == "during":
        if role in ("target", "argument"):  # a read: the use takes a value, the morph changes what it reads
            read = "it" if h is s else "what holds it" if id(s) in _family_ids(h) else "a part of it"
            tail = (f"That play's morph changes {S} in the frames where this use reads {read}; this build reads it "
                    "as made.")
        else:
            tail = (f"In Manim, {S} is moved by this use and by that play's morph in the same frames, which this build "
                    "does not draw.")
        return DiagnosticError(CODE, f"{facts} {tail} {_NO_FORM}", *x.site)
    if h is not s or not _copy_stands(compiler, r):
        return DiagnosticError(CODE, f"{facts} {_NO_FORM}", *x.site)
    zs, zt = _z(s), _z(t)
    z = (f", with its z_index set to {zs:g} ({S}'s own, which Manim's morph leaves as it was)"
         if zs is not None and zt is not None and zs != zt else "")
    return DiagnosticError(CODE, f"{facts} Make a copy of {T} with .copy() before the timeline{z}, and give the copy "
                           f"in place of {S} in this use and every later one.", *x.site)


def _listed_error(compiler, r, h, why: _Why | None, entry: str | None):
    from palladion.ir.diagnostics import DiagnosticError

    s, t = r.mobject, r.target_mobject
    S, T, R = _handle(s), _handle(t), _item(r)
    if entry is None:
        # `_listed_after` gives no entry only where the model stopped before the play's clean-up, asked from
        # the declaration pass on (a model that stops names its stop): a stop to name is an invariant here
        stop = getattr(compiler.on_lists(h).stop, "fact", None) if compiler.__dict__.get("_declaration_begun") else None
        if not stop:
            raise RuntimeError(f"internal: a listed refusal with no model stop, for {_used(s, h)} after {R} (the "
                               "listing is refused unnamed only where the scene-list model stopped first)")
        at = _stop_point(compiler, stop)
        holds = "This build cannot follow which objects Manim's scene holds"
        follow = f"{holds} past {_item(at)}" if at is not None else f"{holds} through that play"
        put = (f"{S} is added to Manim's scene on its own" if h is s else
               f"{_used(s, h)} is added to Manim's scene apart from {S}")
        return DiagnosticError(CODE, f"{R} replaces {S} with {T}, and {put} before then. {follow}, so it cannot tell "
                               f"whether it is still in the scene after that play. {_manim(r)} {_NO_FORM}", *r.site)
    return DiagnosticError(CODE, f"{R} replaces {S} with {T}, and {_used(s, h)} is still drawn after that play, "
                           f"{entry}: Manim's clean-up swaps {S} alone for {T}. {_manim(r)}{_cannot(why)} {_NO_FORM}",
                           *r.site)


def _stop_point(compiler, fact: str):
    """The timeline item at the site a scene-list model stop's clause names last (`path:line`,
    the site its stop is at), else None."""
    import re

    found = re.findall(r"([^\s(),]+):(\d+)", fact)
    if not found:
        return None
    path, line = found[-1][0], int(found[-1][1])
    return next((x for x in compiler.items if (getattr(x, "site", None) or (None, None))[:2] == (path, line)), None)


def _read_error(compiler, r, h, node, read, x, why: _Why | None):
    from palladion.ir.diagnostics import DiagnosticError
    from palladion.timeline.presence import _name

    s, t = r.mobject, r.target_mobject
    S, T, R = _handle(s), _handle(t), _item(r)
    by = f"an expression that {_name(node)} holds" if x is None else f"{_item(x)}'s clip on {_name(node)}"
    kind = "a value captured from it" if read.captured else f"a live read of its {read.channel}"
    site = x.site if x is not None else r.site
    # a stated live read (an updater's follower among them) reads through the play, and the frames after
    # it show what it read, whether it reads on or an updater's span ends at the play's end
    when = ("while that play runs, and the frames after it show what it read" if x is None and not read.captured
            else "at frames after that play")
    return DiagnosticError(CODE, f"{R} replaces {S} with {T}, and {by} reads {_used(s, h)} ({kind}) {when}. "
                           f"{_manim(r)}{_cannot(why)} {_NO_FORM}", *site)


__all__ = ["CODE", "check", "refuse"]
