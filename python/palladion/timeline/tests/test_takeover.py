"""Animations of one colour, opacity or other property that overlap: the later one takes over from where the property is,
an accent lies on top, and an object that comes back while it leaves stays."""

from __future__ import annotations

import math
import random
import warnings

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import plain_reads
from palladion.rate import linear, smooth, there_and_back
from palladion.timeline.takeover import TakenOverWarning

FPS = 10


@pytest.fixture(autouse=True)
def _reads_let_go():
    yield
    plain_reads.HOOK[0] = None


def _square(key="a"):
    return P.Square(1.5, color=P.RED, fill_opacity=1, key=key)


# -- the rule, frame by frame, by itself ----------------------------------------------------------------------------
class Act:
    """One animation of the square: the frames it plays, and what it does to each property, `(its own start or None for
    what it finds, where it goes, or "own" for what the square itself has there)`."""

    def __init__(self, kind, start, end, index, rate, arg=None):
        self.kind, self.start, self.end, self.index, self.rate, self.arg = kind, start, end, index, rate, arg

    comes = property(lambda self: self.kind in ("FadeIn", "Create", "Write", "DrawBorderThenFill"))
    leaves = property(lambda self: self.kind in ("FadeOut", "Uncreate", "Unwrite"))

    def does(self) -> dict:
        reveal = {"trim_end": (0., 1.), "fill_opacity": (0., "own"), "stroke_width": (OUTLINE, "own")}
        return {"FadeIn": {"opacity": (0., 1.)}, "FadeOut": {"opacity": (None, 0.)}, "Create": {"trim_end": (0., 1.)},
                "Uncreate": {"trim_end": (1., 0.)}, "paint": {"fill_opacity": (None, self.arg)}, "Write": reveal,
                "DrawBorderThenFill": reveal,
                "Unwrite": {"trim_end": (1., 0.), "fill_opacity": (None, 0.), "stroke_width": (None, OUTLINE)},
                "Indicate": {"fill_color": "over"}, "colour": {"fill_color": (None, self.arg)}, "move": {},
                "shine": {"brightness": (None, self.arg)}}[self.kind]

    def share(self, prop, f) -> float:
        """How far along it is at frame `f`: the outline in the first half of a reveal, its paint in the second."""
        p = min((f - self.start) / (self.end - self.start), 1.)
        if self.kind == "Unwrite":
            return 1. - Act("Write", 0, 1, 0, linear).share(prop, 1. - self.rate(p))
        p = self.rate(p)
        return p if self.kind not in ("Write", "DrawBorderThenFill") else min(max(2 * p - (prop != "trim_end"), 0.), 1.)

    def item(self, a):
        length = {"run_time": (self.end - self.start) / FPS, "rate_func": self.rate}
        if self.kind == "paint":
            return a.animate(**length).set_fill(opacity=self.arg)
        if self.kind == "colour":
            return a.animate(**length).set_fill(color=self.arg)
        if self.kind == "move":
            return a.animate(**length).shift(P.UP * self.arg)
        if self.kind == "shine":
            return a.animate(**length).set_brightness(self.arg)
        if self.kind.startswith("Fade") and self.arg:
            length["shift"] = P.UP * self.arg
        if self.kind == "Indicate":
            return P.Indicate(a, run_time=length["run_time"])
        return getattr(P, self.kind)(a, **length)


def _follows(acts, x):
    """What has the square from `x`, which takes it away, before it is gone."""
    later = [y for y in acts if y is not x and (y.comes or y.leaves) and (y.start, y.index) > (x.start, x.index)
             and y.start < x.end]
    y = min(later, key=lambda y: (y.start, y.index), default=None)
    return y if y is None or y.comes else _follows(acts, y) or y


def _parts(acts, prop) -> list:
    """What each act does to the property, by when it starts: `(act, what, the leaving that it undoes)`."""
    parts = [(x, d[prop], None) for x in acts if prop in (d := x.does())]
    for x in sorted(acts, key=lambda x: (x.start, x.index)):  # (of two ways out, what the later found is what comes back)
        y = _follows(acts, x) if x.leaves else None
        if y is not None and prop in x.does() and prop not in y.does() and y.comes:
            parts.append((y, "back", x))
    return sorted(parts, key=lambda p: (p[0].start, p[1] == "over", p[0].index))


