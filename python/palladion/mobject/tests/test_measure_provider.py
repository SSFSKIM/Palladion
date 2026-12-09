"""The measure provider's slot (interface ledger row 45): a provider set explicitly wins;
else the default the runner registers is made at the first measurement that needs one,
and kept; a factory that failed leaves nothing behind. A refused measurement names the
node's line and source. The root conftest takes any registered factory out for each
test, so no unit test reaches a daemon by accident."""

from __future__ import annotations

import pytest

import palladion.mobject.typeset as T
from palladion.mobject import (MeasureProviderUnavailable, MeasureProviderUnset, RecordedBoxes,
                               TypesetMeasureError, current_measure_provider, measure_provider,
                               register_default_measure_provider, set_measure_provider,
                               using_measure_provider)
from palladion.tex import MathTex
from palladion.text import Text
from palladion.theme import RIGHT

BOX = (0.0, -0.25, 1.0, 0.75)


class Counting(RecordedBoxes):
    def __init__(self):
        super().__init__(default=BOX)
        self.calls = 0

    def ink_box(self, request):
        self.calls += 1
        return super().ink_box(request)


def test_a_test_starts_with_no_factory_and_no_provider() -> None:
    assert current_measure_provider() is None and T._factory is None
    with pytest.raises(MeasureProviderUnset, match="set_measure_provider"):
        measure_provider()


def test_the_default_is_made_at_first_need_once_and_kept() -> None:
    made = []

    def factory():
        made.append(Counting())
        return made[-1]

    assert register_default_measure_provider(factory) is None
    assert made == [] and current_measure_provider() is None  # registering connects nothing
    t = Text("x")
    assert made == []  # constructing measures nothing
    t.get_center()
    assert len(made) == 1 and measure_provider() is made[0] and current_measure_provider() is made[0]
    Text("y").get_center()
    assert len(made) == 1


def test_a_set_provider_wins_over_the_default() -> None:
    register_default_measure_provider(lambda: pytest.fail("the default must not be made"))
    mine = Counting()
    with using_measure_provider(mine):
        MathTex("a").get_center()
    set_measure_provider(mine)
    Text("b").width
    assert mine.calls == 2


def test_a_factory_that_failed_is_asked_again_at_the_next_need() -> None:
    attempts = []

    def factory():
        attempts.append(1)
        if len(attempts) == 1:
            raise MeasureProviderUnavailable("no daemon is running (start palladiond)")
        return Counting()

    register_default_measure_provider(factory)
    eq = MathTex("a+b")
    with pytest.raises(TypesetMeasureError, match="no daemon is running") as info:
        eq.get_center()
    assert isinstance(info.value.__cause__, MeasureProviderUnavailable) and current_measure_provider() is None
    eq.get_center()
    assert len(attempts) == 2


def test_every_refused_measurement_names_the_nodes_line_and_source() -> None:
    eq = MathTex("x^2")
    line = eq.node.site[1]
    with pytest.raises(TypesetMeasureError) as unset:  # no provider, no factory
        eq.get_center()
    assert isinstance(unset.value.__cause__, MeasureProviderUnset)

    class Broken(RecordedBoxes):
        def ink_box(self, request):
            raise ValueError("the typesetter rejected it")

    with using_measure_provider(Broken()), pytest.raises(TypesetMeasureError) as broken:
        eq.get_center()
    assert isinstance(broken.value.__cause__, ValueError)
    for e in (unset.value, broken.value):
        assert f"test_measure_provider.py:{line}" in str(e) and "'x^2'" in str(e)
        assert e.site == eq.node.site  # a runner reports the node's file and line from it


def test_the_site_is_not_part_of_the_request() -> None:
    p = Counting()
    with using_measure_provider(p):
        a = MathTex("z")
        b = MathTex("z")
        assert a._request() == b._request() and a.node.site != b.node.site


def test_a_texts_placed_one_by_one_ask_once_each() -> None:
    p = Counting()
    set_measure_provider(p)
    labels = [Text(f"t{i}") for i in range(300)]
    for prev, t in zip(labels, labels[1:]):
        t.next_to(prev, RIGHT)
        t.to_edge(RIGHT)
        t.width
    assert p.calls == 300


def test_the_import_time_factory_is_there_for_a_test_that_asks(import_time_factory) -> None:
    assert T._factory is None  # taken out for the test either way
    assert import_time_factory is None or callable(import_time_factory)


@pytest.mark.xfail(strict=True, reason="needs the runner's registration line in palladion/__init__.py (K9)")
def test_importing_palladion_registers_a_default_factory(import_time_factory) -> None:
    import palladion  # noqa: F401  registers nothing by hand

    assert import_time_factory is not None


def test_a_malformed_box_is_a_refused_measurement_with_its_site() -> None:
    class Malformed(RecordedBoxes):
        def ink_box(self, request):
            return (0.0, None, 1.0, 1.0)

    eq = MathTex("y")
    with using_measure_provider(Malformed()), pytest.raises(TypesetMeasureError, match="'y'"):
        eq.get_center()


@pytest.mark.parametrize("box", ["1234", (float("nan"), 0, 1, 1), (1, 0, 0, 1), (0, 0, 1)],
                         ids=["a string", "not finite", "unordered", "three"])
def test_a_malformed_box_is_a_refused_measurement_and_is_not_kept(box) -> None:
    class Bad:
        def ink_box(self, request):
            return box

    t = Text("x")
    with using_measure_provider(Bad()):
        with pytest.raises(TypesetMeasureError, match="not an ink box"):
            t.ink_box()
    assert "_ink" not in t.__dict__


def test_overlapping_first_reads_make_one_default() -> None:
    import threading

    gate = threading.Barrier(2, timeout=5)
    made = []

    def factory():
        import time

        time.sleep(0.05)  # a daemon connection yielding during its setup
        made.append(RecordedBoxes({}))
        return made[-1]

    got = []

    def read():
        gate.wait()
        got.append(measure_provider())

    previous = register_default_measure_provider(factory)
    try:
        threads = [threading.Thread(target=read) for _ in range(2)]
        for th in threads:
            th.start()
        for th in threads:
            th.join()
    finally:
        register_default_measure_provider(previous)
    assert len(made) == 1 and got[0] is got[1]


def test_a_box_given_as_any_iterable_of_four_is_measured():
    class Iterating(RecordedBoxes):
        def ink_box(self, request):
            return iter(super().ink_box(request))

    set_measure_provider(Iterating(default=BOX))
    try:
        box = MathTex("x").ink_box()
    finally:
        set_measure_provider(None)
    assert box == tuple(c * MathTex("x").node.style.font_size for c in BOX)
