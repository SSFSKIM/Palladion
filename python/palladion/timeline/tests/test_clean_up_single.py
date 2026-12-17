"""The clean-up refusal's structural admission (`Compiler._ends_the_play`) against the pinned
release's rows (`tests/parity/goldens/clean_up_single.json`, recorded on palladion-cpu by
`tests/parity/generators/clean_up_single.py`).

On the default clock each shape the rule admits builds and draws what Manim draws at every
frame of the play and after its clean-up: the remover's object drawn while Manim draws it,
gone after (a gap would show the restored object drawn where Manim draws the ended one). A
play whose sibling outlasts the remover's group, where Manim shows the gap, is refused.

Manim's frame clock admits a chain only where every group of it is under `linear` or `smooth`:
those chains draw what Manim draws there, while the one-member Circumscribe under
`squish_rate_func`, which the default clock admits and draws right, would draw the frame
restored from the flash's end to the play's on Manim's clock, where Manim draws it ended."""

from __future__ import annotations

from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests import golden
from palladion.rate import linear, smooth, squish_rate_func
from palladion.timeline import Parallel, Scene, Sequential, Wait
from palladion.timeline import compile as CO

CASES = golden.load("clean_up_single")
GAP = "Between the two, the picture may differ"


def _named(prefix: str) -> list:
    return [c for c in CASES if c["name"].startswith(prefix)]


def _reads(points) -> list:
    """Per read, its members' points (the golden stores them per member where they hold still)."""
    if isinstance(points, dict):
        return [[golden.decode(m) for m in r] for r in points["per_read"]]
    per_member = [[golden.decode(f) for f in p] if isinstance(p, list) else list(golden.decode(p)) for p in points]
    return [list(r) for r in zip(*per_member, strict=True)]


def _flash(case) -> bool:
    return case["watch"][0] != "b"


def _manim(case) -> tuple[list, list]:
    """Per read of the play (its frames, then the read after the clean-up): whether Manim draws the
    remover's object (a flash of some length; `b` at a fill opacity above 0), and `b`'s opacity."""
    run = case["runs"][0]
    style = golden.decode(run["style"])
    drawn, opacity = [], []
    for k, members in enumerate(_reads(run["points"])):
        pts = members[0]
        on, op = bool(run["present"][k][0]), float(style[k][0][3])
        extent = float(max(np.ptp(pts[:, 0]), np.ptp(pts[:, 1])))
        drawn.append(on and (extent > 1e-9 if _flash(case) else op > 1e-9))
        opacity.append(op if on else 0.0)
    return drawn, opacity


def _play(case, a, b):
    name = case["name"]
    if name.startswith("circumscribe top"):
        return P.Circumscribe(a, key="c")
    if name.startswith("circumscribe nested"):
        return P.AnimationGroup(P.Circumscribe(a, key="c"))
    if name.startswith("circumscribe squish"):
        return P.Circumscribe(a, rate_func=squish_rate_func(linear, 0, 0.5), key="c")
    if name.startswith("succession"):
        return P.Succession(P.Indicate(a), P.FadeOut(b), rate_func=smooth if "smooth" in name else linear)
    if name.startswith("parallel"):
        return Parallel(P.FadeIn(a, run_time=1.0 if "equal" in name else 2.0),
                        P.Succession(P.FadeOut(b, run_time=1.0)))
    if name.startswith("inexact, remover's group the longer"):
        return Parallel(P.Succession(Wait(0.1), P.FadeOut(b, run_time=0.2)), P.FadeIn(a, run_time=0.3))
    assert name.startswith("inexact, remover's group the shorter")
    return Parallel(P.Succession(P.FadeOut(b, run_time=0.3)), P.Succession(Wait(0.1), P.FadeIn(a, run_time=0.2)))


def _scene(case, clock: str) -> Scene:
    fps = case["fps"]
    s = Scene(fps=fps)
    if clock == "manim":
        s.frame_clock = "manim"
    a = P.Square(side_length=1.0).move_to([1.0, 0.5, 0.0])
    b = P.Square(side_length=1.0, fill_opacity=1.0).move_to([-1.5, -0.5, 0.0])
    a.node.key, b.node.key = "a", "b"
    s.add(a, b)
    s.timeline = Sequential(_play(case, a, b), Wait(1 / fps))
    return s


