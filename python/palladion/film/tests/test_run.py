"""A film of real scenes, through the daemon: what each scene's run gives is what its own command
gives, and the film file says what is shown. No picture is drawn (test_film.py has their choice)."""

from __future__ import annotations

import hashlib
import json
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import pytest

import palladion as P
from palladion import runner
from palladion.client import default_daemon
from palladion.film.run import frame_of
from palladion.runner.tests.test_speech import SPEC, TEXT, project
from fractions import Fraction

from .bench import Bench

pytestmark = pytest.mark.skipif(not default_daemon().exists(), reason="no palladiond built")
EXAMPLES = Path(__file__).resolve().parents[4] / "examples"
SEAMS = EXAMPLES / "foundation_seams"
LESSON = """\
import dataclasses
import random
import palladion as P

MADE = []

def dot(key, seconds=1.):
    MADE.append(key)
    s = P.Scene(fps=30)
    s.add(P.Dot(key=key))
    s.wait(seconds)
    return s

def question():
    s = dot('question')
    print('question', MADE, random.random() < 2)
    return s

def tall():
    P.set_theme(dataclasses.replace(P.current_theme(), background='#123456'))
    s = P.Scene(fps=30)
    t = P.MathTex('a^2 + b^2', key='t')
    print(MADE, round(t.width, 3))
    s.add(t)
    s.wait(1.234)
    return s

class Formula(P.Scene):
    def __init__(self):
        super().__init__(fps=30)

    def construct(self):
        self.add(P.MathTex(r'\\frac{a}{b}', key='f'))
        self.wait(2)

def bad():
    s = P.Scene(fps=30)
    s.add(P.MathTex(r'\\frac{a', key='t'))
    s.wait(1)
    return s

def struck():
    s = P.Scene(fps=30)
    s.add(P.Text('over it', key='text'), P.Line((-2, 0, 0), (2, 0, 0), key='line'))   # lint: ok TEXT_STRUCK on purpose
    s.wait(1)
    return s

if __name__ == '__main__':
    P.run(P.Film(LIST))
"""


@pytest.fixture(scope="module")
def bench(tmp_path_factory):
    runtime = Path(tempfile.mkdtemp(prefix="pldrt-film-", dir="/tmp"))  # short: it holds sockets
    b = Bench(tmp_path_factory.mktemp("film"), PALLADION_RUNTIME_DIR=str(runtime))
    try:
        yield b
    finally:
        subprocess.run([str(default_daemon().with_name("palladion")), "daemon", "stop"], env=b.env, capture_output=True)
        shutil.rmtree(runtime, ignore_errors=True)


def lesson(bench, listed: str, name="lesson.py") -> Path:
    return bench.write(name, LESSON.replace("LIST", listed))


def film_of(out: Path, name="lesson") -> dict:
    return json.loads((out / f"{name}.film.json").read_text())


def test_every_scene_is_its_own_commands(bench):
    """Functions, a class, and scripts with modules, locked speech and assets of their own; one fails."""
    names = ["foundation_seams", "circle_area", "vertex_form", "expr_surface"]
    listed = ", ".join(f"P.Shot({str(EXAMPLES / n / 'scene.py')!r}, name={n!r})" for n in names)
    script = lesson(bench, f"question, tall, Formula, bad, struck, {listed}")
    scenes = {n: (script, ["--scene", n]) for n in ("question", "tall", "Formula", "bad", "struck")}
    scenes |= {n: (EXAMPLES / n / "scene.py", []) for n in names}
    whole, filmed, own = bench.films_and_own(script, scenes, "--lint")
    for n in scenes:
        assert filmed[n] == own[n], n
        assert (f"lesson.{n}.pldn" in own[n][3] or "scene.pldn" in own[n][3]) == (filmed[n][0] == 0), own[n][2]
    assert filmed["bad"][0] == whole.returncode == 1
    speak = {"foundation_seams", "circle_area"}  # unbound where the host has not got their takes
    assert {n for n in scenes if filmed[n][0] and not (n in speak and filmed[n][0] == runner.EXIT_UNBOUND)} == {"bad"}
    out = bench.root / "out"
    assert not (out / "lesson.film.json").exists()
    shots = json.loads((out / "report.json").read_text())["shots"]
    assert [(s["name"], s["scene"], s["report"]) for s in shots[-1:]] == [
        ("expr_surface", None, "expr_surface/report.json")]


def test_the_film_file(bench):
    script = lesson(bench, "P.Shot(question, until=.5), tall, P.Shot(Formula, picture_from=.25), question")
    out = bench.root / "file"
    p = bench.python(script, "--out", out)
    assert p.returncode == 0, p.stderr
    film = film_of(out)
    reports = {n: json.loads((out / n / "report.json").read_text())["jobs"][0] for n in ("question", "tall", "Formula")}
    assert film == {"format": "palladion.film/2", "rate": [30, 1], "passages": [], "music": [], "shots": [
        {"name": place, "package": f"{n}/lesson.{n}.pldn", "package_hash": reports[n]["package_hash"], "first": first,
         "end": end} for place, n, first, end in (("question", "question", 0, 15), ("tall", "tall", 0, 37),
                                                  ("Formula", "Formula", 7, 60), ("question-2", "question", 0, 30))]}
    assert reports["tall"]["frames"] == frame_of(1.234, Fraction(30)) == 37  # a cut and a wait of one length
    assert p.stderr.splitlines()[-1] == f"palladion: done: {out}"
    assert p.stdout.count("question: question") == 1  # built once
    # A shot that can't be cut so, after it: the earlier file goes.
    lesson(bench, "question, P.Shot(tall, until=1.5)")
    p = bench.python(script, "--out", out)
    assert p.returncode == 1 and f"{script}:" in p.stderr and "tall: until=1.5: the scene ends at 1.23333 s" in p.stderr
    assert not (out / "lesson.film.json").exists()


