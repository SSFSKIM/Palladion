"""`P.Field`: where an array's numbers lie, what a plain read of them gives (against the engine's own reading, `pld-ir field`),
at which moment, and what is refused or warned of at the author's line."""

from __future__ import annotations

import json
import random
import subprocess
import textwrap
import warnings
from itertools import product

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion import field as F
from palladion.animation import bake
from palladion.animation.tests import golden
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.core import Scene as CoreScene
from palladion.core.fields import Axis, SampledField
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.shader.tests.test_effects import LOOK, Wire

HEIGHTS = np.add.outer(np.arange(-90., 91), 1000 * np.cos(np.radians(np.arange(-180., 180))))  # 181 rows of 360


@pytest.fixture(autouse=True)
def _no_warning():
    with warnings.catch_warnings():
        warnings.simplefilter("error", F.FieldWarning)
        yield


def refuses(*says: str, code: str = "FIELD_INVALID"):
    return pytest.raises(DiagnosticError, match="(?s)" + rf"test_field\.py:\d+: {code}.*" + ".*".join(says))


# -- where the numbers lie --------------------------------------------------------------------

def test_a_map_is_read_in_its_own_units_and_closes_on_itself():
    relief = P.Field(HEIGHTS, y=(-90, 90), x=(-180, 180), wrap="x")
    assert relief(0, 45) == 45 + 1000 and isinstance(relief(0, 45), float)
    folded = P.Field(HEIGHTS, y=(-90, 90), x=(-180, 180), wrap="x", corners=True)
    assert folded(12.25, 0) == pytest.approx(.75 * HEIGHTS[90, 192] + .25 * HEIGHTS[90, 193])
    assert folded(179.5, 0) == pytest.approx((HEIGHTS[90, 359] + HEIGHTS[90, 0]) / 2) == folded(-180.5, 0)
    assert relief(179.5, 0) == relief(-180.5, 0) == pytest.approx(1000 * np.cos(np.radians(179.5)), abs=1e-4)  # the curve that it was taken from
    assert relief(0, 500) == relief(0, 90)
    u, v = np.meshgrid(np.linspace(-300, 300, 7), np.linspace(-90, 90, 5))
    got = relief(u, v)
    assert got.shape == (5, 7) and got[2, 3] == relief(0, 0) and got[1, 2] == relief(u[1, 2], v[1, 2])
    assert np.isnan(relief(np.nan, 0))


@pytest.mark.parametrize("names", ["x", "z", "yx", "xy", "xz", "zyx", "xyz", "yzx"])
def test_the_axes_are_those_of_the_array_in_its_own_order_and_a_read_is_by_x_y_z(names):
    ends = {"x": (0, 3), "y": (10, 30), "z": (5, -5)}
    slope = {"x": 2., "y": -3., "z": .5}
    at = {n: np.linspace(*ends[n], 4 + k) for k, n in enumerate("xyz")}
    grids = np.meshgrid(*(at[n] for n in names), indexing="ij")
    given = sum(slope[n] * g for n, g in zip(names, grids))
    f = P.Field(given, **{n: ends[n] for n in names})
    place = {"x": 1.3, "y": 17.7, "z": -.9}
    assert f(*(place[n] for n in "xyz" if n in names)) == pytest.approx(sum(slope[n] * place[n] for n in names))
    listed = P.Field(given, **{n: at[n] for n in names})
    assert [(a.count, a.first, a.step) for a in listed.node.axes] == [(a.count, a.first, a.step) for a in f.node.axes]


def test_places_that_are_not_even_are_followed_from_one_to_the_next():
    level = np.array([1000., 925, 850, 700, 500, 300, 250, 200, 100])
    heat = np.stack([level * 2, level + 1], axis=-1)
    f = P.Field(heat, z=level, corners=True)
    np.testing.assert_allclose(f(np.array([1000, 925, 600., 100, 5000, 0])),
                               [[2000, 1001], [1850, 926], [1200, 601], [200, 101], [2000, 1001], [200, 101]])
    clock = np.array([0., 1, 3, 7, 12])  # one round is 24: its last sample is 12 before the first
    round_ = P.Field(clock[:-1] ** 2, x=np.append(clock[:-1], 24), wrap="x", corners=True)
    np.testing.assert_allclose(round_(np.array([2., 7, 15.5, 24, 26, -8.5])), [5, 49, 24.5, 0, 5, 24.5])


def test_between_places_a_curve_has_the_slope_that_the_samples_on_both_sides_have():
    v = np.array([0., 1, 4, 9, 16])
    f = P.Field(v, x=(0, 4))
    assert [f(x) for x in (0, 1, 2, 4, -3, 9)] == [0, 1, 4, 16, 0, 16] and f(1.5) == 2.25  # what the samples are taken from
    assert f(.5) == .5 - (2 - 1) / 8 and f(3.5) == 12.5 - (7 - 6) / 8  # at an end the slope is that of the one step inside
    x = np.linspace(0, 3, 3001)
    folded = P.Field([0., 0, 1, 1], x=(0, 3), corners=True)
    assert folded(x).max() == 1 and folded(1.25) == .25
    ring = P.Field(np.sin(np.arange(12) * np.pi / 6), x=(0, 12), wrap="x")
    np.testing.assert_allclose(ring(x * 4), np.sin(x * 4 * np.pi / 6), atol=5e-3)
    assert ring(11.5) == ring(-.5) == pytest.approx(-ring(.5), abs=1e-14)
    assert P.Field([3., 5], x=(0, 1))(.25) == 3.5 and P.Field([3.], x=[0])(7) == 3  # one step is straight, one sample even
    tilted = P.Field(np.add.outer(2 * np.arange(4.), 5 * np.arange(5.)), y=(0, 3), x=(0, 4))
    assert tilted(1.3, 2.6) == pytest.approx(5 * 1.3 + 2 * 2.6)


@pytest.mark.parametrize("wrap", [None, "x"])
@pytest.mark.parametrize("way", [1, -1])
def test_a_curve_through_places_that_are_not_even_has_their_own_distances(wrap, way):
    at = way * np.array([2, 2.5, 4, 7, 7.25, 8, 8.5, 9])
    v = np.random.default_rng(5).normal(size=len(at) - (wrap is not None))
    f = P.Field(v, x=at, wrap=wrap)
    own, period = at[:len(v)], at[-1] - at[0]
    np.testing.assert_allclose(f(own), v, atol=1e-14)
    a = np.r_[own[-1] - period, own, own[0] + period] if wrap else np.r_[own[0], own, own[-1]]
    b = np.r_[v[-1], v, v[0]] if wrap else np.r_[v[0], v, v[-1]]
    step = np.diff(b) / np.where(np.diff(a), np.diff(a), 1)
    held = 3 * np.minimum(np.abs(step[1:]), np.abs(step[:-1]))
    # Beside a step that is less steep the next one counts, where the numbers turn back there.
    s = np.r_[step[-3 if wrap else 0], step, step[2 if wrap else -1]]
    s2, s1, t1, t2 = s[:-3], s[1:-2], s[2:-1], s[3:]
    held = 3 * np.minimum(np.where(s2 * t1 < 0, np.maximum(abs(s1), abs(s2)), abs(s1)), np.where(t2 * s1 < 0, np.maximum(abs(t1), abs(t2)), abs(t1)))
    slope = np.clip((b[2:] - b[:-2]) / (a[2:] - a[:-2]), -held, held)
    e = way * 1e-6
    inside = slice(None) if wrap else slice(1, -1)
    for side in (e, -e):  # as steep on the one side of a sample as on the other
        np.testing.assert_allclose((f(own + side)[inside] - v[inside]) / side, slope[inside], atol=1e-4)
    assert P.Field(own, x=own)(5.5 * way) == pytest.approx(5.5 * way)  # what is even in its places stays even
    even = P.Field(np.arange(8.) ** 2 + np.sin(np.arange(8)), x=(0, 7))
    listed = P.Field(np.arange(8.) ** 2 + np.sin(np.arange(8)), x=[0, 1, 2, 3, 4, 5, 6, 7 + 1e-4])
    np.testing.assert_allclose(listed(np.linspace(0, 7, 50)), even(np.linspace(0, 7, 50)), atol=2e-3)


def test_what_stands_still_or_jumps_in_the_numbers_does_so_between_them():
    x = np.linspace(0, 1, 401)

    def drawn(v, **kw):
        """What is read in each step from one sample to the next, and the two samples."""
        v = np.asarray(v, float)
        f = P.Field(v, x=(0, len(v) - 1), **kw)
        return [(f(k + x), *sorted(v[k:k + 2])) for k in range(len(v) - 1)]

    for v in ([0, 0, 1, 1], [0, 0, 0, 1, 1, 1], [0, 0, 1, 1, 2, 2, 3, 3], [5, 5, 5, 2, 2, 2, 5, 5, 5],
              [0, 0, 0, 1, 3, 9, 9, 9, 9, 4]):
        for got, low, high in drawn(v):
            assert low <= got.min() and got.max() <= high, v
    for v in (np.arange(7.), 3 - 2.5 * np.arange(5.)):  # an even slope is straight to its ends
        for got, low, high in drawn(v):
            np.testing.assert_allclose(np.sort(got), np.linspace(low, high, 401), atol=1e-14)
    top = max(got.max() for got, *_ in drawn([0, 0, 1, 1, 0, 0]))
    assert top == 1.125  # the one hold that is taken for a round top
    assert max(got.max() for got, *_ in drawn([0, 1, 2, 3, 0, 1, 2, 3])) < 3 + .07  # a cut between two that move: a share of their step
    steep = np.array([0., 0, 1, 1, 0, 0])
    assert P.Field(np.outer(steep, steep), y=(0, 5), x=(0, 5))(*np.meshgrid(5 * x, 5 * x)).max() == pytest.approx(1.125 ** 2)


