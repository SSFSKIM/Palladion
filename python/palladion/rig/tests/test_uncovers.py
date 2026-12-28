"""What lies behind something in one view of a head and before it in the next is uncovered by the edge that hid it."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.ir.schema_fb import PathVerb as V
from palladion.rig.light import covered
from palladion.rig.uncovers import Drawn, uncovered

from .test_meets import ring
from .test_turnaround import view
from .test_views import lies

SKIN, BROWN = "#eab38a", "#5a3020"
BOX, SIZE = (-2.0, -2.0, 2.0, 2.6), (460, 400)
OF = 100.0 ** 2  # pixels to a unit


def on(path) -> np.ndarray:
    around = lies(path)
    return covered([([V.MoveTo, *[V.LineTo] * (len(around) - 1)], around)], BOX, SIZE) > .5


def two(what: str, which=(0, 1)) -> tuple:
    """A head from two sides, or one of them alone, of which the first has a part behind the head or the hair and the second before that. With the part and with what hides it, of each view."""
    views, parts, hides = [], [], []
    for yaw in [(0, .7)[k] for k in which]:
        f = view(yaw)
        f.remove(*f._skin)
        face = ring((0, 0), 1, 1.3, fill_color=SKIN)
        cap = ring((0, .6), 1.15, 1.0, fill_color=BROWN)
        part = {"ear": lambda: ring((-.95, -.1), .2, .32, fill_color=SKIN), "knot": lambda: ring((-.1, 1.65), .45, .42, fill_color=BROWN),
                "all of it": lambda: ring((-.6, -.1), .2, .32, fill_color=SKIN)}[what]()
        hair = dict(over=1.3, loose=P.Spring(2.4, .3))
        if what == "knot":
            f.add(face)
            f.add(*((part, cap) if not yaw else (cap, part)), **hair)
            hides.append(cap)
        else:
            f.add(*((part, face) if not yaw else (face, part)))
            hides.append(face)
        views.append(f)
        parts.append(part)
    return P.Head(*views, mirrored=False) if len(views) > 1 else views[0], parts, hides


@pytest.mark.parametrize("pose", [{}, {"nod": .25}, {"nod": -.2, "tilt": .15}])
@pytest.mark.parametrize("what", ["ear", "knot", "all of it"])
def test_a_part_that_comes_before_what_hid_it_is_uncovered_by_the_edge_of_that(what, pose) -> None:
    h, (behind, before), (hides, _) = two(what)
    (at, *_), = h._met
    h.set(turn=at, **pose)._settle()
    seen, whole = on(behind) & ~on(hides), on(before)
    assert (seen ^ whole).sum() / OF < (.03 if pose else .002)  # of a part of .2 to .6
    areas = []
    for turn in np.linspace(at, .7, 7):
        h.set(turn=turn)._settle()
        areas.append(on(before).sum() / OF)
    assert np.all(np.diff(areas) > -.004) and max(np.diff(areas)) < .5 * (areas[-1] - areas[0]) and areas[-1] - areas[0] > .1
    h.set(turn=.7, nod=0, tilt=0)._settle()
    drawn, = two(what, (1,))[1]
    assert np.allclose(lies(before), lies(drawn), atol=1e-6)  # and seen from its own side it is as it was drawn


CIRCLE = np.array([V.MoveTo, *[V.CubicTo] * 8])


def round_(x: float, y: float, r: float, covers: bool = True, line: float = 0.0, what=None) -> Drawn:
    a = np.linspace(0, 2 * np.pi, 9)
    p, by = np.c_[np.cos(a), np.sin(a)], 4 / 3 * np.tan(np.pi / 16) * np.c_[-np.sin(a), np.cos(a)]
    rows = [p[0], *(q for k in range(8) for q in (p[k] + by[k], p[k + 1] - by[k + 1], p[k + 1]))]
    return Drawn(CIRCLE, np.array(rows) * r + (x, y), covers, line, what)


def area(verbs, points) -> np.ndarray:
    return covered([(verbs, points)], (-2, -2, 2, 2), (400, 400)) > .5


def test_what_is_folded_is_what_the_edge_hid() -> None:
    mine, head = round_(0, 0, 1, what="ear"), round_(1.5, 0, 1.2, what="head")
    by = uncovered(mine, [], [head])
    left = area(CIRCLE, mine.points) & ~area(CIRCLE, head.points)
    assert (area(CIRCLE, mine.points + by) ^ left).sum() / OF < .02
    # A lock that lies over it in both, a little farther on in the one, only has another shape.
    assert uncovered(mine, [round_(1.4, 0, 1.2, what="hair")], [round_(1.3, 0, 1.2, what="hair")]) is None
    # What hides no more of it than its line is wide is left as it is.
    thin = round_(2.12, 0, 1.2, what="head")
    assert uncovered(mine._replace(line=.1), [], [thin]) is None and uncovered(mine._replace(line=.04), [], [thin]) is not None
    # Nor does it matter what lies over it in both.
    band = round_(0, 1.5, 1.0, what="hair")
    by = uncovered(mine, [band], [band, head])
    assert (((area(CIRCLE, mine.points + by) ^ left) & ~area(CIRCLE, band.points)).sum() / OF) < .02


def test_what_goes_across_it_has_no_edge_that_it_comes_out_from() -> None:
    lock = round_(0, 0, .3, what="lock")
    assert uncovered(round_(0, 0, 1, what="ear"), [], [lock._replace(points=lock.points * (6, 1))]) is None


def test_a_line_is_drawn_as_far_as_it_is_seen() -> None:
    line = Drawn(np.array([V.MoveTo, V.CubicTo, V.CubicTo]), np.c_[np.linspace(-1, 1, 7), np.zeros(7)], False, .02, "strand")
    by = uncovered(line, [], [round_(1.2, 0, 1.0, what="cap")])
    assert np.allclose(line.points + by, np.c_[np.linspace(-1, .2, 7), np.zeros(7)], atol=.02)
