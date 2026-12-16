"""`ChangingDecimal`, `ChangeDecimalToValue` and `.animate.set_value` (C3 V6 M2 part 2):
each is a change of the number's value tracker, its one key; a constant subject becomes
a following number at the author's line, also after the timeline took it; what would
change what shows before the animation starts is refused by name."""

from __future__ import annotations

import math

import pytest

from palladion import Circle, FadeIn, Indicate, Wait
from palladion.expr import Op, sin
from palladion.mobject import VGroup
from palladion.tex import ChangeDecimalToValue, ChangingDecimal, DecimalNumber, Integer
from palladion.timeline import Scene, Sequential
from palladion.timeline.tests.wiremodel import Model
from palladion.theme.constants import RIGHT, UP



def tracker_tracks(wire: bytes) -> list:
    """`(node, base)` of each Tracker node with a track in `wire`: the writes of values."""
    m = Model(wire)
    return [(n, m.base.get((n, prop))) for (n, prop) in m.tracks if m.types[n] == "Tracker"]


def test_change_decimal_to_value_writes_the_value_tracker(fake) -> None:
    d = DecimalNumber(1.0)
    s = Scene(fps=30)
    s.timeline = Sequential(ChangeDecimalToValue(d, 50.5), Wait(0.5))
    v = d.value_tracker
    assert v is not None and v.node.base("value")[0] == 1.0  # it shows the same value until it starts
    wire = s.to_wire()
    written = tracker_tracks(wire)
    assert [b for _, b in written] == [(1.0, 0.0)]  # the one write is the value tracker's, the one key
    got = d.get_value()
    assert got.op == Op.Read and got.owner.node is v.node and got.owner.component == 0
    m = Model(wire)
    assert not any(m.types[n] != "Tracker" for n, _ in m.tracks)  # the slots only follow it


def test_changing_decimal_traces_its_function(fake) -> None:
    d = Integer(0)
    s = Scene(fps=30)
    s.timeline = Sequential(ChangingDecimal(d, lambda a: 100 * sin(a * math.pi / 2)), Wait(0.5))
    assert [b for _, b in tracker_tracks(s.to_wire())] == [(0.0, 0.0)]


def test_a_function_that_cannot_be_traced_is_refused_at_the_line(fake) -> None:
    d = DecimalNumber(0)
    with pytest.raises(TypeError, match="traced") as e:
        ChangingDecimal(d, lambda a: math.sin(a))
    assert str(e.value).startswith(__file__)
    assert d.value_tracker is None  # nothing changed


def test_subjects_that_are_not_numbers_raise_as_manims(fake) -> None:
    with pytest.raises(TypeError, match="can only take in a DecimalNumber"):
        ChangingDecimal(Circle(), lambda a: a)
    with pytest.raises(AttributeError, match="no attribute 'number'"):
        ChangeDecimalToValue(Circle(), 5)


def test_converted_after_the_timeline_took_it(fake) -> None:
    """`seq.add(FadeIn(d))` takes the number; the change made after it still builds, the
    number showing its value until the change starts."""
    d = DecimalNumber(3.0).shift(UP)
    s = Scene(fps=30)
    seq = Sequential()
    seq.add(FadeIn(d))
    seq.add(ChangeDecimalToValue(d, 12345.678))
    s.timeline = seq
    s.to_wire()
    assert d._follow.fmt.int_slots == 6 and d.value_tracker.node.base("value")[0] == 3.0


def test_widened_to_the_target(fake) -> None:
    d = DecimalNumber(0.0)
    s = Scene(fps=30)
    s.timeline = Sequential(ChangeDecimalToValue(d, 123456789.5), ChangeDecimalToValue(d, -5.0))
    assert d._follow.fmt.int_slots == 9 and d._follow.fmt.negatives
    s.to_wire()


def test_animate_set_value_names_the_animation(fake) -> None:
    d = DecimalNumber(2.0)
    for view in (d.animate, d.live):
        with pytest.raises(NotImplementedError, match="ChangeDecimalToValue"):
            view.set_value(7.5)
    assert d.value_tracker is None


def slot_tracks(wire: bytes) -> list:
    """`(type, property)` of every track on a glyph node (a child of the number's node)."""
    m = Model(wire)
    return [(m.types[n], prop) for n, prop in m.tracks if m.parents[n] >= 0 and m.types[m.parents[n]] == "Integer"]


