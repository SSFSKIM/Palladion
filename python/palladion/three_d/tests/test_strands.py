"""Hair and fur by the author's words (`three_d/strands.py`): what each makes of the node and its table, what they grow out of,
and that a scene with them is built and evaluated."""

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.core import Strands
from palladion.core.tests.test_paints import kind_of, nodes_of
from palladion.ir import schema_fb as fb
from palladion.theme.colors import color, srgb_to_linear

from .test_drawn_lines import column, film, refused  # noqa: F401

NONE = 0xFFFFFFFF


def coat(n: int = 5, k: int = 4) -> np.ndarray:
    """Strands that stand up beside one another, the i-th at x = i."""
    out = np.zeros((n, k, 3))
    out[..., 0], out[..., 2] = np.arange(n)[:, None], np.linspace(0, 1, k)
    return out


def ball(n: int = 400, radius: float = 1.0) -> np.ndarray:
    d = np.random.default_rng(3).normal(size=(n, 3))
    d /= np.linalg.norm(d, axis=1)[:, None]
    return d[:, None] * np.array([radius, radius * 1.1])[None, :, None]


def by_strand(s, name: str) -> np.ndarray:
    """What a column says, strands by points by width, in the order in which the strands were given (their x)."""
    k = s.node.strand
    a = column(s, name)
    order = np.argsort(column(s)[::k, 0])
    return a.reshape(-1, k, a.shape[1])[order]


# -- what each word makes ------------------------------------------------------------------------------------------------------
def test_strands_are_one_node_of_so_many_rows_each():
    s = P.Strands(coat(), .01)
    n = s.node
    assert isinstance(n, Strands) and n.strand == 4 and n.table.rows == 20
    assert n.width_in == fb.LineWidth.Space and n.covers and not n.dots and not n.closed and n.casts_shadows
    assert n.base("stroke_width") == pytest.approx(.02) and [c.name for c in n.table.columns] == ["place"]
    assert (s.roughness, s.specular, n.scale_tilt) == (.3, 1, .035)
    assert by_strand(s, "place") == pytest.approx(coat())
    assert s.width == pytest.approx(4) and s.depth == pytest.approx(1)


def test_a_thickness_is_one_or_a_strands_or_a_points():
    a = P.Strands(coat(), [.01, .02, .03, .04, 0])
    assert a.node.base("stroke_width") == pytest.approx(.08)
    assert by_strand(a, "width")[:, :, 0] == pytest.approx(np.repeat([[.25], [.5], [.75], [1], [0]], 4, 1))
    each = np.linspace(1, 0, 4)[None] * np.linspace(.01, .02, 5)[:, None]
    b = P.Strands(coat(), each)
    assert by_strand(b, "width")[:, :, 0] * b.node.base("stroke_width") == pytest.approx(2 * each)
    t = P.ValueTracker(.01)
    assert P.Strands(coat(), t.value).node.base("stroke_width") is not None


def test_a_colour_is_one_or_a_strands_or_a_points():
    one = P.Strands(coat(), .01, P.RED)
    assert one.get_color() == P.RED and one.node.base("base_color") == pytest.approx(tuple(srgb_to_linear(color(P.RED))))
    assert not any(c.name == "color" for c in one.node.table.columns)
    tips = P.Strands(coat(), .01, (1, 0, 0), tip_color=(0, 0, 1))
    assert tips.node.base("base_color") == pytest.approx((1, 1, 1))
    assert by_strand(tips, "color")[2] == pytest.approx(np.stack([[1, 0, 0], [2 / 3, 0, 1 / 3], [1 / 3, 0, 2 / 3], [0, 0, 1]]), abs=1e-3)
    root = np.random.default_rng(0).random((5, 3))
    own = P.Strands(coat(), .01, root, tip_color=root / 2)
    assert by_strand(own, "color")[:, 0] == pytest.approx(root, abs=1e-3) and by_strand(own, "color")[:, -1] == pytest.approx(root / 2, abs=1e-3)
    each = np.random.default_rng(0).random((5, 4, 3))
    assert by_strand(P.Strands(coat(), .01, each), "color") == pytest.approx(each, abs=1e-3)
    named = P.Strands(coat(), .01, [P.RED, P.BLUE, P.RED, P.RED, P.GREEN])
    assert by_strand(named, "color")[4, 0] == pytest.approx(tuple(color(P.GREEN))[:3], abs=1e-3)
    assert next(c for c in own.node.table.columns if c.name == "color").kind == "color"
    own.set_color(P.GRAY)
    assert own.node.base("base_color") == pytest.approx(tuple(srgb_to_linear(color(P.GRAY)))), "it tints them"


