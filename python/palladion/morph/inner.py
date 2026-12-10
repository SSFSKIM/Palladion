"""What a morph refuses of an end drawn inside an owner (C3 V5 M3, on V3's inner
replacement, #167): the kernel lets a replacement's source be a part drawn inside an
owner, its handle taking the outermost owner's slot (`timeline/presence.py`), and refuses
what that handle cannot carry. A morph meets those cases first, so it refuses them in its
own terms, naming a rewrite that builds:

- a drawn leaf on an in-world card (or 3D content), by the nearest embedding set (the
  leaf's own or an owner's, as the evaluator reads it): a morph's node is drawn on the
  screen, among the scene's own objects, and a camera places the card, so the two have
  no fixed relation (`refuse_on_card`, at the hand-over, on the aligned ends). A fade
  draws its source's own nodes and a copy of its target, so there only a leaf whose card
  comes from an owner outside the faded handle is refused: the part leaves the plane its
  owner gives it, where a node that sets its own embedding keeps it;
- a replaced end whose owners' opacity is not 1 when the morph starts: the morph node is
  drawn among the scene's own objects, without the owners' opacity
  (`refuse_translucent_owner`, once the clips are written, when the timeline's held
  opacity is known);
- an animation of the owner after a `ReplacementTransform` of its part: Manim's clean-up
  (`Scene.replace`) makes the target one of the owner's members, so a later `FadeOut`,
  move or recolour of the owner acts on the target too, where here the target is drawn
  among the scene's own objects and would stay behind (`refuse_owner_after`).

A deferred introduction of the owner (a Succession whose cleanup brings it on after the
morph took the part off) is the kernel's refusal, which already names the morph and the
`Sequential` that plays the two as two plays do.
"""

from __future__ import annotations

from palladion.core import Group as CoreGroup
from palladion.core import Node
from palladion.mobject.handle import family_nodes
from palladion.mobject.membership import _is_root

_CARDS = (Node.EMBEDDINGS["planar_in_world"], Node.EMBEDDINGS["curve_3d"])


def _name(n) -> str:
    return n.type_name if n.key is None else f"{n.type_name} {n.key!r}"


def _inside(handle, what: str) -> list:
    """The nodes of `handle` drawn inside an owner the handle does not hold."""
    nodes = family_nodes([handle], what)
    ids = {id(n) for n in nodes}
    return [n for n in nodes if n.parent is not None and not _is_root(n.parent) and id(n.parent) not in ids]


def _owners(handle, what: str) -> list:
    """The nodes `handle` is drawn inside and does not hold, innermost first."""
    nodes = family_nodes([handle], what)
    held = {id(n) for n in nodes}
    out = []
    for n in nodes:
        p = n.parent
        while p is not None and not _is_root(p) and id(p) not in held:
            held.add(id(p))
            out.append(p)
            p = p.parent
    return out


def _subtrees(handle, what: str) -> list:
    """Every node `handle` draws: its family's nodes and what each owns."""
    out, seen = [], set()
    stack = list(reversed(family_nodes([handle], what)))
    while stack:
        n = stack.pop()
        if id(n) in seen:
            continue
        seen.add(id(n))
        out.append(n)
        stack.extend(reversed(list(n.children)))
    return out


def front_of(handle, what: str) -> list:
    """The handles of `handle`'s family that a bring to the front may place: the whole
    handle, or where some of it is drawn inside an owner it does not hold (placing that
    would lift the owner, its other members too), the largest members drawn outside one."""
    inside = {id(n) for n in _inside(handle, what)}
    if not inside:
        return [handle]
    out = []

    def walk(h) -> None:
        if not any(id(n) in inside for n in family_nodes([h], what)):
            out.append(h)
        elif not h._owns_members():  # an owner drawn inside one: its members with it
            for m in h.submobjects:
                walk(m)

    walk(handle)
    return out


