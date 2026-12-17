"""Base edits made after an animation of the same family (C3 V3; BASE_EDIT_AFTER_ITEM, a
warning).

A handle's base is where the timeline starts from: every animation of it plays from the base,
whenever the script made the animation. So a base edit (a value, a style, a place, a change of
members) written after an animation of its family is made shows from the first frame. Where
the author meant it before that animation, that is right; where they meant it at that point
of the timeline, as Manim's edit between two plays is, it is not, and the making order cannot
tell the two apart (a timeline assembled after its edits looks like a list of plays). So the
edit is named, never refused, in the timeline form (a scene that plays handles an edit at its
own line). A handle is still refused once a timeline item takes it (`handle.take`).

So each base edit the guard lets through is recorded (`record`, from `handle._guard_edit`) with
the making order the items share (`making_order.SEQ`; an item takes its number when its
construction ends, `timeline.animation.Item`), on the handles an item has named (`name`: the
families of what an item is given, members of a named group and groups holding a named member
alike, since a family's edits reach each of its members; a view as its real handle, a lazy
selection's members unresolved); a handle no item named records nothing, at no cost. At the
hand-over (`check`), an edit recorded on a handle an item of the timeline names, made after that
item, is named at the edit's line, once per line and item, with the two remedies, each of which
builds with no warning: the edit before the first animation of it is made, or a zero-length
item at that point. An animation made and never played names nothing.

A write on a node itself (`m.node.fill_color = ...`) goes through no handle, so each item
also keeps, as its construction ends (`snapshot`), the paint its subjects' nodes hold
(`PAINT`); a node whose paint differs at the hand-over was written after the item, and is named
at the item's line, which is the nearest one known (the write has none). The SDK's own writes
are not the author's: a hand-over that builds is the base the next one starts from (an item's
`_prepare` writes nodes, `handed_over`), and a typeset whose glyphs were declared since the
item is skipped (declaring moves its own paint onto its node).
"""

from __future__ import annotations

from palladion.expr import call_site

from .making_order import SEQ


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


def _flat(handles) -> list:
    """`handles` with a list or tuple among them (an argument of an item or a chain) opened."""
    out = []
    for h in handles:
        if isinstance(h, (list, tuple)):
            out.extend(_flat(h))
        else:
            out.append(h)
    return out


def name(handles) -> None:
    """An item names `handles`: each with its family records its base edits from now on."""
    for h in _family(_flat(handles)):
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
    """As `item`'s construction ends: every handle it names (`item._handles()`: its subjects
    and what it only reads, a spotlight's or a fade's `target_position`) is named, and the
    paint of their nodes kept, to tell a node write made after it (`check`). Not for an item
    the SDK makes at the hand-over."""
    from .handle import _QUIET

    if _QUIET[0]:
        return
    try:
        family = _family(_flat(list(item._handles())))
    except Exception:  # noqa: BLE001 - an item that cannot name its handles yet: nothing to keep
        return
    for h in family:
        h.__dict__["_named"] = True
    item.__dict__["_paint_at_made"] = _kept(family, walked=True)


def _kept(handles, *, walked: bool = False) -> list:
    """(handle, node, its paint, whether its glyphs are declared) for each node `handles` reach."""
    kept = []
    for h in handles if walked else _family(handles):
        node = h.__dict__.get("node")
        if node is not None:
            kept.append((h, node, _paint(node), _declared(h)))
    return kept


def _declared(h) -> bool:
    """Whether `h` is a typeset whose glyphs are declared: declaring them moves its own paint
    onto its node (`glyphs.typeset._settle_own_paint`), a write of the SDK's."""
    return h.__dict__.get("_glyphs") is not None


# (id(node), paint property) -> (the node, weakly; the making order's place; the value): a paint
# property as a setter of a handle an item names last wrote it (`StyleMixin._set_paint`). That
# edit is named at its own line, so a change of the node it explains is not named again.
_SET: dict = {}


def paint_written(node, props) -> None:
    """A setter of a named handle wrote `props` of `node`'s paint (`StyleMixin._set_paint`)."""
    import weakref

    now = _paint(node)
    seq = next(SEQ)
    for prop in props:
        if prop in now:
            try:
                _SET[(id(node), prop)] = (weakref.ref(node), seq, now[prop])
            except TypeError:  # a node no weak reference reaches: its writes stay unexplained
                return


def _explained(node, prop: str, now, made: int) -> bool:
    """Whether `node.prop` holds what a named handle's setter, after the item was made, wrote."""
    got = _SET.get((id(node), prop))
    return got is not None and got[0]() is node and got[1] > made and _same(got[2], now)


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
    for key in [k for k, v in _SET.items() if v[0]() is None]:
        del _SET[key]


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


CODE = "BASE_EDIT_AFTER_ITEM"