@pytest.mark.parametrize("wrap", ["group", "beside Indicate", "lagged"])
def test_slots_keep_following_inside_any_group(fake, wrap) -> None:
    """No suspension holds a slot's Choice or Translation while the value changes: they
    are how the number shows its value, not an updater (the review's first finding)."""
    import palladion
    from palladion.timeline import AnimationGroup, LaggedStart

    d = Integer(1)
    s = Scene(fps=30)
    s.add(d)
    change = ChangeDecimalToValue(d, 5)
    s.timeline = Sequential({"group": lambda: AnimationGroup(change),
                             "beside Indicate": lambda: AnimationGroup(change, palladion.Indicate(d)),
                             "lagged": lambda: LaggedStart(change, Wait(0.2))}[wrap]())
    held = [t for t in slot_tracks(s.to_wire()) if t[1] in (30, 0)]  # Choice, Translation
    assert not held, held


def test_a_number_that_follows_an_expression_refuses_a_change(fake) -> None:
    from palladion.expr import time

    d = Integer(time())
    with pytest.raises(NotImplementedError, match="follows an expression"):
        ChangeDecimalToValue(d, 5)
    with pytest.raises(NotImplementedError, match="follows an expression"):
        ChangingDecimal(d, lambda a: 5 * a)


def test_a_live_selection_is_refused_before_the_conversion(fake) -> None:
    from palladion.expr import time

    for convert in (lambda d: d.set_value(time()), lambda d: ChangeDecimalToValue(d, 7)):
        d = Integer(1)
        sel = d.select_tex("1")
        with pytest.raises(NotImplementedError, match="selects characters"):
            convert(d)
        assert d.value_tracker is None and len(sel) == 1


def test_the_value_tracker_is_taken_with_the_number(fake) -> None:
    from palladion.ir.diagnostics import DiagnosticError

    d = DecimalNumber(1.0)
    Sequential(ChangeDecimalToValue(d, 9))
    with pytest.raises((DiagnosticError, NotImplementedError)):
        d.value_tracker.set_value(4)
    e = DecimalNumber(1.0)
    ChangeDecimalToValue(e, 2.0)  # following, its tracker's base 1.0
    Sequential(e.value_tracker.animate.set_value(4))
    with pytest.raises(NotImplementedError, match="value tracker"):
        e.set_value(123456789)
    assert e._follow.fmt.int_slots == 6


def test_a_copy_or_a_pickle_of_a_constant_still_converts(fake) -> None:
    import pickle

    ChangeDecimalToValue(Integer(3).copy(), 7)
    ChangeDecimalToValue(pickle.loads(pickle.dumps(Integer(3))), 7)


def test_a_glyph_painted_alone_is_refused(fake) -> None:
    d = Integer(1)
    d[0].set_color("#ff0000")
    with pytest.raises(NotImplementedError, match="painted apart"):
        ChangeDecimalToValue(d, 7)


def test_whole_number_paint_after_a_change_builds(fake) -> None:
    d = Integer(1)
    s = Scene(fps=30)
    s.add(d)
    s.timeline = Sequential(ChangeDecimalToValue(d, 2), d.animate.set_color("#ff0000"))
    s.to_wire()


def test_a_reveal_at_a_value_showing_the_same_slots_builds(fake) -> None:
    import palladion

    d = Integer(1)
    s = Scene(fps=30)
    s.timeline = Sequential(ChangeDecimalToValue(d, 2), palladion.FadeOut(d), palladion.Write(d))
    s.to_wire()


def test_the_function_is_traced_once(fake) -> None:
    calls = []

    def f(a):
        calls.append(a)
        return 5 * a

    d = Integer(0)
    s = Scene(fps=30)
    s.timeline = Sequential(ChangingDecimal(d, f))
    s.to_wire()
    assert len(calls) == 1


def test_constant_expression_ends_widen_and_nonfinite_ends_are_refused(fake) -> None:
    from palladion.expr import const

    d = Integer(2)
    ChangeDecimalToValue(d, const(12345678.0))
    assert d._follow.fmt.int_slots == 8
    e = Integer(2)
    ChangingDecimal(e, lambda a: const(1e7) * a)
    assert e._follow.fmt.int_slots == 8
    with pytest.raises(ValueError, match="finite"):
        ChangeDecimalToValue(Integer(1), float("nan"))


