"""What one sees behind a head between the locks of its hair: the hair of its far side, in the dark. Nobody draws it, so it is made of the
hair's own drawing, near the skull and a good way under it, in the colours that are next to each place, dark. It lies behind the head and goes with the
hair, so when that goes round farther than an ear does, this comes out from behind the ear and no hole opens between the two."""

from __future__ import annotations

from typing import Sequence

import numpy as np

from palladion.mobject.picture import ImageMobject
from palladion.mobject.vmobject import VMobject
from palladion.paint.opaque import _fewer, _rings

from .light import covered
from .parts import map_of, outline_of, outlines

#: In halves of the head's width: how far it goes on under the skull, half how wide a gap it closes, how far past the skull it goes, and how wide its
#: least piece is.
UNDER, GAP, PAST, CRUMB = .45, .04, .24, .2
#: How much of the skull's edge a thing covers that is hair.
HAIR = .3
#: Its colours beside those of the hair, red, green and blue: dark, and a little colder.
DARK = np.array([.48, .43, .52])
#: How many pixels it has along its longer side.
FINE = 480


def lining(parts: Sequence, skull: Sequence, half: float) -> list:
    """What shows behind the head between `parts`, laid over it as they are, where they are seen: a picture, of drawn hair a shape; nothing for
    what isn't hair. `skull`: the drawings of the head; `half`: half its width there."""
    from scipy import ndimage

    paths = [h for m in parts for h in outlines(m) if float(h.node.base("fill_opacity")) > 0]
    heads = [h for m in skull for h in outlines(m)]
    hair, head = [_lies(h) for h in paths], [_lies(h) for h in heads]
    if not hair or not head:
        return []
    points = np.concatenate([p for _, p in head])
    low, high = points.min(0) - 2 * PAST * half, points.max(0) + 2 * PAST * half
    pixel = float((high - low).max()) / FINE
    size = tuple(np.ceil((high - low)[::-1] / pixel).astype(int).tolist())
    box = (*low, low[0] + size[1] * pixel, low[1] + size[0] * pixel)
    y, x = np.mgrid[:size[0], :size[1]] + .5
    at = np.stack([box[0] + x * pixel, box[3] - y * pixel], -1)
    colour, locks = _drawn(paths, hair, at, box)
    _, bare = _drawn(heads, head, at, box)
    if not bare.any():
        return []
    near = ndimage.distance_transform_edt(~bare) * pixel <= PAST * half
    edge = near & ~bare
    if (locks & edge).sum() < HAIR * edge.sum():
        return []
    # As it was drawn nothing of it shows but in a gap between two locks, or a lock and the skull: it lies under the hair, and goes on under the skull from
    # where there is hair at that's edge.
    beside, gap = ndimage.distance_transform_edt(~locks) * pixel <= PAST * half, GAP * half / pixel
    out = (locks | ndimage.binary_fill_holes(_closed(locks | bare, gap)) & beside & ~_closed(bare, gap)) & near
    deep, edge = ndimage.distance_transform_edt(bare, return_indices=True)
    under = UNDER * half / pixel
    pieces, n = ndimage.label(ndimage.binary_dilation(bare, iterations=2) & ~bare & ~out, np.ones((3, 3)))
    bald = (np.bincount(pieces.ravel(), minlength=n + 1) > 2 * under)[pieces] & (pieces > 0)  # an ear that comes out between two locks is no end of the hair
    ends = ndimage.distance_transform_edt(~bald)[tuple(edge)] if bald.any() else np.full(bare.shape, under)
    left = np.clip(1 - ends / under, 0, 1)  # where the hair at the edge ends this does too, in a round
    seen = out | bare & (deep <= under * np.sqrt(1 - left ** 2)) & ~bald[tuple(edge)]
    pieces, n = ndimage.label(seen)
    seen = (np.bincount(pieces.ravel(), minlength=n + 1) > (CRUMB * half / pixel) ** 2)[pieces] & seen
    if colour is None:
        tone = _tone(paths, hair) * DARK
        pieces, n = ndimage.label(ndimage.binary_erosion(seen, iterations=2))  # a drawn edge is sharp, and lies a little under the hair's
        return [_shape(_round(max(_rings(pieces == k), key=_area)) * (pixel, -pixel) + (box[0], box[3]), tone) for k in range(1, n + 1) if (pieces == k).sum() > 9]
    known = colour[..., 3] > .6
    colour = colour[tuple(ndimage.distance_transform_edt(~known, return_distances=False, return_indices=True))][..., :3] * DARK
    pixels = np.dstack([colour, _soft(seen, 1.2)])
    picture = ImageMobject(np.rint(255 * np.clip(pixels, 0, 1)).astype(np.uint8), height=size[0] * pixel)
    return [picture.shift((box[0] + size[1] * pixel / 2, box[1] + size[0] * pixel / 2, 0))]


