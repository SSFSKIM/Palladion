"""What a `lag_ratio` goes over (`mobject/lag.py`): one text's or equation's letters, a
collection's members with a text in it whole; and which animations refuse one."""

from __future__ import annotations

import json
import subprocess

import numpy as np
import pytest

import palladion as pld
from palladion import runner
from palladion.glyphs.structure import TypesetToolProvider
from palladion.glyphs.tests.test_reveal_built import built  # noqa: F401 (a fixture: daemon, pld-ir, typesetting tool)
from palladion.mobject import using_measure_provider
from palladion.tex.tests.conftest import FakeStructures

FPS, LAG = 30, 0.5
MOTIONS = {
    "FadeIn": lambda m, **k: pld.FadeIn(m, **k),
    "FadeIn, shifted and scaled": lambda m, **k: pld.FadeIn(m, shift=pld.UP, scale=.5, **k),
    "FadeOut, scaled": lambda m, **k: pld.FadeOut(m, scale=2, **k),
    "GrowFromCenter": lambda m, **k: pld.GrowFromCenter(m, **k),
    "GrowFromEdge": lambda m, **k: pld.GrowFromEdge(m, pld.LEFT, **k),
    "GrowFromPoint, coloured": lambda m, **k: pld.GrowFromPoint(m, pld.UP, point_color=pld.RED, **k),
    "SpinInFromNothing": lambda m, **k: pld.SpinInFromNothing(m, **k),
    "Indicate": lambda m, **k: pld.Indicate(m, **{**k, "rate_func": pld.there_and_back}),
    "Wiggle": lambda m, **k: pld.Wiggle(m, **k),
    "Rotate": lambda m, **k: pld.Rotate(m, 1.0, **k),
    "Rotating": lambda m, **k: pld.Rotating(m, 1.0, about_edge=pld.LEFT, **k),
    "ScaleInPlace": lambda m, **k: pld.ScaleInPlace(m, 2, **k),
    "ShrinkToCenter": lambda m, **k: pld.ShrinkToCenter(m, **k),
    "FadeToColor": lambda m, **k: pld.FadeToColor(m, pld.RED, **k),
    "ApplyMatrix": lambda m, **k: pld.ApplyMatrix([[1, 1], [0, 1]], m, **k),
    "ApplyPointwiseFunction": lambda m, **k: pld.ApplyPointwiseFunction(lambda p: 1.5 * p, m, **k),
    "Homotopy": lambda m, **k: pld.Homotopy(lambda x, y, z, t: (x + t * y, y + t, z), m, **k),
    "ApplyWave": lambda m, **k: pld.ApplyWave(m, **k),
    ".animate.set width": lambda m, **k: m.animate(**k).set(width=3),
    ".animate.shift": lambda m, **k: m.animate(**k).shift(pld.UP),
    ".animate, moved, turned, scaled and coloured": lambda m, **k:
        m.animate(**k).move_to(pld.UP).scale(2).rotate(.5).set_color(pld.RED),
}
SUBJECTS = {"text": lambda: pld.Text("abc"), "equation": lambda: pld.MathTex("a", "+", "b")}


@pytest.fixture
def engine(built):  # noqa: F811
    """pld-ir, with the typesetting tool as the measure."""
    pld_ir, tool = built
    with using_measure_provider(TypesetToolProvider(tool)):
        yield pld_ir


class Film:
    """The scene of `animation` built and evaluated, the subject's letters found by key."""

    def __init__(self, pld_ir, tmp_path, name, subject, animation, *, keyed=True):
        s = pld.Scene(fps=FPS)
        if not getattr(animation, "introducer", False):
            s.add(subject)
        s.timeline = pld.Sequential(animation)
        s.to_wire()  # declares what the animation needs
        letters = subject.family_members_with_points()
        for i, g in enumerate(letters if keyed else ()):
            g.node.key = f"letter{i}"
        self.count, out = len(letters), tmp_path / name
        assert runner.run(s, ["--build", "--out", str(out)], script=tmp_path / f"{name}.py") == runner.EXIT_OK
        package = str(out / f"{name}.pldn")

        def ask(verb):
            return subprocess.run([pld_ir, verb, package], capture_output=True, text=True, check=True).stdout

        self.ids = {n.get("key"): str(n["id"]) for n in json.loads(ask("dump"))["composition"]["nodes"]}
        self.frames = [json.loads(line)["nodes"] for line in ask("evaluate").splitlines()]

    def letter(self, i: int, frame: int) -> np.ndarray:
        """What letter `i` shows: its place, its opacity, its colour and its outline's points."""
        n = self.frames[frame][self.ids[f"letter{i}"]]
        points = n["geometry"].get("points", ())
        return np.array([float.fromhex(v) for v in (*n["world"], n["opacity"], *n["properties"]["fill_color"], *points)])


