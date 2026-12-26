"""Light of its own, `emission=` times `emission_strength=`, and `unlit=True`: said when a thing is made and after, read back,
animated, followed, copied, and as the package has it at each frame."""

import json
import random
import subprocess
import warnings

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests import golden
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.ir.diagnostics import DiagnosticError
from palladion.theme.colors import color, srgb_to_linear
from palladion.timeline.takeover import TakenOverWarning

from ..emission import light as split
from .gltf_maker import png
from .test_images import picture
from .test_model import robot  # noqa: F401

X = P.expr
FPS = 10
SQUARE = [(0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0)], [(0, 1, 2), (0, 2, 3)]
THINGS = {
    "curve": lambda **k: P.Curve3D(lambda t: (X.cos(t), X.sin(t), t), t_range=(0, 2), samples=8, thickness=.05, **k),
    "curve through points": lambda **k: P.Curve3D([(0, 0, 0), (1, 0, 1), (1, 2, 0)], thickness=.05, **k),
    "line": lambda **k: P.Line3D(P.LEFT, P.RIGHT, **k), "dot": lambda **k: P.Dot3D(**k),
    "sphere": lambda **k: P.Sphere(**k), "box": lambda **k: P.Box(bevel=.1, **k), "cone": lambda **k: P.Cone(**k),
    "torus": lambda **k: P.Torus(**k), "extrusion": lambda **k: P.Extrusion(P.Triangle(), .5, **k),
    "surface": lambda **k: P.ParametricSurface(lambda u, v: (u, v, u * v), resolution=4, **k),
    "mesh": lambda **k: P.Mesh(*SQUARE, **k),
}
BODIES = {
    "arrow": lambda **k: P.Arrow3D(**k), "revolution": lambda **k: P.SolidOfRevolution([(1, 0), (1.5, .5), (1, 1), (1, 0)], **k),
    "opening": lambda **k: P.SolidOfRevolution([(1, 0), (1.5, .5), (1, 1), (1, 0)], angle=1 + X.time(), **k),
}


def linear(c, strength=1.0):
    return tuple(v * strength for v in srgb_to_linear(color(c)))


def light(thing):
    color, strength = split(thing.node)
    return tuple(float(c * strength) for c in color)


def surfaces(thing):
    return [thing] if thing._material() else [s for m in thing.submobjects for s in surfaces(m)]


def refused(match, code="EMISSION_INVALID"):
    return pytest.raises(DiagnosticError, match=f"(?s){code}.*{match}")


class Film:
    """A scene of ten frames a second, evaluated by the engine."""

    def __init__(self, exe, tmp_path):
        self.exe, self.tmp, self.scene = exe, tmp_path, P.Scene(fps=FPS)

    def light(self, *keys):
        """The light of each at every frame, frames by keys by three."""
        ev = golden.Evaluated(self.exe, self.scene, self.tmp)
        return np.array([[ev.prop(k, "emission", f) for k in keys] for f in range(len(ev.frames))])


@pytest.fixture
def film(pld_ir, tmp_path):  # noqa: F811
    return Film(pld_ir, tmp_path)


@pytest.mark.parametrize("name", [*THINGS, *BODIES])
def test_every_thing_of_space_takes_a_light_of_its_own_when_it_is_made(name):
    make = {**THINGS, **BODIES}[name]
    for thing in surfaces(make()):
        assert thing.emission is None and thing.emission_strength == 1 and "emission" not in str(thing.node.maps)
        assert light(thing) == (0, 0, 0) and not thing.node.children
    made = make(color=P.BLACK, emission=P.YELLOW, emission_strength=4)
    assert surfaces(made)
    for thing in surfaces(made):
        assert tuple(thing.node.base("emission")) == pytest.approx(linear(P.YELLOW, 4)) and not thing.node.children
        assert thing.emission == P.YELLOW and thing.emission_strength == 4
    assert made.emission == P.YELLOW and made.emission_strength == 4
    scene = P.Scene()
    scene.add(made)
    assert scene.to_wire()


def test_it_is_said_and_read_afterwards_by_the_same_words():
    ball = P.Sphere()
    ball.emission = P.RED
    assert light(ball) == pytest.approx(linear(P.RED)) and ball.emission == P.RED
    ball.emission_strength = 3
    assert light(ball) == pytest.approx(linear(P.RED, 3)) and (ball.emission, ball.emission_strength) == (P.RED, 3)
    assert ball.set(emission_strength=.5, emission=P.BLUE) is ball  # in any order
    assert light(ball) == pytest.approx(linear(P.BLUE, .5))
    ball.set(emission="#123456")
    assert ball.emission == P.ManimColor("#123456") and ball.emission_strength == .5
    ball.emission = None
    assert light(ball) == (0, 0, 0) and ball.emission is None and ball.emission_strength == .5  # as it was said
    new = P.Sphere().set(emission_strength=2, emission=P.WHITE)
    assert light(new) == (2, 2, 2)


def test_a_strength_of_a_thing_that_does_not_shine_is_refused_and_not_dropped():
    for make in (lambda: P.Sphere(emission_strength=4), lambda: P.Sphere().set(emission_strength=4),
                 lambda: P.Group(P.Sphere(), P.Box()).set(emission_strength=2), lambda: P.Sphere().animate.set(emission_strength=2)):
        with refused("emission="):
            make()
    assert P.Sphere(emission_strength=1).emission is None
    dark = P.Sphere(emission=P.BLACK, emission_strength=4)  # its colour is said: none
    ball = P.Sphere(emission=P.RED, emission_strength=.5).set(emission=None)
    dark.set(emission=ball.emission, emission_strength=ball.emission_strength)  # one's light given to another
    assert light(dark) == (0, 0, 0) and dark.set(emission=P.RED).emission_strength == .5
    for wrong in (-1, float("nan"), float("inf")):
        with refused("from 0"):
            P.Sphere(emission=P.RED, emission_strength=wrong)
    with pytest.raises(TypeError, match="gradient"):
        P.Sphere(emission=P.LinearGradient(P.RED, P.BLUE))


