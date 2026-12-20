"""A grid is one measurement opportunity, not one daemon job per cell."""

import pytest

import palladion as P
from palladion.client import Math, Text
from palladion.mobject.typeset import TypesetMeasureError, using_measure_provider
from palladion.runner.measure import DaemonMeasure

from .test_measure import client  # noqa: F401
from .test_runner import needs_daemon, runtime  # noqa: F401


@pytest.fixture
def calls(client, monkeypatch):
    batches = []
    measure = client.measure

    def log(items):
        batches.append(tuple(items))
        return measure(items)

    monkeypatch.setattr(client, "measure", log)
    return batches


@needs_daemon
@pytest.mark.parametrize("grid", [P.Matrix, P.MathTable, P.Table])
def test_grid_placement_batches_unique_boxes_and_matches_individual_measurements(grid, client, calls):
    values = [["x", "yy", "x"], ["yy", "x", "z"]]
    daemon = DaemonMeasure(lambda: client)

    class Individual:
        ink_box = staticmethod(daemon.ink_box)

    def positions(provider):
        with using_measure_provider(provider):
            obj = grid(values)
            return [(tuple(cell.get_center()), cell.width, cell.height) for cell in obj.get_entries()]

    actual = positions(daemon)
    kind = Text if grid is P.Table else Math
    assert len(calls[0]) == 3, calls
    assert all(isinstance(q, kind) for q in calls[0])
    assert {q.source for q in calls[0]} == {"x", "yy", "z"}
    assert len(calls) <= (3 if grid is P.Matrix else 1)
    calls.clear()
    assert positions(Individual()) == actual
    assert all(len(batch) == 1 for batch in calls)


@needs_daemon
def test_a_grid_batch_preserves_each_items_face_and_own_scale(client, calls):
    with using_measure_provider(DaemonMeasure(lambda: client)):
        plain = P.Text("same", font_size=20)
        large = P.Text("same", font_size=40)
        bold = P.Text("same", weight="BOLD", font_size=20)
        P.MobjectMatrix([[plain, large, bold]])
        assert len(calls[0]) == 2 and len({item.weight for item in calls[0]}) == 2
        assert large.width == pytest.approx(2 * plain.width)
        assert bold.width != plain.width
        count = len(calls)
        assert P.Text("same", font_size=20).width == plain.width
        assert len(calls) == count + 1  # nothing retained after layout


@needs_daemon
def test_a_bad_later_cell_is_reported_at_its_own_line(client, calls):
    with using_measure_provider(DaemonMeasure(lambda: client)):
        good = P.Text("ok")
        bad = P.Text("x 中")
        with pytest.raises(TypesetMeasureError) as caught:
            P.MobjectMatrix([[good, bad]])
        assert caught.value.site == tuple(bad.node.site)
        assert "x 中" in str(caught.value) and "TYPESET_GLYPH" in str(caught.value)
        assert len(calls) == 1 and len(calls[0]) == 2


@needs_daemon
def test_an_unencodable_later_cell_does_not_implicate_the_first(client):
    from dataclasses import replace

    with using_measure_provider(DaemonMeasure(lambda: client)):
        good = P.Text("first")
        bad = P.Text("invalid weight")
        bad.node.style = replace(bad.node.style, weight=2**16)
        with pytest.raises(TypesetMeasureError) as caught:
            P.MobjectMatrix([[good, bad]])
        assert caught.value.site == tuple(bad.node.site)
        assert "invalid weight" in str(caught.value)
