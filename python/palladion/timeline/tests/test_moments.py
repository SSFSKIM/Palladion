"""`X.ago(value, seconds)` and `X.time(since=action)` (`timeline/moments.py`), against the
built package: a value a moment ago is, at every frame, what the value itself was then."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.animation.tests.golden import Evaluated
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import plain_reads
from palladion.plot.regions import at_base
from palladion_materializer.blobstore.local import BlobStore

FPS = 30


@pytest.fixture(autouse=True)
def _reads_let_go():
    yield
    plain_reads.HOOK[0] = None


class Film:
    """The values of keyed trackers at each frame."""

    def __init__(self, pld_ir, s, name="film"):
        self.ev = Evaluated(pld_ir.exe, s, pld_ir.tmp, name)

    def __call__(self, key: str, frame: int, k: int = 0) -> float:
        return self.ev.prop(key, "value", frame)[k]

    def __len__(self) -> int:
        return len(self.ev.frames)


def shown(s, **values) -> None:
    """Puts a tracker of each value on the scene, keyed by its name."""
    s.add(*(P.ValueTracker(v, key=k) for k, v in values.items()))


def was(film, late: str, value: str, frames: int) -> None:
    """`late` is `value` `frames` before, its start before that, and it moved."""
    n = len(film)
    np.testing.assert_allclose([film(late, f) for f in range(n)], [film(value, max(f - frames, 0)) for f in range(n)],
                               rtol=0, atol=1e-9)
    assert np.ptp([film(late, f) for f in range(n)]) > .1


def test_a_trackers_value_a_moment_ago_through_every_kind_of_change(pld_ir) -> None:
    """Moves in a row, a gap, a cut, a relative move, two at one instant, a move there and back."""
    s, x = P.Scene(fps=FPS), P.ValueTracker(1, key="x")
    s.add(x)
    shown(s, late=X.ago(x.value, .5), later=X.ago(X.ago(x.value, .2), .3), now=X.ago(x.value, 0))
    s.timeline = P.Sequential(
        P.Wait(.7), x.animate.set_value(3), P.Wait(.3), x.animate(run_time=0).set_value(0), P.Wait(.4),
        x.animate(run_time=.5).increment_value(2), x.animate(run_time=0).increment_value(1),
        x.animate(run_time=0).set_value(4), x.animate(rate_func=P.there_and_back).set_value(1), P.Wait(1))
    film = Film(pld_ir, s)
    was(film, "late", "x", 15)
    was(film, "later", "x", 15)
    was(film, "now", "x", 0)


def test_what_reads_other_values_is_read_at_that_moment_too(pld_ir) -> None:
    """An expression of two trackers and the time; one's move ends on the other's value as it
    then is, which moves on, and one captures it."""
    s = P.Scene(fps=FPS)
    u, x = P.ValueTracker(2, key="u"), P.ValueTracker(1, key="x")
    v = x.value * u.value + X.sin(X.time())
    s.add(u, x)
    shown(s, v=v, late=X.ago(v, .2))
    s.timeline = P.Sequential(
        P.Parallel(x.animate(run_time=2).set_value(u.value), P.Sequential(P.Wait(.5), u.animate.set_value(5))),
        u.animate.set_value(X.time()), x.animate(run_time=.6).increment_value(1),
        P.LaggedStart(x.animate.set_value(3), u.animate.set_value(0), lag_ratio=.5), P.Wait(.5))
    film = Film(pld_ir, s)
    n = range(6, len(film))
    np.testing.assert_allclose([film("late", f) for f in n], [film("v", f - 6) for f in n], rtol=0, atol=1e-9)


@pytest.mark.parametrize("how", ["moves", "in a turned group", "follows a value"])
def test_a_places_moment_ago(pld_ir, how) -> None:
    s, dot = P.Scene(fps=FPS), P.Dot(P.LEFT)
    if how != "in a turned group":
        s.add(dot)
    if how == "moves":
        s.timeline = P.Sequential(dot.animate.shift(2 * P.RIGHT), dot.animate(run_time=.4).move_to(P.UP),
                                  P.MoveAlongPath(dot, P.Circle()), P.Wait(.5))
    elif how == "in a turned group":
        ax = P.Axes(x_range=(0, 4), y_range=(0, 4), x_length=8, y_length=2)
        ax.add(dot.move_to(ax.c2p(1, 1)))
        ax.rotate(.5)
        s.add(ax)
        s.timeline = P.Sequential(ax.animate.shift(P.UP), dot.animate.shift(P.RIGHT), P.Wait(.5))
    else:
        t = P.ValueTracker(0)
        dot.move_to([t.value, t.value ** 2, 0])
        s.add(t)
        s.timeline = P.Sequential(t.animate.set_value(2), dot.animate.shift(P.UP), P.Wait(.5))
    at = dot.live.get_center()
    late = X.ago(at, .3)
    assert isinstance(late, np.ndarray) and late.shape == (3,)
    shown(s, x=at[0], y=at[1], late_x=late[0], late_y=late[1])
    film = Film(pld_ir, s)
    was(film, "late_x", "x", 9)
    was(film, "late_y", "y", 9)


def test_a_delay_that_grows_along_a_curve(pld_ir) -> None:
    """A wave of a value that travels at 2 units a second along a line."""
    s, h = P.Scene(fps=FPS), P.ValueTracker(0, key="h")
    s.add(h, P.ParametricFunction(lambda u: (u, X.ago(h.value, u / 2), 0), t_range=(0, 4), key="wave"))
    s.timeline = P.Sequential(h.animate(run_time=.5).set_value(1), h.animate(run_time=.5).set_value(0), P.Wait(2))
    film = Film(pld_ir, s)
    for frame in (0, 20, 45, 70):
        points = film.ev.points("wave", frame)[::4]
        inner = points[np.abs((frame / FPS - points[:, 0] / 2) * 30 % 1) < 1]
        then = np.clip(frame / FPS - inner[:, 0] / 2, 0, None) * FPS
        low = np.array([film("h", int(f)) for f in then])
        high = np.array([film("h", int(f) + 1) for f in then])
        np.testing.assert_allclose(inner[:, 1], low + (high - low) * (then % 1), atol=.01)
    assert film.ev.points("wave", 45)[:, 1].max() > .9


def test_a_thing_drawn_from_a_late_value_is_animated_like_any(pld_ir) -> None:
    """Faded, moved, and held where its updating is suspended, while the value goes on."""
    s, x = P.Scene(fps=FPS), P.ValueTracker(0, key="x")
    s.add(x)
    dot = P.Dot([X.ago(x.value, .5), 0, 0], key="dot")
    s.timeline = P.Sequential(P.Wait(.5), P.Parallel(x.animate(run_time=2).set_value(4), P.FadeIn(dot)),
                              dot.animate.shift(P.UP), P.Wait(.5))
    film = Film(pld_ir, s)
    for f in (20, 40, 60, 80, 105, 119):
        centre = film.ev.points("dot", f)
        centre = (centre.min(0) + centre.max(0)) / 2
        up = float(P.smooth(min(max(f - 75, 0) / 30, 1)))
        np.testing.assert_allclose(centre, (film("x", max(f - 15, 0)), up, 0), atol=1e-9)


def test_a_cut_to_what_changes_is_read_at_the_cut(pld_ir) -> None:
    """Values and a place set at once to what another value, or the time, then is; a later move starts there."""
    s = P.Scene(fps=FPS)
    x, y, z, dot = P.ValueTracker(0, key="x"), P.ValueTracker(0, key="y"), P.ValueTracker(0, key="z"), P.Dot()
    s.add(x, y, z, dot)
    at = dot.live.get_center()[0]
    shown(s, late_y=X.ago(y.value, .2), late_z=X.ago(z.value, .2), at=at, late_at=X.ago(at, .2))
    s.timeline = P.Sequential(
        x.animate(run_time=.5).set_value(1), P.Parallel(y.animate(run_time=0).set_value(x.value),
                                                        z.animate(run_time=0).set_value(X.time()),
                                                        dot.animate(run_time=0).shift([x.value, 0, 0])),
        x.animate(run_time=.5).set_value(5),
        P.Parallel(y.animate.increment_value(1), z.animate.increment_value(1), dot.animate.shift(P.RIGHT)), P.Wait(.5))
    film = Film(pld_ir, s)
    for late, value in (("late_y", "y"), ("late_z", "z"), ("late_at", "at")):
        was(film, late, value, 6)


@pytest.mark.parametrize("cut", [lambda a: a.move_to([1, 0, 0]), lambda a: a.to_edge(P.LEFT), lambda a: a.set_x(1)])
def test_a_place_that_was_cut_to_has_a_past(pld_ir, cut) -> None:
    s, dot = P.Scene(fps=FPS), P.Dot(P.UP)
    s.add(dot)
    at = dot.live.get_center()
    shown(s, x=at[0], late=X.ago(at[0], .2))
    s.timeline = P.Sequential(P.Wait(.5), cut(dot.animate(run_time=0)), P.Wait(.3), dot.animate.shift(2 * P.RIGHT), P.Wait(.5))
    was(Film(pld_ir, s), "late", "x", 6)


def test_before_the_start_a_value_is_what_it_starts_as(pld_ir) -> None:
    """The time and what reads it, and a place an action of the first frame gives."""
    s, dot = P.Scene(fps=FPS), P.Dot(3 * P.UP)
    s.add(dot)
    t, at = X.time(), dot.live.get_center()
    shown(s, wave=X.cos(3 * t), late_wave=X.ago(X.cos(3 * t), .3), root=X.sqrt(t), late_root=X.ago(X.sqrt(t), .3),
          x=at[0], late_x=X.ago(at[0], .3))
    s.timeline = P.Sequential(P.MoveAlongPath(dot, P.Circle()), P.Wait(.5))
    film = Film(pld_ir, s)
    for name in ("wave", "root", "x"):
        was(film, f"late_{name}", name, 9)


def test_an_expression_that_does_not_change_is_itself() -> None:
    assert X.ago(3, 1).value == 3 and X.ago(X.param(0), X.param(1)) is X.param(0)
    x = P.ValueTracker(0).value
    assert X.ago(x, 0) is x and X.ago((x, 1), .5)[1].value == 1


class TestSince:
    def test_the_seconds_since_an_action_starts(self, pld_ir) -> None:
        s = P.Scene(fps=FPS)
        go = P.Wait(1)
        shown(s, a=X.time(since=go), b=X.time(since=go.end), c=X.time(since=go.start + .5), d=X.time(since=1.5),
              late=X.ago(X.time(since=go), .25))
        s.timeline = P.Sequential(P.Wait(.7), go, P.Wait(1))
        film = Film(pld_ir, s)
        for f in (0, 21, 50):
            np.testing.assert_allclose([film(k, f) for k in ("a", "b", "c", "d")],
                                       f / FPS - np.array([.7, 1.7, 1.2, 1.5]), atol=1e-9)
            assert film("late", f) == pytest.approx(max(f / FPS - .25, 0) - .7)

    def test_it_follows_the_narration(self, pld_ir, tmp_path) -> None:
        zeros = []
        for i, text in enumerate(("one two three four", "one and a half and then two three four")):
            s = P.Scene(fps=FPS)
            s.rehearse, s.blob_store = True, BlobStore(tmp_path / f"blobs{i}")
            voice, dot = s.narrate("voice", text), P.Dot(key="dot")
            go = P.FadeIn(dot).at(voice.cue("two"))
            shown(s, a=X.time(since=go), b=X.time(since=voice.cue("two")))
            s.play(voice, go)
            s.wait(1)
            film = Film(pld_ir, s, f"film{i}")
            first = next(f for f in range(len(film)) if film.ev.visible("dot", f))
            assert film("a", first) == pytest.approx(0, abs=1e-9) and film("b", first) == pytest.approx(0, abs=1 / FPS)
            zeros.append(first)
        assert zeros[0] != zeros[1]

    def test_a_number_starts_at_nought_and_what_is_beside_follows(self, pld_ir) -> None:
        """A counter of the seconds since an action, and a thing put beside another that moves."""
        s, x = P.Scene(fps=FPS), P.ValueTracker(2)
        go = x.animate(run_time=1).set_value(3)
        shows = X.maximum(X.time(since=go), 0)
        beside = P.Dot(key="beside").next_to(P.Dot([X.time(since=go) + X.ago(x.value, .5), 0, 0]), P.UP, buff=0)
        s.add(x, beside)
        s.timeline = P.Sequential(P.Wait(1), go)
        film = Film(pld_ir, s)
        assert at_base([shows], "a number").tolist() == [0]
        for f, x in ((0, 1), (30, 2), (60, 3.5)):
            points = film.ev.points("beside", min(f, len(film) - 1))
            assert (points.min(0) + points.max(0))[0] / 2 == pytest.approx(x, abs=.06)

    def test_what_is_no_point_of_this_timeline_is_refused(self, pld_ir) -> None:
        with pytest.raises(TypeError, match=r"an item of the timeline, a point of it .*, not Dot"):
            X.time(since=P.Dot())
        s = P.Scene(fps=FPS)
        shown(s, a=X.time(since=P.Wait(1)))
        s.timeline = P.Sequential(P.Wait(1))
        with pytest.raises(ValueError, match="not in this scene's timeline"):
            s.to_wire()


REFUSED = {
    "a function run at every frame": lambda s, x, d: P.Sequential(P.AddUpdater(x, lambda m, dt: m.increment_value(dt)),
                                                                  P.Wait(1)),
    "turns or changes size": lambda s, x, d: P.Sequential(d.animate.scale(2)),
    "changes shape": lambda s, x, d: P.Sequential(P.Create(d)),
}


@pytest.mark.parametrize("why", REFUSED)
def test_what_is_not_known_a_moment_ago_is_refused_by_name(pld_ir, why) -> None:
    s, x, d = P.Scene(fps=FPS), P.ValueTracker(0, key="x"), P.Square()
    s.add(x, d)
    shown(s, late=X.ago(x.value, .5) if "function" in why else X.ago(d.live.get_center()[0], .5))
    s.timeline = REFUSED[why](s, x, d)
    with pytest.raises(DiagnosticError, match=rf"ago\(\.\.\.\): .*{why}.*ValueTracker") as e:
        s.to_wire()
    assert "test_moments.py" in str(e.value)


def test_a_value_given_by_its_own_past_is_refused(pld_ir) -> None:
    s, x = P.Scene(fps=FPS), P.ValueTracker(0)
    x.set_value(X.ago(x.value, .5) + 1)
    s.add(x)
    s.timeline = P.Sequential(P.Wait(1))
    with pytest.raises(DiagnosticError, match="given by its own past|READ_CYCLE"):
        s.to_wire()


def test_an_object_is_no_value() -> None:
    with pytest.raises(TypeError, match=r"write `ago\(x\.live\.get_center\(\), seconds\)`"):
        X.ago(P.Dot(), 1)
    with pytest.raises(TypeError, match=r"write `ago\(x\.value, seconds\)`"):
        X.ago(P.ValueTracker(0), 1)