def _comes_back(acts, x) -> bool:
    """Whether `x` brings in a square that is still there."""
    return x.comes and any(x is _follows(acts, y) for y in acts if y.leaves)


def rule(acts, prop, start, frames) -> list:
    """The property at each frame, as an author would work it out."""
    parts = _parts(acts, prop)

    def along(x, f):
        return min((f - x.start) / (x.end - x.start), 1.)

    def runs(k, f) -> int:
        """The frame at which what the first `k` do is over, as it stands at frame `f`."""
        until = 0
        for x, does, _ in parts[:k]:
            if x.start <= f:
                y = _follows(acts, x) if x.leaves and does != "back" else None
                end = x.end if y is None else math.inf if y.comes or prop in y.does() else y.end  # its way out is called off
                until = max(until, end) if does == "over" and x.start < until else end
        return until

    def left(k):
        """What the first `k` leave, each at its end."""
        if k == 0:
            return start
        x, does, leaving = parts[k - 1]
        if does == "back":
            return own(leaving)
        if does == "over":
            return left(k - 1)
        return own(x) if x.kind == "FadeOut" or x.leaves and _follows(acts, x) is not None else to(x, does[1])

    def own(x):
        """What the square itself has where `x` starts, not what it is on its way to or from."""
        return left(sum(q[0].start < x.start for q in parts))

    def to(x, goal):
        return own(x) if isinstance(goal, str) else goal

    def at(k, f):
        if k == 0 or f < parts[k - 1][0].start:
            return start if k == 0 else at(k - 1, f)
        x, does, leaving = parts[k - 1]
        if does == "over":
            p = along(x, f)
            under = at(k - 1, f)
            return under + (COLOURS["over"] - under) * there_and_back(p)
        p = along(x, f)
        found = at(sum(q[0].start < x.start for q in parts), x.start)
        if does == "back":
            return found + (left(k) - found) * smooth(p)
        its, goal = does[0], to(x, does[1])
        if its is not None and not _comes_back(acts, x) and runs(sum(q[0].start < x.start for q in parts), x.start) <= x.start:
            found = its
        if x.kind == "FadeOut" and p >= 1. and _follows(acts, x) is None:
            return left(k)
        if x.leaves and (y := _follows(acts, x)) is not None and prop not in y.does() and y.leaves and f >= y.end:
            return own(x)
        return found + (goal - found) * x.share(prop, f)

    return [at(len(parts), f) for f in range(frames)]


def height(acts, frames) -> list:
    """How far up the square is at each frame: moves add up, and what an object did as it left is undone as it comes back."""
    def by(x, f):
        p = min(max((f - x.start) / (x.end - x.start), 0.), 1.)
        if x.kind == "move":
            return x.arg * x.rate(p)
        if not x.kind.startswith("Fade") or not x.arg or f < x.start:
            return 0.
        if x.comes:
            return 0. if _comes_back(acts, x) else x.arg * (x.rate(p) - 1.)
        y = _follows(acts, x)
        if y is None:
            return x.arg * x.rate(p) if p < 1. else 0.
        if y.leaves:
            return x.arg * x.rate(p) if f < y.end else 0.
        far = min(p, (y.start - x.start) / (x.end - x.start))  # and back the way it went
        return x.arg * x.rate(far * (1. - smooth(min(max((f - y.start) / (y.end - y.start), 0.), 1.))))

    return [sum(by(x, f) for x in acts) for f in range(frames)]


def there(acts, present, frames) -> list:
    """Whether the square is on the screen at each frame."""
    changes = [(x.start, 1, True) for x in acts if x.comes] + [
        (x.end, 0, False) for x in acts if x.leaves and _follows(acts, x) is None]
    return [([present] + [on for at, _, on in sorted(changes) if at <= f])[-1] for f in range(frames)]


COLOURS = {}
WIDTH = P.Square().node.base("stroke_width")
OUTLINE = WIDTH / 2  # of what is written: 2 where a square's own is 4


def _known_colours() -> None:
    if not COLOURS:
        for c in (P.RED, P.BLUE, P.GREEN):
            COLOURS[c] = np.array(P.Square(color=c, fill_opacity=1).node.base("fill_color"))
        COLOURS["over"] = np.array(P.Square(color=P.PURE_YELLOW, fill_opacity=1).node.base("fill_color"))


