"""`VideoMobject` and `VideoPaint` (C7): which second of the file is shown when, and what is said of what cannot be."""

import subprocess
import warnings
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


def test_the_picture_bent_as_one_reads_the_movies_own_clock(files):
    from palladion.core.tests.test_paints import kind_of, nodes_of
    from palladion.ir import schema_fb as fb

    lake = P.VideoMobject("lake.mp4", width=3, sound=False)
    s = P.Scene(fps=20)
    s.add(lake)
    s.wait(.5)
    s.play(P.Transform(lake, P.Circle(fill_opacity=1), as_one=True))
    nodes = nodes_of(s)
    clocks = [kind_of(n, fb.ImagePaint).Footage() for n in nodes if n.KindType() == fb.NodeKind.ImagePaint]
    movies = [n for n in clocks if n != 0xffffffff]
    assert len(movies) == 2 and len(set(movies)) == 1
    assert any(n.KindType() == fb.NodeKind.SoftPicture for n in nodes)


def test_a_target_movie_counts_from_the_change_not_the_host(files, pld_ir):
    s = P.Scene(fps=20)
    s.add(a := P.Circle(fill_opacity=1))
    s.wait(5)
    lake = P.VideoMobject("lake.mp4", width=3, sound=False)
    lake.set(speed=.5)
    s.play(P.Transform(a, lake, as_one=True), run_time=1)
    s.wait(1)
    film = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    movie, = [str(n["id"]) for n in film.nodes if n["kind"]["type"] == "Footage"]
    for frame, second in [(100, 0), (114, .35), (130, .75)]:
        assert float.fromhex(film.frames[frame][movie]["properties"]["sample_time"][0]) == pytest.approx(second)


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
    s = P.Scene(fps=60)
    s.add(P.Group(lake := P.VideoMobject("lake.mp4", trim=(1, 3))))  # there from the start
    s.play(P.Wait(1), P.FadeOut(lake, key="out").at(lake.end - 1))
    assert Evaluated(pld_ir.exe, s, pld_ir.tmp).spans["out"] == (60, 120)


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


def test_it_waits_where_it_begins_and_begins_where_it_was_told_to(files, seconds):
    def shown(at, before=lambda lake, s: None, **how):
        s = P.Scene(fps=60)
        lake = P.VideoMobject("lake.mp4", **how)
        before(lake, s)
        s.add(lake)
        s.wait(8)
        return seconds(s, at)

    assert np.allclose(shown([0, .5, 1, 2], loop=True, delay=1), [0, 0, 0, 1], atol=1e-6)
    assert np.allclose(shown([0, .5, 1, 2], time=2, delay=1), [2, 2, 2, 3])
    assert np.allclose(shown([0, 1], lambda lake, s: lake.set(time=2)), [2, 3])
    assert np.allclose(shown([1, 2], lambda lake, s: (s.wait(1), lake.set(time=2))), [2, 3])
    s = P.Scene(fps=60)  # told while it waits
    lake = P.VideoMobject("lake.mp4", delay=2)
    s.add(lake)
    s.wait(1)
    s.play(lake.animate(run_time=2, rate_func=P.linear).set(time=2))
    s.wait(1)
    assert np.allclose(seconds(s, [.5, 1.5, 2.5, 3, 3.5]), [0, .5, 1.5, 2, 2.5])


def test_a_loop_goes_to_a_second_from_where_it_is_in_its_round(files, seconds):
    s = P.Scene(fps=60)
    lake = P.VideoMobject("lake.mp4", loop=True)
    s.add(lake)
    s.wait(10)
    s.play(lake.animate(run_time=1, rate_func=P.linear).set(time=3))
    s.wait(1)
    assert np.allclose(seconds(s, [9.5, 10, 10.5, 11, 11.5]), [1.5, 2, 2.5, 3, 3.5], atol=1e-6)


