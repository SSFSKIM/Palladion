"""What one sees behind a head between the locks of its hair: the hair of its far side, in the dark. Nobody draws it, so it is made of the
hair's own drawing, near the skull and a good way under it, in the colours that are next to each place, dark. It lies behind the head and goes with the
hair, so when that goes round farther than an ear does, this comes out from behind the ear and no hole opens between the two.

**It is there as its hair is** (`Lining.tie`): hidden, faded, painted another colour or gone with it."""

from __future__ import annotations

from functools import reduce
from typing import Callable, Sequence

import numpy as np

from palladion import expr as X
from palladion.core import PaintUse
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.picture import ImageMobject
from palladion.mobject.values import fold
from palladion.mobject.vmobject import VMobject
from palladion.paint.opaque import _fewer, _rings

from .light import covered
from .parts import map_of, outline_of, outlines
from .reads import now, write

#: In halves of the head's width: how far it goes on under the skull, half how wide a gap it closes, how far past the skull it goes, how wide its
#: least piece is, how round its ends are, and how far under the hair's edge its own lies.
UNDER, GAP, PAST, CRUMB, ROUND, IN = .45, .012, .24, .2, .07, .03
#: How much of the skull's edge a thing covers that is hair.
HAIR = .3
#: Its colours beside those of the hair, red, green and blue: dark, and a little colder.
DARK = np.array([.48, .43, .52])
#: How many squares it is found on along its longer side, and how many pixels its colours have there where the hair is a picture.
FINE, COLOURS = 168, 44


class Lining:
    """What shows behind the head between the hairs of `parts`. `shapes`: to lay behind it; `paths`: the hairs' outlines, and `tone`: for shapes of
    one colour the outline whose that is."""

    def __init__(self, parts: Sequence, shapes: Sequence[VMobject], tone: VMobject | None):
        self.parts, self.shapes, self.tone = tuple(parts), tuple(shapes), tone

    def tie(self, among, shown) -> None:
        """Has it be there as its hair is that is still in `among`, and in the colour of that; `shown`: a value that keeps how much."""
        paths = [h for m in self.parts for h in outlines(m) if _within(h.node, among.node)]
        write(shown.node, "value", (fold(reduce(X.maximum, [_shown(h.node, among.node) for h in paths], 0.0)), 0.0))
        if paths and self.tone is not None and not any(h is self.tone for h in paths):
            self.tone = paths[0]
        for s in self.shapes:
            write(s.node, "fill_opacity", shown.node.read("value", 0))
            if paths and self.tone is not None:
                write(s.node, "fill_color", tuple(float(k) * v for k, v in zip(DARK, _colour(self.tone))))


def _within(node, top) -> bool:
    while node is not None and node is not top:
        node = node.parent
    return node is top


def _colour(h, read: Callable = lambda n: [n.read("fill_color", i) for i in range(3)]) -> tuple:
    """What a path is painted with, whatever it is then; of a gradient the mean of its colours."""
    stops = None if h.node.fill_paint is None else getattr(h.node.fill_paint.node, "stop_list", lambda: None)()
    of = [read(n) for n in ([h.node] if stops is None else stops.children)]
    return tuple(sum(v, 0.0) / len(of) for v in zip(*of))


def _shown(node, top):
    """How much is seen of a path in `top`, by all that says so of it and of what holds it."""
    out = node.read("fill_opacity")
    while node is not top:
        out, node = out * node.read("opacity") * node.read("visible"), node.parent
    return out