def test_a_group_and_an_arrow_pass_it_on_to_what_can_shine():
    lit, dark, flat = P.Sphere(emission=P.RED), P.Box(), P.Square()
    both = P.Group(lit, dark)
    both.set(emission_strength=2)  # of what shines
    assert light(lit) == pytest.approx(linear(P.RED, 2)) and light(dark) == (0, 0, 0)
    with pytest.raises(ValueError, match="not all alike"):
        both.emission
    both.emission = P.GREEN
    assert light(dark) == pytest.approx(linear(P.GREEN)) and light(lit) == pytest.approx(linear(P.GREEN, 2))
    assert both.emission == P.GREEN
    arrow = P.Arrow3D().set(emission=P.TEAL)
    assert light(arrow.rod) == light(arrow.tip) == pytest.approx(linear(P.TEAL))
    with refused("drawn flat.*brightness="):
        flat.emission = P.RED
    with refused("P.Sphere"):
        P.Group().emission = P.RED


def test_an_image_shines_as_it_is_in_front_of_a_lamp():
    glow = P.ImagePaint(picture())
    globe = P.Sphere(color=P.BLACK, emission=glow, emission_strength=.55)
    (m,) = globe.node.maps
    assert m.kind == "emission" and m.paint.node.pixels is glow.pixels and light(globe) == (.55,) * 3
    assert globe.emission is glow and globe.emission_strength == .55
    globe.emission_strength = 2
    assert light(globe) == (2, 2, 2) and globe.emission is glow
    twin = globe.copy()
    globe.emission = P.RED
    assert not globe.node.maps and not globe.node.children and light(globe) == pytest.approx(linear(P.RED, 2))
    assert twin.emission is glow and twin.node.maps[0].paint.node.parent is twin.node
    twin.emission = None
    assert not twin.node.maps and light(twin) == (0, 0, 0)
    with pytest.raises(DiagnosticError, match="no place"):
        P.Mesh(*SQUARE, emission=glow)
    worn = P.Box(color=glow, emission=glow)
    assert [m.kind for m in worn.node.maps] == ["color", "emission"] and len(worn.node.children) == 1  # one picture


def test_the_engine_has_the_product_while_both_are_animated(film):
    ball = P.Sphere(emission=P.RED, key="ball")
    film.scene.add(ball)
    film.scene.play(ball.animate(rate_func=P.linear).set(emission_strength=5))
    film.scene.play(ball.animate(rate_func=P.linear).set(emission=P.BLUE, emission_strength=1))
    film.scene.play(ball.animate(rate_func=P.linear, run_time=2).set(emission_strength=0),
                    ball.animate(rate_func=P.linear, run_time=1).set(emission=P.GREEN))  # one the colour, one the strength
    got = film.light("ball")[:, 0]
    red, blue, green = (np.array(linear(c)) for c in (P.RED, P.BLUE, P.GREEN))
    want = [red * (1 + 4 * k / FPS) for k in range(FPS)]
    want += [(red + (blue - red) * k / FPS) * (5 - 4 * k / FPS) for k in range(FPS)]
    want += [(blue + (green - blue) * min(k / FPS, 1)) * (1 - k / FPS / 2) for k in range(2 * FPS)]
    np.testing.assert_allclose(got[:len(want)], want, atol=1e-6)


def test_a_thing_without_light_begins_to_shine(film):
    ball = P.Curve3D([(0, 0, 0), (1, 0, 1), (1, 2, 0)], thickness=.05, key="ball")
    film.scene.add(ball)
    film.scene.play(ball.animate(rate_func=P.linear).set(emission=P.YELLOW, emission_strength=4))
    film.scene.wait(.2)
    assert ball.emission == P.YELLOW and ball.emission_strength == 4
    got = film.light("ball")[:, 0]
    assert got[0] == pytest.approx((0, 0, 0)) and got[-1] == pytest.approx(linear(P.YELLOW, 4))


def test_a_line_after_a_play_holds_from_there_and_a_read_answers_for_that_moment(film):
    ball, other = P.Sphere(emission=P.RED, key="ball"), P.Sphere(key="other")
    film.scene.add(ball, other)
    film.scene.play(ball.animate.shift(P.UP))
    ball.emission_strength = 3
    assert ball.emission_strength == 3 and ball.emission == P.RED
    film.scene.play(ball.animate.set(emission=P.BLUE))
    assert ball.emission == P.BLUE and ball.emission_strength == 3
    later = ball.copy().shift(P.RIGHT)
    assert light(later) == pytest.approx(linear(P.BLUE, 3)) and (later.emission, later.emission_strength) == (P.BLUE, 3)
    film.scene.add(P.Group(later).set(emission_strength=7))
    other.set(emission=ball.emission, emission_strength=ball.emission_strength)
    film.scene.wait(.5)
    ball.set(emission=None)
    film.scene.wait(.1)
    got = film.light("ball", "other")
    assert got[FPS - 1, 0] == pytest.approx(linear(P.RED)) and got[FPS, 0] == pytest.approx(linear(P.RED, 3))
    assert got[2 * FPS - 1, 1] == pytest.approx((0, 0, 0)) and got[2 * FPS, 1] == pytest.approx(linear(P.BLUE, 3))
    assert got[-3, 0] == pytest.approx(linear(P.BLUE, 3)) and got[-1, 0] == pytest.approx((0, 0, 0))
    assert light(later) == pytest.approx(linear(P.BLUE, 7))


