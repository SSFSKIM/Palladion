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
