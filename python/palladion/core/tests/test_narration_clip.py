"""A narration clip from the core scene (C1 K9; package.fbs NarrationClip): the blob it names,
its leaf of the audio's length rounded up to the grid, and the word-offset rounding rule."""

from __future__ import annotations

import pytest

from palladion.core import Scene
from palladion.core import timing as T
from palladion.ir import schema_fb as fb
from palladion.ir.container import read

AUDIO = "ab" * 32
F30 = T.FLICKS_PER_SECOND // 30


def test_a_narration_is_a_clip_on_a_rounded_leaf():
    s = Scene(fps=30)
    leaf = s.narration(AUDIO, size=1234, duration=75 * F30 - 5, key="voice")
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


def test_word_offsets_round_to_the_nearest_frame_ties_later():
    s = Scene(fps=30)
    assert s.frame_offset(10 * F30 + F30 // 2 - 1) == 10 * F30
    assert s.frame_offset(10 * F30 + F30 // 2) == 11 * F30  # F30 is even: the exact tie goes later
    assert s.frame_offset(10 * F30 + F30 // 2 + 1) == 11 * F30
    with pytest.raises(ValueError):
        s.narration(AUDIO, size=1, duration=0)