def test_a_speed_that_changes_while_it_goes_to_a_second_counts_from_there(files, seconds):
    s = P.Scene(fps=60)
    lake = P.VideoMobject("lake.mp4")
    s.add(lake)
    s.play(lake.animate(run_time=2, rate_func=P.linear).set(time=3), lake.animate(run_time=1).set(speed=0))
    s.wait(1)
    assert np.allclose(seconds(s, [0, .5, 1, 1.5, 2, 2.5]), [0, .75, 1.5, 2.25, 3, 3])


def test_what_cannot_be_with_a_value_or_an_end_is_refused(files):
    x = P.ValueTracker(1)
    for how, before in (({"time": x.get_value()}, None), ({}, x.get_value())):
        s = P.Scene(fps=60)
        lake = P.VideoMobject("lake.mp4", **how)
        if before is not None:
            lake.set(time=before)
        s.add(lake)
        s.play(lake.animate.set(time=3))
        with pytest.raises(DiagnosticError, match="since an earlier line"):
            s.to_wire()
    s = P.Scene(fps=60)
    lake = P.VideoMobject("lake.mp4")
    lake.set(speed=2)
    s.play(P.FadeIn(lake), P.FadeOut(lake).at(lake.end - 1))
    with pytest.raises(DiagnosticError, match="counts as it was made"):
        s.to_wire()


def test_the_daemon_is_handed_the_file_that_a_scene_shows(files):
    from palladion import files as kept

    s = P.Scene(fps=60)
    lake = P.VideoMobject("lake.mp4")
    P.VideoMobject("phone.mov")
    s.add(lake)
    s.wait(1)
    assert kept.named_in(s.to_wire()) == [lake.playing.file.digest]


def test_a_phones_file_is_read_as_it_is(files, seconds):
    phone = P.VideoMobject("phone.mov", height=4)
    m = phone.playing.file.media
    assert (m.turned, m.uneven, m.rate, m.frames, m.width, m.height) == (1, True, 30, 120, 64, 36)
    assert (m.primaries, m.transfer, m.matrix) == (9, 18, 9) and not m.sound
    assert np.isclose(phone.width, 4 * 36 / 64) and np.isclose(phone.duration, 4)


def heard(s):
    """(seconds at which it starts, how many it lasts, the second of the file there, levels as (seconds, level), dB) of each stretch."""
    from palladion.ir import schema_fb as fb
    from palladion.ir.container import read

    comp = fb.ScenePackage.GetRootAs(read(s.to_wire()).ir).Composition()
    own = [comp.Sounds(k) for k in range(comp.SoundsLength())]
    assert all(c.WithPicture() and c.Interval() == comp.Timing().Root() for c in own)
    at = lambda flicks: round(flicks / 705_600_000, 4)  # noqa: E731
    return [(at(c.Offset() + c.Delay()), at(c.Duration()), at(c.From()),
             [(at(c.Levels(i).At()), round(c.Levels(i).Level(), 3)) for i in range(c.LevelsLength())], c.GainDb()) for c in own]


def test_its_sound_goes_with_it_and_follows_what_is_seen(files):
    s = P.Scene(fps=60)
    s.wait(1)
    lake = P.VideoMobject("lake.mp4", trim=(1, None), gain=-6)
    s.play(P.FadeIn(lake), rate_func=P.linear)
    s.wait(.5)
    s.play(P.FadeOut(lake), rate_func=P.linear)
    s.wait(1)
    [(start, lasts, second, levels, gain)] = heard(s)
    assert (start, lasts, second, gain) == (1, 3, 1, -6)
    assert levels[:3] == [(0, 0), (1, 1), (1.5, 1)] and levels[3][0] == 2.5 and levels[3][1] == 0 and levels[-1] == (3, 0)

    s = P.Scene(fps=60)
    lake = P.VideoMobject("lake.mp4")
    s.add(lake)
    s.wait(1)
    s.remove(lake)
    s.wait(1)
    s.add(lake)
    s.wait(1)
    [(start, lasts, second, levels, _)] = heard(s)
    assert (start, lasts, second) == (0, 3, 0) and levels == [(0, 1), (1, 1), (1.005, 0), (2, 0), (2.005, 1), (3, 1)]


