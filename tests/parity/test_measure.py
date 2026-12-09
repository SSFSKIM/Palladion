"""The registered parity measurement (`measure.py`) on frames composed for it, and the
composed set's registration against its goldens. numpy only; Manim is never imported.

    python3 -m pytest -q tests/parity
"""
import json
import pathlib
import sys

import numpy as np
import pytest

HERE = pathlib.Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE / "scenes")]

import measure  # noqa: E402
import registry  # noqa: E402

PX = measure.PIXEL


def blank(background=(0, 0, 0)):
    frame = np.zeros((measure.HEIGHT, measure.WIDTH, 3), dtype=np.uint8)
    frame[:] = background
    return frame


def paint_rect(frame, left, top, right, bottom, colour, opacity=1.0):
    """An axis-aligned rectangle with exact area coverage, edges in pixel coordinates."""
    xs = np.clip(np.minimum(np.arange(measure.WIDTH) + 1, right) - np.maximum(np.arange(measure.WIDTH), left), 0, 1)
    ys = np.clip(np.minimum(np.arange(measure.HEIGHT) + 1, bottom) - np.maximum(np.arange(measure.HEIGHT), top), 0, 1)
    a = (ys[:, None] * xs[None, :] * opacity)[:, :, None]
    frame[:] = np.rint(frame * (1 - a) + np.asarray(colour) * a).astype(np.uint8)


def paint_disc(frame, cx, cy, r, colour, sub=8):
    x0, x1, y0, y1 = int(cx - r - 2), int(cx + r + 3), int(cy - r - 2), int(cy + r + 3)
    off = (np.arange(sub) + 0.5) / sub
    xx = (np.arange(x0, x1)[:, None] + off[None, :]).reshape(-1)
    yy = (np.arange(y0, y1)[:, None] + off[None, :]).reshape(-1)
    inside = ((xx[None, :] - cx) ** 2 + (yy[:, None] - cy) ** 2 <= r * r)
    a = inside.reshape(y1 - y0, sub, x1 - x0, sub).mean(axis=(1, 3))[:, :, None]
    frame[y0:y1, x0:x1] = np.rint(frame[y0:y1, x0:x1] * (1 - a) + np.asarray(colour) * a).astype(np.uint8)


def expect(got, left, top, right, bottom, tolerance):
    assert got is not None
    assert got["x"] == pytest.approx(((left + right) / 2 - measure.WIDTH / 2) * PX, abs=tolerance * PX)
    assert got["y"] == pytest.approx((measure.HEIGHT / 2 - (top + bottom) / 2) * PX, abs=tolerance * PX)
    assert got["width"] == pytest.approx((right - left) * PX, abs=tolerance * PX)
    assert got["height"] == pytest.approx((bottom - top) * PX, abs=tolerance * PX)


def test_units_and_pixels():
    assert measure.to_pixels(0, 0) == (960.0, 540.0)
    assert measure.to_pixels(1, 1) == (1095.0, 405.0)
    assert PX == pytest.approx(8 / 1080)


def test_a_side_that_crosses_a_pixel_is_located_inside_it():
    frame = blank()
    paint_rect(frame, 300.25, 200.5, 480.6, 260.125, (255, 0, 0))
    expect(measure.read(frame, "red"), 300.25, 200.5, 480.6, 260.125, 0.02)


def test_a_round_outline_is_located_within_a_tenth_of_a_pixel():
    frame = blank()
    paint_disc(frame, 1000.3, 500.7, 40.0, (0, 255, 0))
    expect(measure.read(frame, "green"), 960.3, 460.7, 1040.3, 540.7, 0.1)
    small = blank()
    paint_disc(small, 400.45, 300.2, 10.8, (0, 0, 255))  # Manim's default Dot
    expect(measure.read(small, "blue"), 389.65, 289.4, 411.25, 311.0, 0.1)


def test_a_shape_moved_by_a_pixel_reads_a_pixel_away():
    a, b = blank(), blank()
    paint_disc(a, 700.3, 500.0, 25.0, (255, 0, 0))
    paint_disc(b, 701.3, 500.0, 25.0, (255, 0, 0))
    ra, rb = measure.read(a, "red"), measure.read(b, "red")
    assert rb["x"] - ra["x"] == pytest.approx(PX, abs=0.02 * PX)
    assert measure.worst(ra, rb) == pytest.approx(1.0, abs=0.02)
    assert measure.agree(ra, dict(rb, x=rb["x"] - 0.1 * PX)) and not measure.agree(ra, dict(rb, x=rb["x"] + 0.1 * PX))


