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
