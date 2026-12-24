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
    span = lambda film, which, key: [f"{v:.0f}" if v >= 10 else f"{v:.1f}" for v in (f(s[key] for k, s in cells[which].items() if k[0] == film) for f in (min, max))]
    assert "takes {} to {} s. It took {} to {}.".format(*span("film", "now", "during"), *span("film", "before", "during")) in said
    assert "Beside the heaviest shot of the library it takes {} to {} s in place of {} to {}.".format(*span("raindrop", "now", "during"), *span("raindrop", "before", "during")) in said
    now = cells["now"].values()
    assert f"The slowest of {sum(s['edits'] for s in now)} edits took {max(s['worst'] for s in now):.2f} s" in said
    assert "An edit costs the film {} to {} s, that shot {} to {} and".format(*span("film", "now", "lost"), *span("raindrop", "now", "lost")) in said
    assert all(abs(s["lost"]) < .05 for k, s in cells["now"].items() if k[0] == "projectile")
    longer = [s["during"]-s["idle"] for s in now]
    assert .015 < min(longer) < .025 and max(longer) < .215 and "takes 0.02 to 0.2 s longer than without one" in said
    two = cells["now"]["film", 2, "vertex_form"], cells["before"]["film", 2, "vertex_form"]
    ended = max(m["seconds"] for c in RECORD["before"]["cells"] if c["film"] == "film" and len(c["editors"]) == 2 for m in c["masters"])
    assert two[1]["starved"] and "the film's takes {:.1f} s beside two, {:.1f} alone. Before, it was still at work when they stopped after {:.0f} s, and took {:.0f} in all".format(
        two[0]["beside"], two[0]["master"], two[1]["beside"], ended) in said