def test_a_faded_shape_is_located_as_an_opaque_one_and_its_level_is_read():
    frame = blank()
    paint_rect(frame, 100.4, 100.0, 180.0, 150.7, (255, 255, 255), opacity=0.5)
    got = measure.read(frame, "white")
    expect(got, 100.4, 100.0, 180.0, 150.7, 0.03)
    assert got["level"] == 128 and got["plateau"] == pytest.approx(128 / 255)


def test_inks_of_other_colours_and_other_windows_are_not_read():
    frame = blank()
    paint_rect(frame, 100, 100, 200, 200, (255, 0, 0))
    paint_rect(frame, 150, 150, 400, 300, (0, 255, 0))       # over the red one
    paint_rect(frame, 1500, 800, 1600, 900, (0, 255, 0))
    expect(measure.read(frame, "red"), 100, 100, 200, 200, 0.01)   # its covered corner is not an edge
    expect(measure.read(frame, "green"), 150, 150, 1600, 900, 0.01)
    x0, y0 = (150 - 960) * PX - 0.1, (540 - 150) * PX + 0.1
    x1, y1 = (400 - 960) * PX + 0.1, (540 - 300) * PX - 0.1
    expect(measure.read(frame, "green", window=(x0, y0, x1, y1)), 150, 150, 400, 300, 0.01)
    assert measure.read(frame, "blue") is None


def test_any_colour_over_any_background_is_read_along_its_line():
    bg, colour = (16, 24, 32), (88, 196, 221)
    frame = blank(bg)
    paint_rect(frame, 500.5, 400.25, 620.0, 470.75, colour)
    paint_rect(frame, 900, 400, 1000, 470, (252, 98, 85))     # another colour: off the line
    expect(measure.read(frame, colour, background=bg), 500.5, 400.25, 620.0, 470.75, 0.05)
    with pytest.raises(ValueError):
        measure.read(frame, bg, background=bg)


def test_ink_too_faint_or_too_small_has_no_reading():
    faint = blank()
    paint_rect(faint, 100, 100, 200, 200, (255, 0, 0), opacity=0.05)
    assert measure.read(faint, "red") is None
    tiny = blank()
    paint_rect(tiny, 100.2, 100.2, 101.9, 140.0, (255, 0, 0))
    assert measure.read(tiny, "red") is None
    assert measure.agree(None, None) and not measure.agree(None, {"x": 0, "y": 0, "width": 1, "height": 1})


def test_a_frame_of_another_size_is_refused():
    with pytest.raises(ValueError):
        measure.read(np.zeros((540, 960, 3), dtype=np.uint8), "red")


def test_level_is_read_from_the_interior_not_from_the_brightest_pixel():
    frame = blank()
    paint_rect(frame, 100.0, 100.0, 180.0, 150.0, (100, 100, 100))
    frame[120, 140] = 128  # one pixel at the registered code must not pass the shape
    assert measure.read(frame, "white")["level"] == 100
    quarter = blank()
    paint_rect(quarter, 300.0, 300.0, 500.0, 500.0, (64, 64, 64))
    quarter[400, 400] = 128
    assert measure.read(quarter, "white")["level"] == 64
    stroke = blank()  # a stroke with rows it only partly covers: they are not its interior
    paint_rect(stroke, 300.0, 300.4, 500.0, 304.6, (255, 255, 255), opacity=0.5)
    assert measure.read(stroke, "white")["level"] == 128
    hair = blank()  # a thin diagonal: no pixel has ink all around it, so the box is read and the level is not
    for i in range(40):
        hair[300 + i, 300 + i:302 + i] = 128
    got = measure.read(hair, "white")
    assert got["level"] is None and got["width"] == pytest.approx(41 * PX) and got["height"] == pytest.approx(40 * PX)