@pytest.mark.parametrize("round_", ["", "x", "xy"])
def test_a_grid_with_its_axes_exchanged_is_the_same_surface(round_):
    rng = np.random.default_rng(3)
    v, at = rng.integers(0, 4, (3, 6, 5, 7)).astype(float), rng.uniform(-9, 15, (3, 400))
    for k in range(3):
        one = P.Field(v[k, 0], y=(0, 4), x=(0, 6), wrap=tuple(round_))
        other = P.Field(v[k, 0].T, y=(0, 6), x=(0, 4), wrap=tuple({"x": "y", "y": "x"}[n] for n in round_))
        np.testing.assert_allclose(one(at[0], at[1]), other(at[1], at[0]), atol=1e-13)
    one = P.Field(v[0], z=(0, 5), y=(0, 4), x=(0, 6), wrap=tuple(round_))
    other = P.Field(v[0].transpose(2, 0, 1), y=(0, 6), z=(0, 5), x=(0, 4), wrap=tuple({"x": "y", "y": "x"}[n] for n in round_))
    np.testing.assert_allclose(one(*at), other(at[1], at[0], at[2]), atol=1e-13)
    # One place at a time and all at once are worked out in two ways, by the samples round each and by all there are.
    assert [one(*p) for p in at.T[:60]] == one(*at[:, :60]).tolist() == one(*np.repeat(at, 60, axis=1))[:3600:60].tolist()
    nearly = P.Field(v[0], z=[0, 1, 2, 3, 4, 5 + 2e-6], y=(0, 4), x=(0, 6), wrap=tuple(round_))  # places that aren't even
    np.testing.assert_allclose(nearly(*at), one(*at), atol=1e-4)


def test_what_goes_straight_from_place_to_place_says_corners():
    at, h, k = dict(x=(0, 3)), np.array([0., 0, 1, 1]), np.array([0, 0, 1, 1])
    said = lambda *a, **kw: P.Field(*a, **at, **kw)._between  # noqa: E731
    assert said(h) == {"value": "curve"} and said(h, corners=True) == {"value": "straight"} and said(h, smooth=False) == {"value": "nearest"}
    assert said(h > 0) == {"value": "nearest"} and said(h > 0, corners=True) == {"value": "straight"}
    both = dict(h=h, k=k, tint=[P.RED] * 4)
    assert said(both, corners={"h": True}) == {"h": "straight", "k": "curve", "tint": "straight"}
    assert said(both, corners=True, smooth={"k": False}) == {"h": "straight", "k": "nearest", "tint": "straight"}  # the word for one goes first
    assert said(dict(h=h, k=k), corners={"h": True}, smooth=False) == {"h": "straight", "k": "nearest"}
    gas = P.Field.from_samples(1, dict(h=np.stack([h, h]), velocity=np.zeros((2, 4))), corners=True, **at)
    assert gas._between == {"h": "straight", "velocity": "straight"} and gas["h"](1.25, at=.5) == .25
    moves = dict(h=np.stack([h, h]), k=np.stack([k, k]), velocity=np.zeros((2, 4)))  # and the velocity goes as what it carries does
    for kw, how in ((dict(corners={"h": True, "k": True}), "straight"), (dict(corners={"h": True}), "curve"), (dict(corners={"h": True}, smooth={"k": False}), "straight"),
                    (dict(smooth=False), "curve"), (dict(corners={"velocity": True}), "straight"), (dict(corners={"h": True, "k": True, "velocity": False}), "curve")):
        assert P.Field.from_samples(1, moves, **kw, **at)._between["velocity"] == how
    f = P.Field(both, smooth={"k": False}, **at)
    assert [(c.kind, c.between) for c in f.node.columns] == [("number", "curve"), ("whole", "straight"), ("color", "straight")]
    for kw in (dict(corners=True, smooth=False), dict(corners={"value": True}, smooth={"value": False})):
        with refuses("straight from place to place, and to be the nearest place's", "Say one of the two"):
            P.Field(h, **at, **kw)
    with refuses("corners=.*True or False", r"corners=\{\"use\": True\}"):
        P.Field(h, corners="x", **at)
    with refuses("'use' is none of its columns, h and k"):
        P.Field(dict(h=h, k=k), corners={"use": True}, **at)


def test_single_precision_places_are_as_even_as_they_were_meant():
    lat = np.arange(89.875, -90, -.25, dtype=np.float32) + np.float32(.1)
    f = P.Field(np.zeros(len(lat)), y=lat)
    assert f.node.axes[0].step == pytest.approx(-.25) and f.node.axes[0].count == 720


def test_whole_numbers_are_numbers_and_what_is_a_class_is_said():
    """Heights come in whole metres, and an array's dtype says nothing of what it counts."""
    at = dict(y=(0, 1), x=(0, 1))
    for dtype in (np.int16, np.uint8, np.int64):
        assert P.Field(np.array([[0, 10], [20, 250]], dtype), **at)(.5, .5) == 70  # one step each way is straight
    assert P.Field([0, 10, 20], x=(0, 2))(.5) == 5
    use = P.Field(np.array([[3, 1], [2, 3]]), smooth=False, **at)
    assert use(.4, .6) == 2 and isinstance(use(.4, .6), int) and use(np.array([.4, .6]), .4).tolist() == [3, 1]
    assert P.Field(np.array([[.5, 1], [2, 3]]), smooth=False, **at)(.4, .4) == .5  # and measured cells as they are
    wet = np.array([[True, False], [False, True]])
    assert P.Field(wet, **at)(.4, .4) == 1 and P.Field(wet.astype(float), **at)(.5, .5) == .5
    both = P.Field(dict(height=np.array([[0, 10], [20, 30]]), use=np.array([[3, 1], [2, 3]]), wet=wet), smooth={"use": False}, **at)
    assert [both[n](.4, .6) for n in both.columns()] == [16, 2, 0]
    assert P.Field(dict(wet=wet), smooth={"wet": True}, **at)["wet"](.5, .5) == .5
    gas = P.Field.from_samples(1, dict(n=np.array([[0, 2], [4, 6]]), kind=np.array([[0, 2], [4, 6]]), velocity=np.zeros((2, 2), int)),
                               x=(0, 1), smooth={"kind": False})
    assert (gas["n"](.5, at=.5), gas["kind"](.4, at=.9)) == (3, 0)
    assert [c.kind for c in P.Field.from_samples(1, dict(n=np.zeros((2, 2), int), velocity=np.zeros((2, 2))), x=(0, 1), smooth=False).node.columns] == ["whole", "number"]
    with refuses("'use' is none of its columns, height"):
        P.Field(dict(height=np.eye(2)), smooth={"use": False}, **at)
    with refuses("smooth=.*True or False", r"smooth=\{\"use\": False\}"):
        P.Field(dict(use=np.eye(2)), smooth="use", **at)
    with refuses("colours, which are mixed"):
        P.Field(dict(tint=[[P.RED, P.BLUE]] * 2), smooth=False, **at)
    with refuses("'velocity' says how fast"):
        P.Field.from_samples(1, dict(n=np.zeros((2, 2)), velocity=np.zeros((2, 2))), x=(0, 1), smooth={"velocity": False})
    with warnings.catch_warnings(record=True) as got:
        warnings.simplefilter("always")
        P.Field(np.array([[5, 200, 9, 100, 5], [90, 3, 7, 250, 90]], np.uint8), y=(0, 1), x=(0, 360), wrap="x")
    assert "is its first again" in str(got[0].message)


def test_a_field_has_several_columns_of_numbers_vectors_colours_and_classes():
    kinds = np.array([[0, 1], [2, 3]])
    f = P.Field(dict(heat=np.eye(2), wind=np.zeros((2, 2, 3)), tint=[["#000000", P.WHITE], [P.BLACK, "#ff0000"]], kind=kinds,
                     dry=kinds > 1), y=(0, 1), x=(0, 1), smooth={"kind": False})
    assert f.columns() == ["heat", "wind", "tint", "kind", "dry"]
    assert [(c.kind, c.width) for c in f.node.columns] == [("number", 1), ("number", 3), ("color", 3), ("whole", 1), ("whole", 1)]
    assert f["heat"](.5, .5) == .5
    assert f["wind"](.5, .5).tolist() == [0, 0, 0]
    assert f["kind"](.4, .6) == 2 and isinstance(f["kind"](.4, .6), int)
    assert isinstance(f["tint"](.5, 0), P.ManimColor) and tuple(f["tint"](.5, 0)) == (.5, .5, .5)
    assert f["tint"](np.array([0, 1, .5]), 1).tolist() == [P.BLACK, P.ManimColor("#ff0000"), P.ManimColor((.5, 0., 0.))]
    assert repr(f["heat"]) and "heat" in repr(f)


