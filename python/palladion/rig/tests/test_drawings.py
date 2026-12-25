"""Several drawings of one thing: what stands between them, which one is shown, and that it costs what is shown."""

from __future__ import annotations

import json
import subprocess

import numpy as np
import pytest

from palladion.core import Group, Path, Scene, Tracker
from palladion.core.linear import linear_sum
from palladion.core.nodes import Updater
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.ir import schema_fb as fb
from palladion.rig.bend import Marks
from palladion.rig.drawings import DrawnKeys, along, largest
from palladion.rig.spring import following, over

V = fb.PathVerb
DOTS = [V.MoveTo] + [V.LineTo] * 4
#: Three drawings of a head, and the far eye gone from the last, where only its place behind the nose is guessed.
PLACES = {"front": {"crown": (0, 2), "eyeL": (-.5, .5), "eyeR": (.5, .5), "nose": (0, 0), "chin": (0, -1.5)},
          "quarter": {"crown": (.1, 2), "eyeL": (-.1, .5), "eyeR": (.8, .45), "nose": (.5, 0), "chin": (.2, -1.5)},
          "side": {"crown": (0, 2.1), "eyeL": (.5, .5), "nose": (1.2, .1), "chin": (.4, -1.4)}}


def evaluated(s: Scene, tmp, pld_ir, frames: str) -> list[dict]:  # noqa: F811
    (tmp / "s.wire").write_bytes(s.to_wire())
    run = lambda *a: subprocess.run([pld_ir, *a], capture_output=True, text=True, check=True).stdout  # noqa: E731
    run("build", str(tmp / "s.wire"), "-o", str(tmp / "s.pldn"))
    ids = {str(n["id"]): n.get("key") for n in json.loads(run("dump", str(tmp / "s.pldn")))["composition"]["nodes"]}
    lines = run("evaluate", str(tmp / "s.pldn"), "--frames", frames).splitlines()
    return [{ids[k]: n for k, n in json.loads(line)["nodes"].items() if ids.get(k)} for line in lines]


def number(node: dict, prop: str, i: int = 0) -> float:
    return float.fromhex(node["properties"][prop][i])


def test_a_drawing_goes_to_where_another_has_its_marks() -> None:
    keys = DrawnKeys(PLACES)
    rest = np.array([PLACES["front"][m] for m in keys.marks])
    o = keys.outline("front", DOTS, rest)
    ends = np.r_[0, 3 * np.cumsum(o.shape.pieces)]
    assert np.array_equal(o.points({"front": 1.0})[ends], rest)  # itself to the last bit
    assert np.allclose(o.points({"quarter": 1.0})[ends], [PLACES["quarter"][m] for m in keys.marks], atol=1e-12)
    half = o.points({"front": .5, "quarter": .5})[ends]
    assert np.allclose(half, (rest + [PLACES["quarter"][m] for m in keys.marks]) / 2, atol=1e-12)
    # The bend is the marks' own map along the whole outline, not only on the marks.
    p = np.random.default_rng(0).uniform(-2, 2, (5, 2))
    free = keys.outline("front", DOTS, p)
    went = keys.bend("front").bent(p, .3 * keys.moves("front", "quarter") + .2 * keys.moves("front", "side"))
    at = np.r_[0, 3 * np.cumsum(free.shape.pieces)]
    assert np.allclose(free.points({"front": .5, "quarter": .3, "side": .2})[at], went, atol=1e-12)


def test_a_mark_that_a_drawing_does_not_show_is_carried_by_the_rest() -> None:
    p = np.random.default_rng(1).uniform(-2, 2, (5, 2))
    keys = DrawnKeys(PLACES)
    both = [m for m in PLACES["front"] if m in PLACES["side"]]
    alone = Marks({m: PLACES["front"][m] for m in both})
    want = alone.bent(p, [np.subtract(PLACES["side"][m], PLACES["front"][m]) for m in both])
    assert np.allclose(keys.bend("front").bent(p, keys.moves("front", "side")), want, atol=1e-9)
    # With a guess at where it stands, the others go there; the drawing itself is never bent by it.
    guessed = {**PLACES, "side": PLACES["side"] | {"eyeR": (.9, .5)}}
    keys = DrawnKeys(guessed, unseen={"side": ["eyeR"]})
    assert keys.shown("side") == tuple(PLACES["side"]) and "eyeR" in keys.shown("front")
    assert np.allclose(keys.moves("front", "side")[list(PLACES["front"]).index("eyeR")], (.4, 0))
    with pytest.raises(ValueError, match="no drawing is called 'back'"):
        DrawnKeys(PLACES, unseen={"back": ["eyeR"]})
    with pytest.raises(ValueError, match="'a' and 'b' have no mark in common"):
        DrawnKeys({"a": {"x": (0, 0)}, "b": {"y": (0, 0)}})


