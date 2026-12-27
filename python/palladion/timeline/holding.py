"""What becomes of who goes along with what (`cup.attach_to(hand)`) at a moment at which something takes another's place or another
shape: one answer, for the film (`carried.py`) and for a line of the script (`along.py`).

All that changes at one moment changes what was there before it, together. Two hands that change places have changed them once,
in whatever order the play lists them."""

from __future__ import annotations

from dataclasses import dataclass, field

from palladion.animation.attach import holder, tops

from .members import _said, each, which


@dataclass(eq=False, slots=True)
class After:
    """What `own`, which goes along with `by`, does from a moment on. `now` and `its`: what it goes along with then, and all that
    draws of that; `by_what`: the item that puts it there, or gives `by` another shape. `takes`: `(what draws and takes its place, by
    which item)`. `both`: it and `by` change at this moment, so each goes there by itself and they go along from the end of that on.
    `ends`: one thing stands for the two. `why`: `(why it can't be done, the item)`."""

    own: object
    by: object
    now: object
    its: list
    by_what: object = None
    takes: list = field(default_factory=list)
    both: bool = False
    ends: bool = False
    why: tuple | None = None


def after(held: list[tuple], changes: list, shaped: list[tuple] = ()) -> list[After]:
    """`held`: `(what draws and goes along, what it goes along with, all that draws of that)` before the moment. `changes`: all of
    `members.Change` that come at it. `shaped`: `(an item, the ids of what it gives another shape)`."""
    changes, out = [c for c in changes if c.went], []
    with_what = {id(own): by for own, by, _ in held}
    shapes = {i: item for item, ids in shaped for i in ids}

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
        x.by_what = x.by_what or shapes.get(id(by))
        mine = [(c, t) for c in changes if (t := c.instead(own)) is not None]
        x.both = x.by_what is not None and bool(mine or id(own) in shapes)
        for change, target in mine:
            went = next((went for went, those, _ in change.several if id(own) in those), ())
            if id(by) in went:
                x.ends = True
                continue
            if any(i != id(by) and (i not in with_what or with_what[i] is not by and id(with_what[i]) not in went) for i in went):
                x.why = x.why or (f"puts {which(target)} in the place of {which(own)}, which goes along with {which(by)}, and of more "
                                  "that does not. Replace each by itself, or end that before (`x.detach()`)", change.item)
            x.takes += [(d, change.item) for t in each(target) for d in tops(t)]
        if len(ways) > 1 and not x.both:
            x.why = x.why or (
                f"and {_said(ways[0].item)} each put something in the place of {which(by)}, with which {which(own)} goes along, and each "
                "goes its own way, so there is none for that to go. Replace it by a group of the two in one animation, or end that "
                "before (`x.detach()`)", ways[1].item)
    return out


__all__ = ["After", "after"]
