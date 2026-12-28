"""From a package to a picture: small scenes whose pixels are worked out here by hand, from what the script writes and
the definition page, so that the reader of packages is judged by something that doesn't share it. 160 x 90 pixels, 10 to
the unit: scene (x, y) is pixel (80 + 10 x, 45 - 10 y)."""

import json
import math
import os
import subprocess
from pathlib import Path

import numpy as np
import pytest

from palladion.core import Scene
from palladion.core import nodes as N
from palladion.core.fields import Axis, SampledField
from palladion.core.finish import say
from palladion.core.timing import TimePoint
from palladion.expr import SampledTable, cos, sampled, sin, time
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


def stop_list(stops):
    made = []
    for offset, color, opacity in stops:
        made.append(N.GradientStop())
        made[-1].offset, made[-1].fill_color, made[-1].opacity = offset, color, opacity
    return N.StopList(*made)


def gradient(*stops, kind=N.LinearGradient, ends=None, **kw):
    g = kind(stop_list(stops), **{"mix": "srgb", **kw})
    if ends:
        g.start, g.end = ends
    return g


def paint(p, g, unit="user", place=None, part="fill"):
    p.add(g)
    setattr(p, part + "_paint", N.PaintUse(g, place, unit))
    return p


def refused(tmp_path, *nodes, **kw):
    return drawn(tmp_path, *nodes, status=3, **kw)


def made(tmp_path, *nodes, view=None, ground=None, finish=None, frame=0):
    s = Scene(fps=10, background=GROUND, frame_height=H / U)
    s.add(*nodes)
    s.background_of = ground
    if finish:
        say(s, finish)
    if view is not None:
        s.view_group = view
    s.timeline = s.seq(s.beat(1))
    (tmp_path / "s.wire").write_bytes(s.to_wire())
    built = subprocess.run([PLD_IR, "build", tmp_path / "s.wire", "-o", tmp_path / "s.pldn"], capture_output=True, text=True)
    assert built.returncode == 0, built.stdout + built.stderr
    return [tmp_path / "s.pldn", "--frame", str(frame), "--size", f"{W}x{H}"]


def ran(*command, status=0):
    p = subprocess.run([str(c) for c in command], capture_output=True, text=True)
    assert p.returncode == status, p.stdout + p.stderr
    return p.stderr if status else p.stdout


def drawn(tmp_path, *nodes, status=0, **kw):
    frame = made(tmp_path, *nodes, **kw)
    said = ran(EXACT, *frame, "--threads", "2", "--out", tmp_path / "out", status=status)
    if status:
        return said
    ran(JUDGE, *frame, "--pixels", "40", "--threads", "2")
    assert json.loads((tmp_path / "out/record.json").read_text())["values_over_tolerance"] == 0
    return np.fromfile(tmp_path / "out/picture.f32", dtype="<f4").reshape(H, W, 3)


def at(image, x, y):
    """The pixel whose lower left corner is scene (x, y)."""
    return image[round(H / 2 - U * y) - 1, round(W / 2 + U * x)]


def close(got, want, atol=2e-4):
    np.testing.assert_allclose(got, want, atol=atol)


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


def test_a_background_that_changes_is_what_its_node_is_filled_with(tmp_path):
    ground = box(-1, -1, 1, 1, (.5, .1, .3))
    ground.visible = False
    image = drawn(tmp_path, ground, box(2, 0, 3, 1, (0, 0, 0), .5), ground=ground)
    close(at(image, 0, 0), (.5, .1, .3))
    close(at(image, 2.5, .5), over((0, 0, 0), .5, (.5, .1, .3)))


def test_a_view_is_its_scene_laid_down_where_it_shows(tmp_path):
    """Of its frame, 4 by 2 about (1, .5), each unit is as large as in the scene, so what it shows is worked out as if it stood there."""
    from palladion.core.footage import Footage, View

    red, edge = box(-1, -1, 1, 1, (1, 0, 0)), box(1.33, 0, 4, 3, (0, 1, 0), .5)
    eye, seen = N.Group(), box(-7, -4, -3, -2)
    eye.translation = (-1., -.5, 0.)  # what the camera does to the scene
    view = Footage(view=View(frame=eye, size=(4., 2.), but=(edge,)))
    image = N.ImagePaint(None, footage=view)
    paint(seen, image, "box")
    all_of_it = N.Group(red, edge, seen)
    got = drawn(tmp_path, all_of_it, eye, view, view=all_of_it)
    close(at(got, 0, 0), (1, 0, 0))
    close(at(got, 2, 1), over((0, 1, 0), .5))
    # The view has x -1 to 3 and y -.5 to 1.5 of the scene at x -7 to -3 and y -4 to -2: red ends at x -5 and y -2.5.
    close(at(got, -6.5, -3), (1, 0, 0))
    close(at(got, -4.5, -3), GROUND)
    close(at(got, -6.5, -2.4), GROUND)


@pytest.mark.parametrize("seconds, shift", [(None, 1.), (.2, .4), (.26, .6), (9., 1.8)])
def test_a_view_shows_the_frames_moment_or_the_one_it_states(tmp_path, seconds, shift):
    """A box that goes 2 to the right in a second of 10 frames, by a view of it at frame 5 and 5 above: half a second, or the frame nearest what is stated."""
    from palladion.core.footage import Footage, View
    from palladion.expr import time

    goes, eye, seen = box(-3, -1, -2, 0, (1, 0, 0)), N.Group(), box(-4, 1, 4, 3)
    goes.translation = (2 * time(), 0., 0.)
    view = Footage(view=View(frame=eye, size=(8., 2.)))
    eye.translation = (0., .5, 0.)
    if seconds is not None:
        view.value = seconds
    paint(seen, N.ImagePaint(None, footage=view), "box")
    all_of_it = N.Group(goes, seen)
    got = drawn(tmp_path, all_of_it, eye, view, view=all_of_it, frame=5)
    close(at(got, -1.5, -.5), (1, 0, 0))
    row = got[round(H / 2 - U * 2) - 1, :, 1]  # green is 0 where the box is
    where = np.flatnonzero(np.abs(row - row[0]) > .01)
    assert where[0] == round(W / 2 + U * (-3 + shift)) and where[-1] == round(W / 2 + U * (-2 + shift)) - 1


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


