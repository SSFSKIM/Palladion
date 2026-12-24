"""Light, gradients and pictures on a figure: its bodies, the nets under what bends, and that these go where the drawings go."""

from __future__ import annotations

import json
import subprocess
from fractions import Fraction

import numpy as np
import pytest

import palladion as P
from palladion.core import nodes as N
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig import Drawings, Limb, sheet
from palladion.rig.reads import now
from palladion.rig.sheet import lying

from .test_figure import girl
from .test_head import face


def paints(h) -> list:
    return [c for m in h.get_family() if m.node is not None for c in m.node.children if isinstance(c, N.FormPaint)]


def nets_of(h) -> list:
    return [m.node.rest for m in h.get_family() if m.node is not None and getattr(m.node, "rest", None) is not None]


def as_written(look, *things, scene=None):
    """What `look` sees of a scene as its package is written, which is taken back after."""
    s, out, settle = scene or P.Scene(), [], sheet.settle
    s.add(*things)
    with pytest.MonkeyPatch.context() as at:
        at.setattr(sheet, "settle", lambda *a: (settle(*a), out.append(look())))
        s.to_wire()
    if scene is None:
        s.remove(*things)
    return out[0]


def under(path) -> tuple[np.ndarray, np.ndarray]:
    """Where the path's outline is now by the figure's own account, and by the way its net is bent."""
    on = lying(path)
    on.by._settle()
    sheet = on.by._sheet(on.sheet)
    there = on.by._posed(path._bent.how, _pts(path, on), path)
    points = _pts(path, on)
    return there, points + sheet.way.weights(points) @ now([v for pair in sheet.values for v in pair], "a net").reshape(-1, 2)


def _pts(path, on) -> np.ndarray:
    return path._pts[:, :2] @ on.M.T + on.t


def test_each_limb_is_a_body_and_what_lies_on_it_shares_its_net() -> None:
    g = girl()
    cuff = Limb(width=.27, color=P.GREEN)
    g.add(cuff, on="left arm")
    g.set_light(P.Lamp((2, 2)))
    assert as_written(lambda: len(paints(g)), g) == 8  # her face is a ring
    bent = [m for m in g.get_family() if getattr(m, "_bent", None) is not None]
    assert {on.body for on in map(lying, bent)} == {(id(g), c) for c in ("left arm", "right arm", "left leg", "right leg", "body")}
    sleeve, other = next(m for m in g["left arm"] if m is not cuff), g["right arm"][0]

    def shares() -> None:
        assert sleeve.node.rest is cuff.node.rest is not None and sleeve.node.rest is not other.node.rest
        for m in g.get_family():
            if m.node is not None and any(isinstance(c, N.FormPaint) for c in m.node.children):
                assert (m.node.rest is None) == (getattr(m, "_bent", None) is None) == (m.node.fill_paint.unit == "user")

    as_written(shares, g)
    assert not paints(g) and not nets_of(g)  # what is written is not the script's
    assert as_written(lambda: paints(g) + nets_of(g), g.set_light(None)) == []


def test_a_net_goes_where_its_drawing_goes() -> None:
    g = girl()
    g.mark({"hem left": (.4, 1.5), "hem right": (-.4, 1.5), "waist": (0, 2.4)}, on="hips")
    g.add(P.Square(.8, color=P.RED, fill_opacity=1).move_to((0, 2, 0)), on=("hem left", "hem right", "waist"))
    g.set_pose({"left elbow": .9, "body": .3, "hem left": (.2, .1)})
    head = face()
    head.set("happy", turn=.2, nod=.1)
    blend = Drawings({"a": P.Circle(1, color=P.RED, fill_opacity=1), "b": P.Circle(1, color=P.RED, fill_opacity=1).stretch(1.6, 0).shift(P.UP)}).set(b=.7)
    square = lambda *at: P.Square(1, color=P.BLUE, fill_opacity=1).shift(at[0])  # noqa: E731
    marked = Drawings({"a": square(P.ORIGIN), "b": square(P.RIGHT)}, marks={"a": {"l": (-.5, 0), "r": (.5, 0), "t": (0, .5)}, "b": {"l": (.5, 0), "r": (1.8, .2), "t": (1, .7)}}).set(b=.4)
    marked["t"].shift((.1, .1, 0))
    seen = set()
    for thing, off in ((g, 1e-9), (head, 1e-9), (marked, 1e-9), (blend, .03)):
        for m in thing.get_family():
            if getattr(m, "_bent", None) is None or lying(m).body[1] == "face" and m._bent.how[0] != "art":  # a feature moves on the face
                continue
            a, b = under(m)
            assert np.abs(a - b).max() < off, m
            seen.add(type(m._bent.by()).__name__)
    assert seen == {"Rig", "Face", "Drawings"}


