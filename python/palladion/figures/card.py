"""A figure's card: which of its rig's own controls stand for each word, and by how much. A text (`<name>.card.toml`) that is written once
for a figure and that no author after that needs to know.

A control's line is `"<bone> <channel>.<axis> <amount>"`: `"MSTR-Jaw turn.x .35"` turns that bone by .35 where the word is 1. `*` in a bone's
name stands for the side, and `~` before the channel turns the sign over on the right one. Channels: move, turn (radians), scale (what is added to
1), prop:<name>, and `key:<shape> <amount>` for a shape key; there `*` is the side as the keys' names say it (`key_sides`). What names no side
moves both, and each side asks half of it. A word may be said for each side by itself (`eyeBlinkLeft`), and `[own]` has words that this figure alone knows (`blush = ["key:cheek 1"]`).

A line of `[own]` may have several amounts: how far it is after each of so many equal parts of the way from 0 to 1, `"hips move.z -.02 -.1 -.3"`, so that a word is a movement and not
a place alone. And it may name the end of a limb that it stands on: `"left front paw move.y -.1"` puts that elsewhere than it stands, `turn.x` turns it, and `bends.x` is the way that its joints go out,
all in the figure's own ways, while the lines on the limb's bones say how it is folded; its end then is where it is put (`limbs.Chain`)."""

from __future__ import annotations

import re

import numpy

from palladion.rig.spring import Spring

from . import limbs
from .tape import np
from .words import FACE, HANDS, SIDED

_LINE = re.compile(r"^(?P<bone>\S.*?)\s+(?P<flip>~?)(?P<what>move|turn|scale|bends)\.(?P<axis>[xyz])\s+(?P<much>[-+.\deE]+(?:\s+[-+.\deE]+)*)$|^(?P<owner>\S.*?)\s+prop:(?P<prop>\S+)\s+(?P<value>[-+.\deE]+)$")
_CHANNEL = {"move": "location", "turn": "rotation_euler", "scale": "scale"}
_AXIS = {"x": 0, "y": 1, "z": 2}
SIDES = ("Left", "Right")