def test_a_glyph_named_before_is_refused_at_the_hand_over(fake) -> None:
    d = DecimalNumber(3.25)
    s = Scene(fps=30)
    seq = Sequential()
    seq.add(Indicate(d[0]))
    seq.add(ChangeDecimalToValue(d, 4))
    s.timeline = seq
    with pytest.raises(ValueError, match="replaced"):
        s.to_wire()


@pytest.mark.parametrize("edit,match", [
    (lambda d: d[1].shift(RIGHT), "moved, turned or scaled on its own"),
    (lambda d: (d[0].set_color("#ff0000"), d[1].set_color("#ff0000"), d[2].set_color("#ff0000"),
                d[3].set_color("#ff0000")), "painted apart"),
    (lambda d: d.add(Circle()), "drops what was added"),
], ids=["moved", "painted", "added"])
def test_what_would_show_before_the_change_is_refused(fake, edit, match) -> None:
    d = DecimalNumber(3.25)
    edit(d)
    with pytest.raises(NotImplementedError, match=match):
        ChangeDecimalToValue(d, 4)


def test_whole_number_paint_carries(fake) -> None:
    d = DecimalNumber(3.25).set_color("#ff0000")
    ChangeDecimalToValue(d, 4)
    assert all(g.node.stated_properties().get("fill_color") == d._glyphs[0].node.stated_properties()["fill_color"]
               for g in d._glyphs)
    assert repr(d._glyphs[0].node.stated_properties()["fill_color"]) == repr(
        DecimalNumber(1.0).set_color("#ff0000")._glyphs[0].node.stated_properties()["fill_color"])


def test_set_value_after_the_timeline_took_it_is_refused(fake) -> None:
    d = DecimalNumber(1.0)
    Sequential(FadeIn(d))
    with pytest.raises(NotImplementedError, match="ChangeDecimalToValue") as e:
        d.set_value(2.0)
    assert "animate.set_value" not in str(e.value)  # refused on a number: never the advice


@pytest.mark.parametrize("before", ["FadeIn", "Write", "Create", "Indicate"])
def test_the_whole_number_animated_before_its_change(fake, before) -> None:
    """An animation of the whole number before its value changes acts on its slots, as
    they show the start value: a per-glyph reveal staggers over the shown ones."""
    import palladion

    d = DecimalNumber(3.25)
    s = Scene(fps=30)
    if before == "Indicate":
        s.add(d)
    seq = Sequential()
    seq.add(getattr(palladion, before)(d))
    seq.add(ChangeDecimalToValue(d, 1234.5))
    s.timeline = seq
    s.to_wire()
    assert sum(1 for g in d._glyphs if g._has_own_points()) == 4  # "3.25"


def test_a_per_glyph_reveal_after_a_change_is_refused(fake) -> None:
    import palladion

    d = DecimalNumber(3.25)
    s = Scene(fps=30)
    s.timeline = Sequential(ChangeDecimalToValue(d, 1234.5), palladion.FadeOut(d), palladion.Write(d))
    with pytest.raises(NotImplementedError, match=r"Write animates the glyphs of <DecimalNumber>.*, and ChangeDecimalToValue at .*:\d+ may change"):
        s.to_wire()
    e = DecimalNumber(3.25)  # back at the base value when it plays: built
    s = Scene(fps=30)
    s.timeline = Sequential(ChangeDecimalToValue(e, 1234.5), ChangeDecimalToValue(e, 3.25), palladion.FadeOut(e),
                            palladion.Write(e))
    s.to_wire()


def test_a_reveal_of_a_number_following_an_expression_is_refused(fake) -> None:
    import palladion
    from palladion.expr import time

    d = DecimalNumber(time())
    s = Scene(fps=30)
    s.timeline = Sequential(palladion.Write(d))
    with pytest.raises(NotImplementedError, match="per-glyph reveal"):
        s.to_wire()


def _suspended(m, *items):
    """`items` with `m`'s updating suspended around them: a Variable's number follows its
    tracker, and Manim's Write draws it from an outline whose copy of that follow restyles
    its digits (`animation/copies.py`), refused by name (FOLLOW_ON_PLAY_COPY) unless so."""
    from palladion import ResumeUpdating, SuspendUpdating

    return (SuspendUpdating(m), *items, ResumeUpdating(m))


