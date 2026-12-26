"""A figure that says a line and one that hears it."""
import struct

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.figures.words import MOUTHS, face_of
from palladion.narration.sounds import Sound
from palladion.rig import speech
from palladion.rig.tests.test_figure import values

from .test_stage import FPS, file  # noqa: F401  (a fixture)

VOICE = dict(provider="elevenlabs", model="eleven_multilingual_v2", voice="v")


def _track(names, each=.08, loud=1.0, t=None):
    snd = [Sound(n, .5 + i * each, .5 + (i + 1) * each, int(i == 1), 0, 0.0 if n == "-" else loud) for i, n in enumerate(names)]
    snd = [Sound("-", 0, .5, loud=0.0), *snd, Sound("-", snd[-1].end, snd[-1].end + .5, loud=0.0)]
    t = np.arange(0, snd[-1].end, 1 / 240) if t is None else t
    return snd, t, speech.lips(snd, np.full(int(snd[-1].end * 100) + 2, loud), MOUTHS, t)


@pytest.mark.parametrize("closed", ["M", "B", "P"])
@pytest.mark.parametrize("beside", ["AA", "AO", "IY", "SH"])
@pytest.mark.parametrize("each", [.05, .12])
def test_lips_that_close_are_closed_whatever_is_beside(closed, beside, each):
    """In a frame at least, at 24 a second, wherever the frames lie."""
    snd, t, got = _track([beside, closed, beside], each)
    shut = (got["mouthPress"] > .75 * MOUTHS["mm"]["mouthPress"]) & (got["jawOpen"] < .13)
    assert shut.sum() / 240 > 1 / 24 or each == .05 and shut.sum() / 240 > .5 / 24


def test_fast_speech_opens_the_jaw_less_and_a_low_voice_too():
    jaw = lambda each, loud: _track(["T", "AA", "T", "AA", "T"], each, loud)[2]["jawOpen"].max()  # noqa: E731
    assert .5 < jaw(.2, 1.0) < 1 and jaw(.05, 1.0) < .85 * jaw(.2, 1.0) and jaw(.2, .3) < .75 * jaw(.2, 1.0)


def test_rounding_comes_before_it_is_heard_and_nothing_is_left_after():
    snd, t, got = _track(["S", "T", "UW"])
    begins = snd[3].start
    assert got["mouthPucker"][np.searchsorted(t, begins - .06)] > .15 * MOUTHS["oo"]["mouthPucker"]
    assert all(abs(v[-1]) < .02 for v in got.values())
    assert np.abs(np.diff(np.stack(list(got.values())), axis=1)).max() * 10 < 1.2  # a frame's change, of ten such steps


def _voiced(s, tmp_path, text="My box is empty. Maybe."):
    from palladion_materializer.blobstore import BlobStore

    s.rehearse, s.blob_store, s.lock_dir = True, BlobStore(tmp_path / "blobs"), tmp_path / "line.lock"
    return s.narrate("line", text, **VOICE)


def test_a_line_in_a_scene_is_the_plain_one(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    s.add(girl)
    line, head = _voiced(s, tmp_path), girl["head"]
    s.play(P.Sequential(P.Wait(.5), line), P.Says(girl, line, ahead=.4), P.Act(girl, {.4: {"head": {"turn": .1}}, line.cue("empty"): {"head": {"turn": -.2}}}))
    rows = values(s, tmp_path, pld_ir)
    at = .5 + line.entry["speech"]["words"][3]["t0"] / 705_600_000
    act = girl.act({.4: {"head": {"turn": .1}}, at: {"head": {"turn": -.2}}}, alive=0, says={.5: line})
    S = act.state(np.arange(len(rows)) / FPS)
    bone, M = girl._goes_with("head")
    from .test_stage import spots

    got, want = spots(rows, girl, "head"), (S.matrix(bone) @ M)[:, :3, 3]
    assert np.abs(got[10:] - want[10:]).max() < 1e-4 and np.ptp(want, axis=0).max() > 1e-3  # the breath before the first of it is cut short
    assert head is not None and len(rows) > FPS * (line.duration + .5)


@pytest.mark.parametrize("act_first", [True, False])
def test_an_act_beside_a_line_is_known_after_the_play(file, tmp_path, act_first):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    s.add(girl)
    line = _voiced(s, tmp_path)
    leaves = P.Says(girl, line), P.Act(girl, {.4: {"head": {"turn": .3}}})
    s.play(line, *(leaves[::-1] if act_first else leaves))
    assert girl.get_pose()["head", "turn"] == pytest.approx(.3)


def test_two_lines_and_who_hears_them(file, pld_ir, tmp_path):  # noqa: F811
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file), P.Figure(file)
    s.add(girl, boy)
    line = _voiced(s, tmp_path)
    back = s.narrate("back", "Maybe not.", **VOICE)
    s.play(P.Sequential(line, back), P.Says(girl, line), P.Hears(boy, line), P.Says(boy, back), P.Hears(girl, back), P.Act(boy, {.5: {"head": {"tilt": .1}}}))
    s.play(P.Says(girl, line_again := s.narrate("again", "My box.", **VOICE)), line_again)
    rows = values(s, tmp_path, pld_ir)
    assert len(rows) > FPS * (line.duration + back.duration)


