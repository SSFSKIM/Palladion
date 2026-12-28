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
import films  # noqa: E402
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


def test_a_frame_gone_dark_says_how_much_darker_it_is(exact):
    assert pictures.change(codes(exact), codes(exact * 0))["brighter"] == pytest.approx(-codes(exact).mean((0, 1)) @ pictures.LUMA, abs=.001)


def test_a_sheet_has_every_frame_under_its_words(exact):
    a = codes(exact)
    p = pictures.sheet([("Dark -3.1 {", a, a // 2), ("wide", a.repeat(8, 0).repeat(8, 1), a.repeat(8, 0).repeat(8, 1))])
    assert p.shape == (26 + H + 26 + 4 * H, 3 * 4 * W + 12, 3)
    assert (p[26:26 + H, :W] == a).all() and (p[6:20] == 0).any() and (p[26 + H // 2, W + 6:2 * W + 6] == a[H // 2] // 2).all()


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
EXACT = '''#!{python}
import json, pathlib, sys
import numpy as np
a = sys.argv[1:]
said = json.loads(pathlib.Path(a[0]).read_text())
if said["scene"] == {breaks!r}:
    sys.exit(2)
if said["scene"] == {unknown!r}:
    print("refused: a thing it has not", file=sys.stderr)
    sys.exit(3)
w, h = map(int, a[a.index("--size") + 1].split("x"))
p = np.ones((h, w, 3), "<f4")
p[:, :, 0] = int(a[a.index("--frame") + 1]) / 255
p[10:20, 10:20, 1] = 100 / 255
out = pathlib.Path(a[a.index("--out") + 1]); out.mkdir(parents=True, exist_ok=True)
(out / "picture.f32").write_bytes(p.tobytes())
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


def landing(at: Path, *, green=100, form=2, opens=2, refuses=(), shift=0, unknown="", breaks="") -> Path:
    for d in ("tools", "build/release/bin", "python"):
        (at / d).mkdir(parents=True)
    (at / "tools/env").write_text(f'#!/bin/sh\nPYTHONPATH="{at}/python" exec "$@"\n')
    (at / "python/landed.py").write_text(f"GREEN, FORMAT = {green}, {form}\n")
    (at / "build/release/bin/palladion").write_text(PALLADION.format(python=sys.executable, opens=opens, refuses=repr(set(refuses)), shift=shift))
    (at / "build/release/bin/pld-exact-flat").write_text(EXACT.format(python=sys.executable, unknown=unknown, breaks=breaks))
    for f in ("tools/env", "build/release/bin/palladion", "build/release/bin/pld-exact-flat"):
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
        said = json.loads((tmp_path / "out/report.json").read_text())
        return p.returncode, {r["name"]: r for r in said["rows"]}, said["failures"]

    return go


def test_frames_of_two_landings(tmp_path, run):
    code, rows, _ = run(landing(tmp_path / "a"), landing(tmp_path / "b", shift=1))
    assert code == 0
    assert rows["held-3-64x36"]["state"] == "same"
    moved = rows["moved-9-64x36"]
    assert (moved["state"], moved["pixels"], moved["largest"], moved["by"]) == ("changed", 100, 1, "the renderer")
    assert moved["verdict"] == "a little further" and (tmp_path / "out/pictures/moved-9-64x36/close.png").exists()


def test_a_picture_that_went_wrong_fails_and_one_put_right_does_not(tmp_path, run):
    right, wrong = landing(tmp_path / "a"), landing(tmp_path / "b", shift=30)
    code, rows, failures = run(right, wrong)
    assert code == 1 and rows["moved-3-64x36"]["verdict"] == "clearly further" and len(failures) == 1
    assert (tmp_path / "out/sheet-1.png").exists() and not (tmp_path / "out/sheet-2.png").exists()
    code, rows, failures = run(wrong, right)
    assert code == 0 and rows["moved-3-64x36"]["verdict"] == "nearer" and not failures


def test_a_picture_the_exact_renderer_refuses_is_a_reader_s_to_judge(tmp_path, run):
    code, rows, _ = run(landing(tmp_path / "a"), landing(tmp_path / "b", shift=30, unknown="moved"))
    assert code == 0 and rows["moved-3-64x36"]["no_exact"] == "a thing it has not"


@pytest.mark.parametrize("how", ["breaks", "is missing"])
def test_an_exact_renderer_that_cannot_judge_fails(tmp_path, run, how):
    b = landing(tmp_path / "b", shift=1, breaks="moved" if how == "breaks" else "")
    if how == "is missing":
        (b / "build/release/bin/pld-exact-flat").unlink()
    code, _, failures = run(landing(tmp_path / "a"), b)
    assert code == 1 and "exact renderer" in failures[0]


@pytest.mark.parametrize("opens, by", [(2, "the SDK"), (1, "not told apart")])
def test_a_change_the_sdk_made_is_named(tmp_path, run, opens, by):
    b = landing(tmp_path / "b", green=99)
    if opens == 1:
        text = (b / "build/release/bin/palladion").read_text()
        (b / "build/release/bin/palladion").write_text(text.replace('said.get("format", 1) > 2', 'said.get("format", 1) != 2'))
    code, rows, _ = run(landing(tmp_path / "a", form=1, opens=1), b)
    assert code == 0 and rows["held-3-64x36"]["by"] == by
    assert rows["newer-3-64x36"]["state"] == "new"


def test_a_frame_that_is_not_drawn_fails(tmp_path, run):
    every = ("held", "moved", "newer")
    code, rows, _ = run(landing(tmp_path / "a"), landing(tmp_path / "b", refuses=("held",)))
    assert code == 1 and rows["held-3-64x36"]["state"] == "lost" and "REFUSED" in rows["held-3-64x36"]["why"]
    code, rows, failures = run(landing(tmp_path / "c", refuses=every), landing(tmp_path / "d", refuses=every))
    assert code == 1 and {r["state"] for r in rows.values()} == {"drawn by neither"} and len(failures) == 2
    code, rows, failures = run(landing(tmp_path / "e", refuses=every), landing(tmp_path / "f"))
    assert code == 1 and {r["state"] for r in rows.values()} == {"new"} and "nothing was compared" in failures[0]


def test_a_scene_whose_script_changed_with_the_sdk_says_so(tmp_path, run):
    said = json.loads((tmp_path / "set.json").read_text())
    script, (a, b) = LANDING / "scenes/paints.py", (landing(tmp_path / "a", form=1), landing(tmp_path / "b"))
    said["scenes"] = {"held": {**said["scenes"]["held"], "script": str(script.relative_to(LANDING.parents[1]))}}
    (tmp_path / "set.json").write_text(json.dumps(said))
    for at in (a, b):  # the present script runs with neither SDK; each landing holds one that does
        (at / "tests/landing/scenes").mkdir(parents=True)
        (at / "tests/landing/scenes/paints.py").write_text(SCENE if at is b else SCENE.replace('"green": GREEN', '"green": 50'))
    code, rows, _ = run(a, b)
    assert rows["held-3-64x36"]["by"] == "another script" and code == 0


def test_what_the_set_knows_of_a_scene_is_told_where_it_changed(tmp_path, run):
    said = json.loads((tmp_path / "set.json").read_text())
    said["scenes"]["moved"]["note"], said["scenes"]["held"]["note"] = "it flips by itself", "it never changes"
    (tmp_path / "set.json").write_text(json.dumps(said))
    run(landing(tmp_path / "a"), landing(tmp_path / "b", shift=1))
    text = (tmp_path / "out/report.md").read_text()
    assert "Known of moved: it flips by itself" in text and "it never changes" not in text


def test_a_word_for_a_slow_film_holds_for_the_landing_that_brings_it(tmp_path):
    before, now = tmp_path / "before", tmp_path / "now"
    for at in (before, now):
        (at / "perf/c11").mkdir(parents=True)
    (now / films.WORDS).write_text('"wide/1/music" = "mirrored light"\n"wide/1/food" = "edges"\n"wide/1/astronomy" = "a sky"\n')
    assert len(films.words(before, now)) == 3  # the landing before had no such file
    (before / films.WORDS).write_text('"wide/1/food" = "edges"\n"wide/1/astronomy" = "lamps"\n')
    assert films.words(before, now) == {"wide/1/music": "mirrored light", "wide/1/astronomy": "a sky"}
    said = films.command(before, now, tmp_path / "out", "a lot")
    assert said[-6:] == ["--lot", "a lot", "--explained", "wide/1/music=mirrored light", "--explained", "wide/1/astronomy=a sky"]