def refuse_on_card(anim, handle, role: str, *, own: bool = False, leaf=None) -> None:
    """Refuses `anim` whose `role` end `handle` draws a leaf on an in-world card or as 3D
    content, by the nearest embedding set (the leaf's own or an owner's, the evaluator's
    rule; a leaf that sets `screen` itself is drawn on the screen). `own`: allow an
    embedding set by a node `handle` holds (a fade draws those nodes where they are).
    `leaf`, the member named (a morph's aligned end), else `handle`."""
    if handle is None:
        return
    what = type(anim).__name__
    drawn = _subtrees(handle, what)
    mine = {id(n) for n in drawn}
    for n in drawn:
        if isinstance(n, CoreGroup):
            continue  # a group draws nothing of its own
        a = n
        while a is not None and not _is_root(a) and a.embedding == Node.EMBEDDINGS["inherit"]:
            a = a.parent
        if a is None or _is_root(a) or a.embedding not in _CARDS or (own and id(a) in mine):
            continue
        named = handle if leaf is None else leaf
        planar = a.embedding == Node.EMBEDDINGS["planar_in_world"]
        if a is n:
            where = "on an in-world card of its own" if planar else "as 3D content"
        else:
            where = f"on the in-world card {_name(a)}" if planar else f"as 3D content of {_name(a)}"
        drawn_as = "is drawn" if n is named.node else f"draws {_name(n)}"
        if own:
            why = (f"and {what} moves each end onto the other's place and draws a copy of its target among the "
                   "scene's own objects, on the screen, where a camera places that, so the two have no fixed "
                   "relation")
        else:
            why = (f"and what {what} draws is drawn on the screen, among the scene's own objects, where a camera "
                   "places that, so the two have no fixed relation")
        raise NotImplementedError(
            f"{what} at {anim.site[0]}:{anim.site[1]}: its {role} {named!r} {drawn_as} {where}, {why}. Morph "
            "shapes drawn on the screen, or fade instead: FadeOut of the source and "
            "FadeIn of the target, in a Sequential, each drawn where it is")


def refuse_translucent_owner(anim, handle, compiler, item, role: str = "source") -> None:
    """Refuses `item` (playing `anim`) whose replaced `handle`, its `role` end, is drawn
    inside an owner whose opacity, held when it starts, is not 1."""
    what = type(item).__name__
    for a in _owners(handle, what):
        held = compiler.held(a, "opacity", at=item)
        if held == (1.0,):
            continue
        value = "not a number known at compile" if held is None else f"{held[0]:g}"
        bring = (f"Bring {_name(a)} to opacity 1 before {what} starts (author it at 1, or start {what} after a "
                 f"fade-in of {_name(a)} ends, in a Sequential)")
        at = f"{what} at {item.site[0]}:{item.site[1]}"
        if role == "target":
            raise NotImplementedError(
                f"{at} morphs into {handle!r}, drawn inside {_name(a)}, whose opacity when it starts is {value}: the "
                f"morph is drawn among the scene's own objects, without {_name(a)}'s opacity, where Manim draws the "
                f"target in its place inside the owner. {bring}, or morph into a target not drawn inside an owner")
        if not anim._cleanup_replaces:  # a matching's morphs: Manim's clean-up adds the target on its own
            raise NotImplementedError(
                f"{at} morphs {handle!r}, drawn inside {_name(a)}, whose opacity when it starts is {value}: the "
                f"morph is drawn among the scene's own objects, without {_name(a)}'s opacity, where Manim draws the "
                f"parts in their places inside the owner. {bring}")
        whole = "" if isinstance(a, CoreGroup) else f", morph {_name(a)} itself"  # a group's node has no points
        raise NotImplementedError(
            f"{at} replaces {handle!r}, drawn inside {_name(a)}, whose opacity when it starts is {value}: the morph "
            f"and its target are drawn among the scene's own objects, and the target, which Manim leaves in the "
            f"part's place inside the owner, would arrive without {_name(a)}'s opacity. {bring}{whole}, or keep the "
            f"part and morph a copy of it: TransformFromCopy(part, target)")


