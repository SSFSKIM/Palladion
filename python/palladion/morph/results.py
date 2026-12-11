"""A `Transform`'s results as handles (C3 AD15; V5): what its source stands for after it.

`Transform(a, b)` leaves, in `a`'s place, one result per aligned pair: the pair's Morph
node, held at its end (V2's held endpoint; schema 21 keeps paint written after it). Together
they have `a`'s tree as Manim's alignment leaves it, groups and padding at each level.
`results(t)` is that tree as handles (`Result`), so a later morph that is handed them as
its source (V3's lens answers that a source stands for them, `lens.stands_for`) aligns
them as Manim's second play aligns what the first left: `family.tree` reads it as it reads
any family, and each leaf's node is the earlier morph's, which the build reads as an
endpoint held at its end.
"""

from __future__ import annotations


class Result:
    """A member of a `Transform`'s results: pair `index`'s Morph node `node`, held at its
    end, with the members `kids` (a group of the aligned tree has no index and no node).
    It has its own points where it has a node: the morph's aligned terminal geometry."""

    def __init__(self, transform, index: int | None, node, kids=()):
        self.transform, self.index, self.node, self.kids = transform, index, node, list(kids)

    @property
    def submobjects(self) -> list:
        return self.kids

    def _has_own_points(self) -> bool:
        return self.index is not None

    def paint(self, prop: str):
        """The paint `prop` the bake holds at the morph's last progress: the pair's two
        ends' values where the bake samples them, at the progress the rate function ends
        on (its final value), as the bake interpolates them; None where an end's value is
        not a number."""
        pairs = self.transform._ready()
        pr = pairs[self.index]
        r = float(self.transform._progress(1.0, self.index, len(pairs)))
        s, e = self._sampled(pr.source, prop), self._sampled(pr.target, prop)
        if isinstance(s, tuple) and isinstance(e, tuple):
            if not all(isinstance(x, (int, float)) for x in (*s, *e)):
                return None
            return tuple((1 - r) * float(x) + r * float(y) for x, y in zip(s, e, strict=True))
        if isinstance(s, (int, float)) and isinstance(e, (int, float)):
            return (1 - r) * float(s) + r * float(e)
        return None

    def _sampled(self, end, prop: str):
        """An end's paint `prop` as the earlier bake samples it: its authored value where
        no clip writes it, else the value the timeline holds when the transform starts
        (`Compiler.held`), which is the value at its end too, since its target holds still
        while it plays and its source is read at its start; refused where the compile
        cannot prove that value."""
        from .morphing import _paint_of

        node = None if end.point or isinstance(end.handle, Result) else getattr(end.handle, "node", None)
        if node is None or not node.clips(prop):
            return _paint_of(end, prop)
        t = self.transform
        compiler = t.__dict__.get("_compiler")
        got = None if compiler is None else compiler.held(node, prop, at=t._held_at)
        if got is None:
            what = type(t).__name__
            raise NotImplementedError(
                f"{what}{at(t)}: an animation changes the {prop} of {end.handle!r}, an end of it, to a value the "
                "compile cannot prove where the morph samples it (an expression, a spring, or a clip the timeline "
                f"does not order against it), and a later {what} of its source starts from that paint. Change it "
                f"with a plain animation the Sequential plays before the {what}.")
        return got[0] if len(got) == 1 else tuple(got)

    def __repr__(self) -> str:
        t = self.transform
        what = "the result" if self.index is None else f"the result {self.index}"
        return f"{what} of {type(t).__name__}{at(t)} (of {t.mobject!r})"


def results(t) -> Result:
    """`t`'s results as one handle: `t`'s aligned source tree (groups and padding as
    Manim's alignment leaves them), each member with points the `Result` of its pair, in
    Manim's order (pre-order, as `family._with_points` zips them)."""
    nodes, count = t._nodes, [0]

    def walk(m) -> Result:
        index = None
        if m.points:
            index = count[0]
            count[0] += 1
        kids = [walk(k) for k in m.kids]
        return Result(t, index, None if index is None else nodes[index], kids)

    out = walk(t._aligned)
    if count[0] != len(nodes):
        raise AssertionError(f"internal: {type(t).__name__}'s results tree and its {len(nodes)} pairs differ")
    return out


def at(item) -> str:
    """` at file:line` of `item`'s site, where it has one."""
    site = getattr(item, "site", None)
    return f" at {site[0]}:{site[1]}" if site is not None and site[1] > 0 else ""


__all__ = ["Result", "at", "results"]
