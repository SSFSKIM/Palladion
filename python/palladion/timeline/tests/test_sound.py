"""`Scene.add_sound` (C7): what the package holds of each sound, and that it changes nothing else."""

from __future__ import annotations

from fractions import Fraction
from pathlib import Path

import pytest

import palladion as P
from palladion.core import timing as T
from palladion.ir import schema_fb as fb
from palladion.ir.container import read
from palladion.ir.diagnostics import DiagnosticError
from palladion.narration.tests.test_narration import FIXTURE, REQUEST, SPEC, fake_store
from palladion_materializer.blobstore.local import BlobStore

S = T.FLICKS_PER_SECOND


@pytest.fixture
def scene(tmp_path: Path):
    (tmp_path / "palladion.json").write_text('{"format": "palladion.project/1", "project": "sounds"}')
    for name in ("pop", "ding"):
        (tmp_path / f"{name}.wav").write_text(name)

    def make() -> P.Scene:
        s = P.Scene(fps=30)
        s._dir, s.lock_dir, s.blob_store = tmp_path, tmp_path / "scene.lock", BlobStore(tmp_path / "blobs")
        return s
    return make


def package(s, **how):
    return fb.ScenePackage.GetRootAs(read(s.to_wire(**how)).ir)


def sounds(s) -> list[tuple]:
    """(name, whether on the scene's own interval, at its end, seconds to its event, from there to its start, dB)"""
    comp = package(s).Composition()
    return [(c.Name().decode(), c.Interval() == comp.Timing().Root(), c.AtEnd(), Fraction(c.Offset(), S), Fraction(c.Delay(), S), c.GainDb())
            for c in map(comp.Sounds, range(comp.SoundsLength()))]


def test_a_sound_is_at_the_scripts_point_or_at_the_one_named(scene) -> None:
    s = scene()
    grow = P.Create(P.Circle())
    s.add_sound("pop.wav")
    s.play(grow)
    s.add_sound("pop.wav", -.125, gain=-6)
    s.wait(1)
    s.add_sound("ding.wav", at=grow)
    s.add_sound("ding.wav", .5, at=grow.end - .25)
    s.add_sound("ding.wav", at=1.001)
    assert sounds(s) == [("pop.wav", True, False, 0, 0, 0), ("pop.wav", False, True, 0, Fraction(-1, 8), -6),
                         ("ding.wav", False, False, 0, 0, 0), ("ding.wav", False, True, Fraction(-1, 4), Fraction(1, 2), 0),
                         ("ding.wav", True, False, Fraction(T.to_flicks(1.001), S), 0, 0)]
    pkg = package(s)
    comp = pkg.Composition()
    assert comp.Sounds(1).Interval() == comp.Sounds(2).Interval() == comp.Sounds(3).Interval()  # it goes where `grow` goes
    assert [pkg.Blobs(i).Role() for i in range(pkg.BlobsLength())] == [b"sound"] * 2
    assert all(s.blob_store.has("sha256:" + b.hex()) for b in (bytes(pkg.Blobs(i).Digest().Bytes()) for i in range(2)))


def test_a_sound_on_a_word_is_at_its_sample(scene, tmp_path) -> None:
    s = scene()
    s.blob_store, s.lock_dir = fake_store(tmp_path / "voice"), FIXTURE / "riemann.lock"
    voice = s.narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)
    s.play(voice)
    s.add_sound("pop.wav", -.1, at=voice.cue("curve") + .5)
    comp = package(s).Composition()
    assert comp.Sounds(0).Interval() == comp.Narrations(0).Interval() and not comp.Sounds(0).AtEnd()
    assert comp.Sounds(0).Offset() == voice.cue("curve").offset + T.to_flicks(.5)
    assert comp.Sounds(0).Delay() == T.to_flicks(-.1)


def test_a_sound_goes_on_until_and_round(scene) -> None:
    s = scene()
    grow = P.Create(P.Circle())
    s.play(grow)
    s.add_sound("pop.wav", at=grow.start, until=grow.end - .25, loop=.5, fade_in=1, fade_out=.125)
    s.add_sound("pop.wav", at=0, until=2, loop=True)
    s.add_sound("pop.wav", at=0, loop=True)
    s.wait(2)
    comp = package(s).Composition()
    one, two, three = map(comp.Sounds, range(3))
    assert (one.Until().Interval(), one.Until().AtEnd(), one.Until().Offset()) == (one.Interval(), True, -T.to_flicks(.25))
    assert (one.Loops(), one.Overlap(), one.FadeIn(), one.FadeOut()) == (True, T.to_flicks(.5), S, T.to_flicks(.125))
    assert (two.Until().Interval(), two.Until().AtEnd(), two.Until().Offset()) == (comp.Timing().Root(), False, 2 * S)
    assert (two.Loops(), two.Overlap()) == (True, 0) and three.Loops() and three.Until() is None
    assert all(c.GainOf() == 0xFFFFFFFF for c in (one, two, three))


