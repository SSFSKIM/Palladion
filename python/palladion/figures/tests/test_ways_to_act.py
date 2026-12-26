"""An act of a solid figure in all the ways that an act comes to be: what `rig/tests/test_ways_to_act.py` asks of drawn figures, asked of one with bones."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig.tests.test_figure import values
from palladion.rig.tests.test_ways_to_act import WAYS, in_a_timeline, where_played

from .test_stage import file  # noqa: F401  (a fixture)

PARTS = ("head", "right hand", "chest")


class Case:
    """Two poses of it, a hand on a point of the scene and a look at a thing, and where its parts are on each frame."""

    def __init__(self, file):  # noqa: F811
        self.s = P.Scene(fps=24)
        self.it = P.Figure(file, alive=0, loose=False)  # an arm that swings on after its last pose is another matter
        dot = P.Sphere(radius=.02).move_to((.6, -1.2, 1.5))
        self.a = {"right hand": {"at": (-.2, -.3, 1.3), "with": "wrist"}, "gaze": {"at": dot, "head": .6, "blink": False}, "chest": {"nod": .1}}
        self.b = {"right hand": {"at": "right side"}, "gaze": {"at": (-1, -2, 1.2), "head": .6, "blink": False}, "chest": {"nod": 0}}
        self.s.add(self.it, dot)
        for n in PARTS:
            self.it[n]

    def film(self, tmp, pld_ir) -> np.ndarray:  # noqa: F811
        return np.array([np.concatenate([[float.fromhex(v) for v in r["at " + n]["properties"]["translation"]] for n in PARTS]) for r in values(self.s, tmp, pld_ir)])


@pytest.mark.parametrize("way", [pytest.param(w, marks=pytest.mark.xfail(reason="an act of a timeline written as one keeps some mm of how the act before it leaned", strict=True)) if w is in_a_timeline else w
                                 for w in WAYS], ids=lambda w: w.__name__)
def test_the_last_frame_is_the_last_pose(way, file, pld_ir, tmp_path) -> None:  # noqa: F811
    c = Case(file)
    where_played(c, lambda p: P.Act(c.it, {.5: p}))
    (to := tmp_path / "ends").mkdir()
    ends = c.film(to, pld_ir)
    c = Case(file)
    way(c, lambda p: P.Act(c.it, {.5: p}))
    (to := tmp_path / "way").mkdir()
    film = c.film(to, pld_ir)
    assert np.allclose(film[-1], ends[-1], atol=1e-5) and np.ptp(film, axis=0).max() > .2


def test_an_act_timed_by_other_things_ends_on_its_last_pose(file, pld_ir, tmp_path) -> None:  # noqa: F811
    c = Case(file)
    where_played(c, lambda p: P.Act(c.it, {.5: p}))
    (to := tmp_path / "ends").mkdir()
    ends = c.film(to, pld_ir)
    for i, (near, apart) in enumerate(((.1, "one"), (1.5, "one"), (.1, "two"))):
        c, a, b = Case(file), P.Wait(.3), P.Wait(.3 + near)
        c.s.play(a, b, P.Act(c.it, {a.end: c.a, (a.end + near if apart == "one" else b.end): c.b}))
        (to := tmp_path / str(i)).mkdir()
        assert np.allclose(c.film(to, pld_ir)[-1], ends[-1], atol=1e-5), (near, apart)
