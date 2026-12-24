"""tests/landing: what a changed picture is said to be, and which frames of two landings are compared, from stand-ins for
both landings' programs."""
import json
import os
import subprocess
import sys
from pathlib import Path

import numpy as np
import pytest

LANDING = Path(__file__).resolve().parents[2] / "tests/landing"
sys.path.insert(0, str(LANDING))
import pictures  # noqa: E402

W, H = 192, 108


@pytest.fixture
def exact():
    """A slope with a bright box whose left edge lies inside a pixel."""
    p = np.repeat(np.repeat(np.linspace(40.2, 90.7, W)[None, :, None], H, 0), 3, 2)
    p[30:70, 60:120] = (200.3, 120.1, 60.4)
    p[30:70, 59] = (140, 90, 60)
    return p


def codes(p):
    return np.floor(np.clip(p, 0, 255) + .5).astype(np.uint8)


def judged(exact, before, after):
    j = pictures.judge(codes(before), codes(after), exact)
    return pictures.word(j), j


def test_equal_pictures_have_nothing_to_say(exact):
    assert pictures.change(codes(exact), codes(exact)) == {"pixels": 0}


def test_a_thing_that_is_missing_is_clearly_further_and_found_where_it_was(exact):
    spot = exact.copy()
    spot[80:86, 20:26] = (230, 230, 230)
    word, j = judged(spot, spot, exact)
    assert word == "clearly further" and j["worse"] >= 30 and j["better"] == 0
    assert 19 <= j["worst"]["at"][0] <= 26 and 79 <= j["worst"]["at"][1] <= 86
    c = pictures.change(codes(spot), codes(exact))
    assert c["pixels"] == 36 and c["box"] == [20, 80, 26, 86] and c["shown"] >= 30
    assert judged(spot, exact, spot)[0] == "nearer"


def test_other_roundings_at_an_edge_are_seen_by_nobody(exact):
    rng = np.random.default_rng(1)
    noisy = [exact.copy(), exact.copy()]
    for p in noisy:
        p[30:70, 59] += rng.uniform(-9, 9, (40, 1))
    word, j = judged(exact, *noisy)
    assert word != "clearly further" and j["worse"] == j["worse_squares"] == 0


def test_a_surface_that_is_a_little_lighter_all_over_is_clearly_further(exact):
    tint = exact + 2.2
    word, j = judged(exact, exact, tint)
    assert word == "clearly further" and j["worse"] == 0 and j["worse_squares"] >= 10
    assert judged(exact, exact, exact + .4)[0] != "clearly further"


def test_the_close_up_stays_in_the_picture(exact):
    a = codes(exact)
    assert pictures.close(a, a, exact, (0, H - 1)).shape == (270, 4 * 480 + 18, 3)


PALLADION = '''#!{python}
import hashlib, json, pathlib, sys
import numpy as np
a = sys.argv[1:]
if a[0] != "render":
    sys.exit(0)
said = json.loads(pathlib.Path(a[1]).read_text())
if said.get("format", 1) > {opens}:
    sys.exit("error: a package of another schema")
at = {{k: a[a.index(k) + 1] for k in ("--size", "--frames", "--out")}}
if said["scene"] in {refuses}:
    sys.exit("error: FRAME_LOOP_REFUSED")
w, h = map(int, at["--size"].split("x"))
out = pathlib.Path(at["--out"]); (out / "frames").mkdir(parents=True)
rows = []
for f in map(int, at["--frames"].split(",")):
    p = np.full((h, w, 4), 255, np.uint8)
    p[:, :, 0] = f
    p[10:20, 10:20, 1] = said["green"] + {shift} * (said["scene"] == "moved")
    (out / f"frames/{{f}}.rgba").write_bytes(p.tobytes())
    rows.append({{"frame": f, "file": f"frames/{{f}}.rgba", "blake3": hashlib.sha256(p.tobytes()).hexdigest()}})
(out / "frames.json").write_text(json.dumps({{"frames": rows}}))
'''
SCENE = '''
import json, pathlib, sys
from landed import GREEN, FORMAT
name, out = sys.argv[1], pathlib.Path(sys.argv[sys.argv.index("--out") + 1])
if name == "newer" and FORMAT == 1:
    sys.exit("AttributeError: no such thing")
out.mkdir(parents=True)
(out / "scene.pldn").write_text(json.dumps({"scene": name, "green": GREEN, "format": FORMAT}))
'''