def _drawn(paths: Sequence, lies: Sequence, at: np.ndarray, box: Sequence[float]) -> tuple[np.ndarray | None, np.ndarray]:
    """The colours of the pictures among some paths, None where there is none, and where any of the paths is."""
    shapes = [p for h, p in zip(paths, lies) if not isinstance(h, ImageMobject)]
    colour, there = None, covered(shapes, box, at.shape[:2]) > .5 if shapes else np.zeros(at.shape[:2], bool)
    for h in paths:
        if isinstance(h, ImageMobject):
            c = _painted(h, at)
            colour = c if colour is None else np.where(c[..., 3:] > .6, c, colour)
            there |= c[..., 3] > .6
    return colour, there


def _closed(mask: np.ndarray, far: float) -> np.ndarray:
    """With its gaps closed: what no disc of the radius `far` gets at from outside."""
    from scipy import ndimage

    k = int(far) + 2
    wide = np.pad(mask, k, mode="edge")
    return (wide | (ndimage.distance_transform_edt(ndimage.distance_transform_edt(~wide) <= far) > far))[k:-k, k:-k]


def _soft(mask: np.ndarray, by: float) -> np.ndarray:
    from scipy import ndimage

    return ndimage.gaussian_filter(mask.astype(float), by)


def _lies(h) -> tuple:
    """A path's outline where it is seen as it was drawn."""
    M, t = map_of(h, None)
    verbs, points = (h.node.verbs, np.asarray(h.node.terms[0][0], float)) if h._bent is not None else outline_of(h)
    return verbs, points @ M.T + t


def _area(ring: np.ndarray) -> float:
    x, y = np.asarray(ring, float).T
    return abs(float(x @ np.roll(y, -1) - y @ np.roll(x, -1))) / 2


def _tone(paths: Sequence, lies: Sequence) -> np.ndarray:
    """The colour that half of what is painted is no darker than."""
    from palladion.mobject.values import fold

    colours = np.array([[float(fold(v)) for v in h.node.base("fill_color")[:3]] for h in paths])
    order = np.argsort(colours.sum(1))
    much = np.cumsum([_area(lies[i][1]) for i in order])
    return colours[order[np.searchsorted(much, much[-1] / 2)]]


def _painted(h: ImageMobject, at: np.ndarray) -> np.ndarray:
    """A picture's pixels at places of the scene, rows x columns x 2, 0 to 1."""
    M, t = map_of(h, None)
    pixels = h.node.fill_paint.node.pixels
    a, b, c, d, x, y = h.node.fill_paint.place
    u, v = np.moveaxis(((at - t) @ np.linalg.inv(M).T - (x, y)) @ np.linalg.inv(np.array([[a, b], [c, d]])), -1, 0)
    rows, columns = pixels.shape[:2]
    i, j = np.floor((1 - v) * rows).astype(int), np.floor(u * columns).astype(int)
    inside = (i >= 0) & (i < rows) & (j >= 0) & (j < columns)
    return np.where(inside[..., None], pixels[np.clip(i, 0, rows - 1), np.clip(j, 0, columns - 1)] / 255, 0)


def _round(ring: np.ndarray) -> np.ndarray:
    """A way along pixels without its stairs."""
    from scipy import ndimage

    return _fewer(ndimage.gaussian_filter1d(ring, 2.0, axis=0, mode="wrap"), .25)


def _shape(ring: np.ndarray, colour) -> VMobject:
    from palladion.geometry.polygram import Polygon

    return Polygon(*np.c_[ring, np.zeros(len(ring))], fill_color=tuple(map(float, colour)), fill_opacity=1, stroke_width=0)


__all__ = ["lining"]