def test_who_speaks_in_it_is_speech_and_a_street_goes_under_it(files):
    from palladion.ir import schema_fb as fb
    from palladion.ir.container import read

    def said(**how):
        s = P.Scene(fps=60)
        s.add(P.VideoMobject("lake.mp4", **how))
        s.wait(1)
        comp = fb.ScenePackage.GetRootAs(read(s.to_wire()).ir).Composition()
        [c] = [comp.Sounds(k) for k in range(comp.SoundsLength())]
        return c.Speech(), c.UnderSpeech()

    assert said() == (False, -1)
    assert said(speech=True) == (True, -1)
    assert said(under_speech=True) == (False, 12) and said(under_speech=0) == (False, 0)
    with pytest.raises(ValueError, match="what is speech doesn't stay under it"):
        P.VideoMobject("lake.mp4", speech=True, under_speech=6)
    with pytest.raises(ValueError, match="from 0 to 60"):
        P.VideoMobject("lake.mp4", under_speech=90)


def test_what_is_not_seen_of_it_is_not_heard(files):
    def of(place):
        s = P.Scene(fps=60)
        place(s, P.VideoMobject("lake.mp4", speech=True))
        s.wait(2)
        return heard(s)

    def hidden(s, lake):
        lake.visible = False
        s.add(lake)

    def within(s, lake):
        group = P.Group(lake)
        group.visible = False
        s.add(group)

    def till_one(s, lake):
        s.add(lake)
        s.wait(1)
        lake.visible = False

    def as_told(s, lake):
        x = P.ValueTracker(0)
        lake.visible = x.value > .5
        s.add(lake)
        s.play(x.animate.set_value(1), rate_func=P.linear)

    assert of(hidden) == [] and of(within) == []
    [(_, _, _, levels, _)] = of(as_told)
    assert levels[0] == (0, 0) and all(v == (at > .5) for at, v in levels if abs(at - .5) > .11) and levels[-1][1] == 1
    [(start, _, _, levels, _)] = of(till_one)
    assert start == 0 and levels[0] == (0, 1) and levels[-1][1] == 0 and all(v == (at <= 1) for at, v in levels)
    assert len(of(lambda s, lake: s.add(P.Layer(lake, clip=P.Circle())))) == 1
    assert of(lambda s, lake: s.add(P.Layer(P.Square(), clip=lake))) == []


def test_a_group_moves_with_a_video_and_a_part_that_was_drawn_anew(files):
    s = P.Scene(fps=60)
    lake, dot = P.VideoMobject("lake.mp4", width=2, speech=True), P.Square(1)
    group = P.Group(lake, dot)
    s.add(group)
    s.play(P.Transform(dot, P.Circle(1)))
    s.play(group.animate.shift(P.RIGHT))
    assert len(heard(s)) == 1


def test_a_loop_is_heard_in_each_round_and_a_group_fades_it(files):
    s = P.Scene(fps=60)
    lake = P.VideoMobject("lake.mp4", trim=(1, 3), loop=True, delay=.5)
    s.add(P.Group(lake).set_opacity(.5))
    s.wait(5)
    got = heard(s)
    assert [g[:3] for g in got] == [(.5, 2, 1), (2.5, 2, 1), (4.5, .5, 1)]
    assert all(level == .5 for g in got for _, level in g[3])


def test_no_sound_is_said_where_it_is_not_at_its_own_speed(files):
    def of(sounds=0, **how):
        s = P.Scene(fps=60)
        s.add(P.VideoMobject("lake.mp4", **how))
        s.wait(2)
        assert len(heard(s)) == sounds

    with pytest.warns(UserWarning, match="lake.mp4.*plays at 0.5 times its speed.*sound=False") as got:
        of(speed=.5)
    assert got[0].filename == __file__
    with pytest.warns(UserWarning, match="shows the second that a value says"):
        of(time=2 * X.time())
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        of(speed=.5, sound=False)
        of(speed=0)
        of(1, loop=4)
        of(1, trim=(1.1, 3.3), loop=2.2)
        of(1)
        s = P.Scene(fps=60)
        lake = P.VideoMobject("lake.mp4")
        s.add(lake)
        s.wait(1)
        s.play(lake.animate.set(speed=0))
        s.wait(1)
        s.play(lake.animate.set(speed=1))
        s.wait(1)
        [(start, lasts, second, _, _), (again, on, then, _, _)] = heard(s)
        assert (start, lasts, second) == (0, 1, 0) and (again, on) == (4, 1) and np.isclose(then, 2, atol=1e-3)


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
    with pytest.raises(ValueError, match="painted whole so far"):
        P.VideoPaint("lake.mp4", crop=(0, 0, 4, 4))


