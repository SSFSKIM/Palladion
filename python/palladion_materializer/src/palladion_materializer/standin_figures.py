"""Stand-ins that act: a person or a creature that isn't there yet (assets in 3D, rule 5).

A plain grey body on the bones that the generated one will have, by the same names, so an act that is written for the
one plays on the other. It is a function of the ``form`` alone: of a person the height counts, and how wide and deep it
is said to be; a creature fills its room. Standard library only, since the SDK calls it at build time.

``figure(form)`` is the file; ``bodies.card`` makes the card of a creature from the places in ``Body.spots``.
"""

from __future__ import annotations

import math
import struct
from bisect import bisect_right
from typing import Any, Callable, Iterable, Mapping, NamedTuple, Sequence

from . import bodies, resting
from .formats.form import room
from .standins import GREY, _to_gltf, pack

Vec = tuple[float, float, float]
SIDES = (("left", 1.0), ("right", -1.0))
#: What a stand-in is of: (linear colour, roughness).
MATTER = {"body": (GREY, 0.85), "lids": (tuple(0.86 * v for v in GREY), 0.85), "eyes": ((0.80, 0.80, 0.78), 0.35), "iris": ((0.012, 0.013, 0.016), 0.25),
          "lips": ((0.24, 0.12, 0.11), 0.7), "mouth": ((0.018, 0.010, 0.010), 0.8), "brows": ((0.05, 0.05, 0.055), 0.9)}


class Skin(NamedTuple):
    points: list[Vec]
    faces: list[tuple[int, int, int]]
    weights: list[dict[str, float]]
    keys: dict[str, dict[int, Vec]]


class Body:
    """What a stand-in is made of, in the engine's axes: x to its left, y behind it, z up."""

    def __init__(self, bones: Mapping[str, tuple[str | None, Vec]]):
        self.bones = dict(bones)
        self.skins: dict[str, Skin] = {}
        self.spots: dict[str, Vec] = {}

    def skin(self, of: str = "body") -> Skin:
        return self.skins.setdefault(of, Skin([], [], [], {}))

    def moved(self, go: Callable[[Vec], Vec]) -> None:
        """All of it through a scaling and a shift: keys go as far as their points do."""
        base = go((0.0, 0.0, 0.0))
        self.bones = {n: (up, go(p)) for n, (up, p) in self.bones.items()}
        self.spots = {n: go(p) for n, p in self.spots.items()}
        for name, s in self.skins.items():
            keys = {k: {i: tuple(a - b for a, b in zip(go(d), base)) for i, d in of.items()} for k, of in s.keys.items()}
            self.skins[name] = Skin([go(p) for p in s.points], s.faces, s.weights, keys)

    # -- what it is made with ---------------------------------------------------------------
    def tube(self, rings: Sequence[tuple[Vec, Vec, Vec]], bones: Sequence[tuple[str, float]], *, of: str = "body", around: int = 20, step: float = 0.012,
             power: float = 2.0) -> range:
        """A rounded limb through ``rings`` (middle, and two halves across), closed at both ends. ``bones``: those along it, each with how
        far before and behind its beginning the one before it still has a hold. Its points, by number."""
        s, first = self.skin(of), len(self.skin(of).points)
        far = [0.0]
        for (a, *_), (b, *_) in zip(rings, rings[1:]):
            far.append(far[-1] + max(math.dist(a, b), 1e-6))
        curve = [_smooth(far, [r[k][i] for r in rings]) for k in range(3) for i in range(3)]
        count = max(2, math.ceil(far[-1] / step))
        at = sorted({*far, *(far[-1] * k / count for k in range(count + 1))})
        at = [v for k, v in enumerate(at) if k in (0, len(at) - 1) or v - at[k - 1] > 0.25 * far[-1] / count]
        row = [tuple(c(v) for c in curve) for v in at]
        begins = []
        fine = [tuple(c(far[-1] * k / 200) for c in curve[:3]) for k in range(201)]
        for name, wide in bones:
            place = self.bones[name][1]
            begins.append((far[-1] * min(range(201), key=lambda k: math.dist(fine[k], place)) / 200, max(wide, 1e-6)))
        circle = []
        for j in range(around):
            c, d = math.cos(2 * math.pi * j / around), math.sin(2 * math.pi * j / around)
            circle.append(tuple(math.copysign(abs(v) ** (2 / power), v) if abs(v) > 1e-9 else 0.0 for v in (c, d)))
        # Which way round shows its outside: the two halves across and the way it goes.
        mid = len(row) // 2
        u, v = row[mid][3:6], row[mid][6:9]
        way = tuple(b - a for a, b in zip(row[mid - 1][:3], row[min(mid + 1, len(row) - 1)][:3]))
        over = sum(a * b for a, b in zip(_cross(u, v), way)) < 0
        rows = []
        for k, (v, r) in enumerate(zip(at, row)):
            held = [_step((v - b) / w + 0.5) for b, w in begins]
            held[0] = 1.0
            w = {}
            for (name, _), a, b in zip(bones, held, [*held[1:], 0.0]):
                if a - b > 1e-4:
                    w[name] = w.get(name, 0.0) + a - b
            ends = k in (0, len(row) - 1)
            here = [r[:3]] if ends else [tuple(m + a * p + b * q for m, p, q in zip(r[:3], r[3:6], r[6:9])) for a, b in circle]
            rows.append(range(len(s.points), len(s.points) + len(here)))
            s.points.extend(here)
            s.weights.extend(dict(w) for _ in here)
        for a, b in zip(rows, rows[1:]):
            for j in range(around):
                n = (j + 1) % around
                if len(a) == 1:
                    new = [(a[0], b[n], b[j])] if len(b) > 1 else []
                elif len(b) == 1:
                    new = [(a[j], a[n], b[0])]
                else:
                    new = [(a[j], a[n], b[n]), (a[j], b[n], b[j])]
                s.faces.extend((x, z, y) if over else (x, y, z) for x, y, z in new)
        return range(first, len(s.points))

    def ball(self, middle: Vec, half: Vec, bone: str, *, of: str = "body", around: int = 16, along: Vec = (0.0, 0.0, 1.0), across: Vec = (1.0, 0.0, 0.0)) -> range:
        """An egg: ``half`` is half its size across, across the other way, and along."""
        side = _cross(along, across)
        rows = [k / 8 for k in range(-8, 9)]
        rows = [math.sin(math.pi / 2 * v) for v in rows]
        rings = [(tuple(m + v * half[2] * a for m, a in zip(middle, along)), tuple(max(math.sqrt(1 - v * v), 1e-4) * half[0] * a for a in across),
                  tuple(max(math.sqrt(1 - v * v), 1e-4) * half[1] * a for a in side)) for v in rows]
        return self.tube(rings, [(bone, 0.0)], of=of, around=around, step=half[2] / 6)

    def sheet(self, grid: Sequence[Sequence[Vec]], bone: str, *, of: str) -> list[range]:
        """An open patch, seen from its front (-y), its rows from below up and each from its right to its left."""
        s, rows = self.skin(of), []
        for row in grid:
            rows.append(range(len(s.points), len(s.points) + len(row)))
            s.points.extend(row)
            s.weights.extend({bone: 1.0} for _ in row)
        for a, b in zip(rows, rows[1:]):
            for j in range(len(a) - 1):
                s.faces.extend([(a[j], a[j + 1], b[j + 1]), (a[j], b[j + 1], b[j])])
        return rows

    def key(self, name: str, of: str, moves: Mapping[int, Vec]) -> None:
        self.skin(of).keys.setdefault(name, {}).update({i: d for i, d in moves.items() if max(map(abs, d)) > 1e-7})


def _cross(a: Vec, b: Vec) -> Vec:
    return a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]


def _step(v: float) -> float:
    v = min(max(v, 0.0), 1.0)
    return v * v * (3 - 2 * v)


def _smooth(x: Sequence[float], y: Sequence[float]) -> Callable[[float], float]:
    """A curve through numbers that goes no further than they do (Fritsch and Carlson's)."""
    d = [(b - a) / (q - p) for p, q, a, b in zip(x, x[1:], y, y[1:])]
    m = [d[0], *(0.0 if a * b <= 0 else 2 * a * b / (a + b) for a, b in zip(d, d[1:])), d[-1]]

    def at(v: float) -> float:
        k = min(max(bisect_right(x, v) - 1, 0), len(d) - 1)
        h = x[k + 1] - x[k]
        t = (v - x[k]) / h
        return (1 + 2 * t) * (1 - t) ** 2 * y[k] + t * (1 - t) ** 2 * h * m[k] + t * t * (3 - 2 * t) * y[k + 1] + t * t * (t - 1) * h * m[k + 1]

    return at