def test_a_segment_with_a_point_that_is_not_finite_is_left_out(tmp_path):
    # 1e39 is no number of 32 bits. The last segment, which would come back to the start, is left out; its line is drawn.
    p = N.Path([0, 1, 1, 3, 4], [(-2, -2), (2, -2), (2, 2), (1e39, 0), (0, 0), (-2, -2)])
    p.fill_color, p.fill_opacity, p.stroke_opacity = (0, 0, 0), 1., 0.
    # A segment in the middle: two runs, each closed by itself, and the close joins the first on behind the last.
    q = N.Path([0, 1, 1, 1, 1, 4], [(3, -2), (4, -2), (4, 1e39), (5, 2), (3, 2)])
    q.fill_color, q.fill_opacity, q.stroke_opacity = (0, 0, 0), 1., 0.
    image = drawn(tmp_path, p, q)
    close(at(image, 1, -1), (0, 0, 0))
    close(at(image, -1, 1), GROUND)
    close(at(image, 3.2, 1), (0, 0, 0))
    close(at(image, 4.8, -1), GROUND)


def test_what_stands_under_a_camera_or_a_tracker_is_drawn(tmp_path):
    label = box(0, 0, 1, 1, (0, 1, 0))
    image = drawn(tmp_path, N.Tracker(label))
    close(at(image, .5, .5), (0, 1, 0))


def test_a_line_whose_width_varies(tmp_path):
    # 4 pixels wide at x = -6 and 12 at x = -2; its side goes through the pixel at x = -4 near 4 pixels up.
    wedge = line([(-6, 0), (-2, 0)], (1, 1, 1), .8, widths=(.5, 1.5))
    lean = 4 / 40  # half the width's growth: the side is the common tangent of the circles
    at_minus_4 = (2 + 20.5 * lean) / math.sqrt(1 - lean**2)
    # A box whose corners are as wide as one another, and one that comes back wider: closed, and with two ends.
    loop = N.Path([0, 1, 1, 1, 4], [(1, -2), (3, -2), (3, 0), (1, 0)], widths=(1., 1., 3., 1.))
    loop.stroke_color, loop.stroke_opacity, loop.stroke_width, loop.fill_opacity = (0, 0, 0), 1., .4, 0.
    horn = line([(5, -2), (7, -2), (7, 0), (5, -2)], (0, 0, 0), .4, widths=(.5, 1., 1., 2.), cap="round")
    # No length: a dot of its largest width.
    dot = line([(5, 3), (5, 3)], (0, 0, 0), 1., widths=(.5, 2.), cap="round")
    # Half of a wedge: as wide at the cut as it was there.
    half = line([(-6, -3), (-2, -3)], (1, 1, 1), .8, widths=(.5, 1.5))
    half.trim_end = .5
    image = drawn(tmp_path, wedge, loop, horn, dot, half)
    close(at(image, -4.1, -2.8), (1, 1, 1))
    close(at(image, -4.1, -2.5), GROUND)
    close(at(image, -4, -2.8), GROUND)
    close(at(image, -4, .2), (1, 1, 1))
    up = [at(image, -4, .1 * k)[0] for k in range(8)]  # one column: what it covers above the middle
    covered = sum((v - GROUND[0]) / (1 - GROUND[0]) for v in up)
    assert covered == pytest.approx(at_minus_4, abs=2e-3)
    close(at(image, .8, -2.2), (0, 0, 0))  # the outer corner of a miter where it closes
    close(at(image, .7, -2.2), GROUND)
    close(at(image, 5, 3.8), (0, 0, 0))
    close(at(image, 5, 4.1), GROUND)
    close(at(image, 4.7, -2.1), (0, 0, 0))  # the wide end, round the point where the horn began narrow


def test_what_is_not_drawn_is_named(tmp_path):
    # A soft edge about a picture that is not blurred.
    lamp = box(-1, -1, 1, 1)
    lamp.group_part = fb.Part.Source
    p = edged(box(-1, -1, 1, 1), .5)
    p.add(picture := N.SoftPicture(lamp))
    p.fill_paint = N.PaintUse(picture)
    assert "soft edge" in refused(tmp_path, lamp, p)
    # What is done to the whole frame.
    assert "a finish on the whole frame" in refused(tmp_path, box(-1, -1, 1, 1), finish={"contrast": 1.2})


def edged(p, soft, *places, colors=(), light=None, strength=0., **kw):
    e = N.Edge(**kw)
    e.soft = soft
    for x, y, share in places:
        e.add(at := N.EdgePlace())
        at.translation, at.soft = (x, y, 0.), share
    if colors:
        e.add(stop_list(colors))
    grain(e, light, strength, p)
    p.add(e)
    p.edge = e
    return p


def grain(user, light, strength, holder=None):
    """A grain of one lightness all over."""
    if light is not None:
        (holder or user).add(image := N.ImagePaint(np.full((2, 2, 4), (light + 20, light - 20, light, 255), np.uint8), wrap=("repeat", "repeat")))
        user.grain, user.strength = N.PaintUse(image), strength


def straight(t):
    """What of the kernel (1 - r^2)^2 lies past a straight outline at depth t, -1/2 to 1/2 of its width."""
    x = np.linspace(-1, 1, 200001)
    f = np.maximum(1 - x * x, 0)**2.5
    behind = np.concatenate([[0], np.cumsum((f[1:] + f[:-1]) / 2)])
    return 1 - np.interp(2 * np.asarray(t), x, behind / behind[-1])