def refuse_owner_after(anim, compiler, item) -> None:
    """Refuses an animation of an owner `anim`'s replaced source is drawn inside, not
    ordered before `item` (which plays `anim`), that does not also act on what holds the
    part's place then: the target, or what a later replacement of it put in its place
    (Manim's `Scene.replace` makes each one of the owner's members), none where a removal
    took it off."""
    from palladion.timeline.animation import Animation
    from palladion.timeline.composition import AnimationGroup

    what = type(item).__name__
    owners = {id(n): n for n in _owners(anim._replaced(), what)}
    if not owners:
        return
    arriving = anim._arriving()
    later = [x for x in compiler.items if isinstance(x, Animation) and x is not item
             and not _within(compiler, item, x) and not _within(compiler, x, item) and not compiler.before(x, item)]
    for other in later:
        if isinstance(other, AnimationGroup):
            continue  # its members are asked in turn
        subjects = {id(n) for n in other.subjects()}
        if not any(k in subjects for k in owners):
            continue
        after = compiler.before(item, other)
        if not after and any(id(n) in owners for h in other.introduces() for n in family_nodes([h], what)):
            continue  # brings the owner on beside the morph: its opacity is `refuse_translucent_owner`'s
        holder = arriving  # what holds the part's place when `other` starts
        for x in later:
            if holder is None or x is other or isinstance(x, AnimationGroup) \
                    or not (compiler.before(item, x) and compiler.before(x, other)):
                continue
            nodes = {id(n) for n in family_nodes([holder], what)}
            if getattr(x, "_cleanup_replaces", False) and {id(n) for n in family_nodes([x._replaced()], what)} \
                    == nodes:
                holder = x._arriving()
            elif any(id(n) in nodes for h in x.removes() for n in family_nodes([h], what)):
                holder = None
        if holder is None:
            continue
        deferred = any(isinstance(g, AnimationGroup) and not compiler.before(g, other)
                       for g in _holders(compiler, item))  # the morph's clean-up waits for its group's end
        if after and not deferred and all(id(n) in subjects for n in family_nodes([holder], what)):
            continue  # Manim's clean-up made it a member of the owner before `other` began, and `other` names it
        owner = next((h for h in other.mobjects if any(id(n) in owners for n in family_nodes([h], what))), None)
        while owner is not None and (owner.node is None or id(owner.node) not in owners):  # the owner itself
            inner = [m for m in owner.submobjects if any(id(n) in owners for n in family_nodes([m], what))]
            if not inner:
                break
            owner = inner[0]
        named = repr(owner) if owner is not None else _name(next(owners[k] for k in owners if k in subjects))
        o = type(other).__name__
        raise NotImplementedError(
            f"{o} at {other.site[0]}:{other.site[1]} acts on {named}, inside which {what} at "
            f"{item.site[0]}:{item.site[1]} put {holder!r} in the place of its part: Manim's clean-up "
            f"(Scene.replace) makes {holder!r} one of the owner's members, so {o} acts on it too, and here it is "
            f"drawn among the scene's own objects, apart from the owner, so it would stay as it is. Name it with the "
            f"owner, Group(owner, target) in place of the owner, in an animation played after {what} in a "
            "Sequential (a group cleans its members up at its own end, after its later members begin)")


def _holders(compiler, item) -> list:
    """The timeline items that hold `item`, innermost first."""
    out, x = [], compiler.places[id(item)].parent
    while x is not None:
        out.append(x)
        x = compiler.places[id(x)].parent
    return out


def _within(compiler, inner, outer) -> bool:
    """Whether timeline item `outer` holds `inner`."""
    return any(x is outer for x in _holders(compiler, inner))


__all__ = ["front_of", "refuse_on_card", "refuse_owner_after", "refuse_translucent_owner"]
