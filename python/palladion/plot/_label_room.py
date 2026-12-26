"""Keeps the numbers of bars (`Bars.get_bar_labels`) clear of the axes the bars stand on.

A number goes over the end of its bar, and near the axes that is where a line, a tick or a number
of an axis may be drawn. Past the axis the bars stand on it goes outward, and beside anything else
sideways, off a taller bar next to its own too where that takes no more than half a bar. One that
finds no such place is refused as the scene is built, where it shows both (`Bars._settle_later`).

A number that follows a value makes the same two moves at each instant, against the axis its bars
stand on and the line and ticks of the other: `follow`. Nothing is added to one that cannot reach
them. Axes that stand on a slant are left alone, as is what follows a value itself."""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np

from palladion import expr as X
from palladion.mobject.membership import looking
from palladion.mobject.plain_reads import placing
from palladion.theme.constants import DL, UR

from ._fit import TOUCH
from ._values import contains_expr
from .regions import at_base

BESIDE = .06   # the room left between a number and a line it is moved off
STRUCK = .02   # a number nearer than this to a line reads as struck by it
HIDDEN = .05   # and one this far over a bar of its own colour has lost a sign or a digit
PAST = .2      # how much further than half its width a number may go off the axis beside it


@dataclass(eq=False)
class Part:
    """What a number may meet: its box (left, bottom, right, top), how near is too near, the room
    left to it, what is said of the number there, and what draws it."""

    box: np.ndarray
    near: float
    room: float
    says: str = ""
    mob: object = None


def box_of(mob) -> np.ndarray | None:
    """Where an object is drawn, None where that follows a value or cannot be told."""
    try:
        with looking():
            corners = [*mob.get_corner(DL)[:2], *mob.get_corner(UR)[:2]]
    except (NotImplementedError, ValueError):
        return None
    return None if contains_expr(corners) else np.array(corners, dtype=float)


def parts_of(axes) -> tuple[list[Part], list[Part]]:
    """What is drawn of the x axis and of the y axis: the line, the ticks, numbers and labels, and
    the name."""
    out = []
    for axis, name, called in ((axes.x_axis, "x_name", "x"), (axes.y_axis, "y_name", "y")):
        found: list[Part] = []
        out.append(found)
        if not any(m is axis for m in axes.submobjects):
            continue
        ends = np.array([axis.get_start()[:2], axis.get_end()[:2]], dtype=object)
        if contains_expr(ends):
            continue
        ends = ends.astype(float)
        found.append(Part(np.concatenate([ends.min(0), ends.max(0)]), STRUCK, BESIDE, f"struck by the {called} axis", axis))
        ticks = getattr(axis, "ticks", None)
        shown = [(m, sub is ticks) for sub in axis.submobjects for m in (sub.submobjects or [sub])]
        shown += [(m, False) for m in (getattr(axes, name, None),) if any(m is s for s in axes.submobjects)]
        for mob, line in shown:
            box = box_of(mob)
            if box is not None:
                found.append(Part(box, STRUCK, BESIDE, f"struck by a tick of the {called} axis", mob) if line else
                             Part(box, TOUCH, TOUCH, f"over what is written on the {called} axis", mob))
    return out[0], out[1]


