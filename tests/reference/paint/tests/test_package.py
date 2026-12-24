"""From a package to a picture: small scenes whose pixels are worked out here by hand, from what the script writes and
the definition page, so that the reader of packages is judged by something that doesn't share it. 160 x 90 pixels, 10 to
the unit: scene (x, y) is pixel (80 + 10 x, 45 - 10 y)."""

import json
import os
import subprocess
from pathlib import Path

import numpy as np
import pytest

from palladion.core import Scene
from palladion.core import nodes as N
from palladion.ir import schema_fb as fb

ROOT = Path(__file__).resolve().parents[4]
BUILD = Path(os.environ.get("PALLADION_BUILD", ROOT / "build" / "release"))
PLD_IR, EXACT, JUDGE = BUILD / "cpp/ir/pld-ir", BUILD / "bin/pld-exact-flat", BUILD / "bin/pld-exact-judge"
pytestmark = pytest.mark.skipif(not (PLD_IR.exists() and EXACT.exists()), reason="pld-ir and pld-exact-flat aren't built")
W, H, U = 160, 90, 10
GROUND = (.2, .4, .6)


def box(x0, y0, x1, y1, color=(1., 1., 1.), opacity=1., **style):
    p = N.Path([0, 1, 1, 1, 4], [(x0, y0), (x1, y0), (x1, y1), (x0, y1)], **style)
    p.fill_color, p.fill_opacity, p.stroke_opacity = color, opacity, 0.
    return p


def line(points, color, width, **style):
    p = N.Path([0] + [1] * (len(points) - 1), points, **style)
    p.stroke_color, p.stroke_opacity, p.stroke_width, p.fill_opacity = color, 1., width, 0.
    return p


def gradient(*stops, kind=N.LinearGradient, ends=None, **kw):
    made = []
    for offset, color, opacity in stops:
        made.append(N.GradientStop())
        made[-1].offset, made[-1].fill_color, made[-1].opacity = offset, color, opacity
    g = kind(N.StopList(*made), **{"mix": "srgb", **kw})
    if ends:
        g.start, g.end = ends
    return g


def paint(p, g, unit="user", place=None, part="fill"):
    p.add(g)
    setattr(p, part + "_paint", N.PaintUse(g, place, unit))
    return p


def refused(tmp_path, *nodes):
    return drawn(tmp_path, *nodes, status=3)


def drawn(tmp_path, *nodes, status=0):
    s = Scene(fps=10, background=GROUND, frame_height=H / U)
    s.add(*nodes)
    s.timeline = s.seq(s.beat(1))
    (tmp_path / "s.wire").write_bytes(s.to_wire())
    built = subprocess.run([PLD_IR, "build", tmp_path / "s.wire", "-o", tmp_path / "s.pldn"], capture_output=True, text=True)
    assert built.returncode == 0, built.stdout + built.stderr
    common = [tmp_path / "s.pldn", "--frame", "0", "--size", f"{W}x{H}"]
    p = subprocess.run([EXACT, *common, "--threads", "2", "--out", tmp_path / "out"], capture_output=True, text=True)
    assert p.returncode == status, p.stdout + p.stderr
    if status:
        return p.stderr
    judged = subprocess.run([JUDGE, *common, "--pixels", "40", "--threads", "2"], capture_output=True, text=True)
    assert judged.returncode == 0, judged.stdout + judged.stderr
    assert json.loads((tmp_path / "out/record.json").read_text())["values_over_tolerance"] == 0
    return np.fromfile(tmp_path / "out/picture.f32", dtype="<f4").reshape(H, W, 3)


def at(image, x, y):
    """The pixel whose lower left corner is scene (x, y)."""
    return image[round(H / 2 - U * y) - 1, round(W / 2 + U * x)]


def close(got, want):
    np.testing.assert_allclose(got, want, atol=2e-4)


def over(color, alpha, below=GROUND):
    return [alpha * c + (1 - alpha) * b for c, b in zip(color, below)]


def test_places_order_and_opacity(tmp_path):
    front, back = box(-1, -1, 1, 1, (1, 0, 0), .5), box(0, 0, 2, 2, (0, 1, 0))
    front.z_index = 1.
    outer = N.Group(front, back)
    outer.translation, outer.opacity = (1., 0., 0.), .5
    image = drawn(tmp_path, outer)
    close(at(image, -3, 0), GROUND)
    close(at(image, .5, -.5), over((1, 0, 0), .25))
    close(at(image, 2.5, 1.5), over((0, 1, 0), .5))
    close(at(image, 1.5, .5), over((1, 0, 0), .25, over((0, 1, 0), .5)))


def test_an_edge_covers_its_share_of_a_pixel(tmp_path):
    image = drawn(tmp_path, box(-1.03, -1, 1, 1.07, (0, 0, 0)))
    close(at(image, -1.1, 0), over((0, 0, 0), .3))
    close(at(image, 0, 1), over((0, 0, 0), .7))
    close(at(image, -1.1, 1), over((0, 0, 0), .21))


