"""What lies on the Earth under a map's borders: a picture of all of it or of a part, numbers in colours, the light and shade of
mountains. Each stays as it is given; a shader reads it where each pixel of the map lies, by the map's own formula backwards
(`shader/earth.slang`)."""

from __future__ import annotations

import functools
import math
from pathlib import Path

import numpy as np

from palladion.core.fields import FieldColumn
from palladion.field import Field
from palladion.shader import FieldPaint, ShaderPaint, ShaderSampler, source

from . import charts, looking
from . import projection as pr

_FILE = Path(__file__).parents[1] / "shader" / "earth.slang"
#: Natural Earth's shaded relief, 10800 by 5400 (tools/maps/build_relief.py).
RELIEF = Path(__file__).with_name("data") / "relief.webp"
WHOLE = (-180.0, -90.0, 180.0, 90.0)
PAD = 32


def _boxed(box) -> tuple:
    west, south, east, north = map(float, box)
    if not (west < east <= west + 360 and -90 <= south < north <= 90):
        raise ValueError(f"box={box!r}: degrees, west < east and south < north, a whole turn at most")
    return west, south, east, north


def _round(box) -> bool:
    return box[2] - box[0] > 359.999


class GroundPicture:
    """A picture that lies on a map's Earth: a file, or an array height x width x 4 of uint8. Its columns are evenly spaced meridians
    and its rows parallels, as maps' and satellites' pictures are given ("equirectangular", "plate carree"). `box` says what part of
    the Earth it covers, in degrees: west, south, east, north; left out, all of it."""

    def __init__(self, picture, *, box=WHOLE):
        self.box = _boxed(box)
        self.picture = picture if isinstance(picture, np.ndarray) else source.found(picture, "ground=", Path.cwd())

    def _pixels(self) -> np.ndarray:
        return self.picture if isinstance(self.picture, np.ndarray) else source.pixels(self.picture, "ground=")

    def paint(self, world, still: bool = False) -> ShaderPaint:
        """The paint that lays it on `world`."""
        pixels = self._pixels()
        return ShaderPaint(texts(world), "EarthPicture", picture=pixels, s=ShaderSampler(wrap=("repeat" if _round(self.box) else "edge", "edge")),
                           texels=pixels.shape[1::-1], box=tuple(map(math.radians, self.box)), **view_of(world, still))


class _Numbers:
    """Numbers that lie on a map's Earth in colours: a `P.FieldPaint` whose x is a longitude and whose y a latitude, in degrees."""

    def __init__(self, said: FieldPaint):
        axes = said.node_of().axes
        ends = [(min(a.first, a.first + a.step * (a.count - 1)), max(a.first, a.first + a.step * (a.count - 1))) for a in axes]
        if len(axes) != 2:
            raise ValueError("ground=: a field on the Earth has two axes, y the latitude and x the longitude, in degrees: `P.Field(numbers, y=(90, -90), x=(-180, 180), wrap=\"x\")`")
        if ends[1][0] < -90.01 or ends[1][1] > 90.01 or ends[0][1] - ends[0][0] > 360.01:
            raise ValueError(f"ground=: the field's y, a latitude, goes from {ends[1][0]:g} to {ends[1][1]:g} and its x, a longitude, from {ends[0][0]:g} to {ends[0][1]:g}: degrees "
                             "between -90 and 90, and a whole turn at most. The axes are written in the order the array has them")
        self.said = said

    def paint(self, world, still: bool = False) -> ShaderPaint:
        return self.said.with_view(texts(world), "EarthNumbers", view_of(world, still))  # its x and y too: the part of the Earth that it lies on


