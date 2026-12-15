"""The owner-set driver's own arithmetic, on rows written here (no scene is run): which
shapes become a quantity, which frames are worth reading, and where a frame stands in the
scene's plays. The instrument and the sandbox are exercised by the driver's runs."""
import os
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent / "registration"))
import owner_set  # noqa: E402
from shapes import CONSTRUCTED, SHAPES, TIPS  # noqa: E402

BLACK = [0, 0, 0]
RED, GREEN, PINK = (255, 0, 0), (0, 255, 0), (250, 20, 10)


def row(frame, index, box, fill=RED, shape=1, gradient=0):
    """One recorded path: a filled shape with no stroke."""
    return [frame, index, shape, gradient, *fill, 1.0, -1, -1, -1, 0.0, 0.0, *box]


def test_shape_list_keeps_its_order():
    assert SHAPES == CONSTRUCTED + TIPS and len(set(SHAPES)) == len(SHAPES)


def test_a_free_shape_alone_is_a_quantity_with_its_window():
    rows = {0: [row(0, 0, (-1.0, -0.5, 1.0, 0.5))]}
    (q,) = owner_set.quantities(rows, rows, BLACK)[0]
    assert q["colour"] == list(RED) and q["geometry"] == {"x": 0.0, "y": 0.0, "width": 2.0, "height": 1.0}
    assert np.allclose(q["window"], [-1 - owner_set.MARGIN, -0.5 - owner_set.MARGIN, 1 + owner_set.MARGIN, 0.5 + owner_set.MARGIN])


def test_a_shape_that_moves_with_typesetting_is_not_free():
    plain = {0: [row(0, 0, (-1.0, -0.5, 1.0, 0.5))]}
    scaled = {0: [row(0, 0, (-1.0, -0.4, 1.0, 0.6))]}
    assert owner_set.quantities(plain, scaled, BLACK) == {}


def test_ink_along_the_same_line_spoils_the_window_and_other_ink_does_not():
    shape = row(0, 0, (-1.0, -0.5, 1.0, 0.5))
    label = lambda colour: row(0, 1, (0.9, 0.4, 1.5, 0.8), fill=colour, shape=-1)  # noqa: E731
    for colour, kept in ((PINK, 0), (GREEN, 1)):
        rows = {0: [shape, label(colour)]}
        assert len(owner_set.quantities(rows, rows, BLACK).get(0, [])) == kept
    far = {0: [shape, row(0, 1, (3.0, 0.4, 3.5, 0.8), fill=PINK, shape=-1)]}
    assert len(owner_set.quantities(far, far, BLACK)[0]) == 1


def test_touching_shapes_of_one_colour_are_read_together():
    rows = {0: [row(0, 0, (-1.0, -0.5, 0.0, 0.5)), row(0, 1, (0.0, -0.5, 1.0, 0.5)), row(0, 2, (3.0, 0.0, 4.0, 1.0))]}
    found = owner_set.quantities(rows, rows, BLACK)[0]
    assert [sorted(q["members"]) for q in found] == [["0", "1"], ["2"]]
    assert found[0]["geometry"]["width"] == 2.0


def test_a_shape_reaching_the_frame_edge_is_not_read():
    rows = {0: [row(0, 0, (6.5, -0.5, 7.5, 0.5))]}
    assert owner_set.quantities(rows, rows, BLACK) == {}


def test_frames_worth_reading_are_motion_and_the_first_of_each_stillness():
    def q(x):
        return [{"members": {"0": [x, 0.0, x + 1.0, 1.0]}}]

    found = {k: q(0.0) for k in range(30)} | {k: q(0.1 * (k - 29)) for k in range(30, 60)} | {k: q(3.0) for k in range(60, 90)}
    picks = owner_set.choose(found)
    assert picks[0] == 0 and 60 in picks and len(picks) <= owner_set.MAX_FRAMES + 1
    assert all(k == 0 or 30 <= k <= 60 for k in picks)  # one still frame, then the motion and its end
    assert owner_set.choose({}) == []


def test_a_gap_in_readable_frames_starts_a_new_stretch():
    def q(x):
        return [{"members": {"0": [x, 0.0, x + 1.0, 1.0]}}]

    # the same shape stands still in four places, with unreadable frames between them
    found = {k: q(float(i)) for i, start in enumerate((0, 40, 80, 120)) for k in range(start, start + 20)}
    assert owner_set.choose(found) == [0, 40, 80, 120]