def film(acts, present, end, says=None):
    """The acts at typed times, or each on the word that is said there."""
    s, a = P.Scene(fps=FPS), _square()
    if present:
        s.add(a)
    acts = sorted(acts, key=lambda x: x.index)
    if says is None:
        s.play(P.Wait(end / FPS), *(x.item(a).delay(x.start / FPS) for x in acts))
        return s
    words = sorted({x.start for x in acts})
    voice = says(s, [w / FPS for w in words], end / FPS)
    s.play(voice, *(x.item(a).at(voice.cue(f"w{words.index(x.start)}")) for x in acts))
    return s


def differs(e, acts, present, end) -> str | None:
    _known_colours()
    shown = there(acts, present, end)
    for f in range(end):
        if e.visible("a", f) != shown[f]:
            return f"frame {f}: on the screen {e.visible('a', f)}, not {shown[f]}"
    for prop, start in (("opacity", 1.), ("trim_end", 1.), ("fill_opacity", 1.), ("stroke_width", WIDTH),
                        ("brightness", 1.), ("fill_color", COLOURS[P.RED])):
        its = [Act(x.kind, x.start, x.end, x.index, x.rate, COLOURS[x.arg] if x.kind == "colour" else x.arg) for x in acts]
        for f, want in enumerate(rule(its, prop, start, end)):
            got = np.array(e.prop("a", prop, f))[:len(np.atleast_1d(want))]
            if np.abs(got - want).max() > 2e-5:
                return f"frame {f}: {prop} is {got}, not {want}"
    if any(x.kind == "Indicate" and any("trim_end" in y.does() for y in acts) for x in acts):
        return None  # it swells about the middle of the part that shows
    for f, want in enumerate(height(acts, end)):
        if abs(e.prop("a", "translation", f)[1] - want) > 2e-5:
            return f"frame {f}: it is at {e.prop('a', 'translation', f)[1]}, not {want}"
    return None


def reveals_a_part(acts) -> bool:
    """Whether a reveal starts in turn from a path that an earlier one left empty, which is refused by name."""
    def left(x):
        before, parts = [y for y in acts if y.start < x.start], _parts(acts, "trim_end")
        running = [p[0] for p in parts if p[0].start < x.start][-1:]
        if _comes_back(acts, x) or any(y.end > x.start or y.leaves and _follows(acts, y) is not None for y in running) or any(
                p[0].start == x.start and p[0].index > x.index for p in parts):
            return False  # it goes on from what it finds, or never shows
        return rule(before, "trim_end", 1., x.start + 1)[x.start] < 1. - 1e-9

    return any("trim_end" in x.does() and left(x) for x in acts)


def some_acts(rng) -> list:
    out = []
    for i in range(rng.randint(2, 5)):
        kind = rng.choice(["FadeIn", "FadeOut", "FadeIn", "FadeOut", "Create", "Uncreate", "Write", "Unwrite", "paint", "paint",
                           "DrawBorderThenFill", "Indicate", "colour", "move", "move", "shine"])
        start = rng.randint(0, 12)
        out.append(Act(kind, start, start + rng.randint(1, 9), i, rng.choice([linear, smooth]),
                       {"paint": rng.choice([.2, .5, .8]), "colour": rng.choice([P.BLUE, P.GREEN]), "move": rng.choice([1, -2]), "shine": rng.choice([.2, .6]),
                        "FadeIn": rng.choice([0, 1]), "FadeOut": rng.choice([0, -1])}.get(kind)))
    return out


STEP = 12


@pytest.mark.parametrize("spoken", [False, True], ids=["typed", "spoken"])
@pytest.mark.parametrize("block", [*range(12), 54])
def test_animations_of_one_square_that_overlap_go_by_the_rule(block, spoken, pld_ir, tmp_path, says):
    for seed in range(block * STEP + spoken * 1000, block * STEP + STEP + spoken * 1000):
        rng = random.Random(seed)
        acts, present = some_acts(rng), rng.random() < .6
        end = max(x.end for x in acts) + 2
        if not present and not any(x.comes for x in acts):
            continue
        with warnings.catch_warnings():
            warnings.simplefilter("ignore")
            if reveals_a_part(acts):
                with pytest.raises(NotImplementedError, match="whose visible range is not all of it"):
                    film(acts, present, end, says if spoken else None).to_wire()
                continue
            wrong = differs(Evaluated(pld_ir.exe, film(acts, present, end, says if spoken else None), tmp_path, f"f{seed}"),
                            acts, present, end)
        assert wrong is None, (seed, wrong, [(x.kind, x.start, x.end, x.rate.__name__, x.arg) for x in acts], present)


