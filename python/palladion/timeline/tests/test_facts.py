"""What the script reads of the film at a line (a z_index, whether something shows, is on the stage or in the
foreground) is what the film has there, whatever the order the play lists its actions in; and what a line does to
an object that an earlier one changed reaches all that draws it."""

import numpy as np
import pytest

import palladion as P
from palladion import DOWN, LEFT, RIGHT, UP, Do, FadeIn, FadeOut, Parallel, ReplacementTransform, Sequential, Wait
from palladion.animation.tests.golden import Evaluated, look, paint_key
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401


def sq(key, side=1, **kw):
    return P.Square(side, key=key, fill_opacity=1, **kw)


@pytest.fixture
def film(pld_ir, tmp_path):
    return lambda s: Evaluated(pld_ir.exe, s, tmp_path)


def shown(ev, f=-1) -> str:
    """The keys of what is drawn at a frame, from the back to the front."""
    f %= len(ev.frames)
    return "".join(sorted((k for k in ev.drawn(f) if k), key=lambda k: paint_key(ev.node(k, f))))


def boxes(ev, f=-1) -> list:
    return sorted(np.round(np.asarray(b, float), 2).tolist() for b, _ in look(ev, f % len(ev.frames)))


def scene(*mobjects):
    s = P.Scene(fps=10)
    s.add(*mobjects)
    s.wait(.1)
    return s


# -- a play lists its actions in any order ------------------------------------------------------------
def test_a_z_index_reads_as_the_last_in_time_left_it(film):
    x, y = sq("x"), sq("y")
    y.set_z_index(3)
    s = scene(x, y)
    s.play(Parallel(Do(x.set_z_index, 3).at(1), Do(x.set_z_index, 1).at(.5), Wait(1.5)))
    assert x.z_index == 3
    x.set_z_index(x.z_index + 1)
    s.wait(.1)
    assert shown(film(s)) == "yx"


def test_visible_reads_as_the_last_in_time_left_it(film):
    x = sq("x")
    s = scene(x)
    s.play(Parallel(Do(x.set, visible=True).at(1), Do(x.set, visible=False).at(.5), Wait(1.5)))
    assert x.visible is True
    s.wait(.1)
    assert shown(film(s)) == "x"


def test_the_foreground_reads_as_the_last_in_time_left_it(film):
    a, b = sq("a"), sq("b")
    s = scene(a, b)
    s.play(Parallel(Do(s.add_foreground_mobject, a).at(1), Do(s.remove_foreground_mobject, a).at(.5), Wait(1.5)))
    assert s.foreground_mobjects == [a]
    assert shown(film(s)) == "ba"


def test_two_changes_that_nothing_puts_in_order_are_not_known():
    x, y, c = sq("x"), sq("y"), sq("c")
    g = P.VGroup(y)
    s = scene(x, g)
    s.play(Parallel(Sequential(Wait((.1, 2)), Do(x.set_z_index, 2), Do(s.add_foreground_mobject, x), FadeOut(g)),
                    Sequential(Wait((.1, 2)), Do(x.set_z_index, 1), Do(s.remove_foreground_mobject, x), FadeIn(g))))
    for read, what in ((lambda: x.z_index, "z_index"), (lambda: s.foreground_mobjects, "foreground"), (x.copy, "z_index"),
                       (lambda: g.add(c), "stage")):
        with pytest.raises(DiagnosticError, match=what) as e:
            read()
        assert e.value.code == "PLAY_READ_UNKNOWN" and "Sequential" in str(e.value)
    x.set_z_index(3)
    assert x.z_index == x.copy().z_index == 3


@pytest.mark.parametrize("back", [True, False])
def test_a_group_is_on_the_stage_as_the_last_in_time_left_it(back, film):
    a, c = sq("a"), sq("c", .5)
    g = P.VGroup(a)
    s = scene(g) if back else scene(P.Dot())
    first, last = (FadeOut, FadeIn) if back else (FadeIn, FadeOut)
    s.play(last(g, run_time=.2).at(.6), first(g, run_time=.2).at(.1))
    g.add(c)
    s.wait(.2)
    assert shown(film(s)) == ("ac" if back else "")