def _add(p: Vec, way: Vec, much: float) -> Vec:
    return p[0] + much * way[0], p[1] + much * way[1], p[2] + much * way[2]


def _times(v: Vec, much: float) -> Vec:
    return v[0] * much, v[1] * much, v[2] * much


# -- a person ----------------------------------------------------------------------------------------
#: Rings from the head's underside to its crown: how high, half as wide, its middle from the front to the back, half as deep; of a height of 1.
HEAD = ((0.8655, 0.004, -0.026, 0.004), (0.8675, 0.0165, -0.028, 0.020), (0.8745, 0.0265, -0.020, 0.0345), (0.888, 0.0345, -0.010, 0.0475), (0.906, 0.0395, -0.004, 0.0555), (0.930, 0.0430, 0.000, 0.0600),
        (0.952, 0.0455, 0.003, 0.0625), (0.971, 0.0430, 0.005, 0.0590), (0.986, 0.0330, 0.006, 0.0460), (0.9955, 0.0180, 0.006, 0.0260), (1.0, 0.002, 0.006, 0.003))
TRUNK = ((0.452, 0.006, 0.004, 0.006), (0.458, 0.045, 0.004, 0.034), (0.475, 0.074, 0.006, 0.054), (0.502, 0.090, 0.009, 0.066), (0.532, 0.093, 0.009, 0.067), (0.568, 0.084, 0.004, 0.059), (0.612, 0.0735, 0.000, 0.0515),
         (0.655, 0.0790, -0.001, 0.0560), (0.706, 0.0905, -0.002, 0.0655), (0.752, 0.0985, 0.001, 0.0640), (0.785, 0.1040, 0.005, 0.0555), (0.807, 0.0980, 0.009, 0.0455), (0.8215, 0.0720, 0.011, 0.0380), (0.835, 0.0430, 0.010, 0.0345),
         (0.858, 0.0320, 0.005, 0.0345), (0.880, 0.0310, 0.002, 0.0340), (0.900, 0.004, 0.002, 0.004))
SHOULDER, UPPER, FORE, HAND = (0.1030, 0.008, 0.797), 0.172, 0.148, 0.106
HIP, KNEE, ANKLE, TOES = (0.0535, 0.006, 0.518), (0.0560, -0.002, 0.284), (0.0580, 0.013, 0.046), (0.0625, -0.068, 0.013)
EYE, BALL = (0.0186, -0.0478, 0.9335), 0.0094
LIPS, BROWS = 0.8965, 0.9515
#: Of each finger: where it begins, along the hand and to its front, how long its three bones are, and how thick.
FINGERS = {"Index": (0.052, 0.0165, (0.0240, 0.0145, 0.0130), 0.0050), "Middle": (0.054, 0.0055, (0.0260, 0.0165, 0.0135), 0.0051), "Ring": (0.052, -0.0055, (0.0240, 0.0155, 0.0130), 0.0049),
           "Little": (0.047, -0.0160, (0.0185, 0.0110, 0.0115), 0.0043)}
#: How wide and deep a kind of body is for its height when nobody says (`P.project.person`, `chains.BODIES`): at that, a person is as wide as people are.
USUAL = {"person": 0.22, "upright": 0.4}


def _face(x: float, z: float) -> float:
    """How far forward the face is there."""
    a, y, b = (_smooth([r[0] for r in HEAD], [r[k] for r in HEAD])(z) for k in (1, 2, 3))
    return y - b * math.sqrt(max(1 - (x / a) ** 2, 0.0))


def person(height: float, wide: float | None = None, stout: float = 1.0) -> Body:
    """A person who stands with the arms away from the body, as the generated ones do. ``wide``: from hand to hand; ``stout``: how thick it is, 1 as
    most are."""
    reach = UPPER + FORE + HAND
    sine = ((wide or 0.55 * height) / height / 2 - SHOULDER[0] - 0.003) / reach
    a = math.asin(min(max(sine, 0.17), 0.94))
    along = lambda x: (x * math.sin(a), 0.0, -math.cos(a))  # noqa: E731
    bones: dict[str, tuple[str | None, Vec]] = {"hips": (None, (0.0, 0.009, 0.540)), "spine": ("hips", (0.0, 0.006, 0.604)), "chest": ("spine", (0.0, 0.004, 0.672)), "upperChest": ("chest", (0.0, 0.006, 0.746)),
                                                "neck": ("upperChest", (0.0, 0.010, 0.832)), "head": ("neck", (0.0, 0.004, 0.878))}
    for s, x in SIDES:
        d, front, palm = along(x), (0.0, -1.0, 0.0), (-x * math.cos(a), 0.0, -math.sin(a))
        top = (x * SHOULDER[0], *SHOULDER[1:])
        elbow = _add(top, d, UPPER)
        wrist = _add(elbow, d, FORE)
        bones |= {f"{s}Eye": ("head", (x * EYE[0], *EYE[1:])), f"{s}Shoulder": ("upperChest", (x * 0.018, 0.008, 0.806)), f"{s}UpperArm": (f"{s}Shoulder", top), f"{s}LowerArm": (f"{s}UpperArm", elbow), f"{s}Hand": (f"{s}LowerArm", wrist)}
        for f, (begins, ahead, longs, _) in FINGERS.items():
            at, up = _add(_add(wrist, d, begins), front, ahead), f"{s}Hand"
            for part, long in zip(("Proximal", "Intermediate", "Distal"), longs):
                bones[f"{s}{f}{part}"] = (up, at)
                up, at = f"{s}{f}{part}", _add(at, d, long)
        at, up = _add(_add(_add(wrist, d, 0.012), front, 0.011), palm, 0.004), f"{s}Hand"
        for part, long in zip(("Metacarpal", "Proximal", "Distal"), (0.0265, 0.0195, 0.0165)):
            bones[f"{s}Thumb{part}"] = (up, at)
            up, at = f"{s}Thumb{part}", _add(at, _thumb(d, front, palm), long)
        for bone, above, at in (("UpperLeg", "hips", HIP), ("LowerLeg", f"{s}UpperLeg", KNEE), ("Foot", f"{s}LowerLeg", ANKLE), ("Toes", f"{s}Foot", TOES)):
            bones[s + bone] = (above, (x * at[0], *at[1:]))
    b = Body(bones)
    limbs = math.sqrt(stout)
    more = lambda z: (stout - 1) * _step((0.83 - z) / 0.16)  # most about the belly, and forward more than aside  # noqa: E731
    trunk = b.tube([((0.0, y - 0.25 * d * more(z), z), (w * (1 + 0.55 * more(z)), 0.0, 0.0), (0.0, -d * (1 + more(z)), 0.0)) for z, w, y, d in TRUNK],
                   [("hips", 0), ("spine", 0.07), ("chest", 0.07), ("upperChest", 0.07), ("neck", 0.03), ("head", 0.03)], around=32, power=2.25)
    s = b.skin()
    for i in trunk:  # the shoulders carry what lies over them
        x, _, z = s.points[i]
        much = 0.6 * _step((abs(x) - 0.03) / 0.07) * _step((z - 0.74) / 0.05)
        if much > 1e-3:
            s.weights[i] = {**{n: v * (1 - much) for n, v in s.weights[i].items()}, ("left" if x > 0 else "right") + "Shoulder": much}
    for side, x in SIDES:
        d, front, palm = along(x), (0.0, -1.0, 0.0), (-x * math.cos(a), 0.0, -math.sin(a))
        top, wrist = b.bones[f"{side}UpperArm"][1], b.bones[f"{side}Hand"][1]
        ring = lambda far, w, t, at=top: (_add(at, d, far), _times(front, w), _times(palm, t))  # noqa: E731, B023
        arm = [(-0.0250, 0.004), (-0.0215, 0.0145), (-0.012, 0.0240), (0.004, 0.0300), (0.030, 0.0318), (0.060, 0.0298), (0.105, 0.0268), (0.150, 0.0228), (0.172, 0.0222), (0.200, 0.0236), (0.235, 0.0220), (0.280, 0.0178)]
        b.tube([*(ring(v, r * limbs, r * limbs) for v, r in arm), ring(0.312, 0.0150, 0.0118), ring(0.328, 0.0150, 0.0100), ring(0.340, 0.004, 0.004)],
               [(f"{side}Shoulder", 0), (f"{side}UpperArm", 0.03), (f"{side}LowerArm", 0.045), (f"{side}Hand", 0.03)], around=18)
        b.tube([ring(v, w, t, wrist) for v, w, t in ((-0.010, 0.004, 0.004), (-0.006, 0.0125, 0.0095), (0.008, 0.0165, 0.0112), (0.026, 0.0212, 0.0112), (0.046, 0.0220, 0.0098), (0.056, 0.0210, 0.0080), (0.0605, 0.006, 0.003))],
               [(f"{side}Hand", 0)], around=18, power=2.7, step=0.007)
        for f, (_, _, longs, r) in FINGERS.items():
            _finger(b, side, f, ("Proximal", "Intermediate", "Distal"), d, front, palm, sum(longs), r)
        _finger(b, side, "Thumb", ("Metacarpal", "Proximal", "Distal"), _thumb(d, front, palm), _cross(_thumb(d, front, palm), palm), palm, 0.0625, 0.0064)
        hip, knee, ankle = (b.bones[side + n][1] for n in ("UpperLeg", "LowerLeg", "Foot"))
        leg = [(0.546, 0.006, 0.006, 0.0), (0.541, 0.030, 0.034, 0.002), (0.520, 0.0455, 0.0530, 0.004), (0.490, 0.0490, 0.0570, 0.006), (0.450, 0.0470, 0.0540, 0.004), (0.390, 0.0415, 0.0460, 0.001), (0.330, 0.0345, 0.0375, -0.002),
               (0.288, 0.0305, 0.0335, -0.004), (0.262, 0.0290, 0.0315, 0.002), (0.225, 0.0310, 0.0345, 0.010), (0.185, 0.0285, 0.0315, 0.012), (0.130, 0.0215, 0.0235, 0.011), (0.080, 0.0175, 0.0200, 0.011), (0.046, 0.0175, 0.0215, 0.012), (0.022, 0.0160, 0.021, 0.012), (0.012, 0.004, 0.004, 0.010)]
        b.tube([((x * _between(z, hip, knee, ankle), y, z), (x * w * limbs, 0.0, 0.0), (0.0, -d_ * limbs, 0.0)) for z, w, d_, y in leg], [("hips", 0), (f"{side}UpperLeg", 0.03), (f"{side}LowerLeg", 0.055), (f"{side}Foot", 0.03)], around=22)
        foot = ((0.0465, 0.006, 0.010, 0.006), (0.043, 0.0135, 0.0165, 0.0160), (0.028, 0.0180, 0.0225, 0.0225), (0.006, 0.0190, 0.0265, 0.0265), (-0.022, 0.0205, 0.0225, 0.0225), (-0.050, 0.0230, 0.0165, 0.0165), (-0.074, 0.0240, 0.0125, 0.0125),
                (-0.092, 0.0215, 0.0100, 0.0100), (-0.1025, 0.0140, 0.0080, 0.0070), (-0.1045, 0.003, 0.0075, 0.002))
        b.tube([((x * (ankle[0] * x + 0.03 * (0.013 - y)), y, z), (x * w, 0.0, 0.0), (0.0, 0.0, h)) for y, w, z, h in foot], [(f"{side}Foot", 0), (f"{side}Toes", 0.03)], around=20, power=2.5, step=0.009)
        b.ball((x * 0.0445, 0.006, 0.927), (0.0045, 0.0095, 0.0165), "head", around=10, along=(0.0, 0.10, 0.995), across=(1.0, 0.0, 0.0))
    head = b.tube([((0.0, y, z), (w, 0.0, 0.0), (0.0, -d, 0.0)) for z, w, y, d in HEAD], [("head", 0)], around=36, step=0.006)
    b.tube([((0.0, _face(0, z) - out + 0.004, z), (w, 0.0, 0.0), (0.0, -(out * 0.5 + 0.004), 0.0)) for z, w, out in ((0.9405, 0.001, 0.0), (0.937, 0.0040, 0.0015), (0.926, 0.0055, 0.0055), (0.9175, 0.0078, 0.0095), (0.9125, 0.0082, 0.0085), (0.9095, 0.002, 0.002))],
           [("head", 0)], around=12, step=0.004)
    b.key("jawOpen", "body", {i: (0.0, 0.004 * much, -0.0155 * much) for i in head for p in [s.points[i]] if (much := _step((0.900 - p[2]) / 0.016) * _step((0.022 - p[1]) / 0.03)) > 0})
    _eyes(b), _mouth(b), _brows(b)
    b.spots = {"mouth": (0.0, _face(0, LIPS), LIPS)}
    b.moved(lambda p: _times(p, height))
    return b


