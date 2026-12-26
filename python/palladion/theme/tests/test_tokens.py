"""Themes: names for colours, lines, corners, type, shadows and glows, and a scene that goes over from one into another."""

from __future__ import annotations

import dataclasses
import json
import struct
import subprocess
from fractions import Fraction

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import RecordedBoxes, effects, using_measure_provider
from palladion.theme import tokens
from palladion.theme.colors import srgb_to_linear

DAY = P.Theme(ink="#2b1d2f", coat="#d8573c", sky=("#8fd0ee", "#fdf3da"), line=3, corner=.12, big=60, edge=lambda t: t["coat"].darker(.3),
              soft=P.Shadow(color="#3b2a5e", opacity=.3), outline="ink", background="#fdf3da", color="ink", stroke_width="line")
NIGHT = DAY.but(coat="#6a3357", sky=("#0b1030", "#3b2a5e"), line=6, corner=.4, background="#0b1030", soft=P.Shadow(color="#000000", opacity=.6))


@pytest.fixture(autouse=True)
def _theme():
    before = P.current_theme()
    yield
    P.set_theme(before)


def rgb(c) -> tuple:
    return tuple(P.ManimColor(c))


def frames(scene, tmp, pld_ir, *, at=None) -> list[dict]:  # noqa: F811
    """What the engine evaluates at each frame: each keyed node's properties, and the background's."""
    (tmp / "s.wire").write_bytes(scene.to_wire() if at is None else scene.to_wire(at=at))
    run = lambda *a: subprocess.run([pld_ir, *a], capture_output=True, text=True, check=True).stdout  # noqa: E731
    run("build", str(tmp / "s.wire"), "-o", str(tmp / "s.pldn"))
    ids = {str(n["id"]): n.get("key") or n.get("type_name") for n in json.loads(run("dump", str(tmp / "s.pldn")))["composition"]["nodes"]}
    number = lambda v: float.fromhex(v) if isinstance(v, str) else v  # noqa: E731
    return [{ids[k]: {p: [number(x) for x in v] for p, v in n["properties"].items()} for k, n in json.loads(line)["nodes"].items() if ids.get(k)}
            for line in run("evaluate", str(tmp / "s.pldn")).splitlines()]


def scene_of(named: bool, moves: bool) -> P.Scene:
    say = (lambda n: n) if named else (lambda n: DAY[n])
    s = P.Scene(fps=10, theme=DAY)
    sky = P.LinearGradient("sky") if named else P.LinearGradient(*DAY["sky"])
    card = P.RoundedRectangle(corner_radius=say("corner"), fill_color=sky, stroke_color=say("edge"), shadow=say("soft"))
    dot = P.Circle(color=say("coat"), fill_opacity=.5, stroke_width=say("line"))
    words = P.VGroup(P.Text("Vol", color=say("outline"), font_size=say("big")), P.MathTex("x^2", color=say("coat"))).arrange(P.RIGHT)
    s.add(card, dot, words)
    if moves:
        s.play(dot.animate.shift(P.UP).set_fill(say("ink")), run_time=.5)
    s.wait(.2)
    return s


def test_a_theme_that_stays_costs_nothing() -> None:
    """A name is written into the package as the colour or the number it stands for."""
    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 1.0, 0.75))):
        named, plain = scene_of(True, False).to_wire(), scene_of(False, False).to_wire()
        assert len(scene_of(True, True).to_wire()) < 1.1 * len(scene_of(False, True).to_wire())
    assert len(named) == len(plain)


def test_a_haze_goes_over_with_the_background(pld_ir, tmp_path) -> None:  # noqa: F811
    s = P.Scene(fps=10, theme=DAY, camera=P.Camera())
    s.add(P.Haze(20, key="mist"), P.Haze(30, color=P.RED, key="red"))
    s.play(s.animate.set_theme(NIGHT), run_time=1, rate_func=P.linear)
    s.wait(.1)
    out = frames(s, tmp_path, pld_ir)
    for f in out:
        assert f["mist"]["light_color"] == pytest.approx(srgb_to_linear(P.ManimColor(f["Background"]["fill_color"])))
    assert out[-1]["Background"]["fill_color"] == pytest.approx(rgb(NIGHT["background"])) and out[0]["red"] == out[-1]["red"]


