"""One end whose paints are carried together. Its matching uses the actual outlines, not the carrier's boundary."""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.core import nodes as N
from palladion.core.linear import moving
from palladion.ir import schema_fb as fb

from .drawn import CantLay, Line, placed, through


def letters(parent) -> dict:
    """A look at the glyphs in em, using the build's exact outlines. They remain glyph nodes in the picture."""
    from palladion.client import measure_item, tool
    from palladion.glyphs.structure import from_measure
    from palladion.mobject.typeset import measure_provider, node_request

    request = node_request(parent, "text" if isinstance(parent, N.Text) else "math")
    try:
        measured, _, outlines = tool.measure([measure_item(request, structure=True)], getattr(measure_provider(), "exe", None), outlines=True)[0]
    except FileNotFoundError:
        raise CantLay("its letters need pld-measure to find their outlines", "Build pld-measure or set PALLADION_TYPESET_TOOL") from None
    if outlines is None:
        raise CantLay("its letters have no outlines from the typesetter")
    return dict(zip(from_measure(measured.structure).keys(), outlines, strict=True))


def glyph(node, cache, number):
    """T(origin) local outline: put the origin through the inverse local map since Piece applies local afterwards."""
    parent = node.parent
    if page := vars(parent).get("_tex_page"):
        path = page.path(parent, node)
        return Line(np.asarray(path.verbs), np.asarray(path.points).reshape(-1, 2))
    if id(parent) not in cache:
        cache[id(parent)] = letters(parent)
    data, transform = cache[id(parent)][(*node.source_range, node.ordinal)]
    path = fb.PathData.GetRootAs(data)
    if not path.PointsLength():
        return None
    m = np.asarray(transform) * parent.style.font_size
    local = np.reshape(placed(node, number)[:4], (2, 2))
    if not np.linalg.det(local):
        return None
    m[4:] = m[4:] @ np.linalg.inv(local)
    return Line(path.VerbsAsNumpy(), through(m, path.PointsAsNumpy()))


def boundary(triangles):
    """Walk just the outside of the padded net, not the ink: the picture covers its edge once, not twice."""
    edges = {}
    for i, j, k in triangles:
        for a, b in ((i, j), (j, k), (k, i)):
            if (b, a) in edges:
                del edges[b, a]
            else:
                edges[a, b] = None
    along = {}
    for a, b in edges:
        along.setdefault(a, []).append(b)
    rings = []
    while along:
        start = here = next(iter(along))
        ring = []
        while True:
            ring.append(here)
            next_ = along[here].pop()
            if not along[here]:
                del along[here]
            here = next_
            if here == start:
                break
        rings.append(ring)
    return rings


def turn(curve):
    """The rotation of the similarity fitted to the paired outlines about the two drawing centres."""
    u, v = (np.concatenate([line.ends[k] for line in curve.lines]) for k in (0, 1))
    return math.atan2(float((u[:, 0] * v[:, 1] - u[:, 1] * v[:, 0]).sum()), float((u * v).sum()))


def carry(side, core):
    """Pose the source for its lamps. The net already holds that pose, and samples it in source coordinates (Rest)."""
    from .stage import xy

    curve, of = side.curve, side.of
    source = side.drawing.picture
    angle = (side.r - float(of)) * turn(curve)
    c, s = X.cos(angle) * side.grows, X.sin(angle) * side.grows
    x, y = map(float, curve.middles[of])
    source.angle, source.scale = angle, (side.grows, side.grows, 1.0)
    source.translation = (s * y - c * x, -s * x - c * y, 0.0)
    source.group_part = fb.Part.Source
    paint = N.SoftPicture(source)
    core.add(source, paint, carried(side.rest, paint, side.bent.net.weights, xy(side.parts)))


def carried(net, paint, weights, moves) -> N.LinearPath:
    """What of a picture lies on a net, as far as that reaches: `weights` say how its corners move by `moves`."""
    from .stage import ring_verbs

    rings = boundary(net.triangles)
    outline = N.LinearPath(ring_verbs([len(r) for r in rings]), moving(weights[np.concatenate(rings)], moves), type_name="Sheet")
    outline.rest, outline.fill_paint = net, N.PaintUse(paint, unit="rest")
    outline.fill_opacity, outline.stroke_opacity, outline.stroke_width = 1.0, 0.0, 0.0
    return outline