def _between(z: float, *joints: Vec) -> float:
    """Half how far apart the legs are, at a height."""
    rows = sorted((p[2], abs(p[0])) for p in joints)
    return _smooth([r[0] for r in rows], [r[1] for r in rows])(min(max(z, rows[0][0]), rows[-1][0]))


def _thumb(d: Vec, front: Vec, palm: Vec) -> Vec:
    v = tuple(0.74 * a + 0.60 * b + 0.30 * c for a, b, c in zip(d, front, palm))
    return _times(v, 1 / math.sqrt(sum(q * q for q in v)))


def _finger(b: Body, side: str, name: str, parts: tuple, d: Vec, front: Vec, palm: Vec, long: float, r: float) -> None:
    at = b.bones[f"{side}{name}{parts[0]}"][1]
    rings = [(_add(at, d, v * long), _times(front, w * r), _times(palm, w * r * 0.94)) for v, w in ((-0.16, 0.3), (-0.12, 0.8), (0.0, 1.02), (0.45, 1.0), (0.72, 0.92), (0.90, 0.80), (0.97, 0.55), (1.0, 0.1))]
    b.tube(rings, [(f"{side}Hand", 0), *((f"{side}{name}{p}", 0.007) for p in parts)], around=10, step=0.004)


def _eyes(b: Body) -> None:
    for side, x in SIDES:
        middle, bone = (x * EYE[0], *EYE[1:]), f"{side}Eye"
        b.ball(middle, (BALL,) * 3, bone, of="eyes", around=16, along=(0.0, -1.0, 0.0))
        s = b.skin("iris")
        first, r = len(s.points), BALL * 1.025
        for k in range(5):
            wide = 0.50 * k / 4
            for j in range(14 if k else 1):
                turn = 2 * math.pi * j / 14
                s.points.append((middle[0] + r * math.sin(wide) * math.cos(turn), middle[1] - r * math.cos(wide), middle[2] + r * math.sin(wide) * math.sin(turn)))
                s.weights.append({bone: 1.0})
        ring = lambda k, j: first + (0 if k == 0 else 1 + 14 * (k - 1) + j % 14)  # noqa: E731, B023
        for j in range(14):
            s.faces.append((ring(0, 0), ring(1, j), ring(1, j + 1)))
            for k in range(1, 4):
                s.faces.extend([(ring(k, j), ring(k + 1, j), ring(k + 1, j + 1)), (ring(k, j), ring(k + 1, j + 1), ring(k, j + 1))])

        def lid(edge: float, end: float, middle=middle) -> list[list[Vec]]:
            """A shell over the ball from its edge, so many degrees up from its front, to its end."""
            r, out = BALL * 1.13, []
            for k in range(8):
                up = math.radians(edge + (end - edge) * k / 7)
                row = []
                for j in range(13):
                    aside = math.radians(-84 + 14 * j)
                    row.append((middle[0] + r * math.sin(aside), middle[1] - r * math.cos(aside) * math.cos(up), middle[2] + r * math.cos(aside) * math.sin(up)))
                out.append(row)
            return out

        for upper, rest, end, ways in ((True, 23.0, 104.0, {"eyeBlink": -13.0, "eyeWide": 44.0, "eyeSquint": 17.0}), (False, -30.0, -104.0, {"eyeBlink": -13.0, "eyeWide": -38.0, "eyeSquint": -14.0})):
            grid = lid(rest, end) if upper else lid(rest, end)[::-1]
            rows = b.sheet(grid, "head", of="lids")
            for key, edge in ways.items():
                goes = lid(edge, end) if upper else lid(edge, end)[::-1]
                b.key(key + side.capitalize(), "lids", {i: tuple(q - p for p, q in zip(was, now)) for r_, a, c in zip(rows, grid, goes) for i, was, now in zip(r_, a, c)})