def test_a_stillness_between_two_motions_is_sampled_at_its_first_frame():
    def q(x):
        return [{"members": {"0": [x, 0.0, x + 1.0, 1.0]}}]

    found = {0: q(0.0), 1: q(1.0), 2: q(1.0), 3: q(1.0), 4: q(2.0), 5: q(2.0)}
    assert owner_set.choose(found) == [0, 1, 2, 4, 5]  # 2 and 5 are where the shape first stands still again


def test_a_reading_that_misses_is_placed_against_the_geometry():
    known = {"x": 0.0, "y": 0.0, "width": 2.0, "height": 1.0}
    px = owner_set.measure.PIXEL
    assert owner_set.side(dict(known, width=2.0 - 2 * px), known).startswith("inside the geometry, by 1.5")
    assert owner_set.side(dict(known, width=2.0 - 8 * px), known) == "inside the geometry, by more"
    assert owner_set.side(dict(known, height=1.0 + 2 * px), known) == "outside the geometry"
    assert owner_set.side(dict(known, x=3 * px), known) == "on both sides"


def test_outputs_go_under_the_private_root_only(tmp_path):
    import pytest
    from private import ROOT, private

    assert private(ROOT / "v10" / "x.json", "a file") == (ROOT / "v10" / "x.json").resolve()
    for elsewhere in (tmp_path / "x.json", owner_set.REPO / "x.json", ROOT, ROOT.parent / "palladion-c3-other" / "x"):
        with pytest.raises(SystemExit):
            private(elsewhere, "a file")


def test_a_frame_is_placed_by_its_play_and_offset():
    plays = [[0, 30, 1.0, 1], [30, 12, 0.37, 0], [42, 60, 2.0, 1]]
    assert owner_set.place(plays, 29) == (0, 29) and owner_set.place(plays, 42) == (2, 0)


def test_a_held_frame_stands_for_the_frames_it_is_held():
    record = {"rows": np.array([row(0, 0, (0, 0, 1, 1)), row(15, 0, (1, 0, 2, 1))], dtype=float),
              "stamps": np.array([[0, 1, 0, 0, 0, 1], [15, 30, 0, 0, 0, 1]], dtype=float)}
    frames = owner_set.frames_of(record)
    assert sorted(frames) == [0, *range(15, 45)] and frames[44][0][13] == 1.0


# ---- a scene's bounds: processor time judges, the clock only sets aside
import time  # noqa: E402

PY = sys.executable
SPIN = "import time\nt = time.process_time()\nwhile time.process_time() - t < %s: pass"


def attend(tmp_path, code, processor, clock, monkeypatch, probe=0.2):
    monkeypatch.setattr(owner_set, "PROBE", probe)
    budget = {"processor": processor, "deadline": time.monotonic() + clock}
    late, code_ = owner_set.attend([PY, "-c", code], None, tmp_path, tmp_path / "log", budget)
    return late, code_, budget


def test_a_run_inside_both_bounds_is_charged_what_it_used(tmp_path, monkeypatch):
    late, code, budget = attend(tmp_path, SPIN % 0.3, 30.0, 30.0, monkeypatch)
    assert (late, code) == (None, 0) and 0.3 <= 30.0 - budget["processor"] < 5.0


def test_an_exit_code_and_stderr_are_kept(tmp_path, monkeypatch):
    late, code, _ = attend(tmp_path, "import sys; sys.stderr.write('first' + 'x' * 30000 + 'boom'); sys.exit(3)", 30.0, 30.0, monkeypatch)
    text = (tmp_path / "log").read_text()
    assert (late, code) == (None, 3) and text.startswith("first") and text.endswith("boom")


def test_processor_time_past_the_bound_is_the_time_bound(tmp_path, monkeypatch):
    late, _, budget = attend(tmp_path, "while True: pass", 0.5, 30.0, monkeypatch)
    assert late == "time bound" and budget["processor"] < 0.5


def test_the_clock_stops_a_waiting_run_as_starved_not_judged(tmp_path, monkeypatch):
    late, _, budget = attend(tmp_path, "import time; time.sleep(30)", 30.0, 0.5, monkeypatch)
    assert late == owner_set.BUSY and budget["processor"] > 25.0


