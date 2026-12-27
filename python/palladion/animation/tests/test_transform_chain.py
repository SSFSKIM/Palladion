"""`Transform` chains against Manim CE 0.20.1 (C3 AD15's gate; golden `v5_transform_chain`,
from `tests/parity/generators/v5_transform_chain.py`).

Each case plays one source through `Transform`s in a `Sequential`, a one-frame wait
before, between and after the plays. As in Manim the source changes inside itself, so a
later play goes on from the outline the one before left, not from the target it had.
Compared, within the morph goldens' tolerance (`golden.TOL`), for each play: at every
frame of it, each aligned member's points and paint with the node of the source that
draws it (`golden.drawers`); and in the wait after it, the source's members as Manim's
play leaves them. Nothing else is seen at any frame: no target, and nothing an earlier
play added that a later one has no more.

A later play that is not a `Transform` (`FadeOut`, `Indicate` of the source) acts on the
source as it is then: its frames are compared with the same nodes, and after a `FadeOut`
they are off screen.

Both forms are checked against the same release data: consecutive plays and
members of one Succession must agree on the state at each hand-off."""

from __future__ import annotations

import numpy as np
import pytest

from palladion.timeline import Scene, Sequential, Wait

from . import golden
from .morph_golden import compare_paint, seen, shows

CASES = golden.load("v5_transform_chain")
PAINTED = "a chain whose first target was filled before it, into one at half opacity"
CHAINS = [c for c in CASES if all(link["kind"] == "Transform" for link in c["chain"]) and c["name"] != PAINTED]
FADED = [c for c in CASES if c["chain"][-1]["kind"] == "FadeOut"]
INDICATED = [c for c in CASES if c["chain"][-1]["kind"] == "Indicate"]


def _program(case):
    from palladion.morph import Transform

    return golden.PROGRAMS.run(case["steps"], golden.Namespace(Transform=Transform), golden.Color,
                               lambda step, v: None)


def compare(case: dict, pld_ir: str, tmp, plays: int | None = None, succession: bool = False,
            prelude=None) -> golden.Evaluated:
    """Builds the case's first `plays` plays (all by default) and compares them (the
    module's docstring); returns the evaluation. With `succession`, the plays are the
    members of one `Succession`, each beginning as the one before ends (no wait between,
    so what a play leaves is compared after the last only). `prelude(objs)` edits the objects
    and returns items played before the first play, where Manim's program makes their
    end state in its steps instead."""
    chain = case["chain"][:plays]
    objs = _program(case)
    fps = case["fps"]
    items, plays_ = [Wait(1 / fps), *(prelude(objs) if prelude is not None else [])], []
    for j, link in enumerate(chain):
        anim = objs[link["play"]]
        assert anim.run_time == link["run_time"], f"play {j}: run time {anim.run_time}, Manim's {link['run_time']}"
        assert anim.rate_func.__name__ == link["rate_func"], f"play {j}: rate {anim.rate_func.__name__}"
        assert anim.lag_ratio == link["lag_ratio"], f"play {j}: lag ratio {anim.lag_ratio}"
        anim.key = f"play{j}"
        plays_.append(anim)
        items += [] if succession else [anim, Wait(1 / fps)]
    if succession:
        from palladion.timeline import Succession

        items += [Succession(*plays_), Wait(1 / fps)]
    scene = Scene(fps=fps)
    scene.add(*[objs[n] for n in case["add"]])
    scene.timeline = Sequential(*items)
    ev = golden.Evaluated(pld_ir, scene, tmp)
    drawers = []

    def same(at: str, frame: int, points: list, style) -> None:
        """What `frame` shows is Manim's members, `points` and `style` a row each, and nothing else."""
        assert seen(ev, frame) == {ev.index[id(n)] for n, m in zip(drawers, style, strict=True) if shows(m)}, at
        for i, n in enumerate(drawers):
            if not shows(style[i]) and ev.node(n, frame)["geometry"]["kind"] == "None":
                continue  # a member that has become nothing: Manim holds it at opacity 0
            got = ev.points(n, frame)
            assert got.shape == points[i].shape, f"{at}, member {i}: {len(got)} points, Manim's {len(points[i])}"
            np.testing.assert_allclose(got, points[i], rtol=0, atol=golden.TOL, err_msg=f"{at}, member {i}")
            compare_paint(ev.style(n, frame), style[i], f"{at}, member {i}")

    for j, (link, anim) in enumerate(zip(chain, plays_, strict=True)):
        o, end = ev.spans[f"play{j}"]
        assert end - o == link["frames"], (j, ev.spans[f"play{j}"])
        if link["kind"] == "Transform":
            drawers = golden.drawers(anim)
        assert len(drawers) == link["pairs"], f"play {j}: {len(drawers)} members, Manim's {link['pairs']}"
        points, style = [golden.decode(p) for p in link["points"]], golden.decode(link["style"])
        for k in range(link["frames"]):
            same(f"{case['name']}: play {j}, frame {k}", o + k, [p[k] for p in points], style[k])
        if succession and j < len(chain) - 1:
            continue
        if not link["present_after"]:  # removed with the source
            assert not any(seen(ev, f) for f in range(end, len(ev.frames))), f"play {j}"
            continue
        held = golden.decode(link["after_style"])
        assert len(link["after_points"]) == len(drawers), f"play {j}: Manim's {len(held)} members"
        same(f"{case['name']}: after play {j}", end, [golden.decode(p) for p in link["after_points"]], held)
    return ev


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_first_play_equals_manims_and_stays(case, pld_ir, tmp_path) -> None:
    compare(case, pld_ir, tmp_path, plays=1)


