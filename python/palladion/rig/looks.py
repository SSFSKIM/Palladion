"""When a look happens: the eyes go in two or three frames, the lids with them, the head later and longer while the eyes turn back in it,
and on a large turn the lids fall. As numbers of the time alone, for drawn and solid heads; nothing here draws or keeps anything.

`t` may be a number, an array of numpy or an expression."""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np

_D = math.pi / 180


def smooth(u):
    u = np.minimum(np.maximum(u, 0.0), 1.0)
    return u * u * (3 - 2 * u)


def lands(u):
    """Leaves briskly and arrives softly, as a head does: half of the way after a third of the time."""
    u = np.minimum(np.maximum(u, 0.0), 1.0)
    v = 1 - (1 - u) * (1 - u)
    return v * v * (3 - 2 * v)


@dataclass(frozen=True)
class Look:
    """One look: the eyes are on the thing at `at`, seconds. `turn`: by what angle the gaze goes, in radians; `head`: by what angle the head; `trunk`: by what angle
    the trunk has to come where that is more, since it was left behind before."""

    at: float
    turn: float
    head: float = 0.0
    blinks: bool = True
    trunk: float = 0.0

    @property
    def dart(self) -> float:
        """How long the eyes take: some 25 thousandths of a second and 2 more a degree."""
        return min(max(.025 + .0022 * self.turn / _D, .04), .12)

    @property
    def begins(self) -> float:
        return self.at - self.dart

    @property
    def head_begins(self) -> float:
        """The head sets out after the eyes; on a large turn nearly with them."""
        return self.begins + .09 - .02 * float(smooth((self.turn / _D - 25) / 40))

    @property
    def head_takes(self) -> float:
        return self._takes(self.head)

    @staticmethod
    def _takes(angle) -> float:
        return min(.30 + .055 * math.sqrt(max(angle / _D, 0.0)), .95)

    @property
    def _comes(self) -> float:
        """How much of the trunk comes along for the look, 0 to 1: it does for one that is far round."""
        return float(smooth((max(self.head, self.trunk) - .3) / .4))

    @property
    def body_begins(self) -> float:
        """What of the trunk comes along sets out after the head, and takes longer."""
        return self.head_begins + .16 * self._comes * self.head_takes

    @property
    def body_takes(self) -> float:
        return (1 + .5 * self._comes) * self._takes(max(self.head, self.trunk))

    @property
    def ends(self) -> float:
        return max(self.at, self.body_begins + self.body_takes if self.head else self.at)

    @property
    def deep(self) -> float:
        """How far the lids fall: not at all under 14 degrees, wholly from 32 on."""
        return float(smooth((self.turn / _D - 14) / 18)) if self.blinks else 0.0

    def eyes(self, t):
        """The share of the way that the eyes have gone."""
        return smooth((t - self.begins) / self.dart)

    def heads(self, t):
        """The share of its way that the head has gone."""
        return lands((t - self.head_begins) / self.head_takes)

    def bodies(self, t):
        """The share of its way that the trunk has gone."""
        return lands((t - self.body_begins) / self.body_takes)

    def lids(self, t):
        """How far the lids are down by it."""
        return self.deep * blink(t, self.begins + .5 * self.dart + .02) if self.deep else 0.0 * t


def blink(t, at, close: float = .075, shut: float = .035, opens: float = .17):
    """The lids of one blink that is down at `at`: they fall fast, stay a moment and come up slower."""
    return smooth((t - at + close) / close) * (1 - lands((t - at - shut) / opens))


def blinks(seed: int, seconds: float, much: float = 1.0, but=(), apart: float = .8) -> list[float]:
    """When somebody blinks by themselves: every three to five seconds, never evenly. None within `apart` seconds of the
    moments `but`, where something else has the lids."""
    rng, out = np.random.default_rng(seed), []
    t = float(rng.uniform(.9, 2.6))
    while t < seconds and much > 0:
        if all(abs(t - b) > apart for b in but):
            out.append(t)
        t += float(rng.gamma(5.0, .72)) / max(much, .05) + .6
    return out


def sway(t, seed: int, slow: float = 1.0):
    """A value that wanders between -1 and 1 and never comes round to the same: a held head, a hand in the air."""
    rng = np.random.default_rng(seed)
    out = 0.0
    for f, a in ((.17, .42), (.31, .30), (.53, .18), (.97, .10)):
        out = out + a * np.sin(2 * math.pi * (f * slow * float(rng.uniform(.85, 1.15)) * t + float(rng.uniform(0, 1))))
    return out


def breath(t, seed: int, every: float = 3.9):
    """The chest from 0 to 1: in, faster than out, and a rest before the next."""
    rng = np.random.default_rng(seed)
    p = 2 * math.pi * (t / every + float(rng.uniform(0, 1))) + .35 * sway(t, seed + 1)
    return .5 - .5 * np.cos(p + .45 * np.sin(p))


#: What gives way when somebody is startled, and when: from how many seconds after the noise until when it goes, how long it stays so, and when it has come back.
STARTLED = {"neck": (.04, .13, .34, .95), "trunk": (.07, .20, .40, 1.15), "hands": (.09, .25, .50, 1.35)}


#: What greets whom the eyes come to, as `STARTLED` says it, after they are there: the brows go up and are down again within a second, lids and chin with them; what warms about eyes and mouth comes last and stays longest.
GREETS = {"brows": (.06, .22, .36, .95), "lids": (.05, .20, .30, .80), "head": (.08, .34, .44, 1.20), "warm": (.16, .60, 1.10, 2.40)}


def happens(t, at, parts) -> dict:
    """How far each of `parts` goes with something that happens at `at`, a table as `STARTLED` is one."""
    return {part: smooth((t - at - goes) / (there - goes)) * (1 - lands((t - at - stays) / (back - stays))) for part, (goes, there, stays, back) in parts.items()}


def startled(t, at) -> dict:
    """How far each part of `STARTLED` has given way to a noise at `at`: the neck first, the hands last, and all of it before the eyes know where to look."""
    return happens(t, at, STARTLED)


#: When the lids are down by it, in seconds after the noise: before anything else has moved.
STARTLED_LIDS = .10