def test_they_come_in_an_even_random_order_that_a_seed_says():
    n = 4096
    points = coat(n, 2)
    first = column(P.Strands(points, .01))[::2, 0]
    assert sorted(first) == list(range(n)) and list(first) != list(range(n))
    quarter = np.histogram(first[:n // 4], 8, (0, n))[0]
    assert quarter.min() > 90 and quarter.max() < 170, "the first of them are a thinning of all"
    assert list(first) == list(column(P.Strands(points, .01))[::2, 0]) != list(column(P.Strands(points, .01, seed=1))[::2, 0])
    assert list(column(P.Strands(points, .01, shuffled=True))[::2, 0]) == list(range(n))


# -- what they grow out of ---------------------------------------------------------------------------------------------------------
def test_ground_as_numbers_is_taken_as_it_is():
    out = np.random.default_rng(0).random((5, 3)) + .1
    s = P.Strands(coat(), .01, ground=out)
    assert by_strand(s, "ground")[:, 0] == pytest.approx(out)


@pytest.mark.parametrize("skin", [lambda: P.Sphere(radius=1), lambda: P.ParametricSurface(
    lambda u, v: (P.expr.cos(u) * P.expr.sin(v), P.expr.sin(u) * P.expr.sin(v), P.expr.cos(v)), u_range=(0, P.TAU), v_range=(0, P.PI), color=P.RED)],
    ids=["a mesh", "a formula's surface that faces inwards"])
def test_ground_as_a_solid_is_its_normal_as_long_as_it_is_deep(skin):
    s = P.Strands(ball(), .001, ground=skin())
    root, out = column(s)[::2], column(s, "ground")[::2]
    deep = np.linalg.norm(out, axis=1)
    assert deep == pytest.approx(2, abs=.07)
    assert ((out / deep[:, None]) * root).sum(1).min() > .99  # as its triangles face


def test_ground_is_taken_where_the_solid_stands():
    b = P.Box(2, 1, .25)
    P.Group(b).rotate(P.PI / 2, axis=P.OUT).shift((5, 0, 1))
    points = np.array([[(5, 0, 1.125), (5, 0, 2)], [(5.5, .5, 1), (6, .5, 1)]], float)
    out = column(P.Strands(points, .001, ground=b, shuffled=True), "ground")[::2]
    assert out[0] == pytest.approx((0, 0, .25), abs=.05) and out[1] == pytest.approx((1, 0, 0), abs=.05)


def test_a_sheet_is_a_cell_deep_and_a_part_of_it_no_deeper_than_that_part():
    sheet = P.Mesh([(0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0)], [(0, 1, 2), (0, 2, 3)])
    points = np.array([[(.5, .5, 0), (.5, .5, 1)]], float)
    assert column(P.Strands(points, .001, ground=sheet), "ground")[0] == pytest.approx((0, 0, 1 / 96), rel=.01)
    turned = P.Mesh([(0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0)], [(0, 2, 1), (0, 3, 2)])  # what stands on it says which side is its front
    assert column(P.Strands(points, .001, ground=turned), "ground")[0] == pytest.approx((0, 0, 1 / 96), rel=.01)
    two = P.Group(P.Sphere((0, 0, 0), 1), P.Sphere((3, 0, 0), .25))
    points = np.array([[(3, 0, .25), (3, 0, 1)], [(0, 0, 1), (0, 0, 2)]], float)
    out = column(P.Strands(points, .001, ground=two, shuffled=True), "ground")[::2]
    assert np.linalg.norm(out, axis=1) == pytest.approx((.5, 2), abs=.1)


# -- a file ------------------------------------------------------------------------------------------------------------------------
def test_a_coat_of_another_tool_is_read(tmp_path):
    given = dict(points=coat(), radius=np.full(5, .01), color=np.full((5, 3), .5), tip_color=np.full((5, 3), .25), ground=np.tile((0., 0., 2.), (5, 1)))
    np.savez(tmp_path / "coat.npz", **given)
    s = P.Strands.load(tmp_path / "coat.npz", roughness=.4, shuffled=True)
    assert s.roughness == .4 and column(s) == pytest.approx(coat().reshape(-1, 3))
    assert column(s, "color")[[0, 3]] == pytest.approx(np.array([[.5] * 3, [.25] * 3])) and column(s, "ground")[0] == pytest.approx((0, 0, 2))
    np.savez(tmp_path / "bare.npz", points=coat(), radius=.02)
    assert P.Strands.load(tmp_path / "bare.npz").node.base("stroke_width") == pytest.approx(.04)
    np.savez(tmp_path / "odd.npz", points=coat(), radius=.02, colour=np.ones((5, 3)))
    with refused("it has 'colour', which is nothing of strands"):
        P.Strands.load(tmp_path / "odd.npz")
    np.savez(tmp_path / "less.npz", points=coat())
    with refused("it has no 'radius', but 'points'"):
        P.Strands.load(tmp_path / "less.npz")
    np.savez(tmp_path / "objects.npz", points=np.array([{}], object), radius=.02)
    with refused("allow_pickle=False"):
        P.Strands.load(tmp_path / "objects.npz")
    with refused("there is no file"):
        P.Strands.load(tmp_path / "none.npz")


# -- what is refused -----------------------------------------------------------------------------------------------------------------
@pytest.mark.parametrize("said, why", [
    (dict(points=np.zeros((5, 3))), "points=<5 by 3>"),
    (dict(points=np.zeros((5, 1, 3))), "points=<5 by 1 by 3>"),
    (dict(points=np.full((5, 4, 3), np.nan)), "no finite number"),
    (dict(points=np.broadcast_to(np.float32(0), (1 << 20, 5, 3))), "at most 4194304 can be"),
    (dict(radius=np.ones(4)), "radius=<4>"),
    (dict(radius=-1), "the least is -1"),
    (dict(radius=0), "the largest 0"),
    (dict(color=np.ones((4, 3))), "color=<4 by 3>"),
    (dict(color=np.full((5, 3), 255)), "goes from 255 to 255"),
    (dict(color=np.ones((5, 4, 3)), tip_color=P.RED), "the tip has two colours"),
    (dict(tip_color=np.ones((5, 4, 3))), "tip_color=<5 by 4 by 3>"),
    (dict(color=P.ImagePaint(np.zeros((2, 2, 3), np.uint8)), tip_color=P.RED), "a colour that is ImagePaint"),
    (dict(tip_color=P.ImagePaint(np.zeros((2, 2, 3), np.uint8))), "a colour that is ImagePaint"),
    (dict(ground=np.zeros((5, 3))), "a length of 0"),
    (dict(ground=np.ones((4, 3))), "ground=<4 by 3>"),
    (dict(ground=P.VGroup()), "it holds no mesh"),
    (dict(ground="head"), "what they grow out of"),
    (dict(roughness=2), "from 0, sleek, to 1, dull"),
    (dict(specular=-1), "from 0, no gloss"),
    (dict(motion_blur=3), "the share of the shutter"),
    (dict(scale_tilt=2), "less than a quarter turn"),
])
def test_what_cannot_be_is_refused(said, why):
    with refused(why):
        P.Strands(**{"points": coat(), "radius": .01, **said})


def test_a_part_of_each_is_not_drawn():
    scene = P.Scene()
    with refused("FadeIn"):
        scene.play(P.Create(P.Strands(coat(), .01)), run_time=1)
        scene.to_wire()


def test_what_a_surface_alone_has_is_refused():
    s = P.Strands(coat(), .01)
    for change in (lambda: setattr(s, "coat", 1), lambda: setattr(s, "metalness", 1), lambda: s.set(emission=P.RED), lambda: s.set(unlit=True),
                   lambda: s.set_color(P.ImagePaint(np.zeros((2, 2, 3), np.uint8)))):
        with pytest.raises(Exception, match="Strands"):
            change()


# -- as the scene plays ----------------------------------------------------------------------------------------------------------------
def test_they_are_written_with_every_column_where_it_belongs():
    s = P.Scene(fps=10)
    s.add(P.Strands(coat(), np.full(5, .01), np.ones((5, 3)), ground=np.ones((5, 3)), scale_tilt=.1), P.Strands(coat(), .01))
    s.wait(.2)
    a, b = (kind_of(n, fb.Lines) for n in nodes_of(s) if n.KindType() == fb.NodeKind.Lines)
    assert (a.Strand(), a.ScaleTilt(), a.WidthIn(), a.Covers(), a.CastsShadows()) == (4, .1, fb.LineWidth.Space, True, True)
    assert (a.Place(), a.Width(), a.Color(), a.Ground()) == (0, 1, 2, 3)
    assert (b.Place(), b.Width(), b.Color(), b.Ground(), b.ScaleTilt()) == (0, NONE, NONE, NONE, .035)
    assert any(n.KindType() == fb.NodeKind.Light for n in nodes_of(s)), "light falls on them, so the scene has some"


def test_their_look_changes(film):  # noqa: F811
    s = P.Strands(coat(), .01, P.RED, key="coat")
    film.scene.play(P.FadeIn(s, rate_func=P.linear), run_time=1)
    film.scene.play(s.animate.set(roughness=.8, specular=.5), rate_func=P.linear, run_time=1)
    film.scene.play(s.animate.set_color(P.BLUE).shift(P.RIGHT), run_time=1)
    film.scene.play(P.FadeOut(s), run_time=1)
    got = film.look("coat", "opacity", "roughness", "specular", "opacity", "base_color")
    assert got[0, 0] == pytest.approx(0, abs=.11) and got[5, 0] == pytest.approx(.5, abs=.06) and got[11, 0] == pytest.approx(1)
    assert got[10, 1:3] == pytest.approx((.3, 1)) and got[15, 1:3] == pytest.approx((.55, .75)) and got[21, 1:3] == pytest.approx((.8, .5))
    assert got[31, 4:7] == pytest.approx(tuple(srgb_to_linear(color(P.BLUE))), abs=1e-6)
    assert got[35, 3] == pytest.approx(.5, abs=.15)


def test_a_value_is_followed_and_a_copy_is_its_own(film):  # noqa: F811
    t = P.ValueTracker(.2)
    s = P.Strands(coat(), .01, roughness=t.value, key="coat")
    other = s.copy().shift(P.UP)
    other.roughness = .9
    film.scene.add(s, other)
    film.scene.play(t.animate.set_value(.6), rate_func=P.linear, run_time=1)
    assert other.node.table is s.node.table and other.roughness == .9
    got = film.look("coat", "roughness")
    assert got[0, 0] == pytest.approx(.2) and got[5, 0] == pytest.approx(.4) and got[-1, 0] == pytest.approx(.6)
