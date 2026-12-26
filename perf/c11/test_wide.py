"""The wide set's lot: see wide.md."""
import json

from perf.c11 import wide

POOL = json.loads((wide.HERE/"pool.json").read_text())


def test_the_pool_has_films_for_every_field_and_none_that_is_held_out():
    assert set(POOL) == set(wide.FIELDS) and min(map(len, POOL.values())) >= 8
    names = [r["title"] for films in POOL.values() for r in films]
    assert not [n for n in names if wide.re.search(wide.HELD_OUT, n, wide.re.I)]


def test_a_round_is_drawn_by_the_tree_half_in_space_and_keeps_two_films_in_three():
    first = wide.drawn(POOL, "a", 12)
    assert first == wide.drawn(POOL, "a", 12) != wide.drawn(POOL, "b", 12)
    assert len(first) == 12 and 5 <= sum(f["spatial"] for f in first.values()) <= 8
    second = wide.drawn(POOL, "b", 12, first)
    assert len(second) == 12 and sum(second.get(f) == film for f, film in first.items()) >= 8


def test_a_film_is_named_without_its_channel_or_its_part():
    for title, name in (("2008 - Big Buck Bunny - by Blender Institute", "Big Buck Bunny"), ("The American Revolution  - OverSimplified (Part 1)", "The American Revolution"),
                        ("Unfolding The Dragon | Fractal Curve |", "Unfolding The Dragon"), ("How humanity got hooked on coffee - Jonathan Morris", "How humanity got hooked on coffee"),
                        ("Brahms, Romanze (opus 118 no. 5)", "Brahms, Romanze (opus 118 no. 5)"), ("E=mc² is Incomplete", "E=mc² is Incomplete")):
        assert wide.plain(title) == name