class Room:
    """The room about the bars of one plot. `along` is 0 for a plot that stands and 1 for one on its
    side, `sign` 1 where its positive bars go up or right, and `base` where the bars start. What is
    drawn of the axis they stand on is `ground`, or `across` where it lies elsewhere, and `side` what
    is drawn of the other."""

    def __init__(self, axes, up, base):
        self.along, self.sign = (0 if up[1] else 1), 1. if up.sum() > 0 else -1.
        ground, other = parts_of(axes)
        self.base = float(base[1 - self.along])
        # A number goes past the axis its bar stands on, and never past one that lies elsewhere.
        on_it = bool(ground) and abs(ground[0].box[1 - self.along] - self.base) < 1e-6
        self.ground, self.across, self.side = (ground, [], other) if on_it else ([], ground, other)

    def _turned(self, box, sign: float) -> tuple:
        """A box as (from, to) along the plot and (from, to) away from the line the bars stand on."""
        k, a, b = self.along, *sorted(sign * (box[i] - self.base) for i in (1 - self.along, 3 - self.along))
        return box[k], box[k + 2], a, b

    @staticmethod
    def _meets(box, part, near: float) -> bool:
        return all(box[i] < part[i + 1] + near - 1e-9 and part[i] < box[i + 1] + near - 1e-9 for i in (0, 2))

    def place(self, label, down: bool, bars, labels, half: float) -> Part | None:
        """Moves a number clear of the axes, and of the other `bars` (`Part`s) and the boxes of the
        other numbers where it can. Gives what still strikes it, or a bar of its own colour that
        hides some of it. `half` is half the width of its bar."""
        box = box_of(label)
        if box is None:
            return None
        sign = -self.sign if down else self.sign
        s0, s1, h0, h1 = self._turned(box, sign)
        start = h0
        ground = [(self._turned(p.box, sign), p) for p in self.ground]
        for part, p in sorted(ground, key=lambda g: g[0][3]):  # outward, past one after the other
            if self._meets((s0, s1, h0, h1), part, p.near):
                h0, h1 = part[3] + p.room, h1 - h0 + part[3] + p.room
        side = [(self._turned(p.box, sign), p) for p in self.side]
        hard = side + [(self._turned(p.box, sign), p) for p in self.across]
        beside = [(self._turned(p.box, sign), p) for p in bars]
        others = [(self._turned(b, sign), Part(b, TOUCH, TOUCH)) for b in labels]

        def clear(by: float, parts) -> bool:
            return not any(self._meets((s0 + by, s1 + by, h0, h1), part, p.near) for part, p in parts)

        by, every = 0., hard + beside + others
        if not clear(0., every):
            # Further than half its bar only off the axis beside it, which may go through the bar.
            most = half if clear(0., side) else max(half, (s1 - s0) / 2 + PAST)
            tries = sorted((to for part, p in every for to in (part[0] - p.room - s1, part[1] + p.room - s0)
                            if abs(to) <= most), key=abs)
            by = next((to for to in tries if clear(to, every)), 0.)
            if not by and not clear(0., hard):
                by = next((to for to in tries if clear(to, hard)), 0.)
        if by or h0 != start:
            move = np.zeros(3)
            move[self.along], move[1 - self.along] = by, sign * (h0 - start)
            label.shift(move)
        now = s0 + by, s1 + by, h0, h1
        return next((p for part, p in hard if self._meets(now, part, 0.)), None) or next(
            (p for part, p in beside if self._meets(now, part, -HIDDEN) and p.mob.get_color() == label.get_color()), None)

    def follow(self, label, v, baseline: float, top, buff: float) -> None:
        """Adds to the place of a number that follows the value `v` what keeps it clear at each
        instant. `top` is the end of its bar."""
        from palladion.layout.columns import _growth

        k, across = self.along, 1 - self.along
        try:
            with placing(label):
                low, high = at_base([label.get_corner(DL)[k], label.get_corner(UR)[k]], "get_bar_labels")
        except (NotImplementedError, ValueError):
            return
        middle, width = (low + high) / 2, high - low + _growth(label, k)
        move = [0., 0., 0.]
        for sign, below in ((self.sign, False), (-self.sign, True)):
            under = [self._turned(p.box, sign) for p in self.ground]
            reach = [b[3] + p.room for b, p in zip(under, self.ground)
                     if b[0] < middle + width / 2 + p.near and middle - width / 2 < b[1] + p.near and b[3] + p.near > buff]
            if reach:
                off = X.maximum(0., max(reach) - buff - sign * (top[across] - self.base))
                move[across] = move[across] + sign * X.where((v < baseline) if below else (v >= baseline), off, 0.)
        strip = [p.box for p in self.side if p.near == STRUCK]  # the line and its ticks
        if strip:
            low, high = min(b[k] for b in strip), max(b[k + 2] for b in strip)
            right = middle >= (low + high) / 2 - 1e-9
            most = (high + BESIDE) - (middle - width / 2) if right else (middle + width / 2) - (low - BESIDE)
            if BESIDE - STRUCK < most <= width / 2 + PAST:
                half = _extent_now(label, k) / 2
                need = X.maximum(0., (high + BESIDE) - (middle - half) if right else (middle + half) - (low - BESIDE))
                move[k] = move[k] + (need if right else -need)
        if contains_expr(move):
            label.shift(move)


def _extent_now(label, dim: int):
    """The width of a number along x (0) or y (1) of the scene, at each instant."""
    from palladion.mobject.placement import OWN_READS_LIVE

    token = OWN_READS_LIVE.set(True)
    try:
        return label.length_over_dim(dim)
    finally:
        OWN_READS_LIVE.reset(token)
