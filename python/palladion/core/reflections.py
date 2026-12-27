"""What polished things mirror where nothing of the scene stands: a picture of all directions that only a mirrored ray sees.

A thing with gloss looks like what it is by what it mirrors. In an empty world it mirrors black, and chrome is a dark ball with a few
lights on it. So a scene that states no light has a room about it, of its own light: walls that are lightest by the main lamp and take
something of the background's colour, a pale ceiling with a soft light in it, a dark floor. Its windows are the lamps themselves
(`default_light`). Nothing is lit by it and the camera never sees it.

`P.Scene(reflections=)` says another one, or none; `DRAWN` are those with a name."""

from __future__ import annotations

import math

import numpy as np

from palladion.core import nodes as N
from palladion.core.lighting import KEY, _Start, _Unknown

WIDE = 256  # of such a picture, in texels all round: what is in it has soft edges
WHITE = 3.2 / math.pi  # how bright a white card is under the main lamp of "day"
LUMINANCE = np.array([.2126, .7152, .0722])

SAID = {"room": "a room with light walls, a pale ceiling and a dark floor, which a scene without lamps has by itself",
        "strips": "a dark studio with long strips of light, for what is curved and polished: a car, a bottle, a ring",
        "open": "a plain sky, of the background's colour at the horizon, over a dark ground"}
GLOSSY = .42  # the roughness from which what is mirrored is too blurred to be missed
WALLED = 130  # degrees round a polished thing that the walls of the scene take, from which it is a place by itself
LOOKED = 5  # polished things that are asked for it, the largest
AFIELD = 20.0  # metres that a ground reaches out from there, to all sides, from which the scene is out of doors


class _Drawing:
    """A picture of all directions as it is drawn: `up`, degrees above the horizon, and `round`, degrees from the camera's own
    azimuth, counted as `default_light.Far` counts them."""

    def __init__(self) -> None:
        high = WIDE // 2
        self.up = np.repeat(90 - (np.arange(high) + .5)[:, None] * 180 / high, WIDE, axis=1)
        self.round = np.repeat(180 - (np.arange(WIDE) + .5)[None, :] * 360 / WIDE, high, axis=0)
        self.light = np.zeros((high, WIDE, 3))

    def lay(self, share: np.ndarray, color) -> None:
        self.light += share[..., None] * (np.asarray(color, float) - self.light)

    def beside(self, round: float) -> np.ndarray:
        return (self.round - round + 180) % 360 - 180

    def on_the_ceiling(self, round: float, middle: float, half: tuple[float, float], edge: float, aside: float = 0.0) -> np.ndarray:
        """The share of a rectangle on a ceiling one unit overhead: `middle` out towards `round` and `aside` from there, `half` of its
        sides across and along."""
        up = np.sin(np.radians(self.up))
        out, a = np.cos(np.radians(self.up)) / np.maximum(up, 1e-3), np.radians(self.round - round)
        return (up > .1) * _soft(np.abs(out * np.sin(a) - aside) - half[0], edge) * _soft(np.abs(out * np.cos(a) - middle) - half[1], edge)


def _soft(over: np.ndarray, edge: float) -> np.ndarray:
    """1 inside, 0 outside of what `over` is negative in, over a width of `edge`."""
    t = np.clip(.5 - over / edge, 0, 1)
    return t * t * (3 - 2 * t)


def _hue(color, share: float) -> np.ndarray:
    """The colour at a luminance of 1, `share` of the way from white; white where it is as good as black."""
    color = np.asarray(color, float)
    light = float(color @ LUMINANCE)
    return np.ones(3) if light < .02 else 1 + share * (np.minimum(color / light, 2.5) - 1)


# The soft light in the room's ceiling: which way out from overhead and how far, half of its sides, how bright.
OVERHEAD = 170, .45, (.4, .2), 1.3  # over what is seen and behind it: before it, it reads as a second lamp


def _room(d: _Drawing, lamp, background) -> None:
    walls = .11 + .11 * np.clip(np.sin(np.radians(d.up)), 0, 1) + .14 * np.exp(-(d.beside(lamp.round) / 50) ** 2)
    d.light[:] = walls[..., None] * np.array([1.0, .96, .91]) * _hue(background, .5)
    d.lay(_soft(52 - d.up, 6), np.array([.3, .3, .306]) * _hue(background, .25))
    round, out, half, bright = OVERHEAD
    d.lay(d.on_the_ceiling(round, out, half, .12), (bright, bright, 1.02 * bright))
    d.lay(_soft(d.up + 1.5, 4), (.08, .07, .058))