class Card:
    def __init__(self, data: dict, bones):
        self.data, self.bones = data, bones
        self.sides = dict(zip(("left", "right"), data.get("sides", ("L", "R"))))
        self.key_sides = dict(zip(("left", "right"), data.get("key_sides", data.get("sides", ("L", "R")))))
        self.face, self.own, self.courses = {}, data.get("own", {}), {}
        self.limbs = limbs.read(data.get("limbs", {}), bones, self.side)
        for name, lines in data.get("face", {}).items():
            if name in SIDED:
                for s in SIDES:
                    rows = [(self._line(x, s.lower()), "*" in x) for x in lines]
                    self.face[name + s] = [(at, axis, much if own else much / 2) for (at, axis, much), own in rows]  # what moves both sides each asks half of
            elif name in FACE:
                self.face[name] = [self._line(x, "right" if name.endswith("Right") else "left") for x in lines] if name.endswith(SIDES) and name.removesuffix("Left").removesuffix("Right") in SIDED else [r for x in lines for r in self._both(x)]
            else:
                raise KeyError(f"the card says {name!r} of the face, which is no face control")
        for name, lines in self.own.items():
            rows = [self._goes(x, s) for x in lines for s in (("left", "right") if "*" in x.rsplit(" ", 1)[0] else ("left",))]
            self.face[name] = [r for r in rows if type(r[2]) is float]
            if steps := [r for r in rows if type(r[2]) is not float]:
                self.courses[name] = Course(steps, data.get("body", {}).get("hips"))
        for shapes in data.get("shapes", {}).values():  # a shape of a feature may be a key of the figure's
            for name in {n for s in shapes.values() for n in s if n.startswith("key:")}:
                for s in ("left", "right"):
                    self.face[name.replace("*", self.key_sides[s])] = [self._line(name + " 1", s)]
        self.breath = [r for x in data.get("breath", ()) for r in self._both(x)]
        self.always = [r for x in data.get("always", ()) for r in self._both(x)]  # how it is when nothing is said, which its other words are added to
        self.body, self.eyes = dict(data.get("body", {})), dict(data.get("eyes", {}))
        #: What turns as each part of the trunk does, `[(bone, its share)]`; `body` has the last of them, which the part is.
        self.shares = {}
        for part in ("hips", "chest", "neck", "head"):
            if part in self.body:
                of = self.body[part]
                rows = self.shares[part] = [(of, 1.0)] if isinstance(of, str) else [(b, float(v)) for b, v in of]
                if part == "hips" and len(rows) > 1:
                    raise ValueError("the card's [body]: the hips are one bone, which moves all of the figure")
                for b, _ in rows:
                    if b not in bones:
                        raise KeyError(f"the card's [body] has {b!r} as its {part}: the rig has no such bone")
                self.body[part] = rows if part == "head" else rows[-1][0]
        if "bone" not in self.eyes and {"left", "right"} <= set(self.eyes) and self.eyes["left"][0] != self.eyes["right"][0]:
            self.balls = {s: self.eyes[s][0] for s in ("left", "right")}  # each eye has a bone of its own, which turns
        else:
            self.balls = {s: self.side(self.eyes["bone"], s) for s in ("left", "right")} if "bone" in self.eyes else {}
        for limb, needs in (("hand", ("arm", "forearm", "chest")), ("foot", ("leg", "shin", "hips"))):
            without = [n for n in needs if n not in self.body] if limb in self.body else []
            if without == [needs[1]] and not self._hangs_from(self.body[limb], self.body[needs[0]]):
                continue  # the rig's own control: its limb comes after it
            if without:
                raise KeyError(f"the card's [body] has a {limb} and no {' and no '.join(without)}: what carries it is needed to put it somewhere")
        self.fingers = data.get("fingers", {})
        self.hidden, self.clear, self.inside = (tuple(data.get(k, ())) for k in ("hidden", "clear", "inside"))
        self.places, self.hangs = data.get("places", {}), data.get("hangs", {})
        #: How high it stands in its own space: 0 but for one whose origin is its middle or its top. And what hangs from others of its kind and not from it.
        self.ground, self.lacks = float(data.get("ground", 0.0)), tuple(data.get("lacks", ()))
        self.swings = {n: Spring(*of.get("swings", (1.8, .28))) for n, of in self.hangs.items()}

    def _hangs_from(self, bone, top) -> bool:
        bone, top = self.side(bone, "left"), self.side(top, "left")
        while bone in self.bones and bone != top:
            bone = self.bones[bone].get("parent")
        return bone == top

    def side(self, bone: str, side: str) -> str:
        return bone.replace("*", self.sides[side])

    def _both(self, line):
        return [self._line(line, s) for s in ("left", "right")] if "*" in line.rsplit(" ", 1)[0] else [self._line(line, "left")]

    def _goes(self, line, side):
        """A line of `[own]`: `_line`, or (what it moves, axis, how far after each part of the way) of one that goes there in steps or is about a limb."""
        m = _LINE.match(line.strip())
        if m is None or m["owner"]:
            return self._line(line, side)
        much = [float(v) * (-1 if m["flip"] and side == "right" else 1) for v in m["much"].split()]
        bone, limb = self.side(m["bone"], side), m["bone"].replace("*", side)
        if bone not in self.bones and limb in self.limbs:
            if not self.limbs[limb].stands:
                raise ValueError(f"the card's line {line!r}: a word puts the ends of limbs that the figure stands on elsewhere, and {limb!r} is none: say what its bones do")
            if m["what"] == "scale":
                raise ValueError(f"the card's line {line!r}: the end of a limb has move, turn and bends")
            return (limb, m["what"]), _AXIS[m["axis"]], much
        its = next((n for n, x in self.limbs.items() if x.stands and bone in x.bones), None) if m["what"] == "turn" else None
        if bone in self.bones and m["what"] != "bends" and (len(much) > 1 or its is not None):
            return (f"{bone}|{_CHANNEL[m['what']]}" if its is None else (its, self.limbs[its].bones.index(bone))), _AXIS[m["axis"]], much
        return self._line(line, side)

    def _line(self, line, side):
        """(bone|channel, axis or None, amount)"""
        if line.startswith("key:"):
            key, much = line[4:].rsplit(" ", 1)
            key = key.strip().replace("*", self.key_sides[side])
            holds = next((n for n, b in self.bones.items() if b.get("holds_keys")), "keys")
            if key not in self.bones.get(holds, {"props": ()})["props"]:
                raise KeyError(f"the card's line {line!r}: the figure has no shape key {key!r}")
            return f"{holds}|prop:{key}", None, float(much)
        m = _LINE.match(line.strip())
        if m is None:
            raise ValueError(f"the card's line {line!r} isn't one: \"<bone> turn.x .35\"")
        if m["owner"]:
            return f"{m['owner']}|prop:{m['prop']}", None, float(m["value"])
        bone = self.side(m["bone"], side)
        if bone not in self.bones:
            raise KeyError(f"the card's line {line!r}: the rig has no bone {bone!r}")
        if m["what"] == "bends" or " " in m["much"]:
            raise ValueError(f"the card's line {line!r}: " + ("only the end of a limb of [limbs] bends some way" if m["what"] == "bends" else "only a word of [own] goes there in steps"))
        return f"{bone}|{_CHANNEL[m['what']]}", _AXIS[m["axis"]], float(m["much"]) * (-1 if m["flip"] and side == "right" else 1)


