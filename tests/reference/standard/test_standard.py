"""compare.py on pictures whose differences are known, and frames.py's choice."""
import json
import sys
from pathlib import Path

import numpy as np
import pytest

sys.path.insert(0, str(Path(__file__).parent))
import compare  # noqa: E402
import frames  # noqa: E402

W, H = 80, 48


def exact(directory, codes, error=0.0, **record):
    directory.mkdir(parents=True, exist_ok=True)
    (np.asarray(codes, np.float64) / 255).astype("<f4").tofile(directory / "picture.f32")
    np.broadcast_to(np.asarray(error, "<f4"), codes.shape).astype("<f4").tofile(directory / "error.f32")
    (directory / "record.json").write_text(json.dumps({"scene": "s", "frame": 0, "width": W, "height": H, "tolerance": 0.25,
                                                       "seed": 1, "renderer": "1", **record}))
    return directory


def png(path, codes):
    compare.write_png(path, np.floor(np.clip(codes, 0, 255) + .5).astype(np.uint8))
    return path


@pytest.fixture
def ramp():
    x = np.linspace(20.3, 60.9, W)
    return np.repeat(np.repeat(x[None, :, None], H, 0), 3, 2)


def test_rounding_alone_is_no_difference(tmp_path, ramp):
    r = compare.compare(exact(tmp_path / "e", ramp), png(tmp_path / "a.png", ramp))[0]
    assert r["verdict"] and r["real"] == 0 and r["all"]["max"] <= .5 + 1e-4 and r["edges"] is None


def test_a_patch_is_found_where_it_is(tmp_path, ramp):
    wrong = ramp.copy()
    wrong[10:14, 33:39, 1] += 5
    r, *_, real = compare.compare(exact(tmp_path / "e", ramp), png(tmp_path / "a.png", wrong))
    assert r["real"] == 24 and real[10:14, 33:39].all()
    assert r["groups"] == 1 and r["places"][0]["box"] == [33, 10, 39, 14]
    assert r["places"][0]["mean"][1] == pytest.approx(5, abs=.5) and abs(r["places"][0]["mean"][0]) <= .5


def test_what_the_error_explains_is_not_real_and_unproven_pixels_are_not_measured(tmp_path, ramp):
    wrong = ramp.copy()
    wrong[:, :40] += .9
    error = np.zeros_like(ramp)
    error[:, :40] = .24
    r = compare.compare(exact(tmp_path / "e", ramp, error), png(tmp_path / "a.png", wrong))[0]
    assert r["real"] == 0 and r["verdict"]
    error[:, :40] = .26
    r = compare.compare(exact(tmp_path / "f", ramp, error), png(tmp_path / "a.png", wrong))[0]
    assert r["unproven"] == .5 and not r["verdict"] and r["all"]["max"] <= .5 + 1e-4
    error[:] = np.nan
    assert compare.compare(exact(tmp_path / "g", ramp, error), png(tmp_path / "a.png", wrong))[0]["all"] is None


def test_a_second_look_replaces_the_first(tmp_path, ramp):
    first = ramp.copy()
    first[5, 5] += 3  # the exact picture's own mistake there
    again = np.full_like(ramp, np.nan)
    again[5, 5] = ramp[5, 5]
    e, a = exact(tmp_path / "e", first), png(tmp_path / "a.png", ramp)
    assert compare.compare(e, a)[0]["real"] == 1
    r = compare.compare(e, a, exact(tmp_path / "again", again, seed=2))[0]
    assert r["real"] == 0 and r["confirmed"] == 1
    with pytest.raises(SystemExit, match="same seed"):
        compare.compare(e, a, exact(tmp_path / "same", again))
    with pytest.raises(SystemExit, match="differs in renderer"):
        compare.compare(e, a, exact(tmp_path / "other", again, seed=2, renderer="2"))


def test_the_largest_change_at_half_the_step_excuses_nothing(tmp_path, ramp):
    wrong = ramp.copy()
    wrong[10:14, 33:39] += 5
    e = exact(tmp_path / "e", ramp, .1, step_change={"formula": .03, "formula_largest": 6.0, "formula_noise": .02})
    r = compare.compare(e, png(tmp_path / "a.png", wrong))[0]
    assert r["real"] == 24 and r["step_error"] == pytest.approx((.03 ** 2 - .02 ** 2) ** .5)
    e = exact(tmp_path / "f", ramp, .1, step_change={"formula": 2.0, "formula_largest": 6.0, "formula_noise": .02})
    assert compare.compare(e, png(tmp_path / "a.png", wrong))[0]["real"] == 0