def test_the_scene_goes_over_into_another(pld_ir, tmp_path) -> None:  # noqa: F811
    s = P.Scene(fps=10, theme=DAY)
    a = P.Square(key="a", fill_color="coat")  # its line has what the theme gives a line
    b = P.Circle(key="b", color=P.interpolate_color("coat", "ink", .25), stroke_width=P.token("line") * 2)
    s.add(a, b)
    s.wait(.2)
    s.play(s.animate.set_theme(NIGHT), run_time=1, rate_func=P.linear)
    assert s.theme is not DAY and s.theme == NIGHT
    s.wait(.2)
    s.set_theme(coat="#ffffff")  # a line after a play: from here on
    c = P.Square(key="c", fill_color="coat")
    s.add(c)
    s.wait(.2)
    rows = frames(s, tmp_path, pld_ir)
    mid = lambda x, y, t: np.array(rgb(x)) * (1 - t) + np.array(rgb(y)) * t  # noqa: E731
    coat = [r["a"]["fill_color"] for r in rows]
    assert np.allclose(coat[0], rgb(DAY["coat"])) and np.allclose(coat[7], mid(DAY["coat"], NIGHT["coat"], .5), atol=.06)
    assert np.allclose(coat[13], rgb(NIGHT["coat"])) and np.allclose(coat[-1], 1) and np.allclose(rows[-1]["c"]["fill_color"], 1)
    assert np.allclose(rows[0]["a"]["stroke_color"], rgb(DAY["ink"])) and np.allclose(rows[0]["a"]["stroke_width"], .03) and np.allclose(rows[13]["a"]["stroke_width"], .06)
    assert np.allclose(rows[13]["b"]["stroke_color"], mid(NIGHT["coat"], NIGHT["ink"], .25)) and np.allclose(rows[13]["b"]["stroke_width"], .12)
    ground = [r["Background"]["fill_color"] for r in rows]
    assert np.allclose(ground[0], rgb(DAY["background"])) and np.allclose(ground[-1], rgb(NIGHT["background"]))
    one = frames(s, tmp_path, pld_ir, at=Fraction(7, 10))
    assert any(np.allclose(r["a"]["fill_color"], coat[7]) for r in one)


def test_what_an_animation_makes_of_it_stays(pld_ir, tmp_path) -> None:  # noqa: F811
    """A shape that was turned red keeps it when the theme changes; one that went to another token goes on with that."""
    s = P.Scene(fps=10, theme=DAY)
    a, b = P.Square(key="a", fill_color="coat"), P.Square(key="b", fill_color="ink")
    s.add(a, b)
    s.play(a.animate.set_fill("#00ff00"), b.animate.set_fill("coat"), run_time=.4)
    s.play(s.animate.set_theme(NIGHT), run_time=.4)
    s.wait(.2)
    rows = frames(s, tmp_path, pld_ir)
    assert np.allclose(rows[-1]["a"]["fill_color"], (0, 1, 0))
    assert np.allclose(rows[4]["b"]["fill_color"], rgb(DAY["coat"])) and np.allclose(rows[-1]["b"]["fill_color"], rgb(NIGHT["coat"]))


def drawn(scene, tmp, pld_ir, frame: int, *, at=None) -> list:  # noqa: F811
    """What the engine draws at a frame: of each draw its outline, its place, its paint and its line, as numbers."""
    (tmp / "s.wire").write_bytes(scene.to_wire() if at is None else scene.to_wire(at=at))
    run = lambda *a: subprocess.run([pld_ir, *a], capture_output=True, text=True, check=True).stdout  # noqa: E731
    run("build", str(tmp / "s.wire"), "-o", str(tmp / "s.pldn"))
    shot = json.loads(run("snapshot", str(tmp / "s.pldn"), "--frame", str(frame)))

    def numbers(x) -> list:
        if isinstance(x, dict):
            return [n for k in sorted(x) if k != "entity" for n in numbers(x[k])]
        if isinstance(x, list):
            return [n for y in x for n in numbers(y)]
        return [struct.unpack(">f", bytes.fromhex(x[4:]))[0] if isinstance(x, str) and x.startswith("f32:") else x]

    return numbers([shot["view"]["background"], [d for step in shot["overlay"]["steps"] for d in step.get("draws", ())]])


def alike(a: list, b: list) -> bool:
    return len(a) == len(b) and all(x == y if isinstance(x, str) else abs(x - y) < 1e-6 for x, y in zip(a, b))


