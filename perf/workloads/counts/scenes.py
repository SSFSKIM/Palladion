"""One shot for each kind of thing a scene may have many of, as an author writes it, with the count as its parameter.

    python3 perf/workloads/counts/scenes.py KIND:COUNT[:still] [the runner's flags]      e.g.  cards:64 --sheet

The things of a kind get smaller as they get more, so that a kind covers the same share of the picture at any count and
only the count differs between two of its scenes. `films_deep` is the other way round: a fixed number of films which
get larger, so that only how many lie over one another differs. Everything moves, each thing in a way of its own; with
`:still` everything stands but one thing, so that no two pictures are the same and nearly all of each is.
"""
import math
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Callable

ROOT = Path(__file__).resolve().parents[3]
sys.path[:0] = [p for p in (str(ROOT / "python"), str(ROOT)) if p not in sys.path]

import numpy as np  # noqa: E402

import palladion as P  # noqa: E402
from palladion import expr as X  # noqa: E402
from palladion.core import Light  # noqa: E402

SECONDS, FPS = 4, 30
NIGHT, INK = "#0e1424", "#f3ead8"
COLOURS = ("#f2a65a", "#58c4dd", "#e56b6f", "#83c167", "#b38df7", "#ffd166")
WIDE, HIGH = 14.2, 8.0
T = X.time()


def spread(n: int, seed: int = 3) -> np.ndarray:
    """n places in the unit square, evenly and without a pattern (the R2 sequence, in a random order)."""
    r = np.random.default_rng(seed)
    at = (np.arange(1, n + 1)[:, None] * (.7548776662466927, .5698402909980532) + .5) % 1
    return at[r.permutation(n)]


def phases(n: int, seed: int = 5) -> tuple[list, list]:
    """A start and a pace for each of n things."""
    r = np.random.default_rng(seed)
    return r.uniform(0, 2 * math.pi, n).tolist(), r.uniform(.6, 2.2, n).tolist()


def swing(moving: bool, start: float, pace: float, size: float):
    """How far a thing is from its place: to and fro at its own pace, or where it stands."""
    return size * X.sin(start + pace * T) if moving else size * math.sin(start)


def runner(y: float = -3.7):
    """What moves in a scene where the rest stands."""
    return P.Dot((-6.5 + 3.1 * T, y, 0), radius=.12, color="#ffffff")


# ================================================================ flat things

def shapes(n: int, moving: bool):
    """Confetti: circles, squares, triangles and stars."""
    s = P.Scene(fps=FPS, background=NIGHT)
    size = math.sqrt(.55 * WIDE * HIGH / n)
    makers = (lambda **k: P.Circle(radius=.52 * size, **k), lambda **k: P.Square(.86 * size, **k),
              lambda **k: P.Triangle(radius=.62 * size, **k), lambda **k: P.Star(5, outer_radius=.62 * size, **k))
    start, pace = phases(n)
    for i, (u, v) in enumerate(spread(n).tolist()):
        thing = makers[i % 4](fill_color=COLOURS[i % len(COLOURS)], fill_opacity=.92, stroke_width=0)
        x, y = (u - .5) * WIDE, (v - .5) * HIGH
        thing.move_to((x + swing(moving, start[i], pace[i], .6 * size), y + swing(moving, start[i] + 1, pace[i], .6 * size), 0))
        s.add(thing)
    return s


WORDS = ("The river keeps no memory of the rain, yet every bend it cuts was drawn by water that is long since gone; what we "
         "call a valley is only the sum of a thousand quiet afternoons. Look closely at one stone and it will tell you how "
         "fast the current ran, which way it turned, and when it let go at last. ")