def test_a_write_of_a_following_number_is_refused_on_its_copies(fake) -> None:
    import palladion
    from palladion.ir.diagnostics import DiagnosticError
    from palladion.tex import Variable

    v = Variable(1, "x")
    s = Scene(fps=30)
    s.timeline = Sequential(palladion.Write(v))
    with pytest.raises(DiagnosticError) as got:
        s.to_wire()
    text = str(got.value)
    assert got.value.code == "FOLLOW_ON_PLAY_COPY" and "outline" in text
    assert "Manim's own frame draws the outline at width 0, and the remedy's at its stroke width" in text
    # the remedy as the text words it, around the play, on the number it names as carrying the follow
    s.timeline = Sequential(*_suspended(v.value, palladion.Write(v)))
    s.to_wire()


def test_a_reveal_after_any_write_of_the_value_tracker_is_refused(fake) -> None:
    """The compile's fixed call (`Compiler._check_following`) refuses a per-glyph reveal
    that a write of the value tracker may precede, whatever writes it: here the tracker's
    own `.animate` (no animation of the number's own to check it), and the same write in a
    group beside the reveal. Fails if the call is dropped."""
    import palladion
    from palladion.tex import Variable

    v = Variable(1, "x")
    s = Scene(fps=30)
    s.timeline = Sequential(v.tracker.animate.set_value(200), palladion.FadeOut(v),
                            *_suspended(v, palladion.Write(v)))
    with pytest.raises(NotImplementedError, match=r"test_changing.py:\d+: Write animates the glyphs of <DecimalNumber>.*, "
                                                  r"and ValueTracker.animate at .*test_changing.py:\d+ may change its value"
                                                  r".*Reveal the number first"):
        s.to_wire()
    w = Variable(3.25, "y")
    s = Scene(fps=30)
    s.timeline = Sequential(*_suspended(w, palladion.AnimationGroup(w.tracker.animate.set_value(1234.5),
                                                                     palladion.Write(w))))
    with pytest.raises(NotImplementedError, match="Write animates the glyphs of <DecimalNumber>"):
        s.to_wire()


def test_a_reveal_before_every_write_of_the_value_tracker_builds(fake) -> None:
    import palladion
    from palladion.tex import Variable

    v = Variable(1, "x")
    s = Scene(fps=30)
    s.timeline = Sequential(*_suspended(v, palladion.Write(v)), v.tracker.animate.set_value(200),
                            *_suspended(v, palladion.Unwrite(v)))
    with pytest.raises(NotImplementedError, match="Unwrite animates the glyphs"):  # the Unwrite plays at 200
        s.to_wire()
    w = Variable(1, "x")
    s = Scene(fps=30)
    s.timeline = Sequential(*_suspended(w, palladion.Write(w)), w.tracker.animate.set_value(200),
                            palladion.FadeOut(w))
    s.to_wire()


@pytest.mark.parametrize("make", ["lagged", "index"])
def test_a_slot_animated_apart_from_its_number_is_refused(fake, make) -> None:
    """A following number's members are its slots, not Manim's characters: an index or a
    lag over them is refused at the animation's line."""
    import palladion

    d = DecimalNumber(3.25)
    change = ChangeDecimalToValue(d, 1234.5)
    alone = (palladion.LaggedStartMap(FadeIn, d, lambda m: (m,)) if make == "lagged" else FadeIn(d[0]))
    s = Scene(fps=30)
    s.timeline = Sequential(alone, change)
    with pytest.raises(NotImplementedError, match=r"test_changing.py:\d+: FadeIn animates <_SlotGlyph .*> apart from "
                                                  "the number"):
        s.to_wire()


def test_a_constant_numbers_glyph_and_a_variables_label_still_animate_alone(fake) -> None:
    """The slot refusal is a following number's alone: a constant number's `d[i]` is still
    Manim's i-th character, and a Variable is still its label and its number, so
    `var[0]` is the label; only a slot inside `var[1]` is refused."""
    import palladion
    from palladion.tex import Variable

    d = DecimalNumber(3.25)
    s = Scene(fps=30)
    s.add(d)
    s.timeline = Sequential(FadeIn(d[0]), palladion.LaggedStartMap(FadeIn, d, lambda m: (m,)))
    s.to_wire()
    assert len(d.submobjects) == 4  # "3.25"

    v = Variable(1, "x")
    assert v[0] is v.label and v[1] is v.value
    s = Scene(fps=30)
    s.timeline = Sequential(FadeIn(v[0]), v.tracker.animate.set_value(2))
    s.to_wire()
    w = Variable(1, "x")
    s = Scene(fps=30)
    s.timeline = Sequential(FadeIn(w[1][0]), w.tracker.animate.set_value(2))
    with pytest.raises(NotImplementedError, match="FadeIn animates <_SlotGlyph .*> apart from the number"):
        s.to_wire()