def _square(**k) -> P.Square:
    return P.Square(**{"fill_color": "coat", "fill_opacity": 1, **k})


def _dot(**k) -> P.Circle:
    return P.Circle(**{"color": "coat", "fill_opacity": 1, "stroke_width": P.token("line") * 2, **k})


def _edited(s, a):
    s.wait(.1)
    a.set_stroke("coat", width="line")


def _again(s, a):
    for b in (_dot(), _square(fill_color="edge").shift(P.UP)):
        s.play(P.Transform(a, b), run_time=.2)
        s.play(P.Indicate(a), run_time=.2)
    a.set_stroke("coat")


def _became(s, a):
    s.wait(.1)
    a.become(_dot())


def _both(s, a):
    g = P.VGroup(a, _dot()).arrange(P.RIGHT)
    s.play(P.Transform(g, P.VGroup(_dot(), _square(fill_color=P.LinearGradient("sky"))).arrange(P.RIGHT)), run_time=.2)


PLAYED = {  # what is played on a square whose fill is the coat's, before the theme changes
    "a plain edit": _edited,
    "an accent": lambda s, a: s.play(P.Indicate(a), run_time=.3),
    "there and back": lambda s, a: s.play(a.animate(rate_func=P.there_and_back).set_fill("#00ff00").set_stroke(width=9), run_time=.3),
    "drawn": lambda s, a: s.play(P.FadeOut(a), P.DrawBorderThenFill(_dot()), run_time=.3),
    "another token": lambda s, a: s.play(a.animate.set_fill("edge"), run_time=.3),
    "a colour, then a token": lambda s, a: (s.play(a.animate.set_fill("#00ff00"), run_time=.2), s.play(a.animate.set_fill("coat"), run_time=.2)),
    "one after another": lambda s, a: s.play(P.Succession(a.animate.set_fill("ink"), a.animate.set_stroke("coat", width="line"), P.Indicate(a)), run_time=.9),
    "a change of shape": lambda s, a: s.play(P.Transform(a, _dot()), run_time=.3),
    "a change of shape and back": lambda s, a: s.play(P.Transform(a, _dot(), rate_func=P.there_and_back), run_time=.3),
    "changes of shape": _again,
    "become": _became,
    "of a group": _both,
    "another in its place": lambda s, a: s.play(P.ReplacementTransform(a, _dot(color="edge")), run_time=.3),
}


@pytest.mark.parametrize("what", PLAYED)
def test_what_was_played_before_goes_on_with_the_theme(what, pld_ir, tmp_path) -> None:  # noqa: F811
    """A film that goes over into another theme ends as the film does that was in that one all along; and each of its frames, built alone,
    is the whole film's."""
    def film(moves: bool) -> P.Scene:
        P.set_theme(P.DEFAULT_THEME)
        s = P.Scene(fps=10, theme=DAY if moves else NIGHT)
        a = _square()
        s.add(a)
        PLAYED[what](s, a)
        s.wait(.1)
        s.play(s.animate.set_theme(NIGHT), run_time=.4) if moves else s.wait(.4)
        s.wait(.2)
        return s

    s = film(True)
    end = len(frames(s, tmp_path, pld_ir)) - 1
    assert alike(drawn(s, tmp_path, pld_ir, end), drawn(film(False), tmp_path, pld_ir, end)) and s.to_wire() == s.to_wire()
    for k in {1, end - 6, end - 4, end}:
        assert alike(drawn(s, tmp_path, pld_ir, k), drawn(s, tmp_path, pld_ir, k, at=Fraction(k, 10))), k


@pytest.mark.parametrize("words", [{"delay": .2}, {"speed": .5}, {"speed": 2, "delay": .1}, {"time": lambda t: (1 - t) / 2}, {"delay": .1, "within": .3},
                                   {"frames_held": 3}, {"delay": .2, "frames_held": 2}])
