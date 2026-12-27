"""A narrated scene plays a section at a time: the voice, and whatever starts on its words, in
one `scene.play`. What a read answers after such a play, which two animations of one object it
takes, points before and after a word, and the warning for an object that is not on screen.
Every place and time is checked against the built package."""

from __future__ import annotations

import inspect
import random
import re
import warnings

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated
from palladion.animation.tests.ink import apart, ink
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import plain_reads
from palladion.timeline import compile as C
from palladion.timeline.order import Order
from palladion.timeline.presence import NeverOnScreen, OffScreenWarning
from palladion_materializer.blobstore.local import BlobStore

TEXT = "one two three four five six seven eight nine ten"


@pytest.fixture(autouse=True)
def _reads_let_go():
    yield
    plain_reads.HOOK[0] = None


@pytest.fixture
def narrated(tmp_path):
    def make(fps=10):
        s = P.Scene(fps=fps)
        s.rehearse, s.blob_store = True, BlobStore(tmp_path / "blobs")
        return s, s.narrate("voice", TEXT)
    return make


def _middle(points) -> np.ndarray:
    return (points.min(0) + points.max(0)) / 2


def _refused(read) -> str:
    with pytest.raises(DiagnosticError) as e:
        read()
    assert e.value.code == "PLAY_READ_UNKNOWN"
    return str(e.value)


# -- reads after a play that holds a narration ------------------------------------------------
def test_a_narration_makes_nothing_unknown(narrated, pld_ir):
    s, voice = narrated()
    ax = P.Axes(x_range=(0, 2), y_range=(0, 2), x_length=4, y_length=4)
    a, b, c = P.Square(key="a"), P.Circle(key="b"), P.Triangle(key="c").shift(P.LEFT)
    s.add(a, b)
    corner = ax.c2p(1, 1)
    s.play(voice, P.FadeIn(ax), a.animate.shift(2 * P.UP), P.ReplacementTransform(b, c), P.Wait(3))
    np.testing.assert_allclose(ax.c2p(1, 1), corner)
    np.testing.assert_allclose(P.Dot().move_to(a).get_center(), (0, 2, 0))
    np.testing.assert_allclose(c.get_center()[0], -1)
    s.wait(.2)
    np.testing.assert_allclose(_middle(Evaluated(pld_ir.exe, s, pld_ir.tmp).points("a", -1)), (0, 2, 0), atol=1e-9)


def test_a_group_reads_the_member_a_narrated_replacement_put_in_it(narrated, pld_ir):
    s, voice = narrated()
    old, new = P.Dot(), P.Dot(P.RIGHT, key="new")
    row = P.VGroup(old, P.Dot(P.LEFT))
    s.add(row)
    s.play(voice, P.Sequential(P.ReplacementTransform(old, new).at(voice.cue("two")), row.animate.shift(P.UP)))
    np.testing.assert_allclose(new.get_center(), (1, 1, 0))
    s.wait(.2)
    np.testing.assert_allclose(_middle(Evaluated(pld_ir.exe, s, pld_ir.tmp).points("new", -1)), (1, 1, 0), atol=1e-9)


ORDERS = {
    "a Sequential": lambda v, x, y: [P.Sequential(x.at(v.cue("two")), y.at(v.cue("six")))],
    "an end": lambda v, x, y: [x.at(v.cue("two")), y.at(x.end)],
    "listed late": lambda v, x, y: [y.at(x.end), x.at(v.cue("two"))],
    "a pause after the end": lambda v, x, y: [x.at(v.cue("two")), y.at(x.end + .5)],
    "two words": lambda v, x, y: [x.at(v.cue("two")), y.at(v.cue("six"))],
    "after the voice": lambda v, x, y: [x.at(v.cue("two")), y.at(v.end)],
    "a Succession": lambda v, x, y: [P.Succession(x, y)],
    "inside groups": lambda v, x, y: [P.Sequential(P.Wait(.2), x), P.Parallel(y).at(x.end)],
}


@pytest.mark.parametrize("how", ORDERS)
def test_two_animations_of_one_object_in_an_order_the_script_gives_answer(narrated, pld_ir, how):
    s, voice = narrated()
    a = P.Square(side_length=1, key="a")
    s.add(a)
    s.play(voice, *ORDERS[how](voice, a.animate(run_time=.5).shift(P.RIGHT),
                               a.animate(run_time=.5).next_to((0, 2, 0), P.UP)))
    got = a.get_center()
    np.testing.assert_allclose(got[0], 0)
    s.wait(.2)
    np.testing.assert_allclose(_middle(Evaluated(pld_ir.exe, s, pld_ir.tmp).points("a", -1)), got, atol=1e-9)