def test_a_sound_follows_a_value(scene) -> None:
    s = scene()
    door = P.ValueTracker(0)
    s.add_sound("pop.wav", at=0, gain=-40 + 40 * door.value)
    s.add_sound("ding.wav", at=0, gain=door)
    s.play(door.animate.set_value(1))
    comp = package(s).Composition()
    of = [comp.Sounds(k).GainOf() for k in range(2)]
    assert len(set(of)) == 2 and all(comp.Nodes(n).KindType() == fb.NodeKind.Tracker for n in of)
    assert [comp.Sounds(k).GainDb() for k in range(2)] == [0, 0]
    # A frame of it alone has no sound, and nothing for one.
    alone = fb.ScenePackage.GetRootAs(read(s.to_wire(at=Fraction(1, 2))).ir).Composition()
    assert alone.SoundsLength() == 0 and alone.NodesLength() < comp.NodesLength()


def test_what_makes_way_for_speech(scene) -> None:
    s = scene()
    s.play(P.Create(P.Circle()))
    for how in ({}, {"under_speech": True}, {"under_speech": 18}, {"under_speech": 0}, {"speech": True}):
        s.add_sound("pop.wav", at=0, **how)
    comp = package(s).Composition()
    assert [(comp.Sounds(k).UnderSpeech(), comp.Sounds(k).Speech()) for k in range(5)] == [
        (-1, False), (12, False), (18, False), (0, False), (-1, True)]
    for how in ({"under_speech": 61}, {"under_speech": "18"}, {"speech": True, "under_speech": True}, {"speech": "yes"}):
        with pytest.raises(ValueError, match="under_speech"):
            s.add_sound("pop.wav", at=0, **how)


def test_a_sound_changes_nothing_else(scene) -> None:
    def wire(with_sound: bool, **how):
        s = scene()
        s.play(P.Create(P.Circle(key="ring")))
        if with_sound:
            s.add_sound("pop.wav", at=0)
        s.wait(1)
        return s.to_wire(**how)

    def table(data: bytes) -> list[tuple]:
        t = fb.ScenePackage.GetRootAs(read(data).ir).Composition().Timing()
        return [(v.Min(), v.Preferred(), v.Max()) for v in map(t.Intervals, range(t.IntervalsLength()))]

    assert table(wire(True)) == table(wire(False))
    assert wire(True, at=Fraction(1, 2)) == wire(False, at=Fraction(1, 2))


def test_what_a_sound_cannot_be(scene, tmp_path) -> None:
    def said(add, error=ValueError, play=True) -> str:
        s = scene()
        with pytest.raises(error) as e:
            if play:
                s.play(P.Create(P.Circle()))
            add(s)
            s.to_wire()
        return str(e.value)

    here = f"{__file__}:"
    assert "gain is a number of decibels" in said(lambda s: s.add_sound("pop.wav", gain=float("nan")))
    assert "time_offset" in said(lambda s: s.add_sound("pop.wav", "1"), TypeError)
    assert "add_sound('pop.wav', until=)" in said(lambda s: s.add_sound("pop.wav", until=P.Wait(1)), TypeError)
    assert "loop is True, or how many seconds" in said(lambda s: s.add_sound("pop.wav", loop=-.5))
    assert "add_sound('pop.wav'): fade_out" in said(lambda s: s.add_sound("pop.wav", fade_out=-1))
    assert "a sound file's path" in said(lambda s: s.add_sound(3), TypeError)
    missing = said(lambda s: s.add_sound("none.wav"), FileNotFoundError)
    assert here in missing and "none.wav" in missing
    outside = tmp_path.parent / "outside.wav"
    outside.write_text("x")
    away = said(lambda s: s.add_sound(outside), DiagnosticError)
    assert here in away and "palladion-materializer import" in away
    unplayed = said(lambda s: s.add_sound("pop.wav", at=P.Create(P.Square())))
    assert here in unplayed and "not in this scene's timeline" in unplayed
    assert "plays nothing" in said(lambda s: s.add_sound("pop.wav"), play=False)

    def declared(s) -> None:
        s.add_sound("pop.wav")
        s.timeline = P.Create(P.Circle())
    assert "no current point" in said(declared, play=False)
