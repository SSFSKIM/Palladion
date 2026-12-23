"""The tick placement differential (C3 V7): number lines and axes built by the placement
of this tree and by the placement before it (Manim's, kept here as a reference copy) are
the same bit for bit: every member's points, and the scene's wire.

The reference is `_reference()`: `add_ticks` and `_tick` as they were (a tick turned
about its centre and moved to its point, the line's angle and each point read per tick).
The cases cover ranges and tick counts, tips, elongated ticks, logarithmic axes,
lines and axes turned, shifted and scaled before ticks or numbers are added, numbers at
construction and after, and random configurations.
"""

from __future__ import annotations

import contextlib
import random

import numpy as np
import pytest

from palladion.geometry.line import Line
from palladion.mobject import RecordedBoxes, VGroup, using_measure_provider
from palladion.mobject.vmobject import VMobject
from palladion.plot import Axes, LogBase, NumberLine, UnitInterval
from palladion.plot import number_line
from palladion.theme.constants import DOWN, UP
from palladion.timeline import Scene

BOXES = RecordedBoxes(default=(-0.3, -0.35, 0.3, 0.35))


# The placement before this change, as it was ----------------------------------------------
# Compiled under the library's file name: the wire records the author's line (the first
# frame outside the library, `expr.call_site`), which must be the case's own either way.
_REFERENCE = """
def add_ticks(self) -> None:
    made = []
    elongated_tick_size = self.tick_size * self.longer_tick_multiple
    elongated_tick_offsets = np.array(self.numbers_with_elongated_ticks) - self.x_min
    for x in self.get_tick_range():
        size = self.tick_size
        if np.any(np.isclose(x - self.x_min, elongated_tick_offsets)):
            size = elongated_tick_size
        made.append(self._tick(x, size, self._part_key("tick")))
    ticks = VGroup(*made)
    self.add(ticks)
    self.ticks = ticks


def _tick(self, x, size, key, angle=None):
    if size is None:
        size = self.tick_size
    result = Line(size * DOWN, size * UP, key=key)
    result.rotate(self.get_angle())
    result.move_to(self.number_to_point(x))
    result.match_style(self)
    return result


def _tick_at_ends(self, x, size, key, angle=None):  # the form ruled out
    size = self.tick_size if size is None else size
    a = self.get_angle()
    p = self.number_to_point(x)
    u = np.array([-np.sin(a), np.cos(a), 0.0])
    return Line(p - size * u, p + size * u, key=key).match_style(self)

"""
_OLD = {"np": np, "VGroup": VGroup, "Line": Line, "DOWN": DOWN, "UP": UP}
exec(compile(_REFERENCE, number_line.__file__, "exec"), _OLD)


@contextlib.contextmanager
def _reference():
    saved = NumberLine.add_ticks, NumberLine._tick
    NumberLine.add_ticks, NumberLine._tick = _OLD["add_ticks"], _OLD["_tick"]
    try:
        yield
    finally:
        NumberLine.add_ticks, NumberLine._tick = saved


# Comparison -------------------------------------------------------------------------------
def _fingerprint(mob) -> tuple:
    """Every path member's points as bytes, in family order, and the wire of a scene
    holding `mob`."""
    pts = [m.points.tobytes() if isinstance(m, VMobject) else type(m).__name__ for m in mob.get_family()]
    s = Scene()
    s.add(mob)
    return pts, s.to_wire()


def _both(build):
    """The fingerprints of `build()` by the reference placement and by this tree's, each
    built from the same line (the wire records where the author's code made a part)."""
    out = []
    with using_measure_provider(BOXES):
        for reference in (True, False):
            with _reference() if reference else contextlib.nullcontext():
                out.append(_fingerprint(build()))
    return out


def _same(build) -> None:
    old, new = _both(build)
    assert len(old[0]) == len(new[0])
    bad = [i for i, (a, b) in enumerate(zip(old[0], new[0], strict=True)) if a != b]
    assert not bad, f"{len(bad)} members differ, first at {bad[0]}"
    assert old[1] == new[1], "the wire differs"