def test_colours_with_an_opacity_keep_it():
    f = P.Field([P.ManimColor((1., 0., 0.), .5), P.ManimColor((1., 0., 0.), 1.)], x=(0, 1))
    assert f(.5).to_rgba().tolist() == [1, 0, 0, .75]


# -- what a plain read gives, against the engine ----------------------------------------------

def engine(exe, folder, scene, asked: list) -> list[np.ndarray]:
    """The engine's values of `asked`: (node, column's name, seconds, places by point)."""
    wire, built = folder / "s.wire", folder / "s.pldn"
    wire.write_bytes(scene.to_wire())
    subprocess.run([exe, "build", wire, "-o", built], check=True, capture_output=True)
    comp = fb.ScenePackage.GetRootAs(container.read(wire.read_bytes()).ir).Composition()
    grids = [i for i in range(comp.NodesLength()) if comp.Nodes(i).KindType() == fb.NodeKind.SampledField]
    order = {id(n): i for n, i in zip(dict.fromkeys(n for n, *_ in asked), grids, strict=True)}
    lines = [f"{order[id(n)]} {[c.name for c in n.columns].index(name)} {float(s).hex()} " + " ".join(float(v).hex() for v in p)
             for n, name, s, places in asked for p in places]
    out = subprocess.run([exe, "field", built], input="\n".join(lines) + "\n", check=True, capture_output=True, text=True).stdout
    rows = [[float.fromhex(v) for v in line.split()] for line in out.splitlines()]
    got = []
    for *_, places in asked:
        got.append(np.array(rows[:len(places)]))
        del rows[:len(places)]
    return got


def random_grid(r: random.Random, rng) -> SampledField:
    axes = [Axis(r.choice([1, 2, 3, 7]), r.uniform(-5, 5), r.choice([-1, 1]) * r.uniform(.1, 2), r.choice(["edge", "repeat", "mirror"]))
            for _ in range(r.randint(1, 3))]
    moments, flow = r.choice([1, 2, 5]), r.random() < .5
    f = SampledField(*axes, step=r.choice([29_400_000, 23_543_520, 705_600_000]), flow="flow" if flow else None)
    dtype = lambda: r.choice([np.float16, np.float32, np.float64])  # noqa: E731
    curved = lambda: r.choice(["curve", "curve", "straight"])  # noqa: E731
    for k, (kind, width) in enumerate([("number", r.randint(1, 4)), ("number", 1), ("color", 3), ("color", 4), ("light", 3), ("light", 4),
                                       ("whole", r.randint(1, 4))]):
        values = rng.uniform(0, 1, (*f.shape, width)).astype(dtype())
        if kind == "light" and width == 4:
            values[rng.random(f.shape) < .5] = 0
        f.constant(f"still {k}", (9 * values).round() if kind == "whole" else values, kind, curved() if kind == "number" else "straight")
    moved = {"a": ("number", 2), "light": ("light", 4), "whole": ("whole", 1)}
    if flow:
        moved["flow"] = ("number", len(axes))
    else:
        moved["rate"] = ("number", 2)
    for name, (kind, width) in moved.items():
        f.sampled(name, width, kind, "rate" if name == "a" and not flow else None, curved() if kind == "number" else "straight")
    for _ in range(r.randint(1, 2)):
        given = {n: rng.uniform(-3, 3, (moments, *f.shape, w)).astype(dtype()) for n, (_, w) in moved.items()}
        given["light"][..., 3] = given["light"][..., 3].clip(0)  # an alpha, 0 at half the places
        f.sample(given, count=moments)
    return f


@pytest.mark.parametrize("seed", range(8))
def test_a_read_is_the_engines_on_grids_of_every_kind(seed, pld_ir, tmp_path):  # noqa: F811
    r, rng = random.Random(seed), np.random.default_rng(seed)
    s = CoreScene(fps=10)
    s.beat(1)
    grids = [random_grid(r, rng) for _ in range(6)]
    s.add(*grids)
    asked = []
    for f in grids:
        ends = np.array([[a.first, a.first + a.step * a.count] for a in f.axes])
        places = np.concatenate([rng.uniform(ends[:, 0] - 2 * np.ptp(ends, axis=1), ends[:, 1] + 2 * np.ptp(ends, axis=1), (12, len(f.axes))),
                                 [[a.first + a.step * r.randrange(-3, a.count + 3) for a in f.axes] for _ in range(6)],
                                 [[1e300 * r.choice([-1, 1]) for _ in f.axes], [np.nan, *[0.] * (len(f.axes) - 1)]]])
        last = sum(x.count for x in f.samples) - 1
        for c in f.columns:
            for t in (0, -1, r.uniform(0, last), r.randint(0, last), last + 3, r.uniform(0, last)):
                asked.append((f, c.name, t * f.step / FLICKS_PER_SECOND, places))
    for (f, name, t, places), want in zip(asked, engine(pld_ir, tmp_path, s, asked), strict=True):
        got = f.values([c.name for c in f.columns].index(name), [places[:, a] for a in range(len(f.axes))], t)
        np.testing.assert_array_equal(got, want, err_msg=f"{name} at {t}")


@pytest.mark.parametrize("seed", [*range(6), 12])
def test_what_a_script_reads_is_what_the_film_has_there(seed, pld_ir, tmp_path):  # noqa: F811
    r, rng = random.Random(seed), np.random.default_rng(seed)
    names = r.choice(["x", "yx", "xy", "zyx", "xyz", "zx"])
    shape = [r.randint(2, 6) for _ in names]
    axes = {n: tuple(rng.uniform(-9, 9, 2)) for n in names}
    wrap = [n for n in names if r.random() < .4]
    corners = r.random() < .3
    clock = P.ValueTracker(.3)
    data = dict(heat=rng.normal(size=(5, *shape)), kind=rng.integers(0, 9, (5, *shape)))
    if r.random() < .6:
        data["velocity"] = rng.normal(size=(5, *shape, len(names)))
    with warnings.catch_warnings():
        warnings.simplefilter("ignore", F.FieldWarning)  # that 12 moments a second are few for such a velocity
        gas = P.Field.from_samples(12, data, time=r.choice([None, clock.value, X.time() * .5, .1]), wrap=wrap or None,
                                   smooth={"kind": False}, corners=corners, **axes)
    s = P.Scene(fps=8)
    s.add(P.Dot([gas.time, 0, 0]))
    places = rng.uniform(-12, 12, (6, len(names)))
    said = [{n: gas[n](*places.T) for n in data}]
    s.wait(.125)
    for _ in range(5):
        r.choice([lambda: s.play(clock.animate(run_time=.25).set_value(r.uniform(0, .5))), lambda: s.wait(.125),
                  lambda: s.play(gas.animate(run_time=.25).set(time=r.uniform(0, .5))),
                  lambda: setattr(gas, "time", r.uniform(0, .4)), lambda: clock.set_value(.2)])()
        said.append({n: gas[n](*places.T) for n in data} | {"at": s_time_of(s)})
        s.wait(.125)  # else the frame of that moment has what the next line does there
    wire = tmp_path / "f.wire"
    wire.write_bytes(s.to_wire())
    subprocess.run([pld_ir, "build", wire, "-o", tmp_path / "f.pldn"], check=True, capture_output=True)
    times = sample_times(pld_ir, tmp_path / "f.pldn")
    for row in said:
        t = times[round(row.pop("at", 0) * 8)]
        scene, grid = CoreScene(fps=8), gas.node.copy()
        grid.value = 0
        scene.beat(1)
        scene.add(grid)
        asked = [(grid, n, t, places) for n in data]
        for (_, n, *_), want in zip(asked, engine(pld_ir, tmp_path, scene, asked), strict=True):
            np.testing.assert_allclose(np.asarray(row[n]).reshape(want.shape), want, rtol=1e-12, atol=1e-12, err_msg=n)


@pytest.mark.parametrize("seed", range(10))
def test_a_read_that_goes_with_the_film_is_the_scripts_at_that_place(seed, pld_ir, tmp_path):  # noqa: F811
    """A formula over the time, on grids of one axis to three, at places even and not, still and over time; and a table's."""
    r, rng = random.Random(seed), np.random.default_rng(seed)
    s, wanted, t = P.Scene(fps=8), [], np.arange(9) / 8
    for k in range(4):
        names = r.choice(["x", "y", "yx", "xy", "zyx"]) if seed % 2 else r.choice(["x", "yx"])
        shape, wrap, axes = [r.randint(2, 7) for _ in names], [n for n in names if r.random() < .4], {}
        for n, m in zip(names, shape):
            places = np.cumsum(rng.uniform(.2, 3, m + (n in wrap))) * r.choice([-1, 1])
            axes[n] = places if r.random() < .5 and len(names) < 3 else (places[0], places[-1])
        how = r.choice([{}, {}, dict(corners=True)])
        still = P.Field(rng.normal(size=shape), wrap=wrap or None, **axes, **how)
        gas = P.Field.from_samples(3, rng.normal(size=(4, *shape)), wrap=wrap or None, **axes, **how)
        way = [(a, b) for a, b in rng.uniform(-9, 9, (len(names), 2))]
        table = X.SampledTable(.1, .8, rng.normal(size=r.randint(2, 6)), **r.choice([{}, dict(corners=True), dict(smooth=False)]))
        s.add(P.Dot([still(*(a + b * P.time() for a, b in way)), gas.live(*(a + b * P.time() for a, b in way)), X.sampled(table, P.time())], key=f"dot {k}"))
        wanted.append(np.stack([still(*(a + b * t for a, b in way)), gas(*(a + b * t for a, b in way), at=t), X.sampled_values(table, 0, t)], -1))
    s.wait(1.125)
    for got, want in zip(dots_of(pld_ir, tmp_path, s, 4), wanted):
        np.testing.assert_allclose(got[:9], want, atol=1e-11)