def test_in_a_layer_with_time_of_its_own_it_goes_by_that(files, seconds):
    def layer(**words):
        s = P.Scene(fps=60)
        s.wait(1)
        lake = P.VideoMobject("lake.mp4", width=4)
        s.add(P.Layer(lake, **words))
        s.wait(3)
        return s

    assert np.allclose(seconds(layer(speed=.5), [1, 2, 3]), [0, .5, 1])
    assert np.allclose(seconds(layer(loop=.5), [1, 1.2, 1.5, 1.7]), [0, .2, 0, .2], atol=1e-6)  # a round shows the file's start
    assert np.allclose(seconds(layer(frames_held=6), [1, 1.05, 1.1]), [0, 0, .1])
    assert np.allclose(seconds(layer(delay=.4), [1, 1.4, 2]), [0, 0, .6])
    assert np.allclose(seconds(layer(speed=2, delay=.5), [1, 1.5, 2]), [0, 0, 1])
    assert np.allclose(seconds(layer(time=lambda t: 3 * X.sin(t / 3)), [1, 2]), [0, 3 * (np.sin(2 / 3) - np.sin(1 / 3))], atol=1e-6)
    s = P.Scene(fps=60)
    lake = P.VideoMobject("lake.mp4", width=4)
    s.add(held := P.Layer(lake))
    s.wait(2)
    held.set(speed=-1)  # what a later line says changes nothing before it
    s.wait(1)
    assert np.allclose(seconds(s, [0, 1, 2.5]), [0, 1, 1.5])
    with pytest.warns(UserWarning, match="time of its own"):
        assert not heard(layer(speed=2))
    with pytest.raises(DiagnosticError, match="keeps time of its own"):
        s = P.Scene(fps=60)
        s.add(P.Layer(lake := P.VideoMobject("lake.mp4"), speed=.5))
        s.play(P.Wait(1), P.FadeOut(P.Square()).at(lake.end - 1))
        s.to_wire()


def test_a_spring_that_only_its_time_reads_is_stepped(files, seconds):
    x = P.ValueTracker(0)
    s = P.Scene(fps=60)
    s.add(P.VideoMobject("lake.mp4", time=P.Spring(1, .3).follow(x.value)))
    s.play(x.animate(run_time=.1).set_value(2))
    s.wait(1)
    got = seconds(s, [0, .1, .3, 1])
    assert got[0] == 0 and got[1] < 1 and got[1] < got[2]  # it lags behind


def test_a_layers_mask_is_at_the_scenes_time(files, seconds):
    s = P.Scene(fps=60)
    s.wait(1)
    s.add(P.Layer(P.Square(), mask=P.VideoMobject("lake.mp4", width=4), mask_by="luminance", speed=.5))
    s.wait(1)
    assert np.allclose(seconds(s, [1, 1.5]), [0, .5])


def test_a_copy_plays_by_itself(files, seconds):
    s = P.Scene(fps=60)
    lake = P.VideoMobject("lake.mp4", width=4)
    twin = lake.copy()
    assert twin.trackers[0] is not lake.trackers[0] and twin.playing is lake.playing
    s.add(twin)
    s.play(twin.animate(run_time=0).set(speed=0))
    s.wait(1)
    assert np.allclose(seconds(s, [0, .9]), [0, 0])