def test_marks_that_come_later_and_marks_moved_by_hand() -> None:
    keys = DrawnKeys(PLACES)
    o = keys.outline("front", DOTS, np.array([PLACES["front"][m] for m in keys.marks]), late=[["chin"]], hands=["nose"])
    ends = np.r_[0, 3 * np.cumsum(o.shape.pieces)]
    got = dict(zip(keys.marks, o.points([{"front": 0, "quarter": 1}, {"front": 1, "quarter": 0}], {"nose": (0, .25)})[ends]))
    assert np.allclose(got["chin"], PLACES["front"]["chin"]) and np.allclose(got["crown"], PLACES["quarter"]["crown"])
    assert np.allclose(got["nose"], np.add(PLACES["quarter"]["nose"], (0, .25)))
    with pytest.raises(ValueError, match="no drawing shows a mark 'beard'"):
        keys.outline("front", DOTS, np.zeros((5, 2)), late=[["beard"]])
    with pytest.raises(ValueError, match="no drawing shows a mark 'noze'"):
        keys.outline("front", DOTS, np.zeros((5, 2)), hands=["noze"])
    with pytest.raises(ValueError, match="'chin' is moved by hand: name it"):
        o.points({"front": 1}, {"chin": (0, 1)})
    side = keys.outline("side", DOTS, np.zeros((5, 2)), hands=["eyeR"])
    assert np.array_equal(side.points({"side": 1}, {"eyeR": (1, 1)}), side.shape.points)  # it has no such eye to move


def test_drawings_that_do_not_move_need_no_marks_that_do() -> None:
    p = np.random.default_rng(3).uniform(-1, 1, (5, 2))
    for keys in (DrawnKeys({"one": PLACES["front"]}), DrawnKeys({"calm": PLACES["front"], "angry": PLACES["front"]})):
        o = keys.outline(keys.names[0], DOTS, p)
        assert not o.ways and o.shape.pieces.max() == 1
        assert np.array_equal(o.points({}), o.shape.points)


def test_drawings_in_a_row_pass_one_another_smoothly_and_one_is_shown(pld_ir, tmp_path) -> None:  # noqa: F811
    """A value along the row: weights, the drawing shown on each frame, and the points the engine draws."""
    fps, at = 24, (0, .5, 2)
    s = Scene(fps=fps)
    s.timeline = s.beat(2)
    x = Tracker(key="x")
    x.tween("value", to=(3, 0), during=s.timeline)
    x.value = (-1, 0)
    w = along(x.read("value", 0), at)
    weights = [Tracker(key=f"w{i}") for i in range(3)]
    for t, v in zip(weights, w):
        t.value = (v, 0)
    shown = Tracker(key="shown")
    shown.step("value", lambda _: (largest(w), 0), during=s.timeline, hold=True)
    s.add(x, *weights, shown)
    keys = DrawnKeys(PLACES)
    p = np.random.default_rng(4).uniform(-2, 2, (5, 2))
    outlines = {}
    for i, d in enumerate(keys.names):
        o = outlines[d] = keys.outline(d, DOTS, p)
        g = Group(o.path([dict(zip(keys.names, w))], key=f"{d}-line"), key=d)
        from palladion.expr import eq, where
        g.visible = where(eq(shown.read("value", 0), float(i)), 1.0, 0.0)
        s.add(g)
    frames = evaluated(s, tmp_path, pld_ir, f"0:{2 * fps}")
    seen = []
    for k, f in enumerate(frames):
        v = [number(f[f"w{i}"], "value") for i in range(3)]
        x = -1 + 4 * k / (2 * fps)
        assert abs(sum(v) - 1) < 1e-12
        for i, place in enumerate(at):
            if abs(x - place) < 1e-9:
                assert np.allclose(v, np.eye(3)[i], atol=1e-9)
        assert number(f["shown"], "value") == int(np.argmax(v))
        visible = [d for d in keys.names if number(f[d], "visible")]
        assert visible == [keys.names[int(np.argmax(v))]]
        seen += visible
        got = np.array([float.fromhex(c) for c in f[f"{visible[0]}-line"]["geometry"]["points"]]).reshape(-1, 2)
        assert np.allclose(got, outlines[visible[0]].points(dict(zip(keys.names, v))), atol=1e-6)
    assert seen == sorted(seen, key=keys.names.index) and set(seen) == set(keys.names)
    steps = np.diff([[number(f[f"w{i}"], "value") for i in range(3)] for f in frames], axis=0)
    assert np.abs(np.diff(steps, axis=0)).max() < .07  # no corner as it passes a drawing: straight ways have one of .11