def test_a_real_pixel_that_comes_back_unproven_stays_open(tmp_path, ramp):
    wrong = ramp.copy()
    wrong[5, 5:7] += 5
    again, error = np.full_like(ramp, np.nan), np.zeros_like(ramp)
    again[5, 5:7] = ramp[5, 5:7]
    error[5, 5] = .3
    r = compare.compare(exact(tmp_path / "e", ramp), png(tmp_path / "a.png", wrong), exact(tmp_path / "again", again, error, seed=2))[0]
    assert (r["real"], r["asked_again"], r["open"], r["verdict"]) == (1, 1, 1, False) and r["open_largest"] > 4
    assert "1 of 1, 1 open" in compare.table([("s", r)]) and "no verdict" in compare.table([("s", r)])


def test_a_second_draw_of_another_picture_is_refused_and_what_is_left_out_is_said(tmp_path, ramp):
    e, a = exact(tmp_path / "e", ramp, left_out={"image": 3, "text": 0}, fill_whole=True), png(tmp_path / "a.png", ramp)
    assert "(without image)" in compare.table([("s", compare.compare(e, a)[0])])
    with pytest.raises(SystemExit, match="differs in fill_whole"):
        compare.compare(e, a, exact(tmp_path / "again", ramp, seed=2, left_out={"image": 3, "text": 0}, fill_whole=False))


def test_a_picture_by_the_other_order_of_look_and_mean_is_refused(tmp_path, ramp):
    a = png(tmp_path / "a.png", ramp)
    old, new = exact(tmp_path / "old", ramp, look="film"), exact(tmp_path / "new", ramp, look="film", look_at="place")
    for e, rule, other in ((old, "pixel", "place"), (new, "place", "pixel")):
        assert compare.compare(e, a, look=rule)[0]["verdict"]
        with pytest.raises(SystemExit, match=f"the look at each {rule}"):
            compare.compare(e, a, look=other)
    for name, codes in (("picture", ramp + 9), ("error", ramp * 0)):
        (codes / 255).astype("<f4").tofile(new / f"{name}_pixel.f32")
    assert compare.compare(new, a, look="pixel")[0]["all"]["mean"][0] == pytest.approx(-9, abs=.1)
    assert compare.compare(new, a)[0]["all"]["mean"][0] == pytest.approx(0, abs=.1)
    assert "averaged over the pixel first" in compare.table([("s", compare.compare(old, a, look="pixel")[0])])


def test_sizes_must_agree(tmp_path, ramp):
    with pytest.raises(SystemExit, match="the exact picture 80x48"):
        compare.compare(exact(tmp_path / "e", ramp), png(tmp_path / "a.png", ramp[:, :-1]))


def test_oklab_of_white_and_the_primaries():
    lab = compare.oklab(np.array([[255., 255, 255], [255, 0, 0], [0, 0, 0]]))
    assert lab[0] == pytest.approx([1, 0, 0], abs=1e-4) and lab[1] == pytest.approx([.62796, .22486, .12585], abs=1e-4)
    assert lab[2] == pytest.approx([0, 0, 0], abs=1e-9)


def test_frames_are_the_names_alone():
    assert frames.chosen("cats", 900) == frames.chosen("cats", 900) and len(set(frames.chosen("cats", 900))) == 3
    assert frames.chosen("cats", 900) != frames.chosen("saddle", 900)
    assert frames.chosen("cats", 2) == [0, 1] and frames.chosen("cats", 1) == [0]
    assert all(0 <= f < 7 for name in "abcdefgh" for f in frames.chosen(name, 7))


def test_the_fill_of_before_the_52nd_is_no_standard_for_an_engine_of_now(tmp_path, ramp):
    e, a = exact(tmp_path / "e", ramp, fill_lean=0.5), png(tmp_path / "a.png", ramp)
    with pytest.raises(SystemExit, match="before the 52nd"):
        compare.compare(e, a)
    assert compare.compare(e, a, old_fill=True)[0]["verdict"]
    assert compare.compare(exact(tmp_path / "f", ramp, fill_rule="measured 52"), a)[0]["verdict"]