def _ours(case, clock: str, pld_ir) -> tuple[list, list]:
    """The build's reads at the same frames: frame k of the play, then the frame after it."""
    ev = golden.Evaluated(pld_ir.exe, _scene(case, clock), Path(pld_ir.tmp), name=clock)
    key = "c.frame" if _flash(case) else "b"
    by_id = {x["id"]: x for x in ev.nodes}
    drawn, opacity = [], []
    for k in range(case["runs"][0]["frames"] + 1):
        on, p = ev.visible(key, k), by_id[int(ev.ids[key])]["parent"]
        while p in by_id:  # drawn only where every node above it is
            on, p = on and bool(ev.frames[k][str(p)]["visible"]), by_id[p]["parent"]
        if _flash(case):
            lo, hi = ev.prop(key, "trim_start", k)[0], ev.prop(key, "trim_end", k)[0]
            drawn.append(on and hi - lo > 1e-9)
            opacity.append(0.0)
        else:
            op = float(ev.style(key, k)[3])
            drawn.append(on and op > 1e-9)
            opacity.append(op if on else 0.0)
    return drawn, opacity


def _differences(case, ours) -> list:
    """(read, what, Manim's, ours) wherever the two differ."""
    want_drawn, want_op = _manim(case)
    got_drawn, got_op = ours
    out = [(k, "drawn", w, g) for k, (w, g) in enumerate(zip(want_drawn, got_drawn, strict=True)) if w != g]
    if not _flash(case):
        out += [(k, "opacity", w, g) for k, (w, g) in enumerate(zip(want_op, got_op, strict=True)) if abs(w - g) > 1e-6]
    return out


ADMITTED = (_named("circumscribe top") + _named("circumscribe nested") + _named("circumscribe squish")
            + _named("succession") + _named("parallel equal"))
WIRED = [c for c in ADMITTED if not c["name"].startswith("circumscribe nested")]  # the nested one: next test


@pytest.mark.parametrize("case", ADMITTED, ids=lambda c: c["name"].split(":")[0])
def test_the_default_clock_admits_it_and_draws_what_manim_draws(case, pld_ir) -> None:
    assert _differences(case, _ours(case, "default", pld_ir)) == []


@pytest.mark.parametrize("case", _named("parallel longer"), ids=lambda c: c["name"].split(":")[0])
def test_a_sibling_outlasting_the_removers_group_is_refused_where_manim_shows_the_gap(case) -> None:
    """Manim's play runs the longest member's run time and cleans up at its end; the FadeOut
    ends at half of it, and Manim draws `b` faded until then (the row's predicate)."""
    with pytest.raises(NotImplementedError, match=GAP):
        _scene(case, "default").to_wire()


def test_the_play_top_compares_run_times_as_the_release_computes_them() -> None:
    """Manim's `AnimationGroup` sums its lags in float64 (composition.py:148-160): 0.1 + 0.2 is
    0.30000000000000004, above a sibling's 0.3, and its play is that long (the rows' run time,
    ten frames at 30 fps). The remover's group the longer is admitted; the shorter, where the
    rows show `b` faded for the play's last frame, is refused."""
    (longer,), (shorter,) = _named("inexact, remover's group the longer"), _named("inexact, remover's group the shorter")
    for case in (longer, shorter):
        assert case["runs"][0]["run_time"] == 0.1 + 0.2 and case["runs"][0]["frames"] == 10
    s = _scene(longer, "default")
    assert CO._manim_run_time(s.timeline.items[0].items[0]) == longer["runs"][0]["run_time"]
    s.to_wire()
    s = _scene(shorter, "default")
    assert CO._manim_run_time(s.timeline.items[0].items[0]) == 0.3 < shorter["runs"][0]["run_time"]
    with pytest.raises(NotImplementedError, match=GAP):
        s.to_wire()


MANIM_ADMITTED = [c for c in WIRED if not c["name"].startswith("circumscribe squish")] \
    + _named("inexact, remover's group the longer")


