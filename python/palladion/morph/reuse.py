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

The last two are uses only where a frame follows the play's clean-up.

A use is admitted only where the morph is an identity for what it reaches: the two
families have one shape (no push, no padding: Manim's alignment changes nothing), neither
end was aligned by an earlier morph (Manim keeps an alignment; `TransformFromCopy`'s
source is a copy), and each pair the use reaches has the same points and the same paint
and placement when the play begins (`Compiler.held` where a clip writes them); or where
the terminal alpha is proved 0 at every member and the alignment leaves the source's own
points as they are. What the build cannot prove is named in the refusal.

The remedy is a copy of the target made before the timeline, given in place of the
source, only where Manim leaves the source drawn as the target was when the play began
(terminal alpha 1, neither end aligned before), the use names the source itself and
nothing changes the target before the play; elsewhere no form builds yet.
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
        if order in ("during", "unordered"):
            raise _error(compiler, r, x, h, role, order, None)
        why = _identity(compiler, r, h, held=False)
        if why is not None:
            raise _error(compiler, r, x, h, role, order, why)
        kept.append((x, h, role, order))


def check(compiler, r) -> None:
    """At `r`'s check, every clip written: the uses `refuse` kept, read with the values the
    clips leave when the play begins; then `r`'s source on Manim's lists after its clean-up,
    and the live reads of it at later frames."""
    for x, h, role, order in r.__dict__.get("_reuse_kept", ()):
        why = _identity(compiler, r, h, held=True)
        if why is not None:
            raise _error(compiler, r, x, h, role, order, why)
    play = _play(compiler, r)
    if not _observed_after(compiler, play):
        return  # no frame follows the clean-up: nothing draws or reads the source there
    for h, entry in _listed_after(compiler, r, play):
        why = _identity(compiler, r, h, held=True) if entry is not None else None
        if entry is None or why is not None:
            raise _listed_error(compiler, r, h, why, entry)
    for node, read, x in _live_reads(compiler, r, play):
        h = _handle_of(r, read.node)
        why = _identity(compiler, r, h, held=True)
        if why is not None:
            raise _read_error(compiler, r, h, node, read, x, why)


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
    """`(item, handle, role, order)` of each item that names `r`'s source or a member of
    it, in authored order, whose order against `r` is not "before or with it"."""
    family = _family_ids(r.mobject)
    for x in compiler.items:
        if x is r or not isinstance(x, Animation) or _removes_only(x):
            continue
        hit = next(((h, role) for h, role in _named(x) if _family_ids(h) & family), None)
        if hit is None:
            continue
        order = _order(compiler, r, x)
        if order is not None:
            yield x, hit[0], hit[1], order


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
    """Whether a frame follows `play`'s clean-up: an item with a duration that is not over
    by then (later, or a longer branch beside it)."""
    for x in compiler.items:
        if x is play or not isinstance(x, Animation) or isinstance(x, AnimationGroup):
            continue
        if compiler._holds(play, x) or compiler._holds(x, play) or compiler.before(x, play):
            continue
        if (x.run_time or 0) > 0:
            return True
    return False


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


def _terminal(r):
    """The terminal alpha of every member of `r`'s morph (Manim's `get_sub_alpha` at 1 is the
    rate function at 1 for each member, at 0 where reversed), or None where it is not a
    number this build knows."""
    try:
        v = r.rate_func(0.0 if r.reverse_rate_function else 1.0)
        return float(v) if isinstance(v, (int, float)) and not isinstance(v, bool) else None
    except Exception:  # noqa: BLE001  a rate reading a tracker or the time
        return None


def _owner_node(node):
    """The node with one of its own that draws `node` (an owner: a text, a card, axes), else None."""
    from palladion.mobject.membership import _is_root

    p = node.parent
    if p is None or _is_root(p) or p.type_name in ("Morphs", "MorphPoints"):
        return None
    return p


def _values(compiler, r, node, held: bool) -> dict | None:
    """`prop -> components` of the drawn properties of `node` when `r` begins: the paint, and
    every property a clip writes; None for a value the build cannot read there."""
    from .transform import _clipped

    names = list(_DRAW) + [p for p in _clipped(node) if p not in _DRAW and p not in _NOT_DRAWN]
    out = {}
    for p in names:
        if not hasattr(type(node), p):
            continue
        if held:
            got = compiler.held(node, p, at=r.__dict__.get("_held_at") or r)
        else:
            got = _numbers(node.base(p))
        out[p] = got
    return out


def _identity(compiler, r, h, *, held: bool) -> _Why | None:
    """None where Manim's morph `r` provably leaves what the use's handle `h` reaches of the
    source as it was; else why not. At the plan (`held` False) it reads values as made and
    leaves to the check what a clip before the play may change; at the check it reads the
    values the clips leave when the play begins (`Compiler.held`)."""
    import numpy as np

    from .family import tree

    s, t = r.mobject, r.target_mobject
    what = type(r).__name__
    try:
        shape = _shape(tree(s, what), tree(t, what))
    except ValueError:
        return _Why(False, f"how Manim's alignment pairs {_handle(s)} with {_handle(t)}")
    if shape == "push":
        return _Why(False, f"Manim's alignment moves the own points of a member of {_handle(s)} or {_handle(t)} into "
                    "a new member of it (one end draws points where the other is a group), which this build does "
                    "not draw")
    early = _aligned_before(compiler, r)
    if early is not None:
        x, e = early
        return _Why(False, f"{_item(x)} aligns {_handle(e)} with another family before that play, and Manim keeps "
                    "that alignment, which this build does not track")
    if shape == "pad":
        return _Why(True)
    pairs = r._families()
    reached = _family_ids(s) if id(_real(s)) in _family_ids(h) else _family_ids(h)
    touched = held or _touched_before(compiler, r, s) is not None or _touched_before(compiler, r, t) is not None
    alpha = _terminal(r)
    same = True
    for a, b in pairs:
        if a.handle is None or id(a.handle) not in reached:
            continue
        if a.faded or a.point or b.handle is None or b.faded or b.point:
            return _Why(True)
        for e in (a.handle, b.handle):
            owner = _owner_node(e.node)
            if owner is not None:
                return _Why(False, f"{_handle(e)} is drawn inside {owner.type_name}, an owner with a node of its own, "
                            "whose place this build does not compare")
        try:
            pa, pb = np.asarray(a.handle.points), np.asarray(b.handle.points)
        except Exception:  # noqa: BLE001  a value the compile cannot read now (a layout, a provider)
            return _Why(False, f"the points of {_handle(a.handle)} or {_handle(b.handle)}")
        if pa.dtype == object or pb.dtype == object:
            return _Why(False, f"the points of {_handle(a.handle)} or {_handle(b.handle)}")
        if alpha == 0.0:  # Manim's morph ends where it began: its source stays, unless its points are subdivided
            if len(pa) < len(pb):
                return _Why(False, f"Manim's alignment adds curves to {_handle(a.handle)} (its pair has more), which "
                            "a later morph of it reads")
            continue
        if pa.shape != pb.shape or not np.array_equal(pa, pb):
            same = False
            continue
        va, vb = _values(compiler, r, a.handle.node, held), _values(compiler, r, b.handle.node, held)
        for p in dict.fromkeys([*va, *vb]):
            x, y = va.get(p), vb.get(p)
            if x is None and p in va or y is None and p in vb:
                if held:
                    who = a.handle if x is None and p in va else b.handle
                    return _Why(False, f"the {p} of {_handle(who)} when that play begins (an expression, a spring, "
                                "or a clip the timeline does not order against it)")
                who = a.handle if x is None and p in va else b.handle
                if touched:
                    return None
                return _Why(False, f"the {p} of {_handle(who)}, which is not a number this build knows")
            if x is not None and y is not None and x != y:
                same = False
    if alpha == 0.0 or same:
        return None
    if touched and not held:
        return None  # the check reads the values the clips leave
    if alpha is None:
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
def _listed_after(compiler, r, play):
    """`(handle, entry)` of `r`'s source, or a member of it, on Manim's lists after `play`'s
    clean-up (`entry` the words naming how), as the scene-list model plays the timeline;
    `(handle, None)` where the model cannot say (it stopped first, or runs only with the
    solve) and something put that handle on the lists apart from the source before."""
    from palladion.timeline import listpresence as LP

    s = r.mobject
    family = _family_list(s)
    known = compiler.__dict__.get("_declaration_begun") and compiler.model_reached(play, "end")
    for m in family:
        if not known:
            if _apart(compiler, r, m):
                return [(m, None)]
            continue
        lists = compiler.on_lists(m)
        for span in lists.spans:
            if not _by_end(compiler, play, span.on):
                continue
            off = span.off
            if off is LP.STOPPED:
                if _apart(compiler, r, m):
                    return [(m, None)]
                continue
            if off is not None and (off.item is play and off.at == "end" or not compiler.before(play, off.item)):
                continue
            how = "listed twice (the foreground too)" if m is s else "on the lists on its own or in another group"
            return [(m, how)]
    return []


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
                if item is not None and (compiler.before(item, play) or item is r or compiler._holds(play, item)):
                    continue
                fields = (clip.start, clip.end, clip.rate, clip.expr, clip.spring)
                for read in _read_targets(_exprs(fields, [])):
                    if id(read.node) in nodes:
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
    the source: the terminal alpha is 1 (Manim's `interpolate` there copies the aligned
    target's points and style exactly, and the padding its alignment adds is faded), neither
    end was aligned before, and nothing changes the target before the play."""
    return (_terminal(r) == 1.0 and _aligned_before(compiler, r) is None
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
        return DiagnosticError(CODE, f"{facts} {_NO_FORM} Manim's {S} is moved by this use and by that play's morph "
                               "in the same frames, which this build does not draw.", *x.site)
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
        stop = getattr(compiler.on_lists(h).stop, "fact", None) if compiler.__dict__.get("_declaration_begun") else None
        how = (f"the scene-list model stops first ({stop})" if stop else
               "the scene-list model runs only with the build's solve (set PALLADION_PLD_IR to a pld-ir)")
        return DiagnosticError(CODE, f"{R} replaces {S} with {T}, and {_used(s, h)} is put on Manim's lists apart "
                               f"from {S} before then. This build cannot tell whether it is still on them after that "
                               f"play: {how}. {_manim(r)} {_NO_FORM}", *r.site)
    return DiagnosticError(CODE, f"{R} replaces {S} with {T}, and {_used(s, h)} is still drawn after that play, "
                           f"{entry}: Manim's clean-up swaps {S} alone for {T}. {_manim(r)}{_cannot(why)} {_NO_FORM}",
                           *r.site)


def _read_error(compiler, r, h, node, read, x, why: _Why | None):
    from palladion.ir.diagnostics import DiagnosticError
    from palladion.timeline.presence import _name

    s, t = r.mobject, r.target_mobject
    S, T, R = _handle(s), _handle(t), _item(r)
    by = f"an expression {_name(node)} holds" if x is None else f"{_item(x)}'s clip on {_name(node)}"
    kind = "a value captured from it" if read.captured else f"a live read of its {read.channel}"
    site = x.site if x is not None else r.site
    return DiagnosticError(CODE, f"{R} replaces {S} with {T}, and {by} reads {_used(s, h)} ({kind}) at frames after "
                           f"that play. {_manim(r)}{_cannot(why)} {_NO_FORM}", *site)


__all__ = ["CODE", "check", "refuse"]