def test_a_mark_moved_after_the_light_moves_the_net() -> None:
    square = lambda at: P.Square(1, color=P.BLUE, fill_opacity=1).shift(at)  # noqa: E731
    d = Drawings({"a": square(P.ORIGIN), "b": square(P.RIGHT)}, marks={"a": {"l": (-.5, 0), "r": (.5, 0)}, "b": {"l": (.5, 0), "r": (1.8, .2)}})
    d.set_light(P.Lamp((2, 2)))
    s = P.Scene()
    shapes = lambda: [n.terms[1][0].shape for n in nets_of(d)]  # noqa: E731
    before = as_written(shapes, d, scene=s)
    d["l"].shift((0, .3, 0))
    assert as_written(shapes, scene=s) == [(n, k + 1) for n, k in before] != []


def test_gradients_and_pictures_lie_on_what_bends_as_it_was_drawn() -> None:
    g = girl()
    g.add(*(cuffs := [P.Square(.3, fill_opacity=1, stroke_width=4).stretch(2, 0).move_to(g["left elbow"]) for _ in range(4)]), on="left arm")
    whole, across, picture, plain = cuffs
    whole.set_fill(P.LinearGradient(P.RED, P.BLUE)).set_stroke(P.LinearGradient(P.RED, P.BLUE, start=(0, 0), end=(1, 0)))
    across.set_fill(P.LinearGradient(P.RED, P.BLUE, across=g["left elbow"].rig))
    picture.set_fill(P.ImagePaint(np.zeros((4, 8, 4), np.uint8)))
    x, y = map(float, g["left elbow"].get_center()[:2])
    g.set_pose({"left elbow": 1.2})
    s = P.Scene()

    def look() -> list:
        assert whole.node.rest is across.node.rest is picture.node.rest is not None is plain.node.rest
        assert whole.node.stroke_paint.unit == across.node.fill_paint.unit == "rest"
        return [m.node.fill_paint.place for m in (whole, picture)]

    box, middle = as_written(look, g, scene=s)  # as it was drawn, however the arm is bent
    assert np.allclose(box, (.6, 0, 0, .3, x - .3, y - .15)) and np.allclose(middle, (.6, 0, 0, .6, x, y))
    assert whole.node.fill_paint.unit == "box" and nets_of(g) == []


def test_one_frame_of_a_lit_figure_is_the_films(pld_ir, tmp_path) -> None:  # noqa: F811
    g = girl()
    lamp = P.Lamp((2, 3), front=1)
    g.set_light(lamp)
    twin = g.copy().shift(2 * P.RIGHT)
    mine, its = as_written(lambda: [{*map(id, nets_of(h))} for h in (g, twin)], g, twin)
    assert len(mine) == len(its) > 4 and not mine & its
    s = P.Scene(fps=10)
    s.add(g, twin, lamp)
    s.play(g.animate.set_pose({"left elbow": 1.2}), twin.animate.set_pose({"right knee": -.6}), lamp.animate.shift(3 * P.LEFT))

    def frame(k, **at) -> dict:
        (tmp_path / "k.wire").write_bytes(s.to_wire(**at))
        subprocess.run([pld_ir, "build", str(tmp_path / "k.wire"), "-o", str(tmp_path / "k.pldn")], check=True, capture_output=True)
        out = subprocess.run([pld_ir, "evaluate", str(tmp_path / "k.pldn"), "--frames", f"{k}:{k + 1}"], check=True, capture_output=True, text=True).stdout
        return json.loads(out)["nodes"]

    for k in (0, 7):
        whole, one = frame(k), frame(k, at=Fraction(k, 10))
        assert len(one) > 30 and all(n["geometry"] == whole[i]["geometry"] and n["world"] == whole[i]["world"] for i, n in one.items())