def test_a_spring_follows_exactly_and_comes_to_rest(pld_ir, tmp_path) -> None:  # noqa: F811
    for z in (.2, 1, 1.7):
        whole, tenth = over(.5, 2, z), np.linalg.matrix_power(over(.05, 2, z), 10)
        assert np.allclose(whole, tenth, atol=1e-12)  # however the time is cut
    s = Scene(fps=24)
    s.timeline = s.beat(6)
    late = Tracker(key="late")
    one = Updater()
    for node, step in following(late, 1.0, frequency=2, damping_ratio=.4, dt=1 / 24):
        node.step("value", step, during=s.timeline, updater=one)
        s.add(node)
    x = [number(f["late"], "value") for f in evaluated(s, tmp_path, pld_ir, "0:144")]
    m = over(1 / 24, 2, .4)
    e = np.array([-1.0, 0])
    for k in range(40):
        assert abs(x[k] - (1 + e[0])) < 1e-9
        e = m @ e
    assert max(x) > 1.05 and x[-40:] == [1.0] * 40  # it passes the target, and then it stands on it
    with pytest.raises(ValueError, match="a frequency above 0"):
        over(.1, 0, .5)


def test_the_node_is_the_numbers() -> None:
    keys = DrawnKeys(PLACES)
    p = np.random.default_rng(5).uniform(-2, 2, (5, 2))
    o = keys.outline("quarter", DOTS, p, late=[["chin"]], hands=["nose"])
    now, later, nose = {"front": .2, "quarter": .7, "side": .1}, {"front": .5, "quarter": .5, "side": 0}, (.1, -.2)
    n = o.path([now, later], {"nose": nose})
    terms = [(m, np.array([[float(str(a.value)), float(str(b.value))] for a, b in zip(v[::2], v[1::2])])) for m, v in n.terms]
    assert np.allclose(linear_sum(terms, len(o.shape.points)), o.points([now, later], {"nose": nose}), atol=1e-6)
    assert isinstance(n, type(o.path([now, later]))) and not isinstance(n, Path)


def test_one_drawing_is_shown_at_a_time_and_goes_towards_the_next(pld_ir, tmp_path) -> None:  # noqa: F811
    """A hand of two drawings: open for the first half of the way, a fist from there on, each bent to where the other is."""
    square = [0, 1, 1, 1, 4]
    keys = DrawnKeys({"open": {"a": (0, 0), "b": (1, 0), "tip": (.5, 2)}, "fist": {"a": (0, 0), "b": (1, 0), "tip": (.5, 1)}})
    art = {"open": [((1, 0, 0), square, [(0, 0), (1, 0), (1, 2), (0, 2)])], "fist": [((0, 0, 1), square, [(0, 0), (1, 0), (1, 1), (0, 1)])]}
    s = Scene(fps=10)
    s.timeline = s.beat(1)
    close = Tracker(key="close")
    close.tween("value", to=(1, 0), during=s.timeline)
    s.add(close)
    w = close.read("value", 0)
    g = keys.nodes(art, {"open": 1 - w, "fist": w}, keep=s.add, during=s.timeline, key="hand")
    s.add(g)
    assert [n.key for n in g.children] == ["hand open", "hand fist"]
    seen = []
    for f in evaluated(s, tmp_path, pld_ir, "0:10"):
        u, shown = number(f["close"], "value"), number(f["hand shown"], "value")
        assert shown == (1 if u > .5 else 0) and abs(number(f["hand weight fist 0"], "value") - u) < 1e-12
        seen.append(shown)
    assert seen[0] == 0 and seen[-1] == 1
    with pytest.raises(ValueError, match="'fist' is among the drawings' marks or among their shapes, and not in both"):
        keys.nodes({"open": art["open"]}, {"open": 1, "fist": 0}, keep=s.add, during=s.timeline)