def test_a_films_look_is_that_of_the_scenes_that_state_none(bench):
    from palladion.ir import container
    from palladion.ir import schema_fb as fb

    dot = "import palladion as P\ns = P.Scene(fps=30{})\ns.add(P.Dot(key='a'))\ns.wait(.1)\nif __name__ == '__main__':\n    P.run(s)\n"
    bench.write("shots/plain.py", dot.format(""))
    bench.write("shots/own.py", dot.format(", look='soft'"))
    script = lesson(bench, "question, 'shots/plain.py', 'shots/own.py', look='vivid'")

    def look(package: Path) -> int:
        return fb.ScenePackage.GetRootAs(container.read(package.read_bytes()).ir).Composition().Look()

    out = bench.root / "looks"
    p = bench.python(script, "--out", out)
    assert p.returncode == 0, p.stderr
    packages = {s["name"]: out / s["package"] for s in film_of(out)["shots"]}
    assert {n: look(at) for n, at in packages.items()} == {
        "question": fb.Look.Vivid, "plain": fb.Look.Vivid, "own": fb.Look.Soft}
    for name in ("question", "plain"):  # a scene by itself, through the film, and the script alone
        p = bench.python(script, "--scene", name, "--out", out / "one")
        assert p.returncode == 0, p.stderr
        assert look(next((out / "one").glob("*.pldn"))) == fb.Look.Vivid
        shutil.rmtree(out / "one")
    assert bench.python(bench.root / "shots/plain.py", "--out", out / "one").returncode == 0
    assert look(next((out / "one").glob("*.pldn"))) == fb.Look.Film
    with pytest.raises(ValueError, match="'film', 'vivid', 'soft'"):
        P.Film("shots/plain.py", look="noir")


def test_what_a_film_does_to_the_picture_holds_for_what_a_scene_does_not_say(bench):
    from palladion.ir import container
    from palladion.ir import schema_fb as fb

    dot = "import palladion as P\ns = P.Scene(fps=30)\ns.add(P.Dot(key='a'))\n{}s.wait(.1)\nif __name__ == '__main__':\n    P.run(s)\n"
    bench.write("shots/plain.py", dot.format(""))
    bench.write("shots/own.py", dot.format("s.camera.set(grain=0, exposure=1)\n"))
    script = lesson(bench, "'shots/plain.py', 'shots/own.py', grain=1, tint_darks='#0000ff'")

    def finish(package: Path) -> dict:
        c = fb.ScenePackage.GetRootAs(container.read(package.read_bytes()).ir).Composition()
        n = c.Nodes(c.Finish())
        got = {}
        for i in range(n.PropertiesLength()):
            t, p = fb.Constant(), n.Properties(i)
            t.Init(p.Value().Bytes, p.Value().Pos)
            got[p.Id()] = t.ValuesAsNumpy().tolist()
        return got

    p = bench.python(script, "--out", out := bench.root / "out")
    assert p.returncode == 0, p.stderr
    at = {s["name"]: finish(out / s["package"]) for s in film_of(out)["shots"]}
    P_ = fb.PropertyId
    assert at["plain"][P_.FilmGrain] == [.0075] and at["plain"][P_.Exposure] == [0]
    assert at["own"][P_.FilmGrain] == [0] and at["own"][P_.Exposure] == [1]
    assert at["own"][P_.TintDarks] == at["plain"][P_.TintDarks] and at["own"][P_.TintDarks][2] > 0
    with pytest.raises(TypeError, match="Film.. has no 'blur'"):
        P.Film("shots/plain.py", blur=1)
    with pytest.raises(ValueError, match="grain=-1: 0 or more"):
        P.Film("shots/plain.py", grain=-1)


def test_a_films_light_is_that_of_the_scenes_that_state_none(bench):
    from palladion.ir import container
    from palladion.ir import schema_fb as fb

    ball = ("import palladion as P\nfrom palladion.core import Light\ns = P.Scene(fps=30{})\ns.add(P.Sphere())\n{}s.wait(.1)\n"
            "if __name__ == '__main__':\n    P.run(s)\n")
    bench.write("shots/plain.py", ball.format("", ""))
    bench.write("shots/named.py", ball.format(", light='night'", ""))
    bench.write("shots/lamp.py", ball.format("", "s.core.add(Light(kind='directional', key='own'))\n"))
    bench.write("shots/dark.py", ball.format(", light=None", ""))
    script = lesson(bench, "'shots/plain.py', 'shots/named.py', 'shots/lamp.py', 'shots/dark.py', light='evening'")

    def lights(package: Path) -> list[str]:
        nodes = fb.ScenePackage.GetRootAs(container.read(package.read_bytes()).ir).Composition()
        nodes = [nodes.Nodes(k) for k in range(nodes.NodesLength())]
        return sorted(n.Key().decode().rpartition(".")[2] for n in nodes if n.KindType() == fb.NodeKind.Light)

    out = bench.root / "lights"
    p = bench.python(script, "--out", out)
    assert p.returncode == 0, p.stderr
    got = {s["name"]: lights(out / s["package"]) for s in film_of(out)["shots"]}
    assert "sky" in got["plain"] and "lamp" in got["named"] and got["lamp"] == ["own", "sent"] and got["dark"] == []
    p = bench.python(script, "--scene", "plain", "--out", out / "one")
    assert p.returncode == 0 and lights(next((out / "one").glob("*.pldn"))) == got["plain"], p.stderr
    with pytest.raises(ValueError, match="'evening', a low sun"):
        P.Film("shots/plain.py", light="noon")


