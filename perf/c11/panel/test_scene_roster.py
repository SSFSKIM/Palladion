"""The sampling frame must not silently drop alternate production layouts."""
from pathlib import Path

import pytest


def layout(path, directory, names):
    path.mkdir(exist_ok=True)
    (path/"scenes.py").write_text("".join(f"class {n}:\n def construct(self): pass\n" for n in names))
    for n in names:
        movie = path/directory/(n+".mp4")
        movie.parent.mkdir(exist_ok=True, parents=True)
        movie.write_bytes(n.encode())


def test_resolve_one_complete_base_directory_not_repairs_or_partial_batches(tmp_path):
    from perf.c11.panel.scene_roster import locate
    layout(tmp_path/"repair", "final_scenes", ["S01_Other"])
    layout(tmp_path, "media/videos/scenes/1080p30", ["S01_A"])
    names = ["S01_A", "S01b_B"]
    layout(tmp_path, "renders/1080p30", names)
    with (tmp_path/"scenes.py").open("a") as f:
        f.write("class Ladder:\n def build(self): pass\n")
    assert locate(tmp_path, "ap2-example") == (Path("scenes.py"), Path("renders/1080p30"), names)
    layout(tmp_path, "final_scenes", names)
    with pytest.raises(ValueError):
        locate(tmp_path, "ap2-example")


def test_no_reroll_for_a_missing_movie_or_missing_chapter(tmp_path):
    from perf.c11.panel.scene_roster import locate
    with pytest.raises(ValueError):
        locate(tmp_path, "calcab-example")
    layout(tmp_path/"chapter", "media/videos/scenes/1080p30", ["S01_A", "S02_B"])
    assert locate(tmp_path, "calcab-example")[0] == Path("chapter/scenes.py")
    (tmp_path/"chapter/media/videos/scenes/1080p30/S01_A.mp4").unlink()
    with pytest.raises(ValueError):
        locate(tmp_path, "calcab-example")


def test_draw_is_order_independent_and_requires_all_three_series():
    from perf.c11.panel.scene_roster import draw
    # Same name ranks regardless of the directory that supplied it.
    one = {"ap1-test": {"clips": [["S01_X", 1, "x"], ["S02_Y", 2, "y"]]},
           "ap2-test": {"clips": [["S01_P", 1, "p"]]},
           "apchem-test": {"clips": [["S01_C", 1, "c"]]}}
    first = draw(one)
    one["ap1-test"]["clips"].reverse()
    assert draw(one) == first
    assert first["ap2-test"] == "S01_P"
    del one["apchem-test"]
    with pytest.raises(ValueError):
        draw(one)


def test_sampling_frame_keeps_partial_batches_and_checks_each_executable_draw():
    from perf.c11.panel import scene_roster
    data = scene_roster.load()
    summary = scene_roster.summary(data)
    assert summary["all"]["missing"] == 35
    assert summary["all"]["partial"] == 2
    assert summary["all"]["old_changed"] == 8
    assert summary["all"]["clips"] == 1932
    assert summary["all"]["different_length"] == 6
    assert scene_roster.draw(data) == {
        "ap1-u4c01-momentum-impulse": "S05_Theorem",
        "ap2-u14c05-thin-film": "S05_WhichReflectionFlips",
        "apchem-u7c05-le-chatelier-q-vs-k": "S06_Squeeze"}