# -- the bounded high read of 8fb32496b..b85f13bc5 (acf0f9d40909a87a9): one test per repro --

@pytest.mark.parametrize("make", ["shift", "write"])
def test_a_slot_alone_is_refused_whatever_it_writes(fake, make) -> None:
    """`d[0]` is the range mark's slot, hidden at the base value: a move of it would move
    the mark, and a Write of it writes nothing, yet each names a slot alone."""
    import palladion
    from palladion.theme.constants import RIGHT as R

    d = DecimalNumber(3.25)
    change = ChangeDecimalToValue(d, 2)
    alone = d[0].animate.shift(R) if make == "shift" else palladion.Write(d[0])
    s = Scene(fps=30)
    s.add(d)
    s.timeline = Sequential(alone, change)
    with pytest.raises(NotImplementedError, match="apart from the number"):
        s.to_wire()


@pytest.mark.parametrize("make", ["lagged fade", "fade_to"])
def test_a_walk_over_the_drawn_glyphs_after_a_change_is_refused(fake, make) -> None:
    """A lagged fade and a paint walk select the glyphs the base value shows: after a change
    to a value with more digits they would fade or colour only those."""
    import palladion

    d = DecimalNumber(3.25)
    s = Scene(fps=30)
    s.add(d)
    change = ChangeDecimalToValue(d, 123)  # the number takes its slots here; the walk is made of them
    walk = palladion.FadeOut(d, lag_ratio=0.5) if make == "lagged fade" else d.animate.fade_to("#ff0000", 1)
    s.timeline = Sequential(change, walk)
    with pytest.raises(NotImplementedError, match="only whole-number animations"):
        s.to_wire()


def test_a_paint_walk_before_a_change_is_refused_and_whole_paint_is_not(fake) -> None:
    """A paint left on the drawn glyphs alone is missing from the glyphs a later value shows."""
    import palladion

    d = DecimalNumber(3.25)
    s = Scene(fps=30)
    s.add(d)
    change = ChangeDecimalToValue(d, 123)
    walk = d.animate.fade_to("#ff0000", 1)
    s.timeline = Sequential(walk, change)
    with pytest.raises(NotImplementedError, match="only whole-number animations"):
        s.to_wire()
    e = DecimalNumber(3.25)
    s = Scene(fps=30)
    s.add(e)
    change = ChangeDecimalToValue(e, 123)
    s.timeline = Sequential(e.animate.set_color("#ff0000"), change, e.animate.set_opacity(0.5))
    s.to_wire()
    f = DecimalNumber(3.25)
    s = Scene(fps=30)
    s.add(f)
    s.timeline = Sequential(ChangeDecimalToValue(f, 123), palladion.FadeOut(f))  # whole: the number's opacity
    s.to_wire()


@pytest.mark.parametrize("through", ["number", "tracker"])
def test_a_live_base_set_after_the_change_was_made_is_refused(fake, through) -> None:
    from palladion.expr import time

    d = DecimalNumber(1.0)
    c = ChangeDecimalToValue(d, 100)
    if through == "number":
        d.set_value(time())
    else:
        d.value_tracker.set_value(time())
    s = Scene(fps=30)
    s.add(d)
    s.timeline = Sequential(c)
    with pytest.raises(NotImplementedError, match="after the animation was made"):
        s.to_wire()


@pytest.mark.parametrize("edit,match", [("paint", "painted apart"), ("add", "drops what was added")])
def test_an_edit_after_the_number_took_its_slots_is_refused(fake, edit, match) -> None:
    """Manim's set_value rebuilds the characters from the number's paint and drops what was
    added: an edit made after the conversion would outlive it here."""
    d = DecimalNumber(1.25)
    c = ChangeDecimalToValue(d, 2)
    if edit == "paint":
        d[-1].set_color("#ff0000")
    else:
        d.add(Circle())
    s = Scene(fps=30)
    s.add(d)
    s.timeline = Sequential(c)
    with pytest.raises(NotImplementedError, match=match):
        s.to_wire()


