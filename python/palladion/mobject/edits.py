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

A typeset whose glyphs are declared draws each glyph with that glyph's own paint, and its own
node draws nothing (`glyphs.typeset._settle_own_paint`; the engine inherits no colour). A
paint that varies, written on that node (`num.node.fill_color = (r, g, b)`), never shows, so
it is refused at the hand-over (`_check_typeset_paint`), naming the glyph nodes, where it
draws. Only a varying one: a constant there is also what a valid `set_color_by_tex` that
painted every part leaves, and an item made before it catches its write (`snapshot`).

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


def name(handles) -> None:
    """An item names `handles`: each with its family records its base edits from now on."""
    from .handle import Mobject
    from .membership import reachable

    for h in reachable([h for h in handles if isinstance(h, Mobject)]):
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
    from .handle import Mobject, _QUIET
    from .membership import reachable

    if _QUIET[0]:
        return
    try:
        handles = [h for h in item._handles() if isinstance(h, Mobject)]
    except Exception:  # noqa: BLE001 - an item that cannot name its handles yet: nothing to keep
        return
    kept = []
    for h in reachable(handles):
        node = h.__dict__.get("node")
        if node is not None:
            kept.append((h, node, _paint(node)))
    item.__dict__["_paint_at_made"] = kept


def _paint(node) -> dict:
    props = getattr(node, "_props", None)
    if props is None:
        return {}
    out = {}
    for name in PAINT:
        prop = getattr(type(node), name, None)
        pid = getattr(prop, "pid", None)
        if pid is not None and pid in props:
            out[name] = props[pid]
    return out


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
    from .membership import reachable

    first = None
    items = scene._timeline_items()
    for item in items:
        made = item.__dict__.get("_made")
        if made is None:
            continue
        for h in reachable(list(item._handles())):
            for e in h.__dict__.get("_edits", ()):
                if e.seq > made and (first is None or e.seq < first[0].seq):
                    first = (e, h, item)
    if first is not None:
        _refuse(*first)
    _check_typeset_paint(scene)
    for item in sorted((it for it in items if "_paint_at_made" in it.__dict__), key=lambda it: it._made):
        for h, node, before in item.__dict__["_paint_at_made"]:
            now = _paint(node)
            for name in PAINT:
                if name in before or name in now:
                    if name not in before or name not in now or not _same(before[name], now[name]):
                        _refuse_node(h, node, name, item)


# A typeset's own paint that its node holds and no glyph draws (`_check_typeset_paint`).
_TYPESET_PAINT = ("fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width")


def _varies(v) -> bool:
    from .values import fold, is_expr

    for c in v if isinstance(v, tuple) else (v,):
        try:
            if is_expr(fold(c)):
                return True
        except Exception:  # noqa: BLE001 - what cannot be folded to a number varies
            return True
    return False


def _check_typeset_paint(scene) -> None:
    """A varying paint on the node of a typeset whose glyphs are declared, which no glyph
    holds: it draws nothing (the module's docstring)."""
    from .membership import reachable

    for h in reachable(list(scene._handles) + scene._timeline_handles()):
        glyphs = h.__dict__.get("_glyphs")
        node = h.__dict__.get("node")
        if not glyphs or node is None:
            continue
        own = _paint(node)
        for prop in _TYPESET_PAINT:
            v = own.get(prop)
            if v is None or not _varies(v):
                continue
            if any(repr(_paint(g.node).get(prop)) == repr(v) for g in glyphs if getattr(g, "node", None) is not None):
                continue
            _refuse_typeset_paint(h, node, prop, v)


def _refuse_typeset_paint(h, node, prop: str, v) -> None:
    from palladion.ir.diagnostics import DiagnosticError

    file, line = call_site()
    # When the SDK has a public form for a colour that varies, given to a family (C3's #8, which
    # must paint a typeset's glyphs: `num.set_fill(<varying colour>)`), name it here in place of
    # the loop over the glyph nodes.
    raise DiagnosticError(
        "TYPESET_NODE_PAINT_UNDRAWN",
        f"{h!r}'s node ({type(node).__name__} node{_key(node)}) holds a {prop} that varies ({repr(v)[:120]}), and "
        f"a typeset whose glyphs are declared draws each glyph with that glyph's own paint: its own node draws "
        f"nothing, so this {prop} never shows. Write it on each glyph's node, where it draws: "
        f"`for g in mob.submobjects: g.node.{prop} = ...`.", file, line)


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