def landing(at: Path, *, green=100, form=1, opens=1, refuses=(), shift=0) -> Path:
    for d in ("tools", "build/release/bin", "python"):
        (at / d).mkdir(parents=True)
    (at / "tools/env").write_text(f'#!/bin/sh\nPYTHONPATH="{at}/python" exec "$@"\n')
    (at / "python/landed.py").write_text(f"GREEN, FORMAT = {green}, {form}\n")
    (at / "build/release/bin/palladion").write_text(PALLADION.format(python=sys.executable, opens=opens, refuses=repr(set(refuses)), shift=shift))
    for f in ("tools/env", "build/release/bin/palladion"):
        (at / f).chmod(0o755)
    return at


@pytest.fixture
def run(tmp_path):
    """tests/landing/frames.py with a scene list of its own and two stand-ins."""
    scene = tmp_path / "scene.py"
    scene.write_text(SCENE)
    draws = [{"size": "64x36"}]
    (tmp_path / "set.json").write_text(json.dumps({"scenes": {n: {"script": str(scene), "args": [n], "frames": [3, 9], "draws": draws}
                                                              for n in ("held", "moved", "newer")}}))

    def go(before: Path, after: Path):
        env = {**os.environ, "PALLADION_LANDING_HOME": str(tmp_path / "home"),
               "PATH": f"{Path(sys.executable).parent}:{os.environ['PATH']}"}
        p = subprocess.run([sys.executable, LANDING / "frames.py", "--out", tmp_path / "out", "--set", tmp_path / "set.json",
                            "--before", before, "--after", after], env=env, capture_output=True, text=True)
        assert (tmp_path / "out/report.json").exists(), p.stdout + p.stderr
        return p.returncode, {r["name"]: r for r in json.loads((tmp_path / "out/report.json").read_text())["rows"]}

    return go


def test_frames_of_two_landings(tmp_path, run):
    code, rows = run(landing(tmp_path / "a"), landing(tmp_path / "b", form=1, shift=30))
    assert code == 0
    assert rows["held-3-64x36"]["state"] == "same"
    moved = rows["moved-9-64x36"]
    assert (moved["state"], moved["pixels"], moved["largest"], moved["by"]) == ("changed", 100, 30, "the renderer")
    assert moved["no_exact"] and (tmp_path / "out/pictures/moved-9-64x36/close.png").exists()


@pytest.mark.parametrize("opens, by", [(2, "the SDK"), (1, "the renderer or the SDK: the new one doesn't open the old package")])
def test_a_change_the_sdk_made_is_named(tmp_path, run, opens, by):
    b = landing(tmp_path / "b", green=130, form=2, opens=2)
    if opens == 1:
        text = (b / "build/release/bin/palladion").read_text()
        (b / "build/release/bin/palladion").write_text(text.replace('said.get("format", 1) > 2', 'said.get("format", 1) != 2'))
    code, rows = run(landing(tmp_path / "a"), b)
    assert code == 0 and rows["held-3-64x36"]["by"] == by
    assert rows["newer-3-64x36"]["state"] == "new"


def test_a_frame_that_is_not_drawn_any_more_fails(tmp_path, run):
    code, rows = run(landing(tmp_path / "a"), landing(tmp_path / "b", refuses=("held",)))
    assert code == 1 and rows["held-3-64x36"]["state"] == "lost" and "REFUSED" in rows["held-3-64x36"]["why"]