@pytest.fixture
def spoken(tmp_path):
    def made(words, *mobjects):
        from palladion_materializer.blobstore import BlobStore

        s = P.Scene(fps=10)
        s.rehearse, s.blob_store = True, BlobStore(tmp_path / "blobs")
        s.add(*mobjects)
        return s, s.narrate("v", words)

    return made


def test_spoken_words_order_what_a_line_reads(film, spoken):
    x, g, c = sq("x"), P.VGroup(sq("a")), sq("c", .5)
    s, v = spoken("first red it goes and comes back again and later green", x, g)
    s.play(v, Do(x.set_z_index, 2).at(v.cue("green")), Do(x.set_z_index, -1).at(v.cue("red")),
           FadeIn(g, run_time=.2).at(v.cue("back")), FadeOut(g, run_time=.2).at(v.cue("goes")))
    assert x.z_index == 2
    g.add(c)
    s.wait(.2)
    assert shown(film(s)) == "acx"


# -- on the stage ----------------------------------------------------------------------------------
@pytest.mark.parametrize("follow", ["always", "value"])
@pytest.mark.parametrize("edit", ["add", "remove"])
def test_what_follows_something_from_a_line_on_is_still_on_the_stage(follow, edit, film):
    a, b, c, y, v = sq("a"), sq("b"), sq("c", .5), sq("y").shift(3 * RIGHT), P.ValueTracker(0)
    g = P.VGroup(a, b)
    s = scene(g, y, v)
    g.always.next_to(y, UP) if follow == "always" else g.shift((v.get_value(), 0, 0))
    s.wait(.1)
    g.add(c) if edit == "add" else g.remove(b)
    s.wait(.1)
    assert "".join(sorted(shown(film(s)))) == ("abcy" if edit == "add" else "ay")


def test_a_group_whose_members_have_all_left_is_not_on_the_stage(film):
    a, b, c = sq("a"), sq("b"), sq("c", .5)
    g = P.VGroup(a, b)
    s = scene(g)
    s.play(FadeOut(a), FadeOut(b), run_time=.2)
    g.add(c)
    s.wait(.2)
    s.play(FadeIn(g), run_time=.2)
    ev = film(s)
    assert (shown(ev, 4), shown(ev)) == ("", "abc")


def test_a_member_that_has_left_leaves_the_rest_of_its_group_there(film):
    a, b, c = sq("a"), sq("b"), sq("c", .5)
    g = P.VGroup(a, b)
    s = scene(g)
    s.play(FadeOut(a), run_time=.2)
    g.add(c)
    s.wait(.2)
    assert shown(film(s)) == "bc"


# -- what comes in another's place ---------------------------------------------------------------------
@pytest.mark.parametrize("swap", [
    lambda s, a, b: s.play(ReplacementTransform(a, b, run_time=.2)), lambda s, a, b: s.replace(a, b),
    lambda s, a, b: s.play(P.FadeTransform(a, b, run_time=.2)),
    lambda s, a, b: s.play(P.TransformMatchingShapes(P.VGroup(a), P.VGroup(b), run_time=.2))])
def test_what_takes_a_place_reads_the_z_index_it_has_there(swap, film):
    a, b, c = sq("a"), sq("b"), sq("c")
    a.set_z_index(3)
    c.set_z_index(2)
    s = scene(a, c)
    swap(s, a, b)
    assert b.z_index == 3
    s.wait(.1)
    b.set_z_index(b.z_index + 1)
    s.wait(.1)
    ev = film(s)
    assert (shown(ev, -2), shown(ev)) == ("cb", "cb")


