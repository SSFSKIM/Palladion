"""Lines in space by the author's words: a curve or a line that is drawn, or is light of its own, as wide on the screen wherever
it stands, and a part of a curve."""

import math

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.animation.tests import golden
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.core import Lines, Surface, Tracker
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.values import is_expr
from palladion.paint.node import SharePart
from palladion.theme.colors import color, srgb_to_linear

from .test_axes import _Now, drawn  # noqa: F401

FPS = 10
SHOWN = Tracker.DOMAINS["display"]


def helix(t):
    return X.cos(t), X.sin(t), t / 4


def column(thing, name="place") -> np.ndarray:
    """What the table of a line says, a row each."""
    t = thing.node.table
    c = next(c for c in t.columns if c.name == name)
    if c.values is not None:
        return c.values
    rows = np.arange(t.rows, dtype=float)
    return np.stack([np.broadcast_to(np.asarray([_Now().value(X.substitute((e,), {0: X.const(float(r))})[0], None) for r in rows],
                                                float), (t.rows,)) for e in c.formula], 1)


def trims(thing) -> tuple:
    """The shares it is drawn between, as the scene starts."""
    def leaf(e):
        return X.const(float(np.ravel(e.owner.node.base(e.owner.node.property_names()[e.owner.property]))[e.owner.component])) if e.op == X.Op.Read else None

    return tuple(float(_Now().value(e, None)) for e in X.replace_leaves([X.lift(thing.node.base(p)) for p in ("trim_start", "trim_end")], leaf))


def refused(match, error=DiagnosticError):
    return pytest.raises(error, match=match)


class Film:
    def __init__(self, exe, tmp_path):
        self.exe, self.tmp, self.scene = exe, tmp_path, P.Scene(fps=FPS)

    def look(self, key, *props) -> np.ndarray:
        """The numbers of each property at every frame."""
        ev = golden.Evaluated(self.exe, self.scene, self.tmp)
        return np.array([[v for p in props for v in np.ravel(ev.prop(key, p, f))] for f in range(len(ev.frames))])


@pytest.fixture
def film(pld_ir, tmp_path):  # noqa: F811
    return Film(pld_ir, tmp_path)


# -- what each word makes ------------------------------------------------------------------------------------------------------
def test_a_curve_is_a_drawing_in_its_very_colour_as_wide_everywhere():
    c = P.Curve3D(helix, (0, 6), color=P.RED)
    n = c.node
    assert isinstance(n, Lines) and n.domain == SHOWN and n.width_in == fb.LineWidth.Frame and n.covers and n.most_smear == 3
    assert n.base("stroke_color") == pytest.approx(tuple(P.RED)) and n.base("stroke_width") == pytest.approx(.04)
    assert c.get_color() == P.RED and c.get_stroke_width() == 4 and c.unlit and not c.casts_shadows
    assert P.Curve3D(helix, (0, 6), stroke_width=2.5).node.base("stroke_width") == pytest.approx(.025)
    at = column(c)
    assert at[0] == pytest.approx((1, 0, 0)) and at[-1] == pytest.approx((math.cos(6), math.sin(6), 1.5))
    assert c.width == pytest.approx(2, abs=1e-3) and c.height == pytest.approx(1.5)


def test_with_a_light_of_its_own_it_is_light():
    c = P.Curve3D(helix, (0, 6), color=P.BLACK, emission=P.YELLOW, emission_strength=4)
    n = c.node
    assert isinstance(n, Lines) and n.domain != SHOWN and n.most_smear == 0 and not c.unlit
    assert n.base("emission") == pytest.approx(tuple(4 * v for v in srgb_to_linear(color(P.YELLOW))))
    assert c.emission == P.YELLOW and c.emission_strength == 4
    c.set(emission_strength=2)
    assert n.base("emission") == pytest.approx(tuple(2 * v for v in srgb_to_linear(color(P.YELLOW))))
    c.emission = None
    assert n.domain == SHOWN and n.most_smear == 3 and c.emission is None
    c.set(emission=P.BLUE)
    assert n.domain != SHOWN and c.emission == P.BLUE


def test_with_a_thickness_it_is_a_tube_and_lit():
    c = P.Curve3D(helix, (0, 6), thickness=.05)
    assert isinstance(c.node, Surface) and c.casts_shadows and c.roughness == .5 and not c.unlit
    assert isinstance(P.Curve3D(helix, (0, 6), .05).node, Surface)
    assert isinstance(P.Curve3D([(0, 0, 0), (1, 0, 0), (1, 1, 1)], thickness=.05, roughness=.2).node, Surface)


def test_a_line_is_the_cylinder_of_manim_unless_it_has_a_strokes_width():
    assert isinstance(P.Line3D((0, 0, 0), (0, 0, 2)).node, Surface)
    line = P.Line3D((0, 0, 0), (0, 2, 0), stroke_width=3, color=P.BLUE)
    n = line.node
    assert isinstance(n, Lines) and n.base("stroke_width") == pytest.approx(.03) and n.table.rows == 32
    assert line.get_start() == pytest.approx((0, 0, 0)) and line.get_end() == pytest.approx((0, 2, 0))
    assert (line.width, line.depth, line.height) == pytest.approx((0, 2, 0), abs=1e-9)
    glows = P.Line3D((0, 0, 0), (0, 2, 0), stroke_width=3, emission=P.YELLOW, opacity=.5)
    assert glows.node.domain != SHOWN and glows.get_opacity() == .5
    v = P.ValueTracker(2)
    grows = P.Line3D((0, 0, 0), (0, 0, v.value), stroke_width=3)
    assert float(_Now().value(X.lift(grows.get_end()[2]), None)) == pytest.approx(2)
    assert float(_Now().value(X.lift(grows.get_center()[2]), None)) == pytest.approx(1)