# Cases ------------------------------------------------------------------------------------
def _moved_line(op):
    def build():
        line = NumberLine(x_range=[-4, 6, 0.5], length=9.3, include_tip=True)
        op(line)
        line.add_ticks()  # ticks made on the moved line: a turned tick, a moved point
        line.add(VGroup(line.get_tick(1.25), line.get_tick(-3, 0.3)))
        return line
    return build


NUMBER_LINES = {
    "default": lambda: NumberLine(),
    "0..10": lambda: NumberLine(x_range=[0, 10, 1]),
    "0..1000 length 12": lambda: NumberLine(x_range=[0, 1000, 1], length=12),
    "-3.3..17.1 by 0.7": lambda: NumberLine(x_range=[-3.3, 17.1, 0.7], length=9.1),
    "negative range": lambda: NumberLine(x_range=[-9, -2, 0.5], unit_size=0.6),
    "tip": lambda: NumberLine(x_range=[0, 10, 1], include_tip=True),
    "tip, elongated, large ticks": lambda: NumberLine(
        x_range=[-5, 3, 0.5], include_tip=True, unit_size=0.37, tick_size=0.6, tip_width=1.0,
        numbers_with_elongated_ticks=[-5, 0, 3], longer_tick_multiple=3),
    "exclude origin tick": lambda: NumberLine(x_range=[-6, 6, 1], exclude_origin_tick=True),
    "rotation 90": lambda: NumberLine(x_range=[-4, 4, 1], rotation=np.pi / 2),
    "rotation 0.7 with tip": lambda: NumberLine(x_range=[0, 8, 0.5], rotation=0.7, include_tip=True),
    "rotation -2.1": lambda: NumberLine(x_range=[-2, 12, 1], rotation=-2.1, length=7),
    "rotation -0.0": lambda: NumberLine(x_range=[0, 5, 1], rotation=-0.0),
    "logarithmic": lambda: NumberLine(x_range=[0, 4, 1], scaling=LogBase()),
    "logarithmic fractional": lambda: NumberLine(x_range=[-1, 3, 0.25], scaling=LogBase(base=2), length=10),
    "numbers at construction": lambda: NumberLine(x_range=[-3, 3, 1], include_numbers=True),
    "numbers after": lambda: NumberLine(x_range=[-3, 5, 1], include_tip=True).add_numbers(),
    "no ticks": lambda: NumberLine(x_range=[0, 5, 1], include_ticks=False),
    "unit interval": lambda: UnitInterval(),
    "turned after build": _moved_line(lambda m: m.rotate(0.7)),
    "turned a half turn": _moved_line(lambda m: m.rotate(np.pi)),
    "shifted after build": _moved_line(lambda m: m.shift(np.array([0.3, -1.7, 0.0]))),
    "scaled after build": _moved_line(lambda m: m.scale(1.37)),
    "all three": _moved_line(lambda m: m.scale(0.8).rotate(-1.1).shift(np.array([-2.0, 0.4, 0.0]))),
}


def _axes_then(op):
    def build():
        a = Axes(x_range=(-3, 9, 1), y_range=(-2, 5, 0.5))
        op(a)
        return a
    return build


AXES = {
    "default": lambda: Axes(),
    "0..2000": lambda: Axes(x_range=(0, 2000, 1)),
    "asymmetric": lambda: Axes(x_range=(2, 11, 1), y_range=(-7, -1, 0.5), x_length=9, y_length=5),
    "no tips": lambda: Axes(x_range=(-5, 5, 1), y_range=(-3, 3, 1), tips=False),
    "logarithmic y": lambda: Axes(x_range=(0, 10, 1), y_range=(-2, 6, 1), y_axis_config={"scaling": LogBase()}),
    "numbers at construction": lambda: Axes(x_range=(-4, 4, 1), y_range=(-2, 3, 1),
                                            axis_config={"include_numbers": True}),
    "coordinates after": _axes_then(lambda a: a.add_coordinates()),
    "turned, then ticks": _axes_then(lambda a: (a.rotate(0.4), a.x_axis.add_ticks())),
    "shifted and scaled, then numbers": _axes_then(
        lambda a: (a.shift(np.array([1.0, -0.5, 0.0])), a.scale(0.7), a.y_axis.add_numbers())),
}


