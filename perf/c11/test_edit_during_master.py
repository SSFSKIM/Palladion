import json

import pytest

from perf.c11 import edit_during_master as study

RECORD = json.loads(study.RECORD.read_text())
PAGE = study.RECORD.with_suffix(".md").read_text()


def test_a_master_is_charged_only_where_edits_ran_all_through_it():
    s = study.summary(dict(alone=[2., 2.2, 9.], idle=[.2, .3, .4], during=[1., 5., 2.],
                           masters=[dict(seconds=5.2, edits=2, whole=True, beside=5.2), dict(seconds=3.2, edits=2, whole=True, beside=3.2),
                                    dict(seconds=30., edits=1, whole=False, beside=3.), dict(seconds=2.2, edits=0, whole=True, beside=2.2)]))
    assert (s["idle"], s["during"], s["worst"], s["master"], s["beside"]) == (.3, 2., 5., 2.2, 4.2)
    assert s["lost"] == pytest.approx(1.) and s["most"] == pytest.approx(1.5)
    assert not s["starved"] and study.summary(dict(alone=[2.], idle=[1.], during=[1.], masters=[]))["lost"] is None


def test_a_master_that_never_ends_beside_its_editors_is_not_a_blank():
    cell = dict(renderer="loop", film="film", editors=["vertex_form"], alone=[20.], idle=[.2], during=[.5],
                masters=[dict(seconds=99., edits=48, whole=False, beside=70.)])
    s = study.summary(cell)
    assert s["starved"] and s["beside"] == 70. and s["lost"] is None
    row, = study.table(dict(before=dict(cells=[cell]), now=dict(cells=[cell])))
    assert "| 20 → >70 | 20 → >70 | – (–) |" in row


def test_a_master_that_outlasts_its_editors_counts_only_their_time():
    edits = [dict(start=s, picture=.5) for s in (2., 9.5)]
    took = lambda start, end, **k: dict(start=start, end=end, **k)
    record = dict(tree="t", commit="c", gpu="g", cpus=1, preset="p", look_s=3., cells=[dict(
        renderer="loop", film="film", editors=["vertex_form"], cold=took(0, 9), alone=[took(0, 2)], idle=edits, during=edits,
        masters=[took(1., 6., edits=1, whole=True), took(6., 30., edits=1, whole=False)])])
    packed, = study.pack(now=record)["now"]["cells"]
    assert [m["beside"] for m in packed["masters"]] == [5., 4.] and packed["alone"] == [2]


def test_the_page_holds_the_records_tables():
    rows = list(study.table(RECORD))
    assert len(rows) == len(study.FILMS)*len(study.EDITORS) and all(row in PAGE for row in rows)


def test_what_the_page_says_beside_the_table():
    cells = {which: {(c["film"], len(c["editors"]), c["editors"][0]): study.summary(c) for c in RECORD[which]["cells"]} for which in ("before", "now")}
    said = " ".join(PAGE.replace("*", "").split())
    low = lambda film, which, key: (min(s[key] for k, s in cells[which].items() if k[0] == film), max(s[key] for k, s in cells[which].items() if k[0] == film))
    one = lambda v: f"{v:.0f}" if v >= 10 else f"{v:.1f}"
    (a, b), (c, d) = low("film", "now", "during"), low("film", "before", "during")
    assert f"takes {one(a)} to {one(b)} s. It took {one(c)} to {one(d)}." in said.replace(" an edit's picture now", "")
    (a, b), (c, d) = low("raindrop", "now", "during"), low("raindrop", "before", "during")
    assert f"it takes {one(a)} to {one(b)} s in place of {one(c)} to {one(d)}" in said
    assert max(s["worst"] for s in cells["now"].values()) <= 1.5 and "The slowest of 124 edits took 1.5 s" in said
    assert sum(s["edits"] for s in cells["now"].values()) == 124
    lost = [s["lost"] for s in cells["now"].values()]
    assert "Each costs the video {:.1f} to {:.1f} s on average".format(min(lost), max(lost)) in said
    two = cells["now"]["film", 2, "vertex_form"], cells["before"]["film", 2, "vertex_form"]
    ended = max(m["seconds"] for c in RECORD["before"]["cells"] if c["film"] == "film" and len(c["editors"]) == 2 for m in c["masters"])
    assert two[1]["starved"] and "Its master takes {:.1f} s, {:.1f} alone. Before, it was still at work when they stopped after {:.0f} s, and took {:.0f} in all".format(
        two[0]["beside"], two[0]["master"], two[1]["beside"], ended) in said