ACROSS = (np.arange(200) + .5) / 2000  # points of a pixel, from its left


def test_a_soft_edge_is_a_round_kernels_share(tmp_path):
    # Its right side at x = 1, 2 wide; a corner there at (1, 2). Two that hang on nothing else: one stretched, one by a third places.
    half = edged(box(-7, -3, 1, 2), 2.)
    image = drawn(tmp_path, half)
    for x in (-.3, 0, .5, .9, 1, 1.4, 1.9, 2.1):
        close(at(image, x, -.5), over((1, 1, 1), np.mean(straight((x + ACROSS - 1) / 2))))
    # About the corner a point sees a quarter of its disc: the mean of the four pixels there is that but for what bends.
    corner = np.mean([at(image, x, y)[0] for x in (.9, 1) for y in (1.9, 2)])
    assert abs(corner - over((1, 1, 1), .25)[0]) < 2e-3


def test_a_soft_edge_is_round_on_the_frame_and_as_wide_as_its_places_say(tmp_path):
    wide = edged(box(-1.5, -12, 0, 12), .5)
    wide.scale = (4., 1., 1.)  # of the same area: a disc twice as wide
    image = drawn(tmp_path, wide)
    for x in (-.4, -.1, 0, .3):
        close(at(image, x, 0), over((1, 1, 1), np.mean(straight(x + ACROSS))))
    image = drawn(tmp_path, edged(box(-7, -20, 0, 20), 1., (0, 3, 2.), (0, -3, 0)))
    y = .5 + ACROSS[:, None]
    near, far = 1 / (ACROSS**2 + (y - 3)**2), 1 / (ACROSS**2 + (y + 3)**2)
    close(at(image, 0, .5), over((1, 1, 1), np.mean(straight(ACROSS / (2 * near / (near + far))))))
    close(at(image, 0, -3.1), over((1, 1, 1), 0), atol=2e-3)
    close(at(image, -.1, -3.1), over((1, 1, 1), 1), atol=2e-3)


def test_colours_across_an_edge(tmp_path):
    p = edged(box(-7, -20, 0, 20, (1, .5, 1)), 2., colors=((0, (1, 1, 1), 1), (.5, (1, .5, 0), .8), (1, (0, 0, 0), .4)), ends=(-.5, .5))
    image = drawn(tmp_path, p)
    close(at(image, -3, 0), (1, .5, 1))
    for x in (-.9, -.5, .3, .9):
        t = (x + ACROSS) / 2 + .5
        alpha = np.interp(t, (0, .5, 1), (1, .8, .4))
        color = [np.interp(t, (0, .5, 1), c) for c in ((1, 1, 0), (.5, .25, 0), (1, 0, 0))]
        close(at(image, x, 0), [np.mean(a * alpha + g * (1 - alpha)) for a, g in zip(color, GROUND)])
    close(at(image, 1, 0), GROUND)  # past the end nothing, though the last stop isn't clear


def test_a_grain_moves_the_depth(tmp_path):
    g = 178 / 255
    image = drawn(tmp_path, edged(box(-7, -20, 0, 20), 2., light=178, strength=.4))
    for x in (-.9, -.5, .1, .3):
        t = np.clip(((x + ACROSS) / 2 + .4 * (g - .5)) / .6, -.5, .5)
        close(at(image, x, 0), over((1, 1, 1), np.mean(straight(t))))
    image = drawn(tmp_path, edged(box(-7, -20, 0, 20), 2., light=178, strength=1.))
    ends = 2 * (.5 - g)  # -0.396: hard there
    close(at(image, -.5, 0), (1, 1, 1))
    close(at(image, -.3, 0), GROUND)
    close(at(image, -.4, 0), over((1, 1, 1), (ends + .4) / .1))


def test_a_grain_between_a_gradients_colours(tmp_path):
    g = 178 / 255
    for strength in (.4, 1.):
        fill = gradient((.25, (0, 0, 0), 1), (.75, (1, .5, 0), 1), ends=((-4, 0, 0), (4, 0, 0)))
        grain(fill, 178, strength)
        image = drawn(tmp_path, paint(box(-4, -1, 4, 1), fill))
        for x in (-3, -1.9, -1, -.8, -.7, 0, 1.2, 1.9, 3):
            f = np.clip((x + ACROSS + 2) / 4, 0, 1)
            f = np.clip(.5 + (f - .5 + .4 * (g - .5)) / .6, 0, 1) if strength < 1 else (f + g >= 1) * 1.
            close(at(image, x, 0), np.mean(f) * np.array((1, .5, 0)), atol=2e-4 if strength < 1 else 6e-3)
    # A way that ends at a hard stop ends in its own colour.
    fill = gradient((0, (0, 0, 0), 1), (.5, (1, 1, 1), 1), (.5, (1, 0, 0), 1), (1, (0, 0, 1), 1), ends=((-4, 0, 0), (4, 0, 0)))
    grain(fill, 178, 1.)
    image = drawn(tmp_path, paint(box(-4, -1, 4, 1), fill))
    for x, color in ((-3, (0, 0, 0)), (-1, (1, 1, 1)), (1, (1, 0, 0)), (3, (0, 0, 1))):
        close(at(image, x, 0), color)


def test_a_group_apart_fades_as_one_picture(tmp_path):
    both = N.Group(box(-2, -1, 1, 1, (1, 0, 0)), box(-1, -1, 2, 1, (0, 1, 0)))
    both.isolate, both.opacity = True, .5
    above = N.Group(both)
    above.opacity = .5
    image = drawn(tmp_path, above)
    close(at(image, 0, 0), over((0, 1, 0), .25))  # the red doesn't show through
    close(at(image, -1.5, 0), over((1, 0, 0), .25))