def test_gradients_in_a_box_and_in_the_drawing(tmp_path):
    across = paint(box(-4, 1, 0, 3), gradient((0, (0, 0, 0), 1), (1, (1, .5, 0), 1)), "box")
    ends = ((2., 0., 0.), (6., 0., 0.))
    hard = paint(box(2, 1, 6, 3), gradient((0, (1, 0, 0), 1), (.5, (1, 0, 0), 1), (.5, (0, 0, 1), .5), (1, (0, 0, 1), .5), ends=ends))
    light = paint(box(-4, -3, 0, -1), gradient((0, (0, 0, 0), 1), (1, (1, 1, 1), 1), mix="linear"), "box")
    ring = paint(box(2, -3, 6, -1), gradient((0, (0, 0, 0), 1), (1, (1, 1, 1), 1), kind=N.RadialGradient,
                                             ends=((4., -2., 0.), (4., -2., 2.))))
    image = drawn(tmp_path, across, hard, light, ring)
    t = .5125  # the middle of the pixel at x = -2 (0.1 wide) in a box of 4
    close(at(image, -2, 2), (t, .5 * t, 0))
    close(at(image, 3.9, 2), (1, 0, 0))
    close(at(image, 4, 2), over((0, 0, 1), .5))
    u = (np.arange(1000) + .5) / 1000 * .025 + .5
    close(at(image, -2, -2), [np.mean(1.055 * u**(1 / 2.4) - .055)] * 3)
    x, y = np.meshgrid((np.arange(400) + .5) / 4000 + 1, (np.arange(400) + .5) / 4000)
    close(at(image, 5, -2), [np.mean(np.hypot(x, y)) / 2] * 3)


def test_a_group_as_one_a_clip_and_a_mask(tmp_path):
    one = N.Group(box(-6, 1, -4, 3, (1, 0, 0)), box(-5, 1, -3, 3, (0, 1, 0)))
    one.layer_opacity = .5
    apart = N.Group(box(-1, 1, 1, 3, (1, 0, 0)), box(0, 1, 2, 3, (0, 1, 0)))
    apart.opacity = .5
    cut = box(4, 1, 5, 3)
    cut.group_part = fb.Part.Clip
    clipped = N.Group(box(3, 1, 7, 3, (0, 0, 0)), cut)
    veil = box(-6, -3, -4, -1, (1, 0, 0), .5)
    veil.group_part = fb.Part.Mask
    masked = N.Group(box(-6, -3, -3, -1, (1, 1, 1)), veil)
    masked.mask_kind, masked.opacity = fb.MaskKind.Luminance, .5
    dark = N.Group(box(0, -3, 2, -1, (.5, .5, 1)))
    dark.blend = fb.BlendMode.Multiply
    image = drawn(tmp_path, one, apart, clipped, masked, dark)
    close(at(image, -4.5, 2), over((0, 1, 0), .5))
    close(at(image, .5, 2), over((0, 1, 0), .5, over((1, 0, 0), .5)))
    close(at(image, 4.5, 2), (0, 0, 0))
    close(at(image, 5.5, 2), GROUND)
    # The group's opacity is on its draw and doesn't reach the mask.
    close(at(image, -5, -2), over((1, 1, 1), .5 * .5 * .2126))
    close(at(image, -3.5, -2), GROUND)
    close(at(image, 1, -2), (.1, .2, .6))


def test_a_stroke_is_as_wide_as_it_says_whatever_its_transform(tmp_path):
    flat = line([(-1, 0), (1, 0)], (1, 1, 1), .4)
    flat.scale, flat.translation = (3., 50., 1.), (0., 2., 0.)  # 6 long; its width is no matter of the transform
    tall = line([(0, -.5), (0, .5)], (1, 1, 1), .2, cap="square")
    tall.translation = (0., -2., 0.)
    camera = N.Group(tall)
    camera.stroke_scale = 3.
    image = drawn(tmp_path, flat, camera)
    close(at(image, 2.9, 2.1), (1, 1, 1))
    close(at(image, 2.9, 2.2), GROUND)
    close(at(image, 3, 2), GROUND)
    close(at(image, .2, -2), (1, 1, 1))
    close(at(image, .3, -2), GROUND)
    close(at(image, 0, -1.3), (1, 1, 1))  # a square end reaches half the width past the line's
    close(at(image, 0, -1.2), GROUND)


def test_a_stroke_painted_with_a_gradient(tmp_path):
    p = line([(-4, 0), (4, 0)], (1, 1, 1), 1.)
    paint(p, gradient((0, (0, 0, 0), 1), (1, (1, 1, 1), 1), ends=((-4., 0., 0.), (4., 0., 0.))), part="stroke")
    close(at(drawn(tmp_path, p), 0, .2), [.50625] * 3)


def test_a_line_that_has_just_begun_to_grow_is_nothing(tmp_path):
    # Its ends are equal by the closing rule and its handles are not: no hairpin with a disc at its turn.
    p = N.Path([0, 3], [(0, 0), (1e-6, 0), (2e-6, 0), (3e-6, 0)])
    p.stroke_color, p.stroke_opacity, p.stroke_width, p.fill_opacity = (1, 0, 0), 1., 2., 0.
    q = N.Path([0, 3], [(4, 0), (4 + 1e-6, 0), (4 + 2e-6, 0), (4 + 3e-6, 0)], cap="round")
    q.stroke_color, q.stroke_opacity, q.stroke_width, q.fill_opacity = (1, 0, 0), 1., 2., 0.
    image = drawn(tmp_path, p, q)
    close(at(image, 0, 0), GROUND)
    close(at(image, 4, .5), (1, 0, 0))


def test_what_is_not_drawn_is_named(tmp_path):
    lamp = box(-1, -1, 1, 1)
    soft = N.SoftPicture(lamp)
    p = box(2, 2, 3, 3)
    p.add(soft)
    p.fill_paint = N.PaintUse(soft)
    assert "blurred picture" in refused(tmp_path, p, lamp)
