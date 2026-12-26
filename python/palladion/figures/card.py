"""A figure's card: which of its rig's own controls stand for each word, and by how much. A text (`<name>.card.toml`) that is written once
for a figure and that no author after that needs to know.

A control's line is `"<bone> <channel>.<axis> <amount>"`: `"MSTR-Jaw turn.x .35"` turns that bone by .35 where the word is 1. `*` in a bone's
name stands for the side, and `~` before the channel turns the sign over on the right one. Channels: move, turn (radians), scale (what is added to
1), prop:<name>, and `key:<shape> <amount>` for a shape key; there `*` is the side as the keys' names say it (`key_sides`). What names no side
moves both, and each side asks half of it. A word may be said for each side by itself (`eyeBlinkLeft`), and `[own]` has words that this figure alone knows (`blush = ["key:cheek 1"]`)."""

from __future__ import annotations

import re
import tomllib
from pathlib import Path

from palladion.rig.spring import Spring

from . import limbs
from .tape import np
from .words import FACE, HANDS, SIDED

_LINE = re.compile(r"^(?P<bone>\S.*?)\s+(?P<flip>~?)(?P<what>move|turn|scale)\.(?P<axis>[xyz])\s+(?P<much>[-+.\deE]+)$|^(?P<owner>\S.*?)\s+prop:(?P<prop>\S+)\s+(?P<value>[-+.\deE]+)$")
_CHANNEL = {"move": "location", "turn": "rotation_euler", "scale": "scale"}
_AXIS = {"x": 0, "y": 1, "z": 2}
SIDES = ("Left", "Right")


class Card:
    def __init__(self, data: dict, bones):
        self.data, self.bones = data, bones
        self.sides = dict(zip(("left", "right"), data.get("sides", ("L", "R"))))
        self.key_sides = dict(zip(("left", "right"), data.get("key_sides", data.get("sides", ("L", "R")))))
        self.face, self.own = {}, data.get("own", {})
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
            self.face[name] = [r for x in lines for r in self._both(x)]
        for shapes in data.get("shapes", {}).values():  # a shape of a feature may be a key of the figure's
            for name in {n for s in shapes.values() for n in s if n.startswith("key:")}:
                for s in ("left", "right"):
                    self.face[name.replace("*", self.key_sides[s])] = [self._line(name + " 1", s)]
        self.breath = [r for x in data.get("breath", ()) for r in self._both(x)]
        self.always = {self._line(x, "left")[0]: self._line(x, "left")[2] for x in data.get("always", ())}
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
        self.fingers, self.limbs = data.get("fingers", {}), limbs.read(data.get("limbs", {}), bones, self.side)
        self.hidden, self.clear, self.inside = (tuple(data.get(k, ())) for k in ("hidden", "clear", "inside"))
        self.places, self.hangs = data.get("places", {}), data.get("hangs", {})
        #: How high it stands in its own space: 0 but for one whose origin is its middle or its top. And what hangs from others of its kind and not from it.
        self.ground, self.lacks = float(data.get("ground", 0.0)), tuple(data.get("lacks", ()))
        self.swings = {n: Spring(*of.get("swings", (1.8, .28))) for n, of in self.hangs.items()}

    @classmethod
    def read(cls, path, bones):
        return cls(tomllib.loads(Path(path).read_text()), bones)

    def _hangs_from(self, bone, top) -> bool:
        bone, top = self.side(bone, "left"), self.side(top, "left")
        while bone in self.bones and bone != top:
            bone = self.bones[bone].get("parent")
        return bone == top

    def side(self, bone: str, side: str) -> str:
        return bone.replace("*", self.sides[side])

    def _both(self, line):
        return [self._line(line, s) for s in ("left", "right")] if "*" in line.rsplit(" ", 1)[0] else [self._line(line, "left")]

    def _line(self, line, side):
        """(bone|channel, axis or None, amount)"""
        if line.startswith("key:"):
            key, much = line[4:].rsplit(" ", 1)
            key = key.strip().replace("*", self.key_sides[side])
            if key not in self.bones.get("keys", {"props": ()})["props"]:
                raise KeyError(f"the card's line {line!r}: the figure has no shape key {key!r}")
            return f"keys|prop:{key}", None, float(much)
        m = _LINE.match(line.strip())
        if m is None:
            raise ValueError(f"the card's line {line!r} isn't one: \"<bone> turn.x .35\"")
        if m["owner"]:
            return f"{m['owner']}|prop:{m['prop']}", None, float(m["value"])
        bone = self.side(m["bone"], side)
        if bone not in self.bones:
            raise KeyError(f"the card's line {line!r}: the rig has no bone {bone!r}")
        return f"{bone}|{_CHANNEL[m['what']]}", _AXIS[m["axis"]], float(m["much"]) * (-1 if m["flip"] and side == "right" else 1)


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


__all__ = ["Card", "HANDS", "add"]