def test_a_layer_with_time_of_its_own_changes_when_the_film_does(words, pld_ir, tmp_path) -> None:  # noqa: F811
    """All else in it goes by its own time: the theme is the film's, as each of its drawings begins."""
    s = P.Scene(fps=10, theme=DAY)
    on = {"fill_color": "coat", "stroke_width": P.token("line") * 2}
    a = P.Square(key="a", **on).shift(P.RIGHT * P.expr.time())
    layer = P.Layer(a, **{k: v for k, v in words.items() if k != "within"})
    s.add(P.Layer(layer, delay=words["within"]) if "within" in words else layer, P.Square(key="b", **on))
    s.wait(.3)
    s.play(s.animate.set_theme(NIGHT), run_time=.4)
    s.wait(.1)
    s.set_theme(coat="#ffffff")
    s.wait(.3)
    rows = frames(s, tmp_path, pld_ir)
    for k, r in enumerate(rows):
        for what in "fill_color", "stroke_width":
            assert np.allclose(r["a"][what], rows[k // words.get("frames_held", 1) * words.get("frames_held", 1)]["b"][what], atol=1e-5), (k, what)
    assert np.allclose(rows[0]["a"]["fill_color"], rgb(DAY["coat"])) and np.allclose(rows[-1]["a"]["fill_color"], 1)
    begins = .5 if "time" in words else -words.get("speed", 1) * words.get("delay", 0) - words.get("within", 0)
    assert abs(rows[0]["a"]["translation"][0] - begins) < 1e-6
    for k in 4, 9:
        assert alike(drawn(s, tmp_path, pld_ir, k), drawn(s, tmp_path, pld_ir, k, at=Fraction(k, 10))), k


def test_the_grain_of_a_gradient_and_an_edge_follow_the_theme(pld_ir, tmp_path) -> None:  # noqa: F811
    day = P.Theme(sky=P.LinearGradient("#8fd0ee", "#fdf3da", grain=.2), rim="#d8573c", soft=.1, rough=.4)
    night = day.but(sky=P.LinearGradient("#0b1030", "#3b2a5e", grain=.8), rim="#6a3357", soft=.3, rough=.6)

    def film(moves: bool) -> P.Scene:
        P.set_theme(P.DEFAULT_THEME)
        s = P.Scene(fps=10, theme=day if moves else night)
        a = P.Square(key="a", fill_color="sky", fill_opacity=1)
        a.set_edge("soft", grain="rough", colors={0: "#ffffff", .5: "rim"})
        s.add(a)
        s.play(s.animate.set_theme(night), run_time=.4) if moves else s.wait(.4)
        s.wait(.1)
        return s

    ends = [frames(film(moves), tmp_path, pld_ir)[-1] for moves in (True, False)]
    for r in ends:
        assert np.allclose((r["Edge"]["grain"][0], r["FillGradient"]["grain"][0], r["Edge"]["edge_softness"][0]), (.6, .8, .3))


def test_the_rows_of_copies_follow_the_theme(pld_ir, tmp_path) -> None:  # noqa: F811
    """A formula of a table names a token as any value does."""
    def film(big, moves: bool) -> P.Scene:
        s = P.Scene(fps=10, theme=DAY)
        rows = P.Rows(place=np.eye(3), size=lambda r: big() * (1 + r.number))
        s.add(P.Copies(P.Sphere(radius=.1), rows))
        s.play(s.animate.set_theme(NIGHT), run_time=.4) if moves else s.wait(.4)
        return s

    named = film(lambda: P.token("corner"), False).to_wire()
    assert len(named) == len(film(lambda: DAY["corner"], False).to_wire()) < len(moving := film(lambda: P.token("corner"), True).to_wire())
    (tmp_path / "s.wire").write_bytes(moving)
    subprocess.run([pld_ir, "build", str(tmp_path / "s.wire"), "-o", str(tmp_path / "s.pldn")], check=True, capture_output=True)


@pytest.mark.parametrize("what", [k for k in PLAYED if k not in ("become", "of a group") and "of shape" not in k])  # no part of a layer turns into another
def test_what_was_played_in_a_late_layer_goes_on_with_the_theme(what, pld_ir, tmp_path) -> None:  # noqa: F811
    def film(moves: bool) -> P.Scene:
        P.set_theme(P.DEFAULT_THEME)
        s = P.Scene(fps=10, theme=DAY if moves else NIGHT)
        a = _square()
        s.add(P.Layer(a, delay=.2))
        PLAYED[what](s, a)
        s.play(s.animate.set_theme(NIGHT), run_time=.4) if moves else s.wait(.4)
        s.wait(.3)
        return s

    s = film(True)
    end = len(frames(s, tmp_path, pld_ir)) - 1
    assert alike(drawn(s, tmp_path, pld_ir, end), drawn(film(False), tmp_path, pld_ir, end))
    for k in {1, end - 6, end - 4, end}:
        assert alike(drawn(s, tmp_path, pld_ir, k), drawn(s, tmp_path, pld_ir, k, at=Fraction(k, 10))), k


@pytest.mark.parametrize("words", [{"loop": .2}, {"time": lambda t: P.expr.sin(t)}, {"speed": 0}])
def test_a_theme_does_not_change_in_a_time_that_does_not_say_when(words, pld_ir, tmp_path) -> None:  # noqa: F811
    def film(coat) -> P.Scene:
        P.set_theme(P.DEFAULT_THEME)
        s = P.Scene(fps=10, theme=DAY)
        s.add(P.Layer(P.Square(key="a", fill_color=coat, stroke_width=0), **words), P.Square(key="b", fill_color="coat"))
        s.play(s.animate.set_theme(coat="#ffffff"), run_time=.4)
        return s

    with pytest.raises(DiagnosticError, match=r"Square 'a', in Layer, .* has the token 'coat'") as e:
        film("coat").to_wire()
    assert e.value.code == "OWN_TIME_UNSUPPORTED" and e.value.file == __file__
    rows = frames(film(DAY["coat"]), tmp_path, pld_ir)
    assert np.allclose(rows[-1]["a"]["fill_color"], rgb(DAY["coat"])) and np.allclose(rows[-1]["b"]["fill_color"], 1, atol=.3)


def test_the_theme_changes_while_something_plays(pld_ir, tmp_path) -> None:  # noqa: F811
    s = P.Scene(fps=30, theme=DAY)
    a = P.Square(key="a", fill_color="coat")
    s.add(a)
    s.wait(.1)
    s.play(a.animate(rate_func=P.there_and_back).set_fill("ink"), s.animate(rate_func=P.linear).set_theme(NIGHT), run_time=1)
    s.wait(.1)
    fill = np.array([r["a"]["fill_color"] for r in frames(s, tmp_path, pld_ir)])
    assert np.allclose(fill[-1], rgb(NIGHT["coat"]))
    assert np.abs(np.diff(fill, axis=0)).max() < .15  # it gets there by no jump


def test_an_outline_that_the_theme_says_is_not_left_behind(pld_ir, tmp_path) -> None:  # noqa: F811
    """A Transform's drawing keeps the outline it was given: one that a token says is refused where the theme changes and it shows."""
    def film(*plays) -> P.Scene:
        P.set_theme(P.DEFAULT_THEME)
        s = P.Scene(fps=10, theme=DAY)
        a = P.Square(key="a")
        s.add(a)
        s.play(P.Transform(a, P.RoundedRectangle(corner_radius="corner")), run_time=.2)
        for play in plays:
            s.play(play(a), run_time=.2)
        s.play(s.animate.set_theme(NIGHT), run_time=.2)
        return s

    with pytest.raises(DiagnosticError, match=r"RoundedRectangle's outline .* 'corner'"):
        film().to_wire()
    assert film(P.FadeOut).to_wire()


def test_what_can_not_follow_is_refused_by_name() -> None:
    s = P.Scene(fps=10, theme=DAY)
    a = P.Square()
    s.add(a)
    s.play(a.animate.shift(P.token("corner") * P.UP), run_time=.2)
    s.play(a.animate.scale(2), run_time=.2)
    s.play(s.animate.set_theme(NIGHT), run_time=.2)
    with pytest.raises(DiagnosticError, match="translation of Square, which the token 'corner' says"):
        s.to_wire()


def test_a_chart_stands_in_a_theme() -> None:
    s = P.Scene(fps=10, theme=DAY)
    like = P.Circle().match_style(P.Square(fill_color="coat"))
    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 1.0, 0.75))):
        axes = P.Axes(x_range=(0, 3), y_range=(0, 2))
        curve = axes.plot(lambda x: x ** 2 / 5)
        s.add(axes, curve, axes.get_area(curve, (0, 2)), axes.get_riemann_rectangles(curve, (0, 2)), P.NumberLine(), P.BarChart([1, 2, 3]), like)
        s.add(axes.get_axis_labels())
        s.play(s.animate.set_theme(NIGHT), run_time=.2)
        assert s.to_wire()
    assert all(a is b for a, b in zip(like.get_fill_color(), P.token("coat")))