def test_a_later_z_index_changes_nothing_before_it(film):
    a, b, c = sq("a"), sq("b"), sq("c")
    a.set_z_index(2)
    s = scene(a, c)
    s.play(ReplacementTransform(a, b, run_time=.2))
    s.wait(.2)
    b.set_z_index(-1)
    s.wait(.2)
    ev = film(s)
    assert [shown(ev, f) for f in (3, 4, 5, 6)] == ["cb", "cb", "bc", "bc"]


@pytest.mark.parametrize("change", ["transform", "become", "do"])
def test_an_object_drawn_anew_keeps_its_z_index_and_whether_it_shows(change, film):
    x, y, c = sq("x"), P.Circle(.5, fill_opacity=1), sq("c")
    x.set_z_index(2)
    c.set_z_index(1)
    s = scene(x, c)
    if change == "transform":
        s.play(P.Transform(x, y, run_time=.1))
    elif change == "become":
        x.visible = False
        x.become(y)
        assert x.visible is False
        x.visible = True
    else:
        s.play(Sequential(Do(x.become, y), Do(x.set_z_index, 3)))
        assert x.z_index == 3
        return
    assert x.z_index == 2
    x.set_z_index(x.z_index)
    s.wait(.1)
    ev = film(s)
    assert paint_key(ev.node("c", len(ev.frames) - 1)) < max(paint_key(n) for n in ev.frames[-1].values() if n["visible"])


def test_a_groups_own_z_index_is_kept_when_its_members_change():
    g = P.VGroup(sq("a"), sq("b"))
    s = scene(g)
    g.set_z_index(2)
    g.add(sq("c"))
    assert g.z_index == 2 and s.foreground_mobjects == []


# -- lines of one moment ------------------------------------------------------------------------------
@pytest.mark.parametrize("pause", [False, True])
def test_what_leaves_after_a_move_of_the_same_moment_comes_back_as_it_lay(pause, film):
    a, b = sq("a"), sq("b")
    s = scene(a, b)
    s.bring_to_back(b)
    if pause:
        s.wait(.1)
    s.remove(a)
    s.wait(.1)
    s.add(a)
    s.wait(.1)
    assert shown(film(s)) == "ba"


def test_what_is_cleared_after_a_move_of_the_same_moment_comes_back_as_it_lay(film):
    a, b = sq("a"), sq("b")
    s = scene(a, b)
    s.bring_to_front(a)
    s.clear()
    s.wait(.1)
    s.add(a)
    s.add(b)
    s.wait(.1)
    assert shown(film(s)) == "ba"


# -- what draws an object is all of it ------------------------------------------------------------------
@pytest.mark.parametrize("edit", [lambda s, x: x.shift(UP), lambda s, x: x.rotate(1), lambda s, x: x.scale(2),
                                  lambda s, x: s.play(x.animate(run_time=.1).shift(UP)), lambda s, x: s.remove(x)])
@pytest.mark.parametrize("first", ["tip", "transform", "function"])
def test_an_object_drawn_anew_that_gains_a_member_moves_whole(first, edit, film):
    films = []
    for late in (True, False):
        x = P.Line(LEFT, RIGHT) if first == "tip" else sq("x") if late or first == "function" else P.Circle(.4)
        s = scene(x) if late else P.Scene(fps=10)
        if not late:
            s.add(x)
        if first == "tip":
            x.add_tip()
        elif first == "transform":
            if late:
                s.play(P.Transform(x, P.Circle(.4), run_time=.1))
            x.add(P.Dot(radius=.1))
        else:
            x.apply_function(lambda p: p * np.array([1, 2, 1])).add(P.Dot(radius=.1))
        edit(s, x)
        s.wait(.1)
        films.append(boxes(film(s)))
    np.testing.assert_allclose(films[0], films[1], atol=.011)


def test_the_tip_a_line_gives_an_arrow_is_read_as_its_tip():
    reads = []
    for late in (True, False):
        x = P.Line(LEFT, RIGHT)
        s = P.Scene(fps=10)
        s.add(x)
        if late:
            s.wait(.1)
        x.add_tip()
        reads.append([*x.get_end(), *x.get_start(), *x.get_center(), x.get_length(), x.tip.get_x()])
    np.testing.assert_allclose(reads[0], reads[1], atol=1e-6)