PICTURE = np.array([[[255, 0, 0, 255], [0, 255, 0, 255], [0, 0, 255, 255], [255, 255, 255, 255]],
                    [[0, 0, 0, 255], [51, 102, 153, 128], [255, 255, 0, 0], [0, 255, 255, 255]],
                    [[17, 34, 51, 255], [68, 85, 102, 255], [119, 136, 153, 255], [170, 187, 204, 255]]], dtype=np.uint8)


def shown(p, *args, place=None, unit="user", **kw):
    image = N.ImagePaint(*args, **kw)
    p.add(image)
    p.fill_paint = N.PaintUse(image, place, unit)
    return p


def pixel_over(rgba, below=GROUND, alpha=1.):
    return over([v / 255 for v in rgba[:3]], alpha * rgba[3] / 255, below)


def test_an_image_on_the_pixel_grid_shows_its_own_bytes(tmp_path):
    # Four pixels by three, 0.4 x 0.3, its first row on top; beyond it the edge's pixels, or itself again or mirrored.
    pad = shown(box(-1, -1, 1, 1), PICTURE, place=(.4, 0, 0, .3, 0, 0))
    again = shown(box(2, -1, 4, 1), PICTURE, place=(.4, 0, 0, .3, 2, 0), wrap=("repeat", "reflect"), pixelated=True)
    veil = shown(box(-4, -1, -2, 1, (1, .5, 0)), PICTURE, place=(.4, 0, 0, .3, -4, 0), tinted=True)
    veil.fill_opacity = .5
    image = drawn(tmp_path, pad, again, veil)
    for row in range(3):
        for column in range(4):
            x, y = .1 * column, .1 * (2 - row)
            close(at(image, x, y), pixel_over(PICTURE[row, column]))
            close(at(image, 2 + x + .4, y), pixel_over(PICTURE[row, column]))
            close(at(image, 2 + x + 1.2, y - .3), pixel_over(PICTURE[2 - row, column]))
            close(at(image, -4 + x, y), over((1, .5, 0), .5 * PICTURE[row, column, 3] / 255))
    close(at(image, .7, .1), pixel_over(PICTURE[1, 3]))
    close(at(image, -.5, .8), pixel_over(PICTURE[0, 0]))


def cubic(t):
    """Catmull and Rom's weights by the distance from a pixel's centre."""
    t = np.abs(t)
    return np.where(t < 1, 1.5 * t**3 - 2.5 * t**2 + 1, np.where(t < 2, -.5 * t**3 + 2.5 * t**2 - 4 * t + 2, 0))


def smooth(u, v):
    """PICTURE at (u, v) in its pixels, premultiplied; its edges go on."""
    flat = PICTURE / 255.
    flat = np.concatenate([flat[..., :3] * flat[..., 3:], flat[..., 3:]], -1)
    row, column = np.arange(-20, 24), np.arange(-20, 24)
    whole = flat[np.clip(row, 0, 2)][:, np.clip(column, 0, 3)]
    c = np.einsum("...i,...j,ijk->...k", cubic(v[..., None] - row - .5), cubic(u[..., None] - column - .5), whole)
    alpha = np.clip(c[..., 3:], 0, 1)
    return np.concatenate([np.clip(c[..., :3], 0, alpha), alpha], -1)


def test_an_image_larger_and_smaller_than_its_pixels(tmp_path):
    large = shown(box(-4, 0, 0, 3), PICTURE, unit="box")  # ten of the frame's pixels to one of its own
    small = shown(box(1, 0, 2, 1), PICTURE, place=(.15, 0, 0, .1, 1, 0))  # 8/3 of its pixels across to one, and 3 down
    squares = shown(box(3, 0, 5, 1), PICTURE, place=(.15, 0, 0, .1, 3, 0), pixelated=True)
    image = drawn(tmp_path, large, small, squares)
    one = lambda c: c[:3] + (1 - c[3]) * np.array(GROUND)
    for i, j in [(0, 0), (7, 12), (14, 14), (22, 17), (39, 29)]:  # a pixel right, and down from the top
        close(at(image, -4 + i / 10, 3 - (j + 1) / 10), one(smooth(np.array((i + .5) / 10), np.array((j + .5) / 10))))
    along = lambda s: (np.arange(400) + .5) / 400 * s - s / 2
    for i in range(3):
        u, v = np.meshgrid((i + .5) * 8 / 3 + along(math.sqrt((8 / 3)**2 - 1)), 1.5 + along(math.sqrt(8.)))
        close(at(image, 1 + i / 10, 0), one(smooth(u, v).mean((0, 1))), 1e-3)
    # Of the pixelated one's top pixel each row has a third, its first column 3/8, 3/8 the next and 2/8 the third.
    flat = np.concatenate([PICTURE[..., :3] / 255. * (PICTURE[..., 3:] / 255.), PICTURE[..., 3:] / 255.], -1)
    close(at(image, 3, 0), one(np.einsum("ijk,j->k", flat, [3 / 8, 3 / 8, 2 / 8, 0]) / 3))


def erfs(x, sigma):
    """The share of a Gaussian about each of `x` that lies below 0."""
    return np.array([.5 * math.erfc(v / sigma / math.sqrt(2)) for v in x])


def spread(x, y, sigma, half=1.):
    """A square of twice `half` about (0, 0), blurred: its mean over the pixel whose lower left corner is (x, y)."""
    at = (np.arange(200) + .5) / 200 / U
    along = lambda p: np.mean(erfs(p + at - half, sigma) - erfs(p + at + half, sigma))
    return along(x) * along(y)


