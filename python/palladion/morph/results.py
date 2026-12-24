"""Drawable projections of a held morph. Geometry stays in the bake."""

from __future__ import annotations

from palladion.mobject.handle import Mobject


class Result(Mobject):
    """A pair as a handle for the duration of one compile."""

    _VECTOR = True
    _BOUNDARY_ANCHORS = True

    def __init__(self, transform, index, node):
        super().__init__(node)
        self.transform, self.index = transform, index
        for stand, i in transform._cast:  # what the two ends cast goes on with it
            if stand.node is node:
                for name in ("_casts", "_laid_under", "_laid_over"):
                    self.__dict__[name] = stand.__dict__[name]
                target = transform._ready()[i].target.handle
                self.__dict__["_said_casts"] = {} if target is None else target.__dict__.get("_said_casts", {})

    def _has_own_points(self):
        return True

    def _reveal(self, start, end):
        # A baked morph is a Path2D. Its trim works in the aligned curve
        # parameterization, not in that of a freshly constructed target.
        from palladion.mobject.vmobject import VMobject

        return VMobject._reveal(self, start, end)

    def _refuses_point_reads(self):
        return ("TRANSFORM_POINTS: a result's aligned points are baked after layout. "
                "Use ReplacementTransform and read the target's points.")

    # What it shows is the end the rate leaves it at, its target's look as a rule: it has a fill where that has.
    @property
    def _unfilled(self) -> bool:
        from palladion.mobject.animate import fills

        t = self.transform
        pr = t._ready()[self.index]
        r = float(t._progress(1.0, self.index, len(t._ready())))
        shown = [e.handle for e, share in ((pr.source, 1 - r), (pr.target, r)) if abs(share) > 1e-9]
        shown = [getattr(h, "handle", h) for h in shown]  # a faded copy's member
        return all(h is not None and not fills(h, t._made_seq) for h in shown)

    def _stroked(self) -> bool:
        return self.paint("stroke_width") != 0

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
        cannot prove that value. An end that is an earlier transform's result is that
        result's own paint (`paint`) with the clips written on its node (an animation of
        its source after that transform) applied in the timeline's order up to this
        transform's start (`Compiler.held` with a baked base)."""
        from .morphing import _paint_of

        t = self.transform
        compiler = t.__dict__.get("_compiler")
        node = None if end.point else getattr(end.handle, "node", None)
        base = _paint_of(end, prop)
        if node is None or not node.clips(prop):
            return base
        got = None if compiler is None else compiler.held(node, prop, at=t._held_at, base=base)
        if got is None:
            raise self._unproved(end, prop)
        return got[0] if len(got) == 1 else tuple(got)

    def _unproved(self, end, prop: str) -> NotImplementedError:
        t = self.transform
        what = type(t).__name__
        return NotImplementedError(
            f"{what}{at(t)}: an animation changes the {prop} of {end.handle!r}, an end of it, to a value the "
            "compile cannot prove where the morph samples it (an expression, a spring, or a clip the timeline "
            f"does not order against it), and a later {what} of its source starts from that paint. Change it "
            f"with a plain animation the Sequential plays before the {what}.")

    def __repr__(self) -> str:
        t = self.transform
        what = "the result" if self.index is None else f"the result {self.index}"
        return f"{what} of {type(t).__name__}{at(t)} (of {t.mobject!r})"


def at(item) -> str:
    """` at file:line` of `item`'s site, where it has one."""
    site = getattr(item, "site", None)
    return f" at {site[0]}:{site[1]}" if site is not None and site[1] > 0 else ""
