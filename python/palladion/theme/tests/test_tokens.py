"""Themes: names for colours, lines, corners, type, shadows and glows, and a scene that goes over from one into another."""

from __future__ import annotations

import dataclasses
import json
import subprocess
from fractions import Fraction

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.mobject import RecordedBoxes, using_measure_provider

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


def test_a_scene_begins_with_the_theme_it_is_told(pld_ir, tmp_path) -> None:  # noqa: F811
    s = P.Scene(fps=10, theme=DAY)
    a = P.Square(key="a", fill_color="coat")
    s.add(a)
    s.set_theme(NIGHT)
    s.wait(.2)
    rows = frames(s, tmp_path, pld_ir)
    assert np.allclose(rows[0]["a"]["fill_color"], rgb(NIGHT["coat"])) and s.core.background == tuple(NIGHT["background"])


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
                       (lambda: P.Scene().animate.shift(P.UP), "camera")):
        with pytest.raises((ValueError, TypeError, AttributeError), match=words):
            bad()
    P.set_theme(P.DEFAULT_THEME)
    with pytest.raises(ValueError, match="P.Theme"):
        P.Circle(color="coat")


def test_what_can_not_go_over_into_the_other_is_refused() -> None:
    s = P.Scene(theme=DAY)
    s.add(P.Text("a", font_size="big"), P.Square(fill_color=P.LinearGradient("sky")))
    for other, words in ((dict(big=70), "text's size"), (dict(sky=("#000000",) * 3), "2 colours"), (dict(font="serif"), "font"), (dict(frame_height=9), "frame_height"), (dict(coats="#fff000"), "'coat'")):
        with pytest.raises(ValueError, match=words):
            s.animate.set_theme(**other)
    with pytest.raises(ValueError, match="lacks"):
        s.animate.set_theme(P.Theme(ink="#000000"))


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
