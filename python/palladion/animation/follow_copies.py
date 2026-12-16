"""A property that follows in Manim's updater form, under a play Manim draws from copies
(C3 V5; C3's form rule, 2026-12-16).

Manim's `Animation.begin` copies the play's object and suspends the object, and every
frame `update_mobjects` runs the object's updaters on those copies before `interpolate`
draws the object from them (animation.py:205-214, 289-311; scene.py:1687-1697). So an
object that follows something through an updater keeps following through its own play:
each copy carries the followed value, and the play's own change of a property the
updater sets is overwritten on both copies. The compile's freeze (AD7) instead holds a
followed property at its start value, or draws the play's value where the play writes
it, which is Manim's other form, `always_redraw`'s (the object rebuilt from a captured
name, its copies untouched).

**The form rule: the construct decides.** In the updater form: `.always.<method>(...)`
(Manim's `always`, an `add_updater` of the method), whose properties are marked
(`mobject.animate.updater_form`), and a following number (`DecimalNumber` of a live value,
`Variable`: Manim's `add_updater(lambda m: m.set_value(...))`), whose glyph slots follow
its tracker. A property set to an expression any other way is the redraw form and keeps
the freeze. `add_updater` itself is the emitter's (`updaters.py`, through the plays'
copies already).

**What `plan` does**, once per compile before the leaves' clips are written, for each
suspending leaf that Manim draws from copies (`_draws_from_copies`) and each node it
suspends that has updater-form properties, unless the copies are born suspended (a frozen
group's member, an object under `SuspendUpdating`, `_born_suspended`):

- **Fixed:** each such property stays live through the play (`Compiler.live`): the freeze
  holds nothing on it and the play's own clip of it is not written. Where the play writes
  the whole property, the follow wins, as on Manim's two copies (case 1: never fades);
  where the play does not write it, the follow goes on (case 5A: the digits tick).
- **Refused** (`FOLLOW_ON_COPY_GEOMETRY`), where the copies' value differs from the
  follow's own: points that follow under a play that resizes, reshapes or turns them (the
  copies set them afresh, so the play's change does not show); an `.always` method that places the object by an edge of its own box
  (`next_to`, `align_to`, `to_edge`, `to_corner`) under a
  play that resizes, reshapes or turns it (each copy is anchored by its own edge, and this
  build keeps the offset the method gave the base shape); and a property that follows in
  some components only, which the play changes in others (the copies keep both, this
  build one or the other).

The later cure evaluates the follow on the copies' states (`calls.py`'s producer and
`live_copies.TABLE` give Manim's calls), which removes both refusals.
"""

from __future__ import annotations

from palladion.timeline.animation import played

# `.always` methods that place the object by an edge of its own box. `move_to` places it by its
# centre, which a play scaling or turning it about its centre keeps (exact against the release);
# its `aligned_edge` form is an edge anchor the mark does not tell apart yet (a named gap).
_EDGE_METHODS = frozenset(("next_to", "align_to", "to_edge", "to_corner"))
# The properties whose change resizes, reshapes or turns a node's box.
_SHAPE_PROPS = frozenset(("scale", "rotation", "angle", "trim_start", "trim_end", "geometry"))


def plan(compiler) -> None:
    """Declares the updater-form properties live under the plays Manim draws from copies,
    and refuses the two cases the module's docstring names. Asked by the updater emitter's
    plan (`updaters.plan`), before the leaves' clips are written, on both frame clocks."""
    numbers = _number_marks(compiler)
    for _, (item, iv) in compiler._suspending():
        if not _draws_from_copies(item):
            continue
        for n in compiler.suspended(item):
            marks = {**numbers.get(id(n), {}), **_marks(n)}
            if not marks or not compiler._suspends(item, iv, n) or _born_suspended(compiler, item, n):
                continue
            from palladion.timeline.compile import _followed, _follows

            props = [*_followed(n), *(("geometry",) if "geometry" in marks and _follows(n, "geometry") else ())]
            for prop in props:
                if prop not in marks or prop == "z_index":
                    continue
                method, site = marks[prop]
                if prop == "geometry":
                    _refuse_points(item, n, method, site)
                else:
                    _refuse_shape(compiler, item, n, prop, method, site)
                    _refuse_part(item, n, prop, method, site)
                compiler.live(n, prop, item)