def test_a_long_straight_line_takes_several_rows():
    assert P.Curve3D(lambda t: (t, 0, 0), (0, 9)).node.table.rows >= 32
    p = column(P.Curve3D([(0, 0, 0), (9, 0, 0), (9, .1, 0)], smooth=False))
    assert np.linalg.norm(np.diff(p, axis=0), axis=1).max() <= 9.1 / 31
    assert any(np.allclose(q, (9, 0, 0)) for q in p), "a corner stays where it is"


def test_how_it_is_drawn():
    c = P.Curve3D(helix, (0, 6), blend="plus", motion_blur=.25, cap_style="butt")
    assert not c.node.covers and c.motion_blur == .25 and c.node.base("motion_blur") == .25 and c.node.cap == P.Curve3D(
        helix, (0, 6)).set_cap_style("butt").node.cap != P.Curve3D(helix, (0, 6)).node.cap
    assert P.Curve3D(helix, (0, 6)).set_blend("screen").node.covers is False
    c.set_blend("normal")
    c.motion_blur = 1
    assert c.node.covers and c.node.base("motion_blur") == 1
    with refused("multiply", NotImplementedError):
        c.set_blend("multiply")
    with refused("corners", NotImplementedError):
        c.set_joint_type("miter")


def test_what_is_a_surfaces_is_refused_on_a_line_and_named():
    for word, value in dict(roughness=.2, metalness=1, casts_shadows=True).items():
        with refused(f"{word}=.*thickness="):
            P.Curve3D(helix, (0, 6), **{word: value})
        with refused(f"{word}.*thickness="):
            setattr(P.Curve3D(helix, (0, 6)), word, value)
    for word, value in dict(resolution=12, material=object(), normal=object()).items():
        with refused(f"{word}=.*thickness="):
            P.Line3D(stroke_width=2, **{word: value})
    with refused("thickness=.*stroke_width="):
        P.Curve3D(helix, (0, 6), thickness=.1, stroke_width=2)
    with refused("thickness=.*stroke_width="):
        P.Line3D(thickness=.1, stroke_width=2)
    for word, value in dict(blend="plus", motion_blur=0, cap_style="butt").items():
        with refused(f"{word}=.*stroke_width="):
            P.Curve3D(helix, (0, 6), thickness=.1, **{word: value})
        with refused(f"{word}=.*stroke_width="):
            P.Line3D(**{word: value})
    with refused("motion_blur.*stroke_width="):
        P.Curve3D(helix, (0, 6), thickness=.1).motion_blur = 0
    with refused("lamps.*thickness="):
        P.Curve3D(helix, (0, 6), color=P.RED, emission=P.YELLOW)
    with refused("lamps.*emission="):
        P.Curve3D(helix, (0, 6), emission=P.YELLOW).set_color(P.RED)
    with refused("unlit"):
        P.Curve3D(helix, (0, 6), emission=P.YELLOW, unlit=True)
    with refused("lamp.*thickness="):
        P.Curve3D(helix, (0, 6), unlit=False)
    with refused("gives no light"):
        P.Curve3D(helix, (0, 6), emission_strength=3)
    with refused("image.*thickness="):
        P.Curve3D(helix, (0, 6), emission=P.ImagePaint(np.zeros((2, 2, 3), np.uint8)))
    with refused("inside", NotImplementedError):
        P.Curve3D(helix, (0, 6)).set_fill(P.RED, .5)
    assert P.Curve3D(helix, (0, 6), unlit=True).node.domain == SHOWN
    with refused("roughness.*thickness="):
        P.Curve3D(helix, (0, 6)).roughness  # noqa: B018


def test_what_it_cannot_be_is_named():
    for make, says in ((lambda: P.Curve3D([(0, 0, 0)]), "two points"),
                       (lambda: P.Curve3D([(0, 0, 0), (1, 0, 0)], closed=True), "three points"),
                       (lambda: P.Curve3D(lambda t: (t, 0, X.log(t))), "no finite value at 0"),
                       (lambda: P.Curve3D(helix, (1, 1)), "different"),
                       (lambda: P.Curve3D(helix, closed=True), "list of points"),
                       (lambda: P.Curve3D(helix, stroke_width=-1), "stroke_width"),
                       (lambda: P.Curve3D(helix, stroke_width="wide"), "stroke_width"),
                       (lambda: P.Curve3D(helix, motion_blur=2), "motion_blur"),
                       (lambda: P.Line3D((0, 0, 0), (0, 0, 0), stroke_width=1), "one point")):
        with refused(says):
            make()


# -- its shape -----------------------------------------------------------------------------------------------------------------
def test_a_curve_that_follows_a_value_is_a_formula_of_the_row(film):
    k = P.ValueTracker(1)
    c = P.Curve3D(lambda t: (t, 0, k.value * t), (0, 2))
    assert column(c)[-1] == pytest.approx((2, 0, 2))
    with pytest.raises(TypeError, match="live"):
        c.get_center()
    s = film.scene
    s.add(c)
    s.play(k.animate.set_value(3))
    s.to_wire()
    needs_numbers = P.Curve3D(lambda t: (math.cos(t), math.sin(t), 0), (0, math.pi))
    assert needs_numbers.width == pytest.approx(2, abs=1e-3)
    with refused("needs numbers"):
        P.Curve3D(lambda t: (math.cos(t), 0, 0), (0, k.value))