# -- a value that walks ----------------------------------------------------------------------------------------------
class Stop:
    """One action on a value: to `goal`, or by `goal` where it `adds`."""

    def __init__(self, start, end, index, rate, goal, adds):
        self.start, self.end, self.index, self.rate, self.goal, self.adds = start, end, index, rate, goal, adds

    turn = property(lambda self: (self.start, self.end > self.start, self.index))

    def share(self, f):
        return self.rate(min((f - self.start) / (self.end - self.start), 1.)) if self.end > self.start else 1.

    def item(self, x):
        by = x.animate(run_time=(self.end - self.start) / FPS, rate_func=self.rate)
        return by.increment_value(self.goal) if self.adds else by.set_value(self.goal)


def walked(stops, start, f) -> float:
    """The value at frame `f`: the last that sets it goes there from what it finds, and what adds to it since adds."""
    now = sorted((x for x in stops if x.start <= f), key=lambda x: x.turn)
    at = max((i for i, x in enumerate(now) if not x.adds), default=None)
    if at is None:
        value, since = start, now
    else:
        x, since = now[at], now[at + 1:]
        found = walked([y for y in now[:at]], start, x.start)
        value = found + (x.goal - found) * x.share(f)
    return value + sum(y.goal * y.share(f) for y in since)


def some_stops(rng) -> list:
    out = []
    for i in range(rng.randint(2, 6)):
        start = rng.randint(0, 14)
        out.append(Stop(start, start + rng.choice([0, 1, 3, 5, 8]), i, rng.choice([linear, smooth]), rng.randint(-3, 3),
                        rng.random() < .4))
    return out


@pytest.mark.parametrize("block", range(6))
def test_a_value_walks_from_word_to_word_however_close_they_are(block, pld_ir, tmp_path, says):
    for seed in range(block * 10, block * 10 + 10):
        stops = some_stops(random.Random(seed))
        end, words = max(x.end for x in stops) + 2, sorted({x.start for x in stops})
        s, x = P.Scene(fps=FPS), P.ValueTracker(1)
        x.node.key = "x"
        s.add(x)
        voice = says(s, [w / FPS for w in words], end / FPS)
        with warnings.catch_warnings():
            warnings.simplefilter("ignore")
            s.play(voice, *(y.item(x).at(voice.cue(f"w{words.index(y.start)}")) for y in stops))
            film = Evaluated(pld_ir.exe, s, tmp_path, f"f{seed}")
        got = [film.prop("x", "value", f)[0] for f in range(end)]
        assert got == pytest.approx([walked(stops, 1., f) for f in range(end)], abs=1e-5), (
            seed, [(y.start, y.end, y.rate.__name__, y.goal, y.adds) for y in stops])


# -- as an author meets it -------------------------------------------------------------------------------------------
def _film(pld_ir, tmp_path, s) -> Evaluated:
    with warnings.catch_warnings():
        warnings.simplefilter("error", TakenOverWarning)
        return Evaluated(pld_ir.exe, s, tmp_path)


def _over(film, prop, key="a") -> np.ndarray:
    return np.array([film.prop(key, prop, f)[0] for f in range(len(film.frames))])


def test_what_comes_back_on_a_word_before_it_has_gone_stays_on_the_screen(pld_ir, tmp_path, says):
    s, a = P.Scene(fps=FPS), _square()
    s.add(a)
    voice = says(s, [.2, .7], 2)
    s.play(voice, P.FadeOut(a, shift=P.DOWN, run_time=1).at(voice.cue("w0")), P.FadeIn(a, run_time=.6).at(voice.cue("w1")))
    film = _film(pld_ir, tmp_path, s)
    opacity, height = _over(film, "opacity"), [film.prop("a", "translation", f)[1] for f in range(len(film.frames))]
    assert all(film.visible("a", f) for f in range(len(film.frames)))
    assert opacity[7] == pytest.approx(.5) == opacity.min() and opacity[13] == pytest.approx(1.) == opacity[-1]
    assert height[7] == pytest.approx(-.5) == min(height) and height[-1] == pytest.approx(0.)
    assert np.abs(np.diff(opacity)).max() < .3