def test_the_group_is_signalled_only_before_the_run_is_reaped(tmp_path, monkeypatch):
    """On a shared host a group may be signalled only while it is known to be this run's: the leader unreaped
    (alive or a zombie) holds the group's id. A run that ends by itself and one the bound stops are both checked."""
    real, seen = os.killpg, []

    def killpg(group, sig):
        try:
            os.kill(group, 0)  # the leader's pid is still held (alive or a zombie): not reaped
            seen.append("unreaped")
        except ProcessLookupError:
            seen.append("reaped")
        return real(group, sig)
    monkeypatch.setattr(owner_set.os, "killpg", killpg)
    attend(tmp_path, "import sys; sys.exit(0)", 30.0, 30.0, monkeypatch)
    attend(tmp_path, "while True: pass", 0.3, 30.0, monkeypatch)
    assert seen == ["unreaped", "unreaped"]


def test_processor_time_of_a_helper_that_has_exited_counts(tmp_path, monkeypatch):
    """The live count sees only processes that still run: what a helper used is known
    when the run is reaped, and decides then."""
    code = "import subprocess, sys; subprocess.run([sys.executable, '-c', %r])" % (SPIN % 0.8)
    late, _, _ = attend(tmp_path, code, 0.4, 30.0, monkeypatch, probe=60)
    assert late == "time bound"


def test_a_stopped_run_is_charged_its_reaped_helpers_and_the_ones_still_running(tmp_path, monkeypatch):
    """A run the clock stops has reaped some helpers (the kernel's account holds those)
    and left others running (the last look holds those): together they can be past the
    processor bound when neither is. The clock runs out here once the helper is reaped."""
    budget = {"processor": 1.0, "deadline": time.monotonic() + 60}

    def look(group):
        if (tmp_path / "reaped").exists():
            budget["deadline"] = time.monotonic() - 1
        return 0.0, 0.9

    monkeypatch.setattr(owner_set, "PROBE", 0.1)
    monkeypatch.setattr(owner_set, "processor_seconds", look)
    code = ("import pathlib, subprocess, sys, time; subprocess.run([sys.executable, '-c', %r]); "
            "pathlib.Path('reaped').touch(); time.sleep(60)" % (SPIN % 0.3))
    late, _ = owner_set.attend([PY, "-c", code], None, tmp_path, tmp_path / "log", budget)
    assert late == "time bound" and budget["processor"] < 0


WAITS = "import pathlib, time\nwhile not pathlib.Path('go').exists(): time.sleep(0.01)"


def ending_during_the_look(tmp_path, monkeypatch, seen):
    """A run that is alive when the driver looks at it and has ended, unreaped, when the
    look returns `seen`; by then the clock has run out too."""
    import subprocess

    budget = {"processor": 30.0, "deadline": time.monotonic() + 60}

    def look(group):
        (tmp_path / "go").touch()
        while "Z" not in subprocess.run(["ps", "-o", "stat=", "-p", str(group)], capture_output=True, text=True).stdout:
            time.sleep(0.01)  # until it has ended, and is still to be reaped
        budget["deadline"] = time.monotonic() - 100
        return seen

    monkeypatch.setattr(owner_set, "PROBE", 0.1)
    monkeypatch.setattr(owner_set, "processor_seconds", look)
    return owner_set.attend([PY, "-c", WAITS], None, tmp_path, tmp_path / "log", budget)


def test_a_run_that_ends_while_it_is_looked_at_keeps_its_verdict(tmp_path, monkeypatch):
    assert ending_during_the_look(tmp_path, monkeypatch, (0.0, 0.0)) == (None, 0)


def test_a_run_seen_past_the_processor_bound_is_judged_even_if_it_then_ends(tmp_path, monkeypatch):
    """A helper past the bound, which the run does not wait for before it ends."""
    assert ending_during_the_look(tmp_path, monkeypatch, (0.0, 99.0))[0] == "time bound"


def test_the_live_count_tells_the_leader_from_its_helpers(monkeypatch):
    listing = "  10    10   0:01.50\n  11    10   1:02.00\n  12    99   5:00.00\n  13    10 1-00:00:01\n"
    monkeypatch.setattr(owner_set.subprocess, "run", lambda *a, **k: type("R", (), {"stdout": listing}))
    assert owner_set.processor_seconds(10) == (1.5, 62.0 + 86401.0)


def test_a_run_is_not_started_once_a_bound_is_spent(tmp_path, monkeypatch):
    spent = {"processor": 0.0, "deadline": time.monotonic() + 30}
    assert owner_set.attend([PY, "-c", "pass"], None, tmp_path, tmp_path / "log", spent)[0] == "time bound"
    over = {"processor": 30.0, "deadline": time.monotonic() - 1}
    assert owner_set.attend([PY, "-c", "pass"], None, tmp_path, tmp_path / "late.log", over)[0] == owner_set.BUSY
    assert (tmp_path / "late.log").read_bytes() == b""  # its caller reads the log of every run


