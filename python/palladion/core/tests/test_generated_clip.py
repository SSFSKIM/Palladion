"""A generated video clip from the core scene (C3 AD12; package.fbs GeneratedClip): one record per
`Scene.generated_clip` call, in call order, on the caller's leaf; the bound output's blob resolved
to its index at write; only types and shapes refused at the call; a scene without clips written as
before; and pld-ir building a scene with a bound clip and an unbound one, and refusing the member's
rules, which only the engine checks."""

from __future__ import annotations

import json
import os
import subprocess
from fractions import Fraction
from pathlib import Path

import flatbuffers
import pytest
from flatbuffers import number_types as N

from palladion.core import Scene
from palladion.core import scene as core_scene
from palladion.core import timing as T
from palladion.ir import schema_fb as fb
from palladion.ir.container import read

ROOT = Path(__file__).resolve().parents[4]
F30 = T.FLICKS_PER_SECOND // 30
VIDEO = "cd" * 32
AUDIO = "ab" * 32  # sorts before VIDEO, so the video's blob is index 1
FIRST = "ef" * 32
NONE = 0xFFFFFFFF
MEDIA = core_scene.ClipMedia(150, Fraction(30), 1280, 720, 1, 13, 6, sound=True)
SITE = ("scene.py", 7)


def leaf(s: Scene, duration_flicks: int, label: str = "") -> T.Interval:
    """What V3's layer declares: a leaf fixed at the duration rounded up to the grid."""
    f = s.frame
    return s.beat(T.Flicks(-(-duration_flicks // f) * f), label=label)


def two_clips() -> tuple[Scene, int]:
    s = Scene(fps=30)
    five = 5 * T.FLICKS_PER_SECOND
    a, b = leaf(s, five, "a"), leaf(s, five + 1, "b")
    # The video is named first and the audio, whose digest sorts lower, after it: the clip's blob
    # index is the video's place in the table sorted by digest (1), not its call order (0).
    s.generated_clip("shots/intro", a, duration_flicks=five, sha256=VIDEO, size=4321, media=MEDIA, first=(FIRST, 7))
    s.generated_clip("shots/outro", b, duration_flicks=five + 1)
    narr = s.narration(AUDIO, size=10, duration_flicks=30 * F30, key="voice")
    s.timeline = s.par(s.seq(a, b), narr)
    return s, five


def records(s: Scene):
    pkg = fb.ScenePackage.GetRootAs(read(s.to_wire()).ir)
    comp = pkg.Composition()
    return pkg, comp, [comp.Generated(i) for i in range(comp.GeneratedLength())]


def test_clips_round_trip_in_call_order():
    s, five = two_clips()
    pkg, comp, (bound, unbound) = records(s)
    blobs = [pkg.Blobs(i) for i in range(pkg.BlobsLength())]
    assert [b.Role() for b in blobs] == [b"narration", b"generated-video", b"conditioning-frame"]
    assert blobs[1].Size() == 4321
    assert (bound.Key(), bound.Duration(), bound.File().Blob()) == (b"shots/intro", five, 1)
    assert (unbound.Key(), unbound.Duration(), unbound.File()) == (b"shots/outro", five + 1, None)
    f = bound.File()
    assert core_scene.ClipMedia(f.Frames(), Fraction(f.Rate().Num(), f.Rate().Den()), f.Width(), f.Height(), f.Primaries(),
                                f.Transfer(), f.Matrix(), f.ChromaLocation(), f.FullRange(), f.Sound()) == MEDIA
    assert (bound.First(), bound.Last(), bound.Interpolated()) == (2, NONE, None)
    timing = comp.Timing()
    for clip, frames in ((bound, 150), (unbound, 151)):
        iv = timing.Intervals(clip.Interval())
        assert (iv.Min(), iv.Preferred(), iv.Max(), iv.Group()) == (frames * F30,) * 3 + (fb.IntervalGroup.Leaf,)


def test_a_scene_without_clips_writes_none():
    s = Scene(fps=30)
    s.timeline = s.beat(1)
    _, comp, clips = records(s)
    assert clips == [] and comp.GeneratedIsNone()


@pytest.mark.parametrize("args,what", [
    ((7, "leaf", F30), "the key is a str"),
    (("v", "a leaf", F30), "the interval is a timing interval"),
    (("v", "leaf", 1.5), "duration_flicks is a whole number"),
    (("v", "leaf", True), "duration_flicks is a whole number"),
])
def test_only_types_and_shapes_are_refused_at_the_call(args, what):
    s = Scene(fps=30)
    iv = leaf(s, F30)
    key, interval, duration = args
    with pytest.raises(TypeError, match=rf"at scene\.py:7: {what}"):
        s.generated_clip(key, iv if interval == "leaf" else interval, duration_flicks=duration, site=SITE)
    assert s._generated == []


def test_the_members_rules_are_left_to_the_build():
    """A key outside the grammar, a duplicate, a non-positive duration and a leaf of another
    length all pass the call: the engine's validator is the one copy of those rules."""
    s = Scene(fps=30)
    iv = s.beat(T.Flicks(7))
    s.generated_clip("Not An Id", iv, duration_flicks=0)
    s.generated_clip("Not An Id", iv, duration_flicks=-5)
    assert len(s._generated) == 2


def test_a_scene_without_clips_writes_todays_bytes(monkeypatch):
    """A scene that never calls generated_clip is written by the emitter as it was before
    Composition.generated existed: its bytes equal those written with every GeneratedClip and
    Composition.generated builder call disabled (each made to raise, so that writing any of them,
    an empty vector included, fails here). The digest is not pinned: every later emitter change
    on trunk would move it. (Checked once across commits: the 1298 wires main's SDK tests write
    are byte-identical on this branch.)"""
    def scene():
        s = Scene(fps=30)
        narr = s.narration(AUDIO, size=1, duration_flicks=F30, key="voice", site=SITE)
        s.timeline = s.par(s.beat(1, site=SITE), narr, site=SITE)
        return s.to_wire()

    today = scene()

    def disabled(*_a, **_k):
        raise AssertionError("a scene without generated clips wrote a GeneratedClip builder call")

    for name in [n for n in vars(fb) if n.startswith("GeneratedClip")] + [
            "CompositionAddGenerated", "CompositionStartGeneratedVector"]:
        monkeypatch.setattr(fb, name, disabled)
    assert scene() == today


def test_the_bound_output_is_a_generated_video_blob():
    s = Scene(fps=30)
    iv = leaf(s, F30)
    with pytest.raises(ValueError, match="64-hex-digit SHA-256 digest"):
        s.generated_clip("v", iv, duration_flicks=F30, sha256="https://example.invalid/v.mp4", site=SITE)
    s.narration(AUDIO, size=1, duration_flicks=F30)
    with pytest.raises(ValueError, match="already named with role 'narration'"):
        s.generated_clip("v", iv, duration_flicks=F30, sha256=AUDIO, site=SITE)
    assert s._generated == [] and [b.role for b in s.blobs] == ["narration"]
    s.generated_clip("v", iv, duration_flicks=F30, sha256=VIDEO, size=9)
    with pytest.raises(ValueError, match="not narration"):  # and narration refuses it in turn
        s.narration(VIDEO, size=1, duration_flicks=F30)
    assert [b.role for b in s.blobs] == ["narration", "generated-video"]


def test_a_refused_picture_names_no_blob():
    s = Scene(fps=30)
    iv = leaf(s, F30)
    s.narration(AUDIO, size=1, duration_flicks=F30)
    with pytest.raises(ValueError, match="already named with role 'narration', not conditioning-frame"):
        s.generated_clip("v", iv, duration_flicks=F30, sha256=VIDEO, size=9, last=(AUDIO, 1), site=SITE)
    assert s._generated == [] and [b.role for b in s.blobs] == ["narration"]
    s.generated_clip("v", iv, duration_flicks=F30, sha256=VIDEO, interpolated=(FIRST, 3, MEDIA))
    assert [b.role for b in s.blobs] == ["narration", "generated-video", "interpolated-video"]


def test_a_failed_compile_takes_its_clips_back():
    s = Scene(fps=30)
    with pytest.raises(RuntimeError), s.compiling():
        iv = leaf(s, F30)
        s.generated_clip("v", iv, duration_flicks=F30, sha256=VIDEO)
        raise RuntimeError
    assert s._generated == [] and s.blobs == ()


def test_the_sentinel_of_no_picture_is_the_schemas():
    """A GeneratedClip written without its conditioning frames reads back the schema's default,
    which is the core's `_NONE`: the two cannot drift apart."""
    b = flatbuffers.Builder(64)
    fb.GeneratedClipStart(b)
    fb.GeneratedClipAddDuration(b, F30)
    b.Finish(fb.GeneratedClipEnd(b))
    clip = fb.GeneratedClip.GetRootAs(b.Output(), 0)
    assert (clip.Duration(), clip.File(), clip.First(), clip.Last()) == (F30, None, NONE, NONE)
    assert core_scene._NONE == NONE


def test_a_digest_named_again_without_a_size_keeps_the_known_size():
    s = Scene(fps=30)
    a, b, c = leaf(s, F30), leaf(s, F30), leaf(s, F30)
    s.generated_clip("v/1", a, duration_flicks=F30, sha256=VIDEO, size=4321)
    s.generated_clip("v/2", b, duration_flicks=F30, sha256=VIDEO)  # the same output, size unstated
    assert [x.size for x in s.blobs] == [4321]
    s.generated_clip("v/3", c, duration_flicks=F30, sha256=VIDEO, size=4321)  # the same size again
    with pytest.raises(ValueError, match=rf"at scene\.py:7: blob {VIDEO} is already named with size 4321, not 99"):
        s.generated_clip("v/4", c, duration_flicks=F30, sha256=VIDEO, size=99, site=SITE)
    assert len(s._generated) == 3 and [x.size for x in s.blobs] == [4321]
    t = Scene(fps=30)  # a size first stated by a later clip is taken
    d, e = leaf(t, F30), leaf(t, F30)
    t.generated_clip("v/1", d, duration_flicks=F30, sha256=VIDEO)
    t.generated_clip("v/2", e, duration_flicks=F30, sha256=VIDEO, size=77)
    assert [x.size for x in t.blobs] == [77]


def test_an_interval_of_another_scene_is_refused_at_the_call():
    s, other = Scene(fps=30), Scene(fps=30)
    with pytest.raises(ValueError, match=r"at scene\.py:7: the interval is not one of this scene's"):
        s.generated_clip("v", leaf(other, F30), duration_flicks=F30, sha256=VIDEO, site=SITE)
    assert s._generated == [] and s.blobs == ()


@pytest.mark.parametrize("kw,what", [
    ({"duration_flicks": 1 << 63}, "duration_flicks is a whole number of Flicks in int64"),
    ({"duration_flicks": -(1 << 63) - 1}, "duration_flicks is a whole number of Flicks in int64"),
    ({"size": -1}, "size is a whole number of bytes in uint64"),
    ({"size": 1 << 64}, "size is a whole number of bytes in uint64"),
])
def test_values_the_wire_cannot_hold_are_refused_at_the_call(kw, what):
    s = Scene(fps=30)
    iv = leaf(s, F30)
    args = {"duration_flicks": F30, "sha256": VIDEO, **kw}
    with pytest.raises(ValueError, match=rf"at scene\.py:7: {what}"):
        s.generated_clip("v", iv, site=SITE, **args)
    assert s._generated == [] and s.blobs == ()


@pytest.mark.parametrize("held", [-1, 1 << 64])
def test_an_inherited_size_the_wire_cannot_hold_is_refused_at_the_call(held):
    """`Scene.blob` takes any int as a size (that predates generated clips); a clip that names
    such a digest without a size of its own would inherit it, so the size it would write is
    checked before the blob's role changes or the clip is appended."""
    s = Scene(fps=30)
    iv = leaf(s, F30)
    s.blob(VIDEO, size=held)
    with pytest.raises(ValueError, match=rf"at scene\.py:7: size is a whole number of bytes in uint64, not {held}"):
        s.generated_clip("v", iv, duration_flicks=F30, sha256=VIDEO, site=SITE)
    assert s._generated == [] and [(b.size, b.role) for b in s.blobs] == [(held, "")]


def test_representable_durations_pass_to_the_engine():
    s = Scene(fps=30)
    iv = leaf(s, F30)
    for d in (0, -1, (1 << 63) - 1, -(1 << 63)):
        s.generated_clip(f"v/{d & 0xff}x{len(s._generated)}", iv, duration_flicks=d)
    s.timeline = iv
    _, _, clips = records(s)
    assert [c.Duration() for c in clips] == [0, -1, (1 << 63) - 1, -(1 << 63)]


def test_a_digest_with_a_trailing_newline_is_refused():
    s = Scene(fps=30)
    iv = leaf(s, F30)
    with pytest.raises(ValueError, match="64-hex-digit SHA-256 digest"):
        s.generated_clip("v", iv, duration_flicks=F30, sha256=VIDEO + "\n", site=SITE)
    assert s._generated == [] and s.blobs == ()


def _pld_ir() -> str | None:
    exe = os.environ.get("PALLADION_PLD_IR") or str(ROOT / "build" / "release" / "cpp" / "ir" / "pld-ir")
    return exe if os.path.exists(exe) else None


@pytest.mark.skipif(_pld_ir() is None, reason="no pld-ir built")
def test_pld_ir_builds_a_scene_with_a_bound_clip_and_an_unbound_one(tmp_path):
    s, _ = two_clips()
    wire, pkg = tmp_path / "s.wire", tmp_path / "s.pldn"
    s.write_wire(wire)
    p = subprocess.run([_pld_ir(), "build", str(wire), "-o", str(pkg)], capture_output=True, text=True)
    assert p.returncode == 0, p.stderr
    built = fb.ScenePackage.GetRootAs(read(pkg.read_bytes()).ir)
    comp = built.Composition()
    assert [comp.Generated(i).Key() for i in range(comp.GeneratedLength())] == [b"shots/intro", b"shots/outro"]
    assert comp.Generated(0).File().Blob() == 1 and comp.Generated(1).File() is None


@pytest.mark.skipif(_pld_ir() is None, reason="no pld-ir built")
def test_pld_ir_refuses_what_the_call_lets_through(tmp_path):
    s = Scene(fps=30)
    a, b = s.beat(T.Flicks(7)), leaf(s, F30)
    s.generated_clip("Not An Id", a, duration_flicks=F30)
    s.generated_clip("v", b, duration_flicks=F30)
    s.generated_clip("v", b, duration_flicks=0)
    s.timeline = s.seq(a, b)
    wire = tmp_path / "s.wire"
    s.write_wire(wire)
    p = subprocess.run([_pld_ir(), "build", str(wire), "-o", str(tmp_path / "s.pldn")], capture_output=True, text=True)
    assert p.returncode != 0
    diagnostics = [json.loads(line) for line in p.stderr.splitlines() if line.startswith("{")]
    assert {d["code"] for d in diagnostics} == {"PACKAGE_INVALID"}, p.stderr
    messages = " | ".join(d["message"] for d in diagnostics)
    for what in ('generated clip 0 "Not An Id": its key is not an asset id',
                 'generated clip 0 "Not An Id": its interval\'s min, preferred and max',
                 'generated clip 2 "v": its key is another generated clip\'s',
                 'generated clip 2 "v": its duration is not positive'):
        assert what in messages, messages