def test_a_scene_begins_with_the_theme_it_is_told(pld_ir, tmp_path) -> None:  # noqa: F811
    s = P.Scene(fps=10, theme=DAY)
    a = P.Square(key="a", fill_color="coat")
    s.add(a)
    s.set_theme(NIGHT)
    s.wait(.2)
    rows = frames(s, tmp_path, pld_ir)
    assert np.allclose(rows[0]["a"]["fill_color"], rgb(NIGHT["coat"])) and s.core.background == tuple(NIGHT["background"])


def test_the_current_theme_is_the_scenes_that_was_given_none() -> None:
    """All of it, the background too, until it plays; and the theme another scene is made with is that one's alone."""
    P.set_theme(DAY)
    own = P.Scene(background="#123456")
    P.set_theme(NIGHT)
    assert own.core.background == rgb("#123456") and own.theme is NIGHT
    s = P.Scene()
    a = P.Square(fill_color="coat")
    s.add(a)
    P.set_theme(DAY)
    assert s.theme is DAY and s.core.background == tuple(DAY["background"])
    P.Scene(theme=NIGHT)
    assert s.theme is DAY and s.core.background == tuple(DAY["background"]) and P.current_theme() is NIGHT
    assert [tokens.Writing(s._tokens).number(c.owner.node) for c in a.node.base("fill_color")] == list(DAY["coat"])


