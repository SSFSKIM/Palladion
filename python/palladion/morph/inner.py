"""What a morph refuses of an end drawn inside an owner (C3 V5 M3, on V3's inner
replacement, #167): the kernel lets a replacement's source be a part drawn inside an
owner, its handle taking the outermost owner's slot (`timeline/presence.py`), and refuses
what that handle cannot carry. A morph meets those cases first, so it refuses them in its
own terms, naming the morph's rewrite:

- an end drawn on an in-world card (or as 3D content): the morph, or `FadeTransform`'s
  pieces, are drawn on the screen among the scene's own objects, and a camera places the
  card, so the two have no fixed relation (`refuse_on_card`, at the hand-over);
- a replaced part whose owners' opacity is not 1 when the morph starts: the target
  arrives among the scene's own objects, without the owners' opacity, where Manim leaves
  it in the part's place inside the owner (`refuse_translucent_owner`, once the clips are
  written, when the timeline's held opacity is known).

A deferred introduction of the owner (a Succession whose cleanup brings it on after the
morph took the part off) is the kernel's refusal, which already names the morph and the
`Sequential` that plays the two as two plays do.
"""

from __future__ import annotations

from palladion.core import Node
from palladion.mobject.handle import family_nodes
from palladion.mobject.membership import _is_root

_CARDS = {Node.EMBEDDINGS["planar_in_world"]: "the in-world card", Node.EMBEDDINGS["curve_3d"]: "3D content"}


def _name(n) -> str:
    return n.type_name if n.key is None else f"{n.type_name} {n.key!r}"


def _inside(handle, what: str) -> list:
    """The nodes of `handle` drawn inside an owner the handle does not hold."""
    nodes = family_nodes([handle], what)
    ids = {id(n) for n in nodes}
    return [n for n in nodes if n.parent is not None and not _is_root(n.parent) and id(n.parent) not in ids]


def refuse_on_card(anim, handle, role: str) -> None:
    """Refuses `anim` whose `role` end `handle` is drawn on an in-world card or as 3D
    content: the nearest embedding set, the node's own or an owner's (the evaluator's
    rule)."""
    if handle is None:
        return
    what = type(anim).__name__
    for n in family_nodes([handle], what):
        a = n
        while a is not None and not _is_root(a) and a.embedding == Node.EMBEDDINGS["inherit"]:
            a = a.parent
        if a is not None and not _is_root(a) and a.embedding in _CARDS:
            raise NotImplementedError(
                f"{what} at {anim.site[0]}:{anim.site[1]}: its {role} {handle!r} is drawn on {_CARDS[a.embedding]} "
                f"{_name(a)}, and what {what} draws is drawn on the screen, among the scene's own objects, where a "
                "camera places the card, so the two have no fixed relation. Morph shapes drawn on the screen, or "
                f"fade instead: FadeOut of what is on {_name(a)} and FadeIn of the other end")


def refuse_translucent_owner(anim, handle, compiler, item) -> None:
    """Refuses `item` (playing `anim`) whose replaced `handle` is drawn inside an owner
    whose opacity, held when it starts, is not 1."""
    what = type(item).__name__
    for n in _inside(handle, what):
        a = n.parent
        while a is not None and not _is_root(a):
            held = compiler.held(a, "opacity", at=item)
            if held != (1.0,):
                value = "not a number known at compile" if held is None else f"{held[0]:g}"
                raise NotImplementedError(
                    f"{what} at {item.site[0]}:{item.site[1]} replaces {handle!r}, drawn inside {_name(a)}, whose "
                    f"opacity when it starts is {value}: the morph and its target are drawn among the scene's own "
                    f"objects, and the target, which Manim leaves in the part's place inside the owner, would arrive "
                    f"without {_name(a)}'s opacity. Bring {_name(a)} to opacity 1 before the morph, morph "
                    f"{_name(a)} itself, or keep the part and morph a copy of it: TransformFromCopy(part, target)")
            a = a.parent


__all__ = ["refuse_on_card", "refuse_translucent_owner"]