def test_scene_names_everything_after_itself(bench):
    script = lesson(bench, "question, struck, tall")
    p = bench.python(script, "--scene", "struck", "--strict")
    assert p.returncode == 0, p.stderr
    assert sorted(f.name for f in (bench.root / "lesson.struck.out").iterdir()) == [
        "lesson.struck.lint.json", "lesson.struck.pldn", "report.json"]
    # The comment that accepts its finding is another scene's to use, and none of question's business.
    p = bench.python(script, "--scene", "question", "--strict")
    assert p.returncode == 0, p.stderr


def test_a_scene_run_in_a_process_that_goes_on(bench, monkeypatch):
    from palladion.core import invocation

    for k, v in bench.env.items():
        monkeypatch.setenv(k, v)

    def dot():
        s = P.Scene(fps=30)
        s.add(P.Dot(key="a"))
        s.wait(1)
        return s

    out = bench.root / "inside"
    assert P.run(P.Film(dot), ["--scene", "dot", "--out", str(out)], script=bench.root / "here.py") == 0
    assert (out / "here.dot.pldn").exists() and invocation.scene_name is None


def test_a_scene_of_a_script_has_its_own_speech(bench):
    """Its lock directory, its request manifest; and its name in both."""
    project(bench.root)
    text = (f"import palladion as P\ndef intro():\n    s = P.Scene(fps=30)\n    n = s.narrate('narr/seams', {TEXT!r}, "
            f"key='n', **{SPEC!r})\n    print(s.lock_dir)\n    s.timeline = P.Parallel(n)\n    return s\n"
            "def reads():\n    s = P.Scene(fps=30)\n"
            f"    n = s.narrate('narr/seams', {TEXT!r}, key='n', **{SPEC!r})\n    n.duration\n"
            "if __name__ == '__main__':\n    P.run(P.Film(intro, reads))\n")
    script = bench.write("spoken.py", text)
    whole, filmed, own = bench.films_and_own(script, {n: (script, ["--scene", n]) for n in ("intro", "reads")})
    assert whole.returncode == runner.EXIT_UNBOUND
    for n in ("intro", "reads"):
        assert filmed[n] == own[n] and filmed[n][0] == runner.EXIT_UNBOUND, filmed[n]
        assert json.loads(filmed[n][3]["requests.json"])["scene"] == f"spoken.{n}"
    assert filmed["intro"][1] == f"{bench.root.resolve() / 'spoken.intro.lock'}\n"
    out = bench.root / "rehearsed"
    p = bench.python(script, "--rehearse", "--out", out, PALLADION_BLOB_ROOT=str(bench.root / "blobs"))
    assert "intro: palladion: rehearsal: silence stands in" in p.stderr


def test_speech_before_the_film_is_refused(bench):
    seams = f"P.Shot({str(SEAMS / 'scene.py')!r}, name='seams', picture_from=3)"
    script = bench.write("early.py", f"import palladion as P\nif __name__ == '__main__':\n    P.run(P.Film({seams}))\n")
    p = bench.python(script, "--rehearse", "--out", bench.root / "early", PALLADION_BLOB_ROOT=str(bench.root / "blobs"))
    assert p.returncode == 1 and "before the film does" in p.stderr, p.stderr


def test_the_pictures_that_are_asked_for(bench, monkeypatch, capsys):
    """The sheet's parts and `--at`'s frame, as the runner's methods are given them."""
    asked = []
    monkeypatch.setattr(runner.Runner, "sheet_of_parts", lambda self, parts, out, preset, size, **kw:
                        asked.append(("sheet", parts, out.name, kw)) or True)
    monkeypatch.setattr(runner.Runner, "frame", lambda self, package, out, preset, size, at, **kw:
                        asked.append(("frame", package.name, self.package_hash, out.name, at)) or True)
    for k, v in bench.env.items():
        monkeypatch.setenv(k, v)
    script = lesson(bench, "question, tall")
    out = bench.root / "pictures"
    film = P.Film(P.Shot(str(script), scene="question", until=.5), P.Shot(str(script), scene="tall"))
    assert P.run(film, ["--sheet", "--at", "1", "--out", str(out)], script=bench.root / "both.py") == 0, capsys.readouterr().err
    (_, package, package_hash, name, at), (_, parts, sheet, kw) = asked
    shots = film_of(out, "both")["shots"]
    assert (package, package_hash, name, at) == ("lesson.tall.pldn", shots[1]["package_hash"], "both.frame.png", Fraction(1, 2))
    assert "1 s of the film is --scene tall --at 0.50" in capsys.readouterr().err
    assert sheet == "both.sheet.png" and kw["first_cell"] == 1
    assert [(p[0].name, p[1], len(p[2]), p[3][0]) for p in parts] == [
        ("lesson.question.pldn", shots[0]["package_hash"], 6, "0.04 s  question"),
        ("lesson.tall.pldn", shots[1]["package_hash"], 6, "0.10 s  tall")]