def test_a_blurred_picture_is_its_source_spread_where_it_lies(tmp_path):
    lamp = box(-1, -1, 1, 1, (1, 0, 0))
    lamp.translation, lamp.opacity = (-5., 1., 0.), .5
    soft = N.SoftPicture(lamp, mix="srgb")
    soft.blur_sigma = (.3, .3)
    glow = N.WholePicture(soft, soft)
    glow.translation, glow.fill_opacity = (1., 0., 0.), 1.  # where the user stands is no matter: a picture lies where its source lies
    hidden = N.Group(box(-1, -1, 1, 1, (1, 1, 0)))
    hidden.opacity = .5
    hidden.group_part = fb.Part.Source
    hidden.translation, hidden.scale = (4., 1., 0.), (2., 2., 1.)
    shade = N.SoftPicture(hidden, tinted=True, inverse=True)
    shade.blur_sigma = (.2, .2)
    inner = box(2, -1, 6, 3, (0, 0, 1))
    inner.add(shade)
    inner.fill_paint = N.PaintUse(shade)
    image = drawn(tmp_path, glow, lamp, hidden, inner)
    a = .5 * spread(1.1, 0, .3)
    close(at(image, -3.9, 1), over((1, 0, 0), a))
    a = .5 * spread(1., -1.2, .3)
    close(at(image, -4, -.2), over((1, 0, 0), a))
    close(at(image, 4, 1), GROUND)
    a = .5 * (1 - spread(1.7, .5, .4, half=2.))  # twice as large, and so is its blur; the fade is on what is painted
    close(at(image, 5.7, 1.5), over((0, 0, 1), a))
    close(at(image, 6.2, 1.5), GROUND)


def test_a_picture_blurred_along_one_axis(tmp_path):
    # As a lamp's streak: along x of the source, which is turned by a quarter here, so up and down in the frame.
    lamp = box(-1, -1, 1, 1, (1, 0, 0))
    lamp.group_part = fb.Part.Source
    lamp.translation, lamp.rotation = (-5., .03, 0.), (0., 0., math.sqrt(.5), math.sqrt(.5))
    soft = N.SoftPicture(lamp, mix="srgb")
    soft.blur_sigma = (.3, 0.)
    glow = N.WholePicture(soft, soft)
    glow.fill_opacity = 1.
    image = drawn(tmp_path, glow, lamp)
    at_x = (np.arange(200) + .5) / 200 / U
    up = lambda y: np.mean(erfs(y - .03 + at_x - 1, .3) - erfs(y - .03 + at_x + 1, .3))
    for y in (0., .9, 1.2, 1.9):
        close(at(image, -5, y), over((1, 0, 0), up(y)))
        close(at(image, -4.1, y), over((1, 0, 0), up(y)))
        close(at(image, -4, y), GROUND)


def test_a_paint_is_opaque_to_an_inverse_picture(tmp_path):
    # Beside one another, each the source of an inverse picture that isn't blurred, which paints all of a blue box but where it is.
    def faint():
        p = box(-1, -1, 1, 1, (1, 0, 0), .3)
        return p

    fades = N.Group(faint())
    fades.opacity = .5
    glass = paint(box(-1, -1, 1, 1), gradient((0, (1, 1, 1), .2), (1, (1, 1, 1), .6), ends=((-1, 0, 0), (1, 0, 0))))
    halo = paint(box(-1, -1, 1, 1, opacity=.5), gradient((0, (1, 1, 1), 0), (1, (1, 1, 1), .4), ends=((-1, 0, 0), (1, 0, 0))))
    washed = edged(faint(), .4, colors=((0, (0, 0, 0), .2), (1, (0, 0, 0), .1)))
    shown_ = []
    for k, source in enumerate((faint(), fades, glass, halo, washed)):
        source = N.Group(source)
        source.group_part = fb.Part.Source
        source.translation = (3. * k - 6, 0., 0.)
        less = N.SoftPicture(source, tinted=True, inverse=True)
        around = box(3 * k - 7.4, -1.4, 3 * k - 4.6, 1.4, (0, 0, 1))
        around.add(less)
        around.fill_paint = N.PaintUse(less)
        shown_ += [source, around]
    image = drawn(tmp_path, *shown_)
    close(at(image, -6, 0), GROUND)
    close(at(image, -3, 0), over((0, 0, 1), .5))
    close(at(image, .5, 0), GROUND)
    for x in (2.2, 3, 3.7):
        close(at(image, x, 0), over((0, 0, 1), 1 - (x + .05 - 2) / 2))
    close(at(image, 6, 0), GROUND)
    close(at(image, 7, 0), over((0, 0, 1), 1 - np.mean(straight(ACROSS / .4))))


def test_a_picture_that_is_not_blurred_is_sharp(tmp_path):
    lamp = N.Group(box(-1, -1, 1, 1, (1, 0, 0)), box(0, -1, 2, 1, (0, 1, 0)), line([(-1, 0), (0, 0)], (1, 1, 1), .4))
    lamp.group_part, lamp.opacity = fb.Part.Source, .5
    soft = N.SoftPicture(lamp)
    seen = box(-1, -1, 1, 0, (0, 0, 0))
    seen.add(soft)
    seen.fill_paint, seen.fill_opacity = N.PaintUse(soft), .5
    less = N.SoftPicture(lamp, tinted=True, inverse=True)
    around = box(-1, -3, 3, .5, (0, 0, 1))
    around.add(less)
    around.fill_paint = N.PaintUse(less)
    around.z_index = -1.
    beside = N.Group(around)
    beside.translation = (4., 0., 0.)  # the picture stays where its source lies
    image = drawn(tmp_path, lamp, seen, beside)
    close(at(image, 3, 0), over((0, 0, 1), .5))  # the source's fade is on what is painted
    close(at(image, -.5, -.5), over((1, 0, 0), .25))
    close(at(image, .5, -.5), over((0, 1, 0), .25))  # as one: the red doesn't show through
    close(at(image, -.5, -.2), over((1, 1, 1), .25))
    close(at(image, -.5, .1), GROUND)