#: A mouth in numbers: half as wide, how far the lips are apart above its line and below it, how far up its corners are, how thick the lips are, how far
#: they come forward and it goes to its left. Of the corners there are two, the left one's last.
MOUTH = {"wide": 0.0142, "up": 0.00025, "down": 0.00025, "right": 0.0, "left": 0.0, "thick": 0.0030, "out": 0.0, "aside": 0.0}
MOUTHS = {"jawOpen": {"up": 0.0012, "down": 0.0155, "wide": -0.0010}, "mouthFunnel": {"wide": -0.0058, "up": 0.0036, "down": 0.0040, "out": 0.0030, "thick": 0.0008}, "mouthPucker": {"wide": -0.0082, "out": 0.0045, "thick": 0.0014, "up": 0.0008, "down": 0.0008},
          "mouthNarrow": {"wide": -0.0045}, "mouthRollOut": {"thick": 0.0016, "out": 0.0018}, "mouthLeft": {"aside": 0.0050}, "mouthRight": {"aside": -0.0050}, "mouthClose": {"up": -0.0008, "down": -0.0008},
          "mouthRollUpper": {"thick": -0.0008}, "mouthRollLower": {"thick": -0.0008}}
MOUTHS |= {f"mouth{what}{s.capitalize()}": {s: by, "wide": wide} for what, by, wide in (("Smile", 0.0068, 0.0014), ("Frown", -0.0060, 0.0), ("Dimple", 0.0014, 0.0008), ("Stretch", -0.0008, 0.0019)) for s, _ in SIDES}
MOUTHS |= {f"mouth{what}{s.capitalize()}": by for s, _ in SIDES for what, by in (("UpperUp", {"up": 0.0024}), ("LowerDown", {"down": 0.0026}), ("Press", {"thick": -0.0007}))}


def _lips(b_: Mapping[str, float]) -> list[list[Vec]]:
    """The rows of a mouth, from below: the lower lip's three, the opening's two, the upper lip's."""
    count, rows = 17, [[] for _ in range(6)]
    for j in range(count):
        u = -1 + 2 * j / (count - 1)
        arch = math.sqrt(max(1 - u * u, 0.0))
        corner = (b_["left"] if u > 0 else b_["right"]) * abs(u) ** 1.8
        x = b_["aside"] + b_["wide"] * u
        low, high = -max(b_["down"], 0.0001) * arch, max(b_["up"], 0.0001) * arch
        lip = max(b_["thick"], 0.0004) * (0.12 + 0.88 * arch ** 0.7)
        bow = 1 - 0.22 * math.exp(-((u / 0.16) ** 2))  # the upper lip's dip
        for row, (z, out) in zip(rows, ((low - lip * 1.15, 0.0), (low - lip * 0.6, 0.0016), (low, 0.0006), (high, 0.0006), (high + lip * 0.5 * bow, 0.0014), (high + lip * 0.92 * bow, 0.0))):
            z = LIPS + corner + z
            row.append((x, _face(x, max(z, 0.8765)) - 0.0010 - (out + b_["out"]) * (0.3 + 0.7 * arch), z))
    return rows


def _mouth(b: Body) -> None:
    rest = _lips(MOUTH)
    pieces = (("lips", rest[:3], slice(0, 3)), ("mouth", rest[2:4], slice(2, 4)), ("lips", rest[3:], slice(3, 6)))
    where = [(of, b.sheet(grid, "head", of=of), grid, rows) for of, grid, rows in pieces]
    for key, by in MOUTHS.items():
        goes = _lips({k: v + by.get(k, 0.0) for k, v in MOUTH.items()})
        for of, rows, grid, part in where:
            b.key(key, of, {i: tuple(q - p for p, q in zip(was, now)) for r, a, c in zip(rows, grid, goes[part]) for i, was, now in zip(r, a, c)})


def _still_face(b: Body) -> None:
    """One whose face is drawn and doesn't act: a creature that is made has none that does, so its stand-in promises none."""
    for side, _ in SIDES:
        del b.bones[f"{side}Eye"]
    for s in b.skins.values():
        s.keys.clear()
        s.weights[:] = [{"head" if n.endswith("Eye") else n: v for n, v in w.items()} for w in s.weights]


def _brows(b: Body) -> None:
    keys = {"browInnerLift": lambda u: (0.0, 0.0052 * (1 - u) ** 1.5), "browOuterUp": lambda u: (0.0, 0.0050 * math.sin(math.pi * min(0.25 + 0.6 * u, 1.0))), "browDown": lambda u: (0.0, -0.0036),
            "browOuterDown": lambda u: (0.0, -0.0042 * u ** 1.4), "browIn": lambda u: (-0.0030 * (1 - 0.6 * u), -0.0012 * (1 - u))}
    for side, x in SIDES:
        def rows(go=lambda u: (0.0, 0.0), x=x) -> list[list[Vec]]:
            out = []
            for v in (-1, 0, 1):
                row = []
                for j in range(9):
                    u = j / 8
                    aside, up = go(u)
                    wide = 0.0098 + 0.0225 * u + aside
                    z = BROWS + 0.0030 * math.sin(math.pi * (0.15 + 0.75 * u)) - 0.0022 * u + up + v * 0.0021 * (0.45 + 0.55 * math.sin(math.pi * (0.35 + 0.62 * u)))
                    row.append((x * wide, _face(wide, z) - 0.0012 - (0.0010 if v == 0 else 0.0), z))
                out.append(row if x > 0 else row[::-1])
            return out

        rest = rows()
        at = b.sheet(rest, "head", of="brows")
        for key, go in keys.items():
            b.key(key + side.capitalize(), "brows", {i: tuple(q - p for p, q in zip(was, now)) for r, a, c in zip(at, rest, rows(go)) for i, was, now in zip(r, a, c)})


#: VRM's expressions by the shapes above.
def _expressions() -> dict[str, dict[str, float]]:
    both = lambda n, v: {f"{n}Left": v, f"{n}Right": v}  # noqa: E731
    return {
        "aa": {"jawOpen": 0.72, **both("mouthLowerDown", 0.25), **both("mouthUpperUp", 0.15)}, "ih": {"jawOpen": 0.20, **both("mouthStretch", 0.5), **both("mouthLowerDown", 0.35), **both("mouthUpperUp", 0.25)},
        "ou": {"jawOpen": 0.12, "mouthPucker": 0.75, "mouthFunnel": 0.45}, "ee": {"jawOpen": 0.16, **both("mouthStretch", 0.6), **both("mouthSmile", 0.12), **both("mouthLowerDown", 0.32), **both("mouthUpperUp", 0.22)},
        "oh": {"jawOpen": 0.45, "mouthFunnel": 0.9}, "blink": both("eyeBlink", 1.0), "blinkLeft": {"eyeBlinkLeft": 1.0}, "blinkRight": {"eyeBlinkRight": 1.0},
        "happy": {**both("mouthSmile", 0.95), **both("mouthUpperUp", 0.5), "jawOpen": 0.14, **both("eyeSquint", 0.7), **both("browOuterUp", 0.3)}, "angry": {**both("browDown", 1.0), **both("browIn", 0.9), **both("mouthFrown", 0.6), **both("eyeSquint", 0.4)},
        "sad": {**both("browInnerLift", 1.0), **both("browOuterDown", 0.5), **both("mouthFrown", 0.8), **both("eyeBlink", 0.2)}, "relaxed": {**both("mouthSmile", 0.4), **both("eyeBlink", 0.25)},
        "surprised": {**both("browInnerLift", 0.9), **both("browOuterUp", 1.0), **both("eyeWide", 1.0), "jawOpen": 0.4, "mouthFunnel": 0.7},
    }


# -- creatures ------------------------------------------------------------------------------------------
def _ring(at: Vec, wide: float, high: float, along: Vec = (0.0, -1.0, 0.0)) -> tuple[Vec, Vec, Vec]:
    """A ring across a way that lies in the middle plane: half as wide, and half as high the other way."""
    long = math.sqrt(sum(v * v for v in along)) or 1.0
    d = _times(along, 1 / long)
    return at, (wide, 0.0, 0.0), _times(_cross((1.0, 0.0, 0.0), d), high)


def _bent(line: Sequence[tuple[Vec, float, float]], close: float = 0.35) -> list[tuple[Vec, Vec, Vec]]:
    """Rings along a bent line, each across the way it goes there, with rounded ends."""
    ways = [tuple(q - p for p, q in zip(line[max(k - 1, 0)][0], line[min(k + 1, len(line) - 1)][0])) for k in range(len(line))]
    out = [_ring(p, w, h, d) for (p, w, h), d in zip(line, ways)]
    for k, sign in ((0, -1.0), (len(line) - 1, 1.0)):
        p, w, h = line[k]
        d = _times(ways[k], sign / math.sqrt(sum(v * v for v in ways[k])))
        r = close * (w + h)
        ends = [_ring(_add(p, d, 0.62 * r), 0.72 * w, 0.72 * h, ways[k]), _ring(_add(p, d, r), 0.04 * w, 0.04 * h, ways[k])]
        out = [*ends[::-1], *out] if sign < 0 else [*out, *ends]
    return out


