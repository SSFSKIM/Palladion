import gzip
import json
from statistics import mean, median

from palladion_materializer.blobstore import BlobStore
import pytest

from perf.c11 import film, renderer_transfer, suite

needs_tools = pytest.mark.skipif(not (film.TOOL.exists() and (suite.BIN/"pld-overlay-pdl").exists() and (suite.BIN/"palladiond").exists()),
                                 reason="needs the release tools")
# A film's speech is bound by its lock, so it builds only where the blob store holds the takes: not on a hosted runner.
needs_takes = pytest.mark.skipif(not all(BlobStore.default().has(json.loads(p.read_text())["blob"]) for p in film.TAKES.values()),
                                 reason="needs the two locked takes in the blob store")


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
    record = json.loads((suite.ROOT/"perf/c11/film-cost.json").read_text())
    page = (suite.ROOT/"perf/c11/film.md").read_text()
    lines = [("scene", "two", "two shots"), ("scene", "four", "four"), ("scene", "no_clock", "the eight that never read the clock"),
             ("scene", "all", "all eleven"), ("own", "all", "all eleven, a clock of its own in each"),
             ("presence", "no_clock", "the eight, with *presence*"), ("presence", "all", "all eleven, with *presence*")]
    for clock, name, row in lines:
        cells = next(line for line in page.splitlines() if line.startswith(f"| {row} |")).split("|")[3:5]
        for renderer, cell in zip(("today", "new"), cells):
            alone, whole = (film.total(record[clock]["films"][name]["rows"], side, renderer) for side in ("alone", "film"))
            stated = [float(x) for x in cell.replace("→", " ").replace("s (", " ").replace("×)", " ").split()]
            assert stated[:2] == pytest.approx([alone, whole], rel=.005, abs=.006), (row, renderer)
            assert stated[2] == pytest.approx(whole/alone, abs=.06), (row, renderer)


def test_the_recorded_files_are_the_pages():
    record = json.loads((suite.ROOT/"perf/c11/film-files.json").read_text())
    page = (suite.ROOT/"perf/c11/film.md").read_text()
    sizes, kinds = ("1920x1080", "3840x2160"), ("film", "alone")
    edits = {(size, kind): [record[kind][size]["rows"][f"edit-{s}"] for s in film.SHOTS] for size in sizes for kind in kinds}
    def stated(row):
        return [float(c.split()[0]) for c in next(l for l in page.splitlines() if l.startswith(f"| {row} |")).split("|")[2:-1] if c.strip() != "–"]
    def first(size, kind):
        rows = record[kind][size]["rows"]
        return rows["first"]["wall_s"] if kind == "film" else sum(rows[f"first-{s}"]["wall_s"] for s in film.SHOTS)
    assert stated("from nothing") == pytest.approx([first(*at) for at in edits], abs=.6)
    for row, pick in (("after one shot's edit, median", median), ("the quickest edit", min), ("the slowest edit", max)):
        assert stated(row) == pytest.approx([pick(r["wall_s"] for r in rows) for rows in edits.values()], abs=.051), row
    assert stated("nothing changed") == pytest.approx([record["film"][s]["rows"]["again"]["wall_s"] for s in sizes], abs=.051)
    parts = dict([("chunk plan", "plan_s"), ("draw and encode", "draw_s"), ("the SDK's compile", "script_s"), ("build job", "build_s"), ("join", "join_s")])
    for row, field in parts.items():
        assert stated(row) == pytest.approx([median(r[field] for r in edits["1920x1080", k]) for k in kinds], abs=.051), row
    rest = [median(r["wall_s"] - sum(r[f] for f in parts.values()) for r in edits["1920x1080", k]) for k in kinds]
    assert stated("the scripts, Python's start and exit") == pytest.approx(rest, abs=.051)


@needs_tools
@needs_takes
def test_a_shot_shows_the_same_in_the_film_as_alone():
    """Recap leaves many objects to cut. Physics holds some from its first frame, paints them over later ones and reads
    the clock: what rounds differently there may show a frame early or late, and nothing else may differ."""
    with film.Built(("recap_native", "physics")) as built:
        rows = film.check(built, jobs=4)
        assert rows["recap_native"] == [] and 0 < len(rows["physics"]) < 111
        assert all(0 <= n < 1000 for _, n, _ in rows["physics"])
        # The two comparisons see a wrong frame.
        assert film.keys(built.film, 3, 1)[2] != film.keys(built.package("physics"), 3, 1)[2]
        assert (film.picture(built.film, 1439 + 600, built.env) != film.picture(built.package("physics"), 700, built.env)).any()


