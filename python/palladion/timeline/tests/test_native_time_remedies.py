"""A rejected timing idiom must not send a scene to a different clock."""

import pytest

import palladion as P
from palladion.compat.tests.remedy import refusal, remedy
from palladion.timeline.tests.test_timeline import by_label, narrated, square


def _refusal(op):
    text = refusal(op, "MANIM_IDIOM")
    assert "frame_clock" not in text and "frozen_frame" not in text
    return text


def _build(pld_ir, scene):
    p = pld_ir.build(scene)
    assert p.returncode == 0, p.stderr
    return by_label(pld_ir.spans())


@pytest.mark.parametrize("method", ["wait_until", "wait"])
def test_measured_wait_keeps_its_frame_count_without_switching_clock(method, pld_ir):
    s = P.Scene(fps=30)

    def never():
        pytest.fail("a package cannot poll Python")

    if method == "wait_until":
        text = _refusal(lambda: s.wait_until(never))
    else:
        text = _refusal(lambda: s.wait(stop_condition=never))
    remedy(text, "scene.wait(F", scene=s, F=23, fps=30)  # historical play rounding gives 24
    s.play(P.Wait(1, key="after"))
    assert _build(pld_ir, s)["after"] == (23, 53)


def test_condition_in_a_tree_can_be_replaced_by_the_actual_cue(pld_ir, tmp_path):
    s, n, _ = narrated(tmp_path)
    with pytest.raises(TypeError):
        P.Wait(stop_condition=lambda: True)
    text = _refusal(lambda: P.Wait(stop_condition=lambda: True))
    hold = remedy(text, "Hold(", cue=n.cue("curve"))  # 352094400 Flicks: frame 15 at 30 fps
    measured = remedy(text, "Wait(F", F=30, fps=30)
    s.timeline = P.Parallel(n, P.Sequential(hold, measured, P.Wait(1, key="after")))
    assert _build(pld_ir, s)["after"] == (45, 75)


def test_timed_pause_is_not_a_freeze(pld_ir):
    s = P.Scene(fps=30)
    text = _refusal(lambda: s.pause(1))
    assert "live" in text.lower()
    tile = square("tile")
    tile.node.visible = P.expr.time() >= .5
    s.add(tile)
    remedy(text, "scene.wait(", scene=s, d=1)
    _build(pld_ir, s)
    assert not pld_ir.entities(14) and pld_ir.entities(15)


@pytest.mark.parametrize("name", ["renderer", "time"])
def test_live_time_and_a_solved_boundary_are_different_reads(name, pld_ir):
    s = P.Scene(fps=30)
    read = (lambda: s.renderer.time) if name == "renderer" else (lambda: s.time)
    text = _refusal(read)
    assert not hasattr(s, name)
    imports = remedy(text, "from palladion import expr")
    tile = square("tile")
    tile.node.visible = remedy(text, "expr.time(", expr=imports["expr"]) >= 1
    s.add(tile)
    beat = P.Parallel(P.Wait(23 / 30), P.Wait(1))
    after = remedy(text, "next_clip.at(", next_clip=P.Wait(.5, key="after"), beat=beat)
    s.timeline = P.Parallel(beat, after)
    assert _build(pld_ir, s)["after"] == (30, 45)
    assert not pld_ir.entities(29) and pld_ir.entities(30)
