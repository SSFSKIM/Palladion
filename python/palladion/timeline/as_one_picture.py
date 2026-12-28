"""The picture of one end of a Transform, under the moving object and apart from its other drawings."""

from __future__ import annotations

from dataclasses import replace

from palladion.core import nodes as N
from palladion.ir import schema_fb as fb
from palladion.morph.as_one.drawn import CantLay


def needs_picture(tops, room):
    """Decide independently for each side. Don't count other stages, including this Transform's landing."""
    from palladion.light import _empty

    stack = list(tops)
    while stack:
        n = stack.pop()
        if n is room or n.group_part == fb.Part.Source:
            continue
        if isinstance(n, (N.Glyph, N.WholePicture)) or n.casts is not None or vars(n).get("lit") is not None and not _empty(n) or getattr(n, "edge", None) is not None:
            return True
        for part in ("fill", "stroke"):
            use = getattr(n, f"{part}_paint", None)
            if use is not None and not isinstance(use.node, N._Gradient) and not (isinstance(use.node, N.ImagePaint) and use.node.pixels is not None):
                return True
        stack.extend(n.children)
    return False


def light_on_copies(copies, originals):
    """A copy has internal shadows of its own. Grouping it with the original would give each twice the casters."""
    memo = dict(copies)
    for a in originals:
        if (lit := vars(a).get("lit")) is not None:
            b = copies[id(a)]
            b.lit = lit.under(memo)
            b.light_of = vars(a).get("light_of", a)  # in whose place it is drawn: the light of its room is that one's (`light/given.py`)
            for child in b.children:
                if isinstance(child, N.FormPaint) and hasattr(child, "by"):
                    child.by = b.lit


def refuse_cast_outside(one, tops):
    from .shapes import _subtree

    mine = {id(n) for t in tops for n in _subtree(t)}
    for n in _subtree(one.shapes.compiler.core.root):
        if id(n) in mine or (lit := vars(n).get("lit")) is None:
            continue
        if any(id(c) in mine for c, _ in lit.others) or any(id(c) in mine for thing in lit.things for c, _ in thing.lies) or \
                any(id(m.node) in mine for some in lit.named for m in some):
            raise CantLay(f"it throws a shadow on {n.type_name} by casts=", "Bend them as one drawing, or remove it from casts= first")


def pictures(one, some, number, under=None):
    """A source for each of `some` lists of `(node, the map of what holds it, how much wider strokes are in that)`: the same unbent drawing at this instant, but never held back by the
    choice that takes the original off the stage. What is lit is lit as one drawing, whose parts throw their shadows on one another. `under`: the map and the strokes of the stage of a
    change that this one takes over, where what a part of that is painted with may lie beside it."""
    import numpy as np

    from palladion import expr as X

    from .as_one import _lay_out, nothing
    from .shapes import PAINT, _above

    def held(source, m, w):
        outer = N.Group(type_name="Placed")
        outer.translation, outer.stroke_scale = (*m[4:], 0.0), w
        inner = _lay_out(outer, np.reshape(m[:4], (2, 2)))
        if inner is not None:
            outer.add(inner)
        source.add(outer)
        return inner or outer

    sources, pairs, copies = [], [], {}
    twice = []  # a part that is there at two places

    def taken(top, into, copies):
        copy = top.copy()
        into.add(copy)
        pending = [(top, copy)]
        while pending:
            a, b = pending.pop()
            if a is one.room:
                b.parent.children.remove(b)
                b.parent = None
            else:
                pairs.append((a, b))
                copies[id(a)] = b
                pending.extend(zip(a.children, b.children, strict=True))

    for its in some:
        source = N.Group(type_name="RestDrawing")
        mine = {} if any(id(top) in copies for top, *_ in its) else copies
        first = len(pairs)
        for top, m, w in its:
            taken(top, held(source, m, w), mine)
        beside, k = None, first
        while under is not None and k < len(pairs):
            _, b = pairs[k]
            for name in b.NAMES:
                use = getattr(b, name)
                n = use.node if isinstance(use, N.PaintUse) else use
                if not isinstance(n, N.Node):
                    continue
                if id(n) not in mine and any(x is one.amid.made for x in _above(n)):
                    beside = beside or held(source, *under)
                    taken(n, beside, mine)
                if (new := mine.get(id(n))) is not None:
                    setattr(b, name, replace(use, node=new) if isinstance(use, N.PaintUse) else new)
            k += 1
        if mine is not copies:
            twice.append(mine)
        sources.append(source)
    for its in (copies, *twice):
        light_on_copies(its, [a for a, b in pairs if its.get(id(a)) is b])
    takeover = one.amid is not None and any(n is one.amid.made for n in _above(some[0][0][0]))
    for a, b in pairs:
        if takeover and isinstance(a, (N.LinearPath, N.RestMesh)):
            # Both the carrier and its lookup must stand at the same pose. Node.copy shares expressions.
            b.terms = tuple((m, tuple(map(X.lift, one._values(v)))) for m, v in a.terms)
        if isinstance(a, N.ImagePaint) and a.footage is not None:
            if a.footage.view is not None:
                raise CantLay("a view needs the frame itself and cannot be drawn inside a picture")
            # A movie has one clock, including its edits and when it first came on screen. A duplicate Footage
            # under the hidden picture source would have an entrance of its own or none.
            if b.footage.parent is b:
                b.children.remove(b.footage)
                b.footage.parent = None
            b.footage = one.copies.get(id(a.footage), a.footage)
            one.reads.append(b.footage)
        if not isinstance(a, (N.Group, N.Text, N.Equation, N.GradientStop, N.WholePicture, *N.DRAWS)):
            continue
        if isinstance(a, N.DRAWS):
            choice = one.shapes.drawing(a, one.item)
            # An empty choice hides its own ink, not its children: a previous landing can live under this path.
            if isinstance(b, N._Path2D):
                b.switched = choice == nothing(a)
            if choice == nothing(a):
                b.choice = choice
        if takeover:
            b.visible = number(a, "visible")[0]
        props = ("fill_color", "opacity", "offset") if isinstance(a, N.GradientStop) else (
            "translation", "scale", "angle", "rotation", "skew", "stroke_scale", "brightness", "layer_opacity", "opacity", *PAINT)
        for prop in props:
            if not hasattr(type(a), prop):
                continue
            value = one._live(a, prop) if prop in PAINT else None
            if value is None:
                value = number(a, prop)
            setattr(b, prop, value if len(value) > 1 else value[0])
    return sources
