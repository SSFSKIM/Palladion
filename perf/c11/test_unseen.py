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