def test_roughness_and_metalness_answer_for_the_moment_too():
    ball, scene = P.Sphere(roughness=.2), P.Scene()
    scene.add(ball)
    scene.play(ball.animate.set(roughness=.8, metalness=.4))
    assert ball.roughness == pytest.approx(.8) and ball.metalness == pytest.approx(.4)
    ball.roughness = .1
    assert ball.roughness == pytest.approx(.1) and ball.copy().roughness == pytest.approx(.1)


def test_plays_in_a_row_start_from_what_the_one_before_leaves(film):
    ball = P.Sphere(emission=P.RED, key="ball")
    film.scene.add(ball)
    film.scene.play(P.Succession(ball.animate(rate_func=P.linear).set(emission_strength=4), ball.animate(rate_func=P.linear).set(emission=P.BLUE)))
    film.scene.wait(.1)
    got = film.light("ball")[:, 0]
    assert got[FPS] == pytest.approx(linear(P.RED, 4)) and got[-1] == pytest.approx(linear(P.BLUE, 4))


def test_it_follows_a_value_and_can_be_followed(film):
    power = P.ValueTracker(1)
    ball = P.Sphere(emission=P.interpolate_color(P.RED, P.BLUE, power.value / 4), emission_strength=power.value, key="ball")
    twin = P.Box(key="twin", emission=P.GREEN, emission_strength=2 * ball.live.emission_strength)
    plain = P.Box(key="plain", emission=P.GREEN, emission_strength=2)
    third = P.Box(key="third", emission=plain.live.emission)
    film.scene.add(ball, twin, plain, third)
    film.scene.play(power.animate(rate_func=P.linear).set_value(3), plain.animate(rate_func=P.linear).set(emission=P.RED))
    got = film.light("ball", "twin", "plain", "third")
    for k in (0, 5, 9):
        v = 1 + 2 * k / FPS
        assert got[k, 0] == pytest.approx(linear(P.interpolate_color(P.RED, P.BLUE, v / 4), v), abs=1e-6)
        assert got[k, 1] == pytest.approx(linear(P.GREEN, 2 * v), abs=1e-6)
        assert got[k, 3] * 2 == pytest.approx(got[k, 2], abs=1e-6)


def followed(film, script, word, start):
    """What `script` makes of a ball's `word`, and what it answers at its reads."""
    film.scene = P.Scene(fps=FPS)
    t = P.ValueTracker(.2)
    ball = P.Sphere(emission=P.WHITE, key="ball", **{word: start})
    film.scene.add(ball)
    read = []
    script(film.scene, ball, lambda v: {word: v}, t, lambda: read.append(getattr(ball, word)))
    ev = golden.Evaluated(film.exe, film.scene, film.tmp)
    return [ev.prop("ball", {"emission_strength": "emission"}.get(word, word), f)[0] for f in range(len(ev.frames))], read


def to_a_number_and_back(s, ball, say, t, read):
    ball.set(**say(t.value))
    s.play(ball.animate.set(**say(.9)), t.animate.set_value(.4))
    s.play(t.animate.set_value(.6))


def from_a_line_on(s, ball, say, t, read):
    s.play(ball.animate.shift(P.UP))
    read()
    ball.set(**say(t.value))
    s.play(t.animate.set_value(.6))
    ball.set(**say(.25))
    read()
    s.play(t.animate.set_value(.1))


def to_a_value(s, ball, say, t, read):
    s.play(ball.animate.set(**say(t.value)), t.animate.set_value(.4))
    s.play(t.animate.set_value(.6))
    s.play(ball.animate.set(**say(.8)))
    read()


def one_after_another(s, ball, say, t, read):
    s.play(P.Succession(ball.animate.set(**say(.9)), P.Do(ball.set, **say(.1)), ball.animate.set(**say(.5))))
    read()
    s.play(ball.animate(rate_func=P.there_and_back).set(**say(1.)))
    read()


@pytest.mark.parametrize("script", [to_a_number_and_back, from_a_line_on, to_a_value, one_after_another])
def test_it_goes_by_a_value_as_the_rest_of_a_surface_does(film, script):
    got, want = (followed(film, script, word, .3) for word in ("emission_strength", "roughness"))
    np.testing.assert_allclose(got[0], want[0], atol=1e-6)
    assert got[1] == pytest.approx(want[1])


@pytest.mark.parametrize("word, prop", [("emission_strength", "emission"), ("roughness", "roughness"), ("metalness", "metalness")])
@pytest.mark.parametrize("early", [True, False])
def test_a_line_after_a_play_ends_what_it_went_by(film, word, prop, early):
    t = P.ValueTracker(.2)
    ball = P.Sphere(emission=P.WHITE, key="ball", **{word: t.value if early else .3})
    film.scene.add(ball)
    film.scene.play(t.animate.set_value(.4))
    if not early:
        ball.set(**{word: t.value})
    film.scene.play(t.animate.set_value(.6))
    ball.set(**{word: .25})
    assert getattr(ball, word) == .25
    film.scene.play(t.animate.set_value(.1))
    ev = golden.Evaluated(film.exe, film.scene, film.tmp)
    got = [ev.prop("ball", prop, f)[0] for f in range(len(ev.frames))]
    assert got[FPS] == pytest.approx(.4) and max(got[FPS:2 * FPS]) > .55 and got[2 * FPS:] == pytest.approx([.25] * (len(got) - 2 * FPS))


