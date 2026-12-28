"""The colours of generated meshes: brought back to those of the picture that a mesh was made from, since a generator shifts them, a
head and its body each their own way; and led into one another where two meshes meet."""

from __future__ import annotations

from dataclasses import replace

import numpy as np

from .. import light
from ..bake import covered
from ..colour import lab, looked_up, rgb, step, table, tones
from ..rays import unit
from . import gaze
from .marks import apart
from .surface import Surface, View, edged, edges, mean_of, normals, smoothed

ON = [i for i in range(468) if i % 3 == 0]


def between(marks_here: np.ndarray, marks_there: np.ndarray) -> np.ndarray:
    """What takes pixels of one picture to those of another, (3, 2), by marks of the same face in both."""
    a, w = np.c_[marks_here[:468, :2], np.ones(468)], np.ones(468)
    for _ in range(8):
        to = np.linalg.lstsq(a * w[:, None], marks_there[:468, :2] * w[:, None], rcond=None)[0]
        w = 1 / np.maximum(np.linalg.norm(a @ to - marks_there[:468, :2], axis=1), 2.0) ** .5
    return to


def together(marks, picture: np.ndarray, seen: np.ndarray):
    """The marks of a mesh and those of the picture that it was made from, both by what the picture shows of its eyes and its mouth."""
    wider = gaze.opened(picture, seen)
    if len(its := np.flatnonzero(np.abs(wider - seen).max(1) > 0)):
        pixels, at = marks.pixels.copy(), marks.at.copy()
        pixels[its] += (wider - seen)[its, :2] @ np.linalg.inv(between(marks.pixels, seen)[:2])
        at[its] = marks.view.lift(pixels[its])[0]
        marks = replace(marks, pixels=pixels, at=at)
    shut = apart(seen[:, :2]) < (.02 if apart(marks.at) < .03 else .01)
    return marks.lipped(shut), gaze.lipped(picture, wider) if shut else wider