@pytest.mark.parametrize("items", [
    lambda v, x, y: [x.at(v.cue("two")), y.at(v.cue("three"))],  # the words are closer than the first is long
    lambda v, x, y: [x.at(v.cue("two")), y.at(x.end - .2)],
    lambda v, x, y: [x.at(v.cue("two")), y.at(x.start)],
], ids=["close words", "before the end", "one start"])
def test_two_that_overlap_answer_where_it_is_known_when_each_starts(narrated, pld_ir, items):
    s, voice = narrated()
    a = P.Square(key="a")
    s.add(a)
    s.play(voice, *items(voice, a.animate(run_time=2).shift(P.RIGHT), a.animate(run_time=.5).shift(P.UP)))
    np.testing.assert_allclose(a.get_center(), (1, 1, 0))
    s.wait(.2)
    np.testing.assert_allclose(_middle(Evaluated(pld_ir.exe, s, pld_ir.tmp).points("a", -1)), (1, 1, 0), atol=1e-9)


def test_two_that_may_overlap_leave_their_object_alone_unknown_and_say_what_to_write(narrated):
    s, voice = narrated()
    a, b = P.Square(), P.Circle()
    s.add(a, b)
    s.play(voice, a.animate(run_time=(1, 2)).shift(P.RIGHT), a.animate(run_time=.5).next_to((0, 2, 0), P.UP).at(voice.cue("three")),
           b.animate.shift(P.DOWN))
    np.testing.assert_allclose(b.get_center(), (0, -1, 0))
    said = _refused(a.get_center)
    assert "both change one object" in said and "one `P.Sequential(...)` inside the play" in said, said
    assert "`.at(first.end)`" in said


def test_two_edits_that_start_together_answer_beside_other_animations(narrated, pld_ir):
    s, voice = narrated()
    a, b = P.Square(key="a"), P.Circle()
    s.add(a)
    s.play(voice, a.animate.shift(P.UP), a.animate.set_fill(P.RED, opacity=.5), P.FadeIn(b))
    np.testing.assert_allclose(a.get_center(), (0, 1, 0))
    assert a.get_fill_opacity() == pytest.approx(.5) and b.get_center()[1] == pytest.approx(0)
    s.wait(.2)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    np.testing.assert_allclose(_middle(ev.points("a", -1)), (0, 1, 0), atol=1e-9)
    assert ev.style("a", -1)[3] == pytest.approx(.5)


def test_an_object_stands_where_a_chain_of_transforms_took_it(narrated, pld_ir):
    """`Transform` keeps its first argument: a read of it answers from its last target."""
    s, voice = narrated()
    a, b, c = P.Square(key="a"), P.Circle(radius=.5).shift(2 * P.UP), P.Triangle().shift(P.DR)
    s.add(a)
    s.play(voice, P.Transform(a, b).at(voice.cue("two")))
    np.testing.assert_allclose(P.Dot().move_to(a).get_center(), (0, 2, 0), atol=1e-9)
    s.play(P.Transform(a, c))
    np.testing.assert_allclose(a.get_center(), c.get_center(), atol=1e-9)
    assert a.width == pytest.approx(c.width)
    np.testing.assert_allclose(a.points, c.points, atol=1e-9)
    s.wait(.2)
    assert apart(Evaluated(pld_ir.exe, s, pld_ir.tmp), -1, a, c) < 1e-4


def test_a_lagged_group_whose_members_follow_one_another_answers_as_the_package(pld_ir):
    s = P.Scene(fps=10)
    dot, path = P.Dot(key="dot"), P.Line(P.LEFT, 2 * P.RIGHT + P.UP)
    s.add(dot, path)
    s.play(P.AnimationGroup(P.FadeIn(dot), P.MoveAlongPath(dot, path), P.FadeOut(dot), lag_ratio=1))
    got = dot.get_center()
    np.testing.assert_allclose(got, (2, 1, 0), atol=1e-9)
    s.wait(.2)
    np.testing.assert_allclose(_middle(Evaluated(pld_ir.exe, s, pld_ir.tmp).points("dot", -1)), got, atol=1e-9)