@pytest.mark.parametrize("subject", SUBJECTS)
@pytest.mark.parametrize("motion", MOTIONS)
def test_one_texts_letters_start_one_after_another(engine, tmp_path, subject, motion) -> None:
    """Three letters at a lag of a half take twice the time: letter `i` at any frame is as
    the same letter of the unlagged animation half a second earlier for each before it."""
    a, b = SUBJECTS[subject](), SUBJECTS[subject]()
    lag = Film(engine, tmp_path, "lagged", a,
                 MOTIONS[motion](a, run_time=2, lag_ratio=LAG, rate_func=pld.linear))
    b._resolve_for_view()
    whole = Film(engine, tmp_path, "whole", b, MOTIONS[motion](b, run_time=1, rate_func=pld.linear))
    changed = 0
    for i in range(3):
        for frame in range(0, 60, 5):
            then = frame - 15 * i
            if then < 30:  # past it the unlagged scene is over
                now = lag.letter(i, frame)
                np.testing.assert_allclose(now, whole.letter(i, max(then, 0)), rtol=0, atol=1e-5,
                                           err_msg=f"letter {i}, frame {frame}")
                changed += not np.allclose(now, lag.letter(i, 0), atol=1e-4)
    assert changed > 8 and lag.count == whole.count == 3


@pytest.mark.parametrize("declared", [False, True], ids=["whole", "drawn by its letters"])
@pytest.mark.parametrize("motion", [m for m in MOTIONS if m != "ApplyWave"])  # a wave crosses the group's own width
def test_a_text_in_a_group_is_one_member(engine, tmp_path, declared, motion) -> None:
    """Two texts at a lag of a half: every letter of the second goes with it, half a second
    after the first's, whether or not something else has drawn them by their letters."""
    def pair():
        texts = pld.Text("ab"), pld.Text("cd").next_to(pld.ORIGIN, pld.DOWN)
        if declared:
            for t in texts:
                t._resolve_for_view()
        return pld.VGroup(*texts), texts

    def shown(film, i, frame):  # of text i: its own node's place and opacity, or its letters'
        keys = [f"t{i}l{j}" for j in range(2)] if declared else [f"t{i}"]
        out = []
        for k in keys:
            n = film.frames[frame][film.ids[k]]
            out += [float.fromhex(v) for v in (*n["world"], n["opacity"], *n["properties"]["fill_color"],
                                               *n["geometry"].get("points", ()))]
        return np.array(out)

    films = []
    for name, k in (("lagged", dict(run_time=1.5, lag_ratio=LAG)), ("whole", dict(run_time=1))):
        group, texts = pair()
        for i, t in enumerate(texts):
            t.node.key = f"t{i}"
            for j, g in enumerate(t._glyphs or ()):
                g.node.key = f"t{i}l{j}"
        films.append(Film(engine, tmp_path, name, group, MOTIONS[motion](group, rate_func=pld.linear, **k),
                          keyed=False))
    lag, whole = films
    for i in range(2):
        for frame in range(0, 45, 5):
            if frame - 15 * i < 30:
                np.testing.assert_allclose(shown(lag, i, frame), shown(whole, i, max(frame - 15 * i, 0)),
                                           rtol=0, atol=1e-5, err_msg=f"text {i}, frame {frame}")
    assert not np.allclose(shown(lag, 0, 15), shown(lag, 0, 0), atol=1e-4)


