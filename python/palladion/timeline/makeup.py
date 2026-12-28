"""What an object is made of since a change of its shape: one rule for the film and for the script's lines.

A `Transform` pairs the parts of two objects (`morph.family`), and where the second has more of them the first is drawn as more parts
than the script gave it: what the change drew beside one is a part of the whole, which no name of the script's means. The next change,
a read of the whole, a copy and an edit all go by the parts it has by then. The film (`shapes.Shapes`) asks in time, as each animation
finds the object; a line of the script (`script_state.ScriptState`) asks once the plays so far are over. Both keep a `Makeup`, take what
a change leaves from `Makeup.give`, and members that a line adds or takes out from `Makeup.parts`.
"""

from __future__ import annotations

from dataclasses import dataclass

from palladion.morph.family import copies, regrouped


@dataclass(eq=False)
class Outline:
    """What draws a member of a family that has points. `itself`: the object's own node does; `there`: it is seen when the change is
    over; `shows`: whose outline it is then; `by`: what the change draws it by."""

    itself: bool
    there: bool
    shows: object = None
    by: object = None


@dataclass(eq=False)
class Made:
    """What an object is made of once the change `by` has begun: whether it draws an outline `itself`, while that runs and after it, and
    `parts`, `(what is there, whether it still is when that is over)` each, None of a part of the object's own that has become nothing.
    `nothing`, of such a part: what drew it. `edits`, which replacements had changed its members by then; `shows`, whose outline it draws
    then; `text`, at a line of the script: the text that it is drawn as, whose letters nothing asked for. `whole`: it was taken over as one
    shape (`Makeup.take_over`)."""

    by: object
    itself: tuple
    parts: tuple
    edits: frozenset = frozenset()
    shows: object = None
    nothing: object = None
    text: object = None
    whole: bool = False


class Makeup:
    def __init__(self):
        self.of: dict[int, list[Made]] = {}  # an object's id -> what it is made of, in time
        self.more: dict[int, object] = {}  # by its id, each part that no name of the script's means

    def last(self, h) -> Made | None:
        return its[-1] if (its := self.of.get(id(h))) else None

    def give(self, tree, by, draws, stands, *, keeps: bool = True, real=lambda h: h, edits=lambda h: frozenset(), text=lambda m: None) -> None:
        """What the objects of `tree`, the aligned family of the one that `by` changes, are made of from here on: a handle stands for its
        first occurrence, and each copy that the alignment made is a part more. `draws(m)`: the `Outline` of a member with points;
        `stands(m, its parts)`: what stands for a part that is no object of the script's. `keeps`: not one that comes back to its own shape."""
        copied = copies(tree)

        def go(m) -> tuple:
            """`(what stands for it, whether it is there when the change is over)`."""
            of, kids = draws(m) if m.points else None, tuple(map(go, m.kids))
            stays = of is not None and of.there
            if id(m) in copied:
                out = stands(m, [k for k, _ in kids])
                self.more[id(out)] = out
                if kids:
                    self.of.setdefault(id(out), []).append(Made(by, (of is not None, stays), kids, shows=of and of.shows))
                return out, stays or any(there for _, there in kids)
            h = real(m.handle)
            if m.of is not None and of is None and not kids:
                return h, None  # it had no part in this
            own = of is not None and of.itself
            if of is not None and not own:  # another node draws it
                out = stands(m, [])
                self.more[id(out)], kids = out, ((out, stays), *kids)
            self.of.setdefault(id(h), []).append(Made(
                by, (own, own and stays or of is not None and not keeps), kids, edits(h), of.shows if own else None,
                of.by if own and keeps and not stays and not m.kids else None, text(m)))
            return h, stays or any(there for _, there in kids) or not m.kids and of is None or None

        go(tree)

    def take_over(self, h, by, whole: tuple, members, edits=frozenset(), itself: bool = False) -> None:
        """What `h` is made of once `by` has taken it over as one shape: of `whole`, none of which a name of the script's means, and of none of the
        `members` it had. `itself`: it draws an outline too."""
        self.more.update((id(x), x) for x in whole)
        had = {id(m): (m, False) for m in (*h._submobjects, *members)}
        self.of.setdefault(id(h), []).append(Made(by, (itself, itself), (*had.values(), *((x, True) for x in whole)), edits, whole=True))

    def parts(self, made: Made, now=None, *, over: bool = True, gone: bool = False) -> tuple:
        """The parts of an object that is `made` so, with the members `now` where these are not those it had then: what a change drew
        beside a member stays, over what it lay over. `over`: whether the change is; `gone`: also those of its own that it left as nothing."""
        its = made.parts if now is None else self.regrouped(made, now)
        return tuple(m for m, there in its if there or gone and there is None or not over and not made.whole)

    def regrouped(self, made: Made, now) -> tuple:
        there = {id(m): x for m, x in made.parts}
        return tuple((m, there.get(id(m), True)) for m in regrouped([m for m, _ in made.parts], now, lambda m: id(m) in self.more))


__all__ = ["Made", "Makeup", "Outline"]
