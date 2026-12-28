"""The picture of one end of a Transform, under the moving object and apart from its other drawings."""

from __future__ import annotations

from palladion.core import nodes as N
from palladion.ir import schema_fb as fb
from palladion.morph.as_one.drawn import CantLay


def needs_picture(tops, room):
    """Decide independently for each side. Don't count other stages, including this Transform's landing."""
    stack = list(tops)
    while stack:
        n = stack.pop()
        if n is room or n.group_part == fb.Part.Source:
            continue
        if isinstance(n, (N.Glyph, N.WholePicture)) or n.casts is not None or vars(n).get("lit") is not None or getattr(n, "edge", None) is not None:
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


def picture(one, its, number):
    """The same unbent source at this instant, but never held back by the choice that takes the original off the stage."""
    import numpy as np
    from palladion import expr as X
    from .as_one import _lay_out, nothing
    from .shapes import PAINT

    source = N.Group(type_name="RestDrawing")
    pairs = []
    for top, m, w in its:
        copy = top.copy()
        outer = N.Group(type_name="Placed")
        outer.translation, outer.stroke_scale = (*m[4:], 0.0), w
        inner = _lay_out(outer, np.reshape(m[:4], (2, 2)))
        if inner is not None:
            outer.add(inner)
        (inner or outer).add(copy)
        source.add(outer)
        pending = [(top, copy)]
        while pending:
            a, b = pending.pop()
            if a is one.room:
                b.parent.children.remove(b)
                b.parent = None
            else:
                pairs.append((a, b))
                pending.extend(zip(a.children, b.children, strict=True))
    copies = {id(a): b for a, b in pairs}
    light_on_copies(copies, (a for a, _ in pairs))
    takeover = one.amid is not None and its[0][0] is one.amid.made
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
    return source