def test_a_reveal_that_writes_the_value_tracker_itself_is_refused(fake) -> None:
    import palladion
    from palladion.tex import Variable
    from palladion.timeline.animation import Change

    v = Variable(1, "x")

    class WriteCounting(palladion.Write):
        def changes(self):
            return [*super().changes(), Change(v.tracker.node, "value", lambda p, cur: (1 + 999 * p, *cur[1:]))]

    s = Scene(fps=30)
    s.timeline = Sequential(WriteCounting(v))
    with pytest.raises(NotImplementedError, match="writes its value tracker itself"):
        s.to_wire()


# -- the diff-only read of 393883e53..297bde3f4 (a7a7f1c9c3f7030c8): a number whose value may change
# -- is served only whole-number animations, matched by kind --

@pytest.mark.parametrize("make", ["set_color then fade_to", "lagged set_color", "lagged FadeIn"])
def test_only_whole_number_animations_are_served_when_the_value_changes(fake, make) -> None:
    """`set_color(BLUE).fade_to(RED, 1)` reaches every slot, then recolours the drawn ones
    alone; a lagged chain staggers the drawn glyphs first: each writes every slot or ends at
    the base, and neither is uniform."""
    import palladion

    d = DecimalNumber(3.25)
    s = Scene(fps=30)
    s.add(d)
    change = ChangeDecimalToValue(d, 123)
    if make == "set_color then fade_to":
        s.timeline = Sequential(change, d.animate.set_color("#0000ff").fade_to("#ff0000", 1))
    elif make == "lagged set_color":
        s.timeline = Sequential(change, d.animate(lag_ratio=0.5).set_color("#ff0000"))
    else:  # an edit of every slot, then a fade back to the base on the drawn glyphs alone
        s.timeline = Sequential(d.animate.set_opacity(0.5), palladion.FadeOut(d), FadeIn(d, lag_ratio=0.5), change)
    with pytest.raises(NotImplementedError, match="only whole-number animations"):
        s.to_wire()


def test_a_reveal_is_judged_against_the_paint_it_finds(fake) -> None:
    """`Write` restores the opacity it finds (0.5 on every slot), so the slots it does not
    draw are like those it does: built."""
    import palladion

    d = DecimalNumber(3.25)
    s = Scene(fps=30)
    s.add(d)
    change = ChangeDecimalToValue(d, 123)
    s.timeline = Sequential(d.animate.set_opacity(0.5), palladion.FadeOut(d), palladion.Write(d), change)
    s.to_wire()


def test_whole_number_animations_still_build_beside_a_change(fake) -> None:
    import palladion
    from palladion.tex import Variable

    d = DecimalNumber(3.25)
    s = Scene(fps=30)
    s.add(d)
    change = ChangeDecimalToValue(d, 123)
    s.timeline = Sequential(change, d.animate.set_color("#ff0000"), d.animate.set_opacity(0.5), Indicate(d),
                            d.animate.shift(RIGHT), palladion.FadeOut(d))
    s.to_wire()
    v = Variable(1, "x")
    s = Scene(fps=30)
    s.timeline = Sequential(FadeIn(v), v.tracker.animate.set_value(20), v.animate.shift(UP), Indicate(v))
    s.to_wire()


def test_a_value_change_that_also_writes_the_slots_is_refused(fake) -> None:
    """A change of the value is no licence to write the slots: a subclass that fades the
    drawn glyphs would leave the newly shown ones opaque."""
    from palladion.timeline.animation import Change

    class FadingChange(ChangeDecimalToValue):
        def changes(self):
            return [*super().changes(), *(Change(g.node, "opacity", lambda p, cur: (1 - p,))
                                          for g in self.mobjects[0].family_members_with_points())]

    d = DecimalNumber(3.25)
    s = Scene(fps=30)
    s.add(d)
    s.timeline = Sequential(FadingChange(d, 123))
    with pytest.raises(NotImplementedError, match="writes its value tracker itself"):
        s.to_wire()


@pytest.mark.parametrize("make", ["Indicate", "animate there and back"])
def test_a_paint_method_of_the_authors_is_not_served(fake, make) -> None:
    """A group whose own `set_color` walks the drawn glyphs: its ends under
    `there_and_back` are the paint it found, so only the class can tell it apart."""
    from palladion.rate import there_and_back

    class Accent(VGroup):
        def set_color(self, color, **kw):
            self[0].set_color("#0000ff").fade_to(color, 1)
            return self

    d = DecimalNumber(3.25)
    s = Scene(fps=30)
    s.add(d)
    change = ChangeDecimalToValue(d, 123)
    g = Accent(d)
    paint = (Indicate(g, scale_factor=1, color="#ff0000") if make == "Indicate"
             else g.animate(rate_func=there_and_back).set_color("#ff0000"))
    s.timeline = Sequential(change, paint)
    with pytest.raises(NotImplementedError, match="only whole-number animations"):
        s.to_wire()