def goes_by_anothers(s, make, say, live, t):
    b, c = make("b", .3), make("c", .5)
    c.set(**say(live(b) / 2))
    s.add(b, c)
    s.play(b.animate.set(**say(.8)))
    word, = say(0)
    c.set(**say(getattr(c, word) * 1.2))
    s.play(b.animate.set(**say(.4)))
    s.play(c.animate.set(**say(live(b) / 2)))
    s.play(b.animate.set(**say(.6)))
    return b, c


def copied_together(s, make, say, live, t):
    b, c = make("b", .3), make("c", .5)
    c.set(**say(live(b) / 2))
    g = P.Group(b, c)
    s.add(g)
    s.play(b.animate.set(**say(.8)))
    h = g.copy()
    h[0].node.key, h[1].node.key = "b2", "c2"
    s.add(h)
    s.play(h[0].animate.set(**say(.2)))
    return b, c, *h


def another_words_line(s, make, say, live, t):
    b = make("b", .3)
    s.add(b)
    s.play(b.animate.shift(P.UP))
    b.animate.set(**say(.9))  # a chain that nobody plays
    b.set(metalness=t.value)
    live(b)
    b.always.move_to(P.RIGHT * t.value)
    s.play(t.animate.set_value(.6), b.animate.set(**say(.7)))
    return b,


def from_its_own(s, make, say, live, t):
    b = make("b", .3)
    s.add(b)
    s.play(b.animate.shift(P.UP))
    b.set(**say(live(b) + .2))
    s.wait(.5)
    return b,


@pytest.mark.parametrize("script", [goes_by_anothers, copied_together, another_words_line, from_its_own])
def test_what_goes_by_a_light_goes_as_by_a_roughness(film, script):
    said = []
    for word, prop in (("emission_strength", "emission"), ("roughness", "roughness")):
        film.scene = P.Scene(fps=FPS)
        t = P.ValueTracker(.2)
        things = script(film.scene, lambda key, v, word=word: P.Sphere(emission=P.WHITE, key=key, **{word: v}),
                        lambda v, word=word: {word: v}, lambda m, word=word: getattr(m.live, word), t)
        reads = []
        for m in things:
            try:
                v = getattr(m, word)
            except DiagnosticError as e:
                v = str(e).replace(word, "").partition(" is read after ")[2][:40]
            reads.append("goes by a value" if isinstance(v, X.Expr) else v)
        film.scene.wait(.2)
        ev = golden.Evaluated(film.exe, film.scene, film.tmp)
        said.append((reads, [[ev.prop(m.node.key, prop, f)[0] for f in range(len(ev.frames))] for m in things]))
    assert [a == (b if isinstance(b, str) else pytest.approx(b)) for a, b in zip(said[0][0], said[1][0], strict=True)] == [True] * len(things)
    np.testing.assert_allclose(said[0][1], said[1][1], atol=1e-6)


def test_what_is_placed_by_a_light_is_not_placed_by_what_it_was():
    s, ball, dot = P.Scene(), P.Sphere(emission=P.WHITE, emission_strength=.3), P.Dot3D()
    dot.move_to(P.RIGHT * ball.live.emission_strength)
    s.add(ball, dot)
    s.play(ball.animate.set(emission_strength=3))
    with pytest.raises((DiagnosticError, TypeError)):
        float(dot.get_center()[0])


def test_a_change_inside_a_play_that_goes_stale_is_refused_as_any_paint_is():
    for first, then in ((dict(emission=P.PURE_RED), dict(emission=P.WHITE)), (dict(metalness=.5), dict(metalness=0))):
        s, ball, t = P.Scene(), P.Sphere(emission=P.WHITE), P.ValueTracker(2)
        s.add(ball)
        word = "emission_strength" if "emission" in first else "roughness"
        with pytest.raises(DiagnosticError, match="line of its own"):
            s.play(P.Succession(ball.animate.set(**first), P.Do(ball.set, **then, **{word: t.value}), P.Wait(.5)))
            s.to_wire()


def test_a_read_that_nothing_here_can_answer_names_the_live_one():
    ball, scene = P.Sphere(emission=P.RED), P.Scene()
    scene.add(ball)
    scene.play(ball.animate(rate_func=lambda t: .5 * t).set(emission_strength=3))
    for word in ("emission", "emission_strength"):
        with pytest.raises(DiagnosticError, match=f"live.{word}. reads it"):
            getattr(ball, word)


def test_an_updater_that_has_to_run_is_told_to_give_a_value_instead():
    from palladion.animation import bake

    ball, scene, state = P.Sphere(emission=P.RED), P.Scene(), {"v": 1.0}

    def step(m, dt):
        state["v"] = state["v"] * 1.7 % 1
        m.emission_strength = state["v"]

    ball.add_updater(step)
    scene.add(ball)
    scene.wait(1)
    with pytest.raises(Exception, match="(?s)changes its emission_strength.*emission_strength=t.value"):
        bake.record(scene)


def test_a_copy_and_a_group_have_their_own(film):
    ball = P.Sphere(emission=P.RED, key="ball")
    ball.live.emission_strength  # read as it goes from here on
    film.scene.add(ball)
    twin = ball.copy()
    film.scene.add(twin)
    film.scene.play(ball.animate.set(emission_strength=9))
    assert twin.emission_strength == 1 and ball.emission_strength == 9 and light(P.Sphere(emission=P.RED)) == pytest.approx(linear(P.RED))
    both = P.Group(ball, twin)
    film.scene.play(both.animate.set(emission=P.BLUE))
    film.scene.wait(.1)
    assert twin.emission == P.BLUE and twin.emission_strength == 1
    assert film.light("ball")[-1, 0] == pytest.approx(linear(P.BLUE, 9))