def test_an_accent_over_a_change_of_colour_gives_back_what_the_colour_then_is(pld_ir, tmp_path):
    s, a = P.Scene(fps=FPS), _square()
    s.add(a)
    s.play(a.animate(run_time=1.5).set_fill(P.BLUE), P.Indicate(a, run_time=.6).delay(.4))
    s.wait(.2)
    film = _film(pld_ir, tmp_path, s)
    _known_colours()
    alone = [COLOURS[P.RED] + (COLOURS[P.BLUE] - COLOURS[P.RED]) * smooth(min(f / 15, 1.)) for f in range(len(film.frames))]
    apart = [np.abs(np.array(film.prop("a", "fill_color", f)) - c).max() for f, c in enumerate(alone)]
    assert max(apart[:5] + apart[10:]) < 2e-5 and apart[7] > .3


def test_a_chain_that_is_taken_over_goes_on_with_the_rest(pld_ir, tmp_path):
    s, a = P.Scene(fps=FPS), _square()
    s.add(a)
    s.play(P.Succession(a.animate.set_opacity(.2), a.animate.shift(P.UP)), a.animate(run_time=.5).set_opacity(.8).delay(.5))
    s.wait(.1)
    film = _film(pld_ir, tmp_path, s)
    opacity = _over(film, "fill_opacity")
    assert opacity[5] == pytest.approx(.6) and opacity[-1] == pytest.approx(.8)
    assert film.prop("a", "translation", -1)[1] == pytest.approx(1.)


def test_a_group_fades_while_one_of_it_is_already_fading_elsewhere(pld_ir, tmp_path):
    s, a, b = P.Scene(fps=FPS), _square("a"), _square("b")
    s.add(a, b)
    s.play(a.animate(run_time=1).set_opacity(.5), P.FadeOut(P.VGroup(a, b), run_time=1).delay(.5))
    s.wait(.2)
    film = _film(pld_ir, tmp_path, s)
    assert [film.visible("a", f) for f in (14, 15)] == [True, False] == [film.visible("b", f) for f in (14, 15)]
    assert _over(film, "fill_opacity")[14] == pytest.approx(.5) and _over(film, "opacity")[10] == pytest.approx(.5)


def test_of_two_that_start_together_the_one_written_later_shows_and_the_other_says_so(pld_ir, tmp_path):
    s, a = P.Scene(fps=FPS), _square()
    s.add(a)
    s.play(a.animate(run_time=1).set_fill(P.BLUE), a.animate(run_time=1).set_fill(P.GREEN))
    with pytest.warns(TakenOverWarning) as said:
        film = Evaluated(pld_ir.exe, s, tmp_path)
    assert "never changes the fill color of Square 'a'" in str(said[0].message) and len(said) == 1
    _known_colours()
    np.testing.assert_allclose(film.prop("a", "fill_color", -1), COLOURS[P.GREEN], atol=2e-5)


def test_what_is_added_to_a_value_on_words_adds_up(pld_ir, tmp_path, says):
    s, x = P.Scene(fps=FPS), P.ValueTracker(0)
    x.node.key = "x"
    s.add(x)
    voice = says(s, [.3, .7, 1.1], 3)
    s.play(voice, *(x.animate(run_time=1).increment_value(1).at(voice.cue(w)) for w in ("w0", "w1", "w2")))
    assert _over(_film(pld_ir, tmp_path, s), "value", "x")[-1] == pytest.approx(3.)


def test_paint_beside_a_change_into_another_object_is_refused_by_name(needs_solver):
    s, a = P.Scene(fps=FPS), _square()
    s.add(a)
    s.play(P.FadeTransform(a, P.Circle(key="b"), run_time=1), P.FadeOut(a, run_time=1).delay(.5))  # what stands for `a` then
    with pytest.raises(DiagnosticError, match="changes the opacity of Circle 'b' while FadeTransform.* changes one object "
                                              "into another") as e:
        s.to_wire()
    assert e.value.code == "PROPERTY_CONFLICT" and ".at(first.end)" in str(e.value)


def test_a_fade_beside_the_fade_of_a_part_that_matches_nothing_is_refused_by_name(needs_solver):
    s, a = P.Scene(fps=FPS), _square()
    s.add(a)
    s.play(P.TransformMatchingShapes(a, P.Circle(key="b"), run_time=1), P.FadeOut(a, run_time=1).delay(.5))
    with pytest.raises(DiagnosticError, match="changes the opacity of Circle 'b' while TransformMatchingShapes") as e:
        s.to_wire()
    assert e.value.code == "PROPERTY_CONFLICT" and ".at(first.end)" in str(e.value)