def _legs(b: Body, name: str, joints: Sequence[Vec], thick: Sequence[float], above: str, foot: tuple[float, float, float], toes: str = "toes") -> None:
    """A pair of legs: their joints on the left side, how thick each is there, and the foot: how far forward and back it goes, and half its width."""
    for side, x in SIDES:
        at = [(x * p[0], *p[1:]) for p in joints]
        names = [f"{side} {name} {k}" for k in range(1, len(at) + 1)]
        for up, bone, p in zip([above, *names], names, at):
            b.bones[bone] = (up, p)
        end, (front, back, wide) = at[-1], foot
        b.bones[f"{side} {name.replace('leg', toes)} 1"] = (names[-1], (end[0], end[1] - 0.45 * front, 0.4 * end[2]))
        line = [(at[0][0] * 0.92, at[0][1], at[0][2] + 0.6 * thick[0]), *at]
        size = [thick[0] * 0.9, *thick]
        rings = [((p[0], p[1], p[2]), (r, 0.0, 0.0), (0.0, -r * 1.12, 0.0)) for p, r in zip(line, size)]
        rings = [((line[0][0], line[0][1], line[0][2] + 0.5 * size[0]), (0.05 * size[0], 0.0, 0.0), (0.0, -0.05 * size[0], 0.0)), *rings, ((end[0], end[1], 0.35 * end[2]), (thick[-1] * 0.8, 0.0, 0.0), (0.0, -thick[-1] * 0.8, 0.0))]
        gap = 0.10
        b.tube(rings, [(above, 0), *((n, gap * (1.0 if k == 0 else 0.8)) for k, n in enumerate(names))], around=14, step=0.02)
        h = end[2] * 0.62
        rows = ((end[1] + back, 0.3, 0.3), (end[1] + 0.7 * back, 0.85, 0.85), (end[1] - 0.3 * front, 1.0, 1.0), (end[1] - 0.8 * front, 0.92, 0.7), (end[1] - 0.97 * front, 0.6, 0.45), (end[1] - front, 0.1, 0.1))
        b.tube([((end[0], y, h * t), (wide * w, 0.0, 0.0), (0.0, 0.0, h * t)) for y, w, t in rows], [(names[-1], 0), (f"{side} {name.replace('leg', toes)} 1", 0.03)], around=14, step=0.02, power=2.4)


def _look(b: Body, bone: str, at: Vec, r: float, out: float) -> None:
    """Eyes that are painted on: a white ball with a dark one before it, which go with the head. ``out``: how far aside they look."""
    for side, x in SIDES:
        middle, way = (x * at[0], *at[1:]), (x * math.sin(out), -math.cos(out), 0.0)
        b.ball(middle, (r,) * 3, bone, of="eyes", around=12)
        b.ball(_add(middle, way, 0.42 * r), (0.64 * r,) * 3, bone, of="iris", around=12)
        b.spots[f"{side} eye"] = _add(middle, way, r)


def four_legged(wings: int = 0, *, lands: bool = True) -> Body:
    b = Body({"hips": (None, (0.0, 0.36, 0.700)), "spine 1": ("hips", (0.0, 0.19, 0.715)), "spine 2": ("spine 1", (0.0, 0.01, 0.715)), "spine 3": ("spine 2", (0.0, -0.17, 0.710)), "neck 1": ("spine 3", (0.0, -0.30, 0.750)),
              "neck 2": ("neck 1", (0.0, -0.385, 0.835)), "head": ("neck 2", (0.0, -0.455, 0.915)), "snout 1": ("head", (0.0, -0.560, 0.890)), "tail 1": ("hips", (0.0, 0.440, 0.735)), "tail 2": ("tail 1", (0.0, 0.525, 0.660)),
              "tail 3": ("tail 2", (0.0, 0.600, 0.565))})
    line = [((0.0, y, z), w, h) for y, z, w, h in ((0.420, 0.700, 0.085, 0.095), (0.360, 0.685, 0.128, 0.135), (0.230, 0.670, 0.138, 0.145), (0.050, 0.655, 0.146, 0.158), (-0.120, 0.645, 0.150, 0.178), (-0.240, 0.655, 0.140, 0.180), (-0.325, 0.695, 0.105, 0.140))]
    b.tube(_bent(line), [("hips", 0), ("spine 1", 0.16), ("spine 2", 0.16), ("spine 3", 0.16)], around=26, step=0.03)
    b.tube(_bent([((0.0, -0.235, 0.715), 0.105, 0.120), ((0.0, -0.320, 0.785), 0.088, 0.100), ((0.0, -0.400, 0.865), 0.070, 0.080), ((0.0, -0.465, 0.920), 0.060, 0.066)]), [("spine 3", 0), ("neck 1", 0.10), ("neck 2", 0.09), ("head", 0.06)], around=20, step=0.025)
    b.tube(_bent([((0.0, -0.425, 0.925), 0.062, 0.058), ((0.0, -0.480, 0.930), 0.078, 0.070), ((0.0, -0.535, 0.915), 0.068, 0.060), ((0.0, -0.590, 0.888), 0.044, 0.042), ((0.0, -0.650, 0.878), 0.036, 0.034), ((0.0, -0.685, 0.876), 0.030, 0.027)]),
           [("head", 0), ("snout 1", 0.05)], around=20, step=0.02)
    b.ball((0.0, -0.706, 0.890), (0.016, 0.012, 0.011), "snout 1", of="iris", around=10)
    b.tube([((0.0, p[1], p[2]), (r, 0.0, 0.0), (0.0, r * 0.8, r * 0.7)) for p, r in (((0, 0.405, 0.745), 0.004), ((0, 0.415, 0.742), 0.026), ((0, 0.460, 0.722), 0.027), ((0, 0.525, 0.660), 0.024), ((0, 0.600, 0.565), 0.020), ((0, 0.655, 0.480), 0.014), ((0, 0.690, 0.425), 0.003))],
           [("tail 1", 0), ("tail 2", 0.06), ("tail 3", 0.06)], around=12, step=0.03)
    for side, x in SIDES:
        root = (x * 0.052, -0.455, 0.972)
        b.bones[f"{side} ear 1"] = ("head", root)
        b.spots[f"{side} ear's end"] = _add(root, (x * 0.30, 0.02, 1.0), 0.058)
        b.tube([(_add(root, (x * 0.30, 0.02, 1.0), v), (0.026 * w, 0.0, 0.0), (0.0, -0.011 * w, 0.0)) for v, w in ((-0.030, 0.1), (-0.020, 0.8), (0.004, 1.0), (0.030, 0.8), (0.050, 0.4), (0.058, 0.05))], [("head", 0), (f"{side} ear 1", 0.02)], around=12, step=0.01)
    if lands:
        _legs(b, "front leg", [(0.105, -0.235, 0.610), (0.112, -0.165, 0.420), (0.112, -0.205, 0.210), (0.112, -0.215, 0.050)], (0.070, 0.047, 0.034, 0.030), "spine 3", (0.085, 0.030, 0.042))
        _legs(b, "hind leg", [(0.098, 0.350, 0.620), (0.110, 0.270, 0.415), (0.108, 0.390, 0.215), (0.108, 0.360, 0.050)], (0.088, 0.058, 0.034, 0.030), "hips", (0.085, 0.032, 0.042))
    if wings:
        _wings(b, "spine 3", (0.105, -0.200, 0.780), 1.20, 0.50)
    _look(b, "head", (0.050, -0.545, 0.948), 0.0155, 0.65)
    b.spots |= {"nose": (0.0, -0.718, 0.890), "mouth": (0.0, -0.700, 0.856), "forehead": (0.0, -0.505, 0.996), "chest": (0.0, -0.400, 0.690), "back": (0.0, 0.050, 0.813), "belly": (0.0, 0.050, 0.497), "tail's end": (0.0, 0.690, 0.425)}
    return b


#: How a stand-in's wings are shut, as ``bodies.card`` is told; what is generated is measured (``recipes.wings``).
SHUT = {"bird": {"slope": 0.40, "roll": 1.55, "yaw": -0.10, "squeeze": 0.36, "short": 0.95, "sweep": 1.25},
        "songbird": {"slope": 0.55, "roll": 1.30, "yaw": -0.10, "squeeze": 0.50, "short": 1.0, "sweep": 1.25},
        "four-legged": {"slope": 0.02, "roll": 1.35, "yaw": -0.08, "squeeze": 0.36, "short": 1.0, "sweep": 1.2}}