def _both(v: View, picture: np.ndarray, to: np.ndarray, some: np.ndarray, flat: np.ndarray):
    px = np.c_[some % v.size + .5, some // v.size + .5, np.ones(len(some))] @ to
    inside = (px > 1).all(1) & (px[:, 0] < picture.shape[1] - 2) & (px[:, 1] < picture.shape[0] - 2)
    return lab(flat[some[inside]] / 255), lab(picture[px[inside, 1].astype(int), px[inside, 0].astype(int)] / 255), inside


def nearer(v: View, picture: np.ndarray, to: np.ndarray) -> np.ndarray:
    """The same laid better over a whole figure, whose face alone says too little of how large the rest is: until the colours agree most."""
    from scipy.optimize import minimize

    on = np.flatnonzero(v.face >= 0)
    some = on[np.random.default_rng(0).choice(len(on), min(9000, len(on)), replace=False)]
    flat, middle = v.picture(0).reshape(-1, 3), np.array([some % v.size, some // v.size]).mean(1)
    there, size = np.append(middle, 1) @ to, np.sqrt(abs(np.linalg.det(to[:2])))

    def laid(x):
        x = np.asarray(x)
        k = to[:2] * np.exp(x[:2])[None]
        return np.vstack([k, there + x[2:] * 100 * size - middle @ k])

    def off(x):
        a, b, inside = _both(v, picture, laid(x), some, flat)
        return float(np.minimum(np.linalg.norm(a - b, axis=1), 45).sum() + 45 * (~inside).sum()) / len(some)

    best = min(((off(x), tuple(x)) for x in ([s, s, dx, dy] for s in (-.08, -.04, 0, .04, .08) for dx in (-.1, 0, .1) for dy in (-.3, -.15, 0, .15, .3))), key=lambda t: t[0])
    got = minimize(off, best[1], method="Nelder-Mead", options={"maxiter": 160, "initial_simplex": np.array(best[1]) + np.vstack([np.zeros(4), np.diag([.03, .03, .08, .08])])})
    return laid(got.x)


def _ground(picture: np.ndarray) -> np.ndarray:
    """The colours behind whoever is in a picture, from its rim above the shoulders."""
    h = picture.shape[0] // 3
    return lab(np.concatenate([picture[:8].reshape(-1, 3), picture[:h, :8].reshape(-1, 3), picture[:h, -8:].reshape(-1, 3)]) / 255)


def unlit(picture: np.ndarray | None, own: np.ndarray | None) -> tuple[np.ndarray | None, str]:
    """A picture of somebody without its light, by the same one that has none (``light.py``), and what was done, in words; as it is where there is none,
    or one of somebody else."""
    if picture is None or own is None:
        return picture, ""
    from PIL import Image

    if own.shape != picture.shape:
        own = np.asarray(Image.fromarray(own).resize(picture.shape[1::-1], Image.Resampling.LANCZOS))
    seen, own, ground = lab(picture / 255), lab(own / 255), np.median(_ground(picture), 0)
    its = np.linalg.norm(seen - ground, axis=2) > 10
    if its.sum() < 5000:
        return picture, "its light and shade stay in it: too little stands out of its ground"
    if not (alike := light.same(seen, own, its)) >= light.SAME:
        return picture, light.LEFT.format(alike)
    new = light.out_of(seen, own, its, np.zeros(its.shape), ground)
    return np.round(255 * rgb(new)).astype("u1"), light.TAKEN.format(*light.much(seen, new, its))


def as_in_picture(s: Surface, v: View, picture: np.ndarray, to: np.ndarray, log=lambda *_: None) -> Surface:
    """The mesh with the colours of the picture, which ``v`` shows as it does. They are moved, not painted over, so what the picture doesn't show goes along."""
    from scipy.ndimage import binary_erosion, map_coordinates

    on = binary_erosion((v.face >= 0).reshape(v.size, v.size), iterations=max(v.size // 80, 1)).ravel()  # at its rim one lies over the other's ground
    mine, theirs, _ = _both(v, picture, to, np.flatnonzero(on), v.picture(0).reshape(-1, 3))
    ground = np.median(_ground(picture), 0)
    ok = (np.linalg.norm((mine - theirs) * (.7, 1, 1), axis=1) < 45) & ~((np.linalg.norm(theirs - ground, axis=1) < 8) & (np.linalg.norm(mine - ground, axis=1) > 20))
    if ok.sum() < 2000:
        log("its colours stay: the picture doesn't lie over it")
        return s
    mine, theirs = mine[ok], theirs[ok]
    middle, of = tones(mine)
    n = np.bincount(of, minlength=len(middle))
    keep = np.flatnonzero(n > .002 * len(mine))
    by = np.array([np.median(theirs[of == i] - mine[of == i], 0) for i in keep]) * (.7, 1, 1)  # a picture has light and shade in it
    middle, n = middle[keep], n[keep]
    led = rgb(table(middle, n, by))
    was = s.pictures["colour"]
    flat, out = was.reshape(-1, 3), np.empty((was.shape[0] * was.shape[1], 3), np.uint8)
    for i in range(0, len(flat), 1 << 21):
        at = flat[i:i + (1 << 21)].T * (32 / 255)
        for k in range(3):
            out[i:i + (1 << 21), k] = np.clip(map_coordinates(led[..., k], at, order=1) * 255 + .5, 0, 255)
    log(f"its colours were {np.average(np.linalg.norm(by, axis=1), weights=n):.0f} away from the picture's in the mean, {np.linalg.norm(by, axis=1).max():.0f} at most (black to white is 100)")
    return replace(s, pictures={**s.pictures, "colour": out.reshape(was.shape)})


class Shown:
    """A picture of a head laid over the mesh that was made from it, by the marks that a detector finds on both: it knows skin, brows, lips and hair
    better than the mesh's own colours do. Told of places, it says what they wear there and how much that holds. ``own``: that picture without light.
    ``frame``: which triangles of the mesh are glasses, for what is seen there is worn by them alone."""

    def __init__(self, marks, picture: np.ndarray, seen: np.ndarray, own: np.ndarray | None = None, frame: np.ndarray | None = None,
                 size: int = 1536, wider: float = 1.9):
        from scipy.interpolate import RBFInterpolator
        from scipy.ndimage import distance_transform_edt, gaussian_filter

        near = marks.view
        self.looks = gaze.both(picture, seen)
        self.marks, self.picture = marks, picture if own is None else own
        self.v = View(near.surfaces, near.middle, wider * near.size / near.k, size, rays=near.rays)
        n, h, w = 193, *picture.shape[:2]
        a = (marks.pixels[:468] - near.size / 2) * self.v.k / near.k + size / 2
        first = between(a, seen)
        off = seen[:468, :2] - np.c_[a, np.ones(468)] @ first
        g = np.linspace(0, size, n)
        grid = np.stack(np.meshgrid(g, g), -1).reshape(-1, 2)
        far = np.linalg.norm(grid[:, None] - a[None, ::4], axis=2).min(1) * wider / size
        bent = RBFInterpolator(a / size, off, kernel="thin_plate_spline", smoothing=1e-4, neighbors=80)(grid / size)
        self.grid = (np.c_[grid, np.ones(len(grid))] @ first + bent * (1 - step(far, .04, .15))[:, None]).reshape(n, n, 2)
        # What lies behind the head, in the one and in the other, and where the two aren't of one colour at all, holds nowhere.
        y, x = np.mgrid[:size, :size] + .5
        at = self._to(np.stack([x, y], -1) / size)
        there, mine = lab(looked_up(self.picture, at / (w, h)) / 255), lab(self.v.picture(0).reshape(size, size, 3) / 255)
        rim = _ground(self.picture)
        on = self.v.face.reshape(size, size) >= 0
        soft = lambda v: gaussian_filter(np.where(on[..., None], v, 0), (size / 120,) * 2 + (0,)) / np.maximum(gaussian_filter(on * 1.0, size / 120), .05)[..., None]  # noqa: E731
        alike = 1 - step(np.linalg.norm((soft(there) - soft(mine)) * (.6, 1, 1), axis=2), 16, 32)
        behind = np.linalg.norm(there - np.median(rim, 0), axis=2) < 4 + 2 * np.linalg.norm(np.std(rim, 0))
        behind = distance_transform_edt(~(gaussian_filter(behind * 1.0, size / 300) > .8)) / size
        # Shade that fell on the skin as the picture was taken, under a jaw, is no colour of it: where it is darker there than the mesh has it.
        i, j = a[[50, 280, 101, 330, 205, 425, 36, 266, 151, 9]].astype(int).T
        skin = on * (1 - step(np.linalg.norm((mine - np.median(mine[j, i], 0)) / (30, 14, 14), axis=2), .8, 1.4))
        light = lambda v, wide: gaussian_filter(v[..., 0] * skin, wide) / np.maximum(gaussian_filter(skin, wide), .05)  # noqa: E731
        self.lift = np.zeros((size, size))
        if (skin > .5).sum() > 500:
            off = light(there, size / 60) - light(mine, size / 60)
            self.lift = gaussian_filter(.8 * np.clip(np.median(off[skin > .5]) - off - 4, 0, 24) * skin, size / 150)
            # Nor is a lamp that was mirrored in it, broad on a brow and in each pore: the engine's lamps do that again.
            off = light(there, size / 150) - light(mine, size / 60)
            self.lift -= .7 * np.clip(off - np.median(off[skin > .5]) - 4, 0, 30) * skin + .6 * np.clip(there[..., 0] - light(there, size / 150) - 4, 0, 30) * skin
        self.good = alike * step(distance_transform_edt(on) / size, .003, .014) * step(behind, .003, .014)
        within, known = np.minimum(at, (w, h) - at).min(2) / max(w, h), self.good > .85
        self.good = self.good * step(within, 0, .006)  # what lies past the picture's edge isn't in it
        self.clear = self.good
        self.light = there[..., 0]
        ears = marks.back(marks.at[[234, 454]])
        self.wide = marks.wide * float(np.linalg.norm(ears[0] - ears[1]) / np.linalg.norm(marks.at[234] - marks.at[454])) * self.v.k  # of the face, in points of it
        eyes = np.min([np.hypot(x - q[0], y - q[1]) for q in a[[33, 133, 263, 362]]], 0) < .17 * self.wide  # and what is worn before them
        self.stuffs = self._stuffs(soft(there), np.median(there[j, i], 0), known, known & (within > 0) & ~eyes)
        if frame is not None:
            self.clear = self.good * step(distance_transform_edt(~(on & frame[np.maximum(self.v.face, 0)].reshape(size, size))) / size, .003, .008)

    def _stuffs(self, c: np.ndarray, skin: np.ndarray, known: np.ndarray, plain: np.ndarray, least: float = .06) -> list[tuple[np.ndarray, np.ndarray, float]]:
        """What the head shows of its own, by colour: skin, hair, a beard; and how light the finer things are in the largest square of the picture that shows
        nothing else: strands, a weave, of skin the pores alone, for its folds have their places;
        and which way these run, as an angle from its rows. ``known``: where the colours are told from; ``plain``: where a square may lie."""
        from scipy.cluster.vq import kmeans2
        from scipy.ndimage import distance_transform_cdt, gaussian_filter, maximum_filter, uniform_filter

        out, wide = [], self.wide
        its = c[known]
        if len(its) < 5000:
            return out
        for m in kmeans2(its[np.random.default_rng(0).permutation(len(its))[:20000]], 9, minit="++", seed=1)[0]:
            like = plain & (np.linalg.norm((c - m) * (.5, 1, 1), axis=2) < 9)
            far = distance_transform_cdt(np.pad(uniform_filter(like * 1.0, 9) > .7, 1), "chessboard")[1:-1, 1:-1]
            j, i = np.unravel_index(far.argmax(), far.shape)
            half, pores = int(far[j, i]) - 1, np.linalg.norm((m - skin) * (.4, 1, 1)) < 13
            if 2 * half > least * wide:
                if pores or np.linalg.norm(m[1:] - skin[1:] * (m[0] + 16) / (skin[0] + 16)) < 4:  # or it may be skin in shade: no more than is needed, where the deepest fold is the least deep
                    half = min(half, int((.045 if pores else .08) * wide))
                    folds = maximum_filter(np.abs(gaussian_filter(self.light, .003 * wide) - gaussian_filter(self.light, .02 * wide)), 2 * half)
                    j, i = np.unravel_index(np.where(far > half, folds, np.inf).argmin(), far.shape)
                there = self.light[j - half:j + half, i - half:i + half]
                fine = there - gaussian_filter(there, (.005 if pores else .018) * wide)
                most = min(5 if pores else 30, 3.5 * float(np.median(np.abs(fine))))  # what is everywhere there, not a freckle or a seam
                fine = np.clip(fine, -most, most)
                ga, gb = np.gradient(gaussian_filter(fine, 1.0))
                out.append((m, fine, np.pi / 2 + np.arctan2(2 * (ga * gb).sum(), (ga * ga - gb * gb).sum()) / 2))
        return out

    def _flat(self, x: np.ndarray) -> tuple:
        """Where places lie, as rows and columns in points of the picture, once what is round the head is laid flat, and what is on it."""
        middle = (self.marks.at[234] + self.marks.at[454])[None] / 2
        v = (self.marks.back(x) - self.marks.back(middle)) * self.v.k
        return (-v[:, 2], np.arctan2(v[:, 0], -v[:, 1]) * .575 * self.wide), (v[:, 1], v[:, 0])

    def combed(self, s: Surface) -> None:
        """Learns which way strands run on the head from its relief, whose furrows go along with them."""
        from scipy.ndimage import gaussian_filter

        e = edges(s.faces[(np.linalg.norm(s.points - self.marks.at[1], axis=1) < 2 * self.marks.wide)[s.faces].all(1)])
        n = normals(s.points, s.faces)
        bend = np.linalg.norm(n[e[:, 0]] - n[e[:, 1]], axis=1) / np.maximum(np.linalg.norm(s.points[e[:, 0]] - s.points[e[:, 1]], axis=1), 1e-9)
        bend = np.minimum(bend, np.percentile(bend, 90)) ** 2
        self.cell, self.runs = .05 * self.wide, []
        for a, b in self._flat(s.points):
            da, db = a[e[:, 1]] - a[e[:, 0]], b[e[:, 1]] - b[e[:, 0]]
            ok = np.hypot(da, db) < self.cell
            at, turn = [self._cell(v[e[ok, 0]]) for v in (a, b)], 2 * np.arctan2(db[ok], da[ok])
            much, c, d, many, c0, d0 = (gaussian_filter(np.bincount(at[0] * 200 + at[1], w, 40000).reshape(200, 200), 1.5) + 1e-9
                                        for w in (bend[ok], bend[ok] * np.cos(turn), bend[ok] * np.sin(turn), np.ones(ok.sum()), np.cos(turn), np.sin(turn)))
            self.runs.append(np.arctan2(d / much - d0 / many, c / much - c0 / many) / 2 + np.pi / 2)

    def _cell(self, v: np.ndarray) -> np.ndarray:
        return np.clip(np.floor(v / self.cell).astype(int) + 100, 0, 199)

    def grain(self, x: np.ndarray, normal: np.ndarray, colour: np.ndarray) -> np.ndarray:
        """How much lighter or darker than their colour (Lab) places are where the picture doesn't reach, had they the finer things of what is of their
        colour in it. Pieces of that are laid round the head, each from another place of the square and led into the next."""
        out = np.zeros(len(x))
        if not self.stuffs:
            return out
        off = np.stack([np.linalg.norm((colour - m) * (.7, 1, 1), axis=1) for m, *_ in self.stuffs], 1)
        which, much = off.argmin(1), 1 - step(off.min(1), 7, 13)
        n = self.marks.back(x + 1e-3 * normal) - self.marks.back(x)
        above = step(np.abs(n[:, 2]) / np.maximum(np.linalg.norm(n, axis=1), 1e-12), .6, .85)
        flat = self._flat(x)
        for i, (_, fine, runs) in enumerate(self.stuffs):
            for (a, b), table, share in zip(flat, self.runs, (1 - above, above)):
                on = np.flatnonzero((which == i) & (much * share > 0))
                if len(on):
                    out[on] += much[on] * share[on] * _strewn(fine, a[on], b[on], lambda a, b: runs - table[self._cell(a), self._cell(b)])  # noqa: B023
        return out

    def _to(self, uv: np.ndarray) -> np.ndarray:
        return looked_up(self.grid, (uv * (self.grid.shape[0] - 1) + .5) / self.grid.shape[0])

    def __call__(self, x: np.ndarray, normal: np.ndarray, over: bool = False, own: bool = False) -> tuple[np.ndarray, np.ndarray]:
        """``own``: the places are of the very mesh that the picture was laid over, so what lies behind another part of it, however little, isn't
        seen; a skin that was fitted to that mesh lies a few millimetres beside it."""
        x, ahead = self.marks.back(x), self.marks.back(x + 1e-3 * normal)
        px, size = self.v.pixels(x), self.v.size
        uv, (h, w) = px[:, :2] / size, self.picture.shape[:2]
        colour = looked_up(self.picture, self._to(uv) / (w, h)) / 255
        i, j = (np.clip(px[:, k].astype(int), 0, size - 1) for k in (0, 1))
        colour = rgb(lab(colour) + self.lift[j, i][:, None] * (1, 0, 0))
        behind = np.nan_to_num(np.abs(px[:, 2] - self.v.far[j * size + i]), posinf=1, nan=1) * self.v.k / size
        faces = -(unit(ahead - x) @ self.v.axes[1])
        most = (1 + 1.5 * np.sqrt(np.maximum(1 - faces ** 2, 0)) / np.maximum(faces, .2)) / size if own else .005  # as far as it slopes over a point of the picture
        holds = step(faces, .30, .65) * (1 - step(behind, most, 2.4 * most)) * (self.good if over else self.clear)[j, i]
        return colour, holds * ((uv > 0) & (uv < 1)).all(1)


def _strewn(square: np.ndarray, a: np.ndarray, b: np.ndarray, turn=lambda a, b: 0.0) -> np.ndarray:
    """A square of a stuff without end: windows that overlap by half, each onto a place of it that chance gives and turned by as much as ``turn`` says
    for its middle."""
    size = len(square) // 4
    total, much = np.zeros(len(a)), np.zeros(len(a))
    for da in (0, 1):
        for db in (0, 1):
            i, j = np.floor(a / size).astype(int) - da, np.floor(b / size).astype(int) - db
            u, v = a - (i + 1) * size, b - (j + 1) * size  # from the window's middle, so far each way as it is large
            p, q = (((i * k + j * l + 77) % 1009 * m % 997 / 997 - .5) * (len(square) - 2.84 * size) + len(square) / 2 for k, l, m in ((131, 389, 571), (443, 233, 757)))
            t = turn((i + 1.0) * size, (j + 1.0) * size)
            w = (np.cos(np.pi * u / (2 * size)) * np.cos(np.pi * v / (2 * size))) ** 2
            total += w * square[(p + u * np.cos(t) - v * np.sin(t)).astype(int).clip(0, len(square) - 1), (q + u * np.sin(t) + v * np.cos(t)).astype(int).clip(0, len(square) - 1)]
            much += w * w
    return total / np.sqrt(np.maximum(much, 1e-9))


def worn(s: Surface, shown: Shown, log=lambda *_: None, over: bool = False) -> Surface:
    """The mesh in what a picture shows on it. Where the picture doesn't reach, what is near and of a like colour there says how the mesh's own differs."""
    if not over:
        shown.combed(s)
    n, own = normals(s.points, s.faces), s.colours
    there, holds = shown(s.points, n, over, own=True)
    c, some = lab(own), np.flatnonzero(holds > .8)
    if len(some) < 500:
        return s
    wide = shown.marks.wide
    some = np.random.default_rng(0).permutation(some)[:3000]
    like = lambda x, c: np.c_[x / (.3 * wide), c * (.6, 1, 1) / 9].astype("f4")  # noqa: E731
    a, b, off = like(s.points, c), like(s.points[some], c[some]), (lab(there[some]) - c[some]).astype("f4")
    by = np.zeros_like(a[:, :3])
    for i in range(0, len(a), 8192):
        p = a[i:i + 8192]
        w = np.exp(p @ b.T - .5 * ((p * p).sum(1)[:, None] + (b * b).sum(1)))
        by[i:i + 8192] = w @ off / (w.sum(1) + .5)[:, None]  # and nothing where nothing is like it
    im = s.pictures["colour"].copy()
    h, w_ = im.shape[:2]
    for part in covered((s.uv * (w_, h)).reshape(-1, 2), np.arange(3 * len(s.faces)).reshape(-1, 3), w_, h):
        x, y, t, b, c_ = part()
        ok = (x >= 0) & (x < w_) & (y >= 0) & (y < h)
        x, y, t, share = x[ok], y[ok], t[ok], np.stack([1 - b[ok] - c_[ok], b[ok], c_[ok]], 1)[..., None]
        mix = lambda v: (v[s.faces[t]] * share).sum(1)  # noqa: B023, E731
        colour, much = shown(mix(s.points), unit(mix(n)), over, own=True)
        led = lab(im[y, x] / 255) + mix(by)
        if not over:
            led[:, 0] += shown.grain(mix(s.points), unit(mix(n)), mix(lab(own)) + mix(by)) * (1 - much)
        led = rgb(led)
        im[y, x] = np.clip((led + (colour - led) * much[:, None]) * 255 + .5, 0, 255).astype(np.uint8)
    log(f"the picture shows {np.mean(holds > .5):.0%} of the head, the rest is led by it")
    return replace(s, pictures={**s.pictures, "colour": edged(im, s.uv, np.ones(len(s.faces), bool))})


def led_into(s: Surface, share: np.ndarray, near, other: Surface) -> Surface:
    """The surface's picture turned into another's colours, by so much at each of its points. ``near``: the ``Near`` of the other."""
    on = np.flatnonzero(share[s.faces].max(1) > .01)
    if not len(on):
        return s
    f, its = near(s.points, among=6)
    alike = np.linalg.norm(lab(looked_up(other.pictures["colour"], (other.uv[f] * its[..., None]).sum(1)) / 255) - lab(s.colours), axis=1)
    share = share * smoothed(1 - step(alike, 22, 40), mean_of(s.faces, len(s.points)), 4)  # not skin into cloth
    im = s.pictures["colour"].copy()
    h, w = im.shape[:2]
    for part in covered((s.uv[on] * (w, h)).reshape(-1, 2), np.arange(3 * len(on)).reshape(-1, 3), w, h):
        x, y, t, b, c = part()
        ok = (x >= 0) & (x < w) & (y >= 0) & (y < h)
        x, y, t = x[ok], y[ok], on[t[ok]]
        corner = np.stack([1 - b[ok] - c[ok], b[ok], c[ok]], 1)
        p, k = (s.points[s.faces[t]] * corner[..., None]).sum(1), (share[s.faces[t]] * corner).sum(1)[:, None]
        f, its = near(p, among=6)
        theirs = looked_up(other.pictures["colour"], (other.uv[f] * its[..., None]).sum(1))
        k = k * (1 - step(np.linalg.norm(lab(theirs / 255) - lab(im[y, x] / 255), axis=1), 30, 60))[:, None]
        im[y, x] = np.clip(im[y, x] * (1 - k) + theirs * k + .5, 0, 255).astype(np.uint8)
    return replace(s, pictures={**s.pictures, "colour": edged(im, s.uv, np.isin(np.arange(len(s.faces)), on))})


__all__ = ["Shown", "as_in_picture", "between", "led_into", "nearer", "step"]
