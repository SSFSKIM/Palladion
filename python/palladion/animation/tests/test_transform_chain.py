"""`Transform` chains against Manim CE 0.20.1 (C3 AD15's gate; golden `v5_transform_chain`,
from `tests/parity/generators/v5_transform_chain.py`).

Each case plays one source through `Transform`s in a `Sequential`, a one-frame wait
before, between and after the plays. In Manim the source changes in place, so a later
play aligns what the one before left; here the source never changes, and it stands for
the earlier morph's results: the later morph's source ends are the earlier one's Morph
nodes, held at their end, pair by pair, so the build aligns the earlier morph's aligned
points. Compared, within the morph goldens' tolerance (`golden.TOL`), for each play: at
every frame of it, each aligned member's points and paint with the morph node that draws
it (`play<j>.morph`, or `play<j>.morph.<i>` where it has several pairs), on screen; and in
the wait after it, the source's members as Manim's play leaves them with those same
nodes, still on screen (the results). The source's own node is off screen from the first
play on, and each target is on screen at every frame exactly where Manim's scene holds it
(the golden's `targets_before`, `targets_on`, `targets_after`, and a prelude's).

A later play that is not a `Transform` (`FadeOut`, `Indicate` of the source) acts on the
results the source stands for: its frames are compared with the same nodes, and after a
`FadeOut` they are off screen (Manim removes the source).

Both forms are checked against the same release data: consecutive plays and
members of one Succession must agree on the state at each hand-off."""

from __future__ import annotations

import numpy as np
import pytest

from palladion.animation import Add
from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline import Scene, Sequential, Wait

from . import golden
from .morph_golden import compare_paint

ALL = golden.load("v5_transform_chain")
CASES = [c for c in ALL if "prelude" not in c]  # a case with a prelude is compared with it played
PAINTED = "a chain whose first target was filled before it, into one at half opacity"
ADDED = next(c for c in ALL if c["name"] == "a chain whose first target was added and filled by a play before it, "
             "into one at half opacity")
CHAINS = [c for c in CASES if all(link["kind"] == "Transform" for link in c["chain"]) and c["name"] != PAINTED]
FADED = [c for c in CASES if c["chain"][-1]["kind"] == "FadeOut"]
INDICATED = [c for c in CASES if c["chain"][-1]["kind"] == "Indicate"]


def _keys(j: int, pairs: int) -> list[str]:
    return [f"play{j}.morph"] if pairs == 1 else [f"play{j}.morph.{i}" for i in range(pairs)]


def _program(case):
    from palladion.morph import Transform

    return golden.PROGRAMS.run(case["steps"], golden.Namespace(Transform=Transform), golden.Color,
                               lambda step, v: None)