def test_a_scene_whose_clock_ran_out_between_two_runs_is_set_aside(tmp_path):
    """The next run is not started, and that is the clock's stop, not a failure."""
    box = tmp_path / "box"
    box.mkdir()
    over = {"processor": 30.0, "deadline": time.monotonic() - 1}
    got = owner_set.run("raster", tmp_path, box, box / "work", box / "media", "a_module", "AScene",
                        box / "raster.json", over, tmp_path / "raster.log", request={})
    assert got == owner_set.BUSY


# ---- the walk: what is set aside is run again before the walk's stop is decided
ACCEPTED, REJECTED, STARVED = "accepted", "rejected: for the test", "failed: " + owner_set.BUSY


def walked(verdicts, n, monkeypatch, accept=16, bound=(60, 10)):
    """A walk over `n` places whose candidate at a place gets `verdicts[place]` in turn
    (one verdict per attempt), accepted where nothing is said."""
    monkeypatch.setattr(owner_set, "ACCEPT", accept)
    monkeypatch.setattr(owner_set, "BOUND", bound)
    attempts, notes = {}, []

    def judge(ordinal, place, candidate):
        k = attempts[place] = attempts.get(place, 0) + 1
        outcome = (verdicts.get(place) or [ACCEPTED])[k - 1]
        counts = {"raster": {}, "missed": {}, "whole": [0, 0], "every": 0, "processor": 0.25}
        return outcome, ({"place": place} if outcome == ACCEPTED else None), counts

    result = owner_set.walk(((p, "a scene") for p in range(n)), judge, lambda state: notes.append(dict(state)))
    return result, [e["place"] for e in result["scenes"]], notes


def test_a_scene_set_aside_takes_its_place_in_the_order_when_it_is_accepted(monkeypatch):
    result, places, _ = walked({2: [STARVED, ACCEPTED]}, 30, monkeypatch)
    assert places == list(range(16))
    assert result["tally"]["candidates run"] == 17
    assert result["tally"]["set aside for load, to run again"] == 1
    assert result["tally"]["accepted after the sixteenth in the walk's order, left out"] == 1


def test_a_candidate_bound_is_decided_after_what_was_set_aside_has_run(monkeypatch):
    verdicts = {2: [STARVED, ACCEPTED], 3: [REJECTED], 4: [REJECTED], 5: [REJECTED]}
    _, places, _ = walked(verdicts, 30, monkeypatch, accept=4, bound=(6, 3))
    assert places == [0, 1, 2, 6]


def test_a_candidate_bound_stops_the_walk_when_too_few_are_accepted(monkeypatch):
    verdicts = {p: [REJECTED] for p in range(2, 30)}
    result, places, _ = walked(verdicts, 30, monkeypatch, accept=4, bound=(6, 3))
    assert places == [0, 1] and result["tally"]["candidates run"] == 6


def test_a_scene_the_clock_stops_twice_is_counted_as_not_run(monkeypatch):
    result, places, _ = walked({1: [STARVED, STARVED], 5: [STARVED, STARVED]}, 30, monkeypatch, accept=3)
    assert places == [0, 2, 3]
    assert result["tally"]["not run: machine busy"] == 1  # the walk stopped before the place 5
    assert result["not run"] == {"processor": [0.25], "that could change the set": 1}


def test_progress_is_noted_when_a_scene_is_set_aside(monkeypatch):
    _, _, notes = walked({0: [STARVED, ACCEPTED]}, 3, monkeypatch, accept=2)
    assert notes[0]["set aside"] == 1 and notes[0]["accepted"] == 0 and len(notes[0]["loads when set aside"]) == 1


def test_a_video_with_no_candidate_is_counted_and_passed(monkeypatch):
    monkeypatch.setattr(owner_set, "ACCEPT", 2)
    scenes = iter([(0, None), (1, "a scene"), (2, None), (3, "a scene"), (4, "a scene")])
    counts = {"raster": {}, "missed": {}, "whole": [0, 0], "every": 0, "processor": 0.0}
    result = owner_set.walk(scenes, lambda n, place, c: (ACCEPTED, {"place": place}, counts), lambda state: None)
    assert result["tally"]["videos with no candidate"] == 2 and [e["place"] for e in result["scenes"]] == [1, 3]
