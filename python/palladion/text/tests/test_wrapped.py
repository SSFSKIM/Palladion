"""A wrapped text's letters (C3 V6 M6, agreed with V8): a letter's geometry is not read
where a layout width can reach the text (`palladion.layout.reach.width_reaches`), at the
read, at the hand-over and at the compile; declaring the letters is not refused."""

from __future__ import annotations

import copy
import pickle
import re

import pytest

from palladion.animation import FadeIn
from palladion.geometry import Rectangle, Square
from palladion.layout import Flex
from palladion.layout.measure import LayoutBox
from palladion.mobject import VGroup, using_measure_provider
from palladion.text import Text
from palladion.theme import RED
from palladion.timeline import Scene, Sequential

from .conftest import Letters

HERE = re.escape(__file__)


class Laid(Letters):
    """Composed letters, and a layout that puts every node in a unit box at its origin."""

    def layout_boxes(self, request):
        return [LayoutBox(0.0, 0.0, 1.0, 1.0, 0.0, 0.0, 0.0) for _ in request.nodes]


@pytest.fixture
def laid():
    with using_measure_provider(Laid()) as p:
        yield p


def scene(*handles, timeline=None) -> Scene:
    s = Scene(fps=30)
    s.add(*handles)
    if timeline is not None:
        s.timeline = timeline
    return s


def test_a_letter_read_where_a_width_reaches_the_text_is_refused_at_the_read(laid) -> None:
    t = Text("hello world", key="t")
    Flex(t, width=3.0, key="panel")
    with pytest.raises(ValueError, match=rf"^{HERE}:\d+: a letter of Text 'hello world' is read here, and the "
                                         r"`width` of Flex 'panel' reaches the text.*remove or change what gives the width"):
        t[0].get_center()
    with pytest.raises(ValueError, match=rf"^{HERE}:\d+: a letter of Text 'hello world' is read here"):
        Square().next_to(t[1])  # a placement relative to a letter reads it


def test_declaring_the_letters_of_a_wrapped_text_is_not_refused(laid) -> None:
    t = Text("hello world", key="t")
    panel = Flex(t, width=3.0, key="panel")
    assert len(t.declare_glyphs()) == 10
    t[0].set_color(RED)
    t.width  # the whole text is the layout's to read, not a letter
    scene(panel, timeline=Sequential(FadeIn(t.chars))).to_wire()
    assert t.glyphs_declared


def test_a_letter_read_before_a_width_reaches_the_text_is_refused_at_the_hand_over(laid) -> None:
    t = Text("hello world", key="t")
    t[0].get_center()  # no width reaches it yet
    panel = Flex(t, Rectangle(), width=3.0, key="panel")
    with pytest.raises(ValueError, match=rf"^Text 'hello world': a letter of it was read at {HERE}:\d+, and the "
                                         r"`width` of Flex 'panel' reaches the text by the hand-over.*remove or change"):
        scene(panel).to_wire()


def test_a_letter_read_is_refused_at_the_compile_when_a_pose_gives_the_width(laid) -> None:
    t = Text("hello world", key="t")
    row = Flex(t, Rectangle(), key="row")  # no width: the read answers
    t[0].get_center()
    s = scene(row, timeline=Sequential(row.animate.layout(width=4.0)))
    with pytest.raises(ValueError, match=rf"^Text 'hello world': a letter of it was read at {HERE}:\d+, and the "
                                         r"`width` of Flex 'row' reaches the text in a pose declared at the compile"):
        s.to_wire()


def test_a_letter_of_a_text_no_width_reaches_reads_and_builds(laid) -> None:
    t = Text("hello world", key="t")
    row = Flex(t, Rectangle(), key="row")
    assert t[0].get_center() is not None
    scene(row, timeline=Sequential(FadeIn(t[0]))).to_wire()


def test_a_brace_on_a_letter_measures_for_the_text_it_is_of(laid) -> None:
    from palladion.geometry import Brace

    t = Text("hello world", key="t")
    Flex(t, width=1.0, key="panel")
    with pytest.raises(ValueError, match=r"a letter of Text 'hello world' is read here \(a copy of it is read\), "
                                         r"and the `width` of Flex 'panel'"):
        Brace(t[-1])  # the brace measures a turned copy of the letter
    u = Text("hello world", key="u")
    Brace(u[-1])  # no width reaches it yet: the read is the original's
    panel = Flex(u, Rectangle(), width=1.0, key="panel2")
    with pytest.raises(ValueError, match=r"^Text 'hello world': a letter of it was read at .*by the hand-over"):
        scene(panel).to_wire()


def test_a_copy_of_a_text_starts_with_no_read_of_its_own(laid) -> None:
    t = Text("hello world", key="t")
    t[0].get_center()
    c = t.copy()
    scene(Flex(c, width=3.0, key="panel")).to_wire()  # the original's read is not the copy's


@pytest.mark.parametrize("copy_of", [lambda t: t.copy(), lambda t: t.copy().copy(), lambda t: copy.deepcopy(t),
                                     lambda t: VGroup(t).copy()[0]],
                         ids=["copy", "copy of a copy", "deepcopy", "a group copy"])
def test_an_authors_copy_of_a_wrapped_text_is_its_own_text(laid, copy_of) -> None:
    t = Text("hello world", key="t")
    panel = Flex(t, width=3.0, key="panel")
    t2 = copy_of(t)
    t2.next_to(Square())
    t2[-1].get_center()  # the copy is in no container: its letters read
    scene(panel, t2).to_wire()  # and the original has no read of its own


def test_a_text_read_back_from_a_pickle_is_its_own_text(laid) -> None:
    from palladion.geometry import Brace

    t = Text("hello world", key="t")
    u = pickle.loads(pickle.dumps(t))
    Flex(u, width=1.0, key="panel")
    with pytest.raises(ValueError, match=r"a letter of Text 'hello world' is read here \(a copy of it is read\), "
                                         r"and the `width` of Flex 'panel'"):
        Brace(u[-1])


def test_a_brace_on_the_letters_together_measures_for_the_text(laid) -> None:
    from palladion.geometry import Brace

    t = Text("hello world", key="t")
    Flex(t, width=1.0, key="panel")
    with pytest.raises(ValueError, match=r"\(a copy of it is read\), and the `width` of Flex 'panel'"):
        Brace(t.chars)


def test_the_remedy_names_what_gives_the_width_whatever_it_is(laid) -> None:
    t = Text("hello world", key="t")
    inner = Flex(t, key="inner")
    outer = Flex(inner, Rectangle(), key="outer")
    outer.layout(inner, grow=1)
    with pytest.raises(ValueError, match=r"the `grow` in row Flex 'outer' of Flex 'inner' reaches the text.*"
                                         r"remove or change what gives the width \(named above\)"):
        t[0].get_center()
