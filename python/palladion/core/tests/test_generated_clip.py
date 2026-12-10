"""A generated video clip from the core scene (C3 AD12; package.fbs GeneratedClip): one record per
`Scene.generated_clip` call, in call order, on the caller's leaf; the bound output's blob resolved
to its index at write; only types and shapes refused at the call; a scene without clips written as
before; and pld-ir building a scene with a bound clip and an unbound one, and refusing the member's
rules, which only the engine checks."""

from __future__ import annotations

import json
import os
import subprocess
from pathlib import Path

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
UNBOUND = 0xFFFFFFFF
SITE = ("scene.py", 7)


def leaf(s: Scene, duration_flicks: int, label: str = "") -> T.Interval:
    """What V3's layer declares: a leaf fixed at the duration rounded up to the grid."""
    f = s.frame
    return s.beat(T.Flicks(-(-duration_flicks // f) * f), label=label)


def two_clips() -> tuple[Scene, int]:
    s = Scene(fps=30)
    narr = s.narration(AUDIO, size=10, duration_flicks=30 * F30, key="voice")
    five = 5 * T.FLICKS_PER_SECOND
    a, b = leaf(s, five, "a"), leaf(s, five + 1, "b")
    s.generated_clip("shots/intro", a, duration_flicks=five, sha256=VIDEO, size=4321)
    s.generated_clip("shots/outro", b, duration_flicks=five + 1)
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
    assert [b.Role() for b in blobs] == [b"narration", b"generated-video"]
    assert blobs[1].Size() == 4321
    assert (bound.Key(), bound.Duration(), bound.Blob()) == (b"shots/intro", five, 1)
    assert (unbound.Key(), unbound.Duration(), unbound.Blob()) == (b"shots/outro", five + 1, UNBOUND)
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


def test_a_scene_without_clips_writes_todays_bytes():
    """No call, no field: Composition's vtable ends at layout_poses (id 9), so the wire is the
    bytes it was before Composition.generated existed (the builder trims absent trailing slots)."""
    s = Scene(fps=30)
    s.timeline = s.par(s.beat(1), s.narration(AUDIO, size=1, duration_flicks=F30))
    _, comp, _ = records(s)
    tab = comp._tab
    vtable = tab.Pos - tab.Get(N.SOffsetTFlags, tab.Pos)
    vt_bytes = tab.Get(N.VOffsetTFlags, vtable)
    assert vt_bytes <= 4 + 2 * 10, vt_bytes  # slots for ids 0..9 at most
    s2 = Scene(fps=30)
    iv = leaf(s2, F30)
    s2.generated_clip("v", iv, duration_flicks=F30)
    s2.timeline = iv
    _, comp2, _ = records(s2)
    t2 = comp2._tab
    assert t2.Get(N.VOffsetTFlags,
                  t2.Pos - t2.Get(N.SOffsetTFlags, t2.Pos)) == 4 + 2 * 11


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


def test_a_failed_compile_takes_its_clips_back():
    s = Scene(fps=30)
    with pytest.raises(RuntimeError), s.compiling():
        iv = leaf(s, F30)
        s.generated_clip("v", iv, duration_flicks=F30, sha256=VIDEO)
        raise RuntimeError
    assert s._generated == [] and s.blobs == ()


def test_the_unbound_sentinel_is_the_schemas():
    s = Scene(fps=30)
    iv = leaf(s, F30)
    s.generated_clip("v", iv, duration_flicks=F30)
    s.timeline = iv
    _, _, [clip] = records(s)
    assert clip.Blob() == core_scene._UNBOUND == UNBOUND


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
    assert [comp.Generated(i).Blob() for i in range(2)] == [1, UNBOUND]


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
