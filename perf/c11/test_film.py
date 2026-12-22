import json

import pytest

from perf.c11 import film, suite

needs_tools = pytest.mark.skipif(not (film.TOOL.exists() and (suite.BIN/"pld-overlay-pdl").exists() and (suite.BIN/"palladiond").exists()),
                                 reason="needs the release tools")


def test_takes_stay_inside_their_shot_and_never_overlap():
    shots = [dict(frames=100), dict(frames=2000), dict(frames=700)]
    seconds = dict(long=56.5, short=11.0)
    said = film.speech(shots, seconds)
    assert [(n["take"], n["frame"]) for n in said] == [("long", 115), ("short", 2115), ("short", 2456)]
    edges = [(n["frame"], n["frame"] + seconds[n["take"]]*film.FPS) for n in said]
    assert all(b <= c for (_, b), (c, _) in zip(edges, edges[1:])) and edges[0][1] <= 2100 and edges[-1][1] <= 2800


def test_an_edit_changes_one_shot_and_nothing_else(tmp_path):
    for name, edit in (("a", None), ("b", "mvt_native")):
        (tmp_path/name).mkdir()
        film.stage(tmp_path/name, edit=edit)
    files = {n: {p.relative_to(tmp_path/n): p.read_bytes() for p in (tmp_path/n).rglob("*") if p.is_file()} for n in "ab"}
    assert files["a"].keys() == files["b"].keys()
    changed = [str(p) for p in files["a"] if files["a"][p] != files["b"][p]]
    assert changed == ["perf/c11/library/mvt/native/scene.py"]
    plan = json.loads(files["a"][(tmp_path/"a/film.json").relative_to(tmp_path/"a")])
    assert [s["name"] for s in plan["shots"]] == list(film.SHOTS) and sum(s["frames"] for s in plan["shots"]) == 20271
    with pytest.raises(ValueError, match="not in the film"):
        (tmp_path/"c").mkdir()
        film.stage(tmp_path/"c", film.SHOTS[:2], edit="mvt_native")


def test_the_recorded_costs_are_the_pages():
    films = json.loads((suite.ROOT/"perf/c11/film-cost.json").read_text())["films"]
    page = (suite.ROOT/"perf/c11/film.md").read_text()
    for name, row in dict(two="two shots", four="four", no_clock="the eight that never read the clock", all="all eleven").items():
        cells = next(line for line in page.splitlines() if line.startswith(f"| {row} |")).split("|")[3:5]
        for renderer, cell in zip(("today", "new"), cells):
            alone, whole = (film.total(films[name]["rows"], side, renderer) for side in ("alone", "film"))
            stated = [float(x) for x in cell.replace("→", " ").replace("s (", " ").replace("×)", " ").split()]
            assert stated[:2] == pytest.approx([alone, whole], rel=.005, abs=.006), (name, renderer)
            assert stated[2] == pytest.approx(whole/alone, abs=.06), (name, renderer)


@needs_tools
def test_a_shot_looks_the_same_in_the_film_as_alone():
    """Physics holds objects from its first frame, reads the clock and paints over later ones; recap leaves many to cut."""
    with film.Built(("recap_native", "physics")) as built:
        rows = film.check(built, jobs=4)
        assert len(rows) == 20 and not [r for r in rows if r[2]]
        # The comparison sees a wrong frame.
        assert (film.picture(built.film, 1439 + 600, built.env) != film.picture(built.package("physics"), 700, built.env)).any()


@needs_tools
def test_keys_taken_in_stretches_are_the_whole_videos():
    with film.Built(("area_scale_native",), alone=False) as built:
        assert film.keys(built.film, 625, 3) == film.keys(built.film, 625, 1)
