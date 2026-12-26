"""What `scene.camera` does to the whole picture (`three_d/finish.py`): what an author's words come to in the frames the engine
evaluates."""

from __future__ import annotations

import json
import subprocess
from fractions import Fraction

import pytest

import palladion as P
from palladion.core.finish import WORDS
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401
from palladion.timeline.tests.test_at_distance import ROOT, _number, pld_ir  # noqa: F401
from palladion.timeline.tests.wiremodel import Model


@pytest.fixture
def finishes(tmp_path, pld_ir):  # noqa: F811
    """`finishes(scene, 0, 10)`: what is done to the whole picture in each of these frames, None for nothing, and how many
    drawings lie under it."""
    def of(scene, *which, at=None) -> list:
        wire, package = tmp_path / "s.wire", tmp_path / "s.pldn"
        wire.write_bytes(scene.to_wire(at=at))
        built = subprocess.run([pld_ir, "build", str(wire), "-o", str(package)], capture_output=True, text=True)
        assert built.returncode == 0, built.stdout + built.stderr
        out = []
        for f in which:
            got = subprocess.run([pld_ir, "snapshot", str(package), "--frame", str(f)], capture_output=True, text=True)
            assert got.returncode == 0, got.stdout + got.stderr
            frame = json.loads(got.stdout)
            under = [len(x.get("draws", [])) for x in frame["overlay"].get("steps", [])]
            x = frame.get("finish")
            if x is not None:
                x = {k: [_number(v.get(c, 0)) for c in "xyz"] if k.startswith("tint") else _number(v) if k in WORDS else v for k, v in x.items()}
            out.append((x, *under))
        return out
    return of


def scene(*things):
    s = P.Scene(fps=10)
    s.add(*things)
    return s


def dot(x=0.0, y=0.0):
    return P.Dot(stroke_width=0).move_to((x, y, 0))


def test_the_words_are_the_engines_numbers_and_none_is_no_finish(finishes):
    s = scene(dot())
    s.camera.set(bloom=1, grain=2, contrast=1.2, tint_darks="#0000ff", tint=.5)
    s.wait(1)
    (got, _), = finishes(s, 3)
    assert got["bloom"] == pytest.approx(.28) and got["grain"] == pytest.approx(.015) and got["contrast"] == pytest.approx(1.2)
    assert got["tint_darks"] == pytest.approx([-.0361, -.0361, .4639], abs=1e-6)  # blue without its own grey
    plain = scene(dot())
    plain.camera.set(bloom=0, exposure=0)
    plain.wait(1)
    assert finishes(plain, 3)[0][0] is None
    untouched = scene(dot())
    untouched.wait(1)
    assert "FrameFinish" not in Model(untouched.to_wire()).types


def test_each_moves_in_a_play_from_none_and_follows_a_value(finishes):
    s = scene(d := dot())
    v = P.ValueTracker(0)
    s.play(s.camera.animate(rate_func=P.linear).set(exposure=-2, tint_lights="#ff0000"), d.animate.shift(P.RIGHT))
    s.camera.halation = 1  # a line after a play
    s.play(s.camera.animate(rate_func=P.linear).set(contrast=1 + v.value), v.animate(rate_func=P.linear).set_value(1))
    s.wait(1)
    a, b, c, d, e = (x for x, _ in finishes(s, 0, 5, 9, 15, 25))
    assert a is None
    assert b["exposure"] == pytest.approx(.5) and b["tint_lights"][0] == pytest.approx(.5 * .15 * .7874, abs=1e-6)
    assert not c.get("halation") and d["halation"] == pytest.approx(.15) and d["exposure"] == pytest.approx(.25)
    assert d["contrast"] == pytest.approx(1.25) and e["contrast"] == pytest.approx(2)


def test_two_moves_at_once_each_keep_their_word(finishes):
    s = scene(dot())
    s.play(s.camera.animate(rate_func=P.linear).set(bloom=1), s.camera.animate(rate_func=P.linear).set(exposure=1),
           s.camera.frame.animate.scale(.5))
    s.wait(.2)
    half, end = (x for x, _ in finishes(s, 5, 11))
    assert half["bloom"] == pytest.approx(.14) and half["exposure"] == pytest.approx(2 ** .5)
    assert end["bloom"] == pytest.approx(.28) and end["exposure"] == pytest.approx(2)


@pytest.mark.parametrize("moves", [False, True])
def test_what_is_fixed_to_the_frame_lies_over_it(finishes, moves):
    s = scene(dot(), dot(1), title := dot(0, 3).fix_in_frame())
    s.camera.exposure = -1
    s.play(s.camera.frame.animate.scale(.5) if moves else title.animate.shift(P.RIGHT))
    later = dot(2)
    s.add(later)
    s.wait(.5)
    later.fix_in_frame()
    s.wait(.5)
    first, then, last = finishes(s, 5, 12, 17)
    assert [len(x["fixed"]["draws"]) for x, _ in (first, then, last)] == [1, 1, 2]
    assert [n for _, n in (first, then, last)] == [2, 3, 2]