def _random_play(r, voice, objects):
    made: list = []

    def leaf(group):
        x, t = r.choice(objects), r.choice([0, .3, .37, .5, 1])
        a = r.choice([lambda: x.animate(run_time=t).shift(P.UP), lambda: P.FadeOut(x, run_time=t),
                      lambda: x.animate(run_time=t).move_to((1., 2., 0.))])()
        way = r.random()
        if not group and way < .4:
            a.at(voice.cue(r.choice(TEXT.split())) + r.choice([0, .1, -.2]))
        elif not group and way < .7 and made:
            a.at(getattr(r.choice(made), r.choice(["start", "end"])))
        if not group:
            made.append(a)
        return a

    def items(depth):
        out = []
        for _ in range(r.randrange(1, 4)):
            kind = None
            if depth and r.random() < .5:
                kind = r.choice([P.Sequential, P.Parallel, P.Succession, P.LaggedStart])
            if kind is None:
                out.append(leaf(False))
                continue
            out.append(kind(*items(depth - 1)) if kind in (P.Sequential, P.Parallel) else
                       kind(leaf(True), leaf(True), **({"lag_ratio": r.choice([.5, 1, 1.5])} if kind is P.LaggedStart else {})))
            made.append(out[-1])
        return out

    return items(2)


def test_an_order_taken_from_the_script_is_the_solves(narrated, needs_solver, monkeypatch):
    """`Order` against the frames the build's solve gives, over random narrated plays."""
    seen = []
    read = C.Compiler._solve_now
    monkeypatch.setattr(C.Compiler, "_solve_now", lambda self: (read(self), seen.append(self))[0])
    proved = 0
    for seed in range(60):
        s, voice = narrated(fps=random.Random(seed).choice([10, 24, 30]))
        s.play(voice, *_random_play(random.Random(seed), voice, [P.Square(key=k) for k in "abc"]))
        play = s._plays[-1]
        try:
            with warnings.catch_warnings():
                warnings.simplefilter("ignore")
                s.to_wire()
        except (DiagnosticError, NotImplementedError, ValueError):
            pass  # two that overlap, or a schedule with no solution: what the solve gave still holds
        c = seen.pop() if seen else None
        if c is None or "_solved" not in vars(c):
            continue
        order = Order(play, s.core)
        spans = {id(x): (x, c._interval_frames(c.intervals[id(x)], c._solved)) for x in c.items
                 if id(x) in c.intervals and id(x) in order.places}
        for x, (_, end) in spans.values():
            for y, (start, _) in spans.values():
                if x is not y and order.before(x, y):
                    proved += 1
                    assert end <= start, (seed, x, y)
    assert proved > 100


def test_a_sequential_may_be_held_past_its_last_member():
    """What starts on its end can start late, and the `Sequential` then waits for it (here to
    0.5 s): its last member's end is no proof of when anything else may start."""
    s = P.Scene(fps=20)
    a, b, c = P.Square(), P.Circle(), P.Triangle()
    s.add(a, b, c)
    short, late = P.Sequential(P.FadeOut(a, run_time=.4)), b.animate(run_time=.3).shift(P.UP)
    other = c.animate(run_time=2).shift(P.UP)
    s.play(short, P.Sequential(P.Wait(.5), late.at(short.end)), P.Sequential(P.Wait(.45), other))
    order = Order(s._plays[-1], s.core)
    assert order.before(short.items[0], other) and not order.before(short, other)


# -- two animations of one object, one after the other, in one play ---------------------------
def _pair(name):
    a, b = P.Square(key="a").shift(P.LEFT), P.Circle(radius=.5, key="b").shift(P.RIGHT)
    c = P.Triangle(key="c")
    if name == "replacement":
        first = P.ReplacementTransform(a, b, run_time=.8)
        return a, first, P.FadeOut(b, run_time=.3)
    if name == "transform":
        return a, P.Transform(a, b, run_time=.8), P.Transform(a, c, run_time=.3)
    if name == "copy":
        return a, P.TransformFromCopy(a, b, run_time=.8), P.ReplacementTransform(b, c, run_time=.3)
    if name == "fade transform":
        return a, P.FadeTransform(a, b, run_time=.8), b.animate(run_time=.3).shift(P.UP)
    if name == "reveal":
        return None, P.Create(b, run_time=.8), P.Uncreate(b, run_time=.3)
    if name == "stretch then turn":
        return b, b.animate(run_time=.8).stretch(2, 0), P.Rotate(b, 1., run_time=.3)
    raise AssertionError(name)