@pytest.mark.parametrize("bought", [False, True])
def test_a_clip_of_scene_video_stands_where_it_is_put_bought_or_not(tmp_path, pld_ir, bought):
    from palladion.generation.tests.test_generation import _bind, _request
    from palladion.ir import schema_fb as fb
    from palladion.ir.container import read
    from palladion_materializer.blobstore.local import BlobStore

    s = P.Scene(fps=30)
    s.lock_dir, s.blob_store = tmp_path / "scene.lock", BlobStore(tmp_path / "blobs")
    if bought:
        _bind(s, s.blob_store, _request("video", "gen/lake", "draft", prompt="a lake", duration_s=5), tier="draft", rendition={"resolution": "480p"})
    shot = s.video("gen/lake", "a lake", duration_s=5)
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        lake = P.VideoMobject(shot, width=4, trim=(1, None))
        s._check_requests()  # it is bought for something
    s.add(lake, P.Dot(key="dot").move_to([lake.time, 0, 0]))
    s.wait(lake.duration)
    s.play(P.FadeIn(P.Circle(fill_color=P.VideoPaint(shot), fill_opacity=1)))
    assert np.isclose(lake.width, 4) and np.isclose(lake.height, 4 * shot.size[1] / shot.size[0]) and lake.duration == 4
    film = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert np.allclose([film.prop("dot", "translation", round(30 * t))[0] for t in (0, 1.5, 4.9)], [1, 2.5, 5 - 1 / 30], atol=.02)
    comp = fb.ScenePackage.GetRootAs(read(s.to_wire()).ir).Composition()
    assert comp.GeneratedIsNone()  # it fills no frame
    kinds = [comp.Nodes(k).KindType() for k in range(comp.NodesLength())]
    assert kinds.count(fb.NodeKind.Footage) == (2 if bought else 0)


def test_its_end_is_as_long_after_its_beginning_as_it_plays_and_two_ends_have_no_time_between_them(files):
    one, two = P.VideoMobject("lake.mp4"), P.VideoMobject("lake.mp4", speed=2)
    assert float(one.end.later) == pytest.approx(one.duration) and float((one.end - 1).later) == pytest.approx(one.duration - 1)
    assert float(two.end.later) == pytest.approx(two.duration) and two.duration < one.duration
    with pytest.raises(TypeError, match="between two points"):
        one.end - two.end


def test_a_cut_out_has_its_alpha_from_its_own_file(files):
    """Whatever holds it: beside its colours (ProRes 4444), in red, green and blue (PNG), in a second layer (HEVC) or a second stream (WebM)."""
    from palladion.ir import schema_fb as fb
    from palladion.ir.container import read

    ffmpeg("-f", "lavfi", "-i", "color=red@.5:s=64x36:r=30:d=1,format=yuva444p10le", "-c:v", "prores_ks", files / "cut.mov")
    ffmpeg("-f", "lavfi", "-i", "color=red@.5:s=64x36:r=30:d=1,format=rgba", "-c:v", "png", files / "cut_png.mov")
    for name in ("half_red_vp9.webm", "half_red_hevc.mov"):
        (files / name).write_bytes((HERE / "data" / name).read_bytes())
    for name, matrix, kept_apart in (("cut.mov", 6, False), ("cut_png.mov", 0, False), ("half_red_hevc.mov", None, False), ("half_red_vp9.webm", None, True)):
        s = P.Scene(fps=60)
        cut = P.VideoMobject(name, width=4)
        s.add(cut)
        s.wait(.5)
        m = cut.playing.file.media
        assert (m.alpha, m.width, m.height, m.frames) == (fb.ClipAlpha.Straight, 64, 36, 30), name
        assert matrix in (None, m.matrix) and (m.matte is not None) == kept_apart, name
        comp = fb.ScenePackage.GetRootAs(read(s.to_wire()).ir)
        assert comp.BlobsLength() == 1 + kept_apart, name
        if kept_apart:
            assert m.matte[2].full_range and (m.matte[2].width, m.matte[2].frames) == (64, 30)