@pytest.mark.parametrize("paint", ["match_style", "match_color", "set_color_by_gradient"])
@pytest.mark.parametrize("kind", ["arrow", "group", "with a member"])
def test_what_a_line_paints_with_its_members_reads_and_is_edited_after(paint, kind, film):
    looks = []
    for late in (True, False):
        x = {"arrow": lambda: P.Arrow(LEFT, RIGHT), "group": lambda: P.VGroup(sq("a"), P.Circle(.3)),
             "with a member": lambda: sq("a").add(P.Circle(.2))}[kind]()
        y = P.Square(color=P.GREEN, fill_opacity=.5)
        s = P.Scene(fps=10)
        s.add(x)
        if late:
            s.wait(.1)
        getattr(x, paint)(*([P.RED, P.BLUE] if "gradient" in paint else [y]))
        colour = str(x.get_color())
        x.scale(1.5).shift(UP)
        s.wait(.1)
        looks.append((colour, sorted((np.round(b, 2).tolist(), np.round(c, 3).tolist() if c else []) for b, c in look(film(s), 0 if not late else 1))))
    assert looks[0][0] == looks[1][0]
    for (b, c), (b2, c2) in zip(looks[0][1], looks[1][1], strict=True):
        np.testing.assert_allclose(b, b2, atol=.021)
        if c and c2:
            np.testing.assert_allclose(c, c2, atol=2e-3)


# -- what a `Do` works out ---------------------------------------------------------------------------
def moved(x, y):
    return x.animate(run_time=.2).shift(2 * RIGHT)


STALE = {
    "a function of what moved": (moved, lambda x, y, n: Do(x.apply_function, lambda p: p * np.array([1, 2, 1]))),
    "become what moved": (lambda x, y: y.animate(run_time=.2).shift(3 * UP), lambda x, y, n: Do(x.become, y)),
    "become, about a centre that moved": (moved, lambda x, y, n: Do(x.become, y, match_center=True)),
    "the place beside another, after a turn": (lambda x, y: x.animate(run_time=.2).rotate(.5), lambda x, y, n: Do(x.always.next_to, y, UP)),
    "the style of what was painted": (lambda x, y: y.animate(run_time=.2).set_color(P.GREEN), lambda x, y, n: Do(x.match_style, y)),
}


@pytest.mark.parametrize("form", ["play", "timeline"])
@pytest.mark.parametrize("case", STALE)
def test_do_of_what_the_play_changes_before_it_is_right_or_refused(case, form, film):
    before, do = STALE[case]
    finals = []
    for apart in (False, True):
        x, y, n = sq("x"), sq("y", .5, color=P.RED), None
        s = P.Scene(fps=10)
        s.add(x, y)
        if apart:
            s.play(before(x, y))
            s.play(do(x, y, n))
            s.wait(.1)
        else:
            try:
                play = Sequential(before(x, y), do(x, y, n), Wait(.1))
                if form == "play":
                    s.play(play)
                else:
                    s.timeline = play
                ev = film(s)
            except DiagnosticError as e:
                assert e.code == "MANIM_FORM_UNSUPPORTED" and "a line of its own" in str(e)
                return
        ev = film(s)
        finals.append([(np.round(b, 2).tolist(), np.round(c, 3).tolist() if c else []) for b, c in look(ev, len(ev.frames) - 1)])
    assert sorted(finals[0]) == sorted(finals[1])


@needs_daemon
@pytest.mark.usefixtures("measured")
def test_a_number_counted_twice_in_a_play_is_refused_and_twice_at_a_line_is_two():
    n = P.Integer(1)
    s = scene(n)
    s.play(Sequential(Do(n.increment_value, 1), Wait(.1), Do(n.increment_value, 1), Wait(.1)))
    with pytest.raises(DiagnosticError, match="a line of its own"):
        s.to_wire()
    n = P.Integer(1)
    s = scene(n)
    n.increment_value(1)
    n.increment_value(1)
    assert s._script.shown(n) == 3


