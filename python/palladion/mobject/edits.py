"""Base edits made after an animation of the same family (C3 V3; BASE_EDIT_AFTER_TIMELINE).

A handle's base is where the timeline starts from: every animation of it plays from the base,
whenever the script made the animation. So a base edit (a value, a style, a place, a change of
members) written after an animation of its family is made changes the object from the first
frame, where Manim changes it at that line, between its plays. A handle is guarded once a
timeline item takes it (`handle.take`, when the item joins a group or the timeline); before
that, a script that keeps its plays in a list and makes the root `Sequential` at the end edits
freely, and the edit lands at frame 0 with no word.

So each base edit is recorded (`record`, from `handle._guard_edit`) with the making order the
items share (`plain_reads.SEQ`; an item takes its number when its construction ends,
`timeline.animation.Item`), on the handles an item has named (`name`: the families of what an
item is given, members of a named group and groups holding a named member alike, since a
family's edits reach each of its members); a handle no item named records nothing, at no cost.
At the hand-over (`check`), an edit recorded on a handle an item of the timeline names, made
after that item, is refused at the edit's line, naming the item and the remedy: the edit
before the animation is made, or, for one meant at that point in time, the play form or a
zero-length item there. An animation made and never played refuses nothing.

A write on a node itself (`m.node.fill_color = ...`) goes through no handle, so each item
also keeps, as its construction ends (`snapshot`), the paint its subjects' nodes hold
(`PAINT`); a node whose paint differs at the hand-over was written after the item, and is
refused at the item's line, which is the nearest one known (the write has none). Paint only:
the SDK settles places and points lazily (a typeset's centring), never paint.

What it refuses that builds right: an animation made, its subject edited, then played, where
the edit is meant before it; the same over-refusal a group's take makes today.
"""

from __future__ import annotations

from palladion.expr import call_site

from .plain_reads import SEQ


class Edit:
    __slots__ = ("seq", "site", "method", "members", "prop")

    def __init__(self, seq, site, method, members, prop):
        self.seq, self.site, self.method, self.members, self.prop = seq, site, method, members, prop


def _family(handles) -> list:
    """The real handles `handles` reach (`membership.reachable`), each view as its real
    handle, without resolving what is lazy: a lazy selection's members (a view resolves
    them when walked, declaring its typeset's glyphs) are not walked."""
    from .handle import Mobject

    out, seen, stack = [], set(), [h for h in handles if isinstance(h, Mobject)][::-1]
    while stack:
        h = stack.pop()
        h = h.__dict__.get("_real", h)
        if id(h) in seen:
            continue
        seen.add(id(h))
        out.append(h)
        if not h.__dict__.get("_lazy"):
            stack.extend(m for m in h._placed_members()[::-1] if isinstance(m, Mobject))
    return out


def name(handles) -> None:
    """An item names `handles`: each with its family records its base edits from now on."""
    for h in _family(handles):
        h.__dict__["_named"] = True


def record(handle, membership: bool) -> None:
    """A base edit of `handle` (named by an item), at the author's line (`handle._guard_edit`)."""
    from .animate import FAMILY_METHODS
    from .handle import _authored_method

    method = _authored_method()
    members = membership or method in FAMILY_METHODS or method in ("set_members", "members_changed")
    prop = isinstance(getattr(type(handle), method, None), property)
    handle.__dict__.setdefault("_edits", []).append(Edit(next(SEQ), call_site(), method, members, prop))


# The node properties a node write is watched for (`snapshot`): its paint and its opacity.
PAINT = ("fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width", "opacity")


def snapshot(item) -> None:
    """As `item`'s construction ends: the paint of its subjects' nodes, to tell a node write
    made after it (`check`). Not for an item the SDK makes at the hand-over."""
    from .handle import _QUIET

    if _QUIET[0]:
        return
    try:
        handles = list(item._handles())
    except Exception:  # noqa: BLE001 - an item that cannot name its handles yet: nothing to keep
        return
    item.__dict__["_paint_at_made"] = _kept(handles)


def _kept(handles) -> list:
    """(handle, node, its paint, whether its glyphs are declared) for each node `handles` reach."""
    kept = []
    for h in _family(handles):
        node = h.__dict__.get("node")
        if node is not None:
            kept.append((h, node, _paint(node), _declared(h)))
    return kept


def _declared(h) -> bool:
    """Whether `h` is a typeset whose glyphs are declared: declaring them moves its own paint
    onto its node (`glyphs.typeset._settle_own_paint`), a write of the SDK's."""
    return h.__dict__.get("_glyphs") is not None


def handed_over(scene) -> None:
    """After a hand-over that built: what the SDK wrote in it (an item's `_prepare`, a
    settlement) is the base a later hand-over of the scene starts from, and the edits it has
    checked are checked."""
    for item in scene._timeline_items():
        if "_paint_at_made" in item.__dict__:
            try:
                item.__dict__["_paint_at_made"] = _kept(list(item._handles()))
            except Exception:  # noqa: BLE001 - kept as it was
                pass
        try:
            for h in _family(list(item._handles())):
                h.__dict__.pop("_edits", None)
        except Exception:  # noqa: BLE001 - an item that cannot name its handles: nothing recorded on them
            pass