class BaseEditWarning(UserWarning):
    """BASE_EDIT_AFTER_ITEM: `code`, and the message."""

    def __init__(self, message: str):
        self.code, self.text = CODE, message
        super().__init__(message)  # the args rebuild it (`type(w)(*w.args)`, as pytest-xdist does)

    def __str__(self) -> str:
        return f"{self.code}: {self.text}"


def check(scene) -> None:
    """Names, at its line, each base edit made after an item of `scene`'s timeline that names
    the edited handle (once per edit line and item: the earliest such item), then each node
    paint written after such an item, at the item's line (the module's docstring). A scene
    that plays handles an edit at its own line, so it is not asked here."""
    if getattr(scene, "_plays", None):
        return
    items = scene._timeline_items()
    found: dict = {}  # (edit line, id(item)) -> (edit, handle, item), in making order
    first, private = _uses(scene, items)
    for e, h, item in sorted(_after(first), key=lambda x: (x[0].seq, x[2]._made_seq)):
        if id(h) in private:
            continue
        found.setdefault((e.site, id(item)), (e, h, item))
    for e, h, item in found.values():
        _warn(e, h, item)
    said = set()
    for item in sorted((it for it in items if "_paint_at_made" in it.__dict__), key=lambda it: it._made_seq):
        for h, node, before, declared in item.__dict__["_paint_at_made"]:
            if id(h) in private:
                continue
            if _declared(h) != declared:  # its glyphs declared since: the SDK moved its paint onto its node
                continue
            now = _paint(node)
            for name in PAINT:
                if (name in before or name in now) and (id(node), name) not in said and (
                        name not in before or name not in now or not _same(before[name], now[name])):
                    said.add((id(node), name))
                    if name in now and _explained(node, name, now[name], item._made_seq):
                        continue  # a setter wrote it, and that edit is named at its own line
                    _warn_node(h, node, name, item)


def _identities(family):
    for h in family:
        yield id(h)
        if (node := h.__dict__.get("node")) is not None:
            yield id(node)  # a second handle can draw the same node


def _uses(scene, items):
    """The earliest item naming each edited handle, and any private destination poses.

    MoveToTarget and Restore read their copy at play time in Manim too: editing it after
    making the item changes the destination, not the first frame. Only exempt a whole
    pose that neither the scene nor any item uses otherwise, even through a member. A group
    or wrapper uses what it names itself, not what its members name (each is an item here).
    """
    from palladion.morph.transform import MoveToTarget, Restore
    from palladion.timeline.composition import AnimationGroup
    from palladion.timeline.owners import _operands

    poses = {id(it): _family([it.target_mobject]) for it in items if isinstance(it, (MoveToTarget, Restore))}
    exposed = set(_identities(_family(scene._handles))) if poses else set()
    first: dict = {}  # id(handle) -> (handle, the earliest item naming it)
    for item in sorted((it for it in items if it.__dict__.get("_made_seq") is not None), key=lambda it: it._made_seq):
        try:
            family = _family(_flat(list(item._handles())))
        except Exception:  # noqa: BLE001 - an item that cannot name its handles: it names none
            poses.clear()  # cannot prove exclusive use
            continue
        if poses:
            if id(item) in poses:
                used = _family(item.mobjects)  # the source
            elif isinstance(item, AnimationGroup):
                used = _family([item.group, *_operands(item)])  # e.g. Circumscribe's subject
            elif item._stands_for() is not None:
                used = []  # ChangeSpeed delegates to the held animation
            else:
                used = family
            exposed.update(_identities(used))
        for h in family:
            if h.__dict__.get("_edits"):
                first.setdefault(id(h), (h, item))
    private = {id(h) for pose in poses.values() if exposed.isdisjoint(_identities(pose)) for h in pose}
    return first.values(), private


def _after(first):
    """Edits after a handle's earliest item, reading each handle's edits once."""
    for h, item in first:
        for e in h.__dict__["_edits"]:
            if e.seq > item._made_seq:
                yield e, h, item


def _key(node) -> str:
    key = getattr(node, "key", None)
    return f" {key!r}" if key else ""


def _value(node, prop: str) -> str:
    v = _paint(node).get(prop)
    return "unset" if v is None else repr(v)[:80]


def _spoken(item) -> str:
    from .animate import AnimationBuilder

    return "`.animate` chain" if isinstance(item, AnimationBuilder) else type(item).__name__


def _number(v):
    v = v[0] if isinstance(v, tuple) and len(v) == 1 else v
    return v if isinstance(v, (int, float)) and not isinstance(v, bool) else None


def _node_setter(h, node, prop: str) -> str | None:
    """The handle setter that writes `node.prop` alone, as a zero-length animation's call (its
    value in the setter's units: a node's stroke width is the handle's times STROKE_WIDTH_UNIT),
    or None where no setter writes it (a shape's own opacity: `node.opacity`)."""
    from .style import STROKE_WIDTH_UNIT

    v = _number(_paint(node).get(prop))
    num = (lambda x: "..." if x is None else f"{x:g}")
    if prop == "opacity":
        material = getattr(h, "_material", None)
        return f"set_fill(opacity={num(v)}, family=False)" if material is not None and material() else None
    if prop == "stroke_width":
        return f"set_stroke(width={num(None if v is None else v / STROKE_WIDTH_UNIT)}, family=False)"
    which, key = prop.split("_")
    return f"set_{'fill' if which == 'fill' else 'stroke'}({key}={num(v) if key == 'opacity' else '...'}, family=False)"


