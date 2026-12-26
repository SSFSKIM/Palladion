"""tests/landing/first.py: a scene that is refused, hangs, comes out empty or has no package is named and fails the check,
and the others are drawn all the same. A stand-in checkout: its SDK, its daemon and its command are scripts."""
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
pytestmark = pytest.mark.skipif(not shutil.which("ffmpeg"), reason="no ffmpeg on the path (tools/env has it)")

SCENE = '''
import json, pathlib, sys
how = json.loads((pathlib.Path({root!r}) / "how.json").read_text())
name, out = sys.argv[1] if not sys.argv[1].startswith("--") else pathlib.Path(__file__).parent.name, pathlib.Path(sys.argv[sys.argv.index("--out") + 1])
if how.get(name) == "no package":
    sys.exit("TypeError: a word the SDK has not")
out.mkdir(parents=True)
(out / "scene.pldn").write_text(name)
'''
# One frame in four is drawn on; `daemon start` leaves a process whose pid it says, as the real one does.
PALLADION = '''#!{python}
import json, os, pathlib, signal, subprocess, sys, time
import numpy as np
a, at, root = sys.argv[1:], lambda k: sys.argv[sys.argv.index(k) + 1], pathlib.Path({root!r})
pid = pathlib.Path(os.environ["PALLADION_RUNTIME_DIR"]) / "pid"
if a[0] == "daemon":
    if a[1] == "start":
        if not pid.exists():
            pid.write_text(str(subprocess.Popen(["sleep", "300"], stdin=-3, stdout=-3, stderr=-3, start_new_session=True).pid))
            (pid.parent / "palladiond.sock.log").write_text("the daemon's own words")
        print("palladiond pid", pid.read_text(), "(build 00) at", pid)
    elif pid.exists():
        try:
            os.kill(int(pid.read_text()), signal.SIGKILL)
        except ProcessLookupError:
            pass
        pid.unlink()
    sys.exit(0)
said = pathlib.Path(a[1])
film = json.loads(said.read_text())["shots"][0] if a[0] == "master" else None
name = (said.parent / film["package"]).read_text() if film else said.read_text()
how = json.loads((root / "how.json").read_text()).get(name)
with (root / "asked").open("a") as f:
    print(name, a[0], os.environ.get("__GL_SHADER_DISK_CACHE_PATH"), file=f)
if how == "refused" or how == "no film" and film:
    sys.exit("palladion: error RENDER_FAILED: vkCmdPushConstants pushed a null pointer")
if how == "hangs":
    pid.unlink()
    time.sleep(60)
w, h = map(int, at("--size").split("x"))
p = np.full((h, w, 4), 30, np.uint8)
if how != "empty":
    p[:h // 2, :w // 2, :3] = 200
p[:4, :4, :3] = 255  # a label
out = pathlib.Path(at("--out"))
if film:
    count = film["end"] - film["first"] - (how == "short")
    subprocess.run([{ffmpeg!r}, "-v", "error", "-f", "rawvideo", "-pix_fmt", "rgba", "-s", at("--size"), "-r", "24", "-i", "-", "-c:v", "mpeg4", out],
                   input=p.tobytes() * count, check=True)
else:
    out.mkdir(parents=True)
    (out / "f.rgba").write_bytes(p.tobytes())
    (out / "frames.json").write_text(json.dumps({{"frames": [{{"frame": int(at("--frames")), "file": "f.rgba", "blake3": ""}}]}}))
'''