def _marks(node) -> dict:
    from palladion.mobject.animate import updater_form

    return updater_form(node)


def _number_marks(compiler) -> dict:
    """`id(node) -> {property: ("set_value", None)}` for the glyph slots of every following
    number the scene reaches (its `value_tracker` is not None): what the slots follow is the
    tracker, in Manim's updater form (`Variable`'s `add_updater(set_value)`)."""
    handles = compiler.__dict__.get("_reached") or ()
    out: dict = {}
    for h in handles:
        if h.__dict__.get("_follow") is None or getattr(h, "value_tracker", None) is None:
            continue
        for g in getattr(h, "_glyphs", None) or ():
            n = getattr(g, "node", None)
            if n is not None:
                out[id(n)] = {"choice": ("set_value", None), "translation": ("set_value", None)}
    return out


def _draws_from_copies(item) -> bool:
    """Whether Manim draws `item`'s object from copies whose updaters run each frame: a
    transform of any kind (the starting copy and the target's copy), a reveal (the starting
    copy), a homotopy, a wiggle, `Rotating` (the starting copy). Not a play that draws the
    object itself (`ShowIncreasingSubsets`, `PhaseFlow`, a number's change, `SpiralIn`), one
    that draws an object of its own (`FocusOn`), a morph (the emitter's and the morphs' own
    rules), nor one that suspends nothing (it never reaches here)."""
    from palladion.mobject.animate import AnimationBuilder

    from .creation import DrawBorderThenFill, ShowPartial
    from .indication import Wiggle
    from .movement_warp import Homotopy
    from .pointwise import _PointwiseWarp
    from .recorded import Recorded
    from .transform import CyclicReplace

    return isinstance(played(item), (AnimationBuilder, Recorded, ShowPartial, DrawBorderThenFill, Homotopy,
                                     _PointwiseWarp, Wiggle, CyclicReplace))


def _born_suspended(compiler, item, node) -> bool:
    """Whether Manim's copies of `node` under `item` are made of an object already
    suspended, so no copy runs the follow and the freeze is Manim's picture: `item` inside a
    group that suspends its group first (`updaters._kind`: frozen), or after a
    `SuspendUpdating` of the node's object (or, recursive, of an object above it) that no
    `ResumeUpdating` the tree orders between them undoes."""
    from .updaters import _kind, _UpdaterItem

    for a in (item, *compiler._ancestors(item)):
        if _kind(compiler, a, node) == "frozen":
            return True
    edits = [it for it in compiler.items if isinstance(it, _UpdaterItem) and it.kind in ("suspend", "resume")
             and _reaches(it, node)]
    for s in edits:
        if s.kind != "suspend" or not compiler._before(s, item):
            continue
        if not any(r.kind == "resume" and compiler._before(s, r) and compiler._before(r, item) for r in edits):
            return True
    return False


def _reaches(edit, node) -> bool:
    h = edit.mobject
    nodes = [x.node for x in h.get_family()] if edit.recursive else [h.node]
    return any(n is node for n in nodes)


def _changed_nodes(node) -> set:
    """The ids of the nodes whose change moves `node`'s box: itself, those below it (the
    box is theirs too) and those above it (its world box)."""
    out, stack = set(), [node]
    while stack:
        x = stack.pop()
        out.add(id(x))
        stack.extend(x.children)
    p = getattr(node, "parent", None)
    while p is not None:
        out.add(id(p))
        p = getattr(p, "parent", None)
    return out


