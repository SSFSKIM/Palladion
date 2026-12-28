"""What becomes of who goes along with what (`cup.attach_to(hand)`) at a moment at which something takes another's place: one answer,
for the film (`carried.py`) and for a line of the script (`along.py`).

All that changes at one moment changes what was there before it, together. Two hands that change places have changed them once,
in whatever order the play lists them."""

from __future__ import annotations

from dataclasses import dataclass, field

from palladion.animation.attach import holder, tops
from palladion.mobject.values import is_expr

from .led import above
from .members import _said, each, which
from .named_order import is_flat


@dataclass(eq=False, slots=True)
class After:
    """What becomes of `own`, which goes along with `by`. `now` and `its`: what stands for `by` from then on, and all that draws of
    that; `by_what`: the item that puts it there. `takes`: `(what draws and takes its own place, by which item)`. `ends`: one thing
    stands for the two. `why`: `(why it can't be done, the item)`."""

    own: object
    by: object
    now: object
    its: list
    by_what: object = None
    takes: list = field(default_factory=list)
    ends: bool = False
    why: tuple | None = None


def after(held: list[tuple], changes: list) -> list[After]:
    """`held`: `(what draws and goes along, what it goes along with, all that draws of that)` before the moment. `changes`: all of
    `members.Change` that come at it."""
    changes, out = [c for c in changes if c.went], []
    with_what = {id(own): by for own, by, _ in held}

    def now(h) -> list:
        target = next((t for c in changes if (t := c.instead(h)) is not None), None)
        return [h] if target is None else each(target)

    for own, by, its in held:
        x = After(own, by, by, its)
        out.append(x)
        ways = [c for c in changes if c.instead(by) is not None]
        if ways and (comes := holder(now(by)[0])) is not None and comes is not by:
            x.now, x.by_what = comes, ways[0].item
        if x.now is not by or any(c.instead(h) is not None for c in changes for h in its):
            x.its = list({id(d): d for h in its for t in now(h) for d in t.get_family() if d.node is not None}.values())
        for change in changes:
            if (target := change.instead(own)) is None:
                continue
            went = next((went for went, those, _ in change.several if id(own) in those), ())
            if id(by) in went:
                x.ends = True
                continue
            if any(i != id(by) and (i not in with_what or with_what[i] is not by and id(with_what[i]) not in went) for i in went):
                x.why = x.why or (f"puts {which(target)} in the place of {which(own)}, which goes along with {which(by)}, and of more "
                                  "that does not. Replace each by itself, or end that before (`x.detach()`)", change.item)
            x.takes += [(d, change.item) for t in each(target) for d in tops(t)]
        if len(ways) > 1 and not x.takes:
            x.why = x.why or (
                f"and {_said(ways[0].item)} each put something in the place of {which(by)}, with which {which(own)} goes along, and each "
                "goes its own way, so there is none for that to go. Replace it by a group of the two in one animation, or end that "
                "before (`x.detach()`)", ways[1].item)
    return out


def in_space(nodes) -> bool:
    """Whether how far one of `nodes` lies in depth is seen: of a solid, and of what is drawn in something that leaves the picture's plane.
    What goes along with a flat shape of the picture has no part in a z that only the shape's points say."""
    def leaves(n) -> bool:
        z, (qx, qy, *_) = n.base("translation")[2], n.base("rotation")
        return any(is_expr(v) or abs(v) > 1e-12 for v in (z, qx, qy))

    return any(not is_flat(n) or any(map(leaves, (x for x in above(n) if "rotation" in x.property_names().values()))) for n in nodes)


__all__ = ["After", "after", "in_space"]
