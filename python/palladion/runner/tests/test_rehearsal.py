"""`--rehearse`: a narrated scene plays before its speech is bought, on estimated word times.

An image or a video has a placeholder until it is bought; without this, a narrated scene had
nothing to look at until its speech was, and again after every edited sentence. The estimate is
checked against two real recordings of the same voice: it must place words well enough to judge
staging and pacing, and must never be taken for the recording.
"""

from __future__ import annotations

import json
import os
import subprocess
import sys
from pathlib import Path

import pytest

from palladion import runner
from palladion.animation import FadeIn
from palladion.geometry import Square
from palladion.narration import rehearsal
from palladion.timeline import Parallel, Scene
from palladion_materializer.blobstore.local import BlobStore
from palladion_materializer.formats import load_manifest

from .test_runner import needs_daemon, runtime  # noqa: F401 (fixture)
from .test_speech import ENTRY, SPEC, TEXT, lock, project, recorder, report  # noqa: F401 (fixture)

ROOT = Path(__file__).resolve().parents[4]
S = 705_600_000


@pytest.mark.parametrize("path", ["foundation_seams/scene.lock/assets/narr/seams.json",
                                  "circle_area/scene.lock/assets/narr/area.json"])
def test_estimated_words_fall_near_the_recorded_ones(path):
    # The voice itself varies by about a tenth between recordings, so nothing tighter is promised.
    entry = json.loads((ROOT / "examples" / path).read_text())
    words, duration = rehearsal.estimate(entry["request"]["spec"])
    recorded = entry["speech"]["words"]
    assert [(w["w"], w["c0"], w["c1"]) for w in words] == [(w["w"], w["c0"], w["c1"]) for w in recorded]
    length = entry["media"]["duration_flicks"]
    assert max(abs(a["t0"] - b["t0"]) for a, b in zip(words, recorded)) < .15 * length
    assert abs(duration / length - 1) < .15
    edges = [t for w in words for t in (w["t0"], w["t1"])] + [duration]
    assert edges == sorted(edges) and edges[0] == 0


def test_the_requested_speed_and_wide_scripts_change_the_estimate():
    plain = rehearsal.estimate({"text": TEXT})[1]
    slow = rehearsal.estimate({"text": TEXT, "settings": {"speed": "0.8"}})[1]
    assert slow == pytest.approx(plain / .8, abs=S)
    for bad in ("0", "-1", "nan", "0.000001", "fast"):  # the manifest names it; nothing here may fail or balloon
        assert .4 * plain < rehearsal.estimate({"text": TEXT, "settings": {"speed": bad}})[1] < 2.1 * plain
    # Nine syllables; a letter's time each would leave under half a second.
    assert rehearsal.estimate({"text": "삼각형의 넓이입니다."})[0][-1]["t1"] > 1.2 * S


def cued(script: Path, store: BlobStore, *, text: str = TEXT, rehearse: bool = True):
    s = Scene(fps=30)
    s.lock_dir, s.blob_store, s.rehearse = script.with_name(script.stem + ".lock"), store, rehearse
    n = s.narrate("narr/seams", text, key="narration", **SPEC)
    s.timeline = Parallel(n, FadeIn(Square(side_length=1.0, key="sq")).at(n.cue("signature")))
    return s, n


def test_a_rehearsal_runs_and_says_what_it_estimated(tmp_path, recorder, capsys):  # noqa: F811
    project(tmp_path)
    script, out = tmp_path / "scene.py", tmp_path / "out"
    s, n = cued(script, BlobStore(tmp_path / "blobs"))
    assert not n.bound and s.unbound == ["narr/seams"], "an estimate binds nothing"
    assert runner.run(s, ["--rehearse", "--out", str(out)], script=script) == runner.EXIT_OK
    r = report(out)
    assert recorder and r["unbound"] == ["narr/seams"]
    assert r["rehearsal"] == [{"id": "narr/seams", "seconds": n.duration, "words": "estimated"}]
    assert "narr/seams" in capsys.readouterr().err
    # What to buy is still listed, and nothing the materializer owns was written.
    assert [q["id"] for q in load_manifest(out / "requests.json")["requests"]] == ["narr/seams"]
    assert not script.with_name("scene.lock").exists()


def test_a_run_without_the_flag_never_delivers_an_estimate(tmp_path, recorder):  # noqa: F811
    project(tmp_path)
    script, out = tmp_path / "scene.py", tmp_path / "out"
    s, _ = cued(script, BlobStore(tmp_path / "blobs"))
    assert runner.run(s, ["--encode", "--out", str(out)], script=script) == runner.EXIT_UNBOUND
    assert not recorder and "rehearsal" not in report(out)