def test_the_pictures_of_a_passage(bench, monkeypatch, capsys):
    """`--at` and the sheet ask for its frames as mixes; the film's file, its report and its video know it."""
    asked = []
    monkeypatch.setattr(runner.Runner, "sheet_of_parts", lambda self, parts, out, *a, **kw: asked.append(parts) or True)
    monkeypatch.setattr(runner.Runner, "mixed_frame", lambda self, mixed, out, preset, size, at, **kw:
                        asked.append((mixed, out.name, at)) or True)
    for k, v in bench.env.items():
        monkeypatch.setenv(k, v)
    script, out = lesson(bench, "question, tall"), bench.root / "passages"
    film = P.Film(P.Shot(str(script), scene="question"), P.Dissolve(.5), P.Shot(str(script), scene="tall"), P.FadeThrough("#fff", .5))
    run = lambda *flags: P.run(film, [*flags, "--out", str(out)], script=bench.root / "both.py")  # noqa: E731
    assert run("--sheet", "--at", ".7") == 0, capsys.readouterr().err
    said = capsys.readouterr().err
    assert "0.7 s of the film is --scene question --at 0.70, and 7/16 of --scene tall --at 0.20 over it" in said
    (mixed, name, at), parts = asked
    one, two = film_of(out, "both")["shots"]
    assert mixed == runner.Mixed((out / "question/lesson.question.pldn", one["package_hash"], 21),
                                 (out / "tall/lesson.tall.pldn", two["package_hash"], 6), Fraction(7, 16))
    assert (name, at) == ("both.frame.png", Fraction(7, 10))
    assert [len(p) for p in parts] == [4, 2, 4, 2] and parts[1][1] == "0.74 s  question > 0.24 s  tall"
    assert max(parts[0][2]) < 15 <= min(parts[2][2]) and parts[3][0].over == 0xFFFFFF
    assert film_of(out, "both")["passages"] == [{"after": 0, "kind": "dissolve", "frames": 15},
                                                {"after": 1, "kind": "through", "color": "#ffffff", "frames": [15, 0]}]
    report = json.loads((out / "report.json").read_text())
    assert [p["at"] for p in report["passages"]] == [15, 37] and report["at"]["weight"] == [7, 16]
    assert run("--at", "1.7") == 0 and "of #ffffff over it" in capsys.readouterr().err

    # The daemon draws one where the frame loop has a device, and says so where it has none.
    monkeypatch.undo()
    for k, v in bench.env.items():
        monkeypatch.setenv(k, v)
    status, said = run("--at", ".7"), capsys.readouterr().err
    assert (out / "both.film.json").exists() and (out / "both.frame.png").exists() == (status == 0)
    assert status == 0 or "the frame loop has no device on this host" in said, said


def test_the_films_frame_is_drawn_by_the_scene_that_showed_it_last_time(bench, monkeypatch, capsys):
    """Its own run asks for it as the film's picture; the film asks again once it is known, wherever that is by then."""
    asked = []
    monkeypatch.setattr(runner.Runner, "frame", lambda self, package, out, preset, size, at, **kw:
                        asked.append((package.name, out, at)) or True)
    monkeypatch.setattr(runner.Runner, "mixed_frame", lambda self, mixed, out, preset, size, at, **kw:
                        asked.append(("", out, at)) or True)
    for k, v in bench.env.items():
        monkeypatch.setenv(k, v)
    script, out = lesson(bench, "question, tall"), bench.root / "sooner"
    question, tall = (P.Shot(str(script), scene=n) for n in ("question", "tall"))

    def run(film, at):
        asked.clear()
        assert P.run(film, ["--at", at, "--out", str(out)], script=bench.root / "both.py") == 0, capsys.readouterr().err
        (_, picture, _), = asked
        assert picture == out / "both.frame.png"
        its = {n: json.loads((out / n / "report.json").read_text()).get("first_frame") for n in ("question", "tall")}
        return json.loads((out / "report.json").read_text()).get("first_frame"), its

    film = P.Film(question, tall)
    first, its = run(film, "1.5")
    assert first is None and its == {"question": None, "tall": None}  # nothing says yet how long they are
    first, its = run(film, "1.5")
    assert first == {"scene": "tall", "frame": 15, "same": True} and its["question"] is None
    for build in its["tall"]["jobs"][:1]:  # none where a busy host had built the whole scene before it
        assert build["job"] == "build" and build["ok"]  # what it draws, a host without a device refuses: not this run's fault
    first, its = run(P.Film(P.Shot(str(script), scene="question", until=.5), tall), "1.5")
    assert first == {"scene": "tall", "frame": 30, "same": True}  # the list says that itself
    script.write_text(script.read_text().replace("seconds=1.", "seconds=1.2"))
    assert run(film, "1.5")[0] == {"scene": "tall", "frame": 15, "same": False} and asked[0][2] == Fraction(3, 10)
    assert run(P.Film(question, P.Dissolve(.5), tall), "1")[0] is None

    # In a run that makes no film the picture is no answer to `--at`.
    from palladion.film import run as of_films

    monkeypatch.setattr(of_films, "_drew", lambda out: out == bench.root / "sooner/question")  # as on a host with a device
    script.write_text(script.read_text().replace("s.wait(1.234)", "raise SystemExit(1)"))
    capsys.readouterr()
    assert P.run(film, ["--at", ".5", "--out", str(out)], script=bench.root / "both.py") == runner.EXIT_ERROR
    assert "both.frame.png is what 0.5 s showed in the last run's film, question at 0.5 s" in capsys.readouterr().err
    assert json.loads((out / "report.json").read_text())["first_frame"] == {"scene": "question", "frame": 15, "same": None}