def test_a_part_that_comes_in_while_the_whole_leaves_is_refused_by_name(needs_solver):
    from palladion.layout import Flex

    s, a, b = P.Scene(fps=FPS), _square("a"), _square("b")
    row = Flex(a, b)
    s.add(row)
    s.play(P.FadeOut(row, run_time=1), P.FadeIn(b, run_time=1).delay(.5))
    with pytest.raises(DiagnosticError, match="brings in a part of .* while FadeOut.* still takes the whole of it away"):
        s.to_wire()


def test_one_animation_that_changes_an_object_twice_at_once_is_refused_by_name(needs_solver):
    s = P.Scene(fps=FPS)
    s.play(P.SpiralIn(P.Arrow()))
    with pytest.raises(DiagnosticError, match=r"SpiralIn\(\.\.\.\) changes the .* of ArrowTriangleFilledTip twice at once"):
        s.to_wire()


# -- what is asked of a property that changed hands ------------------------------------------------------------------
def _looks(film, frame, *keys) -> dict:
    """All that says what each of `keys` looks like at a frame."""
    out = {}
    for k in keys:
        n = film.node(k, frame)
        out[k] = np.concatenate([[n["visible"], float.fromhex(n["opacity"])], film.points(k, frame).ravel(),
                                 *(film.prop(k, p, frame) for p in ("fill_color", "fill_opacity", "stroke_color",
                                                                    "stroke_opacity", "stroke_width", "trim_start", "trim_end"))])
    return out


def _same_look(a, b) -> None:
    assert a.keys() == b.keys()
    for k in a:
        np.testing.assert_allclose(a[k], b[k], atol=2e-5, err_msg=k)


@pytest.mark.parametrize("away, back", [
    ("Uncreate", "FadeIn"), ("Uncreate", "GrowFromCenter"), ("Uncreate", "SpiralIn"), ("FadeOut", "FadeIn")])
def test_a_move_goes_by_the_box_of_what_came_back_while_it_was_leaving(pld_ir, tmp_path, away, back):
    films = []
    for first in (True, False):
        s, a = P.Scene(fps=FPS), P.Rectangle(width=3, height=1, key="a")
        s.add(a)
        if first:
            s.play(getattr(P, away)(a, run_time=1), getattr(P, back)(a, run_time=1).delay(.5))
        else:
            s.wait(1.5)
        s.wait(.5)
        s.play(P.Rotate(a, 1.5, run_time=1), a.animate(run_time=1).next_to(P.ORIGIN, P.RIGHT).delay(.3))
        films.append(_film(pld_ir, tmp_path, s))
    _same_look(*(_looks(f, -1, "a") for f in films))


@pytest.mark.parametrize("paint", [
    lambda a: (P.FadeOut(a, run_time=1), P.FadeIn(a, run_time=1).delay(.5)),
    lambda a: (a.animate(run_time=1).set_color(P.BLUE), a.animate(run_time=1).set_color(P.GREEN).delay(.5)),
    lambda a: (a.animate(run_time=1).set_color(P.GREEN), P.Indicate(a, run_time=.5).delay(.5))], ids=["fades", "colours", "accent"])
@pytest.mark.parametrize("paint_first", [True, False])
def test_moves_that_overlap_and_paint_that_overlaps_are_in_one_film(pld_ir, tmp_path, paint, paint_first):
    s, a = P.Scene(fps=FPS), _square()
    s.add(a)
    plays = [lambda: s.play(P.Rotate(a, 1.5, run_time=1), a.animate(run_time=1).move_to(P.RIGHT * 2).delay(.3)),
             lambda: s.play(*paint(a))]
    for play in plays[::-1] if paint_first else plays:
        play()
    s.wait(.1)
    film = _film(pld_ir, tmp_path, s)
    np.testing.assert_allclose(film.points("a", -1).mean(0), (2, 0, 0), atol=1e-5)
    assert film.prop("a", "opacity", -1) == [1.] and film.visible("a", -1)


