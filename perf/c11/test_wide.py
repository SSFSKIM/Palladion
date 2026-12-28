"""The wide set's lot: see wide.md."""
import json

from perf.c11 import wide

POOL = json.loads((wide.HERE/"pool.json").read_text())
KINDS = wide.of_kinds(json.loads((wide.HERE/"works.json").read_text()))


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


def test_eight_kinds_of_shot_stand_beside_four_subjects_and_no_film_twice():
    kinds = wide.drawn(KINDS, "a", 8, POOL)
    assert len(kinds) == 8 == len({f["id"] for f in kinds.values()}) and set(KINDS) == set(wide.KINDS) and min(map(len, KINDS.values())) >= 8
    assert all(kinds[k]["spatial"] == (k in wide.SPATIAL) for k in kinds if k in wide.SPATIAL|wide.FLAT)
    before = wide.drawn(POOL, "a", 12)
    subjects = wide.drawn(POOL, "b", 4, before)
    assert len(subjects) == 4 and sum(before.get(f) == film for f, film in subjects.items()) >= 3
    first = wide.drawn(KINDS, "a", 8, None, lambda kind, film: film["title"] != kinds.get("acting", {}).get("title"))
    assert all(first[k] == kinds[k] for k in kinds if k not in ("acting", "action", "creature", "effect", "world")) and first["acting"] != kinds["acting"]


def test_no_film_is_drawn_for_a_kind_and_a_subject():
    kept = None
    for n in range(40):
        kept = wide.drawn_round(f"{n:040}", 8, 4, kept)
        assert len(kept) == 12 == len({film["id"] for film in kept.values()})


def test_authors_of_three_dimensional_kinds_are_told_so(tmp_path, monkeypatch):
    monkeypatch.setattr(wide, "makers_say", lambda kind, film: True)
    films = wide.stage("a", tmp_path/"round", ["host"], 9, 2)
    assert {"acting", "creature", "acting_drawn"} <= set(films)
    assert all((wide.FORM in (tmp_path/"round"/f/"brief.txt").read_text()) == film["spatial"] for f, film in films.items())


def test_an_author_reads_what_a_story_films_makers_say_and_nothing_else_of_theirs():
    said = """TheCGBros Presents "Swing to the Moon" - by ESMA - Living in the forest, little spider Temi dreams of catching the Moon. For that, she will do anything.

TEAM - Directors: A, B, C
Follow us on https://example.com and see the rest."""
    assert wide.told(said) == "Living in the forest, little spider Temi dreams of catching the Moon. For that, she will do anything."
    assert wide.told("Follow the makers at https://example.com\nMusic by a friend") is None and wide.told("thanks to our teacher and to all who helped with the sound of it.") is None
    assert "Its makers say" not in wide.OF_A_KIND and "{said}" in wide.OF_A_KIND and "{shot}" in wide.OF_A_KIND and "trailer" not in wide.OF_A_KIND and "best films of its kind" in wide.OF_A_KIND


def test_a_film_is_named_without_its_channel_or_its_part():
    for title, name in (("2008 - Big Buck Bunny - by Blender Institute", "Big Buck Bunny"), ("The American Revolution  - OverSimplified (Part 1)", "The American Revolution"),
                        ("Unfolding The Dragon | Fractal Curve |", "Unfolding The Dragon"), ("How humanity got hooked on coffee - Jonathan Morris", "How humanity got hooked on coffee"),
                        ("Brahms, Romanze (opus 118 no. 5)", "Brahms, Romanze (opus 118 no. 5)"), ("E=mc² is Incomplete", "E=mc² is Incomplete"),
                        ('CGI Animated Short Film: "Mind Games" by Somebody | CGMeetup', "Mind Games"), ("MEMO | Animation Short Film 2017 - GOBELINS", "MEMO"), ("Max Cooper - Waves (official video by Somebody)", "Waves")):
        assert wide.plain(title) == name


def test_every_field_has_free_films_and_the_best_pairs_hide_whose_is_whose(tmp_path):
    free = json.loads((wide.HERE/"free.json").read_text())
    assert set(free)-{"missing"} == {*wide.FIELDS, *wide.KINDS} and all(len(films) >= 3 and all(r["file"].startswith("http") and r["terms"] for r in films) for f, films in free.items() if f != "missing")
    for name, rate, names in (("ours", 60, ["food", "music", "history"]), ("theirs", 24, ["food-1", "food-2", "music-1", "history-1", "history-2", "physics-1", "physics-2", "chemistry-1"])):
        for shot in names:
            (tmp_path/name/shot).mkdir(parents=True)
            wide.subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-f", "lavfi", "-i", f"testsrc2=s=320x180:r={rate}:d=2", "-c:v", "mpeg4", tmp_path/name/shot/"master.mp4"], check=True)
        wide.moments(tmp_path/name, tmp_path/(name+"-seen"), slow=True)
    (tmp_path/"round.json").write_text(json.dumps(dict(tree="a", films=dict.fromkeys(("food", "music", "history")))))
    key = wide.best(tmp_path, tmp_path/"ours-seen", tmp_path/"theirs-seen", tmp_path/"judges")
    assert len(key) == 4 and [r["field"] for r in key if "ours" not in r.values()] == ["physics"] and sorted(r["field"] for r in key if "ours" in r.values()) == ["food", "history", "music"]
    assert all(len(list((tmp_path/"judges"/f"pair-{r['pair']:02}").iterdir())) == 10 for r in key)
    assert not any("ours" in p.read_text() for p in (tmp_path/"judges").glob("*.txt")) and (tmp_path/"judges-key.json").exists()