def test_a_shape_moved_by_exactly_one_pixel_agrees_wherever_it_is():
    for left in (95.0, 96.0, 97.0, 959.0, 1700.0):
        a, b = blank(), blank()
        paint_rect(a, left, 300.0, left + 40.0, 340.0, (255, 0, 0))
        paint_rect(b, left + 1.0, 300.0, left + 41.0, 340.0, (255, 0, 0))
        ra, rb = measure.read(a, "red"), measure.read(b, "red")
        assert measure.agree(ra, rb) and not measure.agree(ra, dict(rb, x=rb["x"] + 1e-6 * PX))


def test_a_window_off_the_frame_reads_nothing():
    frame = blank()
    paint_rect(frame, 1000.0, 300.0, 1100.0, 400.0, (255, 0, 0))
    assert measure.read(frame, "red") is not None
    for window in ((-10, 3, -8, 2), (8, 3, 10, 2), (-1, 6, 1, 5), (-1, -5, 1, -6)):
        assert measure.read(frame, "red", window=window) is None


def test_a_frame_that_is_not_opaque_is_refused():
    frame = np.dstack([blank(), np.full((measure.HEIGHT, measure.WIDTH), 255, dtype=np.uint8)])
    paint_rect(frame[:, :, :3], 100.0, 100.0, 180.0, 150.0, (255, 0, 0))
    assert measure.read(frame, "red") is not None
    frame[0, 0, 3] = 0
    with pytest.raises(ValueError):
        measure.read(frame, "red")


def test_ink_box_of_fills_and_strokes():
    square = [np.array([[0, 0], [1, 0], [2, 0], [3, 0], [3, 0], [3, 1], [3, 2], [3, 3],
                        [3, 3], [2, 3], [1, 3], [0, 3], [0, 3], [0, 2], [0, 1], [0, 0]], dtype=float)]
    assert measure.ink_box(square, filled=True) == pytest.approx((0, 0, 3, 3))
    assert measure.ink_box(square, filled=False, stroke_width=0.2) == pytest.approx((-0.1, -0.1, 3.1, 3.1))  # mitred
    line = [np.array([[0, 0], [1, 0], [2, 0], [3, 0]], dtype=float)]
    assert measure.ink_box(line, filled=False, stroke_width=0.4) == pytest.approx((0, -0.2, 3, 0.2))  # flat ends
    bowed = [np.array([[0, 0], [-1, 2], [4, 2], [3, 0]], dtype=float)]
    x0, y0, x1, y1 = measure.ink_box(bowed, filled=True)
    assert -1 < x0 < 0 and 3 < x1 < 4 and y0 == 0 and y1 == pytest.approx(1.5)  # the curve, not its handles
    # A corner is mitred up to Cairo's limit of ten half-widths and bevelled past it. The
    # limit is met at an inside angle of 11.5 degrees: 30 degrees keeps its tip, 8 loses it.
    def wedge(degrees):
        t = np.radians(degrees)
        p = np.array([[4, 0], [0, 0], [4 * np.cos(t), 4 * np.sin(t)]])
        return [np.concatenate([np.linspace(p[i], p[i + 1], 4) for i in range(2)])]

    half = 0.05
    assert measure.ink_box(wedge(30), filled=False, stroke_width=2 * half)[0] == pytest.approx(
        -half / np.sin(np.radians(15)) * np.cos(np.radians(15)))
    assert measure.ink_box(wedge(8), filled=False, stroke_width=2 * half)[0] == pytest.approx(
        -half * np.sin(np.radians(8)))
    assert measure.ink_box(wedge(172), filled=False, stroke_width=2 * half)[1] == pytest.approx(
        -half / np.cos(np.radians(4)), abs=1e-3)  # nearly straight: the miter is the offset's own corner
    assert measure.ink_box([], filled=True) is None
    assert measure.union([(0, 0, 1, 1), None, (2, -1, 3, 0.5)]) == {"x": 1.5, "y": 0.0, "width": 3, "height": 2}


def test_png_round_trip(tmp_path):
    frame = blank()
    paint_disc(frame, 300.3, 200.6, 30.0, (255, 0, 0))
    measure.write_png(tmp_path / "f.png", frame)
    assert np.array_equal(measure.read_png(tmp_path / "f.png"), frame)