def test_each_copy_of_a_table_has_its_own():
    rows = P.Rows(place=np.eye(3), tint=[P.RED, P.GREEN, P.BLUE], power=[1, 2, 3])
    clock = P.ValueTracker(1)
    field = P.Copies(lambda r: P.Sphere(color=P.BLACK, emission=r.tint, emission_strength=r.power * clock.value), rows)
    from palladion.core.lighting import _OfRow

    ball = surfaces(field)[0]
    for row, c in enumerate((P.RED, P.GREEN, P.BLUE)):
        got = [float(_OfRow(rows.table, row).value(X.lift(e), None)) for e in ball.node.base("emission")]
        assert got == pytest.approx(linear(c, row + 1), abs=1e-6)
    scene = P.Scene()
    scene.add(field)
    scene.play(clock.animate.set_value(3))
    assert scene.to_wire()
    one = P.Copies(P.Sphere(emission=P.RED, emission_strength=clock.value), rows)
    scene = P.Scene()
    scene.add(one)
    scene.play(clock.animate.set_value(3))
    assert scene.to_wire()
    with refused("column"):
        ball.animate.set(emission_strength=2)


def test_what_is_unlit_shows_its_colour_and_nothing_else():
    globe = P.Sphere(color=P.RED, unlit=True)
    assert globe.unlit is True and globe.node.domain == 1 and P.Sphere().unlit is False and P.Sphere().node.domain == 0
    scene = P.Scene()
    scene.add(globe)
    before = scene.to_wire()
    assert b"default_light" not in before  # nothing there takes light
    globe = P.Sphere(color=P.RED)
    globe.unlit = True
    assert globe.set(unlit=False).node.domain == 0
    both = P.Group(P.Sphere(), P.Arrow3D()).set(unlit=True)
    assert all(s.unlit for s in surfaces(both)) and both.unlit is True and both.copy()[0].unlit
    for make in (lambda: P.Sphere(emission=P.RED, unlit=True), lambda: P.Sphere(emission=P.RED).set(unlit=True),
                 lambda: P.Sphere(unlit=True).set(emission=P.RED), lambda: P.Sphere(unlit=True).animate.set(emission=P.RED)):
        with refused("color=P.BLACK, metalness=1"):
            make()
    P.Sphere(color=P.BLACK, metalness=1, emission=P.RED)  # what it says to write
    P.Sphere(emission=P.RED).set(unlit=True, emission=None)
    with pytest.raises(NotImplementedError, match="whole film"):
        globe.animate.set(unlit=True)
    scene = P.Scene()
    scene.add(ball := P.Sphere())
    scene.play(ball.animate.shift(P.UP))
    with pytest.raises(NotImplementedError, match="whole film"):
        ball.unlit = True


def test_an_updater_says_it_too(film):
    ball, t = P.Sphere(emission=P.RED, key="ball"), P.ValueTracker(1)
    ball.add_updater(lambda m: m.set(emission_strength=t.get_value()))
    film.scene.add(ball)
    film.scene.play(t.animate(rate_func=P.linear).set_value(4))
    np.testing.assert_allclose(film.light("ball")[:FPS, 0], [linear(P.RED, 1 + 3 * k / FPS) for k in range(FPS)], atol=1e-6)


def test_a_curve_drawn_on_shines_all_along(film):
    curve = P.Curve3D([(0, 0, 0), (1, 0, 1), (1, 2, 0)], thickness=.05, emission=P.YELLOW, emission_strength=2, unlit=False, key="it")
    film.scene.play(P.Create(curve), curve.animate(rate_func=P.linear).set(emission_strength=4))
    ev = golden.Evaluated(film.exe, film.scene, film.tmp)
    for frame in (0, 5):
        lights = [[float.fromhex(v) for v in n["properties"]["emission"]] for n in ev.frames[frame].values()]
        lights = [one for one in lights if any(one)]
        assert len(lights) == 1 + len(curve.node.children) - 3  # the start, the rest and the stretches; not its light's own values
        assert all(one == pytest.approx(linear(P.YELLOW, 2 + .2 * frame), abs=1e-6) for one in lights)


def test_a_model_brings_its_own_light_and_reads_it_back(robot, tmp_path):  # noqa: F811
    def lamps(m):
        m.doc["materials"][1] |= {"emissiveFactor": [1, .5, 0], "extensions": {"KHR_materials_emissive_strength": {"emissiveStrength": 4}}}

    r = robot(lamps)
    lamp = r["red"]
    assert light(lamp) == (4, 2, 0) and lamp.emission_strength == 4
    assert srgb_to_linear(lamp.emission) == pytest.approx((1, .5, 0)) and r["head"].emission is None
    r.set(emission_strength=2)
    assert light(lamp) == pytest.approx((2, 1, 0)) and light(r["head"]) == (0, 0, 0)
    assert light(robot(lamps, emission_strength=0)["red"]) == (0, 0, 0)
    whole = robot(emission=P.BLUE, emission_strength=3)
    assert robot(lamps, emission=None, unlit=True)["red"].unlit and light(robot(lamps, emission=None)["red"]) == (0, 0, 0)
    assert light(whole["head"]) == light(whole["red"]) == pytest.approx(linear(P.BLUE, 3)) and whole.emission == P.BLUE
    scene = P.Scene()
    scene.add(r)
    scene.play(r["body"].animate.set(emission_strength=0), r["head"].animate.set(emission=P.RED))
    assert lamp.emission_strength == 0 and srgb_to_linear(lamp.emission) == pytest.approx((1, .5, 0)) and r["head"].emission == P.RED
    assert scene.to_wire()