def _animates(item, h) -> bool:
    """Whether `item` acts on `h` (its node among the item's subjects), else it only
    references it (a spotlight's focus, a fade's `target_position`)."""
    subjects = getattr(item, "mobjects", None)
    if subjects is not None:
        try:
            if any(x is h for x in _family(_flat(list(subjects)))):
                return True
        except Exception:  # noqa: BLE001 - its subjects not walked: asked by node below
            pass
    node = h.__dict__.get("node")
    try:
        nodes = item.subjects()
    except Exception:  # noqa: BLE001 - an item that answers no subjects: said as acting on it
        return subjects is None
    return node is not None and any(n is node for n in nodes)


def _paints(h) -> bool:
    try:
        return bool(h._paints())
    except (AttributeError, TypeError):
        return False


def _warn_node(h, node, prop: str, item) -> None:
    import warnings

    name = _spoken(item)
    file, line = item.site if item.site and item.site[1] > 0 else call_site()
    setter = _node_setter(h, node, prop)
    v = _number(_paint(node).get(prop))
    shown = "..." if v is None else f"{v:g}"
    # A fade ends at 0 or at full opacity: where the write is partial, it says so (it draws otherwise).
    ends = "" if v in (0.0, 1.0) else f"; a fade ends at 0 or at full opacity, not at {shown}, so it draws otherwise"
    if setter is not None:
        at = f"give it to a zero-length animation there (`mob.animate(run_time=0).{setter}`)"
    elif _paints(h):
        at = ("no handle setter writes a shape's own opacity: give its paint that opacity there instead "
              f"(`mob.animate(run_time=0).set_opacity({shown}, family=False)`, which sets its fill's and its "
              "stroke's opacity apart, where the node's opacity scales them composited), or fade it there "
              f"(`FadeOut(mob)`, `FadeIn(mob)`{ends})")
    else:
        at = ("no handle setter writes the opacity of a node that draws nothing of its own: fade what it holds "
              f"there (`FadeOut(mob)`, `FadeIn(mob)`, which write the opacity of its nodes{ends})")
    acts = _animates(item, h)
    did = "was made to animate it" if acts else "was made, which references it,"
    what = "that animation" if acts else "that item"
    warnings.warn_explicit(BaseEditWarning(
        f"{h!r}'s node ({type(node).__name__} node{_key(node)}) has its {prop} written (`node.{prop} = ...`, "
        f"now {_value(node, prop)}) after the {name} at this line {did} and the timeline plays every item from "
        f"the node's base, so the write shows from the first frame, before {what}. To hold from the scene's "
        f"start, write it before the {name} is made; to start at a point of the timeline, {at}"),
        BaseEditWarning, file, line)


def _warn(e: Edit, h, item) -> None:
    import warnings

    from .handle import _NOT_RECORDED, _RECORDED_AS

    what = f"`.{e.method} = ...`" if e.prop else f"{e.method}(...)"
    name = _spoken(item) + (f" {item.key!r}" if getattr(item, "key", None) is not None else "")
    at = f" at {item.site[0].rsplit('/', 1)[-1]}:{item.site[1]}" if item.site and item.site[1] > 0 else ""
    acts = _animates(item, h)
    first = f"the first animation of {h!r}" if acts else f"the first item that references {h!r}"
    start = f"to hold from the scene's start, make the edit before {first} is made"
    if e.members:
        how = (f"{start}; to change them at a point of the timeline, animate the members themselves there "
               "(`FadeOut(*rest)` for what remains of the group, `FadeIn(x)` or `Add(x)` for one that joins)")
    elif e.method in _NOT_RECORDED:
        how = _NOT_RECORDED[e.method]
    elif e.prop and e.method not in _RECORDED_AS:
        how = f"set `mob.{e.method}` before the first animation of it is made"
    else:
        form = _RECORDED_AS.get(e.method, f"{e.method}(...)")
        how = f"{start}; to start at a point of the timeline, put `mob.animate(run_time=0).{form}` among the items there"
    did, that = ("was made to animate it", "that animation") if acts else ("that references it was made", "that item")
    warnings.warn_explicit(BaseEditWarning(
        f"{what} edits the base of {h!r} after the {name}{at} {did}, and the timeline plays {that} from the "
        f"base, so the edit shows from the first frame, before {that}. "
        f"{how[0].upper()}{how[1:]}"), BaseEditWarning, e.site[0], e.site[1])


__all__ = ["name", "record", "check", "BaseEditWarning", "CODE"]
