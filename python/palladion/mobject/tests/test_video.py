"""`VideoMobject` and `VideoPaint` (C7): which second of the file is shown when, and what is said of what cannot be."""

import subprocess
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.animation.tests.golden import Evaluated
from palladion.core import Footage
from palladion.ir.diagnostics import DiagnosticError

HERE = Path(__file__).resolve().parent


def ffmpeg(*args):
    subprocess.run(["ffmpeg", "-v", "error", "-y", *map(str, args)], check=True)


@pytest.fixture(scope="module")
def files(tmp_path_factory):
    """Four seconds of 30 frames; and the same as a phone would have it."""
    d = tmp_path_factory.mktemp("videos")
    (d / "palladion.json").write_text('{"format": "palladion.project/1", "project": "p"}\n')
    ffmpeg("-f", "lavfi", "-i", "testsrc2=s=64x36:r=30:d=4", "-f", "lavfi", "-i", "sine=d=4", "-c:v", "mpeg4", "-c:a", "aac", d / "lake.mp4")
    ffmpeg("-f", "lavfi", "-i", "testsrc2=s=64x36:r=30:d=4,select='not(eq(mod(n\\,7)\\,3))'", "-fps_mode", "passthrough", "-vf",
           "setparams=colorspace=bt2020nc:color_primaries=bt2020:color_trc=arib-std-b67:range=tv,format=yuv422p10le", "-c:v", "prores_ks", d / "p.mov")
    ffmpeg("-display_rotation", "-90", "-i", d / "p.mov", "-c", "copy", d / "phone.mov")
    return d


@pytest.fixture(autouse=True)
def beside(files, monkeypatch, tmp_path):
    from palladion import files as kept
    monkeypatch.setattr(kept, "beside", lambda site: files / "scene.py")
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "blobs"))


@pytest.fixture
def seconds(pld_ir):
    """The second that a scene's only video stands at, at each instant asked for."""

    def read(scene, at):
        found, todo = [], [m.node for m in scene._timeline_handles() if m.node is not None] if scene._timeline is not None else []
        todo += [m.node for m in scene._handles] + [m.node for it in scene._timeline_items() for m in getattr(it, "mobjects", ())]
        while todo:
            n = todo.pop()
            found += [n] if isinstance(n, Footage) and n not in found else []
            todo += n.children
        for n in found:
            n.key = "shown"
        assert len(found) == 1
        film = Evaluated(pld_ir.exe, scene, pld_ir.tmp)
        return [film.prop("shown", "sample_time", round(t * 60))[0] for t in at]

    return read


def test_it_begins_when_it_comes_on_screen_and_stays_on_its_last_frame(files, seconds):
    s = P.Scene(fps=60)
    s.wait(1)
    lake = P.VideoMobject("lake.mp4", width=8)
    s.play(P.FadeIn(lake))
    s.wait(5)
    assert lake.duration == 4
    assert np.allclose(seconds(s, [0, 1, 1.5, 3, 4.9, 6.9]), [0, 0, .5, 2, 3.9, 4 - 1 / 30])


def test_a_trim_a_speed_a_delay_and_a_loop(files, seconds):
    def shown(at, **how):
        s = P.Scene(fps=60)
        lake = P.VideoMobject("lake.mp4", **how)
        s.add(lake)
        s.wait(8)
        return seconds(s, at)

    assert np.allclose(shown([0, 1, 7.9], trim=(2, 3.5)), [2, 3, 3.5 - 1 / 30])
    assert np.allclose(shown([0, 2, 7], trim=(1, None), speed=.5, delay=1), [1, 1.5, 4 - 1 / 30])
    assert np.allclose(shown([0, 1, 7], speed=-1), [4 - 1 / 30, 3, 0])
    assert np.allclose(shown([1, 4, 5.5], loop=True), [1, 0, 1.5], atol=1e-6)
    assert np.allclose(shown([1, 2, 3], loop=2), [2, 0, 2], atol=1e-6)
    assert np.allclose(shown([0, 1, 4], time=3), [3, 4 - 1 / 30, 4 - 1 / 30])


def test_its_speed_is_animated_without_a_jump(files, seconds):
    s = P.Scene(fps=60)
    lake = P.VideoMobject("lake.mp4")
    s.add(lake)
    s.wait(1)
    s.play(lake.animate(run_time=1, rate_func=P.linear).set(speed=0))
    s.wait(1)
    s.play(lake.animate(run_time=1, rate_func=P.smooth).set(speed=1))
    s.play(lake.animate(run_time=1, rate_func=P.linear).set(speed=-1))
    s.wait(1)
    got = seconds(s, np.arange(0, 6, .25))
    want = {0: 0, 4: 1, 6: 1.375, 8: 1.5, 12: 1.5, 16: 2, 18: 2.25, 20: 2, 22: 1.5}
    assert np.allclose([got[k] for k in want], list(want.values()), atol=1e-4)
    assert np.abs(np.diff(got)).max() < .27