@needs_tools
@needs_takes
def test_a_3d_shot_leaves_the_flat_ones_beside_it_as_they_are():
    with film.Built(film.MIXED) as built:
        other = film.unlike(built, jobs=4)
    assert other["recap_native"] == other["worked"] == []


@needs_tools
@needs_takes
def test_keys_taken_in_stretches_are_the_whole_videos():
    with film.Built(("area_scale_native",), alone=False) as built:
        assert film.keys(built.film, 625, 3) == film.keys(built.film, 625, 1)


@needs_takes
def test_the_edits_of_the_sound_move_the_lines_after_or_change_one(tmp_path):
    names, lines = ("recap_native", "worked", "physics"), {}
    for name, how in dict(before={}, longer=dict(longer=30), words=dict(words=True)).items():
        (tmp_path/name).mkdir()
        film.stage(tmp_path/name, names, form="list", **how)
        lines[name] = json.loads((tmp_path/name/"film.json").read_text())["narration"]
    at = lambda name, *keys: [tuple(n[k] for k in keys) for n in lines[name]]
    assert [b - a for (a,), (b,) in zip(at("before", "frame"), at("longer", "frame")) if a >= 1439] == [30]*sum(n["frame"] >= 1439 for n in lines["before"])
    assert at("words", "frame") == at("before", "frame")
    changed = [(a, b) for a, b in zip(lines["before"], lines["words"]) if a != b]
    (a, b), = changed
    assert a["take"] != b["take"] and a["text"] != b["text"]


def test_a_timed_run_needs_the_compiled_sdk(tmp_path):
    script = tmp_path/"scene.py"
    script.write_text("import json, pathlib, sys\nout = pathlib.Path(sys.argv[sys.argv.index('--out') + 1]); out.mkdir()\n"
                      "(out/'report.json').write_text(json.dumps(dict(expression_nodes=dict(nodes='compiled'),"
                      " wire_writer=dict(writer='python', reason='not built'))))\n")
    with pytest.raises(ValueError, match="compiled writer: not built"):
        film.finish(script, tmp_path/"out", None, "1920x1080")


@needs_tools
@needs_takes
def test_every_shot_of_the_list_is_the_shot_alone():
    """All eleven, those that set a timeline and those that play."""
    with film.Built(film.SHOTS, form="list") as built:
        for name, _, frames in built.spans():
            assert film.keys(built.placed(name), frames, 4) == film.keys(built.package(name), frames, 4), name


@needs_tools
@needs_takes
def test_a_shot_of_a_list_is_the_same_wherever_it_stands():
    """`physics` reads the clock: in one scene with another shot before it, it gives other frames."""
    names = ("recap_native", "physics")
    with film.Built(names, form="list") as built, film.Built(names, form="list", alone=False, longer=10) as longer:
        plan = json.loads(built.film.read_text())
        assert [(s["name"], s["first"], s["end"]) for s in plan["shots"]] == [("recap_native", 0, 1439), ("physics", 0, 1110)]
        assert longer.placed("physics").read_bytes() == built.placed("physics").read_bytes()
        held = film.keys(longer.placed("recap_native"), 1449, 4)
        assert held[:1439] == film.keys(built.package("recap_native"), 1439, 4) and set(held[1439:]) == {held[1438]}


def test_the_new_renderers_film_is_what_the_page_says():
    record, page = (suite.ROOT/"perf/c11/film-master.json").read_text(), (suite.ROOT/"perf/c11/film.md").read_text()
    record = json.loads(record)
    wall = {p: {t: median(v) for t, v in turns.items()} for p, turns in record["master"]["wall_s"].items()}
    assert "| 182 s | **19.6 s** |" in page and [round(wall[p]["again"], 1) for p in ("present", "n5")] == [181.9, 19.6]
    assert "| 183 s | 21.6 s |" in page and [round(wall[p]["first"], 1) for p in ("present", "n5")] == [183.2, 21.6]
    alone = json.loads(gzip.decompress(renderer_transfer.RECORD.read_bytes()))["master-1080p"]
    alone = [alone[n.removesuffix("_native")] for n in film.SHOTS]
    assert sum(s["frames"] for s in alone) == record["master"]["frames"]
    assert "| 61 s | 17.6 s |" in page
    assert [round(sum(mean(s["seconds"][p]["again"]) for s in alone), 1) for p in renderer_transfer.RENDERERS] == [61.0, 17.6]
    pictures = record["pictures"]
    assert pictures["compared"] == 20271 and (pictures["least_db"], round(pictures["median_db"])) == (50.31, 66)
    assert round(1 - pictures["bytes"]["loop"]/pictures["bytes"]["today"], 2) == .04