def test_only_the_edited_sentence_is_estimated(tmp_path, recorder):  # noqa: F811
    """The recording's own times are used while they answer the request, even where its audio
    is not in this store (a fresh checkout); an edited text has none."""
    project(tmp_path)
    script = tmp_path / "scene.py"
    lock(script, entry=ENTRY)
    store = BlobStore(tmp_path / "blobs")
    s, n = cued(script, store)
    assert not n.bound and n.duration_flicks == ENTRY["media"]["duration_flicks"]
    assert runner.run(s, ["--rehearse", "--out", str(tmp_path / "a")], script=script) == runner.EXIT_OK
    assert report(tmp_path / "a")["rehearsal"][0]["words"] == "recorded"
    s, n = cued(script, store, text=TEXT + " Then look again.")
    assert runner.run(s, ["--rehearse", "--out", str(tmp_path / "b")], script=script) == runner.EXIT_OK
    assert report(tmp_path / "b")["rehearsal"][0]["words"] == "estimated"


SCRIPT = """
import palladion as P

s = P.Scene(fps=30)
n = s.narrate("narr/area", "Draw one square. Then draw its diagonal.", provider="elevenlabs",
              model="eleven_multilingual_v2", voice="JBFqnCBsd6RMkjVDRZzb", seed=7)
length = n.duration  # read while the script runs, before `run` sees the flags
square = P.Square(key="square")
line = P.Line((-1, -1, 0), (1, 1, 0), key="diagonal")
s.timeline = P.Parallel(n, P.Sequential(P.Create(square, run_time=.5).at(n.cue("square")),
                                        P.Create(line, run_time=.5).at(n.cue("diagonal"))))
P.run(s)
"""


@needs_daemon
def test_the_same_script_rehearses_from_its_command_line(tmp_path, runtime):  # noqa: F811
    project(tmp_path)
    script = tmp_path / "scene.py"
    script.write_text(SCRIPT)
    env = {**os.environ, "PYTHONPATH": os.pathsep.join(map(str, (
        ROOT / "python", ROOT / "python/palladion_materializer/src"))),
           "PALLADION_BLOB_ROOT": str(tmp_path / "blobs")}

    def go(*flags):
        return subprocess.run([sys.executable, str(script), *flags], env=env, capture_output=True, text=True)

    plain = go("--build")
    assert plain.returncode == runner.EXIT_UNBOUND, plain.stderr
    done = go("--build", "--rehearse", "--blob-root", str(tmp_path / "other"))
    assert done.returncode == runner.EXIT_OK, done.stderr
    # Its own directory: a rehearsal neither replaces a delivery nor is mistaken for one.
    assert (tmp_path / "scene.rehearsal.out" / "scene.pldn").exists()
    assert not (tmp_path / "scene.out" / "scene.pldn").exists()
    assert report(tmp_path / "scene.rehearsal.out")["rehearsal"][0]["words"] == "estimated"


READ_AFTER = SCRIPT.replace("P.run(s)", "") .replace("s.timeline =", "s.timeline = None\ns.play(") \
    .replace('n.cue("diagonal"))))', 'n.cue("diagonal")))))\ns.play(square.animate(rate_func=lambda t: t / 2).shift(P.UP))'
                                     "\nsquare.get_center()\n")
IN_CONSTRUCT = """
import palladion as P

class Lesson(P.Scene):
    def construct(self):
        voice = self.narrate("narr/area", "Draw one square.", provider="elevenlabs",
                             model="eleven_multilingual_v2", voice="JBFqnCBsd6RMkjVDRZzb")
        square = P.Square()
        self.play(voice, square.animate(rate_func=lambda t: t / 2).shift(P.UP))
        square.get_center()

P.run(Lesson(fps=30))
"""


@pytest.mark.parametrize("text", [READ_AFTER, IN_CONSTRUCT], ids=["module", "construct"])
def test_an_error_in_a_rehearsal_does_not_ask_for_the_speech(tmp_path, text):
    project(tmp_path)
    script = tmp_path / "scene.py"
    script.write_text(text)
    env = {**os.environ, "PYTHONPATH": os.pathsep.join(map(str, (
        ROOT / "python", ROOT / "python/palladion_materializer/src"))),
           "PALLADION_BLOB_ROOT": str(tmp_path / "blobs")}
    done = subprocess.run([sys.executable, str(script), "--rehearse"], env=env, capture_output=True, text=True)
    assert done.returncode == runner.EXIT_ERROR and "PLAY_READ_UNKNOWN" in done.stderr, done.stderr
    assert "speech not bound" not in done.stderr and "rehearsal: silence stands in" in done.stderr, done.stderr
