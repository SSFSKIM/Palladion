"""Where the ground of a picture is, for whoever stands or lies on it (`palladion.ground`)."""

import math

import numpy as np
import pytest

import palladion as P
from palladion.ground import Stand


def test_a_painted_ground_is_where_it_is_drawn() -> None:
    ground = P.Ground(-2.6, horizon=(1, .9))
    assert ground.below is None and ground.drawn(3, -2.6) == pytest.approx((3, -2.6, 0))
    for x, y in ((-4, -1.1), (2, -4)):
        p = np.array(ground.drawn(x, y))
        eye = np.array((1, .9, 10))
        assert p[1] == pytest.approx(-2.6) and np.cross(p - eye, np.array((x, y, 0)) - eye) == pytest.approx(0, abs=1e-9)
    foot = ground.drawn(-2, -1.1)
    for wall in (ground.wall(-1.1), ground.wall((-2, -1.1), turn=90 * P.DEGREES), ground.wall((-2, -1.1), turn=.4)):
        assert wall.drawn(-2, -1.1) == pytest.approx(foot) and not wall.is_level
    assert ground.level(1.1).drawn(0, -1.2)[1] == pytest.approx(-1.5) and ground.level(1.1).is_level
    assert ground.level(5).drawn(0, 3)[1] == pytest.approx(2.4)  # a ceiling
    assert ground.under((0, -1.1)).z == pytest.approx(ground.drawn(0, -1.1)[2])
    assert ground.drawn(0, 2)[2] < -1e5  # past the horizon
    town = P.Ground(-2, tilt=30 * P.DEGREES)
    bulb = town.under((1, 0))
    assert bulb.foot == (1, 0) and bulb.leans == pytest.approx(math.tan(math.radians(30))) and ground.under((0, -2)).leans == 0
    assert town.drawn(1, 0) == pytest.approx((1, 0, -2 / math.tan(math.radians(30))))


def test_a_ground_in_the_world_is_said_by_its_height() -> None:
    assert P.Ground(below=1.6).below == 1.6 and P.Ground(above=3).below == -3 and P.Ground(below=1.6).level(1).below == pytest.approx(.6)
    with pytest.raises(NotImplementedError, match="is no picture"):
        P.Ground(below=1.6).wall(-1)
    with pytest.raises(NotImplementedError, match="has no place in a flat picture"):
        P.Ground(below=1.6).drawn(0, 0)
    for wrong in (dict(tilt=1), dict(eye=20), dict(above=2), dict(y=-2), dict(horizon=1, tilt=1)):
        with pytest.raises(ValueError, match="don't go together"):
            P.Ground(below=1.6, **wrong)
    for wrong, match in ((lambda: P.Ground(-2), "say one of the three"), (lambda: P.Ground(horizon=2), "say one of the three"), (lambda: P.Ground(-2, horizon=-3), "looks from above"),
                         (lambda: P.Ground(-2, horizon=1, eye=0), "before the picture"), (lambda: P.Ground(-2, tilt=2), "up to 90"), (lambda: P.Ground(below=-1), "more than 0"),
                         (lambda: P.Ground(-2, horizon=1).wall(1.5), "below the horizon"), (lambda: P.Ground(-2, horizon=1).level(3), "from its edge"), (lambda: P.Ground(below=2).level(2), "from its edge"),
                         (lambda: P.Ground(-2, tilt=90 * P.DEGREES).under((0, 0)), "straight from above")):
        with pytest.raises(ValueError, match=match):
            wrong()
    with pytest.raises(NotImplementedError, match="doesn't change yet"):
        P.Ground(P.ValueTracker(1).value, horizon=2)


def test_who_stands_on_a_painted_ground_stays_where_they_are_drawn() -> None:
    ground, shoe, body = P.Ground(-2, horizon=1), P.Dot((1, -2, 0)), P.Square()
    girl = P.VGroup(body, shoe)
    assert girl.stand_on(ground, foot=shoe) is girl and girl[0].get_center() == pytest.approx((0, 0, 0))
    stood = body.node.stood
    assert isinstance(stood, Stand) and stood.on is ground and stood.foot == (shoe,) and stood.began == ((1.0, -2.0),) and shoe.node.stood is stood
    twin = girl.copy()
    assert twin[0].node.stood.foot == (twin[1],)  # her own shoe
    assert girl.stand_on(ground.level(1), foot=((0, -1), shoe))[0].node.stood.began == ((0.0, -1.0), (1.0, -2.0))
    for wrong, error, match in ((lambda: girl.stand_on(ground, at=(3, 12)), ValueError, "has no plan"), (lambda: girl.stand_on(ground.wall(-1)), ValueError, "on a wall"),
                                (lambda: girl.stand_on(P.Square()), ValueError, "is no ground"), (lambda: girl.stand_on(3), TypeError, "stands or lies on a")):
        with pytest.raises(error, match=match):
            wrong()
