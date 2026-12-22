"""`P.Readout`: words and numbers on one line that stands still while the numbers change.

A number that follows a value is as wide as the digits it shows, so a line that holds one and is
centred on what it draws moves with every digit. A readout keeps for each number the room of the
widest value its `value_range` allows and is that room itself: what is placed by it, and what it is
placed by, is a box that no value changes."""

from __future__ import annotations

import numpy as np

from palladion.core import Group as _CoreGroup
from palladion.expr import Expr
from palladion.mobject.frame import frame_of
from palladion.mobject.handle import Mobject, is_view
from palladion.mobject.membership import owner_of
from palladion.mobject.owner import Owner
from palladion.mobject.typeset import Typeset
from palladion.mobject.values import fold
from palladion.tex.numbers import DecimalNumber
from palladion.text import Text
from palladion.text.text import EM_PER_FONT_SIZE
from palladion.theme.colors import WHITE
from palladion.theme.constants import DL, UR

from .fitting import _scene_scale

SPACE, TOUCH = .28, .07  # of an em: between two parts, and where the words written end without a space
MIDDLE = .34             # of an em above the baseline: where a drawing among the words has its middle


class Readout(Owner):
    """Words and numbers on one line, on one baseline, that stands still while the numbers change.

        angle = P.DecimalNumber(theta.value, num_decimal_places=0, value_range=(0, 180), font_size=36)
        line = P.Readout("angle ", angle, "°, of ", P.Integer(180, font_size=36), "°")
        line.next_to(plot, P.DOWN)         # or page.area("note").place(line)
        line.always.next_to(dot, P.UP)     # moves with the dot, and does not shake

    The parts are words, given as strings; numbers (`P.DecimalNumber`, `P.Integer`); and any other
    text, equation or drawing. The words are written as in one sentence: where a string begins or
    ends with a space there is a space, and where it does not, the parts touch.

    A number that follows a value states how far it goes, `value_range=(low, high)`: the line keeps
    the room of its widest value and is placed by that room. A number keeps its left edge, and what
    comes after it moves only where the count of its digits changes. `readout[0]`, `readout[1]`, ... are the parts, each
    animated by itself; to change a value animate the tracker it reads.

    The strings are as large as the first number, equation or text given with them, or of
    `font_size`; they take `color`, `font`, `weight` and `slant` as `P.Text` does."""

    _VECTOR = True
    KEEPS_ROOM = True  # its box is the room its numbers are kept, whatever they show

    def __init__(self, *parts, font_size: float | None = None, color=WHITE, key: str | None = None, **text) -> None:
        if not parts:
            raise ValueError('P.Readout needs its parts: P.Readout("speed ", P.DecimalNumber(v.value, value_range=(0, 9)))')
        for p in parts:
            _check(p)
        size = font_size or next((_size_beside(p) for p in parts if isinstance(p, Typeset)), 48)
        written = [p if isinstance(p, Mobject) or not p.strip() else
                   Text(p.strip(), font_size=size, color=color, **text) for p in parts]
        lines = [_Line(m) for m in written if isinstance(m, Mobject)]
        em = max(line.em for line in lines) or size * EM_PER_FONT_SIZE
        right, boxes = None, []
        for k, line in _with_lines(parts, lines):
            if right is not None:
                right += (SPACE if _spaced(parts, last, k) else TOUCH) * em
            boxes.append(line.put(0. if right is None else right, em))
            right, last = boxes[-1][2], k
        a = np.array(boxes)
        x0, y0, x1, y1 = a[:, 0].min(), a[:, 1].min(), a[:, 2].max(), a[:, 3].max()
        middle = np.array([(x0 + x1) / 2, (y0 + y1) / 2, 0.])
        members = [line.mob for line in lines]
        lacks = 0.
        for line in lines:  # what comes after a number of fewer digits than it has room for closes up to it
            line.mob.shift((lacks - middle[0], -middle[1], 0.))
            lacks = lacks if line.lacks is None else lacks + line.lacks
        self._room = [float(v) for v in (x0 - middle[0], y0 - middle[1], x1 - middle[0], y1 - middle[1])]
        super().__init__(_CoreGroup(key=key, type_name="Readout"), *members)

    # Its box is read through these three alike (`plot.regions.MovingRegion` has the contract): the
    # room's corners, where its node is drawn.
    def _point_groups(self, anchors: bool) -> list:
        x0, y0, x1, y1 = self._room
        corners = np.array([[x0, y0, 0.], [x1, y0, 0.], [x1, y1, 0.], [x0, y1, 0.]])
        return frame_of(self).map_groups([(corners, (None, None, None))])

    def _placed_local_groups(self, anchors: bool) -> list:
        return self._point_groups(anchors)

    def _base_box(self, which: str):
        (at, moving), = self._point_groups(which == "anchor")
        by = np.array([_at_start(v) for v in moving])
        return (at.min(axis=0) + by).tolist(), (at.max(axis=0) + by).tolist()