@pytest.mark.parametrize("back", ["Write", "DrawBorderThenFill", "SpiralIn", "FadeIn", "Create"])
@pytest.mark.parametrize("before", ["Unwrite", "Write", "FadeOut", "DrawBorderThenFill"])
def test_what_is_drawn_again_before_it_is_gone_or_there_ends_as_it_was(pld_ir, tmp_path, before, back):
    films = []
    for plays in (True, False):
        s, x = P.Scene(fps=FPS), P.Square(color=P.BLUE, fill_opacity=.7, stroke_width=6, key="x")
        if before in ("Unwrite", "FadeOut") or not plays:
            s.add(x)
        if plays:
            s.play(getattr(P, before)(x, run_time=1), getattr(P, back)(x, run_time=1).delay(.5))
        s.wait(.2)
        films.append(_film(pld_ir, tmp_path, s))
    _same_look(*(_looks(f, -1, "x") for f in films))


def test_a_reveal_goes_on_from_the_paint_that_an_unwrite_has_left(pld_ir, tmp_path):
    s, a = P.Scene(fps=FPS), _square()
    s.add(a)
    s.play(P.Unwrite(a, run_time=1, rate_func=linear), P.Write(a, run_time=1, rate_func=linear).delay(.3))
    fill = _over(_film(pld_ir, tmp_path, s), "fill_opacity")
    assert 0 < fill[3] < 1 and np.abs(np.diff(fill)).max() <= .3 and fill[-1] == pytest.approx(1.)


@pytest.mark.parametrize("prop, to", [
    ("fill_opacity", lambda a, v: a.set_opacity(v)), ("fill_color", lambda a, v: a.set_fill(P.WHITE if v == .4 else P.BLACK)),
    ("stroke_width", lambda a, v: a.set_stroke(width=v * 10))])
def test_what_follows_a_value_is_taken_over_where_it_is(pld_ir, tmp_path, prop, to):
    s, a, k = P.Scene(fps=FPS), _square(), P.ValueTracker(1.)
    s.add(a, k)
    if prop == "fill_opacity":
        a.set_opacity(k.value)
    elif prop == "fill_color":
        a.set_fill(P.RED.interpolate(P.BLUE, k.value))
    else:
        a.set_stroke(width=k.value * 4)
    s.play(to(a.animate(run_time=1, rate_func=linear), .2), to(a.animate(run_time=1, rate_func=linear), .4).delay(.5))
    s.wait(.2)
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        film = Evaluated(pld_ir.exe, s, tmp_path)
    got = np.array([film.prop("a", prop, f) for f in range(17)])
    first, last = got[1] - got[0], got[7] - got[6]
    np.testing.assert_allclose(got[:6], [got[0] + first * f for f in range(6)], atol=1e-6)
    np.testing.assert_allclose(got[5:15], [got[5] + last * f for f in range(10)], atol=1e-6)
    np.testing.assert_allclose(got[15:], [got[0]] * 2, atol=1e-6)  # what it follows has it again


@pytest.mark.parametrize("first, then, fits", [(0, 1, False), (1, 0, True), (1, .8, False)])
def test_a_chain_goes_by_the_fill_that_two_that_overlapped_left(needs_solver, first, then, fits):
    """`set_opacity` of what has no fill leaves it without one."""
    s, c = P.Scene(fps=FPS), P.Circle(key="c")
    s.add(c)
    x = c.animate(run_time=1).set_opacity(.3)
    s.play(c.animate(run_time=1).set_fill(P.BLUE, opacity=first), c.animate(run_time=1).set_fill(P.BLUE, opacity=then).delay(.5))
    s.play(x)
    if fits:
        s.to_wire()
        return
    with pytest.raises(NotImplementedError, match=f"of opacity {then:g}"):
        s.to_wire()


def test_what_a_property_is_after_many_took_it_over_is_worked_out_once_each(needs_solver, monkeypatch):
    from palladion.timeline import takeover

    asked = []
    value = takeover._Run._value
    monkeypatch.setattr(takeover._Run, "_value", lambda self, *args: asked.append(1) or value(self, *args))
    counts = []
    for n in (20, 40):
        s, x, a = P.Scene(fps=FPS), P.ValueTracker(0), _square()
        s.add(x, a)
        s.play(*(x.animate(run_time=.4).set_value(i % 7).delay(.3 * i) for i in range(n)),
               *((P.FadeIn if i % 2 else P.FadeOut)(a, run_time=.4).delay(.3 * i) for i in range(n)))
        asked.clear()
        s.to_wire()
        counts.append(len(asked))
    assert counts[1] < 2.3 * counts[0]