def test_music_is_a_file_of_the_project_or_one_imported(bench):
    """The film file names it by its bytes, which are in the store; as they are at this run."""
    from palladion_materializer.blobstore import BlobStore
    from palladion_materializer.blobstore.resolve import source_key
    from palladion_materializer.formats import LockDirectory

    root = bench.root / "scored"
    script = bench.write("scored/lesson.py", LESSON.replace("LIST", "question, tall, music=MUSIC"))
    text = script.read_text()

    def run(music: str, out="out"):
        script.write_text(text.replace("MUSIC", music))
        return bench.python(script, "--out", root / out, PALLADION_BLOB_ROOT=str(root / "blobs"))

    bench.write("scored/sounds/theme.wav", "one")
    (root / ".git").mkdir()  # no project above it either
    p = run("'sounds/theme.wav'")
    assert p.returncode == runner.EXIT_USAGE and "palladion.json" in p.stderr, p.stderr  # as for any file of a scene's
    project(root)
    for content in ("one", "two"):
        bench.write("scored/sounds/theme.wav", content)
        p = run("['sounds/theme.wav', P.Music('sounds/theme.wav', start=1, gain_db=-6)]")
        assert p.returncode == 0, p.stderr
        rows, digest = film_of(root / "out")["music"], hashlib.sha256(content.encode()).hexdigest()
        assert [(m["name"], m["blob"], m["start"], m["end"], m["gain_db"]) for m in rows] == [
            ("theme", digest, 0, 67, 0.), ("theme-2", digest, 30, 67, -6.)]
        assert (root / "blobs/sha256" / digest[:2] / digest).read_text() == content

    # What is wrong leaves no film file, and says where.
    p = run("['none.wav', P.Music('sounds/theme.wav', end=3)]")
    assert p.returncode == 1 and "music theme: end=3 is at 3 s, and the film ends at 2.23333 s" in p.stderr
    assert not (root / "out/lesson.film.json").exists()
    p = run("'none.wav'")
    assert p.returncode == 1 and f"{script}:" in p.stderr and "none.wav: No such file" in p.stderr
    outside = bench.write("elsewhere/theme.wav", "three")
    p = run(repr(str(outside)))
    assert p.returncode == 1 and "palladion-materializer import" in p.stderr
    blob = BlobStore(root / "blobs").put_file(outside)
    lock = LockDirectory.create(root / "lesson.lock", "k9-test", "lesson")
    lock.write_import("theme.wav", {"blob": blob, "size": 5, "media_type": "audio/wav", "by": "test",
                                    "at": "2026-12-23T00:00:00Z", "source_name": source_key(outside, lock.path)})
    outside.unlink()  # another machine
    p = run(repr(str(outside)))
    assert p.returncode == 0 and film_of(root / "out")["music"][0]["blob"] == blob.removeprefix("sha256:"), p.stderr


@pytest.fixture
def master(bench, monkeypatch):
    """In place of `palladion master`: it writes what it was called with. No picture is drawn."""
    calls = bench.root / "master.json"
    bench.write("bin/palladion", f"""#!/usr/bin/env python3
import json, os, sys
a = sys.argv[1:]
if a[0] != 'master':
    sys.exit(9)
film = json.load(open(a[1]))
json.dump(a, open({str(calls)!r}, 'w'))
calls = {str(bench.root)!r} + '/calls'
hashes = [s['package_hash'][:8] for s in film['shots']]
if '--hold' in a:
    if os.path.exists({str(bench.root)!r} + '/held_fails'):
        sys.exit('too early')
    print('warning: of', a[1], file=sys.stderr)
    if sys.stdin.readline() != 'publish\\n':
        print('refused', *hashes, file=open(calls, 'a'))
        sys.exit(1)
if os.path.exists({str(bench.root)!r} + '/no_daemon'):
    sys.exit(3)
print('held' if '--hold' in a else 'made', *hashes, file=open(calls, 'a'))
if '--no-cache' in a:
    print('master: no room', file=sys.stderr)
    print(json.dumps(dict(ok=False, encode=None, master={{}})))
    sys.exit(1)
open(a[a.index('--out') + 1], 'w').write('video')
print(json.dumps(dict(ok=True, encode=dict(ok=True, seconds=1), master=dict(shots=len(film['shots'])))))
""").chmod(0o755)
    from palladion.client.client import Client

    for k, v in bench.env.items():
        monkeypatch.setenv(k, v)
    connect = Client.connect

    def beside(self):  # this run's own client, whose daemon names the binary beside it
        c = connect(self)
        c.daemon = bench.root / "bin/palladiond"
        return c

    monkeypatch.setattr(Client, "connect", beside)
    return calls