# -- the diff-only read of a928d71bc..cec932dbc (ab0593a125f88e0cc): served by exact type, on the SDK's classes --

@pytest.mark.parametrize("make", ["shift override", "wrapped set_color", "reveal subclass"])
def test_an_authors_class_or_subclass_is_not_served(fake, make) -> None:
    """An author's group whose `shift` (called by FadeOut's shift) or `functools.wraps`-
    decorated `set_color` walks the drawn glyphs, and a Write subclass that fades the
    range mark's slot: each would add writes its kind does not make."""
    import functools

    import palladion
    from palladion.timeline.animation import Change

    d = DecimalNumber(3.25)
    s = Scene(fps=30)
    s.add(d)
    if make == "reveal subclass":
        class CustomWrite(palladion.Write):
            def changes(self):
                return [*super().changes(), Change(self.mobjects[0][0].node, "opacity", lambda p, cur: (1 - p,))]

        change = ChangeDecimalToValue(d, 2)
        s.timeline = Sequential(change, palladion.FadeOut(d), CustomWrite(d))
    else:
        class Accent(VGroup):
            if make == "shift override":
                def shift(self, *v):
                    self[0].set_color("#0000ff").fade_to("#ff0000", 1)
                    return super().shift(*v)
            else:
                @functools.wraps(VGroup.set_color)
                def set_color(self, color, **kw):
                    self[0].set_color("#0000ff").fade_to(color, 1)
                    return self

        change = ChangeDecimalToValue(d, 123)
        g = Accent(d)
        paint = (palladion.FadeOut(g, shift=RIGHT) if make == "shift override"
                 else Indicate(g, scale_factor=1, color="#ff0000"))
        s.timeline = Sequential(change, paint)
    with pytest.raises(NotImplementedError, match="only whole-number animations"):
        s.to_wire()


# -- the diff-only read of cec932dbc..4d939ce18 (a9781ad701f510776): the SDK's own, checked before it is asked --

@pytest.mark.parametrize("make", ["hidden family", "instance method"])
def test_what_the_identity_check_could_not_see_is_not_served(fake, make) -> None:
    """An author's group whose `get_family` leaves itself out, and a Write whose `changes` is
    replaced on the instance."""
    import functools
    import types

    import palladion
    from palladion.timeline.animation import Change

    d = DecimalNumber(3.25)
    s = Scene(fps=30)
    s.add(d)
    if make == "hidden family":
        class Accent(VGroup):
            def get_family(self, recurse=True):
                return super().get_family(recurse)[1:]

            @functools.wraps(VGroup.set_color)
            def set_color(self, color, **kw):
                self[0].set_color("#0000ff").fade_to(color, 1)
                return self

        change = ChangeDecimalToValue(d, 123)
        s.timeline = Sequential(change, Indicate(Accent(d), scale_factor=1, color="#ff0000"))
    elif make == "instance method":
        change = ChangeDecimalToValue(d, 2)
        w = palladion.Write(d)

        def custom(self):
            return [*palladion.Write.changes(self), Change(d[-1].node, "opacity", lambda p, cur: (1 - p,))]

        w.changes = types.MethodType(custom, w)
        s.timeline = Sequential(change, palladion.FadeOut(d), w)
    with pytest.raises(NotImplementedError, match="only whole-number animations"):
        s.to_wire()


def test_an_authors_pure_easing_is_served_as_the_sdks(fake) -> None:
    """A pure lambda easing on a served animation builds, and its tracks are the SDK
    easing's: traced alike for every slot."""
    from palladion.rate import smooth

    def scene(rate):
        d = DecimalNumber(3.25)
        s = Scene(fps=30)
        s.add(d)
        change = ChangeDecimalToValue(d, 123)
        s.timeline = Sequential(change, d.animate(rate_func=rate).set_opacity(0.5))
        return s.to_wire()

    # One builder line for both, so the packages are byte-equal exactly when the traced easings are.
    a, b = scene(lambda t: smooth(t)), scene(smooth)
    assert a == b
    assert scene(lambda t: smooth(t) * 0.5) != b  # and the comparison sees the easing