def s_time_of(s) -> float:
    return s._script._time()


def dots_of(exe, folder, scene, count: int) -> list[np.ndarray]:
    """Where the film has the dots whose keys are `dot 0`, `dot 1` and so on, by frame."""
    wire, built = folder / "f.wire", folder / "f.pldn"
    wire.write_bytes(scene.to_wire())
    subprocess.run([exe, "build", wire, "-o", built], check=True, capture_output=True)

    def said(command):
        return subprocess.run([exe, command, built], check=True, capture_output=True, text=True).stdout.splitlines()

    nodes, seen = json.loads(said("dump")[0])["composition"]["nodes"], [json.loads(line)["nodes"] for line in said("evaluate")]
    ids = [next(str(n["id"]) for n in nodes if f"dot {k}" in json.dumps(n.get("key", ""))) for k in range(count)]
    return [np.array([[float.fromhex(v) for v in frame[i]["properties"]["translation"]] for frame in seen]) for i in ids]


def sample_times(exe, built, kind: str = "SampledField") -> list[float]:
    """The seconds along its samples that the film's one field, or its one node of `kind`, is at, by frame."""
    def said(command):
        return subprocess.run([exe, command, built], check=True, capture_output=True, text=True).stdout.splitlines()

    nodes = json.loads(said("dump")[0])["composition"]["nodes"]
    mine = next(str(n["id"]) for n in nodes if n["kind"]["type"] == kind)
    return [float.fromhex(json.loads(line)["nodes"][mine]["properties"]["sample_time"][0]) for line in said("evaluate")]


# -- means ------------------------------------------------------------------------------------

def fine(f, a, b, at=0.) -> np.ndarray:
    """The mean of `f` from `a` to `b` by the middles of very many short pieces."""
    t = a + (b - a) * (np.arange(400_000) + .5) / 400_000
    return np.mean(f(t, at=at), axis=0)


GRIDS = {"even": dict(x=(2, 9)), "down": dict(x=(9, 2)), "round": dict(x=(2, 9), wrap="x"), "uneven": dict(x=[2, 2.5, 4, 7, 7.25, 8, 8.5, 9]),
         "uneven down": dict(x=[9, 8.5, 8, 7.25, 7, 4, 2.5, 2]), "uneven round": dict(x=[2, 2.5, 4, 7, 7.25, 8, 8.5, 8.75, 9], wrap="x")}


@pytest.mark.parametrize("corners", [False, True])
@pytest.mark.parametrize("name", GRIDS)
def test_a_mean_is_that_of_all_that_lies_between(name, corners):
    rng = np.random.default_rng(7)
    f = P.Field(rng.normal(size=8), corners=corners, **GRIDS[name])
    a, b = rng.uniform(-9, 20, (2, 12))
    a, b = np.append(a, [3, 2, 9, -5, 12, 5]), np.append(b, [3.1, 9, 2, -4, 15, 5 + 1e-13])
    got = f.mean(a, b)
    np.testing.assert_allclose(got, [fine(f, *x) for x in zip(a, b)], atol=2e-5)
    np.testing.assert_allclose(f.mean(b, a), got, atol=1e-12)
    assert [f.mean(x, y) for x, y in zip(a, b)] == got.tolist() and isinstance(f.mean(3, 4), float)
    x = np.append(rng.uniform(-9, 20, 40), [2, 9, 4, 7.25])
    np.testing.assert_allclose(f.mean(x, x), f(x), atol=1e-12)
    np.testing.assert_allclose(f.mean(x - 1e-9, x + 1e-9), f(x), atol=1e-7)  # and nothing jumps on the way there
    one = P.Field(rng.normal(size=(8, 3)), corners=corners, **GRIDS[name])
    np.testing.assert_allclose(one.mean(3, 8.2), fine(one, 3, 8.2), atol=2e-5)
    np.testing.assert_array_equal(f(x, width=.3), f.mean(x - .15, x + .15))  # the mean about a place
    np.testing.assert_allclose(f(3.5, width=[0, 1, 4]), [f(3.5), f.mean(3, 4), f.mean(1.5, 5.5)], atol=1e-12)
    assert f.columns() == ["value"] and "sum" not in repr(f)


def test_a_mean_of_many_numbers_is_as_near_as_a_doubles():
    v = np.exp(-np.random.default_rng(0).uniform(0, 30, 648_000))
    f = P.Field(v, x=(0, len(v) - 1), corners=True)
    i = np.random.default_rng(1).integers(0, len(v) - 2, 500)
    np.testing.assert_allclose(f.mean(i, i + 1), (v[i] + v[i + 1]) / 2, atol=1e-12)


def test_a_mean_follows_its_ends_and_the_moment(pld_ir, tmp_path):  # noqa: F811
    """What the film has at each frame is what the same line gives at the numbers of that frame."""
    m, ends = np.random.default_rng(3).normal(size=(4, 8)), lambda t: (3 + 9 * t, 12 - 9 * t)  # which cross on the way
    fields = [(P.Field(m[0], **given), P.Field.from_samples(4, m, **given)) for given in GRIDS.values()]
    s = P.Scene(fps=8)
    for k, (still, gas) in enumerate(fields):
        s.add(P.Dot([still.mean(*ends(P.time())), gas.live.mean(*ends(P.time())), 0], key=f"dot {2 * k}"),
              P.Dot([gas.live(5.6, width=5.2), gas.mean(4, P.time(), at=.3), 0], key=f"dot {2 * k + 1}"))
    s.wait(1)
    where = dots_of(pld_ir, tmp_path, s, 2 * len(fields))
    t = np.arange(len(where[0])) / 8
    for k, (still, gas) in enumerate(fields):
        np.testing.assert_allclose(where[2 * k][:, :2], np.c_[still.mean(*ends(t)), [gas.mean(*ends(x), at=x) for x in t]], atol=1e-12)
        np.testing.assert_allclose(where[2 * k + 1][:, :2], np.c_[[gas.mean(3, 8.2, at=x) for x in t], gas.mean(4, t, at=.3)], atol=1e-12)


def test_a_mean_goes_where_a_formula_does_and_with_a_copy(pld_ir, tmp_path):  # noqa: F811
    class Plot(P.Group):
        def __init__(self):
            super().__init__()
            self.gas = P.Field.from_samples(1, np.arange(4.)[:, None] * np.full(3, 10.), x=(0, 2), time=0)
            self.add(P.Dot([self.gas.live.mean(0, 2) / 10, 0, 0]))

    one, ax = Plot(), P.Axes(x_range=[0, 7], y_range=[-2, 2])
    other, f = one.copy(), P.Field(np.random.default_rng(0).normal(size=40), x=(0, 7))
    s = P.Scene(fps=10)
    s.add(one, other, ax.plot(lambda x: f.mean(x - .5, x + .5)))
    s.play(other.gas.animate.set(time=3))
    assert (one[0].get_x(), other[0].get_x()) == (0, 3) and other.gas.mean(0, 1) == 30
    (tmp_path / "f.wire").write_bytes(s.to_wire())
    subprocess.run([pld_ir, "build", tmp_path / "f.wire", "-o", tmp_path / "f.pldn"], check=True, capture_output=True)


def test_a_mean_first_asked_for_after_a_play_goes_with_a_copy_too():
    """The sums come to a field when they are first asked for, and a copy is made of the field as the play before left it."""
    class Plot(P.Group):
        def __init__(self):
            super().__init__()
            self.gas = P.Field.from_samples(1, dict(a=np.zeros((4, 3)), b=np.arange(4.)[:, None] * np.full(3, 10.)), x=(0, 2), time=0)
            self.add(P.Dot([self.gas.time, 1, 0]))

    one, s = Plot(), P.Scene(fps=10)
    s.add(one)
    s.play(one.gas.animate.set(time=3))
    assert one.gas["a"].mean(0, 1) == 0
    one.add(P.Dot([one.gas.live["b"].mean(0, 2) / 10, 0, 0]))
    other = one.copy()
    s.add(other)
    s.play(other.gas.animate.set(time=1))
    assert (one[1].get_x(), other[1].get_x(), other.gas["b"].mean(0, 1), other.gas["a"].mean(0, 2)) == (3, 1, 10, 0)
    assert other.gas.columns() == ["a", "b"]
    s.to_wire()


