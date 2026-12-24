"""The suns of a picture that is a scene's sky (docs/doperpowers/specs/2026-12-24-sky-picture.md): what of it is so bright
and so small that it would be noise and throw no shadow as a part of a sky, and is a lamp instead.

A picture here is an array (height, 2 height, 3) of linear light, in the sky's own space: the middle column lies along +Y,
a quarter of the picture further right +X, the top row +Z."""

from __future__ import annotations

import math
from typing import NamedTuple

import numpy as np

LUMINANCE = np.array((0.2126, 0.7152, 0.0722))
REAL_SUN = 0.0093  # radians across
# The half angles a cap may have, in degrees. A thing for which WIDE would be the better cap, a softbox or a window, stays
# in the picture.
CAPS = (0.5, 0.7, 1.0, 1.4, 2.0, 2.8, 4.0, 5.6, 7.5, 10.0)
WIDE = 14.0
RING = 1.5     # how far the ring round a cap reaches, in half angles of it
MORE = 1.05    # a cap grows to the next size where that takes this many times as much
SHARE = 0.04   # a spot is a sun where it gives this part of the light on a surface that faces it: a shadow that is seen
LOOKS = 24     # how many bright places are looked at before the rest is left as it is
SMALL = 512    # rows of the copy in which they are looked for


class Sun(NamedTuple):
    """A spot of a sky's picture that a lamp stands for. The cap: `direction`, `half_angle` in radians, and `level`, the
    luminance to which a brighter pixel in it is scaled down for what is lit and what is mirrored. The lamp gives what that
    takes off: `light`, on what faces it, in lux by colour under a sky of Illuminance 1; `angular_size`, how wide it is."""

    direction: tuple[float, float, float]
    half_angle: float
    level: float
    light: tuple[float, float, float]
    angular_size: float


def _rows(height: int) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """The sine and cosine of the angle from the top at the middle of each row, and the solid angle of a pixel in it."""
    edges = np.cos(np.arange(height + 1) * (math.pi / height))
    middle = (np.arange(height) + 0.5) * (math.pi / height)
    return np.sin(middle), np.cos(middle), (edges[:-1] - edges[1:]) * (math.pi / height)