class Course:
    """How a word gets to what it says: rows `(what, axis, how far after each part of the way)`. Between those each goes smoothly, and never past one of them, so
    that a foot that stands meanwhile stands."""

    def __init__(self, rows, hips=None):
        #: The limbs that it puts elsewhere, by what it says of them.
        self.limbs: dict = {}
        by: dict = {}
        for at, axis, much in rows:
            by.setdefault(len(much), []).append((at, axis, _through(much)))
            if isinstance(at, tuple):
                self.limbs.setdefault(at[0], set()).add(at[1])
        self.rows = [(steps, [(at, axis) for at, axis, _ in its], numpy.array([c for *_, c in its]).T) for steps, its in by.items()]
        self.steps = max(by)
        #: Whether it takes the figure off its feet: then nothing else has it shift its weight on them.
        self.settles = any("move" in says for says in self.limbs.values()) or self.moves(hips)

    def moves(self, bone: str | None) -> bool:
        """Whether it brings this bone somewhere."""
        return any(at == f"{bone}|location" for _, names, _ in self.rows for at, _ in names)

    def at(self, much, n: int):
        """`[(what, axis, how far)]` with the word at `much`, a number for each of n moments."""
        way = np.clip(np.broadcast_to(much, (n,)), 0.0, 1.0)
        for steps, names, by in self.rows:
            u = np.clip(way[:, None] * steps - numpy.arange(steps)[None], 0.0, 1.0)
            rows = np.concatenate([u * u * (3 - 2 * u), u * (1 - u) * (1 - u), u * u * (u - 1)], 1) @ by
            for k, (at, axis) in enumerate(names):
                yield at, axis, rows[:, k]


def _through(much) -> numpy.ndarray:
    """What each part of the way adds, how fast it begins and how fast it ends: slopes that never go past a value (Fritsch and Carlson's)."""
    d = numpy.diff([0.0, *much])
    m = numpy.array([d[0], *(0.0 if a * b <= 0 else 2 * a * b / (a + b) for a, b in zip(d, d[1:])), d[-1]])
    return numpy.concatenate([d, m[:-1], m[1:]])


def add(said: dict, rows, much, n: int) -> None:
    """What rows of the card come to for a word at `much`, on top of what is said."""
    if np.ndim(much) == 0 and much == 0:
        return
    for at, axis, by in rows:
        v = said.get(at)
        if axis is None:
            said[at] = (0.0 if v is None else v) + by * much
            continue
        if v is None:
            v = said[at] = np.full((n, 3), 1.0 if at.endswith("|scale") else 0.0)
        v[:, axis] += by * much


__all__ = ["Card", "Course", "HANDS", "add"]
