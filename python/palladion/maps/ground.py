"""What lies on the Earth under a map's borders: a picture of all of it or of a part, numbers in colours, the light and shade of
mountains. Each stays as it is given; a shader reads it where each pixel of the map lies, by the map's own formula backwards
(`ground.slang`)."""

from __future__ import annotations

import math
from pathlib import Path

import numpy as np

from palladion.core.fields import Axis, SampledField
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.mobject.tracker import ValueTracker
from palladion.shader import ShaderPaint, ShaderSampler, source
from palladion.theme.palettes import DEFAULT_PALETTE, palette_stops

from . import looking
from . import projection as pr
from .coloring import _mixed
from .looking import share

_FILE = Path(__file__).with_name("ground.slang")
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
        return ShaderPaint(_FILE, "EarthPicture", picture=pixels, s=ShaderSampler(wrap=("repeat" if _round(self.box) else "edge", "edge")),
                           texels=pixels.shape[1::-1], box=tuple(map(math.radians, self.box)), **view_of(world, still))


class GroundField:
    """Numbers that lie on a map's Earth in colours: temperature, rain, height, how many people.

        heat = P.GroundField(numbers, palette="coolwarm", color_range=(-4, 4))
        earth = P.Globe(ground=heat)
        scene.play(heat.moment.animate.set_value(143), run_time=8)

    `numbers`: rows by columns, the first row the northernmost and the first column the westernmost, over the whole Earth. Where a
    file has them otherwise, `lat` and `lon` say in degrees where the rows and columns lie: the first and the last, or a list with the place
    of each, evenly spaced. NaN is a place without a number, where what lies below is seen. `moments` by rows by columns are
    maps one after another; `field.moment`, a tracker, says which is shown, and between two they are mixed.

    `palette` and `color_range` are as for a map's `color_by`: left out, the range is what the numbers reach over. `steps` makes so
    many colours of it, `lines` draws a line at every so many of its units."""

    def __init__(self, numbers, *, lat=None, lon=None, palette=DEFAULT_PALETTE, color_range=None, steps: int = 0, lines: float = 0,
                 line_color="#ffffff", line_opacity: float = .5, line_width: float = 1.5, moment: float = 0):
        a = np.ma.filled(np.ma.asarray(numbers).astype(np.float32), np.nan)
        if a.ndim not in (2, 3) or min(a.shape) < 1 or min(a.shape[-2:]) < 2:
            raise ValueError(f"GroundField: numbers are rows by columns, or moments by rows by columns, not {' by '.join(map(str, a.shape)) or 'one'}")
        rows, columns = a.shape[-2:]
        y = _places("lat", lat, rows, (90 - 90 / rows, 90 / rows - 90))
        x = _places("lon", lon, columns, (180 / columns - 180, 180 - 180 / columns))
        if abs(y[1]) * (rows - 1) > 180.01 or abs(x[1]) * (columns - 1) > 360.01:
            raise ValueError("GroundField: lat= and lon= are degrees: rows over 180 at most, columns over 360")
        round_ = abs(x[1]) * columns > 359.9
        if abs(x[1]) * (columns - 1) > 359.9:  # its last column is its first again
            a, columns = a[..., :-1], columns - 1
        there = np.isfinite(a)
        if not there.any():
            raise ValueError("GroundField: there is no number in it")
        stops, pairs = palette_stops(palette)
        low, high = (stops[0][1], stops[-1][1]) if pairs else map(float, color_range) if color_range is not None else (float(a[there].min()), float(a[there].max()))
        if low == high:
            low, high = low - .5, high + .5
        self.span, self.holes = (low, high), not there.all()
        shades = [_mixed(stops[0][1] + (stops[-1][1] - stops[0][1]) * i / 1023, stops) for i in range(1024)]
        self._palette = np.array([[[*(round(255 * v) for v in c), 255] for c in shades]], np.uint8)
        self.steps, self.lines, self._line = int(steps), float(lines), (line_color, float(line_opacity), float(line_width) / 100)
        field = SampledField(Axis(columns, *x, "repeat" if round_ else "edge"), Axis(rows, *y), type_name="GroundField",
                             **(dict(step=FLICKS_PER_SECOND) if a.ndim == 3 else {}))
        both = np.stack([np.where(there, a, 0), there], axis=-1).astype(np.float32)
        #: Which of the moments is shown, from 0: a tracker.
        self.moment = ValueTracker(moment)
        if a.ndim == 3:
            field.sampled("numbers", 2)
            field.sample({"numbers": both}, count=len(a))
            field.value = self.moment.node.read("value", 0)
        else:
            field.constant("numbers", both)
        self._field = field

    def paint(self, world, still: bool = False) -> ShaderPaint:
        from palladion.theme.colors import color

        ink, opacity, width = self._line
        return ShaderPaint(_FILE, "EarthNumbers", numbers=self._field.column("numbers"), palette=self._palette, s=ShaderSampler(), span=self.span,
                           steps=float(self.steps), lines=self.lines, ink=(*color(ink).to_rgb(), opacity), width=width, holes=float(self.holes), **view_of(world, still))


def _places(name: str, said, count: int, whole: tuple) -> tuple[float, float]:
    """The first place along an axis and the step to the next."""
    a = np.asarray(whole if said is None else said, float).ravel()
    if len(a) not in (2, count) or not np.isfinite(a).all():
        raise ValueError(f"GroundField({name}=...): the places of the first and the last of {count}, or one for each, not {len(a)}")
    step = float(a[-1] - a[0]) / (count - 1)
    if step == 0 or len(a) == count and np.abs(a - (a[0] + step * np.arange(count))).max() > .02 * abs(step):
        raise ValueError(f"GroundField({name}=...): its places are not evenly spaced; bring the numbers to an even grid first (np.interp)")
    return float(a[0]), step


class _Relief:
    """The light and the shade of mountains, from a picture in grey whose most frequent tone is flat land and sea."""

    def __init__(self, picture=None, *, box=WHOLE):
        self.said = GroundPicture(RELIEF if picture is None else picture, box=box) if not isinstance(picture, GroundPicture) else picture

    def paint(self, world, still: bool = False) -> ShaderPaint:
        grey = np.full((2, 6, 4), 206, np.uint8)
        paint = ShaderPaint(_FILE, "EarthRelief", picture=grey, s=ShaderSampler(), texels=(6, 2), box=tuple(map(math.radians, self.said.box)), pad=0.0,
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
    """The numbers of a map's view as `ground.slang` takes them, or as they stand at this line of the script."""
    v = {n: t.value for n, t in world.state.items()} if not still else {n: x if isinstance(x, (int, float)) else 0.0 for n, x in world._shared.last.items()}
    bend = 1.0
    for n in pr.FLAT_MAPS:
        bend = bend - v[share(n)]
    s = [v[share(n)] for n in ("equal earth", "natural earth", "winkel tripel", "mollweide", "mercator", "equirectangular")]
    return dict(place=(v["x"], v["y"], v["lon"] - v["turn"], v["lat"]), scale=(v["size"], bend, v["cut"], v["tilt"]),
                leans=(v["roll"], s[4], s[5], 0.0), shares=tuple(s[:4]), lens=(looking.EYE, world._frame[1] / 2))


def ground_of(said):
    """What an author gave as `ground=`."""
    return said if isinstance(said, (GroundPicture, GroundField)) else GroundPicture(said)


__all__ = ["GroundField", "GroundPicture"]