PAIRS = ["replacement", "transform", "copy", "fade transform", "reveal", "stretch then turn"]


def _pictures(pld_ir, name, items) -> list:
    """What each frame draws: the outlines, places and paint, bottom first."""
    s = P.Scene(fps=10)
    on, first, second = _pair(name)
    if on is not None:
        s.add(on)
    s.play(*items(first, second))
    s.wait(.2)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    parent = {str(n["id"]): n["parent"] for n in ev.nodes}
    ids = [str(n["id"]) for n in ev.nodes]
    out = []
    for frame in ev.frames:
        def on_screen(i):
            return frame[i]["visible"] and (parent[i] < 0 or on_screen(ids[parent[i]]))
        out.append(sorted(repr((n["geometry"], n["world"], n["opacity"], sorted(
            (k, v) for k, v in n["properties"].items() if k not in ("paint_rank", "z_index"))))
            for i, n in frame.items() if n.get("geometry", {}).get("kind") not in (None, "None") and on_screen(i)))
    return out


@pytest.mark.parametrize("name", PAIRS)
def test_an_anchor_orders_two_animations_as_a_sequential_does(pld_ir, needs_solver, name):
    want = _pictures(pld_ir, name, lambda x, y: [P.Sequential(x, y)])
    assert _pictures(pld_ir, name, lambda x, y: [x, y.at(x.end)]) == want
    assert _pictures(pld_ir, name, lambda x, y: [y.at(x.end), x]) == want


def test_words_far_enough_apart_order_two_animations(narrated, pld_ir, needs_solver):
    s, voice = narrated()
    a, b = P.Square(), P.Circle()
    s.add(a)
    s.play(voice, P.ReplacementTransform(a, b, run_time=.8).at(voice.cue("two")),
           P.FadeOut(b, run_time=.25).at(voice.cue("nine")))
    r = pld_ir.build(s)
    assert r.returncode == 0, r.stderr


@pytest.mark.parametrize("name", ["fade transform"])
def test_two_that_overlap_are_refused_with_their_times_and_the_way_out(needs_solver, name):
    s = P.Scene(fps=10)
    on, first, second = _pair(name)
    if on is not None:
        s.add(on)
    s.play(first, second.at(first.end - .3))
    with pytest.raises((NotImplementedError, DiagnosticError)) as e:
        s.to_wire()
    said = str(e.value)
    assert "Sequential" in said and ".at(first.end)" in said, said
    assert re.search(r"plays from 0\.00 to 0\.80 s", said) and "plays from 0.50 to 0.80 s" in said, said


def test_a_fade_that_overlaps_a_replacement_fades_it_on_its_way(pld_ir):
    def film(fades):
        s = P.Scene(fps=10)
        a, b = P.Square().shift(P.LEFT), P.Circle(radius=.5).shift(P.RIGHT)
        s.add(a)
        first = P.ReplacementTransform(a, b, run_time=.8)
        s.play(first, *([P.FadeOut(b, run_time=.4, rate_func=P.linear).at(first.end - .4)] if fades else []))
        s.wait(.2)
        ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
        return [ink(ev, f, b) for f in range(10)]

    for f, (whole, faded) in enumerate(zip(film(False), film(True), strict=True)):
        share = min(1., (8 - f) / 4)
        assert len(whole) == 1 and len(faded) == (share > 0), f
        for (_, points, look), (_, there, paint) in zip(whole, faded, strict=False):
            np.testing.assert_allclose(there, points, atol=1e-9)
            np.testing.assert_allclose(paint, look * [1, 1, 1, share, 1, 1, 1, share, 1], atol=1e-9)


