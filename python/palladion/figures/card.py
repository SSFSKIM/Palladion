"""A figure's card: which of its rig's own controls stand for each word, and by how much. A text (`<name>.card.toml`) that is written once
for a figure and that no author after that needs to know.

A control's line is `"<bone> <channel>.<axis> <amount>"`: `"MSTR-Jaw turn.x .35"` turns that bone by .35 where the word is 1. `*` in a bone's
name stands for the side, and `~` before the channel turns the sign over on the right one. Channels: move, turn (radians), scale (what is added to
1), prop:<name>, and `key:<shape> <amount>` for a shape key."""

from __future__ import annotations

import re
import tomllib
from pathlib import Path

import numpy as np

from .words import FACE, HANDS, SIDED

_LINE = re.compile(r"^(?P<bone>\S+)\s+(?P<flip>~?)(?P<what>move|turn|scale)\.(?P<axis>[xyz])\s+(?P<much>[-+.\deE]+)$|^(?P<owner>\S+)\s+prop:(?P<prop>\S+)\s+(?P<value>[-+.\deE]+)$")
_CHANNEL = {"move": "location", "turn": "rotation_euler", "scale": "scale"}
_AXIS = {"x": 0, "y": 1, "z": 2}
SIDES = ("Left", "Right")


class Card:
    def __init__(self, data: dict, bones):
        self.data, self.bones = data, bones
        self.sides = dict(zip(("left", "right"), data.get("sides", ("L", "R"))))
        self.face = {}
        for name, lines in data.get("face", {}).items():
            if name in SIDED:
                for s in SIDES:
                    self.face[name + s] = [self._line(x, s.lower()) for x in lines]
            elif name in FACE:
                self.face[name] = [r for x in lines for r in self._both(x)]
            else:
                raise KeyError(f"the card says {name!r} of the face, which is no face control")
        self.breath = [r for x in data.get("breath", ()) for r in self._both(x)]
        self.always = {self._line(x, "left")[0]: self._line(x, "left")[2] for x in data.get("always", ())}
        self.body, self.eyes = data.get("body", {}), data.get("eyes", {})
        self.fingers = data.get("fingers", {})
        self.hidden = tuple(data.get("hidden", ()))
        self.places = data.get("places", {})

    @classmethod
    def read(cls, path, bones):
        return cls(tomllib.loads(Path(path).read_text()), bones)

    def side(self, bone: str, side: str) -> str:
        return bone.replace("*", self.sides[side])

    def _both(self, line):
        return [self._line(line, s) for s in ("left", "right")] if "*" in line.split()[0] else [self._line(line, "left")]

    def _line(self, line, side):
        """(bone|channel, axis or None, amount)"""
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
