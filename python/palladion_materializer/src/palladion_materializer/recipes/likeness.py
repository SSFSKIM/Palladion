"""The picture that a mesh was made from, laid on it.

A generator places the points of its solid by the picture's own camera, but paints them anew: it shifts the colours and makes up soft detail.
The picture has all of it, sharp, for the side that it shows. So that side wears the picture itself. What is alike on both sides wears it on the
other, too. All else keeps the generator's detail, in colours that are led to the picture's; what these have nowhere was made up, and goes.

Lengths are the mesh's own, colours are CIE Lab unless they are said to be else."""

from __future__ import annotations

import traceback
from threading import Lock
from typing import Callable, NamedTuple

import numpy as np

from . import light
from .bake import covered, encoded, opened, whole, written
from .colour import lab, linear, looked_up, rgb, step, table, through, tones
from .glb import Glb, Unread, shown, textures
from .over import mean_of, normals, smoothed
from .rays import CORES, Rays, across, in_parts, unit

FAR = .5 / np.tan(np.radians(20))  # how far before the middle of its cube a generator has the camera (``card/models.py``: it is told 40 degrees)
FINE = 1024  # points of a view on a unit of length: about as many as the picture has
ALIKE, SURELY = .75, .85  # how alike picture and solid must be for the colours, and for the picture itself
MOST, SMALL = 2048, 32  # points a side of a picture that are looked at, about twice as many as a view has; and with fewer it shows nothing
FEW = 1000  # places that say something of colours: with fewer nobody knows
CUBE = .55  # the generator's cube goes from -.5 to .5, and it fills it
FAR_OFF = .5, .9  # of its size: what is seen says all of a place that is hidden so near, as a ball's back is, and nothing of one so far
TWICE = .01  # of a layout may lie over itself, about ten times as much as in generated ones
NOBODY = np.iinfo(np.int32).max
CLEAR = {"KHR_materials_transmission", "KHR_materials_diffuse_transmission", "KHR_materials_volume"}
LOW = 6  # points round what ends before another thing in which the two never lie quite alike


class Unsure(Exception):
    """Why a mesh keeps its own colours, in the author's words."""


class Solid(NamedTuple):
    points: np.ndarray  # in the generator's cube: y up, the camera before +z
    faces: np.ndarray
    uv: np.ndarray  # (m, 3, 2) by corner, v downwards


class Matter(NamedTuple):
    """How rough (the second colour) and how much of a metal (the third) a generator says that its solid is, and by how much each colour counts."""

    pixels: np.ndarray
    by: np.ndarray

    def at(self, uv: np.ndarray) -> np.ndarray:
        return looked_up(self.pixels, uv) * self.by / 255


def over(g: Glb, picture: bytes, unlit: bytes | None = None) -> dict[str, str]:
    """Lays a picture on the mesh that was made from it, a plain one (``thin.meant``), in place; what was done, in words. The mesh was paid for and is
    good without this, so whatever is in the way, it stays as it is, and the words say why. ``unlit``: the same picture without light (``light.py``)."""
    try:
        return {"picture": _over(g, picture, unlit)}
    except Unsure as e:
        return {"picture": f"its colours stay: {e}"}
    except Unread as e:
        return {"picture": f"its colours stay: the mesh {e}"}
    except (ArithmeticError, IndexError, MemoryError, ValueError) as e:  # what numbers that nobody thought of end in, and not every fault of ours
        traceback.print_exc()
        return {"picture": f"its colours stay: the picture couldn't be laid on it ({type(e).__name__}: {e})"}


def _over(g: Glb, picture: bytes, unlit: bytes | None) -> str:
    (solid, material, image), seen = _plain(g), _seen(picture)
    worn, pbr, uses = opened(g.picture(image)), material["pbrMetallicRoughness"], dict(textures(material))
    if (factor := np.array(pbr.get("baseColorFactor", (1, 1, 1, 1)), float))[:3].tolist() != [1, 1, 1]:  # it goes into the picture
        tinted = whole(encoded(linear(np.arange(256)[:, None] / 255) * factor[:3]))
        worn = np.concatenate([tinted[worn[..., :3], (0, 1, 2)], worn[..., 3:]], 2)
    use, matter = uses.get("metallicRoughnessTexture"), np.array([[(0, 255, 255)]])
    if use and use.get("texCoord", 0) == uses["baseColorTexture"].get("texCoord", 0):
        matter = opened(g.picture(shown(g.doc["textures"][use["index"]])))[..., :3]
    elif use:
        matter = np.array([[(0, 255, 0)]])
    new, said = painted(solid, worn[..., :3], seen, Matter(matter, np.array([1, pbr.get("roughnessFactor", 1), pbr.get("metallicFactor", 1)])),
                        None if unlit is None else _seen(unlit, seen.shape))
    if new is not None:
        g.doc["images"][image] = {"bufferView": g.hold(written(np.concatenate([new, worn[..., 3:]], 2), 1)), "mimeType": "image/png"}
        for t in g.doc["textures"]:
            if shown(t) == image:
                t.pop("extensions", None)
                t["source"] = image
        if "baseColorFactor" in pbr:
            pbr["baseColorFactor"] = [1.0, 1.0, 1.0, *factor[3:].tolist()]
    return said


def _seen(picture: bytes, size: tuple | None = None) -> np.ndarray:
    """The picked picture, on a light ground where it had none, and no larger than is of use; or one that goes with it, as large as that (``size``)."""
    try:
        seen = opened(picture)
    except Unread as e:
        raise Unsure(f"the picked picture {e}") from None
    if min(seen.shape[:2]) < SMALL:
        raise Unsure(f"the picked picture is {seen.shape[1]} x {seen.shape[0]}, too small")
    if max(seen.shape[:2]) > MOST or size and seen.shape[:2] != size[:2]:  # an author's photo
        from PIL import Image

        im = Image.fromarray(seen)
        im = im.resize(size[1::-1], Image.Resampling.LANCZOS) if size else (im.thumbnail((MOST, MOST)), im)[1]
        seen = np.asarray(im)
    if seen.shape[2] == 4:
        seen = whole(seen[..., :3] / 255 * (much := seen[..., 3:] / 255) + .8 * (1 - much))
    return seen


