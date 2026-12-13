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


def test_animate_set_value(fake) -> None:
    d = DecimalNumber(2.0)
    s = Scene(fps=30)
    s.timeline = Sequential(d.animate.set_value(7.5), d.animate.increment_value(1), Wait(0.2))
    wire = s.to_wire()
    assert [b for _, b in tracker_tracks(wire)] == [(2.0, 0.0)]
    m = Model(wire)
    (track,) = [c for (n, _), c in m.tracks.items() if m.types[n] == "Tracker"]
    assert len(track) == 2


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
    (lambda d: d[0].set_color("#ff0000"), "painted apart"),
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
    with pytest.raises(NotImplementedError, match="ChangeDecimalToValue"):
        d.set_value(2.0)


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
    with pytest.raises(NotImplementedError, match="slot's own animation"):
        s.to_wire()
    e = DecimalNumber(3.25)  # back at the base value when it plays: built
    s = Scene(fps=30)
    s.timeline = Sequential(ChangeDecimalToValue(e, 1234.5), ChangeDecimalToValue(e, 3.25), palladion.FadeOut(e),
                            palladion.Write(e))
    s.to_wire()