def test_under_solids_too_what_is_fixed_lies_over_it(finishes):
    s = scene(P.Sphere(), dot(), dot(0, 3).fix_in_frame())
    s.camera.set(bloom=1, distance=12)
    s.wait(1)
    (got, under), = finishes(s, 5)
    assert len(got["fixed"]["draws"]) == 1 and under == 1


def test_a_scene_in_the_world_has_it_and_one_that_poses_no_camera_holds_none(finishes):
    s = scene(dot().at_distance(40), dot(1))
    s.camera.set(bloom=1)
    s.play(s.camera.animate.travel(4))
    (got, _), = finishes(s, 5)
    assert got["bloom"] == pytest.approx(.28) and got["above_white"]
    flat = scene(dot())
    flat.play(flat.camera.animate.set(bloom=1))
    assert "Camera" not in Model(flat.to_wire()).types


def test_a_flat_lamp_shines_where_there_is_a_finish(finishes, pld_ir, tmp_path):  # noqa: F811
    s = scene(P.Circle(brightness=4, fill_opacity=1, stroke_width=0))
    s.camera.bloom = 1
    s.wait(1)
    (got, _), = finishes(s, 5)
    assert got["overlay_above"] and got["above_white"]
    snap = subprocess.run([pld_ir, "snapshot", str(tmp_path / "s.pldn"), "--frame", "5"], capture_output=True, text=True).stdout
    assert [_number(d["brightness"]) for x in json.loads(snap)["overlay"]["steps"] for d in x["draws"]] == [4]
    bare = scene(P.Circle(brightness=4))
    bare.wait(1)
    with pytest.raises(AssertionError, match="LAYER_INVALID.*brightness above 1 in a scene without a finish"):
        finishes(bare, 5)


def test_one_frame_alone_has_what_the_film_has_there(finishes):
    s = scene(dot(), *(dot(.01 * i, 1) for i in range(20)))
    s.play(s.camera.animate(rate_func=P.linear).set(bloom=1))
    s.play(s.camera.animate(rate_func=P.linear).set(exposure=-1, bloom=0))
    s.add(dot(0, 3).fix_in_frame())
    s.wait(2)
    whole = finishes(s, 5, 15, 25)
    for f, want in zip((5, 15, 25), whole, strict=True):
        assert finishes(s, f, at=Fraction(f, 10)) == [want]


def test_two_scenes_and_a_wire_asked_for_twice_go_by_their_own_words(finishes):
    s = scene(dot())
    s.camera.bloom = 1
    s.play(s.camera.animate.set(grain=1))
    first = s.to_wire()
    other = scene(dot())
    other.wait(1)
    assert finishes(other, 7)[0][0] is None
    assert s.to_wire() == first and finishes(s, 7)[0][0]["bloom"] == pytest.approx(.28)


@pytest.mark.parametrize("words, says", [
    ({"bloom": -1}, "camera.bloom=-1: 0 or more"), ({"contrast_around": 0}, "above 0"), ({"grain": "much"}, "a number, or a value that changes"),
    ({"blooom": 1}, "Camera has no 'blooom'.*bloom"), ({"tint_darks": "greeen"}, "greeen")])
def test_what_cannot_be_says_what_to_write(words, says):
    with pytest.raises((TypeError, ValueError), match=says):
        scene(dot()).camera.set(**words)


@needs_daemon
def test_the_guides_scene_runs(measured, monkeypatch, finishes):  # noqa: F811
    text = (ROOT / "docs/authoring.md").read_text().split("### Glow, colour and grain of the whole picture")[1]
    ran = []
    monkeypatch.setattr(P, "run", ran.append)
    exec(compile(text.split("```python\n")[1].split("```")[0], "guide.py", "exec"), {"__name__": "guide"})
    assert "FrameFinish" in Model(ran[0].to_wire()).types


def test_a_finish_has_no_rank_among_things_that_leave_and_come_back():
    s, ball = P.Scene(fps=24), P.Sphere(radius=.3)
    s.camera.set(grain=.5)
    s.add(ball)
    s.play(P.Do(s.remove, ball).at(.2), P.Add(ball).at(.6), P.Wait(1))
    s.to_wire()
    assert "paint_rank" not in s.core.finish.stated_properties()


def test_what_changes_nothing_is_no_finish_and_a_value_is_one() -> None:
    from palladion.core.finish import WORDS, say

    v = P.ValueTracker(0).get_value()
    for words, none in ((dict(WORDS), True), ({}, True), (dict(exposure=0, tint_darks=(0, 0, 0)), True), (dict(tint_darks=(v, v, v)), False),
                        (dict(exposure=v), False), (dict(tint_lights=[0, .1, 0]), False)):
        core = P.Scene().core
        say(core, words)
        assert (core.finish is None) == none, words