def _plain(g: Glb) -> tuple[Solid, dict, int]:
    """The one look at whether a mesh is as a generator gives it, which is all that is understood here: one opaque material, whose colours are a picture
    of its own, and a size and place that go with the camera. The solid, its material and that picture's number."""
    its = [d for d in g.drawn() if len(d.faces)]
    used = {d.primitive.get("material") for d in its}
    material = g.doc["materials"][used.pop()] if len(used) == 1 and None not in used else {}
    uses = dict(textures(material))
    if "baseColorTexture" not in uses or any("COLOR_0" in d.primitive["attributes"] for d in its):
        raise Unsure("they aren't one picture")
    if material.get("alphaMode", "OPAQUE") != "OPAQUE" or CLEAR & set(material.get("extensions", ())):
        raise Unsure("something shows through it")
    paint = uses["baseColorTexture"]
    image = shown(g.doc["textures"][paint["index"]])
    if sum(shown(g.doc["textures"][t["index"]]) == image for m in g.doc["materials"] for _, t in textures(m)) > 1:
        raise Unsure("their picture says something else of it, too")
    if any(k not in d.primitive["attributes"] for d in its for k in (f"TEXCOORD_{u.get('texCoord', 0)}" for u in uses.values())):
        raise Unsure("it isn't laid out")
    shift = np.cumsum([0, *(len(d.points) for d in its)])
    faces = np.concatenate([(d.faces[:, ::-1] if d.mirrored else d.faces) + s for d, s in zip(its, shift)])
    uv = np.concatenate([g.table(d.primitive["attributes"][f"TEXCOORD_{paint.get('texCoord', 0)}"]).astype(float) for d in its])[faces]
    if not (uv.min() > -1e-3 and uv.max() < 1 + 1e-3):
        raise Unsure("its layout goes beyond its picture")
    used, faces = np.unique(faces, return_inverse=True)  # what no triangle has may lie anywhere
    points = np.concatenate([d.points for d in its])[used]
    if np.abs(points).max() > CUBE or np.ptp(points, axis=0).max() < CUBE:
        raise Unsure("it hasn't the size and place of what is made from a picture")
    return Solid(points, faces.reshape(-1, 3), uv), material, image


def _soft(v: np.ndarray, wide: float) -> np.ndarray:
    """A picture blurred, its colours side by side."""
    from scipy.ndimage import gaussian_filter

    if v.ndim == 2:
        return gaussian_filter(v, wide)
    return np.stack(in_parts(lambda s: gaussian_filter(v[..., s.start], wide), v.shape[2], 1), -1)


def _taken(v: np.ndarray, at: np.ndarray, order: int = 1) -> np.ndarray:
    """A picture's values between its points at places (x, y); ``order`` 3 is for one that went through ``_sharp``."""
    from scipy.ndimage import map_coordinates

    get = lambda k: map_coordinates(k, (at[..., 1] - .5, at[..., 0] - .5), order=order, prefilter=False, mode="nearest")  # noqa: E731
    return get(v) if v.ndim == 2 else np.stack([get(v[..., k]) for k in range(v.shape[2])], -1)


def _sized(v: np.ndarray, high: int, wide: int) -> np.ndarray:
    from scipy.ndimage import zoom

    by = high / v.shape[0], wide / v.shape[1]
    if by[0] < 1:
        v = _soft(v, .45 / by[0])
    get = lambda s: zoom(v[..., s.start] if v.ndim > 2 else v, by, order=1, grid_mode=True, mode="nearest")[:high, :wide]  # noqa: E731
    return get(None) if v.ndim == 2 else np.stack(in_parts(get, v.shape[2], 1), -1)