def test_two_scenes_share_a_figure_each_in_its_theme(pld_ir, tmp_path) -> None:  # noqa: F811
    first = P.Scene(fps=10, theme=DAY)
    a = P.Square(key="a", fill_color="coat")
    first.add(a)
    first.play(first.animate.set_theme(NIGHT), run_time=.4)
    assert np.allclose(frames(first, tmp_path, pld_ir)[-1]["a"]["fill_color"], rgb(NIGHT["coat"]))
    second = P.Scene(fps=10, theme=DAY.but(coat="#123456"))
    b = P.Square(key="b", fill_color="coat")
    second.add(a.copy(), b)
    second.play(second.animate.set_theme(coat="#abcdef"), run_time=.4)
    second.wait(.1)
    rows = frames(second, tmp_path, pld_ir)
    assert np.allclose(rows[0]["b"]["fill_color"], rgb("#123456")) and np.allclose(rows[-1]["b"]["fill_color"], rgb("#abcdef"))
    assert all(np.allclose(r["Square"]["fill_color"], r["b"]["fill_color"]) for r in rows)
    third = P.Scene(fps=10, theme=DAY)
    third.add(a.copy())
    third.play(third.animate.set_theme(NIGHT), run_time=.4)
    third.wait(.1)
    for k in (0, 2, 4):  # and a frame of one by itself, of which only what is copied names the coat
        assert alike(drawn(third, tmp_path, pld_ir, k), drawn(third, tmp_path, pld_ir, k, at=Fraction(k, 10)))


def test_one_frame_of_a_token_named_by_a_later_play(pld_ir, tmp_path) -> None:  # noqa: F811
    """The paint names the edge from a play on, and the theme changes the edge later: the frame wants that change."""
    s = P.Scene(fps=10, theme=DAY)
    a = P.Square(key="a", fill_color="coat")
    s.add(a)
    s.play(a.animate.set_fill("edge"), run_time=.2)
    s.wait(.2)
    s.play(s.animate.set_theme(NIGHT), run_time=.4)
    s.wait(.1)
    for k in range(9):
        assert alike(drawn(s, tmp_path, pld_ir, k), drawn(s, tmp_path, pld_ir, k, at=Fraction(k, 10))), k


def test_a_films_own_shadow_and_glow() -> None:
    own = DAY.but(shadow=P.Shadow(color="ink", opacity=.5), glow=P.Glow(size=.3))
    s = P.Scene(theme=own)
    named = P.Square(fill_opacity=1, shadow=True, glow=True)
    told = P.Square(fill_opacity=1, shadow=P.Shadow(color=own["ink"], opacity=.5), glow=P.Glow(size=.3))
    s.add(named, told)
    s.wait(.1)
    draws = {}
    old = type(s.core).to_wire

    def seen(core, *a, **k):
        stack = [core.root]
        while stack:
            n = stack.pop()
            stack.extend(n.children)
            if n.type_name == "Cast":
                draws.setdefault(id(n.fill_paint.node.source), []).append(tuple(n.stated_properties().get("fill_color", ())))
        return old(core, *a, **k)

    with pytest.MonkeyPatch.context() as m:
        m.setattr(type(s.core), "to_wire", seen)
        s.to_wire()
    a, b = draws.values()
    assert sorted(a) == sorted(b)