# -- a point some seconds from a word or an edge ------------------------------------------------
def test_seconds_are_added_to_a_word_and_taken_from_an_end(narrated, pld_ir):
    s, voice = narrated()
    a, b, c, d = (P.Square(key=k) for k in "abcd")
    word = voice.cue("three")
    one = P.FadeIn(a, run_time=1, key="one").at(word)
    s.play(voice, one, P.FadeIn(b, run_time=.5, key="two").at(word + .5), P.FadeIn(c, key="three").at(one.end - .4),
           P.Sequential(P.Hold(), P.FadeIn(d, run_time=.5, key="four").until(1 + one.end + .5)))
    r = pld_ir.build(s)
    assert r.returncode == 0, r.stderr
    at = {name: (start, end) for name, start, end in pld_ir.spans()}
    start = at["one"][0]
    assert at["two"][0] == start + 5 and at["three"][0] == start + 6 and at["four"][1] == start + 25


def test_a_moved_point_keeps_its_distance_in_a_copy_and_says_it():
    a, b = P.FadeIn(P.Square()), P.FadeIn(P.Circle())
    group = P.Parallel(a, b.at(a.end - .5)).copy()
    first, second = group.items
    assert second._at.item is first and second._at.later == -.5
    assert repr(a.end + .25) == "FadeIn.end + 0.25" and repr(a.end - .5) == "FadeIn.end - 0.5"


def test_points_do_not_add_and_an_animation_is_no_point(narrated):
    _, voice = narrated()
    a = P.FadeIn(P.Square())
    with pytest.raises(TypeError, match=r"NarrationCue.*- NarrationCue.*only seconds.*\.at\(one\)\.until\(other\)"):
        voice.cue("two") - voice.cue("one")
    with pytest.raises(TypeError, match="only a number of seconds"):
        a.end + "1"
    with pytest.raises(TypeError, match=r"FadeIn\.at: a FadeIn is not a point in time; write its `\.start` or its `\.end`"):
        P.FadeIn(P.Circle()).at(a)


# -- an animation of an object that is not on screen --------------------------------------------
def _warned(play) -> list[str]:
    s = P.Scene(fps=10)
    with warnings.catch_warnings(record=True) as got:
        warnings.simplefilter("always")
        play(s)
        s.to_wire()
    return [str(w.message) for w in got if w.category is OffScreenWarning]


def _after(rewrite, then):
    def play(s):
        a, b, c = P.Square(key="a"), P.Circle(key="b"), P.Triangle(key="c")
        s.add(a)
        s.play(rewrite(a, b))
        s.play(*then(a, b, c))
    return play


@pytest.mark.parametrize("rewrite, then, acts, stays", [
    (P.Transform, lambda a, b, c: [P.FadeOut(b)], "b", "a"),
    (P.Transform, lambda a, b, c: [P.Transform(b, c)], "b", "a"),
    (P.Transform, lambda a, b, c: [P.ReplacementTransform(b, c)], "b", "a"),
    (P.Transform, lambda a, b, c: [b.animate.shift(P.UP)], "b", "a"),
    (P.Transform, lambda a, b, c: [P.FadeOut(P.VGroup(b, c))], "b", "a"),
    (P.ReplacementTransform, lambda a, b, c: [P.FadeOut(a)], "a", "b"),
    (P.FadeTransform, lambda a, b, c: [P.FadeOut(a)], "a", "b"),
], ids=["fade", "transform", "replace", "move", "fade in a group", "fade the replaced", "fade the faded"])
def test_acting_on_the_object_a_rewrite_did_not_leave_is_warned_of(rewrite, then, acts, stays):
    (said,) = _warned(_after(rewrite, then))
    assert f"key='{acts}'>, which is not on screen" in said and f"<{'Square' if stays == 'a' else 'Circle'}" in said, said
    assert f"the {rewrite.__name__} at line " in said


@pytest.mark.parametrize("play", [
    _after(P.Transform, lambda a, b, c: [P.FadeOut(a)]),
    _after(P.Transform, lambda a, b, c: [P.Transform(a, c)]),
    _after(P.Transform, lambda a, b, c: [P.FadeOut(a, b)]),
    _after(P.Transform, lambda a, b, c: [P.FadeOut(a), P.FadeOut(b)]),
    _after(P.Transform, lambda a, b, c: [P.FadeIn(b)]),
    _after(P.Transform, lambda a, b, c: [P.VGroup(a, b).animate.shift(P.UP)]),
    _after(P.ReplacementTransform, lambda a, b, c: [P.FadeOut(b)]),
    _after(P.TransformFromCopy, lambda a, b, c: [P.FadeOut(a, b)]),
    lambda s: (lambda a: (s.play(P.FadeIn(a)), s.play(P.FadeOut(a)), s.play(P.FadeOut(a))))(P.Square()),
    lambda s: (lambda t: (s.add(t), s.play(P.FadeOut(t[0]))))(P.VGroup(P.Square(), P.Circle())),
    lambda s: (lambda g: (s.play(P.LaggedStart(*map(P.FadeIn, g))), s.play(P.FadeOut(g))))(P.VGroup(P.Dot(), P.Dot())),
], ids=range(11))
def test_no_warning_where_the_object_is_there_or_both_go(play):
    assert _warned(play) == []