@pytest.fixture
def ask(tmp_path):
    """first.py in the stand-in checkout, with a limit of a few seconds, for scenes that go as `how` says."""
    root = tmp_path / "checkout"
    for f in ("tests/landing/first.py", "tests/landing/frames.py", "tests/landing/pictures.py"):
        (root / f).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy(REPO / f, root / f)
    for d in ("tests/parity", "cpp/media/tests"):  # what those import
        (root / d).parent.mkdir(parents=True, exist_ok=True)
        (root / d).symlink_to(REPO / d)
    texts = {"tools/env": f'#!/bin/sh\nPYTHONPATH="{root}/python" exec "$@"\n',
             "build/release/bin/palladion": PALLADION.format(python=sys.executable, root=str(root), ffmpeg=shutil.which("ffmpeg")),
             "python/palladion/__init__.py": "", "python/palladion/ir/__init__.py": "",
             "python/palladion/ir/container.py": "import types\ndef read(b):\n    return types.SimpleNamespace(package_hash=b'\\0' * 32)\n",
             "perf/c11/unseen/1/x": "", "perf/c11/library/classroom/x": "", "perf/workloads/counts/x": ""}
    texts |= {f: SCENE.format(root=str(root)) for f in ("tests/landing/scenes/first.py", "examples/disc_method/scene.py")}
    for f, text in texts.items():
        (root / f).parent.mkdir(parents=True, exist_ok=True)
        (root / f).write_text(text)
        (root / f).chmod(0o755)

    def go(*scenes, **how):
        (root / "how.json").write_text(json.dumps(how))
        (root / "asked").unlink(missing_ok=True)
        out = tmp_path / "out"
        shutil.rmtree(out, ignore_errors=True)
        code = ("import sys; sys.path.insert(0, 'tests/landing'); import first; first.FIRST_S = first.LIMIT_S = 8; sys.exit(first.main())")
        p = subprocess.run([sys.executable, "-c", code, "--out", out, *scenes], cwd=root, capture_output=True, text=True,
                           env={**os.environ, "PYTHONPATH": f"{root}/python", "__GL_SHADER_DISK_CACHE_PATH": "kept"})
        return p, out, (root / "asked").read_text().splitlines() if (root / "asked").exists() else []

    return go


def test_each_scene_is_a_still_and_a_film_and_is_kept_to_be_looked_at(ask):
    p, out, asked = ask("default", "disc_method")
    assert p.returncode == 0, p.stdout + p.stderr
    assert asked == [f"{n} {what} kept" for n in ("default", "disc_method") for what in ("render", "master")]
    assert {f.name for f in out.iterdir()} == {f"{n}.{x}" for n in ("default", "disc_method") for x in ("png", "mp4")}


@pytest.mark.parametrize("how, still, film", [
    ("refused", "pushed a null pointer", "pushed a null pointer"), ("no film", "", "pushed a null pointer"), ("hangs", "not drawn after 8 s", "not drawn after 8 s"),
    ("empty", "drawn, and empty", "drawn, and empty at frames 12, 13"), ("short", "", "its video has 11 frames of 12")])
def test_what_is_not_drawn_is_named_and_the_rest_is_drawn(ask, how, still, film):
    p, out, _ = ask("default", "view", default=how)
    lines = p.stdout.splitlines()
    assert p.returncode == 1, p.stdout + p.stderr
    for what, why in (("still", still), ("film", film)):
        assert any(x.startswith(f"FAILED default {what}: ") and why in x if why else x.startswith(f"drawn default {what} ") for x in lines), p.stdout
    assert any(x.startswith("drawn view film") for x in lines), p.stdout
    assert (out / "daemon-0.log").read_text() == "the daemon's own words"


def test_a_scene_without_a_package_says_what_the_sdk_said(ask):
    p, _, asked = ask("default", "view", default="no package")
    assert p.returncode == 1 and "FAILED default still: no package: TypeError: a word the SDK has not" in p.stdout, p.stdout + p.stderr
    assert [x.split()[0] for x in asked] == ["view", "view"]


def test_every_scene_of_the_list_is_in_the_repository():
    sys.path.insert(0, str(REPO / "tests/landing"))
    import first

    own = (REPO / first.OWN).read_text()
    for name, (script, args, *_) in first.SCENES.items():
        assert (REPO / script).is_file() and all(f"def {a}(" in own for a in args), name