def _wings(b: Body, above: str, root: Vec, span: float, chord: float) -> None:
    """A pair of wings, open and level: from the shoulder so far aside to the tip, and so deep. The arm goes to a wrist and the fan from there."""
    x0, y0, z0 = root
    wrist, tip = 0.46 * span, span
    for side, x in SIDES:
        at = lambda out, back=0.0, up=0.0: (x * (x0 + out), y0 + back, z0 + up)  # noqa: E731, B023
        up = above
        for k, p in enumerate((at(0), at(0), at(0.23 * span), at(wrist, -0.02 * span), at(0.62 * span)), 1):
            b.bones[f"{side} wing {k}"] = (up, p)
            up = f"{side} wing {k}"
        rows = ((-0.04, 0.30, 0.45), (0.0, 0.62, 0.9), (0.10, 0.92, 1.0), (0.23, 1.0, 0.8), (0.40, 1.0, 0.62), (0.52, 0.98, 0.45), (0.68, 0.84, 0.3), (0.84, 0.60, 0.22), (0.95, 0.34, 0.16), (1.0, 0.04, 0.05))
        lead = lambda v: 0.02 * chord - 0.10 * chord * math.sin(math.pi * min(v / 0.6, 1.0)) + 0.55 * chord * max(v - 0.55, 0.0) ** 1.5 * 2  # noqa: E731
        rings = [(at(v * tip, lead(v) + 0.5 * chord * w, 0.0), (0.0, 0.5 * chord * w, 0.0), (0.0, 0.0, 0.055 * chord * t)) for v, w, t in rows]
        b.tube(rings, [(above, 0), (f"{side} wing 2", 0.10 * span), (f"{side} wing 3", 0.10 * span), (f"{side} wing 4", 0.10 * span), (f"{side} wing 5", 0.10 * span)], of="lids", around=20, step=0.03 * span)
        b.spots[f"{side} wing's tip"] = at(tip, lead(1.0))


def bird(wings: int = 0, *, lands: bool = True) -> Body:
    b = Body({"hips": (None, (0.0, 0.050, 0.520)), "spine 1": ("hips", (0.0, -0.060, 0.565)), "neck 1": ("spine 1", (0.0, -0.140, 0.655)), "neck 2": ("neck 1", (0.0, -0.165, 0.755)), "head": ("neck 2", (0.0, -0.165, 0.880)),
              "snout 1": ("head", (0.0, -0.225, 0.890)), "tail 1": ("hips", (0.0, 0.200, 0.485))})
    b.tube(_bent([((0.0, 0.215, 0.480), 0.055, 0.045), ((0.0, 0.140, 0.505), 0.105, 0.095), ((0.0, 0.040, 0.530), 0.135, 0.130), ((0.0, -0.060, 0.565), 0.125, 0.128), ((0.0, -0.125, 0.615), 0.090, 0.095), ((0.0, -0.155, 0.685), 0.055, 0.060), ((0.0, -0.165, 0.770), 0.042, 0.045), ((0.0, -0.165, 0.860), 0.040, 0.044)]),
           [("hips", 0), ("spine 1", 0.12), ("neck 1", 0.09), ("neck 2", 0.09), ("head", 0.05)], around=24, step=0.02)
    b.tube(_bent([((0.0, -0.120, 0.915), 0.046, 0.054), ((0.0, -0.165, 0.924), 0.058, 0.066), ((0.0, -0.210, 0.912), 0.044, 0.048)]), [("head", 0)], around=18, step=0.02)
    b.tube([_ring((0.0, y, z), w, h) for y, z, w, h in ((-0.215, 0.903, 0.004, 0.004), (-0.222, 0.903, 0.026, 0.026), (-0.270, 0.898, 0.019, 0.018), (-0.340, 0.890, 0.011, 0.010), (-0.395, 0.884, 0.004, 0.004), (-0.400, 0.884, 0.0005, 0.0005))], [("head", 0), ("snout 1", 0.02)], of="brows", around=12, step=0.02)
    b.tube([_ring((0.0, y, z), w, h) for y, z, w, h in ((0.170, 0.500, 0.010, 0.008), (0.185, 0.497, 0.060, 0.032), (0.260, 0.472, 0.066, 0.020), (0.360, 0.436, 0.072, 0.012), (0.394, 0.424, 0.060, 0.008), (0.400, 0.421, 0.010, 0.002))], [("hips", 0), ("tail 1", 0.05)], around=16, step=0.03)
    if wings:
        _wings(b, "spine 1", (0.100, -0.105, 0.625), 0.85, 0.36)
    for side, x in SIDES if not wings else ():  # shut, and part of the trunk, as a generated bird's are
        b.tube([((x * w, y, z), (x * 0.026 * r, 0.0, 0.0), (0.0, 0.35 * 0.080 * r, 0.94 * 0.080 * r)) for y, z, w, r in ((-0.140, 0.590, 0.080, 0.05), (-0.125, 0.585, 0.098, 0.75), (-0.060, 0.575, 0.122, 1.05), (0.040, 0.548, 0.130, 1.05), (0.140, 0.510, 0.105, 0.80), (0.240, 0.470, 0.066, 0.42), (0.290, 0.452, 0.050, 0.05))],
               [("spine 1", 0), ("hips", 0.14)], of="lids", around=16, step=0.025)
    if lands:
        _legs(b, "leg", [(0.070, 0.035, 0.425), (0.074, 0.075, 0.215), (0.074, 0.020, 0.030)], (0.050, 0.017, 0.013), "hips", (0.100, 0.045, 0.036))
    _look(b, "head", (0.043, -0.192, 0.932), 0.0150, 1.0)
    b.spots |= {"beak's tip": (0.0, -0.400, 0.884), "forehead": (0.0, -0.175, 0.988), "chest": (0.0, -0.185, 0.590), "back": (0.0, 0.040, 0.660), "belly": (0.0, 0.040, 0.400), "tail's end": (0.0, 0.400, 0.421)}
    return b


def songbird(wings: int = 0, *, lands: bool = True) -> Body:
    """A bird on short legs, whose head sits on its shoulders: a sparrow, a robin, an owl; or a bat."""
    b = Body({"hips": (None, (0.0, 0.100, 0.420)), "spine 1": ("hips", (0.0, -0.080, 0.520)), "neck 1": ("spine 1", (0.0, -0.170, 0.670)), "head": ("neck 1", (0.0, -0.200, 0.780)),
              "snout 1": ("head", (0.0, -0.330, 0.810)), "tail 1": ("hips", (0.0, 0.300, 0.330))})
    b.tube(_bent([((0.0, 0.350, 0.315), 0.050, 0.045), ((0.0, 0.230, 0.375), 0.145, 0.130), ((0.0, 0.070, 0.450), 0.215, 0.205), ((0.0, -0.080, 0.535), 0.225, 0.220), ((0.0, -0.165, 0.650), 0.185, 0.185), ((0.0, -0.190, 0.760), 0.150, 0.155), ((0.0, -0.195, 0.840), 0.120, 0.120)]),
           [("hips", 0), ("spine 1", 0.16), ("neck 1", 0.12), ("head", 0.08)], around=24, step=0.025)
    b.tube(_bent([((0.0, -0.040, 0.835), 0.080, 0.090), ((0.0, -0.160, 0.855), 0.140, 0.143), ((0.0, -0.270, 0.835), 0.105, 0.110)]), [("head", 0)], around=20, step=0.025)
    b.tube([_ring((0.0, y, z), w, h) for y, z, w, h in ((-0.305, 0.825, 0.004, 0.004), (-0.312, 0.825, 0.050, 0.050), (-0.370, 0.818, 0.036, 0.034), (-0.440, 0.805, 0.012, 0.012), (-0.460, 0.801, 0.0005, 0.0005))], [("head", 0), ("snout 1", 0.02)], of="brows", around=12, step=0.02)
    b.tube([_ring((0.0, y, z), w, h) for y, z, w, h in ((0.270, 0.350, 0.010, 0.008), (0.300, 0.335, 0.075, 0.040), (0.420, 0.275, 0.070, 0.024), (0.620, 0.175, 0.080, 0.014), (0.690, 0.140, 0.070, 0.009), (0.700, 0.135, 0.010, 0.002))], [("hips", 0), ("tail 1", 0.05)], around=16, step=0.04)
    if wings:
        _wings(b, "spine 1", (0.170, -0.130, 0.660), 0.75, 0.42)
    for side, x in SIDES if not wings else ():
        b.tube([((x * w, y, z), (x * 0.030 * r, 0.0, 0.0), (0.0, 0.50 * 0.130 * r, 0.86 * 0.130 * r)) for y, z, w, r in ((-0.200, 0.620, 0.160, 0.05), (-0.180, 0.610, 0.180, 0.70), (-0.080, 0.555, 0.215, 1.05), (0.060, 0.480, 0.212, 1.05), (0.200, 0.405, 0.165, 0.75), (0.330, 0.335, 0.095, 0.40), (0.400, 0.300, 0.060, 0.05))],
               [("spine 1", 0), ("hips", 0.18)], of="lids", around=16, step=0.03)
    if lands:
        _legs(b, "leg", [(0.095, 0.050, 0.290), (0.100, 0.115, 0.165), (0.100, 0.030, 0.035)], (0.070, 0.022, 0.017), "hips", (0.150, 0.075, 0.045))
    _look(b, "head", (0.096, -0.235, 0.880), 0.0270, 1.1)
    b.spots |= {"beak's tip": (0.0, -0.460, 0.801), "forehead": (0.0, -0.230, 0.985), "chest": (0.0, -0.310, 0.560), "back": (0.0, 0.060, 0.660), "belly": (0.0, 0.020, 0.230), "tail's end": (0.0, 0.700, 0.135)}
    return b


