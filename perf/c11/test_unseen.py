import json
from math import log10

import pytest

from perf.c11 import suite, unseen


def test_the_topics_follow_the_frozen_tree_and_skip_what_was_used():
    first = unseen.draw("0"*40)
    assert {f: len(t) for f, t in first.items()} == {"mathematics": 4, "science": 4, "3D with light": 4, "illustrated film": 1}
    assert first != unseen.draw("1"*40) and first == unseen.draw("0"*40)
    assert {c.split("-")[0] for c in first["science"]} == {"ap1", "ap2", "apchem"} and {c.split("-")[0] for c in first["mathematics"]} == {"calcab", "linalg"}
    topics = {t for family in first.values() for t in family}
    again = {t for family in unseen.draw("0"*40, topics).values() for t in family}
    assert len(topics) == len(again) == 13 and not topics & again


def test_no_tree_draws_a_chapter_of_the_library():
    chapters = {s[1] for s in suite.SHOTS.values()}
    assert "linalg-u4c01-determinants" in chapters
    for n in range(12):  # with the library let in, six draws of ten hold one of its chapters
        assert not chapters & {t for family in unseen.draw(f"{n:040x}").values() for t in family}


def test_a_shot_without_a_video_of_the_new_renderer_is_named_and_not_averaged_in():
    made = lambda seconds, frames, renderer="loop": dict(masters=[dict(seconds=s, frames=frames, rendered=frames//2, renderer=renderer) for s in seconds], changed=dict(wall_s=seconds[0]))
    about = {n: dict(family="science", topic=n) for n in "abcd"}
    rows = dict(a=made((2., 4.), 1800), b=made((9., 9.), 3600), c=made((50., 50.), 1800, "present"), d=dict(nothing={}, failed="no video"))
    s = unseen.score(dict(shots=about, sizes=dict(x=rows)), "x")["science"]
    assert s["shots"] == 2 and s["missing"] == ["c", "d"]
    assert s["seconds"] == 18000*(3+9)/5400 and s["distinct"] == .5 and s["changed"] == 9.


def test_a_film_is_measured_in_each_of_its_shots_where_it_stands_in_the_video(tmp_path):
    assert unseen.parts(tmp_path, 1800) == [(tmp_path/"scene.pldn", 0, 1800, 0)]
    # A film's file names the frames of its own that each shot shows.
    (tmp_path/"scene.film.json").write_text(json.dumps(dict(shots=[dict(name="a", package="a/a.pldn", first=30, end=600), dict(name="b", package="b/b.pldn", first=0, end=900)])))
    assert unseen.parts(tmp_path, 1470) == [(tmp_path/"a/a.pldn", 30, 600, 0), (tmp_path/"b/b.pldn", 0, 900, 570)]


def test_flat_pictures_are_pooled_by_family_and_the_two_files_told_apart():
    pass_ = dict(mse=1., worst=3., over=0, step_mse=1., step_worst=1., step_over=0, delta_e=1.)
    row = lambda luma: dict(frame=1, height=1080, passes=dict(tier0=dict(pass_, mse=2.), coverage2d=dict(pass_, file=[luma, 1., 1.]), eight_bits=dict(file=[4*luma, 1., 1.])))
    about = dict(shots=dict(a=dict(family="science"), b=dict(family="science"), c=dict(family="3D with light")))
    seen = [dict(shot="a", rows=[row(1.)]), dict(shot="b", rows=[row(3.), dict(row(9.), height=2160)]), dict(shot="c", rows=[dict(frame=1, height=1080, refused="pld-both-passes")])]
    found = unseen.accuracy(about, seen, "1920x1080")
    assert list(found) == ["science"] and found["science"]["shots"] == found["science"]["better"] == 2
    assert found["science"]["coverage2d"]["luma"] == pytest.approx(10*log10(255**2/2)) and found["science"]["eight_bits"]["luma"] == pytest.approx(10*log10(255**2/8))


def test_a_shots_script_is_told_from_its_renderer_and_a_missing_video_from_a_slow_one():
    whole = dict(wall_s=10., plan_s=1., draw_s=5., join_s=.5)
    made = dict(nothing=whole, changed=dict(whole, wall_s=8.), masters=[dict(seconds=3., frames=1800, rendered=900, fps=60., renderer="loop")]*2)
    record = dict(shots=dict(a=dict(family="science"), b=dict(family="science")), sizes={"1920x1080": dict(a=made, b=dict(failed="no video")), "3840x2160": dict(a=made, b={})})
    assert unseen.table(record)[-2:] == ["| `a` | 30 | 50% | 30.0 | 30.0 | 10.0 | 3.5 | 8.0 | 1.5 |", "| `b` | – | – | – | – | – | – | – | – |"]
    assert unseen.held(record, "science") == pytest.approx(30*13900/9000)