def test_what_has_no_mean_says_what_to_write():
    with refuses("along one axis, and this one has x and y", "np.meshgrid"):
        P.Field(HEIGHTS, y=(-90, 90), x=(-180, 180), wrap="x").mean(0, 1)
    with refuses("are read at the nearest place", "smooth=False"):
        P.Field([1, 2, 3], x=(0, 2), smooth=False).mean(0, 1)
    with refuses("holds colours"):
        P.Field([P.RED, P.BLUE], x=(0, 1)).mean(0, 1)
    with refuses("carried along the velocity", "np.linspace"):
        P.Field.from_samples(1, dict(n=np.zeros((2, 2)), velocity=np.zeros((2, 2))), x=(0, 1))["n"].mean(0, 1)
    with refuses("finite"):
        P.Field([1., 2], x=(0, 1)).mean(0, np.inf)
    with refuses("several columns", r"field\[.a.\]\.mean\(a, b\)"):
        P.Field(dict(a=[1., 2], b=[1., 2]), x=(0, 1)).mean(0, 1)


# -- moments ----------------------------------------------------------------------------------

def rising(**kw):
    """Four moments a second apart, a field of one number that is ten times its second."""
    return P.Field.from_samples(1, np.arange(4.)[:, None, None] * np.full((3, 2), 10.), y=(0, 2), x=(0, 1), **kw)


def test_a_moment_is_said_or_the_scripts_own():
    gas = rising()
    assert (gas(0, 0), gas(0, 0, at=1.5), gas(0, 0, at=99), gas(0, 0, at=-1)) == (0, 15, 30, 0)
    np.testing.assert_allclose(gas(0, [0, 1, 2], at=[0, .5, 1]), [0, 5, 10])
    s = P.Scene(fps=10)
    s.add(P.Dot())
    s.wait(1.5)
    assert gas(0, 0) == pytest.approx(15) and gas(0, 0, at=.5) == 5
    s.wait(9)
    assert gas(0, 0) == 30


def test_its_time_is_set_animated_and_followed_as_any_quantity_is():
    x = P.ValueTracker(.5)
    gas, slow, led = rising(time=2), rising(time=.25 * P.time()), rising()
    led.time = x.value * 2
    assert (gas(0, 0), slow(0, 0), led(0, 0)) == (20, 0, 10)
    gas.set(time=1)
    assert gas(0, 0) == 10
    s = P.Scene(fps=10)
    s.camera.add_effects(P.ShaderEffect(LOOK, "Smear", reach=.1, radius=0, heat=gas, slow=slow, led=led["value"]))
    s.add(P.Dot([gas.time, 0, 0]))
    s.play(gas.animate.set(time=3), x.animate.set_value(1))
    assert (gas(0, 0), led(0, 0)) == (30, 20) and slow(0, 0) == pytest.approx(2.5)
    gas.time = 0
    assert gas(0, 0) == 0
    s.play(P.Do(gas.set, time=2), P.Wait(1))
    assert gas(0, 0) == 20
    gas.time = x.value
    assert gas(0, 0) == 10
    s.play(x.animate.set_value(3))
    assert gas(0, 0) == 30
    s.to_wire()


def test_a_moment_that_is_not_known_at_the_line_is_refused_by_name():
    gas, rolling = rising(), rising(time=0)
    s = P.Scene(fps=10)
    s.add(P.Dot())
    s.play(P.LaggedStart(P.FadeIn(P.Dot()), P.FadeIn(P.Dot())))
    with refuses("only the build knows how long the LaggedStart", r"at=2\.5", code="PLAY_READ_UNKNOWN"):
        gas(0, 0)
    assert gas(0, 0, at=1) == 10
    s.play(rolling.animate(rate_func=lambda t: t / 2).set(time=9))
    with refuses("partway", code="PLAY_READ_UNKNOWN"):
        rolling["value"](0, 0)


def test_a_step_of_an_updater_reads_at_its_frame(pld_ir, tmp_path):  # noqa: F811
    """In the engine, where the updater traces, and in Python, where it is baked: the same film."""
    def film(update):
        gas = rising()
        tracker = P.ValueTracker(0)
        tracker.add_updater(lambda m: update(m, gas))
        s = P.Scene(fps=10)
        s.add(tracker, P.Dot([tracker.value, 0, 0], key="d"))
        s.wait(1)
        return s

    hills, still, seen = P.Field(np.arange(11.) ** 2, x=(0, 10)), rising(time=2), []

    def climb(m, gas):
        seen.append(None)
        m.set_value(m.get_value() + hills(m.get_value() + .3) / 50 + still(0, 0) / 100 + gas(0, 0, at=1.5) / 100)

    traced = golden.Evaluated(pld_ir, film(climb), tmp_path, "traced")
    s = film(climb)
    seen.clear()
    with bake.forced(s):
        bake.provide(s, bake.record(s))
        baked = golden.Evaluated(pld_ir, s, tmp_path, "baked")
    steps = [0.]
    for _ in range(11):
        steps.append(steps[-1] + hills(steps[-1] + .3) / 50 + .35)
    for ev, first in ((traced, 0), (baked, 1)):  # without a dt a baked updater has run once at frame 0, whatever it reads
        assert [ev.prop("d", "translation", k)[0] for k in range(11)] == pytest.approx(steps[first:first + 11], abs=1e-12)
    assert len(seen) >= 10
    # Its own moment, which goes by the scene's time: the engine follows it; a bake refuses it as a tracker's that does.
    follow = golden.Evaluated(pld_ir, film(lambda m, gas: m.set_value(gas(0, 0))), tmp_path, "follow")
    assert [follow.prop("d", "translation", k)[0] for k in range(1, 11)] == pytest.approx([k for k in range(1, 11)], abs=1e-9)
    s = film(lambda m, gas: m.set_value(gas(0, 0)))
    with bake.forced(s), pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ"):
        bake.record(s)


def test_a_velocity_carries_what_the_columns_hold():
    y, x = np.meshgrid(np.linspace(-4, 4, 33), np.linspace(0, 8, 65), indexing="ij")

    def hump(t):
        return np.exp(-4 * ((x - 2 - 3 * t) ** 2 + (y - t) ** 2))

    v = np.broadcast_to(np.array([3., 1.]), (2, *x.shape, 2))
    for axes, order in ((dict(y=(-4, 4), x=(0, 8)), (0, 1, 2)), (dict(x=(0, 8), y=(-4, 4)), (0, 2, 1))):
        heat = np.stack([hump(0), hump(1)]).transpose(order)
        gas = P.Field.from_samples(1, dict(heat=heat, velocity=v.transpose(*order, 3)), **axes)
        assert gas["heat"](3.5, .5, at=.5) == pytest.approx(1, abs=1e-6)  # whole, half way
        assert P.Field.from_samples(1, heat, **axes)(3.5, .5, at=.5) < .1  # mixed in its place
    whole = P.Field.from_samples(24, dict(a=np.arange(6.).reshape(2, 3), velocity=np.full((2, 3), 24)), x=(0, 2))
    assert whole["a"](1, at=0) == 1 and whole["velocity"](1, at=0) == 24. and whole.node.columns[1].kind == "number"


# -- shaders ----------------------------------------------------------------------------------

def test_a_shader_is_handed_a_field_or_a_column():
    relief = P.Field(HEIGHTS, y=(-90, 90), x=(-180, 180), wrap="x")
    gas = P.Field.from_samples(24, dict(heat=np.zeros((5, 2, 3, 4)), velocity=np.ones((5, 2, 3, 4, 3))), z=(-1, 1), y=(-1, 1), x=(-1, 1))
    paper = P.ShaderTexture(LOOK, "Paper", size=(8, 8), cell=2, spectrum=gas["heat"])
    look = P.ShaderEffect(LOOK, "Smear", reach=.1, radius=0, land=relief, wind=gas["velocity"], paper=paper)
    s = P.Scene(fps=10)
    s.camera.add_effects(look, look.copy())
    s.wait(1)
    s.play(gas.animate.set(time=1))
    w = Wire(s)
    grids = [i for i, n in enumerate(w.nodes) if n.KindType() == fb.NodeKind.SampledField]
    assert len(grids) == 2  # however many read them
    for i in w.effects:
        e = w.shader(i)
        read = {t.Field().decode(): (w.table(t.Node(), fb.SampledField).AxesLength(), t.Column())
                for t in (e.Textures(k) for k in range(e.TexturesLength())) if t.Node() in grids}
        assert read == {"land": (2, 0), "wind": (3, 1)}
    axes = [w.table(i, fb.SampledField).Axes(0) for i in grids]
    assert {(a.Count(), a.First(), a.Step(), a.Past()) for a in axes} == {(360, -180, 1, fb.Spread.Repeat), (4, -1, 2 / 3, fb.Spread.Pad)}
    assert w.table(next(i for i in grids if w.table(i, fb.SampledField).AxesLength() == 3), fb.SampledField).Flow() == 1
    assert len(Wire(s, at=1.5).effects) == 2


