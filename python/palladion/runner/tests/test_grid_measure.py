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


@needs_daemon
@pytest.mark.parametrize("source", ["same", "other"])
def test_a_noncanonical_face_is_measured_on_its_own(client, calls, source):
    # 400.0 == 400, but only an int encodes: the bad cell must neither share the good
    # cell's reply nor make the good cell's read fail.
    from dataclasses import replace

    with using_measure_provider(DaemonMeasure(lambda: client)):
        good = P.Text("same")
        bad = P.Text(source)
        bad.node.style = replace(bad.node.style, weight=400.0)
        with pytest.raises(TypesetMeasureError) as caught:
            P.MobjectMatrix([[good, bad]])
        assert caught.value.site == tuple(bad.node.site)
        assert [(q.source, q.weight) for q in calls[0]] == [("same", 400)]


@needs_daemon
def test_an_unhashable_source_is_measured_on_its_own(client, calls):
    class Source(str):
        __hash__ = None

    with using_measure_provider(DaemonMeasure(lambda: client)):
        odd = P.Text(Source("odd"))
        P.MobjectMatrix([[P.Text("plain"), odd]])
        assert [q.source for q in calls[0]] == ["plain"]
        assert odd.width == P.Text("odd").width


@needs_daemon
def test_a_chunk_is_sent_at_its_first_read_and_reports_that_reads_diagnostic(client, calls, monkeypatch):
    logged = client.measure

    def second_call_fails(items):
        if len(calls) == 1:
            raise OSError("injected transport failure")
        return logged(items)

    monkeypatch.setattr(client, "measure", second_call_fails)
    with using_measure_provider(DaemonMeasure(lambda: client)):
        cells = [P.Text("x 中")] + [P.Text(f"c{i}") for i in range(64)]
        with pytest.raises(TypesetMeasureError) as caught:
            P.MobjectMatrix([cells])
        assert caught.value.site == tuple(cells[0].node.site)
        assert "TYPESET_GLYPH" in str(caught.value)
        assert [len(batch) for batch in calls] == [64]


@needs_daemon
def test_chunks_are_bounded_and_unrelated_reads_prefetch_nothing(client, calls):
    from palladion.mobject.typeset import TypesetRequest, _grid_measurements

    daemon = DaemonMeasure(lambda: client)
    with using_measure_provider(daemon):
        cells = [P.Text(f"c{i}") for i in range(65)]
        with _grid_measurements([cells]):
            daemon.ink_box(TypesetRequest("text", "outside"))
            assert [[q.source for q in batch] for batch in calls] == [["outside"]]
        calls.clear()
        P.MobjectMatrix([cells])
        assert [len(batch) for batch in calls[:2]] == [64, 1]
        assert all(len(batch) == 1 and not batch[0].source.startswith("c") for batch in calls[2:])  # the brackets


@needs_daemon
def test_cells_measured_by_a_different_provider_still_batch_together(client, calls):
    from palladion.mobject import RecordedBoxes

    cells = [P.Text(f"cell{i}") for i in range(8)]
    with using_measure_provider(RecordedBoxes(default=(0., 0., 30., 1.))):
        assert all(c.width > 10 for c in cells)
    with using_measure_provider(DaemonMeasure(lambda: client)):
        P.MobjectMatrix([cells])
        assert [q.source for q in calls[0]] == [c.text for c in cells]
        assert all(c.width < 5 for c in cells)