def lining(parts: Sequence, skull: Sequence, half: float, head: Callable[[np.ndarray], np.ndarray]) -> Lining | None:
    """What shows behind the head between `parts`, laid over it as they are, where they are seen: of painted hair in its colours; None for
    what isn't hair. `skull`: the drawings of the head, and of its neck and shoulders where they are one with it; `head`: which places are of the head
    itself; `half`: half its width there."""
    from scipy import ndimage

    paths = [h for m in parts for h in outlines(m) if _filled(h)]
    heads = [h for m in skull for h in outlines(m)]
    hair, drawn = [_lies(h) for h in paths], [_lies(h) for h in heads]
    if not hair or not drawn:
        return None
    points = np.concatenate([p for _, p in drawn])
    points = points[head(points)] if head(points).any() else points
    low, high = points.min(0) - 1.3 * PAST * half, points.max(0) + 1.3 * PAST * half  # nothing of it is farther out than PAST
    pixel = float((high - low).max()) / FINE
    size = tuple(np.ceil((high - low)[::-1] / pixel).astype(int).tolist())
    box = (*low, low[0] + size[1] * pixel, low[1] + size[0] * pixel)
    y, x = np.mgrid[:size[0], :size[1]] + .5
    at = np.stack([box[0] + x * pixel, box[3] - y * pixel], -1)
    colour, locks = _drawn(paths, hair, at, box)
    whole = _drawn(heads, drawn, at, box, colours=False)[1]
    bare = whole & head(at.reshape(-1, 2)).reshape(size)  # a neck and shoulders have no hair behind them
    if not bare.any():
        return None
    far = lambda mask: ndimage.distance_transform_edt(~mask) if mask.any() else np.full(size, np.inf)  # noqa: E731
    near = far(bare) * pixel <= PAST * half
    edge = ndimage.binary_dilation(bare, iterations=2) & ~bare
    if (locks & edge).sum() < HAIR * (edge & ~whole).sum():
        return None
    # As it was drawn nothing of it shows, but in a crack between two locks, or a lock and the skull: it lies under the hair, and goes on under the skull
    # from where there is hair at that's edge.
    gap, under = GAP * half / pixel, UNDER * half / pixel
    between = ndimage.binary_fill_holes(_closed(locks | bare, gap)) & (far(locks) * pixel <= PAST * half) & ~_closed(bare, gap) & ~whole
    out = (locks | between) & near
    rim = edge & ~(whole & ~out)
    pieces, n = ndimage.label(rim & ~out, np.ones((3, 3)))
    bald = (np.bincount(pieces.ravel(), minlength=n + 1) > 2 * under)[pieces] & (pieces > 0)  # an ear that comes out between two locks is no end of the hair
    bald |= edge & whole & ~out  # nor is it where the neck begins
    to = far(rim & ~bald)
    seen = out | bare & (to <= under) & (to < far(bald) - .5 * ROUND * half / pixel)  # where the hair at the edge ends this does too
    seen = ~_closed(~_closed(seen, ROUND * half / pixel), ROUND * half / pixel)  # and its ends are round
    seen &= ndimage.distance_transform_edt(np.pad(locks | whole | between, 1, mode="edge"))[1:-1, 1:-1] * pixel > IN * half
    pieces, n = ndimage.label(seen)
    large = np.bincount(pieces.ravel(), minlength=n + 1) > (CRUMB * half / pixel) ** 2
    rings = [_round(max(_rings(pieces[at] == k), key=_area) + (at[1].start, at[0].start)) * (pixel, -pixel) + (box[0], box[3])
             for k, at in enumerate(ndimage.find_objects(pieces), 1) if large[k]]
    if colour is None:
        return Lining(parts, [_shape(r) for r in rings], _tone(paths, hair))
    known = colour[..., 3] > .6
    row, column = (np.linspace(0, n - 1, max(2, round(COLOURS * n / FINE))).round().astype(int)[k] for n, k in zip(size, (np.s_[:, None], np.s_[None, :])))
    nearest = ndimage.distance_transform_edt(~known, return_distances=False, return_indices=True)[:, row, column]
    pixels = np.dstack([ndimage.gaussian_filter(colour[tuple(nearest)][..., :3], (1, 1, 0)) * DARK, np.ones(nearest.shape[1:])])
    return Lining(parts, [_picture(r, np.rint(255 * np.clip(pixels, 0, 1)).astype(np.uint8), box) for r in rings], None)


def _filled(h) -> bool:
    """Whether a path is painted, now or at any time: not what is a line alone."""
    given = [h.node.base(n) for n in ("fill_opacity", "stroke_opacity", "stroke_width")]
    fill, line, wide = (1.0 if isinstance(v, X.Expr) else float(v) for v in map(fold, given))
    return fill > 0 or line * wide == 0