def test_a_surfaces_material_reads_one_and_a_second_scene_takes_a_copy():
    gas = rising()
    s = P.Scene(fps=10)
    s.add(P.Sphere(material=P.ShaderMaterial(LOOK.parent / "stone.slang", "Stone", heat=gas)))
    s.play(gas.animate.set(time=1))
    w = Wire(s)
    assert [n.KindType() for n in w.nodes].count(fb.NodeKind.SampledField) == 1 and len(w.tracks) == 1
    P.Scene(fps=10).camera.add_effects(P.ShaderEffect(LOOK, "Smear", reach=.1, heat=gas))
    other = P.Scene(fps=10)
    with pytest.raises(ValueError, match=r"belongs to another scene.*field\.copy\(\)"):
        other.camera.add_effects(P.ShaderEffect(LOOK, "Smear", reach=.1, heat=gas))
    other.camera.add_effects(P.ShaderEffect(LOOK, "Smear", reach=.1, heat=gas.copy()))
    other.wait(1)
    other.to_wire()


def test_what_a_shader_is_not_handed():
    gas = P.Field(dict(heat=np.eye(3), kind=np.eye(3)), y=(0, 1), x=(0, 1))
    with refuses("'heat' and 'kind'", r"ShaderEffect\(land=", r'field\["heat"\]'):
        P.ShaderEffect(LOOK, "Smear", reach=.1, land=gas)
    uneven = P.Field(np.arange(3.), z=[0, 1, 5])
    with refuses("z are not even", r"np\.interp"):
        P.ShaderEffect(LOOK, "Smear", reach=.1, land=uneven)
    even = np.linspace(0, 5, 11)  # as the message says
    again = P.Field(uneven(even), z=(0, 5))
    P.ShaderEffect(LOOK, "Smear", reach=.1, land=again)
    np.testing.assert_allclose(again([0., 1, 3, 5]), uneven([0., 1, 3, 5]))


# -- what every object goes through -----------------------------------------------------------

def test_a_copy_has_a_time_of_its_own_and_the_same_numbers():
    gas = rising(time=1)
    late = gas.copy()
    late.time = 2
    assert (gas(0, 0), late(0, 0)) == (10, 20)
    assert late.node is not gas.node and late.node.samples[0].values["value"] is gas.node.samples[0].values["value"]
    s = P.Scene(fps=10)
    s.camera.add_effects(P.ShaderEffect(LOOK, "Smear", reach=.1, radius=0, a=gas, b=late))
    s.play(late.animate.set(time=0))
    assert (gas(0, 0), late(0, 0), late.copy()(0, 0)) == (10, 0, 0)
    w = Wire(s)
    assert sum(n.KindType() == fb.NodeKind.SampledField for n in w.nodes) == 2


def test_the_arrays_are_the_scripts_own_to_change_after():
    heat = np.zeros((2, 2))
    f = P.Field(heat, y=(0, 1), x=(0, 1))
    heat[:] = 7
    assert f(.5, .5) == 0


@pytest.mark.parametrize(("line", "says"), [
    (lambda s, g: s.add(g), "draws nothing"),
    (lambda s, g: s.remove(g), "draws nothing"),
    (lambda s, g: s.play(P.FadeIn(g)), "draws nothing"),
    (lambda s, g: s.play(P.Add(g)), "draws nothing"),
    (lambda s, g: P.VGroup(g), "no part of an object: a field draws nothing"),
    (lambda s, g: P.Group(P.Dot(), g), "no part of an object: a field draws nothing"),
    (lambda s, g: g.shift(P.UP), "has no translation.*draw nothing"),
    (lambda s, g: s.play(P.Rotate(g, 1)), "has no .*draw nothing"),
    (lambda s, g: s.play(P.FadeOut(g)), "draws nothing"),
])
def test_a_field_is_no_object_of_the_picture(line, says):
    s, g = P.Scene(fps=10), rising()
    s.camera.add_effects(P.ShaderEffect(LOOK, "Smear", reach=.1, radius=0, heat=g))
    with pytest.raises((TypeError, DiagnosticError), match=says):
        line(s, g)
        s.wait(1)
        s.to_wire()


# -- a value that changes ---------------------------------------------------------------------

@pytest.mark.parametrize("seed", range(6))
def test_a_read_that_changes_is_what_the_plain_one_gives_at_each_frame(seed, pld_ir, tmp_path):  # noqa: F811
    """A walk through a field, at places even and not, round and past the ends: the engine's value of the formula at every
    frame, against the numbers read at that place and moment."""
    r, rng = random.Random(seed), np.random.default_rng(seed)
    names = r.choice(["x", "yx", "xy", "zyx", "xz"])
    shape, wrap = [r.randint(3, 6) for _ in names], [n for n in names if r.random() < .4]
    flows = r.random() < .5
    axes = {}
    for n, k in zip(names, shape, strict=True):
        way = r.choice([-1, 1])
        axes[n] = (way * -4., way * 4.) if flows or r.random() < .5 else way * np.cumsum(rng.uniform(.3, 2, k + (n in wrap)))
    data = dict(heat=rng.normal(size=(4, *shape)), wind=rng.normal(size=(4, *shape, 3)), kind=rng.integers(0, 9, (4, *shape)),
                tint=rng.choice(["#ff8800", "#0044cc", "#77aa11"], (4, *shape)))
    if flows:
        data["velocity"] = rng.normal(size=(4, *shape, len(names)))
    gas = P.Field.from_samples(3, data, time=.5 * P.time(), wrap=wrap or None, smooth={"kind": False}, **axes)
    walk, ends = P.ValueTracker(0), rng.uniform(-9, 9, (2, len(names)))
    place = [a + (b - a) * walk.value for a, b in ends.T]
    s = P.Scene(fps=8)
    places = [[gas["heat"](*place), gas["kind"](*place), 0], gas["wind"](*place), list(gas["tint"](*place)),
              [gas["heat"](*place, at=1), gas.live["heat"](*ends[0]), 0]]
    s.add(*(P.Dot(at, key=f"dot {k}") for k, at in enumerate(places)))
    s.play(walk.animate(run_time=2, rate_func=P.linear).set_value(1))
    where = dots_of(pld_ir, tmp_path, s, 4)
    t = np.arange(len(where[0])) / 8
    at = [a + (b - a) * np.minimum(t / 2, 1) for a, b in ends.T]
    tint = np.array([list(c)[:3] for c in gas["tint"](*at, at=t / 2)], float)
    still = [np.full(len(t), v) for v in ends[0]]
    want = [np.c_[gas["heat"](*at, at=t / 2), gas["kind"](*at, at=t / 2), 0 * t], gas["wind"](*at, at=t / 2), tint,
            np.c_[gas["heat"](*at, at=1), gas["heat"](*still, at=t / 2), 0 * t]]
    for got, w in zip(where, want, strict=True):
        np.testing.assert_allclose(got, w, atol=1e-9)


def test_a_field_stands_wherever_a_formula_does(pld_ir, tmp_path):  # noqa: F811
    x = P.ValueTracker(0)
    relief, gas = P.Field(HEIGHTS, y=(-90, 90), x=(-180, 180), wrap="x"), rising()
    assert relief.live(0, 45) == relief(0, 45, at=x.value) == 1045  # which stands still
    two = P.Field.from_samples(1, dict(heat=np.zeros((3, 4)), velocity=np.zeros((3, 4))), x=(0, 1))
    assert [float(v.args[-1]) for v in (relief(x.value, 45), gas(x.value, 1, at=2))] == [0, 2]  # no time in them
    assert two["heat"](x.value).args[-1].owner.node is two.node  # the field's own
    s, lines = P.Scene(fps=10), P.Axes(x_range=(-180, 180, 60), y_range=(-90, 90, 30))
    s.add(lines, lines.plot(lambda u: relief(u, x.value) / 20), lines.plot_implicit_curve(lambda u, v: relief(u, v) - 500))
    s.add(P.Dot([relief([0, x.value], 0)[1] / 1000, gas(0, 0, at=x.value) / 10, 0], color=P.interpolate_color(P.RED, P.BLUE, relief(x.value, 0) / 1000)))
    s.play(x.animate.set_value(3))
    (tmp_path / "s.wire").write_bytes(s.to_wire())
    subprocess.run([pld_ir, "build", tmp_path / "s.wire", "-o", tmp_path / "s.pldn"], check=True, capture_output=True)
    subprocess.run([pld_ir, "evaluate", tmp_path / "s.pldn"], check=True, capture_output=True)
    with refuses("let light through"):
        P.Field([P.ManimColor("#ff0000", .5), P.RED], x=(0, 1))(x.value)