def prose(n: int) -> tuple[list[str], float]:
    """n letters in lines that fill the picture, and their size."""
    text = WORDS * (2 * n // len(WORDS) + 1)
    said, kept = 0, []
    for word in text.split():  # whole words, up to n letters
        if said + len(word) > n:
            word = "a" * (n - said)
        kept.append(word)
        said += len(word)
        if said >= n:
            break
    # A letter takes about .5 x 1.35 of its size, with the spaces between words.
    size = 42 * math.sqrt(100 / n)
    across = max(8, round(math.sqrt(len(" ".join(kept)) * 2.7 * 12.5 / 7.2)))
    lines, line = [], ""
    for word in kept:
        if line and len(line) + 1 + len(word) > across:
            lines.append(line)
            line = word
        else:
            line = f"{line} {word}".strip()
    return [*lines, line], size


def letters(n: int, moving: bool):
    """A page of prose, whose lines are drawn whole where they stand; moving, each letter bobs on a wave through them."""
    s = P.Scene(fps=FPS, background="#f7f3ea")
    lines, size = prose(n)
    page = P.VGroup(*(P.Text(x, font_size=size, color="#2b2a33") for x in lines)).arrange(P.DOWN, aligned_edge=P.LEFT, buff=.012 * size)
    page.scale(min(12.8 / page.width, 7.3 / page.height))
    page.move_to((0, 0, 0))
    if moving:
        lift = .25 * page.height / len(lines)
        i = 0
        for row in page:
            for letter in row:
                letter.shift((0, lift * X.sin(.35 * i - 5 * T), 0))
                i += 1
    s.add(page)
    return s


def curves(n: int, moving: bool):
    """Ridge lines, one behind another: each a formula of its own, which moving changes in every picture."""
    s = P.Scene(fps=FPS, background=NIGHT)
    gap = 7.0 / n
    high, now = max(2.4 * gap, .25), T if moving else 0.0
    start, pace = phases(n)
    for i in range(n):
        y, a, b = 3.2 - (i + .5) * gap, start[i], pace[i]
        c = 2 * X.sin(a + .7 * b * now) if moving else 2 * math.sin(a)

        def ridge(x, y=y, a=a, b=b, c=c):
            hill = X.exp(-((x - c) ** 2) / 6)
            return (x, y + high * hill * (X.sin(3 * x + a + b * now) + .5 * X.sin(7 * x - 2 * b * now + a)), 0)
        s.add(P.ParametricFunction(ridge, t_range=(-6.6, 6.6), color=COLOURS[i % len(COLOURS)], stroke_width=min(3.0, 60 / n)))
    return s


# ================================================================ things in space

def room(lit: bool = True, elevation: float = 12):
    s = P.Scene(fps=FPS, background=NIGHT)
    s.camera.set(look_at=(0, 0, 0), distance=16, azimuth=-90 * P.DEGREES, elevation=elevation * P.DEGREES, fov=36 * P.DEGREES)
    if lit:
        sun = Light(kind="directional", color="#fff2dc", key="sun", casts_shadows=True)
        sun.rotation = (.36, .28, 0., math.sqrt(1 - .36**2 - .28**2))
        sun.illuminance = 3.2
        sky = Light(kind="environment", color="#8fb0e8", key="sky")
        sky.illuminance = .5
        s.add(P.Mobject(sun), P.Mobject(sky))
    return s


def in_view(n: int, near: float = -5.0, far: float = 7.0, share: float = 1.0, seed: int = 3) -> tuple[np.ndarray, np.ndarray]:
    """Places all over the picture between two depths beyond the middle, and for each how large the picture is there."""
    r = np.random.default_rng(seed + 100)
    uv = spread(n, seed)
    y = near + (far - near) * (r.permutation(n) + .5) / n
    half = (16.0 + y) * math.tan(18 * P.DEGREES)
    x, z = (2 * uv[:, 0] - 1) * half * 16 / 9 * share, (2 * uv[:, 1] - 1) * half * share
    return np.stack((x, y, z), 1), 2 * half


def swung(moving: bool, start: float, pace: float):
    """A turn to and fro about the vertical, as a quaternion."""
    a = swing(moving, start, pace, .45)
    return (0., 0., X.sin(a), X.cos(a)) if moving else (0., 0., math.sin(a), math.cos(a))


def one_ball(s):
    s.add(P.Sphere(radius=.18, color="#ffffff").move_to((-5 + 2.5 * T, -5.5, -3.4)))


def cards(n: int, moving: bool):
    """Drawn cards that hang in a hall: each a plate with a translucent glow, a small chart and a word: seven shapes
    and four letters."""
    s = room(elevation=0)
    places, high = in_view(n)
    start, pace = phases(n)
    size = .8 * math.sqrt(1 / n)  # of the picture's height, so that all of them cover about two thirds of it
    for i, (x, y, z) in enumerate(places.tolist()):
        c = COLOURS[i % len(COLOURS)]
        rim = P.RoundedRectangle(corner_radius=.13, width=1.5, height=1., fill_color=c, fill_opacity=1, stroke_width=0)
        plate = P.RoundedRectangle(corner_radius=.11, width=1.46, height=.96, fill_color="#1d2740", fill_opacity=1, stroke_width=0)
        glow = P.Circle(radius=.36, fill_color=c, fill_opacity=.28, stroke_width=0).move_to((-.3, .08, 0))
        halo = P.Circle(radius=.24, fill_color=c, fill_opacity=.35, stroke_width=0).move_to((-.3, .08, 0))
        bars = [P.Rectangle(width=.13, height=h, fill_color=c, fill_opacity=1, stroke_width=0).move_to((.18 + .17 * k, -.2 + h / 2, 0))
                for k, h in enumerate((.22, .4, .3))]
        word = P.Text(f"no {i % 90 + 10}", font_size=15, color=INK).move_to((0, -.36, 0))
        card = P.InWorld(rim, plate, glow, halo, *bars, word)
        card.node.translation = (x, y, z)
        # A card lies in x and y as it is made: it is stood up, to face the camera, and swings about the vertical.
        a = swung(moving, start[i], pace[i])
        k = math.sqrt(.5)
        card.node.rotation = (k * a[3], k * a[2], k * a[2], k * a[3])
        card.node.scale = (float(high[i]) * size,) * 3
        s.add(card)
    if not moving:
        one_ball(s)
    return s


def pane(wide: float, high: float):
    return [(-wide / 2, 0, -high / 2), (wide / 2, 0, -high / 2), (wide / 2, 0, high / 2), (-wide / 2, 0, high / 2)], [(0, 1, 2), (0, 2, 3)]


def films_of(n: int, moving: bool, deep: float):
    """n panes of coloured film that hang in the light, `deep` of them over one another at a point of the picture."""
    s = room(elevation=0)
    places, high = in_view(n)
    start, pace = phases(n)
    size = math.sqrt(deep * 16 / 9 / n)
    corners, faces = pane(1.15, .87)
    for i, (x, y, z) in enumerate(places.tolist()):
        film = P.Mesh(corners, faces, color=COLOURS[i % len(COLOURS)], double_sided=True, roughness=.3)
        film.set_opacity(.22 if deep <= 4 else .08)
        node = film.node
        node.translation = (x, y, z)
        node.rotation = swung(moving, start[i], pace[i])
        node.scale = (float(high[i]) * size,) * 3
        s.add(film)
    s.add(P.Mesh(*pane(60, 40), color="#27324d", double_sided=True).move_to((0, 9, 0)))
    if not moving:
        one_ball(s)
    return s


def films(n: int, moving: bool):
    """See-through films, two over one another at a point whatever their count."""
    return films_of(n, moving, 2.0)


FILMS = 512


def films_deep(n: int, moving: bool):
    """512 films, of which n lie over one another at a point."""
    return films_of(FILMS, moving, float(n))


def surfaces(n: int, moving: bool):
    """Sails: small sheets, each given by a formula of its own; moving, the formula has the time in it."""
    s = room()
    places, high = in_view(n)
    start, pace = phases(n)
    size = math.sqrt(1.1 / n)
    now = T if moving else 0.0
    for i, (x, y, z) in enumerate(places.tolist()):
        k, a, b = float(high[i]) * size, start[i], pace[i]

        def sail(u, v, x=x, y=y, z=z, k=k, a=a, b=b):
            belly = X.sin(P.PI * u) * X.sin(P.PI * v)
            return (x + k * (u - .5) * (1.25 - .35 * v), y - k * (.35 * belly + .08 * X.sin(6 * u + a + 2 * b * now) * (1 - v)), z + k * (v - .5))
        s.add(P.ParametricSurface(sail, resolution=(12, 12), color=COLOURS[i % len(COLOURS)], roughness=.6))
    if not moving:
        one_ball(s)
    return s


def hall(s):
    """A floor with a few solid things on it, for lamps to shine on."""
    s.add(P.Box(24, 16, .2, color="#8d93a3").move_to((0, 2, -2.6)))
    r = np.random.default_rng(1)
    for i in range(24):
        x, y = -7.5 + 5 * (i % 4) + r.uniform(-1, 1), -3 + 2.2 * (i // 4) + r.uniform(-.5, .5)
        h = r.uniform(.8, 2.4)
        thing = (P.Sphere(radius=h / 2, color=INK), P.Box(1, 1, h, color=INK), P.Cylinder(radius=.5, height=h, color=INK))[i % 3]
        s.add(thing.move_to((x, y, -2.5 + h / 2)))


def suns(n: int, moving: bool):
    """n lamps far away, each from a side and in a colour of its own, over one hall; together as bright as one."""
    s = room(False, elevation=22)
    hall(s)
    start, pace = phases(n)
    for i in range(n):
        lamp = Light(kind="directional", color=COLOURS[i % len(COLOURS)], key=f"sun{i}", casts_shadows=True)
        round_, down = 2 * math.pi * i / n + .5, .5 + .25 * math.sin(3 * i)
        a = round_ / 2 + (swing(True, start[i], pace[i], .3) if moving else 0)
        sin, cos = (X.sin(a), X.cos(a)) if moving else (math.sin(a), math.cos(a))
        lamp.rotation = (cos * math.sin(down / 2), sin * math.sin(down / 2), sin * math.cos(down / 2), cos * math.cos(down / 2))
        lamp.illuminance = 4.0 / n
        s.add(P.Mobject(lamp))
    if not moving:
        one_ball(s)
    return s


def panels(n: int, moving: bool):
    """n bright panels under the ceiling of one hall, as a room has its lamps; together as bright as one."""
    s = room(False, elevation=22)
    hall(s)
    start, pace = phases(n)
    across = math.ceil(math.sqrt(n * 1.5))
    for i in range(n):
        lamp = Light(kind="rectangle", size=(6 / across, 3 / across), color=COLOURS[i % len(COLOURS)], key=f"panel{i}", casts_shadows=True)
        lamp.translation = (-9 + 18 * (i % across + .5) / across, -3 + 11 * (i // across + .5) / math.ceil(n / across), 3.4)
        lamp.power = (1 + swing(True, start[i], pace[i], .5) if moving else 1.0) * 5000.0 / n
        s.add(P.Mobject(lamp))
    if not moving:
        one_ball(s)
    return s


def labels(n: int, moving: bool):
    """A globe with the names of n places, which stay beside them as the camera goes round."""
    s = room(elevation=20)
    s.add(P.Sphere(radius=3.6, color="#3a6ea5", resolution=(64, 32)))
    if moving:
        s.camera.azimuth = -90 * P.DEGREES + .25 * T
    k = np.arange(n) + .5
    z = 1 - 2 * k / n
    a = k * 2.399963
    size = 26 * math.sqrt(16 / n) if n > 16 else 26
    for i in range(n):
        f = 3.62
        at = (f * math.sqrt(1 - z[i]**2) * math.cos(a[i]), f * math.sqrt(1 - z[i]**2) * math.sin(a[i]), f * z[i])
        s.add(s.camera.label(P.Text(f"{'NSWE'[i % 4]}{i:03d}", font_size=size, color=INK), at=at, buff=.02))
    if not moving:
        one_ball(s)
    return s


# ================================================================ the kinds

@dataclass(frozen=True)
class Kind:
    make: Callable
    counts: tuple[int, ...]  # the rungs of the standard ladder
    more: tuple[int, ...]    # and those above them, for a longer one
    space: bool              # whether it is in 3D, and so blurred by a film camera's shutter unless asked
    holds: str               # which of pld-frame-stages' counts of a frame says how many there are
    what: str = ""           # one of them, in words

    def drawings(self, count: int, moving: bool) -> int:
        """How many of `holds` a frame has."""
        if self.make is films_deep:  # its count is how many lie over one another
            return FILMS
        if self.make is letters and not moving:  # a line that stands is one drawing
            count = len(prose(count)[0])
        return count + (not moving and not self.space)  # with the one thing that moves


KINDS: dict[str, Kind] = {
    "shapes": Kind(shapes, (64, 256, 1024, 4096), (16384,), False, "holds_2d", what="shape"),
    "letters": Kind(letters, (64, 256, 1024, 4096), (16384,), False, "holds_2d", what="letter"),
    "curves": Kind(curves, (4, 16, 64, 256), (1024,), False, "holds_2d", what="curve"),
    "cards": Kind(cards, (4, 16, 64, 256, 1024), (4096,), True, "holds_cards", what="card"),
    "films": Kind(films, (4, 32, 256, 2048), (8192,), True, "holds_glass", what="film"),
    "films_deep": Kind(films_deep, (1, 4, 16, 64), (), True, "holds_glass", what="film at a pixel"),
    "surfaces": Kind(surfaces, (4, 32, 256, 2048), (8192,), True, "holds_formulas", what="surface"),
    "suns": Kind(suns, (1, 2, 4, 8, 16), (), True, "holds_lamps", what="sun"),
    "panels": Kind(panels, (1, 4, 16), (64,), True, "holds_lamps", what="panel"),
    "labels": Kind(labels, (4, 16, 32, 64, 256), (1024,), True, "holds_2d", what="label"),
}


def scene_of(spec: str, seconds: float = SECONDS):
    kind, count, *how = spec.split(":")
    moving = how != ["still"]
    s = KINDS[kind].make(int(count), moving)
    if not moving and not KINDS[kind].space:
        s.add(runner())
    s.timeline = P.Wait(seconds)
    return s


if __name__ == "__main__":
    P.run(scene_of(sys.argv.pop(1)))  # the rest is the runner's, which reads it while the scene is made