def test_an_image_of_a_models_light_is_read_back_and_keeps_its_tint(robot):  # noqa: F811
    def screen(m):
        m.add("images", bufferView=m.view(png(picture())), mimeType="image/png")
        m.add("textures", source=0)
        m.doc["materials"][1] |= {"emissiveFactor": [1, .5, .5], "emissiveTexture": {"index": 0}}
        for mesh in m.doc["meshes"]:
            for one in mesh["primitives"]:
                one["attributes"]["TEXCOORD_0"] = m.rows([(0, 0)] * 8)

    red = robot(screen)["red"]
    assert isinstance(red.emission, P.ImagePaint) and (red.emission.pixels == picture()).all() and red.emission_strength == 1
    place = red.node.maps[0].paint.place
    red.emission_strength = 3
    assert light(red) == (3, 1.5, 1.5)
    red.emission = red.emission  # what it has
    assert red.node.maps[0].paint.place == place


def test_a_file_that_says_unlit_is_drawn_so(robot):  # noqa: F811
    def flat(m):
        m.doc["materials"][1] |= {"extensions": {"KHR_materials_unlit": {}}, "emissiveFactor": [1, 1, 1]}

    r = robot(flat)
    assert r["red"].unlit and not r["head"].unlit and light(r["red"]) == (0, 0, 0)
    assert not robot(flat, without=("unlit materials",))["red"].unlit
    with pytest.raises(ValueError, match="not all alike"):
        r.unlit
    r.unlit = False
    assert not r["red"].unlit


def test_one_frame_alone_has_the_light_of_the_film(film):
    def scene():
        s = P.Scene(fps=FPS)
        ball = P.Sphere(emission=P.RED, key="ball")
        s.add(ball)
        s.play(ball.animate(rate_func=P.linear).set(emission_strength=5))
        s.play(ball.animate(rate_func=P.linear).set(emission=P.BLUE))
        s.play(P.FadeOut(ball))
        return s

    film.scene = scene()
    whole = film.light("ball")[:, 0]
    for frame in (0, 4, 13, 24):
        wire, package = film.tmp / "one.wire", film.tmp / "one.pldn"
        wire.write_bytes(scene().to_wire(at=frame / FPS))
        subprocess.run([film.exe, "build", str(wire), "-o", str(package)], check=True)
        dump = json.loads(subprocess.run([film.exe, "dump", str(package)], check=True, capture_output=True, text=True).stdout)
        at = next(str(n["id"]) for n in dump["composition"]["nodes"] if n.get("key") == "ball")
        lines = subprocess.run([film.exe, "evaluate", str(package)], check=True, capture_output=True, text=True).stdout.splitlines()
        got = [float.fromhex(v) for v in json.loads(lines[frame])["nodes"][at]["properties"]["emission"]]
        assert got == pytest.approx(whole[frame], abs=1e-6)


@pytest.mark.parametrize("seed", range(40))
def test_random_scripts_against_the_sum_by_hand(seed, film):
    """Things that shine or don't, alone and in groups, plays beside and after one another, lines between them, reads and
    copies: each colour and each strength goes straight from what it was to what it is told."""
    rng = random.Random(seed)
    colors = [P.RED, P.BLUE, P.GREEN, P.YELLOW, P.WHITE, P.ManimColor("#336699")]
    things, state, moves, at = {}, {}, [], 0  # moves: (key, which, first frame, frames, from, to)

    def make(key, like=None):
        if like is None:
            shines = rng.random() < .7
            c, s = rng.choice(colors), rng.choice([1, 2, .5, 4])
            thing = rng.choice([P.Sphere, P.Box, P.Line3D])(key=key, **({"emission": c, "emission_strength": s} if shines else {}))
            state[key] = {"color": np.array(linear(c)) if shines else np.zeros(3), "strength": s if shines else 1.0}
        else:
            thing = things[like].copy()
            state[key] = {k: np.array(v) if k == "color" else v for k, v in state[like].items()}
            thing.node.key = key
        things[key] = thing
        film.scene.add(thing)

    def told(key, frames, said):
        for which, to in said.items():
            moves.append((key, which, at, frames, state[key][which], to))
            state[key][which] = to

    for k in range(3):
        make(f"m{k}")
    start = {k: dict(v) for k, v in state.items()}
    born = dict.fromkeys(state, 0)
    for step in range(8):
        keys = rng.sample(sorted(things), rng.randint(1, len(things)))
        c, s = rng.choice(colors), rng.choice([0, 1, 3, 6.5])
        said = rng.choice([{"color": c}, {"strength": s}, {"color": c, "strength": s}])
        if "color" not in said:
            keys = [k for k in keys if state[k]["color"].any()]
        if not keys:
            continue
        words = {"color": "emission", "strength": "emission_strength"}
        given = {words[k]: v for k, v in said.items()}
        numbers = {k: np.array(linear(v)) if k == "color" else float(v) for k, v in said.items()}
        kind = rng.choice(["play", "group", "line", "copy", "beside"])
        if kind == "copy":
            key = f"c{step}"
            make(key, rng.choice(sorted(things)))
            start[key], born[key] = dict(state[key]), at
            continue
        if kind == "line":
            for key in keys:
                things[key].set(**given)
                told(key, 0, numbers)
        else:
            frames = rng.choice([5, 10])
            pace = {"rate_func": P.linear, "run_time": frames / FPS}
            if kind == "group":
                film.scene.play(P.Group(*(things[k] for k in keys)).animate(**pace).set(**given))
            elif kind == "beside" and len(given) == 2:
                film.scene.play(*(things[k].animate(**pace).set(**{w: v}) for k in keys for w, v in given.items()))
            else:
                film.scene.play(*(things[k].animate(**pace).set(**given) for k in keys))
            for key in keys:
                told(key, frames, numbers)
            at += frames
        if rng.random() < .5:
            key = rng.choice(keys)
            assert things[key].emission_strength == pytest.approx(state[key]["strength"], abs=1e-6)
            if state[key]["color"].any():
                assert srgb_to_linear(things[key].emission) == pytest.approx(state[key]["color"], abs=1e-6)
    film.scene.wait(.2)
    got = film.light(*sorted(things))
    for i, key in enumerate(sorted(things)):
        for frame in range(born[key], len(got)):
            now = dict(start[key])
            for of, which, first, frames, a, b in moves:
                if of == key and frame >= first:
                    now[which] = b if frames == 0 or frame >= first + frames else a + (b - a) * (frame - first) / frames
            np.testing.assert_allclose(got[frame, i], now["color"] * now["strength"], atol=1e-5, err_msg=f"{key} at {frame}")