def _later(case: dict):
    return pytest.param(case, id=case["name"])


@pytest.mark.parametrize("case", [_later(c) for c in CHAINS])
def test_each_later_play_morphs_from_what_the_earlier_one_left_as_manims_does(case, pld_ir, tmp_path) -> None:
    """The gate (AD15). In the first case a circle (8 curves) becomes a triangle (3), then a
    square (4): Manim's second play aligns the circle's 8 curves, subdivided into the
    triangle's shape, with the square's. A chain that started from the triangle's own 3
    curves would end each play on the same shape, and draw other in-betweens inside the
    second: measured on the pinned release, up to 0.262 units apart (35 pixels at 1080p,
    at frame 14 of 30), far outside `golden.TOL`, so this comparison fails without it."""
    compare(case, pld_ir, tmp_path)


@pytest.mark.parametrize("case", [_later(c) for c in CHAINS])
def test_a_succession_of_transforms_morphs_as_manims_plays_do(case, pld_ir, tmp_path) -> None:
    """A `Succession` begins each member as the one before ends, as Manim's does: each
    later member morphs from what the one before it left, frame for frame as the plays."""
    compare(case, pld_ir, tmp_path, succession=True)


@pytest.mark.parametrize("case", [_later(c) for c in FADED])
def test_a_fade_out_of_the_source_after_a_transform_fades_all_of_it_as_manims_does(case, pld_ir, tmp_path) -> None:
    """`FadeOut(a)` after `Transform(a, b)` fades `a` as it is then, a member it gained
    with the rest, and takes it off screen at its end. A padded member, transparent by
    paint, stays invisible."""
    compare(case, pld_ir, tmp_path)


@pytest.mark.parametrize("case", [_later(c) for c in INDICATED])
def test_an_indicate_of_the_source_after_a_transform_shows_on_its_new_outline(case, pld_ir, tmp_path) -> None:
    """AD15's gate, its second half: an `Indicate` of the source after the first play, as
    Manim's on its transformed source."""
    compare(case, pld_ir, tmp_path)