def _strips(d: _Drawing, lamp, background) -> None:
    d.light[:] = .02 * _hue(background, .5)
    for middle in (-1.1, 0.0, 1.1):  # overhead, along the way the camera looks
        d.lay(d.on_the_ceiling(0, 0, (.09, 1.6), .06, aside=middle), (3.0, 3.0, 3.1))
    d.lay(_soft(d.up + 1.5, 4), (.03, .03, .03))


def _open(d: _Drawing, lamp, background) -> None:
    hue, over = _hue(background, 1.0), np.array([.42, .75, 1.25])
    high = np.clip(np.sin(np.radians(d.up)), 0, 1)[..., None] ** .55
    low = .5 * hue + .1 * np.exp(-(d.beside(lamp.round) / 60) ** 2)[..., None]
    d.light[:] = low * (1 - high) + .3 * over * high
    d.lay(_soft(d.up + 1.5, 4), .1 * np.array([1.0, .95, .85]))


def said(word):
    """`word` where it is one that `Scene(reflections=)` takes: a name of `SAID`, True, None or a light with a picture."""
    if word is None or word is True or isinstance(word, N.Light) and word.picture is not None or isinstance(word, str) and word in SAID:
        return word
    raise ValueError(f"reflections={word!r}: what polished things mirror where nothing stands is one of "
                     + "; ".join(f"{k!r}, {v}" for k, v in SAID.items())
                     + '; a picture of all directions, `P.Scene(reflections="street.hdr")`; or None, for nothing')


DRAWN = {"room": _room, "strips": _strips, "open": _open}


def drawn(name: str, lamp, background) -> np.ndarray:
    """The picture of a name about a scene whose main lamp is `lamp` (a `default_light.Far`), before `background`, in linear light."""
    d = _Drawing()
    DRAWN[name](d, lamp, background)
    tint = np.asarray(lamp.color, float)
    if name != "strips":  # the light in the room is the lamps'
        d.light *= lamp.lux / 3.2 * (1 + .5 * (tint / float(tint @ LUMINANCE) - 1))
    return (d.light * WHITE).astype(np.float16)


def light(picture: np.ndarray, turn: float) -> N.Light:
    """That picture as a light that is mirrored and lights nothing, its middle at the azimuth `turn`."""
    out = N.Light(kind="environment", picture=picture, unseen=True, color=(1.0, 1.0, 1.0), casts_shadows=True, key=KEY + "mirrored")
    out.illuminance, out.diffuse, out.angle = 1.0, 0.0, turn - math.pi / 2
    return out


def polished(order: list[tuple[N.Node, int]]) -> list[N.Surface]:
    """The surfaces that are smooth enough, at any time, to show what stands about them."""
    start = _Start()

    def said(node: N.Node, prop: int, moving: float) -> float:
        if any(c.prop.pid == prop for c in node._clips):
            return moving
        try:
            return float(start.component(node, prop, 0))
        except (_Unknown, RecursionError, TypeError):
            return moving

    return [n for n, _ in order if isinstance(n, N.Surface) and (
        said(n, N.P.Roughness, 0.0) < GLOSSY or said(n, N.P.Coat, 1.0) > 0 or n.shader is not None
        or any(m.kind in ("metal_rough", "coat") for m in n.maps))]


def by_itself(things: list, polished: list) -> str | None:
    """Which picture a scene has whose author says nothing, by its `things` (`default_light._things`) and which of them are `polished`:
    none where the walls of its own are what these see all round."""
    from palladion.core.default_light import _places_on

    seen = []
    for node, corners, sides in things:
        at = _places_on(corners, sides, 600)
        at = at[np.isfinite(at).all(axis=1)]
        if len(at):
            seen.append((node, at, at.min(axis=0), at.max(axis=0)))
    ids = {id(n) for n in polished}
    size = {id(n): float(np.linalg.norm(high - low)) for n, _, low, high in seen}
    walled, open_ = [], False
    for node, _, low, high in sorted((s for s in seen if id(s[0]) in ids), key=lambda s: -size[id(s[0])])[:LOOKED]:
        middle, taken = (low + high) / 2, np.zeros(360, bool)
        for other, at, *box in seen:
            if other is node:
                continue
            if size[id(other)] >= 2 * size[id(node)]:
                x, y, z = (at - middle).T
                high_up = z > .33 * np.hypot(x, y)
                taken[np.degrees(np.arctan2(y[high_up], x[high_up])).astype(int) % 360] = True
            if box[1][2] <= middle[2]:  # it lies under this one
                open_ = open_ or min(*(middle - box[0])[:2], *(box[1] - middle)[:2]) >= AFIELD
        walled.append((np.convolve(np.r_[taken[-6:], taken, taken[:6]], np.ones(13), "valid") > 0).sum())  # places on a wall lie apart
    if walled and np.median(walled) >= WALLED:
        return None
    return "open" if open_ else "room"
