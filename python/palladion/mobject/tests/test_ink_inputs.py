"""A typeset handle keeps its measured ink box only while what it was measured with still
holds: the request (source, face), the em and the provider that answered. A box set by
hand stays; a copy and a pickle keep the box and carry no provider."""

from __future__ import annotations

import copy
import dataclasses
import pickle
import threading

import pytest

from palladion.ir import schema_fb as fb
from palladion.mobject import (MeasureProviderUnavailable, RecordedBoxes, register_default_measure_provider,
                               using_measure_provider)
from palladion.mobject.typeset import asks_still, node_request
from palladion.tex import MathTex, Tex
from palladion.text import Text


class Counting(RecordedBoxes):
    """Answers `scale` em wide, counting the questions; holds a lock, so it pickles not."""

    def __init__(self, scale: float = 1.0):
        super().__init__(default=(0.0, -0.25, scale, 0.75))
        self.calls = 0
        self.lock = threading.Lock()

    def ink_box(self, request):
        self.calls += 1
        return super().ink_box(request)


def _em(t) -> float:
    return t.node.style.font_size


def test_a_changed_em_or_source_is_measured_again() -> None:
    p = Counting()
    with using_measure_provider(p):
        t = Text("words", font_size=24)
        assert t.width == pytest.approx(_em(t)) and p.calls == 1
        assert t.width == pytest.approx(_em(t)) and p.calls == 1  # kept while nothing changed
        t.node.style = dataclasses.replace(t.node.style, font_size=2 * _em(t))
        assert t.width == pytest.approx(_em(t)) and p.calls == 2
        t.node.style = dataclasses.replace(t.node.style, weight=700)  # the face is in the request
        t.width
        assert p.calls == 3
        e = MathTex("x")
        e.width
        e.node.source = "y"
        e.ink_box()
        assert p.calls == 5


def test_another_provider_measures_again_and_none_set_keeps_the_box() -> None:
    a, b = Counting(1.0), Counting(2.0)
    t = Text("words")
    with using_measure_provider(a):
        assert t.width == pytest.approx(_em(t))
    assert t.width == pytest.approx(_em(t))  # no provider set: nothing says the box is stale
    with using_measure_provider(b):
        assert t.width == pytest.approx(2 * _em(t)) and b.calls == 1
    with using_measure_provider(b):
        t.width
        assert b.calls == 1


def test_the_default_that_would_answer_measures_again_and_one_unavailable_keeps_the_box() -> None:
    t = Text("words")
    with using_measure_provider(Counting(1.0)):
        assert t.width == pytest.approx(_em(t))

    def unavailable():
        raise MeasureProviderUnavailable("not on a scene script")

    register_default_measure_provider(unavailable)
    assert t.width == pytest.approx(_em(t))
    default = Counting(3.0)
    register_default_measure_provider(lambda: default)
    assert t.width == pytest.approx(3 * _em(t)) and default.calls == 1


def test_a_box_set_by_hand_stays_through_any_change() -> None:
    p = Counting()
    with using_measure_provider(p):
        t = Text("words")
        t._ink = (0.0, 0.0, 5.0, 1.0)
        assert t.width == pytest.approx(5.0)
        t.node.style = dataclasses.replace(t.node.style, font_size=3.0)
        assert t.width == pytest.approx(5.0) and p.calls == 0
        u = Text("other")
        u.width  # measured, then overridden
        u._ink = (0.0, 0.0, 7.0, 1.0)
        u.node.style = dataclasses.replace(u.node.style, font_size=3.0)
    with using_measure_provider(Counting(9.0)):
        assert u.width == pytest.approx(7.0)


def test_a_copy_and_a_pickle_keep_the_box_and_hold_no_provider() -> None:
    p = Counting()
    with using_measure_provider(p):
        t = Text("words")
        w = t.width
        c = t.copy()
        assert c.width == pytest.approx(w)
        loaded = pickle.loads(pickle.dumps(t))  # the provider holds a lock: it is not in the pickle
        assert loaded.width == pytest.approx(w)
        assert copy.deepcopy(t).width == pytest.approx(w)
        assert p.calls == 1  # neither asked again
        c.node.style = dataclasses.replace(c.node.style, font_size=2 * _em(c))
        assert c.width == pytest.approx(2 * w) and t.width == pytest.approx(w) and p.calls == 2
    assert all(v is not p for v in vars(t).values())


def test_a_provider_change_replaces_only_the_automatic_part_of_the_translation():
    with using_measure_provider(Counting()):
        t = Text("words").shift((2., 1., 0.)).scale(1.5)
        direct = Text("words")
        direct.width
        direct.node.translation = (7., 8., 0.)
    with using_measure_provider(Counting(3.)):
        # A separate intrinsic read can refresh the box before any placement.
        t.ink_box()
        assert tuple(t.get_center()) == pytest.approx((2., 1., 0.))
        assert tuple(t.get_center()) == pytest.approx((2., 1., 0.))
        assert direct.width == pytest.approx(3 * _em(direct))
        assert tuple(direct.node.translation) == (7., 8., 0.)


def test_handover_after_an_em_edit_does_not_depend_on_an_earlier_read():
    from palladion import Scene

    def position(read):
        s = Scene(fps=30)
        t = Text("words", key="words", font_size=24)
        if read:
            t.width
        t.node.style = dataclasses.replace(t.node.style, font_size=2 * _em(t))
        s.add(t)
        s.wait(.5)
        s.to_wire()
        return tuple(t.node.translation)

    with using_measure_provider(Counting()):
        assert position(True) == position(False)


def test_a_node_asks_still_what_it_asked_until_one_of_its_inputs_changes() -> None:
    """`asks_still` against the request made anew, for each field a request has."""
    def changed(t, name, value):
        if name in ("weight", "italic", "font_family"):
            t.node.style = dataclasses.replace(t.node.style, **{name: value})
        else:
            setattr(t.node, name, value)

    makes = {"text": lambda: Text("words"), "math": lambda: MathTex("x"), "tex": lambda: Tex("so $x$ is")}
    edits = dict(source="y", weight=700, italic=True, font_family="Other", engine=fb.TexEngine.Tex, environment="flushleft",
                 markers=(0,), mode=fb.EquationMode.TexParagraph)
    for name, make in makes.items():
        kind = "text" if name == "text" else "math"
        for field, value in edits.items():
            t = make()
            request = node_request(t.node, kind)
            assert asks_still(t.node, kind, request)
            if name != "text" or field in ("source", "weight", "italic", "font_family"):
                changed(t, field, value)
            assert asks_still(t.node, kind, request) == (node_request(t.node, kind) == request), (name, field)


def test_a_class_that_asks_its_own_way_is_measured_by_what_it_asks() -> None:
    class Other(Text):
        says = "small"

        def _request(self):
            return dataclasses.replace(super()._request(), source=self.says)

    class ByLength(RecordedBoxes):
        def ink_box(self, request):
            return 0.0, 0.0, float(len(request.source)), 1.0

    with using_measure_provider(ByLength()):
        t = Other("words")
        narrow = t.width
        t.says = "longer text"
        assert t.width > narrow
