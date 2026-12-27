"""`P.View("other.py")` (C7): another scene's picture in this one, by its script."""

import json
import shutil
import subprocess
import tempfile
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion.client import default_daemon
from palladion.ir import schema_fb as fb
from palladion.ir.container import ir_span
from palladion.film.tests.bench import Bench

pytestmark = pytest.mark.skipif(not default_daemon().exists(), reason="no palladiond built")

OTHER = """import palladion as P

s = P.Scene(fps=30, background="#203040")
dot = P.Dot(3*P.LEFT)
s.add(dot)
s.play(dot.animate(run_time=2, rate_func=P.linear).shift(6*P.RIGHT))
P.run(s)
"""


@pytest.fixture(scope="module")
def bench(tmp_path_factory):
    runtime = Path(tempfile.mkdtemp(prefix="pldrt-shot-", dir="/tmp"))  # short: it holds sockets
    b = Bench(tmp_path_factory.mktemp("shot"), PALLADION_RUNTIME_DIR=str(runtime))
    try:
        yield b
    finally:
        subprocess.run([str(default_daemon().with_name("palladion")), "daemon", "stop"], env=b.env, capture_output=True)
        shutil.rmtree(runtime, ignore_errors=True)


def ffmpeg(*args) -> None:
    subprocess.run(["ffmpeg", "-v", "error", "-y", *map(str, args)], check=True)


def composition(path):
    data = path.read_bytes()
    return fb.ScenePackage.GetRootAs(data, ir_span(data)[0])


def views(package) -> list:
    comp = package.Composition()
    nodes = [comp.Nodes(i) for i in range(comp.NodesLength())]
    out = []
    for n in nodes:
        if n.KindType() == fb.NodeKind.Footage:
            f = fb.Footage()
            f.Init(n.Kind().Bytes, n.Kind().Pos)
            if f.View() is not None:
                out.append(f.View())
    return out


def test_another_scene_by_its_script(bench):
    bench.write("shots/area.py", OTHER)
    main = bench.write("main.py", """import palladion as P
s = P.Scene(fps=60)
one = P.View("shots/area.py", width=5).to_corner(P.UL)
two = P.View("shots/area.py", trim=(.5, 1.5), speed=.5, width=5).to_corner(P.DR)
assert one.duration == 2 and two.duration == 2, (one.duration, two.duration)
s.add(one)
s.wait(1)
s.play(P.FadeIn(two))
s.play(one.animate.set(speed=0))
P.run(s)
""")
    r = bench.python(main)
    assert r.returncode == 0, r.stderr
    out = main.parent / "main.out"
    assert json.loads((out / "shots/area/report.json").read_text())["jobs"]
    package = composition(out / "main.pldn")
    one, two = views(package)
    assert one.Shot().Index() == two.Shot().Index()
    assert np.isclose(one.Size().X() / one.Size().Y(), 16 / 9)


def test_what_is_wrong_with_it_is_said(bench):
    main = bench.write("wrong.py", 'import palladion as P\ns = P.Scene()\ns.add(P.View("broken.py", width=4))\nP.run(s)\n')
    bench.write("broken.py", "import palladion as P\nP.nothing_of_the_kind\n")
    r = bench.python(main)
    assert r.returncode and "broken.py" in r.stderr and "nothing_of_the_kind" in r.stderr
    bench.write("broken.py", 'import palladion as P\ns = P.Scene()\ns.add(P.View("wrong.py", width=4))\nP.run(s)\n')
    r = bench.python(main)
    assert r.returncode and "which shows this scene" in r.stderr, r.stderr


def test_a_scene_of_a_films_script(bench):
    bench.write("film.py", """import palladion as P
def dark():
    s = P.Scene(fps=30); s.add(P.Dot()); s.wait(1); return s
def light():
    s = P.Scene(fps=30); s.add(P.Square()); s.wait(3); return s
P.run(P.Film(dark, light))
""")
    main = bench.write("shows.py", 'import palladion as P\ns = P.Scene()\nv = P.View("film.py", scene="light", width=4)\nassert v.duration == 3\ns.add(v)\ns.wait(1)\nP.run(s)\n')
    r = bench.python(main)
    assert r.returncode == 0, r.stderr