def test_the_video_is_the_masters(bench, master, monkeypatch, capsys):
    """What `palladion master` is called with for a film, and what the run says of its end."""
    calls = master
    script, out = lesson(bench, "question, tall"), bench.root / "encoded"
    film = P.Film(P.Shot(str(script), scene="question"), P.Shot(str(script), scene="tall"))
    said = lambda *flags: (P.run(film, [*flags, "--out", str(out)], script=bench.root / "both.py"), capsys.readouterr().err)  # noqa: E731
    status, err = said("--encode", "--size", "640x360", "--look", "soft", "--shutter-angle", "180", "--cache-write")
    a = json.loads(calls.read_text())
    assert status == 0 and a[:5] == ["master", str(out / "both.film.json"), "--json", "--out", str(out / "both.mp4")], err
    assert "--package-hash" not in a and {"--build-id", "--cache-write", "640x360", "soft", "180"} <= set(a)
    report = json.loads((out / "report.json").read_text())
    assert [(j["job"], j["ok"]) for j in report["jobs"]] == [("encode", True), ("master", True)]
    assert report["jobs"][1]["shots"] == 2
    for name in ("question", "tall"):  # the shots aren't encoded
        assert [j["job"] for j in json.loads((out / name / "report.json").read_text())["jobs"]] == ["build"]
    # A failure is the film run's, and the video there is said to be an older one.
    status, err = said("--encode", "--no-cache")
    assert status == 1 and "palladion: both.mp4 is an earlier run's" in err and (out / "both.film.json").exists()
    assert json.loads((out / "report.json").read_text())["status"] == 1
    status, err = said("--encode", "--sink", "readback", "--bits", "8")
    a = json.loads(calls.read_text())
    assert status == 0 and a[a.index("--sink") + 1] == "readback" and a[a.index("--bits") + 1] == "8" and a[4] == str(out / "both.mkv") and "earlier" not in err
    status, err = said("--encode", "--output-transform", "Display P3")
    a = json.loads(calls.read_text())
    assert status == 0 and a[a.index("--output-transform") + 1] == "Display P3" and "--bits" not in a
    monkeypatch.setattr(runner.Runner, "sheet_of_parts", lambda *a, **kw: False)
    status, err = said("--encode", "--sheet")
    assert status == 1 and "earlier" not in err  # the sheet failed, and the video is this run's
    broken = P.Film(P.Shot(str(script), scene="question"), P.Shot(str(script), scene="bad"))
    lesson(bench, "question, bad")
    calls.unlink()
    assert P.run(broken, ["--encode", "--out", str(out)], script=bench.root / "both.py") == 1 and not calls.exists()
    assert "both.mp4 is an earlier run's" in capsys.readouterr().err and not (out / "both.film.json").exists()
    (out / "both.rehearsal.mp4").touch()  # whether the broken scene was rehearsed is not known
    assert P.run(broken, ["--rehearse", "--encode", "--out", str(out)], script=bench.root / "both.py") == 1
    assert "both.rehearsal.mp4 is an earlier run's" in capsys.readouterr().err


