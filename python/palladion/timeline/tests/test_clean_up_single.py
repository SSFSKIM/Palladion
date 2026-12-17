"""The clean-up refusal's structural admission (`Compiler._ends_the_play`) against the pinned
release's rows (`tests/parity/goldens/clean_up_single.json`, recorded on palladion-cpu by
`tests/parity/generators/clean_up_single.py`): a default Circumscribe at top level and in a
one-member AnimationGroup, and `Succession(Indicate(a), FadeOut(b))` under linear and smooth,
each at 15, 30 and 60 fps. The build admits each on the default clock and draws what Manim
draws at every frame of the play and after its clean-up: the remover's object drawn while
Manim draws it, gone after (a gap would show the restored object drawn where Manim draws the
ended one). Manim's frame clock admits them only as `_CLEAN_UP_ADMITS_ON_MANIM_CLOCK` says;
its rows are compared with that admission forced on."""

from __future__ import annotations

from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests import golden
from palladion.rate import linear, smooth, squish_rate_func
from palladion.timeline import Scene, Sequential, Wait
from palladion.timeline import compile as CO

CASES = golden.load("clean_up_single")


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


def _scene(case, clock: str) -> Scene:
    fps = case["fps"]
    s = Scene(fps=fps)
    if clock == "manim":
        s.frame_clock = "manim"
    a = P.Square(side_length=1.0).move_to([1.0, 0.5, 0.0])
    b = P.Square(side_length=1.0, fill_opacity=1.0).move_to([-1.5, -0.5, 0.0])
    a.node.key, b.node.key = "a", "b"
    s.add(a, b)
    name = case["name"]
    if name.startswith("circumscribe top"):
        play = P.Circumscribe(a, key="c")
    elif name.startswith("circumscribe nested"):
        play = P.AnimationGroup(P.Circumscribe(a, key="c"))
    elif name.startswith("circumscribe squish"):
        play = P.Circumscribe(a, rate_func=squish_rate_func(linear, 0, 0.5), key="c")
    else:
        play = P.Succession(P.Indicate(a), P.FadeOut(b), rate_func=smooth if "smooth" in name else linear)
    s.timeline = Sequential(play, Wait(1 / fps))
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


ADMITTED = [c for c in CASES if not c["name"].startswith("circumscribe squish")]


@pytest.mark.parametrize("case", ADMITTED, ids=lambda c: c["name"].split(":")[0])
def test_the_default_clock_admits_it_and_draws_what_manim_draws(case, pld_ir) -> None:
    assert _differences(case, _ours(case, "default", pld_ir)) == []


@pytest.mark.parametrize("case", ADMITTED, ids=lambda c: c["name"].split(":")[0])
def test_manims_clock_admits_it_only_as_its_rows_show(case, pld_ir, monkeypatch) -> None:
    if not CO._CLEAN_UP_ADMITS_ON_MANIM_CLOCK:
        with pytest.raises(NotImplementedError, match="Between the two, the picture may differ"):
            _scene(case, "manim").to_wire()
    monkeypatch.setattr(CO, "_CLEAN_UP_ADMITS_ON_MANIM_CLOCK", True)
    assert _differences(case, _ours(case, "manim", pld_ir)) == []


@pytest.mark.parametrize("clock", ["default", "manim"])
def test_a_squished_circumscribe(clock, pld_ir, monkeypatch) -> None:
    (case,) = [c for c in CASES if c["name"].startswith("circumscribe squish")]
    monkeypatch.setattr(CO, "_CLEAN_UP_ADMITS_ON_MANIM_CLOCK", True)
    try:
        diffs = _differences(case, _ours(case, clock, pld_ir))
    except NotImplementedError as e:
        diffs = ["refused", str(e)[:300]]
    assert diffs == [], diffs