def fish() -> Body:
    b = Body({"hips": (None, (0.0, 0.020, 0.200)), "spine 1": ("hips", (0.0, -0.130, 0.200)), "head": ("spine 1", (0.0, -0.270, 0.200)), "tail 1": ("hips", (0.0, 0.140, 0.200)), "tail 2": ("tail 1", (0.0, 0.250, 0.200)), "tail 3": ("tail 2", (0.0, 0.350, 0.200))})
    b.tube([_ring((0.0, y, 0.200), w, h) for y, w, h in ((-0.500, 0.003, 0.004), (-0.494, 0.020, 0.028), (-0.440, 0.050, 0.070), (-0.330, 0.082, 0.115), (-0.180, 0.098, 0.138), (0.000, 0.090, 0.130), (0.150, 0.062, 0.092), (0.270, 0.034, 0.052), (0.350, 0.018, 0.032), (0.375, 0.003, 0.010))],
           [("head", 0), ("spine 1", 0.12), ("hips", 0.12), ("tail 1", 0.10), ("tail 2", 0.09), ("tail 3", 0.08)], around=22, step=0.025)
    for up in (1.0, -1.0):  # the tail's two halves
        b.tube([((0.0, y, 0.200 + up * z), (0.0, h * 0.9, up * h * 0.5), (0.010 * r, 0.0, 0.0)) for y, z, h, r in ((0.330, 0.000, 0.012, 0.5), (0.380, 0.030, 0.038, 1.0), (0.430, 0.090, 0.040, 0.9), (0.462, 0.150, 0.026, 0.6), (0.478, 0.185, 0.004, 0.2))], [("tail 3", 0)], of="lids", around=10, step=0.02)
    b.tube([((0.0, y, z), (0.0, h, 0.0), (0.008, 0.0, 0.0)) for y, z, h in ((-0.020, 0.300, 0.150), (0.010, 0.340, 0.125), (0.040, 0.370, 0.075), (0.066, 0.392, 0.030), (0.070, 0.400, 0.002))], [("hips", 0)], of="lids", around=12, step=0.02)
    b.tube([((0.0, y, z), (0.0, h, 0.0), (0.007, 0.0, 0.0)) for y, z, h in ((0.120, 0.115, 0.060), (0.150, 0.080, 0.050), (0.178, 0.045, 0.020), (0.182, 0.040, 0.002))], [("tail 1", 0)], of="lids", around=12, step=0.02)
    for side, x in SIDES:
        root = (x * 0.082, -0.200, 0.155)
        b.bones[f"{side} fin 1"] = ("spine 1", root)
        d = (x * 0.42, 0.72, -0.55)
        b.tube([(_add(root, d, v), _times((0.0, 0.6, 0.8), h), (x * 0.006, 0.0, 0.0)) for v, h in ((-0.020, 0.010), (0.020, 0.028), (0.080, 0.042), (0.120, 0.030), (0.130, 0.003))], [("spine 1", 0), (f"{side} fin 1", 0.02)], of="lids", around=10, step=0.02)
    _look(b, "head", (0.058, -0.400, 0.235), 0.0165, 1.35)
    b.spots |= {"nose": (0.0, -0.500, 0.200), "mouth": (0.0, -0.494, 0.185), "forehead": (0.0, -0.360, 0.305), "back": (0.0, -0.100, 0.336), "belly": (0.0, -0.100, 0.064), "tail's end": (0.0, 0.440, 0.200)}
    return b


def snake() -> Body:
    n, m, z = 5, 6, 0.045
    step = 0.073
    b = Body({"hips": (None, (0.0, 0.030, z))})
    for k in range(1, n + 1):
        b.bones[f"spine {k}"] = (f"spine {k - 1}" if k > 1 else "hips", (0.0, 0.030 - step * k, z))
    b.bones |= {"neck 1": (f"spine {n}", (0.0, 0.030 - step * (n + 0.75), z)), "head": ("neck 1", (0.0, -0.435, z + 0.004))}
    for k in range(1, m + 1):
        b.bones[f"tail {k}"] = (f"tail {k - 1}" if k > 1 else "hips", (0.0, 0.030 + step * k, z))
    order = ["head", "neck 1", *(f"spine {k}" for k in range(n, 0, -1)), "hips", *(f"tail {k}" for k in range(1, m + 1))]
    line = ((-0.436, 0.020, 0.020), (-0.420, 0.026, 0.026), (-0.390, 0.027, 0.029), (-0.300, 0.033, 0.036), (-0.150, 0.039, 0.042), (0.000, 0.041, 0.044), (0.150, 0.038, 0.040), (0.280, 0.029, 0.031), (0.390, 0.017, 0.018), (0.480, 0.006, 0.007), (0.500, 0.001, 0.001))
    b.tube([_ring((0.0, y, h + 0.001), w, h) for y, w, h in line], [(o, 0.06) for o in order], around=16, step=0.018)
    b.tube([_ring((0.0, y, c), w, h) for y, c, w, h in ((-0.500, 0.040, 0.002, 0.003), (-0.496, 0.040, 0.014, 0.012), (-0.475, 0.043, 0.027, 0.021), (-0.445, 0.048, 0.040, 0.029), (-0.415, 0.046, 0.032, 0.028), (-0.395, 0.040, 0.004, 0.004))], [("head", 0)], around=16, step=0.012)
    _look(b, "head", (0.027, -0.468, 0.060), 0.0068, 1.1)
    b.spots |= {"nose": (0.0, -0.500, 0.040), "mouth": (0.0, -0.496, 0.032), "forehead": (0.0, -0.450, 0.077), "back": (0.0, -0.155, 0.083), "tail's end": (0.0, 0.500, 0.002)}
    return b


CREATURES = {"four-legged": four_legged, "bird": bird, "songbird": songbird, "fish": fish, "snake": snake}


# -- the file ---------------------------------------------------------------------------------------------
def standing(form: Mapping[str, Any]) -> Body:
    """The body that stands in for ``form``, whose ``card`` says which kind it is, about the form's origin."""
    b, (x, y, z) = _standing(form), origin(form)
    if x or y or z:
        b.moved(lambda p: (p[0] - x, p[1] - y, p[2] - z))
    return b


def origin(form: Mapping[str, Any]) -> Vec:
    """Where the origin is that is a part's middle, about the ground's under the figure: there, too, where nobody said where that part is."""
    if form["origin"].startswith("part:"):
        for p in form["parts"]:
            if p["name"] == form["origin"][5:] and "box" in p:
                return tuple((float(a) + float(b)) / 2 for a, b in zip(*p["box"]))
    return 0.0, 0.0, 0.0


