import json

import pytest

from perf.c11 import edit_during_master as study

RECORD = json.loads(study.RECORD.read_text())
PAGE = study.RECORD.with_suffix(".md").read_text()


def test_a_master_is_charged_only_where_edits_ran_all_through_it():
    s = study.summary(dict(alone=[2., 2.2, 9.], idle=[.2, .3, .4], during=[1., 5., 2.],
                           masters=[dict(seconds=5.2, edits=2, whole=True), dict(seconds=3.2, edits=2, whole=True),
                                    dict(seconds=30., edits=1, whole=False), dict(seconds=2., edits=0, whole=True)]))
    assert (s["idle"], s["during"], s["worst"], s["master"], s["beside"]) == (.3, 2., 5., 2.2, 4.2)
    assert s["lost"] == pytest.approx(1.)
    assert not s["starved"] and study.summary(dict(alone=[2.], idle=[1.], during=[1.], masters=[]))["lost"] is None


def test_a_master_that_never_ends_beside_its_editors_is_not_a_blank():
    cell = dict(renderer="loop", film="film", editors=["vertex_form"], alone=[20.], idle=[.2], during=[.5],
                masters=[dict(seconds=99., edits=48, whole=False)])
    s = study.summary(cell)
    assert s["starved"] and s["beside"] == 99. and s["lost"] is None
    row, = study.table(dict(before=dict(cells=[cell]), now=dict(cells=[cell])))
    assert "| >99 | >99 | – |" in row


def test_the_page_holds_the_records_tables():
    rows = list(study.table(RECORD))
    assert len(rows) == len(study.FILMS)*len(study.EDITORS) and all(row in PAGE for row in rows)