@pytest.mark.parametrize("case", MANIM_ADMITTED, ids=lambda c: c["name"].split(":")[0])
def test_manims_clock_admits_a_chain_under_linear_or_smooth_and_draws_what_manim_draws(case, pld_ir) -> None:
    assert _differences(case, _ours(case, "manim", pld_ir)) == []


@pytest.mark.parametrize("case", _named("parallel longer") + _named("inexact, remover's group the shorter"),
                         ids=lambda c: c["name"].split(":")[0])
def test_manims_clock_refuses_a_sibling_outlasting_the_removers_group(case) -> None:
    with pytest.raises(NotImplementedError, match=GAP):
        _scene(case, "manim").to_wire()


def test_a_squished_one_member_circumscribe_builds_on_the_default_clock_and_is_refused_on_manims() -> None:
    """Its row: the flash ends half-way and Manim draws it ended (nothing) until the clean-up.
    The default clock draws that (`test_the_default_clock_admits_it_and_draws_what_manim_draws`);
    Manim's clock hands the flash off half-way and would draw the frame restored from there,
    so it is refused by name: its rate is not linear or smooth."""
    (case,) = _named("circumscribe squish")
    _scene(case, "default").to_wire()
    with pytest.raises(NotImplementedError, match=r"ShowPassingFlash at .* inside the Circumscribe at .*" + GAP):
        _scene(case, "manim").to_wire()


def _lagged(case, clock: str, moved: bool) -> Scene:
    """`LaggedStart(Circumscribe(a), Circumscribe(b), Circumscribe(d), lag_ratio=0.5)` as the
    play (the rows' scene), or with `moved` the refusal's remedy: the three as plays of their own."""
    fps = case["fps"]
    s = Scene(fps=fps)
    if clock == "manim":
        s.frame_clock = "manim"
    a = P.Square(side_length=1.0).move_to([1.0, 0.5, 0.0])
    b = P.Square(side_length=1.0, fill_opacity=1.0).move_to([-1.5, -0.5, 0.0])
    d = P.Square(side_length=1.0).move_to([1.5, -1.5, 0.0])
    s.add(a, b, d)
    flashes = [P.Circumscribe(m, key=f"c{i}") for i, m in enumerate((a, b, d), 1)]
    s.timeline = Sequential(*flashes, Wait(1 / fps)) if moved else \
        Sequential(P.LaggedStart(*flashes, lag_ratio=0.5), Wait(1 / fps))
    return s


@pytest.mark.parametrize("clock", ["default", "manim"])
@pytest.mark.parametrize("case", _named("lagged circumscribes"), ids=lambda c: c["name"].split(":")[0])
def test_lagged_circumscribes_are_refused_and_their_remedy_builds(case, clock) -> None:
    """ap1-u5c01 S08b_TheAnswer's shape. Its rows: the flashes end at 1 s and 1.5 s of a 2 s play,
    and Manim draws each ended (nothing: `ShowPassingFlash._get_bounds` at alpha 1 is (1, 1)) from
    there to the play's end, restoring the frames only at the clean-up (the generator's predicate).
    No Circumscribe but the last is the LaggedStart's last member, and a LaggedStart is not on the
    closed list, so the default clock refuses it; the remedy, each Circumscribe a play of its own,
    builds as worded on either clock. Manim's clock refuses the nesting before it, by the clock's
    own refusal, whose remedy (the default clock) leads to this one."""
    if clock == "manim":
        match = r"LaggedStart at .* holds the Circumscribe at .*: this build does not yet draw this nesting under " \
                r"Manim's frame clock .* drop frame_clock=\"manim\"\."
    else:
        match = (r"ShowPassingFlash at .* inside the LaggedStart at .*" + GAP + r".*To build: take Circumscribe at "
                 r".*, Circumscribe at .* and Circumscribe at .* out of the LaggedStart at .* each as a play of its own")
    with pytest.raises(NotImplementedError, match=match):
        _lagged(case, clock, moved=False).to_wire()
    _lagged(case, clock, moved=True).to_wire()
