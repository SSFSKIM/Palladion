from perf.c11 import suite, unseen


def test_the_topics_follow_the_frozen_tree_and_skip_what_was_used():
    first = unseen.draw("0"*40)
    assert {f: len(t) for f, t in first.items()} == {"mathematics": 4, "science": 4, "3D with light": 4, "illustrated film": 1}
    assert first != unseen.draw("1"*40) and first == unseen.draw("0"*40)
    assert {c.split("-")[0] for c in first["science"]} == {"ap1", "ap2", "apchem"} and {c.split("-")[0] for c in first["mathematics"]} == {"calcab", "linalg"}
    topics = {t for family in first.values() for t in family}
    again = {t for family in unseen.draw("0"*40, topics).values() for t in family}
    assert len(topics) == len(again) == 13 and not topics & again
    assert not (topics | again) & {s[1][0] for s in suite.SHOTS.values()}
