"""Four legs: feet that stay where they are put, legs that carry both ends of the body, from standing to standing."""

from __future__ import annotations

import math

import numpy as np
import pytest

from palladion.rig.paces import GALLOP, PACES, TROT, Going, Legs, Paces, mix
from palladion.rig.skeleton import Skeleton
from palladion.rig.walk import Limbs

DOG = {"hips": (0, 1.42), "loin": (.62, 1.5), "chest": (1.25, 1.42), "neck": (1.62, 1.72), "head": (1.95, 2.12), "hip": (0, 1.28), "knee": (.16, .84), "hock": (-.2, .44),
       "hind paw": (-.08, .06), "shoulder": (1.38, 1.3), "elbow": (1.18, .86), "wrist": (1.27, .36), "fore paw": (1.38, .06)}
CHAINS = {"back": "hips loin chest neck head", "hindleg": ["hips", "hip", "knee", "hock", "hind paw"], "foreleg": ["chest", "shoulder", "elbow", "wrist", "fore paw"]}
PAW = {"left hindleg": "left hind paw", "right hindleg": "right hind paw", "left foreleg": "left fore paw", "right foreleg": "right fore paw"}


def dog(way: float = 1.0, size: float = 1.0) -> Skeleton:
    return Skeleton({n: (way * size * x, size * y) for n, (x, y) in DOG.items()}, CHAINS, sides=("hindleg", "foreleg"), profile="right" if way > 0 else "left")


def going(by=9.0, gait="usual", of=None, **how) -> Going:
    return Going(Legs.of_figure(of or dog()), by, gait, **how)


def paws(g: Going, q) -> dict:
    p = g.of.placed(g.moves(q, m=np), np)
    return {f: (p[j].x, p[j].y) for f, j in PAW.items()}