class View:
    """The solid as the camera of its picture sees it, ``FINE`` points to a unit of its length."""

    def __init__(self, s: Solid, worn: np.ndarray, matter: Matter | None = None):
        flat = s.points[:, :2] * (FAR / (FAR - s.points[:, 2]))[:, None]
        low, high = flat.min(0), flat.max(0)
        edge = .06 * float((high - low).max())
        self.corner = np.array([low[0] - edge, high[1] + edge])
        self.shape = high_, wide = tuple(np.ceil((high - low + 2 * edge) * FINE).astype(int)[::-1])
        y, x = np.mgrid[:high_, :wide] + .5
        self.xy = np.stack([x, y], -1)
        way = unit(np.stack([self.corner[0] + x.ravel() / FINE, self.corner[1] - y.ravel() / FINE, np.full(x.size, -FAR)], 1))
        hit = Rays(s.points, s.faces).cast(np.broadcast_to((0, 0, FAR), way.shape), way)
        self.face, self.way = hit.face.reshape(self.shape), way.reshape(*self.shape, 3)
        self.on = self.face >= 0
        if self.on.sum() < FEW:
            raise Unsure("hardly anything of it is seen from in front")
        f, share = self.face[self.on], np.stack([1 - hit.second - hit.third, hit.second, hit.third], 1)[hit.face >= 0][..., None]
        self.places, uv = (s.points[s.faces[f]] * share).sum(1), (s.uv[f] * share).sum(1)
        self.deep = np.full(self.shape, np.inf)
        self.deep[self.on] = FAR - self.places[:, 2]
        self.facing = np.zeros(self.shape)
        self.facing[self.on] = np.abs((unit(across(s.points, s.faces))[f] * self.way[self.on]).sum(1))
        self.colour = np.zeros((*self.shape, 3))  # sRGB
        self.colour[self.on] = looked_up(worn, uv) / 255
        self.gloss, self.metal = np.zeros(self.shape), np.zeros(self.shape)  # how much it mirrors lamps, by what the generator says; and all else
        if matter is not None:
            its = matter.at(uv)
            self.metal[self.on] = step(its[:, 2], .3, .7)
            self.gloss[self.on] = (1 - step(its[:, 1], .3, .5)) * (1 - self.metal[self.on])

    def pixels(self, p: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
        """Where places are seen, and how far before the camera they lie."""
        deep = FAR - p[:, 2]
        at = p[:, :2] * (FAR / deep)[:, None]
        return (at - self.corner) * (FINE, -FINE), deep

    def ends(self) -> np.ndarray:
        """How many points each is from where one thing ends before another, or before the ground."""
        from scipy.ndimage import distance_transform_edt, maximum_filter, minimum_filter

        slope = 3 / FINE / np.maximum(self.facing, .12)  # so much deeper it may be two points aside and be the same surface
        deep = np.where(self.on, self.deep, 9)
        return distance_transform_edt((maximum_filter(deep, 3) - minimum_filter(deep, 3) <= 1.5 * slope + 4 / FINE) & self.on)


# -- where the picture lies ------------------------------------------------------------------------------------------------------
class Ground:
    """The colour of an even ground behind a picture's thing, from where nothing stands on it: a slope, bent once."""

    def __init__(self, picture: np.ndarray, on: np.ndarray):
        self.size = np.array(on.shape[::-1])
        j, i = np.nonzero(~on)
        if len(j) < FEW:
            raise Unsure("the picture shows no ground round it")
        some = np.random.default_rng(0).choice(len(j), min(20000, len(j)), replace=False)
        b, c, k = self._bent(np.stack([i[some], j[some]], 1)), picture[j[some], i[some]], np.ones(len(some))
        for _ in range(4):
            self.fit = np.linalg.lstsq(b * k[:, None], c * k[:, None], rcond=None)[0]
            k = 1 / (1 + (np.linalg.norm(b @ self.fit - c, axis=1) / 3) ** 2)  # a shadow on it is none of it

    def _bent(self, at: np.ndarray) -> np.ndarray:
        x, y = np.moveaxis(at / self.size.max(), -1, 0)
        return np.stack([np.ones_like(x), x, y, x * x, x * y, y * y], -1)

    def at(self, xy: np.ndarray) -> np.ndarray:
        """At places in the picture (x, y); beyond its edge as at its edge."""
        return self._bent(np.clip(xy - .5, 0, self.size - 1)) @ self.fit

    @property
    def middle(self) -> np.ndarray:
        x, y = np.meshgrid(*((np.arange(32) + .5) / 32 * n for n in self.size))
        return np.median(self.at(np.stack([x.ravel(), y.ravel()], 1)), 0)


def placed(v: View, picture: np.ndarray, side: int = 176) -> tuple[np.ndarray, float, np.ndarray]:
    """The scale and shift, (3, 2), that take points of the view to those of the picture: of all sizes and places the one where both stand out of
    the ground alike; and how alike that is, 1 at most. The generator was given a cut of the picture, and which one it doesn't say. Once with the
    colours as they are, and once more with those that the generator shifted led back, which are given, too."""
    from scipy.fft import irfft2, next_fast_len, rfft2

    by = side / max(picture.shape[:2])
    h, w = (round(n * by) for n in picture.shape[:2])
    small = _sized(picture, h, w)
    rim = np.ones((h, w), bool)
    rim[3:-3, 3:-3] = False
    there = small - Ground(small, ~rim).at(np.stack(np.mgrid[:h, :w][::-1], -1) + .5)
    there[np.linalg.norm(there, axis=2) < 2.5] = 0
    behind, size = np.median(small[rim], 0), next_fast_len(3 * side, True)
    far = rfft2(there, (size, size), (0, 1))

    def tried(s: float, mine: np.ndarray):
        m = _sized(mine, *(max(2, round(n * s * by)) for n in v.shape))[:2 * side, :2 * side]
        c = irfft2(far * np.conj(rfft2(m, (size, size), (0, 1))), (size, size), (0, 1)).sum(2) / (np.linalg.norm(m) * np.linalg.norm(there) + 1e-9)
        j, i = np.unravel_index(c.argmax(), c.shape)
        y, x = j - size * (j >= h), i - size * (i >= w)
        return float(c[j, i]), s, x / by, y / by

    def best(sizes: np.ndarray, colour: np.ndarray):
        mine = np.where(v.on[..., None], colour - behind, 0)
        return max(in_parts(lambda k: tried(sizes[k.start], mine), len(sizes), 1))

    def there_at(s, x, y):
        return _taken(small, (v.xy[v.on] * s + (x, y)) * by)

    its = lab(v.colour)
    _, *found = best(max(picture.shape[:2]) / FINE * np.geomspace(.3, 1.3, 36), its)
    led = np.zeros_like(its)
    led[v.on] = through(_led(its[v.on], there_at(*found))[0], v.colour[v.on])
    alike, s, x, y = best(found[0] * np.geomspace(.94, 1.06, 13), led)
    return np.array([[s, 0], [0, s], [x, y]]), alike, led


class Laid(NamedTuple):
    """How a picture lies over a view."""

    to: np.ndarray  # scale and shift, (3, 2)
    off: np.ndarray  # and how far beside that each point of the view is found, in the view's points

    def at(self, xy: np.ndarray) -> np.ndarray:
        """Places in the picture, of places in the view."""
        return (xy + _taken(self.off, xy)) @ self.to[:2] + self.to[2]


def _standing_out(v: np.ndarray, wide: float = 5) -> np.ndarray:
    """What stands out of its surroundings, as if there were as much of it everywhere, so that a thing can be compared in other colours."""
    d = v - _soft(v, wide)
    return d / np.sqrt(_soft((d * d).sum(2), wide) + 9)[..., None]


def laid(v: View, picture: np.ndarray, to: np.ndarray, led: np.ndarray, ground: np.ndarray) -> Laid:
    """The picture laid over the view, first the whole of it, then each part to where it goes on alike: a generator strays by some points.
    ``led``: the view's colours, and ``ground``: that of the picture, as the view has it."""
    from scipy.ndimage import binary_dilation

    high, wide = v.shape
    mine, about = np.where(v.on[..., None], led, ground), binary_dilation(v.on, iterations=max(high, wide) // 60)
    off = np.zeros((high, wide, 2))
    for part, rounds in ((8, 6), (16, 12), (8, 10), (4, 6), (2, 3)):
        h, w = high // part, wide // part
        by = np.array([w / wide, h / high])
        m, some, flow = _standing_out(_sized(mine, h, w)), _sized(about * 1.0, h, w) > .5, _sized(off, h, w) * by
        grid = _sized(v.xy, h, w) * by
        scale = min(1.0, 1 / (part * to[0, 0]))
        small = _sized(picture, *(round(n * scale) for n in picture.shape[:2]))
        scale = np.array(small.shape[1::-1]) / picture.shape[1::-1]
        slope, much = np.stack(np.gradient(m, axis=(1, 0)), -1), _soft((m * m).sum(2), 4)
        for _ in range(rounds):
            t = _standing_out(_taken(small, (((grid + flow) / by) @ to[:2] + to[2]) * scale))
            g, e = (slope + np.stack(np.gradient(t, axis=(1, 0)), -1)) / 2, (t - m) * some[..., None]
            e, also = e / (1 + (e / 1.5) ** 2), _soft((t * t).sum(2), 4)
            both = 2 * np.sqrt(much * also) / (much + also + .1)  # what one alone has says nothing of where the other lies
            a, b, c, x, y = np.moveaxis(_soft(np.stack([*((g[..., p] * g[..., q]).sum(2) * some for p, q in ((0, 0), (0, 1), (1, 1))), *((g[..., p] * e).sum(2) for p in (0, 1))], -1), 4), -1, 0)
            a, c = a + .004, c + .004
            det = a * c - b * b
            more = np.clip(np.stack([b * y - c * x, b * x - a * y], -1) / det[..., None], -1.5, 1.5)
            sure = det / (a + c) * some * both ** 2 + 1e-6
            spread = _soft(np.concatenate([(flow + more * some[..., None]) * sure[..., None], sure[..., None]], -1), 5 if part > 4 else 80 / (8 + part))
            flow = spread[..., :2] / spread[..., 2:]
        if off.any():
            off = _sized(flow, high, wide) / by
            continue
        its = _sized(v.on * 1.0, h, w) > .5  # what all of it strays by is the whole's
        p, q, k = grid[its], (grid + flow)[its], np.ones(its.sum())
        for _ in range(6):
            a, b = np.average(p, axis=0, weights=k), np.average(q, axis=0, weights=k)
            s = (k[:, None] * (p - a) * (q - b)).sum() / (k[:, None] * (p - a) ** 2).sum()
            k = 1 / (1 + np.linalg.norm((p - a) * s + b - q, axis=1) / .5)
        to = np.vstack([to[:2] * s, to[2] + ((b - s * a) / by) @ to[:2]])
        off[:] = 1e-9
    # Only where it is the better for it.
    h, w = high // 4, wide // 4
    grid, by = _sized(v.xy, h, w), np.array([w / wide, h / high])
    m, small = _standing_out(_sized(mine, h, w)), _soft(picture, 1.8 * to[0, 0])
    apart = [_soft(((_standing_out(_taken(small, x @ to[:2] + to[2])) - m) ** 2).sum(2), 6) for x in (grid, grid + _sized(off, h, w))]
    better = step((apart[0] - apart[1]) / (apart[0] + apart[1] + .1), 0, .12)
    return Laid(to, off * _soft(_sized(_soft(better, 3), high, wide), 4)[..., None])


# -- what it says of the solid ----------------------------------------------------------------------------------------------------
class Shown:
    """The picture on the solid. Told of places, it says what they wear there (Lab), and how much that holds."""

    def __init__(self, v: View, lay: Laid, picture: np.ndarray, ground: np.ndarray, unlit: np.ndarray | None = None):
        self.v, self.lay, self.white, self.lit = v, lay, None, None
        self.sharp = _sharp(picture)
        at = lay.at(v.xy)
        self.there = _taken(self.sharp, at, 3) * v.on[..., None]
        inside = ((at > 1) & (at < np.array(picture.shape[1::-1]) - 1)).all(2)
        ends, stands = v.ends(), np.linalg.norm(self.there - ground, axis=2)
        dull = v.facing - .3 * v.gloss  # what mirrors does so most where it is seen from aside
        self.sure = v.on & inside & (ends > LOW) & (dull > .4) & ~((stands < 6) & (ends < 20))
        self.sure &= ~((stands < 14) & (np.linalg.norm(lab(v.colour) - ground, axis=2) > 28))  # between hairs and leaves it shows the ground
        self.its = v.on & inside & (stands > 10)  # what stands out of the ground is the thing's own, though it isn't known just where
        self._enough()
        if unlit is not None:
            self._without_light(picture, unlit, at, ends, np.median(ground[v.on], 0))
        mine, its = lab(v.colour), self.sure
        # A metal shows the room that it stands in: how light it is itself only the generator says, and its colour and its rust the picture.
        its_own = _soft(np.stack([v.metal * (mine - self.there)[..., 0], v.metal], -1), 8)
        self.lift = v.metal * its_own[..., 0] / (its_own[..., 1] + 1e-6)
        self.there[..., 0] += self.lift
        self.table, self.by = _led(mine[its], self.there[its])
        self.led = through(self.table, v.colour)
        if self.lit is None:
            self._without_lamps()
        self.led_soft = _soft(self.led * v.on[..., None], 2) / (_soft(v.on * 1.0, 2)[..., None] + 1e-6)
        # Near an end the picture may show what is behind it: there it must be of the colour that the solid says.
        soft = _soft(v.on * 1.0, 2)[..., None] + 1e-6
        beside = np.linalg.norm(_soft((self.there - self.led) * v.on[..., None], 2) / soft * (.6, 1, 1), axis=2)
        near = (1 - step(ends, LOW, 4 * LOW)) * np.maximum(step(beside, 14, 28), 1 - step(stands, 4, 10))
        holds = inside * step(ends, 1, 4) * step(dull, .25, .5) * (1 - near)
        self.holds = np.clip(1.2 * _soft(holds, 1.5), 0, holds)

    def _without_light(self, picture: np.ndarray, unlit: np.ndarray, at: np.ndarray, ends: np.ndarray, ground: np.ndarray) -> None:
        """Takes the light out of the picture, by the same one without light; nothing where that shows something else."""
        v, (h, w) = self.v, picture.shape[:2]
        xy = (np.stack(np.mgrid[:h, :w][::-1], -1) + .5 - self.lay.to[2]) @ np.linalg.inv(self.lay.to[:2])
        its = _taken(np.where(ends > 1, 1.0, 0.0), xy) > .9
        its &= ((xy > 0) & (xy < v.shape[::-1])).all(2)
        self.same = light.same(picture, unlit, its)
        if self.same < light.SAME:
            return
        smooth = _taken(_soft(np.maximum(v.gloss, v.metal), 4) / (_soft(v.on * 1.0, 4) + 1e-3), xy)
        new = light.out_of(picture, unlit, its, smooth, ground)
        off = np.abs(_soft((picture - new)[..., 0], 4)[its])
        self.lit = float(off.mean()), float(np.percentile(off, 99))
        self.sharp = _sharp(new)
        self.there = _taken(self.sharp, at, 3) * v.on[..., None]

    def _enough(self) -> None:
        if self.sure.sum() < FEW:
            raise Unsure("too little of it is seen well enough to say how its colours lie to the picture's")

    def apart(self, led: np.ndarray) -> np.ndarray:
        """How far the picture's colours are from these round each place, most of all where they are alike: a spot that lies a little beside its own
        isn't the light one that the picture has there."""
        off = self.there - led
        some = (self.sure / (1 + (off * off).sum(2) / 14 ** 2) ** 2)[..., None]
        return _soft(off * some, 8) / np.maximum(_soft(some, 8), 1e-6)

    def _without_lamps(self) -> None:
        """Takes the lamps out that a polished thing mirrors. They lie on all three colours alike, in patches; what is small, a scratch or a speck, is
        its own. Where they hide it, it has what lies around in the generator's detail."""
        from scipy.ndimage import grey_opening, maximum_filter

        v = self.v
        if not (v.gloss > .1).any():
            return
        more = (linear(rgb(self.there)) - linear(rgb(self.led))).min(2) * v.on
        self.white = np.clip(more, 0, maximum_filter(grey_opening(more, 7), 13)) * _soft(v.gloss, 2)
        hides = step(maximum_filter(self.white, 3), .04, .2)
        some, off = v.on * (1 - hides) * (1 - step(self.white, 0, .02)), self.there - self.led
        fill, sure = np.zeros_like(off), np.zeros(some.shape)
        for wide in (6, 20, 60):
            around = _soft(np.concatenate([off * some[..., None], some[..., None]], -1), wide)
            much = (1 - sure) * step(around[..., 3], .02, .2)
            fill, sure = fill + (much / np.maximum(around[..., 3], 1e-6))[..., None] * around[..., :3], sure + much
        self.hides, self.under = _soft(hides, 1), self.led + fill
        self.there = self._without(self.there, self.white, self.hides, self.under)
        self.sure &= hides < .1
        self._enough()

    @staticmethod
    def _without(c, white, hides, under) -> np.ndarray:
        c = lab(encoded(np.maximum(linear(rgb(c)) - white[..., None], 0)))
        return c + (under - c) * hides[..., None]

    def __call__(self, p: np.ndarray, normal: np.ndarray, beside: float = 6 / FINE) -> tuple[np.ndarray, np.ndarray]:
        """``beside``: how far before or behind what is seen there a place may lie and still be it."""
        v, (xy, deep) = self.v, self.v.pixels(p)
        out, much = np.zeros_like(p), np.zeros(len(p))
        q = np.flatnonzero(((xy > 1) & (xy < np.array(v.shape[::-1]) - 1)).all(1))
        i, j = xy[q].astype(int).T
        some = np.abs(v.deep[j, i] - deep[q]) < beside
        q, i, j = q[some], i[some], j[some]
        much[q] = _taken(self.holds, xy[q]) * step(np.abs((normal[q] * v.way[j, i]).sum(1)), .2, .42)
        q = q[much[q] > 0]
        c = _taken(self.sharp, self.lay.at(xy[q]), 3)
        c[:, 0] += _taken(self.lift, xy[q])
        if self.white is not None:
            c = self._without(c, *(_taken(x, xy[q]) for x in (self.white, self.hides, self.under)))
        out[q] = c
        return out, much


def _sharp(picture: np.ndarray) -> np.ndarray:
    from scipy.ndimage import spline_filter

    return np.stack(in_parts(lambda s: spline_filter(picture[..., s.start], order=3), 3, 1), -1)


def _led(mine: np.ndarray, theirs: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """What leads the generator's colours to the picture's, as a table, and by how much each."""
    middle, of = tones(mine)
    often = np.bincount(of, minlength=len(middle))
    keep, by = np.flatnonzero(often > .002 * len(mine)), []
    for i in keep:
        # The two never lie quite alike, a polished thing mirrors lamps, and between hairs and leaves it is dark: so of all that the picture shows where
        # the generator has this colour, what is many and most like it.
        x, b = start = np.median(mine[of == i], 0), theirs[of == i]
        for _ in range(8):
            w = (1 + ((b - x) ** 2).sum(1) / 14 ** 2) ** -2
            x = w @ b / w.sum()
        by.append(x - start[0])
    return table(middle[keep], often[keep], np.array(by), else_nearest=1), np.array(by)


# -- what it doesn't show ---------------------------------------------------------------------------------------------------------
class Skin(NamedTuple):
    """The solid with its points one where its layout parts them, and what each has of its own."""

    points: np.ndarray
    faces: np.ndarray
    normal: np.ndarray
    colour: np.ndarray  # the generator's
    led: np.ndarray  # and as ``Shown.table`` leads it
    around: object  # ``over.mean_of``

    @property
    def size(self) -> float:
        return float(np.ptp(self.points, axis=0).max())

    def led_along(self, values: np.ndarray, far: float) -> np.ndarray:
        """Values of its points smoothed over the surface, about so far, as a share of its size."""
        a, b = self.points[self.faces[:, 0]], self.points[self.faces[:, 1]]
        long = float(np.median(np.linalg.norm(a - b, axis=1))) / self.size
        return smoothed(values, self.around, min(round(2 * (far / max(long, 1e-6)) ** 2), 60))


def skin_of(s: Solid, worn: np.ndarray, led: np.ndarray) -> Skin:
    points, back = np.unique(np.round(s.points, 6), axis=0, return_inverse=True)
    faces, corner = back.reshape(-1)[s.faces], looked_up(worn, s.uv) / 255
    f, n = faces.ravel(), len(points)
    mean = lambda x: np.stack([np.bincount(f, x[..., k].ravel(), n) for k in range(3)], 1) / np.maximum(np.bincount(f, minlength=n), 1)[:, None]  # noqa: E731
    return Skin(points, faces, normals(points, faces), mean(lab(corner)), mean(through(led, corner)), mean_of(faces, n))


class Other(NamedTuple):
    """The other side of a thing that is alike on both: of each point where it lies there, which way it looks there, and how alike the two are."""

    places: np.ndarray
    normal: np.ndarray
    alike: np.ndarray


def other_side(s: Skin) -> Other | None:
    """None where it is alike on no side. The generator's own colours say with where a part lies there, so that an eye comes to lie on the other eye."""
    from scipy.spatial import cKDTree

    from .stand import spread_at

    f, share = spread_at(s.points, s.faces, 60000)
    p, n, c = ((v[s.faces[f]] * share[..., None]).sum(1) for v in (s.points, s.normal, s.colour))
    n, size, middle, tree = unit(n), s.size, (p.min(0) + p.max(0)) / 2, cKDTree(p[:20000])

    def far(turn: np.ndarray, by: np.ndarray, many: int) -> tuple[np.ndarray, np.ndarray]:
        return tree.query(p[:many] @ turn.T + by)

    def start(k: slice):  # it stands about upright, turned nobody knows how
        a = np.radians(7.5 * k.start)
        m, best = np.array([np.cos(a), 0, np.sin(a)]), []
        for shift in np.linspace(-.09, .09, 5) * size:
            to = np.eye(3) - 2 * np.outer(m, m), 2 * m * (middle @ m + shift)
            best.append((np.minimum(far(*to, 2500)[0], .1 * size).mean(), k.start, *to))
        return min(best, key=lambda t: t[:2])

    def nearer(it):
        _, name, turn, by = it
        for _ in range(25):
            d, i = far(turn, by, 6000)
            k = d < np.quantile(d, .7)
            a, b = p[:6000][k], p[i[k]]
            u, _, v = np.linalg.svd((b - b.mean(0)).T @ (a - a.mean(0)))
            turn = u @ np.diag([1, 1, -np.sign(np.linalg.det(u @ v))]) @ v
            by = b.mean(0) - turn @ a.mean(0)
        d = far(turn, by, 6000)[0]
        return np.minimum(d, .1 * size).mean(), name, turn, by, np.median(d)

    few = sorted(in_parts(start, 24, 1), key=lambda t: t[:2])[:6]
    _, _, turn, by, apart = min(in_parts(lambda k: nearer(few[k.start]), len(few), 1), key=lambda t: t[:2])
    if apart > .035 * size:
        return None
    # Then each part by itself: a head that is turned a little, a wing that hangs.
    few, tone, look = p[:16000], size / 400, .09 * size
    q0, nn, off = few @ turn.T + by, n[:16000] @ turn.T, np.zeros_like(few)
    find, beside = cKDTree(np.c_[p, c * tone, n * look]), cKDTree(few)
    d, j = beside.query(few, k=48, distance_upper_bound=.05 * size, workers=CORES)
    w = np.isfinite(d)[..., None]
    around = (c[:16000][np.minimum(j, len(few) - 1)] * w).sum(1) / w.sum(1)
    tells = .1 + np.minimum(np.linalg.norm(c[:16000] - around, axis=1) / 12, 3)  # an eye says more than the feathers round it
    for wide in (.17, .12, .09, .06, .05, .05):
        i = find.query(np.c_[q0 + off, c[:16000] * tone, nn * look], workers=CORES)[1]
        to = p[i] - q0
        ok = tells * np.exp(-(np.linalg.norm(to - off, axis=1) / (.06 * size)) ** 2 - (np.linalg.norm(c[i] - c[:16000], axis=1) / 15) ** 2)
        d, j = beside.query(few, k=60, distance_upper_bound=2 * wide * size, workers=CORES)
        j = np.minimum(j, len(to) - 1)
        w = np.where(np.isfinite(d), np.exp(-2 * (d / (wide * size)) ** 2), 0) * ok[j]
        off = (w[..., None] * to[j]).sum(1) / (w.sum(1) + 1e-6)[:, None]
    d, i = cKDTree(p).query(q0 + off, workers=CORES)
    alike = (1 - step(d / size, .014, .034)) * step((n[i] * nn).sum(1), .3, .7) * (1 - step(np.linalg.norm(c[i] - c[:16000], axis=1), 9, 22))
    d, i = beside.query(s.points, k=8, workers=CORES)
    w = 1 / (d * d + (1e-3 * size) ** 2)
    w /= w.sum(1, keepdims=True)
    places, alike = s.points + ((q0 + off - few)[i] * w[..., None]).sum(1), (alike[i] * w).sum(1)
    i = cKDTree(s.points).query(places, workers=CORES)[1]
    places = places - ((places - s.points[i]) * s.normal[i]).sum(1, keepdims=True) * s.normal[i]
    # The two are alike, but not in each fold, and its own would bend what it is given.
    return Other(s.led_along(places, .018), unit(s.led_along(s.normal[i], .012)), alike)


def _apart(a: np.ndarray, b: np.ndarray) -> np.ndarray:
    return np.maximum((a * a).sum(1)[:, None] + (b * b).sum(1) - 2 * a @ b.T, 0)


def _told(c: np.ndarray) -> np.ndarray:
    """Colours (Lab) as they are told apart: what is all but black shows little of its hue, and that little says what it is."""
    return c * np.where([False, True, True], 1 + 15 / (np.maximum(c[:, :1], 0) + 5), 1)


def led_on(s: Skin, at: np.ndarray, was: np.ndarray, now: np.ndarray, ground: np.ndarray, worn: tuple[np.ndarray, np.ndarray]) -> np.ndarray:
    """How much the generator's colour of each point moves (Lab), by what is known at some places: that ``was`` is ``now`` there. It goes as those do that
    are of its colour and nearest on the body, and as far as they agree. Hair and a blue coat are both all but black to a generator, so what is merely
    alike says nothing, and a small move is another hue in the dark; and what none is like keeps its own. ``ground``: the colour behind. ``worn``: places,
    and the colours that the picture shows there or near by, or none."""
    from scipy.spatial import cKDTree

    rng, size, own = np.random.default_rng(0), s.size, s.colour
    near_by = lambda away: 1 - step(away / size, *FAR_OFF)  # noqa: E731
    some = rng.permutation(len(at))[:60000]
    at, was, now = at[some], was[some], now[some]
    few, wide = slice(15000), (.2 * size, 5)
    tree = cKDTree(np.c_[at[few] / wide[0], _told(was[few]) / wide[1]])

    def going(k: slice) -> np.ndarray:
        p, c = s.points[k], own[k]
        d, i = tree.query(np.c_[p / wide[0], _told(c) / wide[1]], k=min(120, len(at[few])))
        w, move = np.exp((d[:, :1] ** 2 - d ** 2) * .7), (now - was)[i]
        go = np.median(move, 1)
        for _ in range(5):
            v = w * (1 + ((move - go[:, None]) ** 2).sum(2) / 14 ** 2) ** -2
            go = (v[..., None] * move).sum(1) / v.sum(1)[:, None]
        odd, far = np.sqrt((w * ((move - go[:, None]) ** 2).sum(2)).sum(1) / w.sum(1)), np.linalg.norm(go, axis=1)
        # They go alike; or all of them far more than they differ by, but not towards grey, for that is the mean of green and brown, too.
        had, has = (np.linalg.norm(x[:, 1:], axis=1) for x in (c, c + go))
        sure = np.maximum(1 - step(odd, 6, 24), (1 - step(odd / (far + 1e-6), .4, .9)) * (1 - step(1 - has / (had + 5), .15, .4)))
        unlike = step(np.median(np.linalg.norm(was[i] - c[:, None], axis=2), 1), 9, 18)
        away = (w * np.linalg.norm(at[i] - p[:, None], axis=2)).sum(1) / w.sum(1)
        return go * ((1 - unlike) * sure * near_by(away))[:, None]

    go = np.concatenate(in_parts(going, len(own), 1 << 13))
    # Then what is just beside it.
    left = now - was - go[cKDTree(np.c_[s.points / (.02 * size), own / 8]).query(np.c_[at / (.02 * size), was / 8], workers=CORES)[1]]
    left = left * np.minimum(1, 12 / (np.linalg.norm(left, axis=1, keepdims=True) + 1e-6))  # more is another thing that lies there
    beside = cKDTree(np.c_[at / (.025 * size), was / 8])

    def more(k: slice) -> np.ndarray:
        d, i = beside.query(np.c_[s.points[k] / (.025 * size), own[k] / 8], k=min(40, len(at)), distance_upper_bound=3)
        w = np.where(np.isfinite(d), np.exp(-d * d / 2), 0)
        much, its = w.sum(1), left[np.minimum(i, len(left) - 1)]
        mean = (w[..., None] * its).sum(1) / (much + .7)[:, None]
        odd = np.sqrt((w * ((its - mean[:, None]) ** 2).sum(2)).sum(1) / (much + 1e-6))
        return mean * (1 - step(odd, 5, 11))[:, None]

    off = go + np.concatenate(in_parts(more, len(own), 1 << 14))
    # What is as the ground, and as nothing that is seen near by, was taken for a part of the thing: it goes to what the picture shows there.
    some = rng.permutation(len(worn[0]))[:1500]
    as_ground = (1 - step(np.linalg.norm((own - ground) * (.5, 1, 1), axis=1), 7, 14)) * bool(len(some))
    these = np.flatnonzero(as_ground)
    d = cKDTree(np.c_[at / (.08 * size), was / 9]).query(np.c_[s.points[these] / (.08 * size), own[these] / 9], k=min(8, len(at)), workers=CORES)[0]
    as_ground[these] *= step(np.median(d, 1), 1.1, 2)
    these = np.flatnonzero(as_ground)
    a, b, c, x0 = (v.astype("f4") for v in (s.points[these] / (.12 * size), worn[0][some] / (.12 * size), worn[1][some], (own + off)[these]))

    def drawn(k: slice) -> np.ndarray:
        far = _apart(a[k], b)
        near, x = (1 + far) ** -1.5, x0[k]
        strange = step(np.sqrt(np.partition(_apart(x, c) + 9 * far, 4, 1)[:, 4:5]), 4, 10)
        for _ in range(3):
            w = near * np.exp(-1.2 * np.log1p(_apart(x, c) / 14 ** 2))
            x = w @ c / w.sum(1, keepdims=True)
        return (x - x0[k]) * strange * (as_ground[these[k]] * near_by(np.sqrt(far.min(1)) * .12 * size))[:, None]

    if len(these):
        off[these] += np.concatenate(in_parts(drawn, len(these), 1 << 13))
    return s.led_along(off, .004)


def strayed(places: np.ndarray, own: np.ndarray, new: np.ndarray, at: np.ndarray, was: np.ndarray, now: np.ndarray, size: float) -> np.ndarray:
    """How far the hue of each place (a and b of Lab) lies from both that it may have: the generator's ``own``, and what the picture has (``now``) at those
    places nearest on the body whose colour ``was`` as its own is."""
    from scipy.spatial import cKDTree

    wide = np.array([.15 * size] * 3 + [2.5, 2.5, 2.5])
    i = cKDTree(np.c_[at, was] / wide).query(np.c_[places, own] / wide, k=min(12, len(at)), workers=CORES)[1]
    p, q, x = own[:, None, 1:], now[i][..., 1:], new[:, None, 1:]
    t = np.clip(((x - p) * (q - p)).sum(2) / (((q - p) ** 2).sum(2) + 1e-6), 0, 1)[..., None]  # or what lies between the two
    return np.linalg.norm(x - p - t * (q - p), axis=2).min(1)


# -- all of it --------------------------------------------------------------------------------------------------------------------
def painted(s: Solid, worn: np.ndarray, picture: np.ndarray, matter: Matter | None = None,
            unlit: np.ndarray | None = None) -> tuple[np.ndarray | None, str]:
    """What a solid wears (8 bits, (h, w, 3)) anew by the picture that it was made from; and what was done, in words. ``unlit``: that picture without light."""
    from scipy.ndimage import binary_dilation

    high, wide = worn.shape[:2]
    owner = _owners(s, wide, high)
    v, pic = View(s, worn, matter), lab(picture / 255.0)
    to, alike, led = placed(v, pic)
    if alike < ALIKE:
        return None, f"its colours stay: the picture doesn't lie over it (alike to {alike:.2f} of 1)"
    h, w = pic.shape[:2]
    j, i = (np.clip((np.mgrid[:h, :w][k] + .5 - to[2][1 - k]) / to[0, 0], 0, v.shape[k] - 1).astype(int) for k in (0, 1))
    ground = Ground(pic, binary_dilation(v.on, iterations=max(v.shape) // 30)[j, i])
    lay = laid(v, pic, to, led, ground.at(v.xy @ to[:2] + to[2]))
    picked = Shown(v, lay, pic, ground.at(lay.at(v.xy)), None if unlit is None else lab(unlit / 255.0))
    if alike < SURELY:
        picked.holds[:] = 0
    skin = skin_of(s, worn, picked.table)
    other = other_side(skin) if alike >= SURELY else None
    its = picked.sure
    most = picked.its * (picked.its.sum() > .6 * v.on.sum())  # of a grey thing before grey nobody can tell what was the ground, nor by the little that does stand out
    palette = v.places[most[v.on]], picked.there[most]
    off, given = led_on(skin, v.places[its[v.on]], lab(v.colour[its]), picked.there[its], ground.middle, palette), 0.0
    if other is not None:
        other = other._replace(alike=other.alike * _agreed(picked, skin, other))
        q = np.flatnonzero((picked(skin.points, skin.normal)[1] < .5) & (other.alike > .05))
        given = (_beyond(picked, other.places[q], other.normal[q], other.alike[q], skin.led[q], (skin.colour + off)[q])[1] > .5).sum() / len(skin.points)

    mine, pick = lab(v.colour), np.random.default_rng(0).permutation
    hid = pick(np.flatnonzero(picked(skin.points, skin.normal)[1] < .1))[:20000]
    seen = pick(its.sum())[:40000]
    stray = strayed(skin.points[hid], skin.colour[hid], (skin.colour + off)[hid], v.places[its[v.on]][seen], mine[its][seen],
                    (mine + picked.apart(mine))[its][seen], skin.size)

    im, parts = worn.copy(), _over_picture(s, wide, high)

    def brush(r: slice) -> None:
        x, y, t, b, c = parts[r.start]()
        ok = np.flatnonzero((x >= 0) & (x < wide) & (y >= 0) & (y < high))
        ok = ok[owner[y[ok], x[ok]] == t[ok]]
        x, y, f, share = x[ok], y[ok], skin.faces[t[ok]], np.stack([1 - b[ok] - c[ok], b[ok], c[ok]], 1)[..., None]
        mix = lambda u, k=slice(None): (u[f[k]] * share[k]).sum(1)  # noqa: E731
        out = lab(worn[y, x] / 255.0) + mix(off)
        told, much = picked(mix(skin.points), unit(mix(skin.normal)))
        if other is not None:
            k = np.flatnonzero((much < .99) & (other.alike[f].max(1) > .02))
            c, more = _beyond(picked, mix(other.places, k), unit(mix(other.normal, k)), mix(other.alike[:, None], k)[:, 0],
                              through(picked.table, worn[y[k], x[k]] / 255.0), out[k])
            out[k] += (c - out[k]) * more[:, None]
        out += (told - out) * much[:, None]
        if not np.isfinite(out).all():
            raise ArithmeticError("a colour came out as no number")
        im[y, x] = whole(rgb(out))

    in_parts(brush, len(parts), 1)
    _rimmed(im, owner < NOBODY)
    by, bent = np.linalg.norm(picked.by, axis=1), np.linalg.norm(lay.off[v.on], axis=1)
    led_by = f"its colours were {by.mean():.0f} from the picture's in the mean, {by.max():.0f} at most (black to white is 100), and are led to them"
    if len(hid):
        led_by += f"; the hues of what it hides are {np.percentile(stray, 95):.0f} at most (but for a twentieth) from both the picture's and its own"
    if picked.lit:
        led_by += "; light and shade of {:.0f} in the mean and {:.0f} at most were taken out of the picture first".format(*picked.lit)
    elif unlit is not None:
        led_by += f"; its light and shade stay in it: the picture without light shows something else (the same to {picked.same:.2f} of 1)"
    if alike < SURELY:
        return im, f"{led_by}; the picture itself isn't laid on, the two being alike to {alike:.2f} of 1"
    said = f"laid on {np.mean(picked.holds[v.on] > .5):.0%} of what it shows, parts moved by {bent.mean():.1f} points in the mean, {bent.max():.0f} at most"
    if given:
        said += f"; {given:.0%} of its points have it from the other side"
    return im, f"{said}; elsewhere {led_by}"


def _over_picture(s: Solid, wide: int, high: int) -> list[Callable[[], tuple]]:
    return covered((s.uv * (wide, high)).reshape(-1, 2), np.arange(3 * len(s.faces)).reshape(-1, 3), wide, high)


def _owners(s: Solid, wide: int, high: int) -> np.ndarray:
    """Which triangle each point of its picture is painted for: the first that wears it, whoever comes first, so that the same goes in and the same
    comes out. Two parts that wear the same places, as the halves of a mirrored layout do, can't both have what the picture shows of them."""
    owner, lock, parts = np.full((high, wide), NOBODY, np.int32), Lock(), _over_picture(s, wide, high)

    def one(r: slice) -> int:
        x, y, t = parts[r.start]()[:3]
        ok = np.flatnonzero((x >= 0) & (x < wide) & (y >= 0) & (y < high))[::-1]  # the first of a part last, so that it stays
        x, y, t = x[ok], y[ok], t[ok]
        with lock:
            k = t < owner[y, x]
            owner[y[k], x[k]] = t[k]
        return len(t)

    many, there = sum(in_parts(one, len(parts), 1)), int((owner < NOBODY).sum())
    if not there:
        raise Unsure("it isn't laid out")
    if many - there > TWICE * many:
        raise Unsure("parts of it wear the same places of their picture")
    return owner


def _agreed(picked: Shown, skin: Skin, other: Other) -> np.ndarray:
    """How far the generator has the same round each point as on the other side. Where an eye has none to lie on, its lids aren't wanted either."""
    from scipy.spatial import cKDTree

    xy, deep = picked.v.pixels(other.places)
    i, j = np.clip(xy.astype(int), 0, np.array(picked.v.shape[::-1]) - 1).T
    seen = np.flatnonzero((np.abs(picked.v.deep[j, i] - deep) < .03) & (other.alike > 0))
    here, there = skin.led_along(skin.led, .01)[seen], _taken(_soft(picked.led_soft, 5), xy[seen])
    odd = seen[np.linalg.norm((here - there) * (.8, 1, 1), axis=1) > 18]
    if not len(odd):
        return np.ones(len(skin.points))
    return step(cKDTree(skin.points[odd]).query(skin.points, workers=CORES)[0] / skin.size, .01, .04)


def _beyond(picked: Shown, places: np.ndarray, normal: np.ndarray, alike: np.ndarray, led: np.ndarray, own: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """What the picture shows on the other side, for places that lie there, and how much that holds on this one, which is ``own`` in its colours. The
    generator (``led``) must have the same there as here: an eye that lies beside the other's place would be painted over."""
    c, much = picked(places, normal, .03)
    much *= alike * (1 - step(np.linalg.norm((c - own) * (.7, 1, 1), axis=1), 30, 50))
    much *= 1 - step(np.linalg.norm(c[:, 1:] - own[:, 1:] * ((c[:, :1] + 16) / (own[:, :1] + 16)), axis=1), 18, 30)  # another hue, not a line's shade
    k = np.flatnonzero(much)
    there = _taken(picked.led_soft, picked.v.pixels(places[k])[0])
    much[k] *= 1 - step(np.linalg.norm((there - led[k]) * (.7, 1, 1), axis=1), 9, 20)
    return c, much


def _rimmed(im: np.ndarray, done: np.ndarray, wide: int = 3) -> None:
    """Carries the colours over the rims of the pieces of a layout, since a picture is looked up between its points."""
    for _ in range(wide):
        new = np.zeros_like(done)
        for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0)):
            j, i = np.nonzero(np.roll(done, (dy, dx), (0, 1)) & ~done & ~new)
            im[j, i] = im[(j - dy) % done.shape[0], (i - dx) % done.shape[1]]
            new[j, i] = True
        done |= new