def test_fading_an_object_nothing_showed_is_warned_of():
    def play(s):
        a, b = P.Square(key="a"), P.Circle()
        s.add(b)
        s.play(P.FadeOut(a), b.animate.shift(P.UP))

    (said,) = _warned(play)
    assert "takes away <Square key='a'>, which nothing showed before" in said and "scene.add(x)" in said, said


def _copy_then(*plays):
    def play(s):
        a = P.Square(key="a")
        c = a.copy()
        s.add(a)
        for make in plays:
            s.play(*make(a, c))
    return play


@pytest.mark.parametrize("play, says", [
    (_copy_then(lambda a, c: [c.animate.shift(P.UP)], lambda a, c: [P.FadeOut(c)]), "nothing has shown yet"),
    (_copy_then(lambda a, c: [c.animate.shift(P.UP)], lambda a, c: [P.ReplacementTransform(c, P.Circle())]),
     "nothing has shown yet"),
    (_copy_then(lambda a, c: [c.animate.shift(P.UP)], lambda a, c: [P.FadeIn(c)]),
     "first comes on at the FadeIn at line .*leave out `.animate`"),
    (_copy_then(lambda a, c: [P.FadeOut(a)], lambda a, c: [a.animate.shift(P.UP)]), "the FadeOut at line .* took it off"),
    (_copy_then(lambda a, c: [P.FadeOut(a)], lambda a, c: [a.animate.shift(P.UP)], lambda a, c: [P.FadeIn(a)]),
     "the FadeOut at line .* took it off"),
    (_copy_then(lambda a, c: [P.Rotate(c, 1)], lambda a, c: [P.FadeOut(c)]), "nothing has shown yet"),
], ids=["then faded", "then rewritten", "then faded in", "after a fade", "between fades", "a turn"])
def test_a_change_of_an_object_that_is_off_screen_is_warned_of(play, says):
    """An animation does not put its object on screen: one that plays unseen is said, at its line."""
    said = [w for w in _warned(play) if "plays unseen" in w]
    assert len(said) == 1 and re.search(says, said[0]), said


@pytest.mark.parametrize("play", [
    _copy_then(lambda a, c: [c.animate.shift(P.UP), P.FadeIn(c)]),
    _copy_then(lambda a, c: [c.animate(run_time=0).shift(P.UP)], lambda a, c: [P.FadeIn(c)]),
    _copy_then(lambda a, c: [c.animate.shift(P.UP), P.Sequential(P.Wait(.5), P.FadeIn(c, run_time=.5))]),
    _copy_then(lambda a, c: [P.Add(c), c.animate.shift(P.UP)]),
    _copy_then(lambda a, c: [P.TransformFromCopy(a, c)], lambda a, c: [c.animate.shift(P.UP)]),
    _copy_then(lambda a, c: [P.Transform(c, P.Circle())]),
    _copy_then(lambda a, c: [P.Succession(P.FadeIn(c), c.animate.shift(P.UP), P.FadeOut(c))]),
], ids=range(7))
def test_a_change_beside_or_after_what_shows_its_object_is_not_warned_of(play):
    assert _warned(play) == []


def test_a_chain_of_an_object_never_shown_names_the_authors_own_form(pld_ir):
    s = P.Scene(fps=10)
    a = P.Square()
    s.add(a)
    duplicate = a.copy()
    s.play(duplicate.animate.shift(P.UP))
    with pytest.raises(NeverOnScreen) as e:
        s.to_wire()
    assert "`scene.play(Add(duplicate), duplicate.animate...)`" in str(e.value)
    s = P.Scene(fps=10)
    s.add(a := P.Square())
    duplicate = a.copy()
    s.play(P.Add(duplicate), duplicate.animate.shift(P.UP))
    assert pld_ir.build(s).returncode == 0 and len(pld_ir.entities(5)) == 2