def test_a_webms_alpha_is_taken_out_at_its_own_times():
    from palladion.video_files import alpha_stream

    webm = (HERE / "data" / "half_red_vp9.webm").read_bytes()
    pictures = lambda ivf: int.from_bytes(ivf[24:28], "little")  # noqa: E731
    clock = lambda ivf: (int.from_bytes(ivf[16:20], "little"), int.from_bytes(ivf[20:24], "little"))  # noqa: E731
    whole = alpha_stream(webm)
    assert (pictures(whole), clock(whole)) == (30, (1000, 1))
    milliseconds = bytes.fromhex("2ad7b1830f4240")
    assert webm.count(milliseconds) == 1
    assert clock(alpha_stream(webm.replace(milliseconds, bytes.fromhex("2ad7b1832dc6c0")))) == (1000, 3)  # ticks of 3 ms
    named_last, at = bytearray(webm), 0  # an addition's number may follow what it is
    while (at := named_last.find(b"\xee\x81\x01\xa5", at)) >= 0:
        size, first = (named_last[at + 4] & 0x7F, at + 5) if named_last[at + 4] & 0x80 else (int.from_bytes(named_last[at + 4:at + 6], "big") & 0x3FFF, at + 6)
        named_last[at:first + size] = named_last[at + 3:first + size] + named_last[at:at + 3]
        at = first + size
    assert named_last != webm and alpha_stream(bytes(named_last)) == whole
    cut_short = [alpha_stream(webm[:n]) for n in range(len(webm))]  # what came before the cut is read, and nothing fails
    assert [pictures(c) for c in cut_short if c] == sorted(pictures(c) for c in cut_short if c) and 0 < pictures(cut_short[-200]) < 30


def test_a_cut_out_has_its_alpha_from_a_matte(files, seconds):
    from palladion.ir import schema_fb as fb

    ffmpeg("-f", "lavfi", "-i", "testsrc2=s=64x36:r=30:d=4,hue=s=0", "-c:v", "mpeg4", files / "matte.mp4")
    ffmpeg("-f", "lavfi", "-i", "testsrc2=s=32x18:r=30:d=4", "-c:v", "mpeg4", files / "small.mp4")
    ffmpeg("-f", "lavfi", "-i", "testsrc2=s=64x36:r=30:d=4,format=gray", "-c:v", "ffv1", files / "grey.mkv")
    assert P.VideoMobject("lake.mp4", matte="grey.mkv").playing.file.media.matte[2].matrix == 0
    s = P.Scene(fps=60)
    cut = P.VideoMobject("lake.mp4", matte="matte.mp4", premultiplied=True, width=4)
    s.add(cut)
    s.wait(1)
    m = cut.playing.file.media
    assert m.alpha == fb.ClipAlpha.Premultiplied and m.sound and not m.matte[2].sound
    assert np.allclose(seconds(s, [0, .5]), [0, .5])
    assert not P.VideoMobject("lake.mp4").playing.file.media.alpha  # the same file without one is as opaque as it was
    with pytest.raises(ValueError, match="both are of one size"):
        P.VideoMobject("lake.mp4", matte="small.mp4")
    with pytest.raises(ValueError, match="this one is opaque"):
        P.VideoMobject("lake.mp4", premultiplied=True)
    with pytest.raises(FileNotFoundError, match="matte='none.mp4'"):
        P.VideoMobject("lake.mp4", matte="none.mp4")
    with pytest.raises(TypeError, match="white is there"):
        P.VideoMobject("lake.mp4", matte=P.Square())


def test_a_cut_out_on_a_surface_lets_through_what_is_behind_it(files, pld_ir):
    ffmpeg("-f", "lavfi", "-i", "testsrc2=s=64x36:r=30:d=4,hue=s=0", "-c:v", "mpeg4", files / "matte.mp4")
    for cutoff in (None, .5):
        s = P.Scene(fps=60)
        s.add(P.Box(4, .1, 2.2, color=P.VideoPaint("lake.mp4", matte="matte.mp4", alpha_cutoff=cutoff)))
        s.wait(.5)
        Evaluated(pld_ir.exe, s, pld_ir.tmp)
    with pytest.raises(DiagnosticError):
        P.Box(4, .1, 2.2, color=P.VideoPaint("lake.mp4", alpha_cutoff=.5))