def test_the_lines_of_a_lattice_under_a_camera(tmp_path):
    ink = (1, 1, 1)
    plane = N.LatticeLines(step=(1., 1.), first=(-2, -9), last=(2, 9), domain_min=(-2., -9.), domain_max=(2., 9.), ratios=(2,))
    plane.stroke_color, plane.stroke_opacity, plane.stroke_width = ink, 1., .4
    camera = N.Group(plane)
    camera.scale, camera.stroke_scale = (2.5, 2.5, 1.), 7.  # the camera's own scale of strokes is no matter to a lattice
    image = drawn(tmp_path, camera, view=camera)
    # A unit is 25 pixels, so lines half a unit apart (12.5 pixels) stand a frame unit apart and are the main level; those
    # between them have the weight log2(2.5 / 2). Row 41 lies between two horizontal lines.
    w = np.log2(1.25)
    row = image[41]
    close(row[80], ink)
    close(row[81], ink)
    close(row[82], GROUND)
    close(row[92], ink)  # the line at 92.5 is 4 wide
    half = .5 * 4 * w
    close(row[86], over(ink, w * (min(87, 86.25 + half) - 86)))
    close(row[85], over(ink, w * (86 - (86.25 - half))))
    close(row[130], ink)
    close(row[136], GROUND)  # past the range there are none
    close(row[142], GROUND)


def test_a_lattice_pressed_flat_is_named(tmp_path):
    plane = N.LatticeLines(step=(1., 1.), first=(-2, -2), last=(2, 2), domain_min=(-2., -2.), domain_max=(2., 2.))
    plane.stroke_color, plane.stroke_opacity, plane.stroke_width = (1, 1, 1), 1., .4
    plane.scale = (1., 0., 1.)
    assert "pressed flat" in refused(tmp_path, plane)
    gone = N.LatticeLines(step=(1., 1.), first=(-2, -2), last=(2, 2), domain_min=(-2., -2.), domain_max=(2., 2.))
    gone.stroke_color, gone.stroke_opacity, gone.stroke_width = (1, 1, 1), 1., .4
    gone.scale = (0., 0., 1.)
    close(at(drawn(tmp_path, gone), 0, 0), GROUND)


def test_the_record_holds_traced_curves_wherever_they_are(tmp_path):
    def disc():
        p = N.ParametricCurve(lambda t: (cos(t), sin(t)), (0., 2 * math.pi))
        p.fill_color, p.fill_opacity, p.stroke_opacity = (1, 0, 0), 1., 0.
        return p

    def told(*nodes):
        drawn(tmp_path, *nodes)
        record = json.loads((tmp_path / "out/record.json").read_text())
        return record["traced_curves"], record["traced_departure_pixels"] / (H / 2**16)

    cut = disc()
    cut.group_part = fb.Part.Clip
    close(told(N.Group(box(-2, -2, 2, 2), cut)), (1, 1))
    lamp = disc()
    lamp.group_part, lamp.scale = fb.Part.Source, (.5, .5, 1.)
    soft = N.SoftPicture(lamp)
    seen = box(-2, -2, 2, 2)
    seen.add(soft)
    seen.fill_paint, seen.scale = N.PaintUse(soft, (3., 0., 0., 3., 0., 0.)), (2., 2., 1.)
    close(told(lamp, seen), (1, 3))  # shown three times as large as where it lies


def test_a_sharp_picture_of_an_image_is_read_at_points(tmp_path):
    lamp = shown(box(0, -1, 2, 1), PICTURE, place=(.4, 0, 0, .3, 0, 0))
    lamp.group_part = fb.Part.Source
    soft = N.SoftPicture(lamp)
    seen = box(-3, -3, 3, 3)
    seen.add(soft)
    seen.fill_paint = N.PaintUse(soft)
    image = drawn(tmp_path, lamp, seen)
    u, v = np.meshgrid(1 + (np.arange(200) + .5) / 200, 1 + (np.arange(200) + .5) / 200)
    c = smooth(u, v).mean((0, 1))
    close(at(image, .1, .1), c[:3] + (1 - c[3]) * np.array(GROUND), 1e-3)


def test_a_sharp_picture_that_has_no_size_yet_is_nothing(tmp_path):
    lamp = box(-1, -1, 1, 1, (1, 0, 0))
    lamp.group_part = fb.Part.Source
    soft = N.SoftPicture(lamp)
    seen = box(-2, -2, 2, 2, (0, 0, 0))
    seen.add(soft)
    seen.fill_paint = N.PaintUse(soft)
    grows = N.Group(lamp, seen)
    grows.scale = (0., 0., 1.)
    close(at(drawn(tmp_path, grows), 0, 0), GROUND)


def on_cards(frame, x, y, per_unit=37):
    """Each card at a point of its plane: whether it is lit, and its premultiplied colour and alpha there."""
    out = []
    for text in ran(JUDGE, *frame, "--cards", per_unit, "--local", f"{x},{y}").splitlines():
        assert "definition" not in text, text
        _, kind, *numbers = text.split()
        out.append((kind == "lit", [float(v) for v in numbers]))
    return out


def test_a_card_is_a_picture_in_its_own_plane(tmp_path):
    ink = box(1, -1, 3, 1, (1, 0, 0), .5)
    ink.translation = (.5, 0., 0.)
    rule = line([(-3, 0), (0, 0)], (0, 0, 1), .2)
    rule.scale = (1., 9., 1.)
    paper = N.Group(box(-4, -2, 4, 2, (1, 1, 1)), ink, rule, embedding="planar_in_world", domain="scene")
    paper.translation, paper.scale, paper.opacity = (7., 8., 9.), (2., 2., 2.), .5
    title = box(0, 0, 1, 1, (0, 1, 0))
    sign = N.Group(box(0, 0, 2, 1, (0, 1, 1)), embedding="planar_in_world")
    frame = made(tmp_path, paper, sign, title, N.Camera())
    # Opacity acts on each draw; the paper's own place and scale are its `world`, not its picture's.
    (lit, got), (other, _) = on_cards(frame, 2, 0)
    assert lit and not other
    close(got, [.25 + .75 * .5, .75 * .5, .75 * .5, .25 + .75 * .5])
    (_, inside), _ = on_cards(frame, -2, .09)
    (_, outside), _ = on_cards(frame, -2, .11)
    close(inside, [.25, .25, .75, .75])
    close(outside, [.5] * 4)
    (_, beside), (_, shade) = on_cards(frame, .5, 2.5)[0], on_cards(frame, .5, .5)[1]
    close(beside, [0.] * 4)
    close(shade, [0, 1, 1, 1])
    # On the screen there is the title alone, and a flat frame is refused.
    close([float(v) for v in ran(JUDGE, *frame, "--screen", "84.5,40.5").split()], [0, 1, 0, 1])
    close([float(v) for v in ran(JUDGE, *frame, "--screen", "84.5,50.5").split()], [0.] * 4)
    assert "3D" in ran(EXACT, *frame, "--out", tmp_path / "out", status=3)


