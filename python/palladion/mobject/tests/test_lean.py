"""A node leans (`skew`): any linear edit of what it draws is held by its turn, lean and size, as numbers or by values.

Figures nested in owners are edited at random, and where the engine draws each shape's corners is compared with matrix
products done here."""

from __future__ import annotations

import json
import subprocess
import tempfile
from pathlib import Path

import numpy as np
import pytest

from palladion import ORIGIN, PI, InWorld, Polygon, Scene, ValueTracker, VGroup
from palladion.animation.tests.golden import Evaluated
from palladion.core.nodes import Group
from palladion.mobject import RecordedBoxes, using_measure_provider
from palladion.mobject.frame import linear_of
from palladion.mobject.owner import Owner
from palladion.tex import MathTex

CORNERS = np.array([[0.0, 0.0, 0.0], [2.0, 0.0, 0.0], [0.5, 1.2, 0.0]])


class Layer(Owner):
    """What the engine draws through one transform of its own."""

    def __init__(self, *members):
        super().__init__(Group(), *members)


def corner(name: str, color: str = "#ffffff") -> Polygon:
    return Polygon(*CORNERS, color=color, fill_opacity=1, key=name)


def drawn(pld_ir, scene) -> dict:
    """By its shape's name, the 2 x 3 map the engine draws its points through in the first frame."""
    def number(x):
        import struct
        return struct.unpack(">f", bytes.fromhex(x[4:]))[0] if isinstance(x, str) else x

    with tempfile.TemporaryDirectory() as d:
        wire, package = Path(d) / "s.wire", Path(d) / "s.pldn"
        wire.write_bytes(scene.to_wire())
        built = subprocess.run([pld_ir.exe, "build", wire, "-o", package], capture_output=True, text=True)
        assert built.returncode == 0, built.stdout + built.stderr
        nodes, shot = (json.loads(subprocess.run([pld_ir.exe, *args], capture_output=True, text=True, check=True).stdout)
                       for args in (("dump", package), ("snapshot", package, "--frame", "0")))
    out = {}
    for one in shot["overlay"]["steps"][0].get("draws", ()):
        a, b, c, e, x, y = map(number, one["transform"]["m"])
        out[nodes["composition"]["nodes"][one["entity"] - 1].get("key")] = np.array([[a, c, x], [b, e, y]])
    return out


def corners(scene_map: np.ndarray, points: np.ndarray) -> np.ndarray:
    return points[:, :2] @ scene_map[:, :2].T + scene_map[:, 2]


def _edit(rng, h):
    """One edit of `h`, and the map it is."""
    about = rng.uniform(-2, 2, 3) * [1, 1, 0]
    kind = rng.integers(6)
    if kind == 0:
        v = rng.uniform(-2, 2, 3) * [1, 1, 0]
        h.shift(v)
        return np.eye(3), v
    if kind == 1:
        a = rng.uniform(-3, 3)
        h.rotate(a, about_point=about)
        L = np.array([[np.cos(a), -np.sin(a), 0], [np.sin(a), np.cos(a), 0], [0, 0, 1.0]])
    elif kind == 2:
        k = rng.uniform(0.5, 2)
        h.scale(k, about_point=about)
        L = k * np.eye(3)
    elif kind == 3:
        k, d = rng.uniform(0.4, 2) * rng.choice([1, -1]), int(rng.integers(2))
        h.stretch(k, d, about_point=about)
        L = np.eye(3)
        L[d, d] = k
    elif kind == 4:
        L = np.eye(3)
        L[:2, :2] += rng.uniform(-0.6, 0.6, (2, 2))
        h.apply_matrix(L, about_point=about)
    else:
        a = rng.uniform(-3, 3)
        h.flip([np.cos(a), np.sin(a), 0], about_point=about)
        L = np.array([[np.cos(2 * a), np.sin(2 * a), 0], [np.sin(2 * a), -np.cos(2 * a), 0], [0, 0, -1.0]])
    return L, about - L @ about


@pytest.mark.parametrize("seed", range(24))
def test_any_plain_edits_of_a_nested_figure_are_drawn_as_their_product(pld_ir, seed: int) -> None:
    rng = np.random.default_rng(seed)
    a, b, c, d = map(corner, "abcd")
    inner = InWorld(b) if seed % 3 == 0 else Layer(b)
    arm = Layer(a, inner)
    whole = Layer(arm, c)
    scene = Scene()
    under = {"a": [a, arm, whole], "b": [b, inner, arm, whole], "c": [c, whole], "d": [d]}
    at = {name: CORNERS.copy() for name in under}
    figures = [a, b, c, d, inner, arm, whole] * 2
    for h in (figures[i] for i in rng.permutation(len(figures))[:9]):
        L, t = _edit(rng, h)
        for name, above in under.items():
            if any(h is x for x in above):
                at[name] = at[name] @ L.T + t
    if seed % 3 == 0:  # drawn on a plane in the 3D world, which this snapshot does not list
        at.pop("b")
    for name, h in (("a", a), ("b", b), ("c", c), ("d", d)):
        if name in at:
            assert np.abs(h.get_vertices()[:3, :2] - at[name][:, :2]).max() < 1e-9  # as Python reads it
    scene.add(whole, d)
    maps = drawn(pld_ir, scene)
    for name, h in (("a", a), ("b", b), ("c", c), ("d", d)):
        if name in at:
            assert np.abs(corners(maps[name], np.asarray(h._local_points(False))[[0, 4, 8]]) - at[name][:, :2]).max() < 1e-5


