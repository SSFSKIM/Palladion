"""pld-exact-frame on packages the SDK writes: what it draws agrees with a hand's sum, what it doesn't it names.

Run by ctest (pld_exact_frame_python); PLD_IR and PLD_EXACT_FRAME name the tools."""

import json
import math
import os
import subprocess

import numpy as np
import pytest

from palladion import InWorld, Mobject, Scene, Square, Wait
from palladion.core import Camera, ColorBy, ImagePaint, Light, PaintUse, Surface
from palladion.core.nodes import SurfaceMap

SHEET = dict(positions=[(-9, -9, 0), (9, -9, 0), (9, 9, 0), (-9, 9, 0)], indices=[(0, 1, 2), (0, 2, 3)])


def camera():
    c = Camera(key="camera")
    c.translation = (0, 0, 3)
    c.exposure = math.log2(1 / 1.2)  # exposure 1
    return c


def sun(lux=2.0):
    s = Light(kind="directional", key="sun", angular_size=0.0)
    s.color, s.illuminance = (1.0, 1.0, 1.0), lux
    return s


def sheet(key="sheet", **kw):
    s = Surface(**(SHEET | kw), key=key)
    s.base_color, s.roughness = (0.5, 0.5, 0.5), 1.0
    return s


def draw(tmp_path, *content, options=()):
    scene = Scene(fps=60, background=(0.0, 0.0, 0.0))
    scene.add(*(c if not isinstance(c, (Surface, Light, Camera)) else Mobject(c) for c in content))
    scene.timeline = Wait(1.0, key="length")
    wire, package, out = tmp_path / "a.wire", tmp_path / "a.pldn", tmp_path / "out"
    wire.write_bytes(scene.to_wire())
    subprocess.run([os.environ["PLD_IR"], "build", wire, "-o", package], check=True, capture_output=True)
    run = subprocess.run([os.environ["PLD_EXACT_FRAME"], package, "--frame", "0", "--size", "8x4", "--threads", "2", "--out", out,
                          "--surface", "matte", "--look", "none", *options], capture_output=True, text=True)
    if run.returncode:
        return run, None, None
    return run, np.fromfile(out / "picture.f32", "f4").reshape(4, 8, 3), json.loads((out / "record.json").read_text())


def encoded(x):
    return 1.055 * x ** (1 / 2.4) - 0.055


def test_a_sheet_under_a_sun(tmp_path):
    _, picture, record = draw(tmp_path, sheet(), sun(), camera())
    assert np.allclose(picture, encoded(0.5 * 2 / math.pi), atol=1e-4)
    assert record["left_out"] == {"gloss": 0} and record["pixels_above_tolerance"] == 0


def test_a_formula_and_its_grid(tmp_path):
    def flat():
        s = Surface(lambda u, v: (u, v, 0 * u), u_range=(-9, 9), v_range=(-9, 9), samples=3, key="formula")
        s.base_color = (0.5, 0.5, 0.5)
        return s

    for options in ((), ("--grid",)):
        _, picture, record = draw(tmp_path, flat(), sun(), camera(), options=options)
        assert np.allclose(picture, encoded(0.5 * 2 / math.pi), atol=1e-4)
        assert record["formula_surfaces"] == 1


def test_colour_by_a_coordinate(tmp_path):
    s = Surface(**SHEET, key="sheet", color_by=ColorBy("x", (((0.0, 0.0, 0.0), 0.0), ((1.0, 1.0, 1.0), 0.5), ((1.0, 1.0, 1.0), 1.0)), (-9.0, -8.0)))
    s.roughness = 1.0
    _, picture, _ = draw(tmp_path, s, sun(1.0), camera())
    assert np.allclose(picture, encoded(1 / math.pi), atol=1e-4)


IMAGE = np.full((2, 2, 4), 255, np.uint8)


def imaged():
    paint = ImagePaint(IMAGE, key="image")
    s = Surface(None, paint, **SHEET, uvs=[(0, 0), (1, 0), (1, 1), (0, 1)], key="sheet")
    s.maps = (SurfaceMap("color", PaintUse(paint)),)
    return s


UNDRAWN = {
    "overlay": lambda: [sheet(), Square(key="square")],
    "card": lambda: [sheet(), InWorld(Square(key="square"), key="card")],
    "surface-map": lambda: [imaged()],
}


@pytest.mark.parametrize("kind", UNDRAWN)
def test_what_is_not_drawn_is_named(tmp_path, kind):
    run, _, _ = draw(tmp_path, *UNDRAWN[kind](), sun(), camera())
    assert run.returncode == 3 and kind + ": " in run.stderr
    _, picture, record = draw(tmp_path, *UNDRAWN[kind](), sun(), camera(), options=("--leave-out", kind))
    assert picture is not None and record["left_out"][kind] == 1


def test_what_does_not_show_is_no_reason_to_refuse(tmp_path):
    hidden = Square(key="square")
    hidden.set_opacity(0)
    run, picture, record = draw(tmp_path, sheet(), hidden, sun(), camera())
    assert picture is not None, run.stderr
    assert record["left_out"] == {"gloss": 0}


@pytest.mark.parametrize("shutter", [("--shutter", "4"), ("--shutter", "exact", "--instants", "32")])
def test_a_shutter(tmp_path, shutter):
    # The sun goes from 0 to 4 lux over the first frame: the mean over its steps, or 2.
    from palladion.expr import time

    lamp = sun()
    lamp.illuminance = 4 * 60 * time()
    _, picture, record = draw(tmp_path, sheet(), lamp, camera(), options=shutter)
    lux = 4 * np.mean([0, 0.25, 0.5, 0.75]) if shutter[1] == "4" else 2
    assert np.allclose(picture, encoded(0.5 * lux / math.pi), atol=1e-4)
    assert record["shutter"] == ("exact" if shutter[1] == "exact" else {"steps": 4, "angle": 360})
    assert record["held_at_opening"] is False


def test_an_unknown_name_is_refused(tmp_path):
    run, _, _ = draw(tmp_path, sheet(), sun(), camera(), options=("--leave-out", "clouds"))
    assert run.returncode == 2 and "clouds" in run.stderr