def test_a_function_that_comes_back_to_its_start_is_closed():
    k = P.ValueTracker(1)
    ring = lambda t: (X.cos(t), k.value * X.sin(t), 0)  # noqa: E731
    for f, ends, closed in ((lambda t: (X.cos(t), X.sin(t), 0), (0, math.tau), True), (lambda t: (math.cos(t), math.sin(t), 0), (0, math.tau), True),
                            (ring, (0, math.tau), True), (ring, (0, 3), False), (ring, (0, k.value * math.tau), False), (helix, (0, 6), False),
                            (lambda t: (t * (1 - t), 0, 0), (0, 1), True), (lambda t: (t, k.value * t * (1 - t), 0), (0, 1), False)):
        c = P.Curve3D(f, ends)
        p = column(c)
        assert c.node.closed is closed and not (closed and np.allclose(p[0], p[-1]))


def test_points_and_a_closed_curve():
    ring = [(math.cos(a), math.sin(a), 0) for a in np.linspace(0, math.tau, 24, endpoint=False)]
    c = P.Curve3D(ring, closed=True)
    p = column(c)
    assert c.node.closed and np.abs(np.linalg.norm(p, axis=1) - 1).max() < 1e-3 and c.width == pytest.approx(2, abs=1e-2)
    assert c.node.by["along"] is None and not np.allclose(p[0], p[-1]), "the last piece leads back, and has its share as every other"
    assert p[len(p) // 4] == pytest.approx((0, 1, 0), abs=1e-6)
    assert np.array_equal(column(P.Curve3D(iter([*ring, ring[0]]), closed=True)), p), "its first point said again at the end"
    twice = P.Curve3D([*ring[:5], ring[4], *ring[5:]], closed=True)
    q = column(twice)
    assert twice.node.closed and np.linalg.norm(np.diff(q, axis=0), axis=1).min() > 0 and q[6 * len(q) // 25] == pytest.approx(ring[5], abs=1e-6)
    corners = P.Curve3D([(0, 0, 0), (1, 0, 0), (1, 4, 0)], smooth=False)
    q, share = column(corners), column(corners, "along")[:, 0]
    assert np.allclose(q[np.searchsorted(share, .5)], (1, 0, 0), atol=.2), "each of the points given at an even share, as it is drawn on"


# -- its paint ------------------------------------------------------------------------------------------------------------------
def test_it_is_painted_by_the_words_of_every_stroke():
    c = P.Curve3D(helix, (0, 6))
    c.set_stroke(P.GREEN, 6, .5)
    assert (c.get_color(), c.get_stroke_color(), c.get_stroke_width(), c.get_stroke_opacity()) == (P.GREEN, P.GREEN, 6, .5)
    c.set(stroke_width=2, color=P.BLUE, stroke_opacity=1)
    assert c.node.base("stroke_width") == pytest.approx(.02) and c.color == P.BLUE and c.node.base("opacity") == 1
    c.set_opacity(.25)
    assert c.node.base("opacity") == .25 and c.get_opacity() == .25 and c.get_fill_opacity() == 0
    c.fade(.5)
    assert c.node.base("opacity") == .125
    other = P.Curve3D(helix, (0, 3)).match_style(c)
    assert other.get_style(simple=True) == c.get_style(simple=True)
    group = P.Group(P.Curve3D(helix), P.Sphere(), P.Line3D(stroke_width=1)).set_color(P.RED).set_opacity(.5)
    assert [m.get_color() for m in group] == [P.RED] * 3 and group[0].node.base("opacity") == group[2].node.base("opacity") == .5
    assert c.fade_to(P.WHITE, 1).get_color() == P.WHITE
    v = P.ValueTracker(3)
    assert isinstance(P.Curve3D(helix, stroke_width=v.value).get_stroke_width(), X.Expr)
    with refused("one colour", NotImplementedError):
        c.set_color(P.LinearGradient(P.RED, P.BLUE))


def test_how_far_motion_smears_it():
    most = lambda **kw: P.Curve3D(helix, **kw).node.most_smear  # noqa: E731
    assert (most(), most(smears=True), most(smears=False)) == (3, 0, 3)
    assert (most(emission=P.YELLOW), most(emission=P.YELLOW, smears=False), most(emission=P.YELLOW, smears=True)) == (0, 3, 0)
    held = P.Line3D(stroke_width=2, smears=False)
    held.emission = P.YELLOW
    assert held.node.most_smear == 3 and held.copy().set(emission=P.RED).node.most_smear == 3
    with refused("smears.*stroke_width="):
        P.Curve3D(helix, thickness=.1, smears=False)


def test_a_group_passes_on_what_each_can_take():
    ball, light, drawn = P.Sphere(), P.Curve3D(helix, emission=P.YELLOW), P.Curve3D(helix)
    g = P.Group(ball, light, drawn)
    g.set(roughness=.1)
    assert ball.roughness == .1 and g.roughness == .1
    g.set(emission_strength=3)
    assert light.emission_strength == 3 and ball.emission is None and drawn.node.domain == SHOWN
    g.unlit = True
    assert ball.unlit and light.node.domain != SHOWN


def test_its_paint_is_animated(film):
    s = film.scene
    c, light = P.Curve3D(helix, key="c"), P.Curve3D(helix, emission=P.YELLOW, key="light")
    s.add(c, light)
    s.play(c.animate.set_stroke(P.RED, 8, .5), light.animate.set(emission_strength=5, motion_blur=0), rate_func=P.linear)
    s.play(c.animate.set_color(P.BLUE).set_opacity(1), light.animate.set_opacity(.5))
    s.play(P.FadeOut(c), light.animate.fade(1))
    seen = film.look("c", "stroke_color", "stroke_width", "opacity")
    assert seen[FPS, :4] == pytest.approx((*P.RED, .08), abs=1e-6) and seen[FPS, 4] == pytest.approx(.5)
    assert seen[2 * FPS, :5] == pytest.approx((*P.BLUE, .08, 1), abs=1e-6) and seen[5, 3] == pytest.approx(.06)
    shone = film.look("light", "emission", "motion_blur", "opacity")
    assert shone[FPS, :3] == pytest.approx([5 * v for v in srgb_to_linear(color(P.YELLOW))]) and shone[FPS, 3] == 0
    assert shone[2 * FPS, 4] == pytest.approx(.5) and shone[-1, 4] == pytest.approx(0, abs=1e-9)
    assert not shone[:, 4].max() > 1
    with refused("while the scene plays|drawing", (NotImplementedError, DiagnosticError)):
        c.animate.set(emission=P.YELLOW)
    with refused("lamps", DiagnosticError):
        light.animate.set_color(P.RED)
    with refused("inside", NotImplementedError):
        c.animate.set_fill(P.RED, 1)


def test_an_indication_and_a_fade_to_a_colour(film):
    s = film.scene
    c = P.Curve3D(helix, color=P.WHITE, key="c")
    s.add(c)
    s.play(P.Indicate(c, color=P.YELLOW), rate_func=P.there_and_back)
    s.play(P.FadeToColor(c, P.RED))
    s.play(c.animate.fade_to(P.BLUE, 1))
    seen = film.look("c", "stroke_color")
    assert seen[5] == pytest.approx(tuple(P.YELLOW), abs=1e-6) and seen[FPS] == pytest.approx((1, 1, 1), abs=1e-6)
    assert seen[2 * FPS] == pytest.approx(tuple(P.RED), abs=1e-6) and seen[-1] == pytest.approx(tuple(P.BLUE), abs=1e-6)


def test_a_line_after_a_play_holds_from_there(film):
    s = film.scene
    c, t = P.Curve3D(helix, key="c"), P.ValueTracker(2)
    s.add(c)
    s.play(c.animate.set_stroke(width=8))
    assert c.get_stroke_width() == 8
    c.set_stroke(P.RED, 6)
    assert c.get_stroke_width() == 6 and c.get_color() == P.RED
    s.wait(1)
    c.set_stroke(width=t.value)
    s.play(t.animate.set_value(4))
    c.set_opacity(.5)
    c.motion_blur = .5
    s.wait(1)
    seen = film.look("c", "stroke_width", "opacity", "motion_blur")
    assert [seen[f, 0] for f in (0, FPS + 1, 2 * FPS + 1, 3 * FPS + 1)] == pytest.approx([.04, .06, .02, .04], abs=2e-3)
    assert seen[-1, 1:] == pytest.approx((.5, .5)) and seen[2, 1:] == pytest.approx((1, 1))


# -- drawing it on, and a part of it ----------------------------------------------------------------------------------------------
@pytest.mark.parametrize("make", [lambda **k: P.Curve3D(helix, (0, 6), **k), lambda **k: P.Line3D(stroke_width=2, **k),
                                  lambda **k: P.Curve3D([(0, 0, 0), (1, 0, 0), (1, 1, 1)], **k)])
def test_it_is_drawn_on_and_taken_away_and_drawn_again(film, make):
    s = film.scene
    c = make(key="c")
    s.play(P.Create(c), rate_func=P.linear)
    s.play(P.Uncreate(c), rate_func=P.linear)
    s.play(P.Create(c), rate_func=P.linear)
    s.wait(.5)
    ends = film.look("c", "trim_start", "trim_end")
    assert ends[:, 0] == pytest.approx(np.zeros(len(ends)))
    assert ends[[0, 5, 10, 15, 25, 32], 1] == pytest.approx((0, .5, 1, .5, .5, 1), abs=1e-6)


def test_it_is_written_and_a_solid_is_not(film):
    s = film.scene
    s.play(P.Write(P.Group(P.Curve3D(helix, key="c"), P.Circle())))
    seen = film.look("c", "trim_end", "stroke_width")
    assert seen[0, 0] == 0 and seen[-1] == pytest.approx((1, .04))
    other = P.Scene()
    other.play(P.Write(P.Sphere()))
    with refused("FadeIn", NotImplementedError):
        other.to_wire()


def test_where_it_is_as_the_scene_plays(film):
    s = film.scene
    k, balls = P.ValueTracker(1), [P.Dot3D(key=f"at{i}") for i in range(4)]
    lines = [P.Curve3D(lambda t: (t, 0, k.value * t), (0, 2)), P.Curve3D(lambda t: (t, 0, t), (0, 2)),
             P.Line3D((0, 0, 0), (0, 0, k.value), stroke_width=2), P.Curve3D(lambda t: (t, 0, 0), (0, 4))]
    lines[3].pointwise_become_partial(lines[3], 0, .25 * k.value)
    s.add(*lines, *balls)
    for ball, line in zip(balls, lines):
        ball.move_to(line.live.get_center())
    s.play(k.animate.set_value(3), lines[1].animate.rotate(P.PI, axis=P.RIGHT))
    at = [film.look(f"at{i}", "translation") for i in range(4)]
    assert at[0][0] == pytest.approx((1, 0, 1)) and at[0][-1] == pytest.approx((1, 0, 3))
    assert at[1] == pytest.approx(np.tile((1, 0, 1), (len(at[1]), 1)), abs=1e-6), "it turns about its middle"
    assert at[2][-1] == pytest.approx((0, 0, 1.5)) and at[3][0] == pytest.approx((.5, 0, 0)) and at[3][-1] == pytest.approx((1.5, 0, 0))


def test_a_flash_passes_along_it(film):
    s = film.scene
    c = P.Curve3D(helix, (0, 6), emission=P.YELLOW, key="c")
    s.play(P.ShowPassingFlash(c, time_width=.2), rate_func=P.linear)
    a, b = film.look("c", "trim_start", "trim_end")[5]
    assert b - a == pytest.approx(.2, abs=1e-6) and a > .3


def test_a_part_of_a_curve(film):
    s = film.scene
    share = P.ValueTracker(0)
    track = P.Curve3D(helix, (0, 6), key="track")
    track.pointwise_become_partial(track, 0, share.value)
    s.add(track)
    s.play(share.animate.set_value(1), rate_func=P.linear)
    ends = film.look("track", "trim_start", "trim_end")
    assert ends[:FPS, 1] == pytest.approx(np.arange(FPS) / FPS, abs=1e-6) and not ends[:, 0].any()
    part = P.Curve3D(lambda t: (t, 0, 0), (0, 4))
    assert part.pointwise_become_partial(part, .25, .5) is part and trims(part) == (.25, .5)
    assert part.width == pytest.approx(1) and part.get_center() == pytest.approx((1.5, 0, 0))
    part.pointwise_become_partial(part, 0, 1)
    assert trims(part) == (0, 1) and part.width == pytest.approx(4), "shares of the whole curve, however much of it there was"
    part.pointwise_become_partial(part, -1, 2)
    assert trims(part) == (0, 1)


def test_a_part_of_another_curve():
    track = P.Curve3D(lambda t: (t, 0, 0), (0, 4)).shift(P.UP)
    bright = track.copy().set_color(P.YELLOW)
    bright.pointwise_become_partial(track, 0, .5)
    assert trims(bright) == (0, .5) and trims(track) == (0, 1) and bright.get_center() == pytest.approx((1, 1, 0))
    other = P.Curve3D(helix, (0, 6), color=P.RED)
    other.pointwise_become_partial(track, .5, 1)
    assert other.get_center() == pytest.approx((3, 1, 0)) and other.get_color() == P.RED
    tube = P.Curve3D(lambda t: (t, 0, 0), (0, 4), thickness=.1)
    with refused("thickness=", (NotImplementedError, DiagnosticError)):
        tube.pointwise_become_partial(track, 0, .5)
    with refused("stroke_width=", (NotImplementedError, DiagnosticError)):
        rod = P.Line3D()
        rod.pointwise_become_partial(rod, 0, .5)
    with refused("stroke_width=", (NotImplementedError, DiagnosticError)):
        pipe = P.Curve3D([(0, 0, 0), (1, 0, 0), (1, 1, 0)], thickness=.1)
        pipe.pointwise_become_partial(pipe, 0, .5)


def ends_of(line) -> list:
    """Where its two ends are said to be, as the scene starts."""
    def leaf(e):
        if e.op != X.Op.Read or not isinstance(e.owner.node, (SharePart, Tracker)):
            return None
        return X.const(float(np.ravel(e.owner.node.base("value"))[e.owner.component]))

    return [[float(_Now().value(v, None)) for v in X.replace_leaves([X.lift(v) for v in end], leaf)] for end in line.get_start_and_end()]


def test_a_part_of_a_straight_line_ends_where_it_is_said_to_end():
    line = P.Line3D((0, 0, 0), (0, 4, 0), stroke_width=2)
    line.pointwise_become_partial(line, .25, .5)
    assert np.allclose(ends_of(line), [(0, 1, 0), (0, 2, 0)])
    assert np.allclose(line.shift(P.RIGHT).get_end(), (1, 2, 0))
    share = P.ValueTracker(.5)
    line.pointwise_become_partial(line, 0, share.value)
    assert np.allclose(ends_of(line), [(1, 0, 0), (1, 2, 0)]), "live, where the share follows a value"
    track = P.Curve3D(lambda t: (t, t * t, 0), (0, 2))
    line.pointwise_become_partial(track, .25, 1)
    assert np.allclose(ends_of(line), [(.5, .25, 0), (2, 4, 0)], atol=2e-3)


def test_what_stands_at_the_end_of_a_part_goes_with_it(film):
    s, share = film.scene, P.ValueTracker(0)
    line = P.Line3D((0, 0, 0), (0, 0, 2), stroke_width=2).shift(P.LEFT)
    line.pointwise_become_partial(line, share.value, 1)
    s.add(line, P.Sphere(line.get_start(), .1, key="ball"))
    s.play(share.animate.set_value(1), rate_func=P.linear)
    assert film.look("ball", "translation")[:FPS] == pytest.approx(np.array([(-1, 0, .2 * f) for f in range(FPS)]), abs=1e-6)
    bent = P.Line3D(stroke_width=2).pointwise_become_partial(P.Curve3D(lambda t: (t, t * t, 0), (0, 2)), 0, P.ValueTracker(1).value)
    with refused("curve's own function", TypeError):
        bent.get_end()


def test_a_part_of_a_tube_by_a_function():
    tube = P.Curve3D(lambda t: (t, 0, 0), (0, 4), thickness=.1)
    copy = tube.copy()
    tube.pointwise_become_partial(tube, .25, .5)
    assert tube.width == pytest.approx(1.2, abs=.01) and tube.get_center() == pytest.approx((1.5, 0, 0), abs=1e-6)
    assert copy.width == pytest.approx(4.2, abs=.01)


def test_a_part_is_animated_drawn_on_and_copied(film):
    s = film.scene
    c = P.Curve3D(helix, (0, 6), key="c")
    c.pointwise_become_partial(c, .2, .6)
    s.play(P.Create(c), rate_func=P.linear)
    s.play(c.animate.pointwise_become_partial(c, .5, 1), rate_func=P.linear)
    d = c.copy()
    assert trims(d) == (.5, 1)
    d.node.key = "d"
    s.add(d)
    c.pointwise_become_partial(c, 0, .5)
    s.play(P.Uncreate(c), rate_func=P.linear)
    s.wait(.5)
    ends = film.look("c", "trim_start", "trim_end")
    assert ends[5] == pytest.approx((.2, .4)) and ends[FPS] == pytest.approx((.2, .6)) and ends[15] == pytest.approx((.35, .8))
    assert ends[25] == pytest.approx((0, .25))
    assert film.look("d", "trim_start", "trim_end")[25] == pytest.approx((.5, 1))


@pytest.mark.parametrize("name", ["itself", "the curve"])
def test_an_updater_says_it_too(film, name):
    s = film.scene
    share, track = P.ValueTracker(0), P.Curve3D(helix, (0, 6), key="track")
    s.add(track)
    track.add_updater((lambda m: m.pointwise_become_partial(m, 0, share.get_value())) if name == "itself" else
                      lambda m: m.pointwise_become_partial(track, 0, share.get_value()))
    s.play(share.animate(rate_func=P.linear).set_value(1))
    assert film.look("track", "trim_end")[1:FPS, 0] == pytest.approx(np.arange(1, FPS) / FPS, abs=1e-6)  # from the frame after it is said, as all


def test_a_part_that_follows_from_a_line_on(film):
    s = film.scene
    share = P.ValueTracker(.5)
    c = P.Curve3D(helix, (0, 6), key="c")
    s.play(P.Create(c), rate_func=P.linear)
    c.pointwise_become_partial(c, 0, share.value)
    s.play(share.animate.set_value(1), rate_func=P.linear)
    c.pointwise_become_partial(c, 0, .25)
    s.wait(1)
    end = film.look("c", "trim_end")[:, 0]
    assert end[[5, 11, 15, 25]] == pytest.approx((.5, .55, .75, .25), abs=1e-6)


# -- light and drawing --------------------------------------------------------------------------------------------------------------
def test_a_line_of_light_is_no_drawing_from_a_line_of_the_scene_on(film):
    for make in (lambda **k: P.Curve3D(helix, (0, 6), **k), lambda **k: P.Line3D(stroke_width=2, **k)):
        c = make(emission=P.BLUE)
        film.scene.add(c)
        film.scene.wait(.2)
        for call in (lambda: film.scene.play(c.animate.set(emission=None)), lambda: c.set(emission=None)):
            with refused("holds for the whole film.*FadeIn", NotImplementedError):
                call()
        copy = c.copy().set(emission=None)
        assert copy.unlit and copy.get_color() == make().get_color() and any(copy.node.base("stroke_color")), "the advice works"
        assert c.copy().set(emission=None, color=P.RED).get_color() == P.RED
        film.scene.play(P.FadeOut(c), P.FadeIn(copy))
    red = P.Curve3D(helix, (0, 6), color=P.RED).set(emission=P.BLUE)
    assert not any(red.node.base("stroke_color"))
    assert red.set(emission=None).get_color() == P.RED


# -- among the rest ---------------------------------------------------------------------------------------------------------------
def test_copies_move_and_stand_by_themselves(film):
    s = film.scene
    c = P.Curve3D(helix, (0, 6), key="c")
    d = c.copy().shift((3, 0, 0)).set_stroke(P.RED, 8)
    assert d.node.table is c.node.table and c.get_stroke_width() == 4 and d.get_center()[0] - c.get_center()[0] == pytest.approx(3)
    s.add(c, d)
    s.play(c.animate.scale(2).rotate(P.PI / 2, axis=P.RIGHT), P.Rotate(d, P.PI))
    s.wait(.5)
    s.to_wire()


def test_a_scene_of_lines_alone_and_one_frame_of_it():
    def scene():
        s = P.Scene(fps=FPS)
        k = P.ValueTracker(1)
        lines = [P.Curve3D(helix), P.Line3D(stroke_width=2, emission=P.YELLOW), P.Curve3D(lambda t: (t, 0, k.value * t))]
        s.play(*map(P.Create, lines))
        s.play(k.animate.set_value(2))
        return s

    one, other = (scene().to_wire() for _ in range(2))
    assert one == other
    scene().to_wire(at=12)


def test_what_a_frame_flat_on_the_glass_offers_is_refused_as_of_any_thing_of_space():
    c = P.Curve3D(helix)
    for call in (lambda: c.set_z_index(3), lambda: c.at_distance(9), lambda: c.set_order("front")):
        with refused("camera|3D world", NotImplementedError):
            call()


# -- its glow ------------------------------------------------------------------------------------------------------------------
class Glowing:
    """What the package has of each node of lines, in order, with every number as the scene starts."""

    def __init__(self, *things, play=()):
        s = P.Scene(fps=FPS)
        s.add(*things)
        for a in play:
            s.play(a)
        s.wait(.1)
        package = fb.ScenePackage.GetRootAs(container.read(s.to_wire()).ir)
        self.kinds = []
        for k in range(package.Composition().NodesLength()):
            n = package.Composition().Nodes(k)
            if n.KindType() == fb.NodeKind.Lines:
                t = fb.Lines()
                t.Init(n.Kind().Bytes, n.Kind().Pos)
                self.kinds.append((t.Glow(), t.Covers()))


def beside(line) -> list:
    """The lines that its glow lays over it."""
    return [n for n in line.node.children if isinstance(n, Lines)]


def test_a_line_glows_as_a_stroke_does(film):
    c = P.Curve3D(helix, (0, 6), stroke_width=3, color=P.BLUE, key="c")
    red = P.Line3D(stroke_width=2, glow=P.Glow(color=P.RED, size=.3, strength=2), key="red")
    lamp = P.Curve3D(helix, (0, 6), emission=P.YELLOW, emission_strength=4, glow="#ff0000", key="lamp")
    s = film.scene
    s.add(c.set_glow(), red, lamp)
    s.play(c.animate.set_glow(strength=2, size=1))
    seen = film.look("c", "glow_size", "glow_strength")
    assert seen[0] == pytest.approx((.148, 1)) and seen[-1] == pytest.approx((1, 2)), "as large as every glow, unless its author says"
    assert (c.node.glow, red.node.glow, lamp.node.glow) == (fb.LineGlow.Own, fb.LineGlow.Stated, fb.LineGlow.Stated)
    assert film.look("red", "glow_color", "glow_size", "glow_strength")[0] == pytest.approx((*tuple(color(P.RED))[:3], .3, 2)), "as its stroke's colour is said"
    assert film.look("lamp", "glow_color")[0] == pytest.approx((4, 0, 0)), "of a light, as bright as that is"
    assert Glowing(P.Line3D(stroke_width=2)).kinds == [(fb.LineGlow.None_, True)] and not beside(c)
    assert P.Line3D((0, 0, 0), (2, 0, 0), stroke_width=2, glow=P.Glow(size=3)).width == pytest.approx(2), "it counts in no size"
    assert isinstance(P.Curve3D(helix, glow=True).node, Lines), "which only a line has"


def test_a_glow_of_a_line_comes_changes_and_goes(film):
    c = P.Curve3D(helix, (0, 6), stroke_width=3, color=P.BLUE, key="c")
    s = film.scene
    s.play(P.Create(c), run_time=.2)
    s.play(c.animate.set_glow(), run_time=1)
    s.play(c.animate.set_glow(strength=3), run_time=1)
    s.play(c.animate.set_glow(False), run_time=1)
    s.play(P.FadeOut(c), run_time=.2)
    seen = film.look("c", "glow_strength")[:, 0]
    assert seen[0] == 0 and seen.max() == pytest.approx(3, abs=.2) and seen[int(3.2 * FPS)] == pytest.approx(0)
    assert np.all(np.diff(seen[2:20]) > -1e-9)

    plain = P.Line3D(stroke_width=2, glow=True)
    other = plain.copy()
    assert other.node.children[0] is not plain.node.children[0]
    plain.set_glow(False)
    assert Glowing(plain, other).kinds == [(fb.LineGlow.None_, True), (fb.LineGlow.Own, True)]
    with_one, rows = P.Curve3D(helix, (0, 6), stroke_width=3, glow=True), P.Rows(place=[(0, 0, 0), (2, 0, 0)])
    assert Glowing(P.Copies(with_one, rows)).kinds == [(fb.LineGlow.Own, True)]


def test_a_glow_after_a_play_is_there_from_that_line_on(film):
    c = P.Line3D(stroke_width=3, key="c")
    s = film.scene
    s.add(c)
    s.wait(.5)
    c.set_glow(P.RED)
    s.wait(.5)
    seen = film.look("c", "glow_strength")[:, 0]
    assert seen[0] == 0 and seen[-1] == 1


def test_a_glow_goes_from_the_lines_own_colour_to_another_and_a_line_may_have_two():
    c = P.Curve3D(helix, (0, 6), stroke_width=3, color=P.BLUE, glow=True)
    more = Glowing(c, play=(c.animate.set_glow(color=P.RED),))
    assert more.kinds == [(fb.LineGlow.Own, True), (fb.LineGlow.Stated, False)], "a black line below it, which only glows"
    (n,) = beside(c)
    assert n.table is c.node.table and n.base("stroke_color") == (0, 0, 0) and is_expr(n.base("trim_end"))
    two = P.Line3D(stroke_width=2, color=P.BLUE, glow=[P.Glow(size=.1), P.Glow(size=1, strength=.5)])
    assert Glowing(two).kinds == [(fb.LineGlow.Own, True), (fb.LineGlow.Alone, False)]
    (n,) = beside(two)
    assert is_expr(n.base("stroke_color")[0]) and is_expr(n.base("stroke_opacity")), "in the line's own colours, and as much of it as there is"
    assert Glowing(two.copy().set_glow(True)).kinds == [(fb.LineGlow.Own, True)]


def test_a_glow_of_its_own_colour_goes_as_bright_as_the_light_of_its_line(film):
    lamp = P.Curve3D(helix, (0, 6), stroke_width=3, emission=P.YELLOW, emission_strength=4, glow="#ff0000", key="lamp")
    s = film.scene
    s.add(lamp)
    s.play(lamp.animate.set(emission_strength=0), run_time=1)
    s.play(lamp.animate.set(emission_strength=2), run_time=1)
    seen = film.look("lamp", "glow_color")
    assert seen[0] == pytest.approx((4, 0, 0)) and seen[-1] == pytest.approx((2, 0, 0)) and seen[:, 0].min() == pytest.approx(0, abs=.05)


def test_a_line_whose_glow_is_gone_reads_nothing_of_it():
    from palladion.mobject.effects import tie

    def tied(line):
        tie(line)
        return line.node.glow, line.node.stated_properties().keys() & {"glow_size", "glow_strength", "glow_color"}

    line = P.Line3D(stroke_width=2, glow=P.RED)
    assert tied(line) == (fb.LineGlow.Stated, {"glow_size", "glow_strength", "glow_color"})
    assert tied(line.set_glow(True)) == (fb.LineGlow.Own, {"glow_size", "glow_strength"})
    line.set_glow(False)
    assert Glowing(line).kinds == [(fb.LineGlow.None_, True)] and not tied(line)[1]


def test_glows_of_several_sizes_keep_their_proportion_and_each_goes_as_wide_as_it_is():
    from palladion.mobject.effects import say

    def sizes(line, given=None, **changes):
        return [v[0] for _, name, v in say(line, "glow", given, changes, later=True) if name == "value" and v[1] == (0 if given is False else 1)]

    assert sizes(P.Line3D(stroke_width=2, glow=[P.Glow(), P.Glow(size=.5)]), size=.296) == pytest.approx([.296, 1]), "one that said nothing of it is .148 wide"
    assert sizes(P.Line3D(stroke_width=2, glow=[P.Glow(size=.1), P.Glow(size=1)]), False) == pytest.approx([.1, 1])


def test_a_curve_takes_a_glow_of_three_numbers():
    c = P.Curve3D(helix, (0, 6), stroke_width=2, glow=np.array([1.0, 0, 0]))
    assert Glowing(c).kinds == [(fb.LineGlow.Stated, True)]


def test_a_white_glow_lays_white_over_the_line_and_keeps_its_colour():
    drawn = P.Line3D(stroke_width=2, color=P.BLUE, glow=P.Glow(white=1))
    lamp = P.Line3D(emission=P.BLUE, stroke_width=2, glow=P.Glow(white=.5))
    assert Glowing(drawn, lamp).kinds == [(fb.LineGlow.Own, True), (fb.LineGlow.None_, True), (fb.LineGlow.Own, True), (fb.LineGlow.None_, False)]
    (white,), (light,) = beside(drawn), beside(lamp)
    assert drawn.get_color() == P.BLUE and white.base("stroke_color") == (1, 1, 1) and white.domain == SHOWN
    assert light.domain == lamp.node.domain and all(map(is_expr, light.base("emission")))


def test_what_a_glow_of_a_line_cannot_be_is_named():
    with refused("mixes in 'linear'"):
        P.Line3D(stroke_width=2, glow=P.Glow(mix="linear"))
    with refused("round tube.*as a line along it.*emission=", NotImplementedError):
        P.Curve3D(helix, (0, 6), thickness=.1, glow=True)
    with refused("each glows by itself", ValueError):
        P.Group(P.Line3D(stroke_width=2), P.Line3D(stroke_width=2)).set_glow()
    with refused("several things|2D|lens", NotImplementedError):
        P.Line3D(stroke_width=2).set_blur(.1)


def test_the_axes_plot_a_drawn_curve():
    ax = P.ThreeDAxes()
    assert isinstance(ax.plot(lambda x: x * x / 4).node, Lines)
    assert isinstance(ax.plot_parametric_curve(helix, (0, 6), thickness=.04).node, Surface)


def test_a_curve_of_a_copys_row_is_a_tube():
    rows = P.Rows(place=[(0, 0, 0), (2, 0, 0)], tall=[1., 2.])
    with refused("row.*thickness="):
        P.Copies(lambda r: P.Curve3D(lambda t: (t, 0, r.tall * t)), rows)
    assert isinstance(P.Copies(lambda r: P.Curve3D(lambda t: (t, 0, r.tall * t), thickness=.02), rows), P.Copies)
    P.Copies(P.Curve3D(helix, (0, 6)), rows)


def test_a_line_is_not_cut_open_and_has_no_inside():
    line = P.Line3D((0, 0, 0), (1, 0, 0), stroke_width=4, key="line")
    with refused("a line in space, and only solids can be cut yet"):
        line.cut_by(P.HalfSpace(P.UP))
    both = P.Group(P.Sphere(), line)
    with refused("leave it whole"):
        both.cut_by(P.HalfSpace(P.UP))
    both.cut_by(P.HalfSpace(P.UP), leave=line)
    assert not line.node.cut_by
    with refused("inside is nothing of its"):
        P.Curve3D(helix, (0, 6), stroke_width=4, inside=P.RED)
