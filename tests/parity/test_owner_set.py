"""The owner-set driver's own arithmetic, on rows written here (no scene is run): which
shapes become a quantity, which frames are worth reading, and where a frame stands in the
scene's plays. The instrument and the sandbox are exercised by the driver's runs."""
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
