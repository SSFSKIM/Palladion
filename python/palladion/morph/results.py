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

    def _has_own_points(self):
        return True

    def box_node(self):
        """The bake runs after layout. Where the terminal progress selects an
        endpoint exactly, subdivision changes no geometry or extent."""
        t = self.transform
        pairs = t._ready()
        progress = float(t._progress(1.0, self.index, len(pairs)))
        pair = pairs[self.index]
        if progress not in (0.0, 1.0):
            raise NotImplementedError(
                f"TRANSFORM_BOX: {t!r} ends at progress {progress}, between its endpoints. "
                "Use a rate function ending at 1 before reading the result's box.")
        end = pair.source if progress == 0 else pair.target
        if isinstance(end.handle, Result):
            return end.handle.box_node()
        return pair.source_node if progress == 0 else pair.target_node

    def _reveal(self, start, end):
        # A baked morph is a Path2D. Its trim works in the aligned curve
        # parameterization, not in that of a freshly constructed target.
        from palladion.mobject.vmobject import VMobject

        return VMobject._reveal(self, start, end)

    def _refuses_point_reads(self):
        return ("TRANSFORM_POINTS: a result's aligned points are baked after layout. "
                "Use ReplacementTransform and read the target's points.")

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
        transform's start (`_after`)."""
        from .morphing import _paint_of

        t = self.transform
        compiler = t.__dict__.get("_compiler")
        if isinstance(end.handle, Result) and not end.point:
            node = end.handle.node
            base = _paint_of(end, prop)
            if not node.clips(prop):
                return base
            start = _numbers(base, getattr(type(node), prop).components)
            got = None if compiler is None or start is None else _after(compiler, node, prop, start, t._held_at)
            if got is None:
                raise self._unproved(end, prop)
            return got[0] if len(got) == 1 else tuple(got)
        node = None if end.point else getattr(end.handle, "node", None)
        if node is None or not node.clips(prop):
            return _paint_of(end, prop)
        got = None if compiler is None else compiler.held(node, prop, at=t._held_at)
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


def _numbers(v, components: int) -> tuple[float, ...] | None:
    """A paint value as its components when each is a number, else None."""
    items = tuple(v) if isinstance(v, tuple) else (v,)
    if len(items) != components or not all(isinstance(x, (int, float)) and not isinstance(x, bool) for x in items):
        return None
    return tuple(float(x) for x in items)


def _after(compiler, node, prop: str, start: tuple, at_item) -> tuple | None:
    """The components `node.prop` holds when `at_item` starts, where `start` is what the
    node holds before any clip written on it: the end of each clip the tree proves to end
    before `at_item` starts, in the tree's order, as `Compiler.held` folds them from the
    node's authored value (a result node's authored value is not its paint: the bake holds
    that, and `start` is it). None where that is not a number known at compile: a clip the
    tree orders neither before nor after `at_item` or against another before it, a clip
    whose end is not a number, or one this compile did not write."""
    if not compiler.recorded(node, prop):
        return None
    before = []
    for leaf, by, end, _ in compiler.written.get((id(node), prop), []):
        if leaf is at_item or by == (at_item,):
            continue
        if compiler.before(leaf, at_item):
            before.append((leaf, end))
        elif not compiler.before(at_item, leaf):
            return None
    for i, (a, _) in enumerate(before):
        for b, _ in before[i + 1:]:
            if a is not b and not compiler.before(a, b) and not compiler.before(b, a):
                return None
    before.sort(key=lambda r: sum(1 for o in before if o[0] is not r[0] and compiler.before(o[0], r[0])))
    value = start
    for _, end in before:
        if end is None:
            return None
        try:
            value = _numbers(_plain(end(value)), len(start))
        except (TypeError, ValueError, AttributeError, ArithmeticError):
            return None  # a value that needs the engine's state, not numbers
        if value is None:
            return None
    return value


def _plain(v):
    """A clip's end with a constant expression read as its number."""
    from palladion.expr import Expr
    from palladion.ir.schema_fb import ExprOp

    items = tuple(v) if isinstance(v, tuple) else (v,)
    out = tuple(x.value if isinstance(x, Expr) and x.op == ExprOp.Const else x for x in items)
    return out if isinstance(v, tuple) else out[0]