def compare(case: dict, pld_ir: str, tmp, plays: int | None = None, succession: bool = False,
            prelude=None) -> golden.Evaluated:
    """Builds the case's first `plays` plays (all by default) and compares them (the
    module's docstring); returns the evaluation. With `succession`, the plays are the
    members of one `Succession`, each beginning as the one before ends (no wait between,
    so the results are compared after the last only). `prelude(objs)` edits the objects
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
    source = objs[case["source"]]
    own = source.family_members_with_points()
    for i, m in enumerate(own):
        m.node.key = m.node.key or f"source{i}"
    targets = [m for link in chain if link["kind"] == "Transform"
               for m in objs[link["play"]].target_mobject.family_members_with_points()]
    for i, m in enumerate(targets):
        m.node.key = m.node.key or f"target{i}"
    scene = Scene(fps=fps)
    scene.add(*[objs[n] for n in case["add"]])
    scene.timeline = Sequential(*items)
    ev = golden.Evaluated(pld_ir, scene, tmp)
    last, keys, drawn_by = 0, [], []
    for j, link in enumerate(chain):
        o, end = ev.spans[f"play{j}"]
        assert end - o == link["frames"], (j, ev.spans[f"play{j}"])
        if link["kind"] == "Transform":  # its own morph's nodes, the results from its end on
            keys = _keys(j, link["pairs"])
        assert len(keys) == link["pairs"], f"play {j}: {len(keys)} results, Manim's {link['pairs']} members"
        drawn_by.append(keys)
        style = golden.decode(link["style"])
        for k in range(link["frames"]):
            for i, key in enumerate(keys):
                at = f"{case['name']}: play {j}, pair {i}, frame {k}"
                assert ev.visible(key, o + k), f"{at}: off screen"
                want = golden.decode(link["points"][i])[k]
                got = ev.points(key, o + k)
                assert got.shape == want.shape, f"{at}: {len(got)} points, Manim's {len(want)}"
                np.testing.assert_allclose(got, want, rtol=0, atol=golden.TOL, err_msg=at)
                compare_paint(ev.style(key, o + k), style[k, i], at)
        last = end
        if succession and j < len(chain) - 1:
            continue
        held = golden.decode(link["after_style"])
        assert len(link["after_points"]) == len(keys), f"play {j}: {len(keys)} results, Manim's {len(held)} members"
        if not link["present_after"]:  # removed with the source
            assert all(not ev.visible(key, f) for key in keys for f in range(end, len(ev.frames))), f"play {j}"
            continue
        for i, key in enumerate(keys):  # the wait after the play: the results, held
            at = f"{case['name']}: after play {j}, member {i}"
            assert ev.visible(key, end), f"{at}: off screen"
            np.testing.assert_allclose(ev.points(key, end), golden.decode(link["after_points"][i]), rtol=0,
                                       atol=golden.TOL, err_msg=at)
            compare_paint(ev.style(key, end), held[i], at)
    for j in range(1, len(chain)):  # the earlier play's results give way to this play's morph when it starts
        if chain[j]["kind"] != "Transform":
            continue
        o = ev.spans[f"play{j}"][0]
        for key in drawn_by[j - 1]:
            assert ev.visible(key, o - 1) and not ev.visible(key, o), f"play {j - 1}'s {key}"
    for m in own:
        assert all(not ev.visible(m.node.key, f) for f in range(ev.spans["play0"][0], last + 1)), m.node.key
    # each target on screen at every frame as Manim's scene holds it (the golden's targets_*):
    # before the plays, through a prelude Manim plays, during each play and after its clean-up
    if "prelude" in case:
        assert ev.spans["play0"][0] - 1 == case["prelude"]["frames"], (ev.spans["play0"], case["prelude"]["frames"])
    held_on = [case["targets_before"]] * ev.spans["play0"][0]
    if "prelude" in case:
        held_on[1:] = [case["prelude"]["targets_on"]] * (len(held_on) - 1)
    for j, link in enumerate(chain):
        o, end = ev.spans[f"play{j}"]
        nxt = ev.spans[f"play{j + 1}"][0] if j + 1 < len(chain) else last + 1
        held_on[o:] = [link["targets_on"]] * (end - o) + [link["targets_after"]] * (nxt - end)
    assert len(held_on) == last + 1, (len(held_on), last)
    for i, m in enumerate(targets):
        shown = [f for f in range(last + 1) if ev.visible(m.node.key, f) != held_on[f][i]]
        assert not shown, f"{m.node.key}: on screen unlike Manim's scene at frames {shown[:5]}"
    return ev


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_first_play_equals_manims_and_its_results_stay_in_the_sources_place(case, pld_ir, tmp_path) -> None:
    compare(case, pld_ir, tmp_path, plays=1)


def _later(case: dict):
    return pytest.param(case, id=case["name"])


@pytest.mark.parametrize("case", [_later(c) for c in CHAINS])
def test_each_later_play_morphs_from_the_earlier_ones_results_as_manims_does(case, pld_ir, tmp_path) -> None:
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
    later member morphs from the results of the one before it, frame for frame as the
    plays."""
    compare(case, pld_ir, tmp_path, succession=True)


@pytest.mark.parametrize("case", [_later(c) for c in FADED])
def test_a_fade_out_of_the_source_after_a_transform_fades_its_results_as_manims_does(case, pld_ir, tmp_path) -> None:
    """`FadeOut(a)` after `Transform(a, b)` fades what `a` stands for, the results, each by
    its node's opacity, as Manim fades each member of its transformed source, and takes
    them off screen at its end. A padded member, transparent by paint, stays invisible."""
    compare(case, pld_ir, tmp_path)