@pytest.mark.parametrize("seed", [*range(24), 37, 64, 141, 161])  # (the last four: an edit by numbers after one by a value)
def test_any_edits_by_values_are_drawn_as_their_product(pld_ir, seed: int) -> None:
    """Turns, stretches and leans that follow values, among edits by numbers, where the values start and on their way."""
    rng = np.random.default_rng(100 + seed)
    scene, a, b = Scene(fps=10), corner("a"), corner("b")
    layer = Layer(a)
    by, ends, edits = [ValueTracker(0.0) for _ in range(4)], rng.uniform(-1, 1, 4), []

    def turn(t):
        return np.array([[np.cos(t), -np.sin(t), 0], [np.sin(t), np.cos(t), 0], [0, 0, 1]])

    maps = {"turn": turn, "x": lambda t: np.diag([1.5 + t, 1, 1]), "y": lambda t: np.diag([1, 1.5 + t, 1]),
            "lean": lambda t: np.array([[1, t, 0], [0, 1, 0], [0, 0, 1]])}
    for tracker, end, kind in zip(by, ends, rng.permutation(list(maps)), strict=True):
        h, v = (a, layer, b)[rng.integers(3)], tracker.value
        about = rng.uniform(-1, 1, 3) * [1, 1, 0]
        if kind == "turn":
            h.rotate(v, about_point=about)
        elif kind == "lean":
            h.apply_matrix(np.array([[1, v, 0], [0, 1, 0], [0, 0, 1]], dtype=object), about_point=about)
        else:
            h.stretch(1.5 + v, "xy".index(kind), about_point=about)

        def scene_map(p, L=maps[kind], end=end, about=about):
            M = L(end * p)
            return M, about - M @ about

        edits.append((h, scene_map))
        h = (a, layer, b)[rng.integers(3)]
        edits.append((h, lambda p, M=_edit(rng, h): M))
    scene.add(layer, b)
    scene.play(*(v.animate.set_value(e) for v, e in zip(by, ends, strict=True)), run_time=1, rate_func=lambda p: p)
    film = Evaluated(pld_ir.exe, scene, pld_ir.tmp)
    for frame in (0, 3, 7):
        for name, above in (("a", (a, layer)), ("b", (b,))):
            at = CORNERS
            for h, scene_map in edits:
                if any(h is x for x in above):
                    M, t = scene_map(frame / 10)
                    at = at @ M.T + t
            assert np.abs(film.points(name, frame)[[0, 4, 8], :2] - at[:, :2]).max() < 2e-5


@pytest.fixture
def boxes():
    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 1.0, 0.75))) as given:
        yield given


def test_a_turned_equation_stretches(boxes) -> None:
    eq = MathTex("a+b")
    size = eq.node.scale[2]
    eq.rotate(0.3).stretch(2, 0, about_point=ORIGIN)
    c, s = np.cos(0.3), np.sin(0.3)
    assert np.allclose(linear_of(eq.node), np.diag([2, 1, 1]) @ [[c, -s, 0], [s, c, 0], [0, 0, 1]] * size)


def test_a_map_that_flattens_what_is_turned_is_refused_and_changes_nothing(boxes) -> None:
    eq = MathTex("a+b").rotate(0.3)
    before = [eq.node.base(p) for p in ("translation", "rotation", "angle", "skew", "scale")]
    with pytest.raises(ValueError, match="flattens"):
        eq.stretch(0, 0, about_point=ORIGIN)
    assert [eq.node.base(p) for p in ("translation", "rotation", "angle", "skew", "scale")] == before


def test_a_node_that_leans_no_more_is_only_turned_and_sized() -> None:
    a = corner("a")
    layer = Layer(a).rotate(PI / 6).stretch(2, 0, about_point=ORIGIN)
    assert layer.node.skew[0] != 0
    layer.stretch(0.5, 0, about_point=ORIGIN)
    assert layer.node.skew == (0.0, 0.0, 0.0) and layer.node.angle == pytest.approx(PI / 6)
    assert np.allclose(layer.node.scale, 1)


def test_a_group_leaves_no_lean_of_its_own() -> None:
    a, b = corner("a"), corner("b")
    VGroup(a, b).rotate(0.4).stretch(2, 1)
    assert a.node.stored("skew") is None and b.node.stored("skew") is None  # a path's numbers are its points'