def test_names_that_stand_for_nothing_are_refused_at_their_line() -> None:
    P.set_theme(DAY)
    for bad, words in ((lambda: P.Circle(color="cot"), "'coat'"), (lambda: P.Circle(color="line"), "no colour"), (lambda: P.Circle(stroke_width="coat"), "a number"),
                       (lambda: P.Theme(red="#fff000"), "colour's name"), (lambda: P.Theme(facade="#fff000"), "colour's name"), (lambda: P.Theme(a="b", b="a"), "itself"),
                       (lambda: P.Theme(ink="#12"), "typeface"), (lambda: P.set_theme(colour=P.RED), "no 'colour'"), (lambda: P.Circle(shadow="line"), "line"),
                       (lambda: P.Circle(fill_opacity=1).set_edge(.1, colors={0: "cot"}), "'coat'"), (lambda: P.Circle(fill_opacity=1).set_edge("cot"), "'coat'"),
                       (lambda: P.Scene().animate.shift(P.UP), "camera")):
        with pytest.raises((ValueError, TypeError, AttributeError), match=words):
            bad()
    P.set_theme(P.DEFAULT_THEME)
    with pytest.raises(ValueError, match="P.Theme"):
        P.Circle(color="coat")


def test_what_can_not_go_over_into_the_other_is_refused() -> None:
    s = P.Scene(theme=DAY)
    s.add(P.Text("a", font_size="big"), P.Square(fill_color=P.LinearGradient("sky")))
    for other, words in ((dict(big=70), "text's size"), (dict(sky=("#000000",) * 3), "2 colours"), (dict(font="serif"), "font"), (dict(frame_height=9), "frame_height"), (dict(fill_opacity=.5), "fill_opacity"), (dict(coats="#fff000"), "'coat'")):
        with pytest.raises(ValueError, match=words):
            s.animate.set_theme(**other)
    with pytest.raises(ValueError, match="lacks"):
        s.animate.set_theme(P.Theme(ink="#000000"))


def test_a_scene_without_a_token_is_not_looked_through(monkeypatch) -> None:
    def walks(*_):
        raise AssertionError("walks the scene")

    for flag in ((tokens, "_ANY"), (effects, "glows_made")):
        monkeypatch.setattr(*flag, False)
    for walk in ("_settle_reads", "_without_spare"):
        monkeypatch.setattr(tokens, walk, walks)
    P.set_theme(P.DEFAULT_THEME)
    plain, glowing = P.Scene(), P.Scene()
    plain.add(P.Square(fill_color="#d8573c", shadow=True))
    plain.wait(.1)
    assert plain.to_wire()
    glowing.add(P.Square(glow=True))
    with pytest.raises(AssertionError, match="walks"):
        glowing.to_wire()


def test_a_theme_is_changed_as_a_value() -> None:
    assert DAY.but(coat="#ffffff")["edge"] == P.ManimColor("#ffffff").darker(.3)
    again = dataclasses.replace(DAY, frame_height=9.0)
    assert again.frame_height == 9 and again["coat"] == DAY["coat"] and again["color"] == DAY["ink"] and again.but(frame_height=8.0) == DAY
    assert P.DEFAULT_THEME.but() == P.DEFAULT_THEME == P.Theme() and hash(P.Theme()) == hash(P.DEFAULT_THEME)
    assert DAY != NIGHT and "coat" in DAY and "cot" not in DAY and "color" not in P.DEFAULT_THEME


def test_a_drawing_with_plain_colours_follows_the_theme() -> None:
    s = P.Scene(theme=DAY)
    base = P.ManimColor("#d8573c")
    art = P.VGroup(P.Square(fill_color=base), P.Square(fill_color=base.darker(.15)), P.Square(fill_color="#00aa00"), P.Square(fill_color=P.LinearGradient(base, "#ffffff")))
    art.recolor({"#d8573c": "coat"}, near=.15)
    s.add(art)
    s.set_theme(NIGHT)
    s.wait(.1)
    coat = P.token("coat")
    same = lambda a, b: all(x is y for x, y in zip(a, b))  # noqa: E731
    assert same(art[0].node.base("fill_color"), coat) and same(art[3].get_fill_color().stops[0].color, coat) and tuple(art[2].get_fill_color()) == rgb("#00aa00")
    assert art[1].get_fill_color() is not coat and s.to_wire()