# -- small ------------------------------------------------------------------------------------------
def test_a_label_is_put_at_a_braces_tip_after_a_play(film):
    places = []
    for late in (True, False):
        line, label = P.Line(LEFT, RIGHT), P.Dot(key="d")
        brace = P.Brace(line, DOWN)
        s = P.Scene(fps=10)
        s.add(line, brace, label)
        if late:
            s.wait(.1)
        brace.put_at_tip(label)
        s.wait(.1)
        places.append(film(s).points("d", 1 if late else 0))
    np.testing.assert_allclose(places[0], places[1], atol=1e-6)


# -- gradients ----------------------------------------------------------------------------------------
@pytest.mark.parametrize("edit", [lambda x, v: x.rotate(.4).stretch(2, 0), lambda x, v: x.rotate(v), lambda x, v: x.scale(1 + v),
                                  lambda x, v: x.apply_function(lambda p: p * np.array([1, 2, 1]))])
def test_what_has_a_gradient_is_turned_and_stretched_at_a_line(edit, film):
    films = []
    for late in (True, False):
        x, k = P.Square(1, fill_opacity=1, fill_color=P.LinearGradient(P.RED, P.BLUE)), P.ValueTracker(.3)
        s = P.Scene(fps=10)
        s.add(x, k)
        if late:
            s.wait(.1)
        edit(x, k.get_value())
        s.wait(.1)
        films.append(boxes(film(s), 1 if late else 0))
    np.testing.assert_allclose(films[0], films[1], atol=1e-6)


# -- layouts ------------------------------------------------------------------------------------------
@needs_daemon
@pytest.mark.usefixtures("measured")
@pytest.mark.parametrize("shown", ["before the film", "by a play", "and gone", "never"])
@pytest.mark.parametrize("layout", [lambda *m: P.Flex(*m, gap=.5), lambda *m: P.Grid(*m, columns=3, column_gap=.5)])
def test_what_the_film_has_shown_joins_a_layout_as_a_copy(layout, shown, pld_ir, tmp_path):
    x, q = sq("x").shift(3 * LEFT), sq("q")
    row = layout(q)
    s = scene(row, x) if shown in ("before the film", "and gone") else scene(row)
    if shown == "by a play":
        s.play(FadeIn(x), run_time=.2)
    elif shown == "and gone":
        s.remove(x)
    s.wait(.2)
    if shown != "never":
        with pytest.raises(DiagnosticError, match="joins.*at a place of its own"):
            row.add(x)
        return
    row.add(x)
    s.wait(.2)
    at = 3
    ev = _run(s, tmp_path, pld_ir.exe)
    assert not ev.visible("x", at - 1) and ev.visible("x", at)
    assert ev.points("q", at - 1)[:, 0].mean() > ev.points("q", at)[:, 0].mean() + .4 and ev.points("x", at)[:, 0].mean() > .4


@needs_daemon
@pytest.mark.usefixtures("measured")
@pytest.mark.parametrize("fly", [False, True])
def test_a_copy_takes_its_place_in_a_layout_as_the_refusal_says(fly, pld_ir, tmp_path):
    x, q = sq("x").shift(3 * LEFT), sq("q")
    row = P.Flex(q, gap=.5)
    s = scene(row, x)
    y = x.copy()
    y.node.key = "y"
    if fly:
        s.play(row.animate(run_time=.2).add(y), ReplacementTransform(x, y, run_time=.2))
    else:
        row.add(y)
        s.replace(x, y)
    s.wait(.2)
    ev = _run(s, tmp_path, pld_ir.exe)
    assert abs(ev.points("x", 0)[:, 0].mean() + 3) < 1e-3 and ev.visible("x", 0)
    last = len(ev.frames) - 1
    assert not ev.visible("x", last) and ev.visible("y", last) and ev.points("y", last)[:, 0].mean() > .6