def test_its_heights_make_a_mesh_as_its_words_say(pld_ir, tmp_path):  # noqa: F811
    """The docstring's own lines, over a hill: every face looks up, and the scene builds. A surface's formula reads the
    field from point to point, too."""
    relief = P.Field(np.fromfunction(lambda i, j: 900 - (i - 9) ** 2 - (j - 18) ** 2, (19, 37)), y=(-90, 90), x=(-180, 180))
    words = P.Field.__doc__
    lines = words[words.index("        x, y = np.meshgrid"):words.index("    What changes with time")]
    said = dict(np=np, P=P, relief=relief)
    exec(textwrap.dedent(lines), said)
    at, faces = (np.asarray(x).reshape(-1, 3) for x in said["land"].node.mesh[:2])
    a, b, c = (at[faces[:, k]] for k in range(3))
    assert (np.cross(b - a, c - a)[:, 2] > 0).all() and at[:, 2].max() == pytest.approx(9)
    s = P.Scene(fps=10)
    s.add(said["land"])
    s.wait(.5)
    wire = tmp_path / "land.wire"
    wire.write_bytes(s.to_wire())
    subprocess.run([pld_ir, "build", wire, "-o", tmp_path / "land.pldn"], check=True, capture_output=True)
    s = P.Scene(fps=10)
    s.add(P.ParametricSurface(lambda u, v: (u, v, relief(u, v)), u_range=(-1, 1), v_range=(-1, 1)))
    s.wait(.5)
    wire.write_bytes(s.to_wire())
    subprocess.run([pld_ir, "build", wire, "-o", tmp_path / "land.pldn"], check=True, capture_output=True)
    subprocess.run([pld_ir, "evaluate", tmp_path / "land.pldn"], check=True, capture_output=True)


def test_too_few_moments_for_the_velocity_are_said_once():
    """A whirl that turns `turn` radians a second: neighbours go apart by the turn of one moment."""
    y, x = np.meshgrid(np.linspace(-2, 2, 81), np.linspace(-1, 1, 41), indexing="ij")
    ink = np.exp(-(x ** 2 + y ** 2) / .1)

    def said(fps, turn, ink=ink, still=1., **more) -> list[str]:
        v = np.stack([-turn * y, turn * x], -1) * np.where(x ** 2 + y ** 2 < 1, 1, still)[..., None]
        with warnings.catch_warnings(record=True) as got:
            warnings.simplefilter("always")
            P.Field.from_samples(fps, dict(ink=[ink] * 4, velocity=[v] * 4, **more), y=(-2, 2), x=(-1, 1))
        assert all(w.filename == __file__ and w.category is F.FieldWarning for w in got)
        return [str(w.message) for w in got]

    (one,) = said(2, 6)
    assert "2 moments a second are few" in one and "go 3 cells apart" in one and "About 6 moments a second" in one
    assert said(6, 6) == said(2, 1) == said(24, 6) == []
    assert said(24, 6, still=50.) == [] and len(said(24, 6, still=50., heat=[x] * 4)) == 1  # a storm where nothing shows
    assert said(2, 6, np.ones_like(ink)) == []


def test_what_follows_a_field_is_read_where_its_moves_leave_it():
    gas, clock = rising(time=0), P.ValueTracker(0)
    birds = P.Rows.from_samples(1, dict(place=np.arange(4.)[:, None, None] * [[1., 0, 0]]), time=0)
    dots = [P.Dot([gas.live(0, 0) / 20, clock.value, 0]), P.Dot([gas.time, birds.time, 0]), P.Dot([birds[0].place[0], gas(clock.value / 9, 1), 0])]
    s = P.Scene(fps=10)
    s.add(*dots)
    s.play(gas.animate.set(time=3), clock.animate.set_value(3), birds.animate.set(time=2))
    assert [tuple(d.get_center()[:2]) for d in dots] == [(1.5, 3), (3, 2), (2, 30)]


def test_a_function_that_the_film_calls_says_its_moment():
    """An easing is called at the line of its play, and again as the film is made, where the script's moment is no more."""
    for time, at, fails in ((None, None, True), (None, 0, False), (2, None, False)):
        gas = rising(**({} if time is None else dict(time=time)))
        s = P.Scene(fps=10)
        s.wait(1)
        s.play(P.FadeIn(P.Dot(), rate_func=lambda a, gas=gas, at=at: a * (1 + 0 * gas(0, 0, at=at))))
        if fails:
            with pytest.raises(DiagnosticError, match="(?s)PLAY_READ_UNKNOWN.*at no line of the script.*at=2.5"):
                s.to_wire()
        else:
            s.to_wire()


def test_a_figures_own_field_goes_with_its_copy(pld_ir, tmp_path):  # noqa: F811
    """As a tracker of its own does: the copy's dot follows the copy's field."""
    class Plot(P.Group):
        def __init__(self):
            super().__init__()
            self.gas = rising(time=0)
            self.add(P.Dot([X.loop(2, 0., lambda k, acc: acc + self.gas(0, k)) / 20, 0, 0]))

    one = Plot()
    s = P.Scene(fps=10)
    s.add(one)
    s.wait(.5)
    other = one.copy()
    s.add(other)
    s.play(other.gas.animate.set(time=3))
    s.wait(.5)
    assert (one[0].get_x(), other[0].get_x()) == (0, 3) and (other.copy().gas.time is not other.gas.time) and (one.gas(0, 0), other.gas(0, 0)) == (0, 30)
    (tmp_path / "f.wire").write_bytes(s.to_wire())
    subprocess.run([pld_ir, "build", tmp_path / "f.wire", "-o", tmp_path / "f.pldn"], check=True, capture_output=True)


def test_a_scene_takes_the_field_that_anything_of_it_reads():
    """No line puts a field on a scene; what reads one may have no time in it, a curve's points over a still map."""
    def grids(wire) -> int:
        comp = fb.ScenePackage.GetRootAs(container.read(wire).ir).Composition()
        return sum(comp.Nodes(i).KindType() == fb.NodeKind.SampledField for i in range(comp.NodesLength()))

    relief = P.Field(np.arange(12.).reshape(3, 4), y=(0, 2), x=(0, 3))
    rows = P.Rows(4, place=lambda r: (r.number, 0, relief(r.number, 1)))
    for thing in (lambda: P.ParametricFunction(lambda t: (t, relief(t, 1) / 9, 0), t_range=(0, 3)),
                  lambda: P.Copies(P.Sphere(radius=.1), rows), lambda: P.Copies(P.Sphere(radius=.1), rows).copy(),
                  lambda: P.Dot([X.loop(3, 0., lambda k, acc: acc + relief(k, 1)) * P.time(), 0, 0]),
                  lambda: P.Dot([relief(P.time(), 1), 0, 0]), lambda: P.Dot([P.ValueTracker(relief(P.time(), 1)).value, 0, 0]),
                  P.Dot, P.Dot):
        s, d = P.Scene(fps=10), thing()
        s.add(d)
        s.play(d.animate.move_to([relief(P.time(), 1), 0, 0])) if thing is P.Dot else s.wait(1)
        assert grids(s.to_wire()) == grids(s.to_wire(at=.5)) == 1
        assert relief.node.parent is None  # and gives it back
    assert P.Dot([X.loop(3, 0., lambda k, acc: acc + relief(k, 1)) / 90, 0, 0]).get_x() == 15 / 90  # which nothing changes: a number
    first, second = P.Scene(fps=10), P.Scene(fps=10)
    first.camera.add_effects(P.ShaderEffect(LOOK, "Smear", reach=.1, radius=0, heat=relief))
    second.add(P.Dot([relief(P.time(), 1), 0, 0]))
    with pytest.raises(ValueError, match=r"on another scene.*copy\(\)"):
        second.to_wire()


def test_a_field_is_read_over_many_places_at_once_and_has_no_slope_by_its_formula():
    from palladion.layout.ink import _Over
    from palladion.plot._derivative import derivative

    relief, at = P.Field(HEIGHTS, y=(-90, 90), x=(-180, 180), wrap="x"), np.linspace(-200, 200, 9)
    np.testing.assert_array_equal(_Over([at], {}).value(relief(X.param(0), 45) + 1, None), relief(at, 45) + 1)
    with pytest.raises(NotImplementedError, match="a read of a field depends on the curve parameter"):
        derivative([relief(X.param(0), 45)])


def test_uneven_places_are_looked_up_in_a_formula_as_at_numbers():
    level = np.array([1000., 925, 700, 300, 100])
    for axis, places, wrap in ((level, [2000, 1000, 960., 925, 700, 512, 100, 50], None),
                               (np.array([0., 1, 3, 7, 24]), [-30, -1, 0, .5, 1, 2, 5, 7, 20, 24, 26, 999], "z"),
                               (np.array([24., 7, 3, 1, 0]), [-30, 0, .5, 2, 7, 20, 24, 26], "z")):
        g = P.Field(np.zeros(len(axis) - (wrap is not None)), z=axis, wrap=wrap, corners=True)
        got = []
        for p in places:
            e = g(X.where(X.time() < -1, 0, p))
            got.append(F.at_base(e.args[0], "").item())
        n = len(axis) - (wrap is not None)
        want = [F._index(g._places[0], np.float64(p), wrap is not None) for p in places]
        np.testing.assert_allclose(np.mod(got, n) if wrap else got, np.mod(want, n) if wrap else want, atol=1e-9)


# -- refused at the line ----------------------------------------------------------------------

Z = np.zeros((4, 6))