def test_a_lag_on_a_text_the_timeline_has_already_shown(engine, tmp_path) -> None:
    """Its letters are declared for the whole timeline, and each animation's lag is its own."""
    t = pld.Text("abc")
    film = Film(engine, tmp_path, "twice", t, pld.Sequential(
        pld.FadeIn(t, run_time=1, rate_func=pld.linear),
        t.animate(run_time=2, lag_ratio=1, rate_func=pld.linear).shift(pld.UP),
        pld.FadeOut(t, run_time=2, lag_ratio=LAG, rate_func=pld.linear)))
    y = [[film.letter(i, f)[13] for i in range(3)] for f in (30, 50, 70, 89)]
    np.testing.assert_allclose(np.subtract(y[1], y[0]), [1, 0, 0], atol=1e-6)
    np.testing.assert_allclose(np.subtract(y[2], y[0]), [1, 1, 0], atol=1e-6)
    np.testing.assert_allclose([film.letter(i, 15)[16] for i in range(3)], [.5] * 3, atol=1e-6)
    np.testing.assert_allclose([film.letter(i, 120)[16] for i in range(3)], [0, .5, 1], atol=1e-6)


def test_a_fade_from_one_text_to_another_goes_letter_by_letter(engine, tmp_path) -> None:
    """Manim's one family of the two: the source's letters, then the target's."""
    a, b = pld.Text("ab"), pld.Text("cd").shift(pld.UP)
    s = pld.Scene(fps=FPS)
    s.add(a)
    move = pld.FadeTransform(a, b, run_time=2, lag_ratio=LAG, rate_func=pld.linear)
    s.timeline = pld.Sequential(move)
    s.to_wire()
    order = [c.value(.5, (1.0,))[0] for c in move.changes() if c.prop == "opacity"]
    assert len(order) == 4
    np.testing.assert_allclose(order, [0, .25, .25, 0], atol=1e-6)  # progress 1, .75, .25, -.25 (held at 0 by a rate)


REFUSED = {
    "MoveAlongPath": lambda m, **k: pld.MoveAlongPath(m, pld.Line(pld.LEFT, pld.RIGHT), **k),
    "PhaseFlow": lambda m, **k: pld.PhaseFlow(lambda p: .1 * p, m, **k),
    "ShowIncreasingSubsets": lambda m, **k: pld.ShowIncreasingSubsets(m, **k),
    "ShowSubmobjectsOneByOne": lambda m, **k: pld.ShowSubmobjectsOneByOne(m, **k),
    "FocusOn": lambda m, **k: pld.FocusOn(m, **k),
    "Flash": lambda m, **k: pld.Flash(m, **k),
    "Circumscribe": lambda m, **k: pld.Circumscribe(m, **k),
    "ChangeDecimalToValue": lambda m, **k: pld.ChangeDecimalToValue(pld.DecimalNumber(1.5), 3, **k),
}


@pytest.mark.parametrize("name", REFUSED)
def test_an_animation_a_lag_would_change_nothing_in_refuses_it(name) -> None:
    group = pld.VGroup(pld.Square(), pld.Circle())
    with using_measure_provider(FakeStructures()), pytest.raises(NotImplementedError, match=rf"^{name}\(lag_ratio=0.3\): .*one after another"):
        REFUSED[name](group, lag_ratio=.3)
    with using_measure_provider(FakeStructures()):
        REFUSED[name](group, lag_ratio=0)


def test_a_layouts_change_of_places_refuses_a_lag() -> None:
    a, b = pld.Square(), pld.Circle()
    row = pld.Flex(a)
    with pytest.raises(NotImplementedError, match=r"moves all its items to their new places together"):
        row.animate(lag_ratio=.3).add(b)


def test_a_spiral_in_starts_its_shapes_one_after_another() -> None:
    group = pld.VGroup(pld.Square(), pld.Circle())
    move = pld.SpiralIn(group, lag_ratio=1, rate_func=pld.linear, fade_in_fraction=1)
    s = pld.Scene(fps=FPS)
    s.timeline = pld.Sequential(move)
    s.to_wire()
    stroke = {id(c.node): c for c in move.changes() if c.prop == "stroke_opacity"}

    def at(m, p):
        return pld.expr.lift(stroke[id(m.node)].value(p, (1.0,))[0])

    square, circle = group
    assert repr(at(square, .25)) == repr(at(circle, .75)) != repr(at(circle, .25))