def _one_step(rng, step, t, things, scene):
    both = lambda v: {"emission_strength": v, "roughness": v}  # noqa: E731
    amount = rng.choice([round(rng.random(), 2), t.value, t.value * .5])
    some = rng.sample(things, rng.randint(1, len(things)))
    kind = rng.choice(["play", "group", "line", "value", "after", "copy", "back"])
    if kind == "play":
        scene.play(*(m.animate(run_time=.5).set(**both(amount)) for m in some), t.animate(run_time=.3).set_value(rng.random()))
    elif kind == "group":
        scene.play(P.Group(*some).animate(run_time=.5, lag_ratio=.2).set(**both(amount)))
    elif kind == "line":
        some[0].set(**both(amount))
    elif kind == "value":
        scene.play(t.animate(run_time=.5).set_value(rng.random()))
    elif kind == "after":
        scene.play(P.Succession(some[0].animate(run_time=.3).set(**both(amount)), some[0].animate(run_time=.3).set(**both(.7))))
    elif kind == "back":
        scene.play(some[0].animate(run_time=.5, rate_func=P.there_and_back).set(**both(amount)))
    elif len(things) < 6:
        twin = some[0].copy()
        things.append(twin)
        twin.node.key = f"c{step}"
        scene.add(twin)


@pytest.mark.parametrize("seed", range(60))
def test_random_scripts_with_values_go_as_roughness_goes(seed, film):
    """The strength of a white light and the roughness of one thing, told the same all through: numbers and values, at lines
    and in plays, in groups, one after another, and by copies."""
    rng, t = random.Random(seed), P.ValueTracker(.5)
    things = [P.Sphere(emission=P.WHITE, emission_strength=v, roughness=v, key=f"m{k}")
              for k, v in enumerate((.3, t.value, 1 - t.value))]
    film.scene.add(*things)
    for step in range(9):
        try:
            _one_step(rng, step, t, things, film.scene)
        except DiagnosticError as e:  # how one stands is not known here, of its roughness either
            assert "roughness" in str(e)
            continue
        some = things[-1:] + things[:1]
        said = []
        for word in ("emission_strength", "roughness"):
            try:
                v = getattr(some[step % 2], word)
                said.append(float(v) if isinstance(v, (int, float)) else "goes by a value")
            except DiagnosticError as e:
                said.append(str(e).replace(word, "").partition(" is read after ")[0])
        assert said[0] == (pytest.approx(said[1]) if isinstance(said[1], float) else said[1])
    film.scene.wait(.2)
    ev = golden.Evaluated(film.exe, film.scene, film.tmp)
    for m in things:
        got, want = ([ev.prop(m.node.key, prop, f)[0] for f in range(len(ev.frames))] for prop in ("emission", "roughness"))
        np.testing.assert_allclose(got, want, atol=1e-6, err_msg=m.node.key)


def _overlapping(rng, t, things) -> tuple:
    """Animations of one play that change the light and the finish of some things alike, and how long they last together."""
    out, inks, ends = [], [P.RED, P.BLUE, P.GREEN, P.WHITE], 0
    for _ in range(rng.randint(2, 5)):
        i, k = sorted(rng.sample(range(len(things)), 2))
        a, b, v, ink = things[i], things[k], rng.choice([.1, .4, .9]), rng.choice(inks)
        frames, at = rng.choice([3, 5, 8, 12]), rng.randint(0, 9)
        kind = rng.choice(["to", "to", "colour", "both", "accent", "value", "from another", "group", "lag"])
        x = (P.Group(a, b) if kind in ("group", "lag") else a).animate(run_time=frames / FPS, **{
            "accent": {"rate_func": P.there_and_back}, "lag": {"lag_ratio": .3}}.get(kind, {"rate_func": rng.choice([P.linear, P.smooth])}))
        if kind in ("colour", "both"):
            x = x.set(emission=ink, color=ink)
        if kind != "colour":
            of = {"value": lambda: (t.value,) * 2, "from another": lambda: (b.live.emission_strength, b.live.roughness)}.get(
                kind, lambda: (v, v))()
            x = x.set(emission_strength=of[0], roughness=of[1])
        out.append(x.delay(at / FPS))
        ends = max(ends, at + frames)
    if rng.random() < .5:
        out.append(t.animate(run_time=.7).set_value(rng.random()))
        ends = max(ends, 7)
    return out, ends


