"""Writing and similarly fragile groups of islands travel as whole blocks.

Matching their islands one to one would move strokes many times their width to meet arbitrary partners; closing
their gaps erases the writing. Inspect the ink, not the kind of node: a lettered sign still bends as a sign.
"""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.core import nodes as N
from palladion.core.linear import moving
from palladion.ir import schema_fb as fb

from .stage import eased, ring_verbs

_SAMPLES = 256


class Ink:
    def __init__(self, drawing):
        from scipy import ndimage

        low, high = np.asarray(drawing.box).reshape(2, 2)
        self.middle, self.size = (low + high) / 2, high - low
        cell = self.size.max() / (_SAMPLES - 4)
        a = drawing(low - 2 * cell, cell, (_SAMPLES, _SAMPLES))[..., 3]
        ink = a > .35 * a.max()
        labels, _ = ndimage.label(ink, np.ones((3, 3)))
        counts = np.bincount(labels.ravel())[1:]
        self.thin = False
        self.bow = 0.
        if not len(counts):
            return
        parts = (counts > max(4, .004 * counts.sum())).sum()
        if parts > 1 and counts.max() < .9 * counts.sum():
            # Most ink close to clear, in relation to the journey between the ends of a line.
            self.thin = np.percentile(ndimage.distance_transform_edt(ink)[ink], 80) < .04 * _SAMPLES
        if not self.thin:
            # Fit the broad bend of a body's centreline. Leave its tilt and local ripples out.
            y, x = np.nonzero(ink)
            u = ((x - 1.5) * cell / self.size[0] - .5) * 2
            v = (y - 1.5) * cell / self.size[1] - .5
            if np.ptp(u) > .5:
                self.bow = float(np.clip(np.polyfit(u, v, 2)[0], -.15, .15))


class Blocks:
    weak = None

    def __init__(self, ink, drawings):
        self.ink, self.drawings = ink, drawings
        self.middles = [s.middle for s in ink]

    @classmethod
    def for_pair(cls, a, b):
        ink = Ink(a), Ink(b)
        return cls(ink, (a, b)) if any(s.thin for s in ink) else None

    def stage(self, r, at=None):
        out = N.Group(type_name="OneShape")
        out.isolate, out.translation = True, (*map(float, self.middles[0] if at is None else at), 0.)
        # Meet by overall length. Limit unequal scaling: a wide word into a tall figure must never turn into bars.
        a, b = self.ink
        scale = math.log(float(b.size.max() / a.size.max()))
        aspect = float(np.clip(.5 * math.log(float(b.size[0] * a.size[1] / (a.size[0] * b.size[1]))), -.09, .09))
        over = eased(r, .40, .60)
        for k, side in enumerate(self.drawings):
            ink = self.ink[k]
            source = side.picture or side.make_picture()
            x, y = map(float, ink.middle)
            sx, sy = (X.exp((r - float(k)) * rate) for rate in (scale + aspect, scale - aspect))
            source.group_part = fb.Part.Source
            source.scale, source.translation = (sx, sy, 1.), (-x * sx, -y * sy, 0.)
            paint = N.SoftPicture(source)
            # Two rows, following a single low-curvature arch. At the ends the net is exactly at rest.
            w, h = ink.size
            bend = (b.bow - a.bow) * float(h) if ink.thin else 0.
            margin = side.margin
            end, top = max(1.25, 1. + 2 * margin / w), max(.7, .5 + margin / h)
            u = np.linspace(-end, end, 17 if bend else 2)
            n = len(u)
            p = np.array([(t * w / 2, v * h, (min(t*t, 1.25**2) - .5) * bend) for v in (-top, top) for t in u])
            tris = [(i, i + 1, i + n) for i in range(n - 1)] + [(i + 1, i + n + 1, i + n) for i in range(n - 1)]
            moves = [(sx, 0.), (0., sy), (0., (r - float(k)) * sy)]
            net = N.RestMesh(p[:, :2] + ink.middle, np.asarray(tris, np.uint32), moving(p, moves))
            path = N.LinearPath(ring_verbs([2*n]), moving(np.vstack([p[:n], p[n:][::-1]]), moves), type_name="Block")
            path.rest, path.fill_paint = net, N.PaintUse(paint, unit="rest")
            path.stroke_opacity, path.stroke_width = 0., 0.
            path.blend = fb.BlendMode.PlusLighter
            path.fill_opacity = over if k else 1. - over
            path.visible = X.where((over if k else 1. - over) > 0., 1., 0.)
            out.add(source, paint, net, path)
        return out