class _Relief:
    """The light and the shade of mountains, from a picture in grey whose most frequent tone is flat land and sea."""

    def __init__(self, picture=None, *, box=WHOLE):
        self.said = GroundPicture(RELIEF if picture is None else picture, box=box) if not isinstance(picture, GroundPicture) else picture

    def paint(self, world, still: bool = False) -> ShaderPaint:
        grey = np.full((2, 6, 4), 206, np.uint8)
        paint = ShaderPaint(texts(world), "EarthRelief", picture=grey, s=ShaderSampler(), texels=(6, 2), box=tuple(map(math.radians, self.said.box)), pad=0.0,
                                  level=206 / 255, shade=(.02, .03, .07), light=(1.0, .98, .94), strength=(.9, .42), **view_of(world, still))
        if not still:
            self._paint = paint
        return paint

    def still(self, world) -> ShaderPaint:
        """The paint of a copy that is on no map any more."""
        paint = self.paint(world, still=True)
        self.ready(looking.finest_seen([world._shared.last]), paint)
        return paint

    def ready(self, texel: float, paint: ShaderPaint | None = None) -> None:
        """Takes the picture in, no finer than `texel` radians of the Earth, the finest that the film shows."""
        grey, level = _grey(self.said, texel)
        pad = min(PAD, grey.shape[1] // 3)
        third = grey.shape[1] // 3
        ends = "wrap" if _round(self.said.box) else "edge"
        wide = np.pad(grey, ((0, 0), (pad, pad)), mode=ends)
        thirds = [wide[:, i * third:(i + 1) * third + 2 * pad] for i in range(3)]
        paint = paint or self._paint
        paint.node.textures["picture"] = np.stack([*thirds, np.full_like(thirds[0], 255)], axis=-1)
        paint.set(texels=(float(3 * third), float(len(grey))), pad=float(pad), level=level / 255)


def _grey(said: GroundPicture, texel: float) -> tuple[np.ndarray, int]:
    p = said._pixels()
    grey = p[..., 1] if p.ndim == 3 else p
    level = int(np.bincount(grey[::4, ::4].ravel(), minlength=256)[8:248].argmax()) + 8
    own = math.radians(said.box[2] - said.box[0]) / grey.shape[1]
    while own * 2 <= texel and min(grey.shape) > 64:
        h, w = (n // 2 * 2 for n in grey.shape)
        g = grey[:h, :w].astype(np.uint16)
        grey, own = ((g[::2, ::2] + g[1::2, ::2] + g[::2, 1::2] + g[1::2, 1::2] + 2) // 4).astype(np.uint8), own * 2
    return grey[:, :grey.shape[1] // 3 * 3], level


def view_of(world, still: bool = False) -> dict:
    """The numbers of a map's view as `shader/earth.slang` takes them, or as they stand at this line of the script."""
    v = {n: t.value for n, t in world.state.items()} if not still else {n: x if isinstance(x, (int, float)) else 0.0 for n, x in world._shared.last.items()}
    shares, bend = looking.shares_of(v), 1.0
    for w in shares.values():
        bend = bend - w
    points = {n: w for n, w in shares.items() if pr.is_about(n)}
    at, away, way, turn = looking.middle_of(v), 0.0, 0.0, 0.0
    if points:
        away, way, turn = pr.facing(points, (pr.direction(*at), *pr.across(*at)), v["lon"] - v["turn"], v["lat"])
    slots = [*(shares.get(n, 0.0) for n in world._shared.flats), *[0.0] * charts.MOST][:charts.MOST]  # as `texts` has them
    return dict(place=(v["x"], v["y"], v["lon"] - v["turn"], v["lat"]), scale=(v["size"], bend, v["cut"], v["tilt"]),
                leans=(v["roll"], turn, sum(points.values()) + 0.0, 0.0), about=(*at, away, way), shares=tuple(slots[:4]), more=tuple(slots[4:]),
                lens=(looking.EYE, world._frame[1] / 2))


def texts(world) -> tuple:
    """The shader's files, with the formulas of the flat maps that `world` is seen as."""
    return _texts(tuple(world._shared.flats))


@functools.lru_cache(maxsize=32)
def _texts(names: tuple[str, ...]) -> tuple:
    if len(names) > charts.MOST:
        raise ValueError(f"a map with a picture or numbers under its borders is seen as {charts.MOST} flat maps at most in one film, and here as {len(names)}: {', '.join(names)}")
    first, *rest = source.closure(_FILE)
    return first, *sorted([*rest, ("charts.slang", charts.module(names))], key=lambda x: x[0].encode())


def maps_for(world, paint: ShaderPaint) -> None:
    """Gives a paint the flat maps that its map has been seen as since it was made."""
    if paint.node.source != (made := texts(world)):
        paint.node.source = made
        paint.set(**view_of(world))


def ground_of(said):
    """What an author gave as `ground=`."""
    if isinstance(said, GroundPicture):
        return said
    if isinstance(said, np.ndarray) and (said.ndim != 3 or said.dtype != np.uint8):
        raise TypeError("ground=: an array of numbers says where it lies on the Earth and how it is coloured: `P.FieldPaint(P.Field(numbers, y=(90, -90), "
                        "x=(-180, 180), wrap=\"x\"), palette=\"coolwarm\")`; a picture is height x width x 4 of uint8")
    if isinstance(said, (Field, FieldColumn)):
        said = FieldPaint(said)
    return _Numbers(said) if isinstance(said, FieldPaint) else GroundPicture(said)


__all__ = ["GroundPicture"]
