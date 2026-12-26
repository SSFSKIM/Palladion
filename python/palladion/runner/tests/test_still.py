"""A script that plays and waits for nothing is a picture, as in Manim: it is handed over as the first frame of the same
script with a wait at its end, every picture can be had of it, and a video is refused with what to write."""

from __future__ import annotations

from fractions import Fraction

import pytest

import palladion as P
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.timeline import solve

from .test_first_frame import HEAD, run  # noqa: F401 (fixture)

needs_solver = pytest.mark.skipif(solve.tool() is None, reason="no pld-ir built")


def lasts(scene) -> int:
    return solve.solved_frames(scene.to_wire()).frames


def parts(scene) -> tuple:
    comp = fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir).Composition()
    return comp.NodesLength(), comp.TracksLength(), comp.ReadsLength(), comp.Timing().IntervalsLength()


@needs_solver
def test_a_script_without_a_play_lasts_its_first_frame():
    def made(*then) -> P.Scene:
        s, x, dot = P.Scene(fps=10), P.ValueTracker(2), P.Dot()
        dot.add_updater(lambda m: m.set_x(x.get_value()))
        s.add(P.Square(), dot)
        for line in then:
            line(s)
        return s

    still, waits = made(), made(lambda s: s.wait(Fraction(1, 10)))
    assert lasts(still) == 1 and parts(still) == parts(waits)
    # The script is as it was: it is handed over again, and goes on.
    assert still.to_wire() == still.to_wire() and still.timeline is None and still.is_still and not waits.is_still
    still.add(P.Circle())
    assert parts(still)[0] == parts(waits)[0] + 1


@needs_solver
def test_plays_of_no_length_are_a_picture_of_what_they_leave():
    s, a = P.Scene(fps=10), P.Square()
    s.add(a)
    s.play(a.animate(run_time=0).shift(P.RIGHT))
    a.set_color(P.RED)
    assert lasts(s) == 1 and len(s.timeline.items) == 2
    for line in (lambda s: s.wait(.1), lambda s: s.play(P.Hold()), lambda s: s.play(P.FadeIn(P.Dot()))):  # these last, or can
        t = P.Scene(fps=10)
        line(t)
        t.to_wire()
        assert not t.is_still


def test_a_sound_without_a_play_has_no_time_still(tmp_path):
    s = P.Scene()
    (tmp_path / "a.wav").write_bytes(b"RIFF")
    s._sounds.append(type("Sound", (), {"site": ("scene.py", 3, "")})())
    with pytest.raises(ValueError, match="wait or play"):
        s.to_wire()


STILL = HEAD.replace("s.add(a)\n", "s.add(a, a.copy().shift(UP))\n")


def test_every_picture_of_it_is_made_and_no_video(run):  # noqa: F811
    status, report, drawn, said, _, package = run("", "--at", "0", script=STILL + "palladion.run(s)\n")
    assert (status, report["still"], len(drawn)) == (0, True, 1), said
    assert report["first_frame"]["same"] is True and report["jobs"][0]["frames"] == 1
    status, report, drawn, said, _, _ = run("", "--at", "0", "--encode", script=STILL + "palladion.run(s)\n")
    assert status == 1 and [j["job"] for j in report["jobs"]] == ["build", "frame"]
    assert "scene.py plays and waits for nothing, so its scene lasts 0 s and there is no video to make: end it with `scene.wait(1)`" in said


def test_a_time_asked_of_a_picture_is_told_it_has_none(run):  # noqa: F811
    status, report, drawn, said, *_ = run("", "--at", "3", script=STILL + "palladion.run(s)\n")
    assert (status, len(drawn), report["still"]) == (0, 1, True), said
    assert said.count("scene.py plays and waits for nothing, so its scene lasts 0 s: this is its one picture") == 1
    assert "`scene.wait(1)`" in said and "past the scene's end" not in said


def test_the_refusal_is_right_about_what_to_write(run):  # noqa: F811
    status, report, *_ = run("", script=STILL + "s.wait(1)\npalladion.run(s)\n")
    assert status == 0 and report["jobs"][0]["frames"] == 10 and "still" not in report