@pytest.mark.parametrize("case", [_later(c) for c in INDICATED])
def test_an_indicate_of_the_source_after_a_transform_shows_on_its_results(case, pld_ir, tmp_path) -> None:
    """AD15's gate, its second half: an `Indicate` of the source after the first play shows
    its colour on the results, as Manim's on its transformed source (V2's paint on a morph
    after its end, schema 21)."""
    compare(case, pld_ir, tmp_path)


def test_a_later_link_reads_the_paint_the_earlier_bake_held(pld_ir, tmp_path) -> None:
    """The first target is authored unfilled and filled by an animation before the plays,
    and the second is drawn at node opacity 0.5 (Manim's: at paint opacity 0.5). The second
    link's opacity factor is computed from the first result's paint as its bake holds it,
    the animated fill, so both plays equal Manim's. Manim's play of the fill puts the first
    target, never added, on screen: refused unless `Add(b)` says so (PLAY_READD_UNKNOWN);
    with it, compared with Manim's run of the same prelude (`ADDED`), the target on screen
    from it on."""
    def prelude(objs, add=True):
        b, c = objs["b"], objs["c"]
        b.set_fill(opacity=0.0)
        c.set_fill(opacity=1.0)
        c.set_stroke(opacity=1.0)
        c.node.opacity = 0.5
        return [*([Add(b)] if add else []), b.animate.set_fill(opacity=1.0)]

    case = next(c for c in CASES if c["name"] == PAINTED)
    with pytest.raises(DiagnosticError, match="PLAY_READD_UNKNOWN"):
        compare(case, pld_ir, tmp_path / "refused", prelude=lambda objs: prelude(objs, add=False))
    compare(ADDED, pld_ir, tmp_path, prelude=prelude)


def _one_play(pld_ir, tmp, **kw) -> tuple:
    """The gate's first play (a circle into a triangle), built with `kw` between one-frame
    waits: (the evaluation, Manim's link as recorded, the frame the play starts on, the
    source's own key)."""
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
    the forward play's frame n - k; the result then holds the animation's last progress,
    the rate's first value (AD15's terminal), so it stays on screen at the source's shape
    as the alignment leaves it (the forward play's frame 0)."""
    ev, link, o, end = _one_play(pld_ir, tmp_path, reverse_rate_function=True)
    points, style, n = golden.decode(link["points"][0]), golden.decode(link["style"]), link["frames"]
    for k in range(1, n):
        at = f"reversed, frame {k}"
        assert ev.visible("play0.morph", o + k), at
        np.testing.assert_allclose(ev.points("play0.morph", o + k), points[n - k], rtol=0, atol=golden.TOL, err_msg=at)
        compare_paint(ev.style("play0.morph", o + k), style[n - k, 0], at)
    assert ev.visible("play0.morph", end) and not ev.visible("source", end)
    np.testing.assert_allclose(ev.points("play0.morph", end), points[0], rtol=0, atol=golden.TOL, err_msg="held")
    compare_paint(ev.style("play0.morph", end), style[0, 0], "held")


def test_a_remover_plays_manims_frames_and_takes_the_results_off_at_its_end(pld_ir, tmp_path) -> None:
    """`remover=True` (AD15: visibility is apart from identity): the play's frames are
    Manim's, and at its end the results go off, as Manim removes its transformed source,
    while the source as authored stays off."""
    ev, link, o, end = _one_play(pld_ir, tmp_path, remover=True)
    points, style = golden.decode(link["points"][0]), golden.decode(link["style"])
    for k in range(link["frames"]):
        at = f"remover, frame {k}"
        assert ev.visible("play0.morph", o + k), at
        np.testing.assert_allclose(ev.points("play0.morph", o + k), points[k], rtol=0, atol=golden.TOL, err_msg=at)
        compare_paint(ev.style("play0.morph", o + k), style[k, 0], at)
    for f in range(end, len(ev.frames)):
        assert not ev.visible("play0.morph", f) and not ev.visible("source", f), f
