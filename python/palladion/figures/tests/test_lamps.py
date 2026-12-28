"""A lamp placed from where a face looks."""
import math

import numpy as np
import pytest

import palladion as P
from palladion.core import Light
from palladion.figures import lamps

from .test_stage import file, now, pld_ir, values  # noqa: F401  (fixtures)

D = P.DEGREES


def round_her(lamp, girl) -> tuple:
    """How far to the left of the front of her face a lamp stands and how far above, in degrees, how far away, and how squarely it shines on her."""
    middle, way, _ = lamps.face(girl)
    off = np.array(lamp.node.translation, float) - middle
    x, y, z, w = map(float, lamp.node.rotation)
    shines = -np.array([2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y)])
    a = math.remainder(math.atan2(off[1], off[0]) - math.atan2(way[1], way[0]), 2 * math.pi)
    far = np.linalg.norm(off)
    return math.degrees(a), math.degrees(math.asin(off[2] / far)), far, -float(shines @ off) / far


def test_a_lamp_stands_by_the_front_of_her_face_on_the_cameras_side(file):  # noqa: F811
    s, girl = P.Scene(), P.Figure(file, alive=0)
    s.add(girl)
    view = s.camera
    view.set(look_at=girl["head"], distance=2, azimuth=-60 * D, elevation=5 * D)
    assert round_her(girl.lamp(view), girl)[:2] == pytest.approx((45, 35), abs=1e-3)
    view.set(azimuth=-120 * D)
    a, up, far, square = round_her(girl.lamp(view), girl)
    assert (a, up, square) == pytest.approx((-45, 35, 1), abs=1e-3)
    assert far == pytest.approx(lamps.face(girl)[2])
    assert round_her(girl.lamp(view, side=150 * D, above=20 * D, away=.7), girl)[:3] == pytest.approx((-150, 20, .7), abs=1e-3)
    assert round_her(girl.lamp(view, side=-45 * D), girl)[0] == pytest.approx(45, abs=1e-3)  # away from the camera
    assert round_her(girl.lamp("left"), girl)[0] == pytest.approx(45, abs=1e-3)
    assert round_her(girl.lamp((3, -1, 2)), girl)[0] == pytest.approx(45, abs=1e-3)  # a window
    view.set(azimuth=-90 * D)
    assert round_her(girl.lamp(view), girl)[0] == pytest.approx(-45, abs=1e-3)
    with pytest.raises(ValueError, match="no side of a face"):
        girl.lamp("camera")


def test_it_goes_by_how_she_stands_and_looks_at_that_line(file):  # noqa: F811
    s, girl = P.Scene(), P.Figure(file, alive=0)
    girl.scale(2).rotate(1.1, axis=P.OUT).shift((1, 2, 0))
    s.add(girl)
    view = s.camera
    view.set(look_at=girl["head"], distance=2, azimuth=-90 * D + 1.3, elevation=0)
    first = girl.lamp(view)
    assert round_her(first, girl)[0] == pytest.approx(45, abs=1e-3) and lamps.face(girl)[2] == pytest.approx(2 * lamps.face(P.Figure(file))[2])
    window = P.Dot((-5, 2, 3))
    s.play(P.Act(girl, {.8: {"gaze": {"at": window, "head": 1}}}))
    assert abs(round_her(first, girl)[0]) > 50  # it stays where it is
    then = girl.lamp(view)
    assert abs(round_her(then, girl)[0]) == pytest.approx(45, abs=1e-3)
    ahead = P.Figure(file, alive=0).scale(2).rotate(1.1, axis=P.OUT).shift((1, 2, 0))
    s.add(ahead)
    would = np.array(ahead.lamp(view, looks_at=window).node.translation, float) - lamps.face(ahead)[0]
    now = np.array(then.node.translation, float) - lamps.face(girl)[0]
    assert would == pytest.approx(now, abs=.5)  # a head that doesn't turn all the way


def test_a_lamp_gives_her_face_its_lux(file):  # noqa: F811
    girl = P.Figure(file)
    a, b = girl.lamp("left", 5, size=.8), girl.lamp("left", 10, size=(.8, .8))
    assert float(b.node.power) == pytest.approx(2 * float(a.node.power)) and a.node.casts_shadows


@pytest.mark.parametrize("what", ["all of her", "her head"])
def test_a_camera_stays_on_a_figure_and_on_a_part_of_it(file, pld_ir, tmp_path, what):  # noqa: F811
    """Wherever it goes, in the film and at a line of the script, where a lamp asks which side of her the camera is on. All of her is the middle of her body: the light in her eyes, which a
    box of what is drawn would have in it, lies where the camera sees it."""
    s, girl = P.Scene(), P.Figure(file, alive=0).rotate(1.1, axis=P.OUT).shift((1, 2, 0))
    s.add(girl)
    s.camera.set(look_at=girl if what == "all of her" else girl["head"], distance=2, azimuth=-90 * D + 1.1 + .5, elevation=0)
    mark = Light(kind="fill", key="mark")
    mark.translation = tuple(s.camera.look_at)
    s.add(P.Mobject(mark), first := girl.lamp(s.camera))
    assert round_her(first, girl)[0] == pytest.approx(45, abs=1e-3)
    s.play(girl.animate.shift((3, 0, 0)))
    s.play(P.Act(girl, {.5: {"hips": {"shift": (0, .3, 0)}}}))
    A, b = girl._stands_at()
    assert np.allclose(A[:, 0], (math.cos(1.1), math.sin(1.1), 0))
    rests = girl.plain.rig.bones[girl._goes_with("hips" if what == "all of her" else "head")[0]]["rest"][:3, 3].copy()
    rests[2] = sum(girl.plain.size)[2] / 2 if what == "all of her" else rests[2]
    want = A @ (rests - (0, .3, 0)) + b
    assert now(s.camera.look_at, "a place") == pytest.approx(want, abs=.05)
    rows = values(s, tmp_path, pld_ir)
    assert [float.fromhex(v) for v in rows[-1]["mark"]["world"][12:15]] == pytest.approx(want, abs=.05)