@pytest.mark.parametrize("seed", range(80))
def test_a_light_told_twice_at_once_goes_as_roughness_and_colour_go(seed, film):
    """Plays whose animations of one thing overlap, a line or another play after them: a later one takes over, an accent gives
    back, and a read afterwards is what the film leaves, of the light as of the rest."""
    rng, t = random.Random(seed), P.ValueTracker(.5)
    goes_by, now, read = rng.random() < .3, 0, []
    things = [P.Sphere(emission=P.WHITE, color=P.WHITE, emission_strength=v, roughness=v, key=f"m{k}")
              for k, v in enumerate((.3, t.value if goes_by else .6, .8))]
    film.scene.add(t, *things)
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        for _ in range(rng.randint(1, 3)):
            items, frames = _overlapping(rng, t, things)
            film.scene.play(*items)
            now += frames
            m, unknown = rng.choice(things), []
            for word in ("roughness", "emission_strength", "color", "emission"):
                try:
                    v = getattr(m, word)
                except DiagnosticError as e:
                    assert e.code == "PLAY_READ_UNKNOWN"
                    unknown.append(word)
                    continue
                if isinstance(v, (int, float, P.ManimColor)):
                    read.append((m.node.key, now, word, v if isinstance(v, (int, float)) else srgb_to_linear(v)))
            assert ("emission_strength" not in unknown or "roughness" in unknown) and ("emission" not in unknown or "color" in unknown)
            film.scene.wait(1 / FPS)
            now += 1
            if rng.random() < .3 and not goes_by:
                m.set(emission_strength=.25, roughness=.25)
        film.scene.wait(.2)
        ev = golden.Evaluated(film.exe, film.scene, film.tmp)
    looks = {m.node.key: {prop: np.array([ev.prop(m.node.key, prop, f) for f in range(len(ev.frames))])
                          for prop in ("emission", "roughness", "base_color")} for m in things}
    for key, look in looks.items():
        np.testing.assert_allclose(look["emission"], look["base_color"][:, :3] * look["roughness"], atol=2e-6, err_msg=key)
    for key, frame, word, v in read:
        left = looks[key]["roughness" if word in ("emission_strength", "roughness") else "base_color"][frame]
        np.testing.assert_allclose(left[:3], v, atol=1e-5, err_msg=f"{word} of {key} at {frame}")


def test_of_two_that_start_together_the_one_that_never_shows_is_told_by_its_word():
    s, ball, t = P.Scene(fps=FPS), P.Sphere(emission=P.WHITE, key="ball"), P.ValueTracker(.5)
    s.add(ball)
    s.play(ball.animate.set(emission_strength=2, emission=P.RED), ball.animate.set(emission_strength=3, emission=P.BLUE))
    with pytest.warns(TakenOverWarning, match="never changes the emission and emission strength of Sphere 'ball'"):
        s.to_wire()
    s, lamp = P.Scene(fps=FPS), P.Sphere(emission=P.WHITE, emission_strength=t.value, key="lamp")
    s.add(t, lamp)
    s.play(lamp.animate.set(emission_strength=2), lamp.animate.set(emission_strength=3).delay(.5))
    lamp.set(emission_strength=.2)
    with refused("Two clips move lamp's emission_strength at once", "PROPERTY_CONFLICT"):
        s.to_wire()


def test_light_in_the_air_is_light_already():
    halo = P.Halo(unlit=True)
    assert halo.unlit and halo.emission is None
    halo.unlit = False
    assert halo.node.domain == 0
    with refused("strength="):
        halo.emission = P.RED
    both = P.Group(halo, P.Sphere()).set(emission=P.RED, emission_strength=2)
    assert light(both[1]) == pytest.approx(linear(P.RED, 2)) and both.emission == P.RED


def test_a_glow_adds_to_it_and_leaves_what_was_said(film):
    ball = P.Sphere(color=P.BLACK, emission=P.RED, emission_strength=2, key="ball", glow=P.Glow(white=1))
    plain = P.Sphere(color=P.BLACK, emission=P.RED, emission_strength=2, key="plain")
    film.scene.add(ball, plain)
    film.scene.play(ball.animate(rate_func=P.linear).set(emission_strength=4), plain.animate(rate_func=P.linear).set(emission_strength=4))
    assert (ball.emission, ball.emission_strength) == (P.RED, 4)
    twin = ball.copy().set(emission=P.BLUE)
    twin.node.key = "twin"
    film.scene.add(twin)
    film.scene.wait(.1)
    got = film.light("ball", "plain", "twin")
    np.testing.assert_allclose(got[:FPS, 0] - got[:FPS, 1], 1, atol=1e-6)  # the white that the glow brings
    assert got[-1, 2] == pytest.approx(np.array(linear(P.BLUE, 4)) + 1, abs=1e-6)
    still = P.Sphere(color=P.BLACK, emission=P.RED, glow=True)
    s = P.Scene()
    s.add(still)
    s.to_wire()
    assert light(still.copy()) == pytest.approx(linear(P.RED)) and still.emission_strength == 1 and still.copy().emission == P.RED


def test_a_shader_gives_all_of_a_surfaces_look_its_light_too():
    from palladion.shader.tests.test_materials import marble

    for said in ({"emission": P.RED}, {"unlit": True}):
        with pytest.raises(DiagnosticError, match=f"{next(iter(said))}= beside the material"):
            P.Sphere(material=marble(), **said)
        with pytest.raises(DiagnosticError, match=f"{next(iter(said))}= beside the material"):
            P.Torus(material=marble()).set(**said)
    ball = P.Sphere(emission=P.RED, emission_strength=3)
    ball.material = marble()
    assert light(ball) == (0, 0, 0)
    with pytest.raises(DiagnosticError, match="emission= beside the material"):
        ball.animate.set(emission=P.BLUE)
    shown = P.Box(unlit=True)
    shown.material = marble()
    assert not shown.unlit