@pytest.mark.parametrize("name", NUMBER_LINES)
def test_a_number_line_is_placed_as_before(name: str) -> None:
    _same(NUMBER_LINES[name])


@pytest.mark.parametrize("name", AXES)
def test_axes_are_placed_as_before(name: str) -> None:
    _same(AXES[name])


def _random_line(rng: random.Random):
    lo = rng.choice([0, -1, -7, -3.3, 0.5, 2, -100, 1e-3, -0.37])
    hi = lo + rng.choice([1, 2.5, 10, 14, 7.7, 33, 0.3])
    kw = dict(x_range=[lo, hi, (hi - lo) / rng.choice([3, 5, 7, 10, 13])], include_tip=rng.random() < 0.6,
              tick_size=rng.choice([0.1, 0.13, 0.3, 0.6, 1.3]), tip_width=rng.choice([0.35, 0.6, 1.0, 1.7]),
              tip_height=rng.choice([0.35, 0.5, 0.9]), numbers_with_elongated_ticks=[lo, hi],
              longer_tick_multiple=rng.choice([2, 3]), rotation=rng.choice([0, 0, 0, np.pi / 2, 0.3, -1.9]))
    if rng.random() < 0.5:
        kw["length"] = rng.choice([12, 9.1, 7.3, 3.33, 15.7])
    else:
        kw["unit_size"] = rng.choice([1, 0.37, 1.9, 0.11])
    return kw


@pytest.mark.parametrize("seed", range(4))
def test_random_number_lines_are_placed_as_before(seed: int) -> None:
    rng = random.Random(seed)
    for _ in range(25):
        kw = _random_line(rng)
        _same(lambda kw=kw: NumberLine(**kw))


@pytest.mark.parametrize("seed", range(2))
def test_random_axes_are_placed_as_before(seed: int) -> None:
    rng = random.Random(100 + seed)
    for _ in range(8):
        lo, hi = sorted(rng.sample([-9, -4, -1, 0, 1, 3, 7, 12], 2))
        ylo, yhi = sorted(rng.sample([-5, -2, 0, 2, 4, 6], 2))
        kw = dict(x_range=(lo, hi, rng.choice([0.5, 1])), y_range=(ylo, yhi, 1), tips=rng.random() < 0.5,
                  x_length=rng.choice([12, 7.5, None]), y_length=rng.choice([6, 4.2, None]))
        _same(lambda kw=kw: Axes(**kw))


# The comparison has teeth ----------------------------
def test_the_differential_sees_a_tick_built_at_its_final_ends() -> None:
    """The form the decision ruled out (a tick made directly at its ends) moves points by
    about 1e-15 on a turned line: the comparison above must see that."""
    def build():
        line = NumberLine(x_range=[0, 50, 1], length=12, include_ticks=False)
        line.rotate(0.7)
        line.add_ticks()
        return line

    @contextlib.contextmanager
    def directly():
        saved = NumberLine._tick
        NumberLine._tick = _OLD["_tick_at_ends"]
        try:
            yield
        finally:
            NumberLine._tick = saved

    out = []
    with using_measure_provider(BOXES):
        for placement in (_reference, directly):
            with placement():
                out.append(_fingerprint(build()))
    old, new = out
    assert old[0] != new[0] and old[1] != new[1]


def test_a_tick_is_placed_without_reading_its_centre(monkeypatch) -> None:
    """The ticks of a line are turned about the origin and shifted: no `move_to`, and the
    line's angle read once."""
    from palladion.mobject.placement import Placement

    calls = {"move_to": 0, "get_angle": 0}
    move_to, get_angle = Placement.move_to, NumberLine.get_angle

    def counted_move_to(self, *a, **k):
        calls["move_to"] += 1
        return move_to(self, *a, **k)

    def counted_angle(self):
        calls["get_angle"] += 1
        return get_angle(self)

    # Undone by monkeypatch: the class has no `get_angle` of its own, so putting the read one back would leave it one.
    monkeypatch.setattr(Placement, "move_to", counted_move_to)
    monkeypatch.setattr(NumberLine, "get_angle", counted_angle)
    NumberLine(x_range=[0, 40, 1], rotation=0.3)
    assert calls == {"move_to": 0, "get_angle": 1}
