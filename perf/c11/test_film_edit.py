import json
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
