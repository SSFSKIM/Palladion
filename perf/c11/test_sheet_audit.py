"""What a client can review, not how quickly the daemon returns."""
import json

import numpy as np
import pytest

from perf.c11 import sheet_audit as audit, suite


def test_default_sheet_skips_a_short_edit_and_target_does_not_use_the_pixels():
    # 24 positions; the opening cut and final frame are always in the sheet.
    ordinary = [0, 2, 4, 6, 8, 10, 13, 15, 17, 19, 21, 23]
    a = list(range(24))
    b = a.copy()
    b[11:13] = [25, 26]
    choices = audit.select(a, b)
    assert choices["uniform"] == ordinary
    assert choices["targeted"] == sorted((set(ordinary) - {10}) | {11})
    assert choices["changed"] == [11, 12]
    # A change to a key that occurs elsewhere also counts.
    b[0] = 2
    assert audit.select(a, b)["targeted"] == ordinary
    with pytest.raises(ValueError):
        audit.select(a, b[:-1])


def test_first_change_can_vanish_after_rounding_and_box_filtering():
    origin = np.zeros((4, 8, 3), dtype=np.uint8)
    edit = origin.copy()
    edit[0, 0, 1] = 7
    edit[0, 4, 0] = 8
    diff = audit.compare(origin, edit)
    assert diff["frame"] == [2, 8, 0]
    assert diff["cell"] == [1, 1, 0]
    edit[:, 4:] = 255
    assert audit.compare(origin, edit)["cell"] == [1, 255, 1]


def test_summary_counts_reviewed_edits_once_not_sampled_positions():
    record = dict(positions=24, changed=[11, 12], samples={})
    zeros = dict(frame=[0, 0, 0], cell=[0, 0, 0])
    for i in audit.select(list(range(24)), [*range(11), 25, 26, *range(13, 24)])["uniform"]:
        record["samples"][str(i)] = zeros
    record["samples"]["11"] = dict(frame=[1, 7, 0], cell=[0, 0, 0])
    report = audit.score(record)
    assert report["uniform"]["key"] == 0
    assert report["targeted"]["frame"] == 1
    assert report["targeted"]["cell"] == 0
    del record["samples"]["11"]
    with pytest.raises(ValueError):
        audit.score(record)


def test_chapter_cells_can_move_without_new_content_or_miss_a_new_frame():
    a = list(range(24))
    shifted = audit.repair(a, [0]+a)
    assert shifted["different_cells"] > 0
    assert shifted["novel_positions"] == shifted["novel_cells"] == 0
    a2 = a.copy()
    a2[11] = 99
    hidden = audit.repair(a, a2)
    assert hidden["novel_positions"] == 1
    assert hidden["different_cells"] == hidden["novel_cells"] == 0


def test_an_edited_archive_is_refused(monkeypatch):
    rows = audit.recorded()
    monkeypatch.setattr(audit.gzip, "decompress", lambda _: json.dumps(rows[1:], separators=(",", ":")).encode())
    with pytest.raises(ValueError, match="not the recorded"):
        audit.recorded()


def test_frozen_panel_replays_every_selected_pair():
    rows = audit.recorded()
    assert len({r["name"] for r in rows}) == len(rows) == 21
    assert sum(len(r["samples"]) for r in rows) == 255
    for r in rows:
        report = audit.score(r)
        assert report["targeted"]["cell"] >= max(1, report["uniform"]["cell"])
        for s in r["samples"].values():
            assert s["cell"][0] <= s["frame"][0]
            assert s["cell"][1] <= s["frame"][1]


@pytest.mark.skipif(not all(p.exists() for p in [
    *suite.TOOLS, suite.BIN/"pld-overlay-pdl", suite.BIN/"pld-tier0"
]), reason="release and CPU raster tools")
def test_real_contact_sheet_samples_keep_the_short_highlight():
    row = audit.measure("linearity_native")
    assert len(row["changed"]) == 57
    assert len(row["samples"]) == 13
    report = audit.score(row)
    assert report["uniform"]["key"] == 0
    assert report["targeted"]["cell"] == 1