def test_what_leaves_its_card_is_named(tmp_path):
    leaves = box(-1, -1, 1, 1)
    leaves.translation = (0., 0., .5)
    frame = made(tmp_path, N.Group(leaves, embedding="planar_in_world"), N.Camera())
    assert "off its card's plane" in ran(JUDGE, *frame, "--cards", 10, "--local", "0,0", status=3)


@pytest.mark.parametrize("aperture", (0., .3))
def test_a_floor_and_who_stands_on_it(tmp_path, aperture):
    """The floor is a plan, half a unit of the world for one drawn, 1.5 under the eye: its place (x, y) is seen at
    (10 x / z, -30 / z), z = 10 + (y + 3) / 2 ahead."""
    start = TimePoint(0)
    floor, cover, boy = N.Group(box(-6, -4, 6, 17, (1, 0, 0))), N.Group(box(-6, 1, 0, 7, (0, 0, 1))), N.Group(box(1, -4, 2, 0, (0, 1, 0)))
    floor.world, floor.distance = (N.WorldLayer(start, plane="in_plan", anchor=(0, -3)),), 10.
    floor.plane_turn = (-math.sqrt(.5), 0., 0., math.sqrt(.5))
    cover.world = (N.WorldLayer(start, plane="in_plan", on=floor, lies=True),)
    boy.world, boy.distance = (N.WorldLayer(start, on=floor),), 11.
    for layer in (floor, cover, boy):
        layer.world_choice = 1
    camera = N.Camera()
    camera.vertical_fov, camera.translation = 2 * math.atan(4.5 / 20), (0., 0., 20.)
    camera.aperture, camera.focus_distance = aperture, 14.
    view = N.Group(floor, cover, boy)
    image = drawn(tmp_path, camera, view, view=view)
    if aperture:  # out of focus: that the judge agrees is all
        return
    close(at(image, -4, -2.9), (1, 0, 0))  # z = 10.3
    close(at(image, -4, -2.3), (0, 0, 1))  # z = 13.3
    close(at(image, -1, -1.9), (1, 0, 0))  # z = 15.8
    close(at(image, -4, -1.3), GROUND)  # it ends at z = 20
    close(at(image, 1.5, -.5), (0, 1, 0))
    close(at(image, 1.5, -3.2), (0, 1, 0))  # there the floor, 9.4 ahead, is nearer than he is