def _at_start(v) -> float:
    from palladion.plot.regions import at_base

    try:
        return 0. if v is None else float(at_base(v, "Readout"))
    except (NotImplementedError, ValueError):  # what it is placed by is read as the frame is drawn
        return 0.


def _size_beside(p) -> float:
    """The font size of words as large as `p`: digits of the text's font stand higher than an
    equation's of the same em."""
    em = p.node.style.font_size * (_scene_scale(p) or 1.)
    return (em if isinstance(p, Text) else .9 * em) / EM_PER_FONT_SIZE


def _with_lines(parts, lines):
    """The parts that draw something (a string of spaces does not), each with its index and line."""
    it = iter(lines)
    for k, p in enumerate(parts):
        if isinstance(p, Mobject) or p.strip():
            yield k, next(it)


def _spaced(parts, last: int, k: int) -> bool:
    """Whether there is a space between two parts, by the strings that meet there."""
    before, after = parts[last], parts[k]
    if k - last > 1 or not isinstance(before, str) and not isinstance(after, str):
        return True  # a string of spaces is between them, or none says
    return (isinstance(before, str) and before[-1:].isspace()) or (isinstance(after, str) and after[:1].isspace())


def _check(p) -> None:
    if isinstance(p, str):
        return
    if isinstance(p, Expr) or not isinstance(p, Mobject):
        raise TypeError(f"P.Readout: {'a value that changes' if isinstance(p, Expr) else repr(p)} is not a part of a line: "
                        "words are strings, and a number is P.DecimalNumber(value, value_range=(low, high)) or "
                        "P.Integer(...)")
    if is_view(p) or owner_of(p) is not None:
        raise ValueError(f"P.Readout: {p!r} already has its place in something else: give the line one of its own")
    if _follows(p) and p.value_range is None:
        raise ValueError("P.Readout: a number that changes says how far it goes, so that what follows it can stand "
                         "still: P.DecimalNumber(value, value_range=(low, high))")


def _follows(p) -> bool:
    return isinstance(p, DecimalNumber) and p.value_tracker is not None


class _Line:
    """One part where it was made: its room (left, bottom, right, top) and its baseline's height."""

    def __init__(self, mob):
        self.mob, self.em, self.base, self.lacks = mob, 0., None, None  # `lacks`: its width now less its room's
        if isinstance(mob, Typeset):
            scale = _scene_scale(mob)
            if scale is None:
                raise ValueError(f"P.Readout: {mob!r} is turned or stretched: turn the readout, not a part of it")
            self.em = mob.node.style.font_size * scale
        if _follows(mob):
            room, now = mob._keep_room()
            room, self.lacks = scale * np.array(room), scale * (now - room[2])
            x, self.base = self._drawn(0.)
            self.room = room + [x, self.base, x, self.base]
        else:
            self.room = np.array([*mob.get_corner(DL)[:2], *mob.get_corner(UR)[:2]], dtype=float)
            if isinstance(mob, Typeset):
                self.base = self._drawn(mob._digits_bottom() if isinstance(mob, DecimalNumber) else 0.)[1]

    def _drawn(self, y: float) -> tuple[float, float]:
        """Where a point on the left of the part's own coordinates is, in the scene."""
        (at, moving), = self.mob._typeset_frame().map_groups([(np.array([[0., y, 0.]]), (None, None, None))])
        return tuple(float(fold(at[0, k] if moving[k] is None else at[0, k] + moving[k])) for k in (0, 1))

    def put(self, x: float, em: float) -> np.ndarray:
        """Its left edge at `x` and its baseline at 0; the room it takes there."""
        base = (self.room[1] + self.room[3]) / 2 - MIDDLE * em if self.base is None else self.base
        by = np.array([x - self.room[0], -base])
        self.mob.shift(np.array([*by, 0.]))
        return self.room + [*by, *by]


__all__ = ["Readout"]