@pytest.mark.parametrize(("line", "says"), [
    (lambda: P.Field(Z), ["4 by 6", "y=.first, last., x=.first, last."]),
    (lambda: P.Field(Z, y=(0, 1)), ["4 by 6", "1 axis, y"]),
    (lambda: P.Field(np.zeros((4, 6, 5)), y=(0, 1), x=(0, 1)), ["4 by 6 by 5", "2 axes, y and x", "at most 4"]),
    (lambda: P.Field(np.zeros(4), y=(0, 1), x=(0, 1)), ["is 4 numbers", "2 axes, y and x"]),
    (lambda: P.Field(Z, y=(0, 1), x=np.arange(4)), ["x has 4 places", "4 by 6 numbers, has 6"]),
    (lambda: P.Field(Z, x=np.arange(6), y=np.arange(4)), ["x has 6 places", "4 by 6 numbers, has 4", "order the array has them"]),
    (lambda: P.Field(Z, lat=(0, 1), lon=(0, 1)), ["lat", "x, y or z"]),
    (lambda: P.Field(Z, y=(0, 1), x=(0, 1), time=(0, 1)), ["time", r"from_samples\(fps, samples"]),
    (lambda: P.Field(Z, y=(0, 1), x=(1, 1)), ["x=", "two places"]),
    (lambda: P.Field(Z, y=(0, 1), x=5), ["x=5", "first, last"]),
    (lambda: P.Field(Z, y=(0, 1), x=(0, np.inf)), ["x=", "finite"]),
    (lambda: P.Field(Z, y=(0, 1), x=[0, 1, 2, 1, 3, 4]), ["x=", "turn back", "after 2"]),
    (lambda: P.Field(Z, y=(0, 1), x=np.meshgrid(range(6), range(4))[0]), ["x=", "one list"]),
    (lambda: P.Field(np.zeros((1, 6)), y=(0, 1), x=(0, 1)), ["y", "one sample", r"y=\[0\]"]),
    (lambda: P.Field(Z, y=(0, 1), x=(0, 1), wrap="z"), ["wrap='z'", "y and x"]),
    (lambda: P.Field(Z, y=(0, 1), x=(0, 1), wrap=True), ["wrap=True", "y and x"]),
    (lambda: P.Field(Z, y=(0, 1), x=[0, 1, 2, 4, 5, 6], wrap="x"), ["begins again", "one more"]),
    (lambda: P.Field({}, x=(0, 1)), ["no column"]),
    (lambda: P.Field(dict(a=Z, b=Z[:3]), y=(0, 1), x=(0, 1)), ["a 4 by 6", "b 3 by 6"]),
    (lambda: P.Field(Z + np.where(Z.T[0].size, np.nan, 0), y=(0, 1), x=(0, 1)), ["24 values", r"\[0, 0\]", "second column"]),
    (lambda: P.Field(dict(heat=Z, wind=np.where(np.arange(24).reshape(4, 6) == 13, np.inf, 0)), y=(0, 1), x=(0, 1)),
     ["'wind'", "1 value ", r"\[2, 1\]"]),
    (lambda: P.Field(np.ma.masked_less(Z, 1), y=(0, 1), x=(0, 1)), ["24 values", "masked", "second column"]),
    (lambda: P.Field(Z + 1j, y=(0, 1), x=(0, 1)), ["complex", r"\.real"]),
    (lambda: P.Field("heights", y=(0, 1)), ["array of numbers"]),
    (lambda: P.Field([[1, 2], [3]], y=(0, 1), x=(0, 1)), ["array of numbers"]),
    (lambda: P.Field([["red", "blue"], ["red"]], y=(0, 1), x=(0, 1)), ["as many"]),
    (lambda: P.Field(dict(heat=Z), y=(0, 1), x=(0, 1))["heta"], ["no column 'heta'", "'heat'"]),
    (lambda: P.Field(dict(heat=Z), y=(0, 1), x=(0, 1))[0], ["by its name", "'heat'"]),
    (lambda: P.Field(dict(heat=Z, wind=Z), y=(0, 1), x=(0, 1))(0, 0), ["'heat' and 'wind'", r'field\["heat"\]\(x, y\)']),
    (lambda: P.Field(Z, y=(0, 1), x=(0, 1))(0), ["2 places, x and y", "1 "]),
    (lambda: P.Field(Z, y=(0, 1), x=(0, 1))((0, 0)), ["2 places, x and y"]),
    (lambda: P.Field(Z, y=(0, 1), x=(0, 1))(*P.UP), ["2 places, x and y", "3 "]),
    (lambda: P.Field(Z, y=(0, 1), x=(0, 1))("a", 0), ["the place along x is a number", "not 'a'"]),
    (lambda: P.Field(Z, y=(0, 1), x=(0, 1))(P.ValueTracker(0), 0), ["ValueTracker", r"\.value"]),
    (lambda: P.Field(Z, y=(0, 1), x=(0, 1))([0, 1], [0, 1, 2]), ["2 and 3"]),
    (lambda: P.Field(Z, y=(0, 1), x=(0, 1)).time, ["stands still", "from_samples"]),
    (lambda: P.Field(Z, y=(0, 1), x=(0, 1)).set(time=1), ["stands still", "from_samples"]),
    (lambda: rising()(0, 0, at=np.nan), ["at="]),
    (lambda: rising()(0, 0, at="late"), ["at="]),
    (lambda: P.Field.from_samples(24, Z, y=(0, 1), x=(0, 1)), ["4 by 6", "moments first", "y and x"]),
    (lambda: P.Field.from_samples(0, Z, x=(0, 1)), ["moments a second"]),
    (lambda: P.Field.from_samples(24, dict(a=np.zeros((2, 6)), velocity=np.zeros((3, 6))), x=(0, 1)), ["a 2 by 6", "velocity 3 by 6"]),
    (lambda: P.Field.from_samples(24, dict(a=np.zeros((2, 4, 6)), velocity=np.zeros((2, 4, 6, 3))), y=(0, 1), x=(0, 1)),
     ["'velocity' has 3 numbers", "along x and y", r"velocity\[\.\.\., :2\]"]),
    (lambda: P.Field.from_samples(24, dict(a=np.zeros((2, 3)), velocity=np.zeros((2, 3))), x=(0, 1, 5)), ["velocity", "x are not even"]),
    (lambda: P.Field(Z, y=(0, 1), x=(0, 1))(0, 0, width=.3), ["mean about a place is of a field of one axis", "has x and y", "dx, dy = np.meshgrid"]),
    (lambda: P.Field(np.zeros(3), x=(0, 1))(0, width=-1), ["a width is a finite number, 0 or more", "half of it to each side"]),
    (lambda: P.Field(np.zeros(3), x=(0, 1), smooth=False)(0, width=.3), ["read at the nearest place", "no mean here"]),
])
def test_what_cannot_be_is_refused_at_its_line(line, says):
    with refuses(*says):
        line()


def test_holes_go_into_a_second_column_as_the_message_says():
    heat = np.array([1., np.nan, 3])
    with pytest.raises(DiagnosticError) as e:
        P.Field(heat, x=(0, 2))
    advice = str(e.value).split("Fix: ")[1]
    code = advice.split("`")[1::2]
    given = dict(np=np, P=P, heat=heat)
    code[0] = code[0].replace("values", "heat")
    exec(code[0], given)
    f = eval(code[1].replace("values", "heat").replace("...", "x=(0, 2)"), given)
    assert f["there"](1) == 0 and f["heat"](.5) / f["there"](.5) == 1  # the mean of those there are


# -- warned of --------------------------------------------------------------------------------

def test_axes_that_seem_to_be_the_wrong_way_round_are_warned_of():
    with pytest.warns(F.FieldWarning, match=r"(?s)x has 181 samples.*y.* 360.*order the array has them"):
        P.Field(HEIGHTS, x=(-180, 180), y=(-90, 90))
    P.Field(HEIGHTS, y=(-90, 90), x=(-180, 180))
    P.Field(np.zeros((40, 200)), y=(0, 1), x=(0, 1))  # finer one way, however it is turned


def test_a_seam_given_twice_is_warned_of():
    twice = np.concatenate([HEIGHTS, HEIGHTS[:, :1]], axis=1)
    twice[:, 1:3] += 5
    with pytest.warns(F.FieldWarning, match="(?s)last sample along x is its first again.*begins again"):
        P.Field(twice, y=(-90, 90), x=(-180, 180), wrap="x")
    P.Field(twice, y=(-90, 90), x=(-180, 180))
    even = np.cos(np.radians(np.arange(-179.5, 180)))  # the same either side of the seam, and right
    P.Field(np.outer(np.arange(5.), even), y=(0, 1), x=(-179.5, 180.5), wrap="x")


def test_every_way_a_grid_is_said_gives_the_same_numbers():
    values = np.random.default_rng(3).normal(size=(5, 8))
    y, x = np.linspace(-1, 1, 5), np.linspace(2, 9, 8)
    ways = [P.Field(values.transpose(0, 1) if order == "yx" else values.T,
                    **{n: (dict(y=(-1, 1), x=(2, 9)) if ends else dict(y=y, x=list(x)))[n] for n in order})
            for order, ends in product(("yx", "xy"), (True, False))]
    ways += [P.Field(values[::-1], y=(1, -1), x=(2, 9)), P.Field(dict(a=values), y=y, x=x)["a"]]
    at = np.random.default_rng(4).uniform(-3, 12, (2, 50))
    for f in ways:
        np.testing.assert_allclose(f(*at), ways[0](*at), atol=1e-12)