def _reshapes(item, node) -> str | None:
    """How `item` changes `node`'s box other than by moving it ("resizes, reshapes or
    turns"), or None where it does not: a reveal, a homotopy, a pointwise function and a
    wiggle always; another play where one of its changes writes a scale, a turn, a trim or a
    geometry of a node whose change moves the box (`_changed_nodes`). A play whose changes
    cannot be read is taken as one that does."""
    from .creation import DrawBorderThenFill, ShowPartial
    from .indication import Wiggle
    from .movement_warp import Homotopy
    from .pointwise import _PointwiseWarp

    x = played(item)
    if isinstance(x, (ShowPartial, DrawBorderThenFill, Homotopy, _PointwiseWarp, Wiggle)):
        return "reshapes"
    try:
        changes = x.changes()
    except Exception:  # noqa: BLE001  unread: taken as a change of the box
        return "resizes, reshapes or turns"
    ids = _changed_nodes(node)
    props = {c.prop for c in changes if id(c.node) in ids and c.prop in _SHAPE_PROPS}
    if not props:
        return None
    if props <= {"scale"}:
        return "resizes"
    if props <= {"rotation", "angle"}:
        return "turns"
    return "resizes, reshapes or turns"


def _refuse_shape(compiler, item, node, prop, method, site) -> None:
    """R1(c): an edge anchor under a play that changes the box (the module's docstring)."""
    if method not in _EDGE_METHODS:
        return
    how = _reshapes(item, node)
    if how is None:
        return
    from .updaters import CopyGeometryRefused, _node_name, _play, _where

    h = _handle_of(node, item)
    raise CopyGeometryRefused(
        f"{h!r} follows through .always.{method}(...) at {_where(site)}, which places it by an edge of its own box, "
        f"and {_play(item)} at {_where(item.site)} {how} it while it plays. Manim runs the follow on the play's "
        f"copies of {h!r}, each placed by its own edge, so {h!r} stays at that edge through the play; this build "
        f"would keep the offset .always.{method} gave {h!r}'s shape before the play, so {_node_name(node)}'s {prop} "
        "would part from Manim's.", site)


def _refuse_points(item, node, method, site) -> None:
    """Points that follow (`.always.put_start_and_end_on(...)`) under a play that changes the
    box: Manim's copies set the points afresh each frame, so the play's resize, reshape or
    turn does not show, where this build would draw the play's change on the followed points.
    Under a play that keeps the box (a fade, a recolour) the points follow, declared live."""
    how = _reshapes(item, node)
    if how is None:
        return
    from .updaters import CopyGeometryRefused, _node_name, _play, _where

    h = _handle_of(node, item)
    raise CopyGeometryRefused(
        f"{_node_name(node)}'s points follow through .always.{method}(...) at {_where(site)}, and {_play(item)} at "
        f"{_where(item.site)} {how} {h!r} while it plays. Manim's copies of {h!r} set the points afresh each frame, "
        "so the play's change of its shape does not show; this build would draw that change on the followed "
        "points.", site)


def _refuse_part(item, node, prop, method, site) -> None:
    """A property that follows in some components and that the play changes in others."""
    from palladion.expr import Expr

    from .updaters import CopyGeometryRefused, _component_names_of, _node_name, _play, _play_moves, _where

    v = node.base(prop)
    v = v if isinstance(v, (tuple, list)) else (v,)
    fixed = {k for k, c in enumerate(v) if not isinstance(c, Expr)}
    if not fixed:
        return
    moved = _play_moves(item, node, prop)
    hit = fixed if moved is None else fixed & moved
    if not hit or not any(c.node is node and c.prop == prop for c in _changes(item)):
        return
    h = _handle_of(node, item)
    where = f" at {_where(site)}" if site is not None else ""
    raise CopyGeometryRefused(
        f"{_node_name(node)}'s {prop} follows through .{method}(...){where} in its "
        f"{_component_names_of(node, prop, set(range(len(v))) - fixed)} only, and {_play(item)} at "
        f"{_where(item.site)} changes its {_component_names_of(node, prop, hit)} while it plays. Manim's copies of "
        f"{h!r} keep both, the follow in the one and the play's change in the other; this build would keep one "
        "or the other.", site if site is not None else item.site)


def _changes(item) -> list:
    try:
        return played(item).changes()
    except Exception:  # noqa: BLE001
        return []


def _handle_of(node, item):
    """The handle among `item`'s subjects' families whose node is `node`, else the node."""
    x = played(item)
    for s in [*(getattr(x, "mobjects", None) or ()), getattr(x, "mobject", None)]:
        if s is None or not hasattr(s, "get_family"):
            continue
        for m in s.get_family():
            if getattr(m, "node", None) is node:
                return m
    return node