def test_a_figure_of_four_legs_is_known_by_them() -> None:
    legs = Legs.of_figure(dog())
    assert legs.pairs == (("left hindleg", "right hindleg"), ("left foreleg", "right foreleg")) and legs.back == "back"
    assert legs.trunk == ["loin", "chest"] and legs.after == ["neck", "head"]
    two = Skeleton({"hips": (0, .92), "chest": (0, 1.3), "shoulder": (.01, 1.4), "elbow": (0, 1.1), "hand": (0, .87), "hip": (.01, .9), "knee": (.02, .5), "foot": (0, .09)},
                   {"body": "hips chest", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot"}, sides=("arm", "leg"), profile="right")
    assert Legs.of_figure(two) is None and Limbs(two).legs


@pytest.mark.parametrize("name", PACES)
@pytest.mark.parametrize("by", [12.0, -4.0, .5])
@pytest.mark.parametrize("way", [1.0, -1.0])
def test_a_paw_on_the_ground_stays_there_and_no_leg_is_pulled_out(name: str, by: float, way: float) -> None:
    s = dog(way)
    g = going(by, name, s)
    q = np.arange(0, g.end, 1 / 48)
    at = [paws(g, k) for k in q]
    for f, j in PAW.items():
        xy = np.array([a[f] for a in at]) - [s.rest[j][0], s.rest[j][1]]
        rows = g.rows(q)
        flat = np.abs(rows[f"{f} turn"]) < 1e-6
        down = flat & (np.abs(xy[:, 1]) < 1e-3)
        both = down[1:] & down[:-1]
        assert both.sum() > 20 and np.abs(np.diff(xy[:, 0]))[both].max() < 2e-3, (name, f)
        assert xy[:, 1].min() > -.012 * g.leg, (name, f)
    last = g.of.placed(g.moves(g.end, m=np), np)
    for j, (x, y) in s.rest.items():
        assert np.allclose((last[j].x, last[j].y, last[j].turn), (x + by, y, 0), atol=1e-6), j
    first = g.of.placed(g.moves(0.0, m=np), np)
    assert all(np.allclose((p.x, p.y, p.turn), (*s.rest[j], 0), atol=1e-6) for j, p in first.items())


@pytest.mark.parametrize("name", PACES)
@pytest.mark.parametrize("by", [14.0, -3.0, 1.0])
def test_nothing_jumps_and_the_body_stays_up(name: str, by: float) -> None:
    if by < 0 and PACES[name].down < .4:
        return  # nothing gallops backwards
    g = going(by, name)
    q = np.linspace(0, g.end, round(g.end * 960) + 1)
    rows = g.rows(q)
    for what, v in rows.items():
        assert np.abs(np.diff(v)).max() < (.05 if what in ("slack", "still") or what.endswith("turn") else .025), what
    assert rows["y"].min() > -.34 * g.leg and np.abs(rows["pitch"]).max() < .5, (rows["y"].min() / g.leg, np.abs(rows["pitch"]).max())


def test_when_each_foot_is_down_is_the_gait() -> None:
    def on(name):
        g = going(14.0, name)
        q = np.linspace(g.parts[0].round / 2, g.parts[0].round / 2 + 1, 400, endpoint=False)
        rows = {f: g.parts[0]._foot(f, q)[4] == 0 for f in g.feet}
        return np.array([rows[f] for f in PAW])  # hind left, hind right, fore left, fore right

    walk, trot, gallop = on("walk"), on("trot"), on("gallop")
    assert walk.sum(0).min() >= 2  # never fewer than two
    assert (trot[0] == trot[3]).mean() > .97 and (trot[1] == trot[2]).mean() > .97  # across from one another
    assert (trot.sum(0) == 0).any() and (gallop.sum(0) == 0).mean() > .1  # there are moments with none
    assert (gallop[0] & gallop[1]).any() and not (gallop[:2].any(0) & gallop[2:].any(0)).mean() > .2  # hind feet together, then the fore feet


def test_a_gallop_rounds_the_back_and_stretches_it() -> None:
    g = going(30.0, "gallop")
    rows = g.rows(np.linspace(3, 5, 400))
    assert rows["arch"].max() > .3 and rows["arch"].min() < -.3
    assert np.ptp(going(30.0, "trot").rows(np.linspace(3, 5, 400))["arch"]) < 1e-9


def test_one_way_of_going_goes_on_from_another() -> None:
    g = going(5.0, "walk").then(12.0, "gallop").then(-2.0, "sneaky")
    a, b = g.stops[1], g.stops[2]
    for q, x in ((a, 5.0), (b, 17.0), (g.end, 15.0)):
        p = g.of.placed(g.moves(q, m=np), np)
        assert all(np.allclose((p[j].x, p[j].y), (g.of.rest[j][0] + x, g.of.rest[j][1]), atol=1e-5) for j in g.of.rest), q


def test_it_goes_over_from_a_walk_into_a_gallop_without_a_stop() -> None:
    g = going(40.0, ["walk", "trot", "gallop"])
    q = np.linspace(0, g.end, round(g.end * 480) + 1)
    rows, t = g.rows(q), g.parts[0].seconds(q)
    v = np.diff(rows["x"]) / np.diff(t) / g.leg
    at = lambda share: v[int(share * len(v))]  # noqa: E731
    assert .8 < at(.2) / (PACES["walk"].stride * PACES["walk"].pace) < 1.2 and .8 < at(.75) / (GALLOP.stride * GALLOP.pace) < 1.2
    assert at(.2) < .5 * at(.5) < .7 * at(.75)
    at = [paws(g, k) for k in q[::20]]
    for f, j in PAW.items():
        xy = np.array([a[f] for a in at]) - g.of.rest[j]
        down = (np.abs(rows[f"{f} turn"][::20]) < 1e-6) & (np.abs(xy[:, 1]) < 1e-3)
        both = down[1:] & down[:-1]
        assert np.abs(np.diff(xy[:, 0]))[both].max() < 2e-3, f
    assert rows["y"].min() > -.2 * g.leg
    for what, x in rows.items():
        assert np.abs(np.diff(x)).max() < .1, what


def test_up_a_slope_each_end_of_the_body_is_over_its_feet() -> None:
    ground = lambda x: .25 * np.clip(x - 3, 0, 4)  # noqa: E731
    g = going(9.0, "trot", ground=ground)
    q = np.arange(0, g.end, 1 / 48)
    for f, j in PAW.items():
        x0, y0 = g.of.rest[j]
        at = np.array([paws(g, k)[f] for k in q])
        assert (at[:, 1] - y0 - (ground(at[:, 0]) - ground(x0))).min() > -.05, f
    end = g.of.placed(g.moves(g.end, m=np), np)
    assert np.allclose(end["hips"].y - g.of.rest["hips"][1], 1.0, atol=.05)
    middle = g.rows(np.array([g.parts[0].round / 2]))
    assert .1 < middle["pitch"][0] < .4  # it leans with the slope


def test_any_size_and_either_way_round() -> None:
    q = np.linspace(0, 5, 97)
    a, b, m = going(12.0, "canter").rows(q), going(24.0, "canter", dog(size=2)).rows(q), going(-12.0, "canter", dog(-1)).rows(q)
    for n in a:
        length = n in ("x", "y") or n.endswith((" x", " y", " slide"))
        assert np.allclose(b[n], (2 if length else 1) * a[n], atol=1e-6), n
        turned = n in ("x", "pitch", "arch", "neck", "head") or n.endswith((" x", " slide", " turn"))
        assert np.allclose(m[n], (-1 if turned else 1) * a[n], atol=1e-6), n


def test_whatever_the_way_no_paw_is_dragged_and_none_turns_at_once() -> None:
    from itertools import product

    names = ("walk", "sneaky", "tired", "trot", "canter", "gallop", "bound")
    for by, how in product((.9, 2.22, 4.19, 7.3), [*((n,) for n in names), *product(names, names)]):
        g = going(by, list(how))
        w, q = g.parts[0], np.linspace(0, g.end, round(g.end * 200) + 1)
        rows = g.rows(q)
        for f in g.feet:
            assert np.abs(np.diff(rows[f"{f} turn"])).max() < .17, (by, how, f)
            hip, _, ankle, _ = g.legs_of[f]
            _, _, _, _, air = w._foot(f, q)
            across = g.of.rest[ankle][0] + rows[f"{f} x"] - g.of.rest[hip][0] - rows["x"] - rows[f"{f} slide"]
            assert np.abs(across[air == 0]).max() < 1.0 * g.long[f], (by, how, f)


def test_a_walk_to_where_it_stands_is_none_and_each_begins_with_the_foot_it_names() -> None:
    assert going(4.0).then(0.0).parts[1].closed < 1.5 and not any(going(0.0).parts[0].swings.values())
    g = going(4.0, first="right foreleg").then(4.0, first="left foreleg").then(4.0)
    begins = [min(p.swings, key=lambda f: p.swings[f][0].off) for p in g.parts]
    assert begins[:2] == ["right foreleg", "left foreleg"] and g.first is None
    with pytest.raises(ValueError, match="a foot that begins"):
        g.then(1.0, first="right leg")


def test_ways_of_going_mix_and_a_mistake_is_named() -> None:
    half = mix(PACES["walk"], TROT, .5)
    assert half.stride == pytest.approx((PACES["walk"].stride + TROT.stride) / 2) and half.fore == pytest.approx((.375, .875))  # the short way round
    g = going(9.0, half)
    assert math.isfinite(g.rows(np.linspace(0, g.end, 50))["y"].sum())
    assert GALLOP.pushed(1.3).arch == pytest.approx(1.3 * GALLOP.arch)
    with pytest.raises(ValueError, match="too long for these legs"):
        going(9.0, Paces(stride=6.0))
    with pytest.raises(ValueError, match="a foot that begins"):
        going(9.0, first="middle")