def test_one_that_turns_round_at_its_end_leaves_it_at_once(files, seconds):
    s = P.Scene(fps=60)
    lake = P.VideoMobject("lake.mp4", trim=(0, 2))
    s.add(lake)
    s.wait(3)
    s.play(lake.animate(run_time=2, rate_func=P.linear).set(speed=-1))
    s.wait(1)
    assert np.allclose(seconds(s, [2.5, 4, 5, 5.5]), [2 - 1 / 30, 2 - 1 / 30, 1.5, 1.0], atol=1e-4)


def test_it_goes_to_a_second_and_plays_on_from_there_or_follows_a_value(files, seconds):
    s = P.Scene(fps=60)
    lake = P.VideoMobject("lake.mp4")
    s.add(lake)
    s.wait(1)
    s.play(lake.animate(run_time=1, rate_func=P.linear).set(time=3))
    s.wait(.5)
    s.play(lake.animate(run_time=0).set(time=.5))
    s.wait(1)
    assert np.allclose(seconds(s, [1, 1.5, 2, 2.25, 2.75, 3.25]), [1, 2, 3, 3.25, .75, 1.25], atol=1e-6)
    s, x = P.Scene(fps=60), P.ValueTracker(0)
    s.add(P.VideoMobject("lake.mp4", time=1 + X.time() / 2))
    s.wait(3)
    assert np.allclose(seconds(s, [0, 1]), [1, 1.5])
    with pytest.raises(ValueError, match="goes with no speed"):
        P.VideoMobject("lake.mp4", time=x.value, speed=2)


@pytest.mark.parametrize("declared", [False, True])
def test_its_end_is_a_point_of_the_timeline(files, pld_ir, declared):
    s = P.Scene(fps=60)
    lake = P.VideoMobject("lake.mp4", trim=(1, 3))
    if declared:
        s.timeline = P.Parallel(P.Sequential(P.Wait(1), P.FadeIn(lake)), P.FadeOut(lake, key="out").at(lake.end - 1))
    else:
        s.wait(1)
        s.play(P.FadeIn(lake), P.FadeOut(lake, key="out").at(lake.end - 1))
    film = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert film.spans["out"] == (120, 180)


def test_what_cannot_be_is_refused(files, seconds):
    for how, says in (({"trim": (3, 2)}, "holds nothing"), ({"trim": (0, 9)}, "has 4 seconds"), ({"delay": -1}, "trim="), ({"loop": 0}, "more than 0"),
                      ({"width": 1, "height": 1}, "not both"), ({"gain": 90}, "decibels")):
        with pytest.raises(ValueError, match=says):
            P.VideoMobject("lake.mp4", **how)
    with pytest.raises(FileNotFoundError, match="none.mp4"):
        P.VideoMobject("none.mp4")
    with pytest.raises(ValueError, match="not a video"):
        P.VideoMobject("palladion.json")
    with pytest.raises(ValueError, match="time="):
        P.VideoMobject("lake.mp4", speed=P.ValueTracker(1).value)
    with pytest.raises(ValueError, match="no end"):
        P.VideoMobject("lake.mp4", loop=True).duration
    s = P.Scene(fps=60)
    lake = P.VideoMobject("lake.mp4")
    s.play(P.FadeIn(lake), P.FadeOut(lake).at(lake.end))
    s.play(lake.animate.set(speed=0))
    with pytest.raises(DiagnosticError, match=".end is asked for"):
        s.to_wire()


def test_a_phones_file_is_read_as_it_is(files, seconds):
    phone = P.VideoMobject("phone.mov", height=4)
    m = phone.playing.file.media
    assert (m.turned, m.uneven, m.rate, m.frames, m.width, m.height) == (1, True, 30, 120, 64, 36)
    assert (m.primaries, m.transfer, m.matrix) == (9, 18, 9) and not m.sound
    assert np.isclose(phone.width, 4 * 36 / 64) and np.isclose(phone.duration, 4)


def test_a_paint_has_the_clock_of_what_wears_it(files, seconds):
    s = P.Scene(fps=60)
    s.wait(1)
    s.play(P.FadeIn(P.Circle(1, fill_color=P.VideoPaint("lake.mp4", speed=2), fill_opacity=1)))
    s.wait(1)
    assert np.allclose(seconds(s, [1, 1.5, 2]), [0, 1, 2])
    s = P.Scene(fps=60)
    s.wait(1)
    s.play(P.FadeIn(P.Box(4, .1, 2.2, color=P.VideoPaint("lake.mp4"))))
    assert np.allclose(seconds(s, [1, 1.5]), [0, .5])
    with pytest.raises(DiagnosticError, match="nothing else of it yet"):
        P.Sphere(roughness=P.VideoPaint("lake.mp4"))
    with pytest.raises(ValueError, match="own colours"):
        P.VideoPaint("lake.mp4", color=P.RED)


def test_a_copy_plays_by_itself(files, seconds):
    s = P.Scene(fps=60)
    lake = P.VideoMobject("lake.mp4", width=4)
    twin = lake.copy()
    assert twin.trackers[0] is not lake.trackers[0] and twin.playing is lake.playing
    s.add(twin)
    s.play(twin.animate(run_time=0).set(speed=0))
    s.wait(1)
    assert np.allclose(seconds(s, [0, .9]), [0, 0])