def _reduced(picture: np.ndarray, height: int) -> np.ndarray:
    """Whole rows and columns of it averaged, to the fewest rows that are not below `height`."""
    by = max(1, picture.shape[0] // height)
    while picture.shape[0] % by or picture.shape[1] % by:
        by -= 1
    h, w = picture.shape[0] // by, picture.shape[1] // by
    return picture.reshape(h, by, w, by, 3).mean(axis=(1, 3), dtype=np.float64)


def facing(picture: np.ndarray, normal=(0.0, 0.0, 1.0)) -> np.ndarray:
    """The lux by colour that the whole picture gives an open surface of this normal, under an Illuminance of 1; an open
    level floor's unless another is given."""
    small = _reduced(picture, SMALL)
    sin, cos, area = _rows(small.shape[0])
    turn = (np.arange(small.shape[1]) + 0.5) * (2 * math.pi / small.shape[1]) - math.pi
    towards = sin[:, None] * (normal[0] * np.sin(turn) + normal[1] * np.cos(turn)) + (cos * normal[2])[:, None]
    return np.einsum("ijk,ij->k", small, np.maximum(towards, 0) * area[:, None])


class _Around:
    """The pixels of a picture within `reach` radians of a direction: their colours and luminances, solid angles, the
    directions of their middles and how far off those are."""

    def __init__(self, picture: np.ndarray, to: np.ndarray, reach: float):
        height, width = picture.shape[:2]
        sin, cos, area = _rows(height)
        polar = math.acos(max(-1.0, min(1.0, to[2])))
        rows = np.arange(max(0, int((polar - reach) / math.pi * height)), min(height, int((polar + reach) / math.pi * height) + 1))
        low = min(math.sin(max(polar - reach, 0.0)), math.sin(min(polar + reach, math.pi)))
        whole = polar <= reach or polar + reach >= math.pi or low <= math.sin(reach)
        half = width // 2 if whole else min(width // 2, int(math.asin(math.sin(reach) / math.sin(polar)) / (2 * math.pi) * width) + 2)
        middle = int((0.5 + math.atan2(to[0], to[1]) / (2 * math.pi)) * width)
        columns = np.arange(width) if half >= width // 2 else np.arange(middle - half, middle + half + 1) % width
        turn = (columns + 0.5) * (2 * math.pi / width) - math.pi
        way = np.stack((sin[rows, None] * np.sin(turn), sin[rows, None] * np.cos(turn),
                        np.broadcast_to(cos[rows, None], (len(rows), len(columns)))), axis=-1)
        # The chord, since an arc cosine near 1 holds no small angle.
        off = 2 * np.arcsin(np.minimum(np.linalg.norm(way - to, axis=-1) / 2, 1))
        near = off <= reach
        self.way, self.off = way[near], off[near]
        self.color = picture[np.ix_(rows, columns)][near].astype(np.float64)
        self.area = np.broadcast_to(area[rows, None], near.shape)[near]
        self.bright = self.color @ LUMINANCE

    def cap(self, half_angle: float) -> tuple[float, np.ndarray, np.ndarray]:
        """The level of its ring, which pixels are in it, and the part of each of those that lies above the level."""
        ring = (self.off > half_angle) & (self.off <= RING * half_angle)
        inside = self.off <= half_angle
        # The middle one of the ring's pixels, by solid angle: another lamp that shines in a part of it says nothing.
        order = np.argsort(self.bright[ring])
        area = np.cumsum(self.area[ring][order])
        if not len(area) or not inside.any():
            return math.inf, inside, np.zeros(int(inside.sum()))
        level = float(self.bright[ring][order][np.searchsorted(area, area[-1] / 2)])
        bright = self.bright[inside]
        return level, inside, 1 - level / np.maximum(bright, level) if level > 0 else (bright > 0).astype(np.float64)


def _spot(picture: np.ndarray, to: np.ndarray) -> Sun | None:
    """The best cap for the bright place at `to`, moved to the middle of its light; None where there is none so small."""
    pixel = math.pi / picture.shape[0]
    caps = [c for c in map(math.radians, (*CAPS, WIDE)) if c >= 1.5 * pixel]
    if not caps:
        return None  # so few pixels tell no sun from the sky about it
    for _ in range(3):
        near = _Around(picture, to, RING * caps[-1])
        taken = [float((near.bright * near.area)[inside] @ part) for _, inside, part in map(near.cap, caps)]
        if not max(taken) > 0:
            return None
        # What a cap takes of an even disc grows with the cap's area up to the disc and then no more; round a sun it goes
        # on growing, slowly, by the glow there, which is the sky's.
        at = 0
        while step := next((k for k in (1, 2) if at + k < len(caps) and taken[at + k] > MORE**k * taken[at]), 0):
            at += step
        half_angle = caps[at]
        if half_angle == caps[-1]:
            return None
        level, inside, part = near.cap(half_angle)
        weight = near.bright[inside] * near.area[inside] * part
        middle = weight @ near.way[inside]
        length = float(np.linalg.norm(middle))
        if not length > 0:
            return None
        middle = middle / length
        moved, to = float(np.linalg.norm(middle - to)), middle
        if moved < pixel / 4:
            break
    near = _Around(picture, to, RING * half_angle)
    level, inside, part = near.cap(half_angle)
    if not part.any():
        return None
    weight = near.area[inside] * part
    light = weight @ near.color[inside]
    # An even disc has half of its light within 1/sqrt(2) of its radius. That says how wide the bright part is where the
    # light also has a wide faint rim, as a lens gives a sun. A pixel is as wide as it is: its light is spread over 16 places.
    aside = np.array((to[1], -to[0], 0.0)) if abs(to[2]) < 0.99 else np.array((1.0, 0.0, 0.0))
    aside = aside - to * (aside @ to)
    aside /= np.linalg.norm(aside)
    up = np.cross(to, aside)
    x, y = near.way[inside] @ aside, near.way[inside] @ up
    steps = (np.arange(4) - 1.5) / 4 * pixel
    off = np.hypot(x[:, None, None] + steps[None, :, None], y[:, None, None] + steps[None, None, :]).reshape(-1)
    weight = np.repeat(weight * near.bright[inside], 16)
    order = np.argsort(off)
    sums = np.cumsum(weight[order])
    radius = math.sqrt(2) * float(off[order][np.searchsorted(sums, sums[-1] / 2)])
    return Sun(tuple(map(float, to)), half_angle, level, tuple(map(float, light)), max(REAL_SUN, 2 * min(radius, half_angle)))


def fill(picture: np.ndarray, sun: Sun) -> None:
    """Scale down, in place, what lies above the level in the cap of `sun`."""
    height, width = picture.shape[:2]
    sin, cos, _ = _rows(height)
    polar = math.acos(max(-1.0, min(1.0, sun.direction[2])))
    first, last = (int((polar + s * sun.half_angle) / math.pi * height) + (s > 0) for s in (-1, 1))
    turn = (np.arange(width) + 0.5) * (2 * math.pi / width) - math.pi
    for row in range(max(0, first), min(height, last)):
        way = np.stack((sin[row] * np.sin(turn), sin[row] * np.cos(turn), np.full(width, cos[row])), axis=-1)
        inside = np.flatnonzero(np.linalg.norm(way - np.array(sun.direction), axis=-1) <= 2 * math.sin(sun.half_angle / 2))
        bright = picture[row, inside] @ LUMINANCE
        over = bright > sun.level
        picture[row, inside[over]] *= (sun.level / bright[over])[:, None].astype(picture.dtype)


def _strength(sun: Sun) -> float:
    return float(np.dot(sun.light, LUMINANCE))


def find(picture: np.ndarray, most: int = 4) -> list[Sun]:
    """The suns of `picture`, at most `most`, the strongest light first. It is the picture that is kept, at its size there,
    but before it is made halves, which hold no real sun. `picture` stays as it is."""
    picture = np.asarray(picture)
    small, left = _reduced(picture, SMALL), None
    seen, out = small.copy(), []
    height, width = small.shape[:2]
    for _ in range(LOOKS):
        if len(out) == most:
            break
        bright = seen @ LUMINANCE
        row, column = divmod(int(np.argmax(bright)), width)
        polar, turn = (row + 0.5) * math.pi / height, (column + 0.5) * 2 * math.pi / width - math.pi
        to = np.array((math.sin(polar) * math.sin(turn), math.sin(polar) * math.cos(turn), math.cos(polar)))
        # Judged in the small copy, and one that may be a sun in the picture itself, less what those before it have taken.
        sun, lit = _spot(seen, to), 0.0
        if sun is not None:
            lit = float(facing(small, sun.direction) @ LUMINANCE)
        if sun is not None and _strength(sun) >= 0.7 * SHARE * lit:
            whole = _spot(picture if left is None else left, np.array(sun.direction))
            if whole is not None and _strength(whole) >= SHARE * lit:
                sun = whole
                out.append(sun)
                left = picture.copy() if left is None else left
                fill(left, sun)
                fill(seen, sun)
        # Not looked at again, a sun or not.
        fill(seen, Sun(tuple(to), max(sun.half_angle if sun else 0, math.radians(2)), 0.0, (0, 0, 0), 0))
    return sorted(out, key=_strength, reverse=True)