def _standing(form: Mapping[str, Any]) -> Body:
    kind = form["card"]
    (x0, y0, z0), (x1, y1, z1) = room(form)
    wide, deep, high = x1 - x0, y1 - y0, z1 - z0
    if kind in bodies.HUMAN_BODIES:
        b = person(high, wide if kind == "person" else None, min(max(deep / high / USUAL[kind], 0.8), 1.6))
        if kind != "person":
            _still_face(b)
    else:
        b = CREATURES[kind](form["wings"], lands=form.get("lands", True)) if form.get("wings") else CREATURES[kind]()
    points = [p for s in b.skins.values() for p in s.points]
    low, top = ([f(p[k] for p in points) for k in range(3)] for f in (min, max))
    b.spots["ground"] = (0.0, 0.0, low[2])
    # A creature fills its room; a person is scaled evenly, as the one that is made will be, and stands with the hips over its middle.
    by, middle = [size / (b_ - a_) for size, a_, b_ in zip((wide, deep, high), low, top)], [(a_ + b_) / 2 for a_, b_ in zip(low, top)]
    if kind in bodies.HUMAN_BODIES:
        by, middle = [min(by) if form["exact"] == "room" else by["xyz".index(form["exact"])]] * 3, b.bones["hips"][1]
        z0 *= by[2] * (top[2] - low[2]) / high  # the ground, or so much of itself below its middle or its top
    if form.get("wings"):  # the width is the wings': from the shoulder out they make up what the body, which is as wide as it is high, leaves
        x0, body = abs(b.bones["left wing 1"][1][0]), min(by[1:])
        out = (0.5 * wide - x0 * body) / (top[0] - x0) if 0.5 * wide > 1.2 * x0 * body else by[0]
        body = body if out != by[0] else by[0]
        b.moved(lambda p: (math.copysign(min(abs(p[0]), x0) * body + max(abs(p[0]) - x0, 0.0) * out, p[0]), *p[1:]))
        by[0], middle[0] = 1.0, 0.0
    b.moved(lambda p: ((p[0] - middle[0]) * by[0], (p[1] - middle[1]) * by[1], (p[2] - low[2]) * by[2] + z0))
    return b


def card(form: Mapping[str, Any]) -> dict | None:
    """The card of a creature's stand-in; None for a person, whose file says what `vrm` needs to draft one."""
    if form["card"] in bodies.HUMAN_BODIES:
        return None
    b = standing(form)
    return bodies.card(form["card"], b.bones, b.spots, SHUT[form["card"]] if form.get("wings") else None, some(b) if form["card"] == "four-legged" else (), form.get("hooves", False))


def some(b: Body) -> list[resting.Point]:
    """Every third point of the skin, for how it lies down."""
    s = b.skins["body"]
    return [resting.Point(s.points[i], tuple(s.weights[i].items())) for i in range(0, len(s.points), 3)]


def figure(form: Mapping[str, Any]) -> bytes:
    """The stand-in's file: a GLB on bones, for a person a VRM 1 with shapes of the face. The same bytes for the same form."""
    return glb(standing(form), form)


def glb(b: Body, form: Mapping[str, Any]) -> bytes:
    data, views, accessors = bytearray(), [], []

    def held(raw: bytes, target: int | None = None, **accessor: Any) -> int:
        views.append({"buffer": 0, "byteOffset": len(data), "byteLength": len(raw), **({} if target is None else {"target": target})})
        data.extend(raw + b"\0" * (-len(raw) % 4))
        accessors.append({"bufferView": len(views) - 1, **accessor})
        return len(accessors) - 1

    def places(rows: Iterable[Vec], ends: bool = True) -> int:
        flat = [round(v, 6) + 0.0 for p in rows for v in _to_gltf(p)]
        raw = struct.pack(f"<{len(flat)}f", *flat)
        flat = struct.unpack(f"<{len(flat)}f", raw)
        more = {"min": [min(flat[k::3]) for k in range(3)], "max": [max(flat[k::3]) for k in range(3)]} if ends else {}
        return held(raw, 34962, componentType=5126, count=len(flat) // 3, type="VEC3", **more)

    order = list(b.bones)
    number = {n: i for i, n in enumerate(order)}
    keys = list(dict.fromkeys(k for s in b.skins.values() for k in s.keys))
    primitives, materials = [], []
    for of, s in b.skins.items():
        count = len(s.points)
        joints, shares = [], []
        for w in s.weights:
            rows = sorted(w.items(), key=lambda e: (-e[1], number[e[0]]))[:4]
            whole = sum(v for _, v in rows)
            rows += [(order[0], 0.0)] * (4 - len(rows))
            joints += [number[n] if v > 0 else 0 for n, v in rows]
            shares += [round(v / whole, 5) for _, v in rows]
        at = {"POSITION": places(s.points), "NORMAL": places(_normals(s), False),
              "JOINTS_0": held(struct.pack(f"<{4 * count}H", *joints), 34962, componentType=5123, count=count, type="VEC4"),
              "WEIGHTS_0": held(struct.pack(f"<{4 * count}f", *shares), 34962, componentType=5126, count=count, type="VEC4")}
        flat = [i for f in s.faces for i in f]
        p = {"attributes": at, "indices": held(struct.pack(f"<{len(flat)}H", *flat), 34963, componentType=5123, count=len(flat), type="SCALAR"), "material": len(materials)}
        if keys:
            nothing, still, p["targets"] = (0.0, 0.0, 0.0), None, []
            for k in keys:
                if k in s.keys:
                    p["targets"].append({"POSITION": places([s.keys[k].get(i, nothing) for i in range(count)])})
                else:
                    still = places([nothing] * count) if still is None else still
                    p["targets"].append({"POSITION": still})
        primitives.append(p)
        colour, rough = MATTER[of]
        materials.append({"name": of, "pbrMetallicRoughness": {"baseColorFactor": [*colour, 1.0], "metallicFactor": 0.0, "roughnessFactor": rough}})
    parts = form["parts"]
    sockets = [p for p in parts if "box" in p and p["box"][0] == p["box"][1]]
    bodily = [p["name"] for p in parts if p not in sockets] or ["body"]
    nodes = [{"name": n, "translation": [round(a - o, 6) + 0.0 for a, o in zip(_to_gltf(p), _to_gltf(b.bones[up][1]) if up else (0.0, 0.0, 0.0))]} for n, (up, p) in b.bones.items()]
    for n, (up, _) in b.bones.items():
        if up:
            nodes[number[up]].setdefault("children", []).append(number[n])
    back = [v for n in order for q in [_to_gltf(b.bones[n][1])] for v in (1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, *(round(-c, 6) + 0.0 for c in q), 1)]
    skin = {"joints": list(range(len(order))), "inverseBindMatrices": held(struct.pack(f"<{len(back)}f", *back), componentType=5126, count=len(order), type="MAT4")}
    mesh = {"name": bodily[0], "primitives": primitives, **({"extras": {"targetNames": keys}, "weights": [0.0] * len(keys)} if keys else {})}
    nodes.append({"name": bodily[0], "mesh": 0, "skin": 0})
    roots = [i for i, n in enumerate(order) if b.bones[n][0] is None] + [len(nodes) - 1]
    about = origin(form)
    for name, p in [*((n, (0.0, 0.0, 0.0)) for n in bodily[1:]), *((q["name"], tuple(float(v) - o for v, o in zip(q["box"][0], about))) for q in sockets)]:
        roots.append(len(nodes))
        nodes.append({"name": name, "translation": [round(v, 6) + 0.0 for v in _to_gltf(p)]})
    doc: dict[str, Any] = {"asset": {"version": "2.0", "generator": "palladion stand-in"}, "scene": 0, "scenes": [{"nodes": roots}], "nodes": nodes, "meshes": [mesh], "skins": [skin], "materials": materials,
                           "accessors": accessors, "bufferViews": views, "buffers": [{"byteLength": len(data)}]}
    if form["card"] in bodies.HUMAN_BODIES:
        n = len(order)
        bind = lambda says: {"morphTargetBinds": [{"node": n, "index": keys.index(k), "weight": v} for k, v in says.items()]}  # noqa: E731
        doc["extensionsUsed"] = ["VRMC_vrm"]
        doc["extensions"] = {"VRMC_vrm": {"specVersion": "1.0", "meta": {"name": bodily[0], "version": "1", "authors": ["a stand-in"], "licenseUrl": "https://vrm.dev/licenses/1.0/"},
                                          "humanoid": {"humanBones": {k: {"node": i} for k, i in number.items()}},
                                          **({"expressions": {"preset": {k: bind(v) for k, v in _expressions().items()}}} if keys else {})}}
    return pack(doc, bytes(data))


def _normals(s: Skin) -> list[Vec]:
    total = [[0.0, 0.0, 0.0] for _ in s.points]
    for f in s.faces:
        a, b, c = (s.points[i] for i in f)
        n = _cross(tuple(q - p for p, q in zip(a, b)), tuple(q - p for p, q in zip(a, c)))
        for i in f:
            for k in range(3):
                total[i][k] += n[k]
    out = []
    for n in total:
        long = math.sqrt(sum(v * v for v in n))
        out.append(tuple(v / long for v in n) if long > 0 else (0.0, 0.0, 1.0))
    return out
