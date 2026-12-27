"""Two drawings of one thing halfway, where they fill one shape: how what is painted inside of the one is brought onto the same of the other."""

from __future__ import annotations

from typing import Sequence

import numpy as np

from .drawn import cover

#: On so many squares each way they are looked at; on how many times larger ones first; and how often at each.
SQUARES, COARSE, OFTEN = 288, (8, 4, 2, 1), 80


class Inside:
    """`rings`: the shape halfway; `ends`: the same rings in each of the two drawings; `sides`: their silhouettes, by whose middle and size `ends` is told; `there`: for each a function that
    says where halfway places so told are."""

    def __init__(self, rings: Sequence[np.ndarray], ends: Sequence, sides: Sequence, there: Sequence):
        from palladion.morph.as_one.stage import ring_verbs

        low, high = np.min([r.min(0) for r in rings], 0), np.max([r.max(0) for r in rings], 0)
        n = SQUARES
        self.cell = float((high - low).max()) / (n - 16)
        self.low = (low + high) / 2 - n / 2 * self.cell
        self.much = cover(ring_verbs([len(r) for r in rings]), np.concatenate(rings), self.low, self.cell, (n, n))
        self.rings, self.ends, self.back = rings, ends, []
        self.seen = [self._seen(*x) for x in zip(sides, ends, there)]
        self.off = self._laid()
        from scipy import ndimage

        a, b = self.met()
        differs = np.abs(a - b).max(2) * self.much
        #: How much of the shape is painted otherwise in the two after that, and the place where most of it is.
        self.left = float(differs.sum() / self.much.sum())
        y, x = np.unravel_index(ndimage.gaussian_filter(differs, 4).argmax(), differs.shape)
        self.worst = self.low + np.array([x + .5, y + .5]) * self.cell

    def _seen(self, side, ends, there) -> np.ndarray:
        """What a drawing looks like when all of it has gone halfway; outside of the shape as at its edge."""
        from scipy import ndimage
        from scipy.interpolate import LinearNDInterpolator

        y, x = np.nonzero(side.look[1::3, 1::3, 3] > .02 * side.most)
        p = np.concatenate([(side._out(np.stack([x, y], 1) * 3.0 + 1) - side.middle) * side.size, *ends])
        y, x = np.nonzero(self.much > .5)
        self.back.append(LinearNDInterpolator(there(p), p))
        back = self.back[-1](self.low + np.stack([x + .5, y + .5], 1) * self.cell)
        at = ((back / side.size + side.middle - side.low) / side.cell - .5).T[::-1]
        got = np.stack([ndimage.map_coordinates(c, np.nan_to_num(at), order=1) for c in np.moveaxis(side.look, 2, 0)], 1)
        full = np.isfinite(back[:, 0]) & (got[:, 3] > .5 * side.most)
        out, know = np.zeros((*self.much.shape, 3)), np.zeros(self.much.shape, bool)
        out[y[full], x[full]] = got[full, :3] / got[full, 3:]
        know[y[full], x[full]] = True
        near = ndimage.distance_transform_edt(~know, return_distances=False, return_indices=True)
        return out[near[0], near[1]]

    def _laid(self) -> np.ndarray:
        """How far what is at a place in the second one lies from the same in the first, x and y in squares, told in the middle between them. The two are pulled onto each other by what is painted,
        first by what is large; at the edge only along it."""
        from scipy import ndimage

        n, off = SQUARES, None
        for k in COARSE:
            m = n // k
            few = lambda a: a.reshape(m, k, m, k, -1).mean((1, 3))  # noqa: E731
            a, b = ([ndimage.gaussian_filter(c, .7) for c in np.moveaxis(few(s), 2, 0)] for s in self.seen)
            on = few(self.much)[..., 0]
            deep = ndimage.gaussian_filter(ndimage.distance_transform_edt(np.pad(on, 1) > .5)[1:-1, 1:-1], 1.0)
            out = np.stack(np.gradient(deep)[::-1])
            out /= np.maximum(np.sqrt((out ** 2).sum(0)), 1e-6)
            edge = np.clip(1.5 - deep / 2, 0, 1) if k < 8 else np.clip(1.5 - deep, 0, 1)
            weight = [np.maximum(ndimage.gaussian_filter(on, s), 1e-3) for s in (1.5, .8)]
            soft = lambda f, i: np.stack([ndimage.gaussian_filter(c * on, (1.5, .8)[i]) / weight[i] for c in f])  # noqa: E731
            u = np.zeros((2, m, m)) if off is None else np.stack([np.repeat(np.repeat(c, 2, 0), 2, 1) for c in off]) * 2
            y, x = np.mgrid[:m, :m].astype(float)
            for _ in range(OFTEN):
                one, two = ([ndimage.map_coordinates(c, (y + s * u[1], x + s * u[0]), order=1, mode="nearest") for c in its] for its, s in ((a, -.5), (b, .5)))
                push = np.zeros_like(u)
                size = np.zeros((m, m))
                for p, q in zip(one, two):
                    d, g = p - q, np.stack(np.gradient((p + q) / 2)[::-1])
                    push += d * g
                    size += (g ** 2).sum(0) + d * d
                push = soft(2 * push / np.maximum(size, 1e-4), 0)
                u = soft(u + push, 1)
                u -= edge * (u * out).sum(0) * out
            off = u
        return off

    def slid(self, places: np.ndarray, there: np.ndarray, of: int, much: Sequence[float]) -> list[np.ndarray]:
        """The places of a drawing, which are `there` halfway, brought so many times as far as they are to go there so that both drawings show the same at one place: told in the drawing itself.
        What lies on its outline goes along that."""
        from scipy import ndimage

        def far_of(x):
            """How far places halfway are to go."""
            p = (x - self.low) / self.cell - .5
            far = np.zeros_like(p)
            for _ in range(12):
                far = (.5 if of == 0 else -.5) * np.stack([ndimage.map_coordinates(c, (p + far).T[::-1], order=1, mode="nearest") for c in self.off], 1)
            return far * self.cell

        far = far_of(there)
        # the nearest of the outline: after which of its places, how far on to the next one, and how far off
        best, which, after, on = np.full(len(there), np.inf), np.zeros(len(there), int), np.zeros(len(there), int), np.zeros(len(there))
        for i, own in enumerate(self.ends[of]):
            d = np.roll(own, -1, 0) - own
            long = np.maximum((d ** 2).sum(1), 1e-24)
            for at in range(0, len(there), 1024):
                x = places[at:at + 1024, None] - own[None]
                u = np.clip((x * d[None]).sum(2) / long, 0, 1)
                off = np.linalg.norm(x - u[..., None] * d[None], axis=2)
                m, r = off.argmin(1), np.arange(len(x))
                r = r[off[r, m] < best[at:at + 1024]]
                best[at + r], which[at + r], after[at + r], on[at + r] = off[r, m[r]], i, m[r], u[r, m[r]]
        near = np.clip(2 - best / self.cell, 0, 1)[:, None]
        near = near * near * (3 - 2 * near)
        slips = []
        for ring in self.rings:  # evenly told along it, and smoothly
            long = np.linalg.norm(np.roll(ring, -1, 0) - ring, axis=1)
            s = np.r_[0, np.cumsum(long)]
            even = np.linspace(0, s[-1], max(8, int(s[-1] / self.cell)) + 1)
            x = np.stack([np.interp(even, s, np.r_[ring[:, c], ring[0, c]]) for c in (0, 1)], 1)[:-1]
            d = np.roll(x, -1, 0) - np.roll(x, 1, 0)
            slip = (far_of(x) * d).sum(1) / np.maximum(np.linalg.norm(d, axis=1), 1e-12)
            slip = ndimage.gaussian_filter1d(slip, 6.0, mode="wrap")
            slips.append((even, np.r_[slip, slip[0]]))
        first = self.back[of](there)
        out = []
        for k in much:
            inner = places + np.nan_to_num(self.back[of](there + k * far) - first)
            by = inner.copy()
            for i, (ring, own) in enumerate(zip(self.rings, self.ends[of])):
                its = np.flatnonzero((which == i) & (near[:, 0] > 0))
                d = np.roll(ring, -1, 0) - ring
                long = np.maximum(np.linalg.norm(d, axis=1), 1e-12)
                s = np.r_[0, np.cumsum(long)]
                j = after[its]
                along = s[j] + on[its] * long[j]
                to, turn = [], []
                for t in (along, along + k * np.interp(along, *slips[i])):
                    j = np.clip(np.searchsorted(s, t % s[-1], side="right") - 1, 0, len(ring) - 1)
                    u = ((t % s[-1] - s[j]) / long[j])[:, None]
                    e = own[(j + 1) % len(own)] - own[j]
                    to.append(own[j] + u * e)
                    turn.append(e / np.maximum(np.linalg.norm(e, axis=1), 1e-12)[:, None])
                (a, b), (c, d) = np.moveaxis(places[its] - to[0], 1, 0), turn[0].T
                x, y = a * c + b * d, b * c - a * d  # as far off, turned as the outline is
                c, d = turn[1].T
                by[its] = to[1] + np.stack([x * c - y * d, x * d + y * c], 1)
            out.append(inner * (1 - near) + by * near)
        return out

    def met(self) -> list[np.ndarray]:
        """What each looks like after that."""
        from scipy import ndimage

        y, x = np.mgrid[:SQUARES, :SQUARES].astype(float)
        return [np.stack([ndimage.map_coordinates(c, (y + s * self.off[1], x + s * self.off[0]), order=1, mode="nearest") for c in np.moveaxis(seen, 2, 0)], 2)
                for seen, s in zip(self.seen, (-.5, .5))]


__all__ = ["Inside"]