def test_a_later_link_goes_on_from_the_paint_the_earlier_one_reached(pld_ir, tmp_path) -> None:
    """The first target is authored unfilled and filled by an animation before the plays, and
    the second is drawn at node opacity 0.5 (Manim's: filled from the start, and at paint
    opacity 0.5). Both plays equal Manim's."""
    def prelude(objs):
        b, c = objs["b"], objs["c"]
        b.set_fill(opacity=0.0)
        c.set_fill(opacity=1.0)
        c.set_stroke(opacity=1.0)
        c.node.opacity = 0.5
        return [FadeIn(b, run_time=1 / 30), b.animate.set_fill(opacity=1.0), FadeOut(b, run_time=1 / 30)]

    from palladion import FadeIn, FadeOut

    case = next(c for c in CASES if c["name"] == PAINTED)
    compare(case, pld_ir, tmp_path, prelude=prelude)


def _one_play(pld_ir, tmp, **kw) -> tuple:
    """The gate's first play (a circle into a triangle), built with `kw` between one-frame
    waits: (the evaluation, Manim's link as recorded, the frame the play starts on, its end)."""
    from palladion.morph import Transform

    case = CASES[0]
    link = case["chain"][0]
    objs = _program(case)
    a = objs[case["source"]]
    a.node.key = "source"
    t = Transform(a, objs[link["play"]].target_mobject, key="play0", **kw)
    scene = Scene(fps=case["fps"])
    scene.add(a)
    scene.timeline = Sequential(Wait(1 / case["fps"]), t, Wait(1 / case["fps"]))
    ev = golden.Evaluated(pld_ir, scene, tmp)
    o, end = ev.spans["play0"]
    assert end - o == link["frames"]
    return ev, link, o, end


def test_a_reversed_rate_plays_manims_frames_backwards_and_holds_the_source_shape(pld_ir, tmp_path) -> None:
    """Under `reverse_rate_function=True` frame k draws Manim's `rate(1 - k / n)`, which is
    the forward play's frame n - k; afterwards the animation's last progress holds, the
    rate's first value (AD15's terminal), so it stays on screen at the source's shape as the
    alignment leaves it (the forward play's frame 0)."""
    ev, link, o, end = _one_play(pld_ir, tmp_path, reverse_rate_function=True)
    points, style, n = golden.decode(link["points"][0]), golden.decode(link["style"]), link["frames"]
    for k in range(1, n + 1):
        at = f"reversed, frame {k}"
        assert ev.drawn(o + k) == ["source"], at
        np.testing.assert_allclose(ev.points("source", o + k), points[n - k], rtol=0, atol=golden.TOL, err_msg=at)
        compare_paint(ev.style("source", o + k), style[n - k, 0], at)


def test_a_remover_plays_manims_frames_and_takes_the_source_off_at_its_end(pld_ir, tmp_path) -> None:
    ev, link, o, end = _one_play(pld_ir, tmp_path, remover=True)
    points, style = golden.decode(link["points"][0]), golden.decode(link["style"])
    for k in range(link["frames"]):
        at = f"remover, frame {k}"
        assert ev.drawn(o + k) == ["source"], at
        np.testing.assert_allclose(ev.points("source", o + k), points[k], rtol=0, atol=golden.TOL, err_msg=at)
        compare_paint(ev.style("source", o + k), style[k, 0], at)
    for f in range(end, len(ev.frames)):
        assert not ev.drawn(f), f


def test_a_row_of_transforms_of_one_object_costs_in_proportion(monkeypatch) -> None:
    """What stands for an object is asked as often as there are animations of it, not once more
    for each other animation in the scene."""
    from palladion import Circle, Scene, Sequential, Square, Transform
    from palladion.timeline.lens import Lens

    asked, at = [], Lens.at
    monkeypatch.setattr(Lens, "at", lambda self, *a, **k: asked.append(1) or at(self, *a, **k))

    def count(n):
        s, m = Scene(fps=30), Square()
        s.add(m)
        s.timeline = Sequential(*(Transform(m, Circle() if i % 2 else Square(), run_time=.1) for i in range(n)))
        asked.clear()
        s.to_wire()
        return len(asked)

    assert count(40) < 2.2 * count(20)
