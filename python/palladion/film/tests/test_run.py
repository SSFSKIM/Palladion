"""A film of real scenes, through the daemon: what each scene's run gives is what its own command
gives, and the film file says what is shown. No picture is drawn (test_film.py has their choice)."""

from __future__ import annotations

import json
import shutil
import subprocess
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
    assert film == {"format": "palladion.film/1", "rate": [30, 1], "music": [], "shots": [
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