# -- a word that arrived before its animation was free ------------------------------------------
def test_late_word_keeps_end_references_and_the_next_word(narrated, pld_ir):
    s, voice = narrated()
    word = voice.cue("one")
    run = P.Wait((.7, 5), key="lead")
    show = P.FadeIn(P.Square(), run_time=.2, key="show")
    show.at(word + .4)
    line = inspect.currentframe().f_lineno - 1
    s.play(voice, P.Sequential(run, show, P.Wait(.2, key="last").at(word + 1.2)),
           P.Wait(.3, key="next").at(show.end))
    with pytest.warns(UserWarning, match="one") as messages:
        r = pld_ir.build(s)
    assert r.returncode == 0, r.stderr
    assert len(messages) == 1 and messages[0].lineno == line
    said = str(messages[0].message)
    assert all(w in said for w in ("0.3 s", "lead", "show", "run_time")), said
    spans = {name: (start, end) for name, start, end in pld_ir.spans()}
    assert spans["lead"] == (0, 7) and spans["show"] == (7, 9)
    assert spans["next"] == (9, 12) and spans["last"] == (12, 14)


def test_an_until_with_no_hold_before_it_is_named_as_what_makes_the_one_before_late(narrated, pld_ir):
    """It starts where the one before ends, so the gap to its word pulls that one off its own."""
    def film(hold):
        s, voice = narrated()
        first = P.FadeIn(P.Square(), run_time=.2, key="first").at(voice.cue("two"))
        second = P.FadeIn(P.Circle(), run_time=.2, key="second").until(voice.cue("two") + .7)
        s.play(voice, P.Sequential(first, *([P.Hold()] if hold else []), second))
        return s

    line = inspect.currentframe().f_lineno - 4
    with pytest.warns(UserWarning, match="late") as messages:
        r = pld_ir.build(film(False))
    assert r.returncode == 0, r.stderr
    said = [str(m.message) for m in messages]
    assert len(said) == 1 and f"Put a P.Hold() before FadeIn(...) 'second'.until(...) (line {line})" in said[0], said
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        assert pld_ir.build(film(True)).returncode == 0


def test_end_can_be_late_but_the_window_still_holds(narrated, pld_ir):
    s, voice = narrated()
    s.play(voice, P.Wait((.8, 1), key="stretch").until(voice.cue("one") + .5))
    with pytest.warns(UserWarning, match=r"until.*0.3 s"):
        r = pld_ir.build(s)
    assert r.returncode == 0, r.stderr
    assert ("stretch", 0, 8) in pld_ir.spans()


def test_every_missed_word_and_short_window_on_one_run(narrated, needs_solver):
    s, voice = narrated()
    first = voice.cue("one")
    s.play(voice, P.Sequential(P.Wait(1.2), P.FadeIn(P.Circle(), run_time=.2).at(first)),
           P.Wait((.2, .4)).until(first + .9),
           P.Sequential(P.Wait(3), P.Wait(.5, key="exit").at(voice.cue("two"))))
    with pytest.raises(DiagnosticError) as e:
        s.to_wire()
    said = str(e.value)
    assert e.value.code == "TIMING_CONFLICT"
    assert all(x in said for x in ("one", "two", "FadeIn", "1.2 s", "exit", "0.5 s", "run_time")), said
    assert "cycle" not in said and "interval 'hold'" not in said


def test_late_is_a_hard_limit_in_seconds_and_never_an_early_start(narrated, pld_ir):
    s, voice = narrated()
    first = voice.cue("one")
    s.play(voice, P.Sequential(P.Wait(1), P.Wait(.2).at(first, late=.999),
                               P.Wait(.1).at(first + 1.1, late=0)))
    with pytest.raises(DiagnosticError) as e:
        s.to_wire()
    assert "0.999" in str(e.value) and "0.1 s" in str(e.value)
    s, voice = narrated()
    item = P.Wait(.2, key="answer").at(voice.cue("one"), late=1)
    s.timeline = P.Parallel(voice, P.Sequential(P.Wait(1), item.copy()))
    with pytest.warns(UserWarning, match="answer"):
        r = pld_ir.build(s)
    assert r.returncode == 0 and ("answer", 10, 12) in pld_ir.spans()