def test_the_composed_registration_matches_its_goldens():
    golden = json.loads((HERE / "goldens/v10_composed.json").read_text())
    assert golden["manim"] == "0.20.1" and golden["fps"] == registry.FPS == 30
    cases = {c["scene"]: c for c in golden["cases"]}
    assert set(cases) == set(registry.BY_NAME) and len(registry.SCENES) == 46
    assert [s["use"] for s in registry.SCENES] == sorted((s["use"] for s in registry.SCENES), reverse=True)
    for s in registry.ALL:
        c = cases[s["scene"]]
        n = s["frames"]["count"]
        frames = list(range(n)) if s["frames"]["registered"] == "all" else s["frames"]["registered"]
        assert c["frames"] == n and c["registered"] == frames and len(c["geometry"]) == len(frames)
        assert [q["colour"] for q in c["quantities"]] == [q["colour"] for q in s["quantities"]]
        assert all(len(f) == len(s["quantities"]) for f in c["geometry"])
        assert any(v is not None for f in c["geometry"] for v in f)
        assert s["rows"] and s["needs"]
        assert ("plays" in c) == (s in registry.CLOCK_SCENES)


def test_manims_frame_clock_in_the_goldens():
    """What `frame_clock="manim"` has to reproduce, read from the pinned release's goldens:
    its two frame counts, progress over an animation's own run time, the end state first
    shown on the next play's first frame, and a zero step on the first frame of each play."""
    golden = json.loads((HERE / "goldens/v10_composed.json").read_text())
    cases = {c["scene"]: c for c in golden["cases"]}
    for s in registry.CLOCK_SCENES:
        c = cases[s["scene"]]
        assert c["clock"] == s["clock"] == "manim" and c["plays"] == s["plays"] and sum(s["plays"]) == c["frames"]

    def xs(scene, quantity):
        return [f[quantity]["x"] for f in cases[scene]["geometry"]]

    # 0.52 s: 16 frames for a play and for a wait that steps an updater, 15 for a wait that steps none.
    assert cases["FractionalPlayAndWaits"]["plays"][:3] == [16, 15, 16]
    red, green, blue = (xs("FractionalPlayAndWaits", q) for q in range(3))
    assert red[15] < -1.0 and red[16] == pytest.approx(-1.0, abs=1e-9)  # the end is first shown by the next wait
    assert green[31:47] == pytest.approx([-5 + 3 * k / 30 for k in range(16)], abs=1e-9)  # 15 steps in 16 frames
    # 1.37 s at a linear rate: 42 frames, progress (k / 30) / 1.37, and the end on the frame after.
    assert blue[47:89] == pytest.approx([-4.5 + 6 * (k / 30) / 1.37 for k in range(42)], abs=1e-9)
    assert blue[88] < 1.5 and blue[89] == pytest.approx(1.5, abs=1e-9)

    # A member shorter than its play ends between frames 15 and 16 and holds; the longest ends after the last.
    red, green = xs("ShortMemberInAPlay", 0), xs("ShortMemberInAPlay", 1)
    assert red[15] < -1.0 and red[16:39] == pytest.approx([-1.0] * 23, abs=1e-9)
    assert green[38] < 1.0 and green[39] == pytest.approx(1.0, abs=1e-9)

    # Five plays and waits: on frame k of the play of index i, a stepped value has taken k - i steps of 1/30 s.
    red, green = xs("TimeStepAcrossPlays", 0), xs("TimeStepAcrossPlays", 1)
    plays = cases["TimeStepAcrossPlays"]["plays"]
    steps = [k - index for index in range(len(plays)) for k in range(sum(plays[:index]), sum(plays[:index + 1]))]
    assert green == pytest.approx([-5 + 2 * n / 30 for n in steps], abs=1e-9)
    assert red == pytest.approx(green, abs=1e-9)


def test_a_rate_function_is_read_through_the_coordinate_it_animates():
    """`linear` moves a tile from x = -2 to x = 2 in 30 frames: frame k is at -2 + 4 k / 30."""
    golden = json.loads((HERE / "goldens/v10_composed.json").read_text())
    case = next(c for c in golden["cases"] if c["scene"] == "RateFunctions01")
    red = [f[0]["x"] for f in case["geometry"]]
    assert red[:31] == pytest.approx([-2 + 4 * k / 30 for k in range(31)], abs=1e-9)
    assert red[30:] == pytest.approx([2.0] * 6, abs=1e-9)