def _paint(node) -> dict:
    stated = getattr(node, "stated_properties", None)
    if stated is None:
        return {}
    props = stated()
    return {name: props[name] for name in PAINT if name in props}


def _same(a, b) -> bool:
    if a is b:
        return True
    if isinstance(a, tuple) and isinstance(b, tuple) and len(a) == len(b):
        return all(x is y or (isinstance(x, float) and isinstance(y, float) and x == y) for x, y in zip(a, b))
    return isinstance(a, float) and isinstance(b, float) and a == b


def check(scene) -> None:
    """Refuses, at its line, the earliest base edit made after an item of `scene`'s timeline
    that names the edited handle, else a node's paint written after such an item (the
    module's docstring)."""
    first = None
    items = scene._timeline_items()
    for item in items:
        made = item.__dict__.get("_made")
        if made is None:
            continue
        for h in _family(list(item._handles())):
            for e in h.__dict__.get("_edits", ()):
                if e.seq > made and (first is None or e.seq < first[0].seq):
                    first = (e, h, item)
    if first is not None:
        _refuse(*first)
    for item in sorted((it for it in items if "_paint_at_made" in it.__dict__), key=lambda it: it._made):
        for h, node, before, declared in item.__dict__["_paint_at_made"]:
            if _declared(h) != declared:  # its glyphs declared since: the SDK moved its paint onto its node
                continue
            now = _paint(node)
            for name in PAINT:
                if name in before or name in now:
                    if name not in before or name not in now or not _same(before[name], now[name]):
                        _refuse_node(h, node, name, item)


def _key(node) -> str:
    key = getattr(node, "key", None)
    return f" {key!r}" if key else ""


def _value(node, prop: str) -> str:
    v = _paint(node).get(prop)
    return "unset" if v is None else repr(v)[:80]


def _spoken(item) -> str:
    from .animate import AnimationBuilder

    return "`.animate` chain" if isinstance(item, AnimationBuilder) else type(item).__name__


def _refuse_node(h, node, prop: str, item) -> None:
    from palladion.ir.diagnostics import DiagnosticError

    name = _spoken(item)
    site = item.site if item.site and item.site[1] > 0 else call_site()
    raise DiagnosticError(
        "BASE_EDIT_AFTER_TIMELINE",
        f"{h!r}'s node ({type(node).__name__} node{_key(node)}) has its {prop} written (`node.{prop} = ...`, "
        f"now {_value(node, prop)}) after the {name} at this line was made to "
        f"animate it, and the timeline plays that animation: every animation plays from the node's base, so the "
        f"write changes the object from the first frame, where Manim changes it at the line that writes it. Write "
        f"it before the {name} is made; for a change at that point of the timeline, give the colour to an "
        f"animation there (`mob.animate(run_time=0).set_fill(...)`), or write the scene with `s.play(...)`.",
        site[0], site[1])


def _refuse(e: Edit, h, item) -> None:
    from palladion.ir.diagnostics import DiagnosticError

    from .handle import _NOT_RECORDED, _RECORDED_AS

    what = f"`.{e.method} = ...`" if e.prop else f"{e.method}(...)"
    name = _spoken(item) + (f" {item.key!r}" if getattr(item, "key", None) is not None else "")
    at = f" at {item.site[0].rsplit('/', 1)[-1]}:{item.site[1]}" if item.site and item.site[1] > 0 else ""
    if e.members:
        how = ("change its members before the first animation of it is made; where Manim's group loses or gains a "
               "member at that point, animate the members themselves there (`FadeOut(*rest)` for what remains)")
    elif e.method in _NOT_RECORDED:
        how = _NOT_RECORDED[e.method].replace("before the timeline names it", "before the first animation of it is "
                                                                              "made")
    elif e.prop and e.method not in _RECORDED_AS:
        how = f"set `mob.{e.method}` before the first animation of it is made"
    else:
        form = _RECORDED_AS.get(e.method, f"{e.method}(...)")
        how = (f"make the edit before the {_spoken(item)} is made; for a change at that point of the timeline, "
               f"put `mob.animate(run_time=0).{form}` there among its items, or write the scene with `s.play(...)`, "
               "where an edit belongs to the play after it")
    raise DiagnosticError(
        "BASE_EDIT_AFTER_TIMELINE",
        f"{what} edits the base of {h!r} after the {name}{at} was made to animate it, and the timeline plays that "
        f"animation: every animation plays from the base, so the edit changes the object from the first frame, where "
        f"Manim changes it at this line. {how[0].upper()}{how[1:]}.", e.site[0], e.site[1])


__all__ = ["name", "record", "check"]