def test_exact_cues_and_fitting_cues_build_identically(narrated, needs_solver):
    def built(**kwargs):
        s, voice = narrated()
        first = voice.cue("one")
        s.play(voice, P.Wait((.3, 1)).at(first + .2, **kwargs).until(first + 1, **kwargs))
        return s.to_wire()
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        assert built() == built(late=0) == built(late=2)


def test_late_word_cannot_reverse_a_read_between_plays(narrated, pld_ir):
    s, voice = narrated()
    a = P.Square(key="shape")
    s.add(a)
    first = voice.cue("one")
    x = a.animate(run_time=.3).shift(P.RIGHT).at(first + .2)
    y = a.animate(run_time=.2).move_to((2., 1., 0.)).at(first + .5)
    s.play(voice, P.Sequential(P.Wait(.6), x), y)
    got = a.get_center()
    np.testing.assert_allclose(got, (2, 1, 0), atol=1e-9)
    s.wait(.2)
    with pytest.warns(UserWarning, match="one"):
        actual = _middle(Evaluated(pld_ir.exe, s, pld_ir.tmp).points("shape", -1))
    np.testing.assert_allclose(actual, got, atol=1e-9)
    assert not Order(s._plays[0], s.core).before(x, y)  # the two words alone no longer prove it


def test_a_tolerance_is_a_number_of_seconds(narrated):
    _, voice = narrated()
    for pin in (P.Wait(1).at, P.Wait(1).until):
        for t in (-1, float("inf"), float("nan"), True):
            for point in (voice.cue("one"), 1, P.Wait(1).end):
                with pytest.raises((TypeError, ValueError), match="late"):
                    pin(point, late=t)


def test_a_short_window_that_can_shift_is_not_a_reported_conflict(narrated, needs_solver):
    s, voice = narrated()
    first = voice.cue("one")
    s.play(voice, P.Wait((.3, 1), key="can_shift").at(first).until(first + 1.3),
           P.Sequential(P.Wait(1), P.Wait(.2, key="cannot").at(first)))
    with pytest.raises(DiagnosticError) as e:
        s.to_wire()
    assert "cannot" in str(e.value) and "can_shift" not in str(e.value)


def test_a_fractional_frame_late_suggestion_actually_fits(narrated, needs_solver):
    s, voice = narrated(fps=30)
    s.play(voice, P.Sequential(P.Wait(1), P.Wait(.2).at(voice.cue("one") + 2/3, late=0)))
    with pytest.raises(DiagnosticError) as e:
        s.to_wire()
    assert float(re.search(r"late=([0-9.]+)", str(e.value)).group(1)) >= 1/3


def test_a_following_word_still_proves_an_on_time_handoff(narrated, pld_ir):
    s, voice = narrated()
    a = P.Square(key="shape")
    s.add(a)
    word = voice.cue("one") + .5
    x = a.animate(run_time=.3).shift(P.RIGHT)
    y = a.animate(run_time=.2).shift(P.UP).at(word)
    s.play(voice, P.Sequential(P.Hold(), x, P.Wait(.2).at(word)), y)
    got = a.get_center()
    np.testing.assert_allclose(got, (1, 1, 0), atol=1e-9)
    s.wait(.2)
    actual = _middle(Evaluated(pld_ir.exe, s, pld_ir.tmp).points("shape", -1))
    np.testing.assert_allclose(actual, got, atol=1e-9)


def test_a_word_before_the_scene_names_the_boundary_not_an_unrelated_duration(narrated, pld_ir):
    s, voice = narrated()
    s.play(voice, P.Parallel(P.FadeIn(P.Circle()), P.Create(P.Square())).at(voice.cue("one") - .3))
    with pytest.warns(UserWarning, match="0.3 s") as messages:
        r = pld_ir.build(s)
    assert r.returncode == 0, r.stderr
    said = str(messages[0].message)
    assert "FadeIn" in said and "Create" in said and "start" in said and "run_time" not in said, said


def test_playing_the_voice_first_explains_how_to_play_beside_it(narrated, needs_solver):
    s, voice = narrated()
    s.play(voice)
    s.play(P.FadeIn(P.Circle()).at(voice.cue("one")))
    with pytest.raises(DiagnosticError, match=r"scene.play\(.*FadeIn") as e:
        s.to_wire()
    assert "Shorten" not in str(e.value)