def test_it_is_shown_whole(tmp_path):
    (tmp_path / "x.py").write_text("")
    with pytest.raises(TypeError, match="shown whole"):
        P.View(str(tmp_path / "x.py"), only=P.Dot())
    with pytest.raises(TypeError, match="comes first"):
        P.View(scene="x")
    with pytest.raises(FileNotFoundError, match="by its script"):
        P.View("nowhere.py")
    with pytest.raises(ValueError, match="VideoMobject"):
        P.View(str(_video(tmp_path)))


def _video(at: Path) -> Path:
    (at / "x.mp4").write_bytes(b"")
    return at / "x.mp4"


def test_a_video_that_only_the_other_scene_plays(bench):
    ffmpeg("-f", "lavfi", "-i", "testsrc2=s=64x36:r=30:d=1", "-c:v", "mpeg4", bench.root / "lake.mp4")
    bench.write("lake.py", 'import palladion as P\ns = P.Scene(fps=30)\ns.add(P.VideoMobject("lake.mp4", width=8))\ns.wait(1)\nP.run(s)\n')
    main = bench.write("round.py", 'import palladion as P\ns = P.Scene()\ns.add(P.View("lake.py", width=4))\ns.wait(1)\nP.run(s)\n')
    r = bench.python(main)
    assert r.returncode == 0, r.stderr
    package = composition(main.parent / "round.out/round.pldn")
    assert [(package.Blobs(i).Role() or b"").decode() for i in range(package.BlobsLength())] == ["footage"]


def test_a_picture_that_only_the_other_scene_shows_stays_a_file(bench):
    ffmpeg("-f", "lavfi", "-i", "testsrc2=s=640x360:r=30:d=1", "-frames:v", "1", bench.root / "lake.png")
    bench.write("sees.py", 'import palladion as P\ns = P.Scene(fps=30)\ns.add(P.ImageMobject("lake.png", width=8))\ns.wait(.1)\nP.run(s)\n')
    main = bench.write("beyond.py", 'import palladion as P\ns = P.Scene(fps=30)\ns.add(P.View("sees.py", width=4))\ns.wait(.1)\nP.run(s)\n')
    r = bench.python(main)
    assert r.returncode == 0, r.stderr
    path = main.parent / "beyond.out/beyond.pldn"
    assert path.stat().st_size < 4 * 640 * 360 / 10
    package = composition(path)
    assert views(package)[0].Shot() is not None
    (blob,) = [package.Blobs(i) for i in range(package.BlobsLength())]  # so that whoever gets the film gets the picture
    assert (blob.Role(), blob.Name(), blob.Size()) == (b"picture", b"lake.png", (bench.root / "lake.png").stat().st_size)


def test_what_an_earlier_run_left_is_not_taken_and_two_of_one_name_are_two(bench):
    bench.write("a/same.py", 'import palladion as P\ns = P.Scene()\ns.wait(1)\nP.run(s)\n')
    bench.write("b/same.py", 'import palladion as P\ns = P.Scene()\ns.wait(2)\nP.run(s)\n')
    main = bench.write("both.py", 'import palladion as P\na, b = P.View("a/same.py", width=4), P.View("b/same.py", width=4)\n'
                                  'assert (a.duration, b.duration) == (1, 2)\ns = P.Scene()\ns.add(a, b)\ns.wait(1)\nP.run(s)\n')
    r = bench.python(main)
    assert r.returncode == 0, r.stderr
    bench.write("a/same.py", 'import palladion as P\ns = P.Scene()\ns.wait(1)\n')
    r = bench.python(main)
    assert r.returncode and "VIEW_SCRIPT_FAILED" in r.stderr, r.stderr
