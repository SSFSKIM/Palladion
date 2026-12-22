"""A narration clip from the core scene (C1 K9; package.fbs NarrationClip): the blob it names,
its leaf of the audio's length rounded up to the grid, and the word-offset rounding rule."""

from __future__ import annotations

import json
import os
import subprocess
from pathlib import Path

import pytest

from palladion.core import Scene
from palladion.core import timing as T
from palladion.ir import schema_fb as fb
from palladion.ir.container import read

ROOT = Path(__file__).resolve().parents[4]
AUDIO = "ab" * 32
F30 = T.FLICKS_PER_SECOND // 30


def test_a_narration_is_a_clip_on_a_rounded_leaf():
    s = Scene(fps=30)
    leaf = s.narration(AUDIO, size=1234, duration_flicks=75 * F30 - 5, key="voice")
    assert (leaf.min, leaf.preferred, leaf.max) == (75 * F30,) * 3
    s.timeline = s.seq(s.beat(0.5), leaf)
    pkg = fb.ScenePackage.GetRootAs(read(s.to_wire()).ir)
    [blob] = [pkg.Blobs(i) for i in range(pkg.BlobsLength())]
    assert blob.Role() == b"narration" and blob.Size() == 1234
    comp = pkg.Composition()
    assert comp.NarrationsLength() == 1
    clip = comp.Narrations(0)
    assert clip.Blob() == 0 and clip.Duration() == 75 * F30 - 5 and clip.Key() == b"voice"
    iv = comp.Timing().Intervals(clip.Interval())
    assert (iv.Min(), iv.Preferred(), iv.Max(), iv.Group()) == (75 * F30, 75 * F30, 75 * F30, fb.IntervalGroup.Leaf)


def test_a_narrations_words_travel_with_it():
    s = Scene(fps=30)
    words = ((0, 1, 5, 100), (2, 6, 100, 75 * F30))
    leaf = s.narration(AUDIO, size=1, duration_flicks=75 * F30, text="r é²..", words=words, cue_grade=True)
    s.timeline = s.seq(leaf)
    clip = fb.ScenePackage.GetRootAs(read(s.to_wire()).ir).Composition().Narrations(0)
    assert clip.Text().decode() == "r é².." and clip.CueGrade()
    assert tuple((w.C0(), w.C1(), w.T0(), w.T1()) for w in map(clip.Words, range(clip.WordsLength()))) == words


def test_word_offsets_round_to_the_nearest_frame_ties_later():
    s = Scene(fps=30)
    assert isinstance(s.frame_offset(0), T.Flicks)
    assert s.frame_offset(10 * F30 + F30 // 2 - 1) == 10 * F30
    assert s.frame_offset(10 * F30 + F30 // 2) == 11 * F30  # F30 is even: the exact tie goes later
    assert s.frame_offset(10 * F30 + F30 // 2 + 1) == 11 * F30
    with pytest.raises(ValueError):
        s.narration(AUDIO, size=1, duration_flicks=0)


def _pld_ir() -> str | None:
    exe = os.environ.get("PALLADION_PLD_IR") or str(ROOT / "build" / "release" / "cpp" / "ir" / "pld-ir")
    return exe if os.path.exists(exe) else None


@pytest.mark.skipif(_pld_ir() is None, reason="no pld-ir built")
@pytest.mark.parametrize("offset,frames", [
    (T.FLICKS_PER_SECOND * 1517 // 1000, 46),  # 45.51 frames: nearest
    (45 * F30 + F30 // 2, 46),                  # exactly half a frame: the later
])
def test_a_word_pin_as_documented_solves_on_the_grid(tmp_path, offset, frames):
    """Exactly what Scene.narration's docstring says, unwrapped: constrain with frame_offset's
    result. The narration waits for a 2 s gate, so its start is the solve's; the pin sits the
    word's nearest frame after it."""
    s = Scene(fps=30)
    narr = s.narration(AUDIO, size=10, duration_flicks=151 * F30, key="voice")
    pinned = s.beat(T.Flicks(10 * F30), label="pinned")
    gate = s.beat(2, label="gate")
    s.timeline = s.par(s.seq(s.beat(0.41, min=0, max=1000, label="hold"), narr),
                       s.seq(s.beat(T.Flicks(5 * F30), min=0, max=1000, label="lead"), pinned), gate)
    s.constrain(gate.end, narr.start, lo=0)
    s.constrain(narr.start, pinned.start, lo=s.frame_offset(offset), hi=s.frame_offset(offset))
    wire, pkg = tmp_path / "s.wire", tmp_path / "s.pldn"
    s.write_wire(wire)
    p = subprocess.run([_pld_ir(), "build", str(wire), "-o", str(pkg)], capture_output=True, text=True)
    assert p.returncode == 0, p.stderr
    dump = json.loads(subprocess.run([_pld_ir(), "dump", str(pkg)], capture_output=True, text=True,
                                     check=True).stdout)
    solved = dump["baked"]["solved"]
    intervals = dump["composition"]["timing"]["intervals"]
    at = {iv.get("label"): solved[i] for i, iv in enumerate(intervals) if iv.get("label")}
    assert at["voice"]["start"] == 60
    assert at["pinned"]["start"] == 60 + frames


def test_a_narrations_role_survives_a_generic_registration():
    s = Scene(fps=30)
    leaf = s.narration(AUDIO, size=10, duration_flicks=30 * F30)
    s.blob(AUDIO, size=10)  # a helper naming the same blob with no role
    s.timeline = s.seq(leaf)
    pkg = fb.ScenePackage.GetRootAs(read(s.to_wire()).ir)
    assert pkg.Blobs(0).Role() == b"narration"
    t = Scene(fps=30)
    t.blob(AUDIO, size=10, role="image")
    with pytest.raises(ValueError, match="role 'image'"):
        t.narration(AUDIO, size=10, duration_flicks=30 * F30)
