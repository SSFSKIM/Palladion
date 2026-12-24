import json
from statistics import median
import subprocess
import sys

from perf.c11 import film_edit, suite
from perf.c11.test_film import needs_takes, needs_tools


def test_the_film_is_five_minutes_in_files_of_its_shots(tmp_path):
    script = film_edit.stage(tmp_path)
    assert sum(suite.SHOTS[suite.NATIVE_CUTS.get(n, n)][3] for n in film_edit.SHOTS) == 9280
    assert all(f'P.Shot("{n}.py")' in script.read_text() for n in film_edit.SHOTS)
    for n in film_edit.SHOTS:
        compile((tmp_path/f"{n}.py").read_text(), n, "exec")
        bound = {p.stem for p in (tmp_path/f"{n}.lock/assets/narr").iterdir()}
        assert bound == {line for line in (tmp_path/f"{n}.py").read_text().split("'")[1::2]}


def test_an_edit_changes_one_shots_files_and_stands_on_the_ones_before(tmp_path):
    def files():
        return {str(p.relative_to(tmp_path)): p.read_bytes() for p in tmp_path.rglob("*") if p.is_file()}

    film_edit.stage(tmp_path)
    first = before = files()
    for kind, names in film_edit.EDITS.items():
        for n in names:
            film_edit.edit(tmp_path, n, kind)
            now = files()
            changed = {f for f in now if now[f] != before.get(f)}
            shot, = suite.catalog([n])["shots"]
            assert changed and {f for f in changed if f.endswith(".py")} == {shot["script"] if kind == "picture" else f"{n}.py"}
            assert all(f.startswith(f"{n}.lock/") for f in changed if not f.endswith(".py"))
            before = now
    assert before["impulse.py"].count(b"AREA)") == first["impulse.py"].count(b"AREA)")+1 and before["worked.py"] == first["worked.py"].replace(b"held=0", b"held=1")


def test_the_figures_leave_out_the_first_unchanged_run_of_each_sitting():
    row = lambda whole, kind="unchanged", edited=None: dict(command="python", kind=kind, edited=edited, whole=whole, video_written=1., video_named=2.,
                                                           scenes=dict(a=dict(over=whole/2), b=dict(over=whole/4)), master=dict(sound=0.), ahead=dict(used=whole < 8))
    sitting = dict(rows=[row(9.), row(3.), row(2.), row(4., "picture", "b"), row(8., "picture", "a")])
    assert film_edit.told([sitting, sitting], "python", "unchanged")["slowest"] == 3.
    found = film_edit.told([sitting], "python", "picture")
    assert (found["edits"], found["own"], found["scenes"], found["whole"], found["missed"]) == (2, 2.5, 3., 6., 1)


def test_the_page_says_what_the_record_holds():
    record, page = json.loads(film_edit.RECORD.read_text()), film_edit.RECORD.with_suffix(".md").read_text()
    assert "\n".join(film_edit.tables(record)) == "\n\n".join(p.strip("\n") for p in page.split("\n\n") if p.startswith("| Seconds"))
    said = " ".join(page.replace("*", "").split())
    of = lambda landing, size="1920x1080": {k: film_edit.told(record[landing][size], "preview", k) for k in film_edit.SAYS}
    now, before, first, wide = of("49th so far"), of("48th"), of("47th"), of("48th", "3840x2160")
    assert "at 1080p: {:.2f} s after one to a shot's picture, {:.2f} to {:.2f} after one that moves or changes the sound".format(*(now[k]["whole"] for k in ("picture", "longer", "words"))) in said
    assert "takes {:.1f} and {:.1f} to {:.1f} s, the forty-seventh {:.1f} and {:.1f} to {:.1f}".format(
        *(sorted(at[k]["whole"] for k in ("picture", "longer", "words"))[i] for at in (before, first) for i in range(3))) in said
    assert sum(now[k]["edits"] for k in film_edit.EDITS) == 2*15 and round(max(t["slowest"] for t in now.values()), 1) == 1.2
    assert not any(t["missed"] for at in (now, before, wide) for t in at.values())
    assert {round(now[k]["sound"], 1) for k in ("longer", "words")} == {.3} and {round(now[k]["written"], 2) for k in ("longer", "words")} <= {.79, .85}
    assert all(1 <= round(at[k]["sound"], 1) <= 1.2 for at in (before, wide) for k in ("longer", "words"))
    rows = [r for s in record["49th so far"]["1920x1080"] for r in s["rows"] if r["edited"]]
    over = {n: median(r["scenes"][n]["over"] for r in rows if r["command"] == "preview") for n in film_edit.SHOTS}
    assert {round(v, 1) for v in over.values()} <= {.3, .4} and round(now["picture"]["scenes"], 1) in (.4, .5)
    assert round(film_edit.told(record["49th so far"]["1920x1080"], "python", "picture")["scenes"], 1) == 1.
    assert max(r["master"]["rendered"] for r in rows if r["kind"] != "picture") < 90
    assert {r["master"]["rendered"] for r in rows if r["kind"] == "picture"} == {459, 218, 1029, 448, 352, 440}
    sittings = record["49th so far"]["1920x1080"] + record["48th"]["3840x2160"]
    slow = [max((r for r in s["rows"] if r["edited"] and r["command"] == "preview"), key=lambda r: r["whole"]-9*(r["kind"] != "picture")) for s in sittings]
    assert {r["edited"] for r in slow} == {"physics"} and [round(r["whole"], 1) for r in slow] == [1.2, 1.2, 3.0] and round(slow[-1]["master"]["job"], 1) == 2.4
    nothing = lambda landing: [round(r["whole"], 1) for at in record[landing].values() for s in at for r in s["rows"] if (r["command"], r["kind"]) == ("preview", "nothing")]
    assert nothing("49th so far") == [3.9, 3.9] and nothing("48th") == [4.8, 4.8, 8.2]


@needs_tools
@needs_takes
def test_the_film_builds_and_each_shot_keeps_its_length_until_it_is_made_longer(tmp_path):
    names = ("area_scale_native", "worked")
    with suite.private_build(suite.catalog(["worked"])["shots"][0]) as (_, _, env):
        def shown():
            subprocess.run([sys.executable, script, "--build", "--out", tmp_path/"film.out"], env=env, check=True, capture_output=True, timeout=300)
            return [(s["name"], s["end"], s["package_hash"]) for s in json.loads((tmp_path/"film.out/film.film.json").read_text())["shots"]]
        script = film_edit.stage(tmp_path, names)
        before = shown()
        assert [s[:2] for s in before] == [("area_scale_native", 625), ("worked", 1800)]
        film_edit.edit(tmp_path, "area_scale_native", "longer")
        film_edit.edit(tmp_path, "worked", "words")
        after = shown()
        assert [s[:2] for s in after] == [("area_scale_native", 655), ("worked", 1800)] and before[1] != after[1]