def test_the_video_is_begun_before_the_scenes_that_did_not_change_have_run(bench, master, capsys):
    """And is the run's only when they make what they made before."""
    root, out, calls = bench.root / "ahead", bench.root / "ahead/out", bench.root / "calls"
    one = "import palladion as P\ns = P.Scene(fps=30)\ns.add(P.Dot(key='a'))\ns.wait({})\nP.run(s)\n"
    for name in "ab":
        bench.write(f"ahead/{name}.py", one.format(1))
    bench.write("ahead/c.py", "from pathlib import Path\n" + one.format("float(Path(__file__).with_name('c.txt').read_text())"))
    bench.write("ahead/c.txt", "1.5")
    film = P.Film(*(P.Shot(str(root / f"{n}.py")) for n in "abc"))
    calls.unlink(missing_ok=True)

    def run(of=film, flags=()):
        """`(status, what the masters did, the report's `ahead`, what was said, the shots' hashes)`"""
        before = calls.read_text().splitlines() if calls.exists() else []
        time.sleep(.1)  # `note` takes the moment before a run for the run's
        status = P.run(of, ["--encode", "--out", str(out), *flags], script=root / "film.py")
        after = calls.read_text().splitlines() if calls.exists() else []
        report, file = json.loads((out / "report.json").read_text()), out / "film.film.json"
        assert not [f.name for f in out.iterdir() if f.name.startswith(".film.") and f.name != ".film.last.py"]
        hashes = " ".join(s["package_hash"][:8] for s in json.loads(file.read_text())["shots"]) if file.exists() else None
        return status, after[len(before):], report.get("ahead"), capsys.readouterr().err, hashes

    status, ran, ahead, _, h = run()
    assert (status, ran, ahead) == (0, [f"made {h}"], None)  # nothing to go by yet
    status, ran, ahead, err, h = run()
    assert (status, ran, ahead) == (0, [f"held {h}"], {"first": [], "used": True})
    assert f"warning: of {out / 'film.film.json'}\n" in err
    assert [j["job"] for j in json.loads((out / "report.json").read_text())["jobs"]] == ["encode", "master"]
    bench.write("ahead/b.py", one.format(2))
    status, ran, ahead, _, h2 = run()
    assert (status, ran, ahead) == (0, [f"held {h2}"], {"first": ["b"], "used": True}) and h2 != h
    # What the guess can't see: a file that the script reads.
    bench.write("ahead/c.txt", "2.5")
    status, ran, ahead, err, h3 = run()
    assert (status, ran) == (0, [f"refused {h2}", f"made {h3}"]) and h3 != h2
    assert ahead == {"first": [], "used": False, "why": "another package: c"} and "warning" not in err
    # A scene thought unchanged that fails: as without any of this.
    (root / "c.txt").unlink()
    status, ran, ahead, err, h = run()
    assert (status, ran, ahead["why"], h) == (1, [f"refused {h3}"], "there is no film", None)
    assert "film.mp4 is an earlier run's" in err and "warning" not in err
    bench.write("ahead/c.txt", "2.5")
    status, ran, ahead, _, h = run()
    assert (status, ran, ahead, h) == (0, [f"held {h3}"], {"first": ["c"], "used": True}, h3)  # it left no package to go by
    # The edited one fails: nothing is begun.
    bench.write("ahead/a.py", "raise SystemExit(5)\n")
    status, ran, ahead, _, h = run()
    assert (status, ran, ahead, h) == (1, [], None, None)
    bench.write("ahead/a.py", one.format(1))
    cut = P.Film(P.Shot(str(root / "a.py"), until=.5), *film.shots[1:])
    assert run(cut)[:3] == (0, [f"held {h3}"], {"first": ["a"], "used": True})
    # One that failed may have begun too early: the film's is made when every scene has run, and says what there is to say.
    bench.write("held_fails", "")
    status, ran, ahead, err, h = run(cut)
    assert (status, ran, ahead) == (0, [f"made {h}"], {"first": [], "used": False, "why": "it failed"}) and "too early" not in err
    status, ran, ahead, err, h = run(cut, ["--no-cache"])
    assert status == 1 and ran == [f"made {h}"] and "too early" not in err and "film.mp4 is an earlier run's" in err
    bench.write("no_daemon", "")  # nor does the second, for the daemon's sake
    status, ran, ahead, _, h = run(cut)
    assert (status, ran, ahead) == (runner.EXIT_DAEMON, [], {"first": [], "used": False, "why": "it failed"})
    (bench.root / "no_daemon").unlink()
    (bench.root / "held_fails").unlink()
    # A last package that is gone, or no whole one, is no package to go by. (A failure to read it is not the run's.)
    b_package = out / "b/b.pldn"
    for spoil in (b_package.unlink, lambda: b_package.write_bytes(b_package.read_bytes()[:200]), lambda: b_package.write_bytes(b"")):
        spoil()
        assert run(cut)[:3] == (0, [f"held {h}"], {"first": ["b"], "used": True})
    # What a killed run left goes, a day later.
    old, new, other = (out / f".{name}.film.json" for name in ("film.123", "film.124", "film.x.123"))
    for f in (old, new, other):
        f.touch()
    os.utime(old, (0, 0)), os.utime(other, (0, 0))
    P.run(cut, ["--encode", "--out", str(out)], script=root / "film.py")
    assert [f.exists() for f in (old, new, other)] == [False, True, True]
    new.unlink(), other.unlink(), capsys.readouterr()
    # A film with a passage is begun so too, of the packages there were.
    status, ran, ahead, _, h = run(P.Film(cut.shots[0], P.Dissolve(.2), *cut.shots[1:]))
    assert (status, ran, ahead["used"]) == (0, [f"held {h}"], True)
    assert json.loads((out / "film.film.json").read_text())["passages"] == [{"after": 0, "kind": "dissolve", "frames": 6}]
    # What is begun is what would be asked for later.
    flags = ["--size", "640x360", "--look", "soft", "--shutter-angle", "180", "--bits", "10", "--output-transform", "PQ", "--cache-write", "--blob-root", str(root / "b")]
    asked = []
    for left in (True, False):
        for note in out.glob("*/.loaded.json") if left else ():
            note.unlink()
        assert run(cut, flags)[0] == 0
        asked.append(json.loads(master.read_text()))
    plain, held = asked
    assert held.pop() == "--hold" and held.pop(1) != plain.pop(1) == str(out / "film.film.json") and held == plain and {"10", "PQ"} <= set(plain)
    # A refusal of the film's own is said once, after the scenes.
    status, ran, ahead, err, h = run(P.Film(P.Shot(str(root / "a.py"), until=5), *film.shots[1:]))
    assert (status, ran, ahead, h) == (1, [], None, None) and err.count("the scene ends at 1 s") == 1


def test_which_scenes_a_newer_file_seems_to_touch(tmp_path):
    """By the files that each had loaded, and in the film's own by what they are written in."""
    from palladion.film import ahead

    def write(name: str, text: str = "") -> str:
        (tmp_path / name).parent.mkdir(parents=True, exist_ok=True)
        (tmp_path / name).write_text(text)
        return os.path.realpath(tmp_path / name)

    text = "def a(): return 1\ndef b(): return 2\nfilm = Film(a, b)\n"
    script, daemon = Path(write("film.py", text)), Path(write("daemon"))
    c, helper = write("c.py"), write("helper.py")
    a, b = eval("lambda: 1, lambda: 2")  # noqa: S307 - only their names count
    a.__name__, b.__name__ = "a", "b"
    film, out = P.Film(a, b, "c.py"), tmp_path / "out"
    ahead_of = lambda: ahead.touched(film, script, out, daemon)  # noqa: E731
    assert ahead_of() == {"a", "b", "c"}

    def ran(**files):
        time.sleep(.02)
        now = time.time_ns()
        time.sleep(.02)
        for name, loaded in ({"a": [str(script)], "b": [str(script), helper], "c": [c]} | files).items():
            write(f"out/{name}/{ahead.LOADED}", json.dumps({"since": max(now, ahead._newest(ahead.SDK)), "files": loaded, "look": "", "finish": "", "light": ""}))
        ahead.keep_text(out, script, script.read_text())

    ran()
    assert ahead_of() == set()
    for change, touched in ((lambda: write("c.py"), {"c"}), (lambda: write("helper.py"), {"b"}), (lambda: write("daemon"), {"a", "b", "c"}),
                            (lambda: write("film.py", text.replace("1", "3")), {"a"}), (lambda: write("film.py", "X = 1\n" + text), {"a", "b"}),
                            (lambda: os.unlink(helper), {"b"})):
        write("film.py", text), write("helper.py")
        ran()
        change()
        assert ahead_of() == touched
    write("film.py", text), write("helper.py")
    ran()
    assert ahead.touched(P.Film(a, b, "c.py", look="vivid"), script, out, daemon) == {"a", "b", "c"}
    assert ahead.touched(P.Film(a, b, "c.py", grain=1), script, out, daemon) == {"a", "b", "c"}
    assert ahead.touched(P.Film(a, b, "c.py", light="evening"), script, out, daemon) == {"a", "b", "c"}
    ran(c=[helper])  # another script had its name
    assert "c" in ahead_of()