def _drawn(paths: Sequence, lies: Sequence, at: np.ndarray, box: Sequence[float], colours: bool = True) -> tuple[np.ndarray | None, np.ndarray]:
    """The colours of the pictures among some paths, None where there is none, and where any of the paths is."""
    shapes = [p for h, p in zip(paths, lies) if not isinstance(h, ImageMobject)]
    colour, there = None, covered(shapes, box, at.shape[:2], apart=True) > .5 if shapes else np.zeros(at.shape[:2], bool)
    for h in paths:
        if isinstance(h, ImageMobject):
            c = _painted(h, at, slice(None) if colours else slice(3, None))
            there |= (own := c[..., -1] > .6)
            colour = c if colour is None or not colours else np.where(own[..., None], c, colour)
    return colour, there


def _closed(mask: np.ndarray, far: float) -> np.ndarray:
    """With its gaps closed: what no disc of the radius `far` gets at from outside."""
    from scipy import ndimage

    if far < 1:  # nearer than two squares are to one another
        return mask
    k = int(far) + 2
    wide = np.pad(mask, k, mode="edge")
    if wide.all() or not wide.any():
        return mask
    apart = ndimage.distance_transform_edt(~wide) <= far
    return (wide | (ndimage.distance_transform_edt(apart) > far if not apart.all() else apart))[k:-k, k:-k]


def _lies(h) -> tuple:
    """A path's outline where it is seen as it was drawn."""
    M, t = map_of(h, None)
    verbs, points = (h.node.verbs, np.asarray(h.node.terms[0][0], float)) if h._bent is not None else outline_of(h)
    return verbs, points @ M.T + t


def _area(ring: np.ndarray) -> float:
    x, y = np.asarray(ring, float).T
    return abs(float(x @ np.roll(y, -1) - y @ np.roll(x, -1))) / 2


def _tone(paths: Sequence, lies: Sequence) -> VMobject:
    """The path whose colour half of what is painted is no darker than, as it now is; one whose colour isn't known at this line is thought dark."""
    colours = np.zeros((len(paths), 3))
    for row, h in zip(colours, paths):
        try:
            row[:] = now(_colour(h, lambda n: n.base("fill_color")[:3]), "the colour of the hair")
        except DiagnosticError:
            pass
    order = np.argsort(colours.sum(1))
    much = np.cumsum([_area(lies[i][1]) for i in order])
    return paths[order[np.searchsorted(much, much[-1] / 2)]]


def _painted(h: ImageMobject, at: np.ndarray, which: slice) -> np.ndarray:
    """A picture's pixels at places of the scene, rows x columns x 2, 0 to 1; `which` of their four numbers."""
    M, t = map_of(h, None)
    pixels = h.node.fill_paint.node.pixels
    a, b, c, d, x, y = h.node.fill_paint.place
    to = np.linalg.inv(M).T @ (back := np.linalg.inv(np.array([[a, b], [c, d]])))
    u, v = np.moveaxis(at @ to - (t @ to + (x, y) @ back), -1, 0)
    rows, columns = pixels.shape[:2]
    i, j = np.floor((1 - v) * rows).astype(int), np.floor(u * columns).astype(int)
    out, inside = np.zeros((*at.shape[:2], len(range(4)[which]))), (i >= 0) & (i < rows) & (j >= 0) & (j < columns)
    out[inside] = pixels[..., which][i[inside], j[inside]] / 255
    return out


def _round(ring: np.ndarray) -> np.ndarray:
    """A way along squares without its stairs."""
    from scipy import ndimage

    return _fewer(ndimage.gaussian_filter1d(ring, 2.0, axis=0, mode="wrap"), .15)


def _shape(ring: np.ndarray) -> VMobject:
    from palladion.geometry.polygram import Polygon

    return Polygon(*np.c_[ring, np.zeros(len(ring))], fill_color=(0, 0, 0), fill_opacity=1, stroke_width=0)


def _picture(ring: np.ndarray, pixels: np.ndarray, box: Sequence[float]) -> ImageMobject:
    """The colours over `box`, cut along the ring."""
    x0, y0, x1, y1 = map(float, box)
    out, to = ImageMobject(pixels, height=1), np.roll(ring, -1, 0)
    out.node.fill_paint = PaintUse(out.node.fill_paint.node, (x1 - x0, 0.0, 0.0, y1 - y0, x0, y0), "user")
    out._hugged, out._drawn_points = True, None  # its outline is that already
    out._set_points(np.pad(np.stack([ring, ring + (to - ring) / 3, ring + (to - ring) * 2 / 3, to], 1).reshape(-1, 2), ((0, 0), (0, 1))))
    return out


__all__ = ["Lining", "lining"]