def test_what_is_no_figure_or_no_voice_is_refused(file, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file)
    line = _voiced(s, tmp_path)
    with pytest.raises(TypeError, match="P.Figure"):
        P.Says(P.Sphere(), line)
    with pytest.raises(TypeError, match="narrate"):
        P.Says(girl, "Hello!")
    with pytest.raises(ValueError, match="ahead"):
        P.Says(girl, line, ahead=2)


def test_a_provider_s_letters_and_its_history_s(tmp_path):
    from palladion.narration.sounds import _letters

    reply = lambda ends: b'{"characters": ["o", "k"], "character_start_times_seconds": [0.0, 0.5], "character_end_times_seconds": %s}' % ends  # noqa: E731
    assert _letters(reply(b"[0.5, 0.75]"), "ok") == [(0, .5), (.5, .75)] == _letters(reply(b"[0.5, 0.25]"), "ok")
    assert _letters(reply(b"[0.5, 0.75]"), "no") is None and _letters(None, "ok") is None and _letters(struct.pack("<I", 7), "ok") is None


def test_letters_that_are_not_in_the_store_are_told_of(file, tmp_path):  # noqa: F811
    from palladion.narration import sounds

    line = _voiced(P.Scene(fps=FPS), tmp_path)
    line.entry["speech"]["alignment_blob"] = "sha256:" + "0" * 64
    with pytest.warns(UserWarning, match="'line'.*0000.*blob store"):
        assert sounds.of(line)[0]


def test_one_figure_says_and_hears_line_after_line(file, pld_ir, tmp_path):  # noqa: F811
    """At once after each other, and with an answer of one word between them; a play ends as its voice does."""
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file), P.Figure(file)
    s.add(girl, boy)
    a, b = _voiced(s, tmp_path), s.narrate("no", "No.", **VOICE)
    c = s.narrate("again", "My box is empty.", **VOICE)
    s.play(P.Sequential(a, b, c), P.Says(girl, a), P.Says(boy, b), P.Says(girl, c), P.Hears(boy, a), P.Hears(girl, b), P.Hears(boy, c))
    s.play(d := s.narrate("last", "Maybe.", **VOICE), P.Says(girl, d))
    rows = values(s, tmp_path, pld_ir)
    long = sum(x.duration for x in (a, b, c, d))
    assert FPS * long - 1 < len(rows) < FPS * (long + .8)


def test_a_line_that_begins_at_once_moves_nothing_by_a_jump(file, tmp_path):  # noqa: F811
    line = _voiced(P.Scene(fps=FPS), tmp_path, "Are you there?")
    says = P.Says(P.Figure(file), line)
    names, rows = says._track.names, says._rows()
    assert np.abs(rows[0]).max() == 0 and np.abs(rows[6] - rows[0]).max() < .25 and rows[:, names.index("jawOpen")].max() > .2
    assert np.abs(rows[-1]).max() < 1e-6 and np.abs(np.diff(rows, axis=0))[-12:].max() < .03


def test_a_smile_stays_in_what_is_said(file, tmp_path):  # noqa: F811
    girl, line = P.Figure(file), _voiced(P.Scene(fps=FPS), tmp_path)
    t = np.arange(.3, line.duration - .5, .05)
    for much in ("smile", "grin", "laugh"):
        act = girl.act({0: {"mouth": much}}, says=line, alive=0)
        said = [face_of({c: float(np.broadcast_to(v, t.shape)[k]) for c, v in act.inputs(t).items()}, girl.plain._controls) for k in range(len(t))]
        smiles, jaw = (np.array([f.get(n, 0.0) for f in said]) for n in ("mouthSmileLeft", "jawOpen"))
        assert smiles.min() > .45 and jaw.min() < .15


def test_an_act_is_looked_at_by_the_words_of_its_line(file, tmp_path):  # noqa: F811
    girl, s = P.Figure(file), P.Scene(fps=FPS)
    line = _voiced(s, tmp_path)
    act = girl.act({0: {}, line.cue("empty") + .5: {"head": {"tilt": .2}}}, says={.25: line})
    at = .25 + line.entry["speech"]["words"][3]["t0"] / 705_600_000 + .5
    tilt = next(w for c, w in act.ways.items() if c == ("head", "tilt"))
    assert abs(tilt(np.array([at + .5]))[0] - .2) < 1e-6 and .1 < tilt(np.array([at]))[0] and abs(tilt(np.array([at - .9]))[0]) < 1e-9
    with pytest.raises(ValueError, match="says=line"):
        girl.act({s.narrate("other", "Yes.", **VOICE).cue("Yes"): {}}, says=line)


def test_a_scene_whose_voice_is_not_there_yet_runs_to_its_end(file, tmp_path):  # noqa: F811
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file), P.Figure(file)
    s.lock_dir = tmp_path / "none.lock"
    a, b = s.narrate("one", "My box is empty.", **VOICE), s.narrate("two", "Maybe.", **VOICE)
    s.add(girl, boy)
    s.play(P.Sequential(a, b), P.Says(girl, a), P.Hears(boy, a), P.Says(boy, b), P.Act(girl, {a.cue("empty"): {"head": {"tilt": .1}}}))
    with pytest.raises(Exception, match="(?s)one.*two"):
        s.to_wire()