def test_only_the_end_of_its_input_ends_a_held_master(tmp_path):
    """Not a Ctrl-C, nor what else reaches its film's process group: it has files to take away."""
    child = ("import sys, time; open('up', 'w').close(); told = sys.stdin.readline(); open('told', 'w').close() if told else 0; "
             "sys.stdin.read(); time.sleep(.3); open('cleaned', 'w').close()")
    text = f"""\
import sys, time
from pathlib import Path
from palladion import runner
held = runner.Held([sys.executable, '-c', {child!r}], None, Path('x'))
while not Path('up').exists():
    time.sleep(.01)
print('up', flush=True)
try:
    if sys.argv[1]:
        held.publish(Path('y'))
    time.sleep(60)
finally:
    held.refuse()
"""
    for how, word in ((how, word) for how in (signal.SIGINT, signal.SIGHUP, signal.SIGTERM, signal.SIGKILL) for word in ("", "word")):
        p = subprocess.Popen([sys.executable, "-c", text, word], cwd=tmp_path, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, process_group=0,
                             preexec_fn=lambda: signal.signal(signal.SIGINT, signal.SIG_DFL))
        assert p.stdout.readline() == b"up\n"
        while word and not (tmp_path / "told").exists():
            time.sleep(.01)
        time.sleep(.5 * bool(word))
        assert p.poll() is None and not (tmp_path / "cleaned").exists(), "its input ended with the word"
        os.killpg(p.pid, how)
        p.wait(20)
        end = time.monotonic() + 10
        while not (tmp_path / "cleaned").exists() and time.monotonic() < end:
            time.sleep(.02)
        assert (tmp_path / "cleaned").exists(), how
        for f in tmp_path.iterdir():
            f.unlink()
        p.stdout.close()


def test_which_scenes_an_edit_seems_to_touch():
    from palladion.film.ahead import _touched_here

    text = ("import palladion as P\n\nR = 3\nfade = P.Dissolve(.5)\n\ndef label(t):\n    return t\n\n# one\ndef a():\n    s = '''\nx\n'''\n    return label(s)\n\n"
            "@P.scene\ndef b():\n    return R\n\nclass C(P.Scene):\n    def construct(self):\n        a2()\n\ndef a2():\n    pass\n\n"
            "film = P.Film(a, b, C)\nif __name__ == '__main__':\n    P.run(film)\n")
    names = {"a", "b", "C"}
    for old, new, touched in (("return t\n", "return -t\n", {"a"}), ("return R\n", "return -R\n", {"b"}), ("R = 3", "R = 4", names),
                              ("@P.scene", "@P.other", {"b"}), ("    pass", "    return", {"C"}), ("# one\n", "# one\n# two\n", set()),
                              ("Film(a, b", "Film(b, a", set()), ("(.5)", "(.7)", set()), ("\nx\n", "\ny\n", {"a"}), ("def b", "def b3", {"b"})):
        assert text.count(old) == 1, old
        assert _touched_here(text, text.replace(old, new), names) == touched, new


def test_a_film_in_the_spare_process_is_the_same(bench):
    """`palladion preview film.py`: the process it keeps becomes the film's, or that of one scene."""
    script = lesson(bench, "question, 'one.py'")
    bench.write("one.py", LESSON.split("def question")[0] + "P.run(dot('one'))\n")
    out, command = bench.root / "previewed", [str(default_daemon().with_name("palladion")), "preview", str(script), "--no-sheet"]
    fresh = bench.python(script, "--out", out)
    assert fresh.returncode == 0, fresh.stderr
    film = film_of(out)

    def spares() -> int:
        return sum(p.read_text().count("run ") for p in Path(bench.env["PALLADION_RUNTIME_DIR"]).glob("spare-*.log"))

    for more, name in (([], None), (["--scene", "question"], "lesson.question"), (["--scene", "one"], "one")):
        for _ in range(40):
            before = spares()
            shutil.rmtree(out)
            p = subprocess.run([*command, "--out", str(out), *more], env=bench.env, capture_output=True, text=True, timeout=60)
            assert p.returncode == 0, p.stderr
            assert (film_of(out) == film) if name is None else (out / f"{name}.pldn").exists()
            time.sleep(.25)
            if spares() > before:
                break
        else:
            pytest.fail("it never ran in the spare process")
