"""Where Python says a solid ends, against the box the engine finds of what it draws."""

import numpy as np
import pytest

import palladion as P
from palladion import expr as X

from .test_turning import LAST, film, pld_ir  # noqa: F401

SOLIDS = {
    "sphere": lambda: P.Sphere(radius=0.8), "box": lambda: P.Box(1, 2, 3), "bevel": lambda: P.Box(1, 2, 3, bevel=0.2),
    "cylinder": lambda: P.Cylinder(0.5, 2, direction=(1, 0, 1)), "cone": lambda: P.Cone(0.7, 1.4), "torus": lambda: P.Torus(1, 0.3),
    "arrow": lambda: P.Arrow3D((0, 0, 0), (1, 2, 1)), "extrusion": lambda: P.Extrusion(P.Triangle(), 0.5),
    "revolution": lambda: P.SolidOfRevolution([(1, 0), (1.5, 0.5), (1, 1), (1, 0)]),
    "curve": lambda: P.Curve3D([(0, 0, 0), (1, 0, 1), (1, 2, 0)], thickness=0.1),
    "formula": lambda: P.Curve3D(lambda t: (X.cos(t), X.sin(t), t / 3), t_range=(0, 4), thickness=0.1),
    "axes": lambda: P.ThreeDAxes((0, 3), (0, 2), (0, 1), 3, 2, 1),
}


@pytest.mark.parametrize("name", SOLIDS)
def test_the_engine_finds_the_same_ends(name, film):  # noqa: F811
    held = P.Group(P.Sphere(radius=0.2).shift((3, 0, 0)), SOLIDS[name]())
    held[1].rotate(0.7, axis=(1, 2, 0.5)).scale(1.2)
    held.rotate(-1.1, axis=(0, 1, 1)).shift((0.3, -0.4, 0.5))
    ways = [np.array(d, float) for d in ((1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, -1, 0), (0, 0, 1), (0, 0, -1), (0, 0, 0))]
    marks = [P.Dot(key=f"mark{i}").move_to(held[1].live.get_critical_point(d)) for i, d in enumerate(ways)]
    f = film(held, *marks)()
    for i, d in enumerate(ways):
        there, here = f.world(f"mark{i}", 0)[1], np.array(held[1].get_critical_point(d), float)
        k = np.abs(d) > 0 if d.any() else np.ones(3, bool)
        np.testing.assert_allclose(there[k], here[k], atol=1e-4, err_msg=str(d))


def test_a_play_a_live_read_and_an_updater_agree_on_up(film):  # noqa: F811
    box = P.Box(1, 2, 3)
    label = P.Square(1, key="label").always.match_height(box)
    dot = P.Dot(key="dot").move_to((box.live.height, box.live.depth, 0))
    mark = P.Dot(key="mark").add_updater(lambda m: m.move_to((box.get_height(), box.depth, 0)))
    f = film(box, label, dot, mark)(box.animate.stretch_to_fit_height(6))
    for frame, high in ((3, 3), (3 + LAST // 2, 4.5), (3 + LAST, 6)):
        for key in ("dot", "mark"):
            assert f.world(key, frame)[1] == pytest.approx((high, 2, 0))
        assert f.world("label", frame)[0][1, 1] == pytest.approx(high)