def test_where_a_floor_passes_a_wall_nothing_shows_through(tmp_path):
    """A floor whose far end passes under an upright wall 15.2 ahead: a pixel is the one or the other all over."""
    start = TimePoint(0)
    floor, wall = N.Group(box(-6, -4, 6, 17, (1, 0, 0))), N.Group(box(-8, -4, 8, 4, (0, 0, 1)))
    floor.world, floor.distance = (N.WorldLayer(start, plane="in_plan", anchor=(0, -3)),), 10.
    floor.plane_turn = (-math.sqrt(.5), 0., 0., math.sqrt(.5))
    wall.world, wall.distance = (N.WorldLayer(start),), 15.2
    floor.world_choice = wall.world_choice = 1
    camera = N.Camera()
    camera.vertical_fov, camera.translation = 2 * math.atan(4.5 / 20), (0., 0., 20.)
    view = N.Group(floor, wall)
    image = drawn(tmp_path, camera, view, view=view)
    # The floor is so far ahead where it is seen at -30 / 15.2, so many rows down: above that the wall covers it.
    down = H / 2 + 30 / 15.2 * U
    share, light = down - 64, lambda v: 1.055 * v ** (1 / 2.4) - .055
    assert 0 < share < 1
    close(image[63, W // 2], (0, 0, 1))
    close(image[64, W // 2], (light(1 - share), 0, light(share)))
    close(image[65, W // 2], (1, 0, 0))


def test_a_node_painted_beside_another(tmp_path):
    # A sword of two parts, faded as one, goes between a palm and its thumb.
    palm, thumb = box(-6, 1, -3, 3, (1, 1, 1)), box(-5, 1, -4, 3, (0, 0, 1))
    sword = N.Group(box(-7, 1, -4.5, 3, (1, 0, 0)), box(-7, 1, -5.5, 3, (0, 1, 0)), key="sword")
    sword.isolate, sword.opacity, sword.z_index = True, .5, 7
    hand = N.Group(palm, thumb)
    sword.paint_order = sword.beside(thumb, behind=True)
    # It shows as the group does in which it stands, and keeps what fades the one that it left.
    a, c = box(-1, 1, 1, 3, (1, 0, 0)), box(0, 1, 2, 3, (0, 1, 0))
    picture, own = N.Group(a), N.Group(c)
    picture.layer_opacity = own.layer_opacity = .5
    c.paint_order = c.beside(a)
    # What holds both fades it once, whether its place is in a group of its own or it comes from one.
    h, k = box(3, 1, 5, 3, (1, 0, 0)), box(4, 1, 6, 3, (0, 1, 0))
    into, out = N.Group(h), N.Group(k)
    into.isolate = out.isolate = True
    k.paint_order = k.beside(h)
    both = N.Group(out, into)
    both.opacity = .5
    m, n = box(3, -3, 5, -1, (1, 0, 0)), box(4, -3, 6, -1, (0, 1, 0))
    left = N.Group(n)
    left.isolate = True
    n.paint_order = n.beside(m)
    open_one = N.Group(left, N.Group(m))
    open_one.opacity = .5
    # A hidden node keeps the place.
    gone, seen, last = box(-6, -3, -4, -1), box(-6, -3, -4, -1, (1, 0, 0)), box(-6, -3, -5, -1, (0, 0, 1))
    gone.visible = 0
    last.paint_order = last.beside(gone)
    image = drawn(tmp_path, sword, hand, own, picture, both, open_one, last, gone, seen)
    close(at(image, -6.5, 2), over((0, 1, 0), .5))
    close(at(image, -5.8, 2), over((0, 1, 0), .5, (1, 1, 1)))
    close(at(image, -5.2, 2), over((1, 0, 0), .5, (1, 1, 1)))
    close(at(image, -4.8, 2), (0, 0, 1))
    close(at(image, .5, 2), over((.5, .5, 0), .5))
    close(at(image, 1.5, 2), over((0, 1, 0), .25))
    close(at(image, 4.5, 2), over((0, 1, 0), .5))
    close(at(image, 5.5, 2), over((0, 1, 0), .5))
    close(at(image, 4.5, -2), over((0, 1, 0), .5, over((1, 0, 0), .5)))
    close(at(image, -5.5, -2), (1, 0, 0))


def between(values, says, x):
    """What samples at 0, 1, 2 ... are at `x`, by the words of common.fbs SamplesBetween, both ends held."""
    v = np.asarray(values, float)
    x = np.clip(np.asarray(x, float), 0, len(v) - 1)
    k = np.minimum(np.floor(x).astype(int), len(v) - 2)
    a, b, f = v[k], v[k + 1], x - k
    if says == "nearest":
        return np.where(f < .5, a, b)
    if says == "straight":
        return a + f * (b - a)
    d = np.diff(v)

    def slope(i):
        """Half of the two steps beside it, held to three times the flatter side's. A level step is a round top only if the numbers
        turn back after it, and else a hold. A step that isn't there doesn't count."""
        if i in (0, len(d)):
            return d[min(i, len(d) - 1)]
        left, right = d[i - 1], d[i]
        before, after = d[i - 2] if i > 1 else 0, d[i + 1] if i + 1 < len(d) else 0
        most = 3 * min(max(abs(left), abs(before) if before * right < 0 else 0), max(abs(right), abs(after) if after * left < 0 else 0))
        return np.clip((left + right) / 2, -most, most)

    slopes = np.array([slope(i) for i in range(len(v))])
    m, n = slopes[k], slopes[k + 1]
    # Hermite's four, which are the page's cubic otherwise written.
    return (2 * f**3 - 3 * f**2 + 1) * a + (f**3 - 2 * f**2 + f) * m + (3 * f**2 - 2 * f**3) * b + (f**3 - f**2) * n


@pytest.mark.parametrize("says", ("curve", "straight", "nearest"))
@pytest.mark.parametrize("held_in", ("table", "grid"))
def test_a_drawing_over_samples_is_between_them_as_the_package_says(tmp_path, says, held_in):
    # A slope that is held, a round top of two samples, a hold of two, and a valley.
    heights, shades, left = [0, .2, 3, 3, 1, 1, .5, 2, 0], [.1, .9, .3, .4], -2.53

    def read(values):
        if held_in == "table":
            table = SampledTable(0, len(values) - 1, values, corners=says == "straight", smooth=says != "nearest")
            return lambda x: sampled(table, x)
        grid = SampledField(Axis(len(values), 0., 1.))
        grids.append(grid)
        how = dict(kind="whole") if says == "nearest" else dict(between=says)
        return grid.constant("v", np.asarray(values, np.int32 if says == "nearest" else float), **how) and grid.column("v").at

    # The area under the graph; of steps, at which a curve is broken off, its line; and a box as opaque as the samples say at a
    # moment. A grid's nearest are whole numbers.
    by = 10 if held_in == "grid" and says == "nearest" else 1
    grids = []
    height, shade = read([by * v for v in heights]), read([by * v for v in shades])
    area = N.ParametricCurve(lambda t: (t + left, height(t) / by), (0., float(len(heights) - 1)))
    if says == "nearest":
        area.stroke_color, area.stroke_opacity, area.stroke_width, area.fill_opacity = (1., 1., 1.), 1., .2, 0.
    else:
        area.fill_color, area.fill_opacity, area.stroke_opacity = (1., 1., 1.), 1., 0.
    moment = box(-7, -4, -5, -3)
    moment.fill_opacity = shade(4 * time()) / by
    image = drawn(tmp_path, *grids, area, moment, frame=4)  # .4 s: at 1.6 of the shades

    close(at(image, -6, -3.5), over((1, 1, 1), between(shades, says, 1.6)))
    x = (np.arange(W * 500) + .5) / 500 / U - W / 2 / U
    inside, graph = (x > left) & (x < left + len(heights) - 1), between(heights, says, x - left)
    covered = ((image - GROUND) / (1 - np.asarray(GROUND)))[: H // 2 + 1]
    if says == "nearest":
        y = (H / 2 - np.arange(H // 2 + 1) - .5) / U
        want = (inside & (abs(y[:, None] - graph) < .1)).reshape(-1, W, 500).mean(2)
        close(covered, np.repeat(want[..., None], 3, 2), .005)
    else:
        want = np.where(inside, graph, 0).reshape(W, 500).mean(1) * U
        close(covered.sum(0), np.repeat(want[:, None], 3, 1), .02)
