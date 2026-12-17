"""Golden: a restoring remover that the structure ends with the play, through the pinned release's own scene loop
(C3 V3, for the clean-up refusal's structural admission, `Compiler._ends_the_play`). Runs under the pinned
release's venv, never in a test:

    <pinned venv>/bin/python -I tests/parity/generators/clean_up_single.py

Manim runs every member's `clean_up_from_scene` when the play ends (`AnimationGroup.clean_up_from_scene`); a
member that finishes before then stays in the play as it left it. `Succession.interpolate` hands off only when
`rate_func(alpha) * max_end_time` reaches the active member's end, so under linear or smooth the last member is
still unfinished at the play's last frame and `finish()` ends it when the play does: no frame falls between the
remover's end and the clean-up. The cases hold that for

- a default `Circumscribe` (a `Succession` of one `ShowPassingFlash`, whose clean-up removes the frame and leaves
  it whole), played at top level and inside a one-member `AnimationGroup`;
- `Succession(Indicate(a), FadeOut(b))` at top level, under `linear` and under `smooth`;

- a play of two animations (`Scene.play` runs `max(run_time)` and cleans up at its end, `Scene.get_run_time`):
  `FadeIn(a)` beside `Succession(FadeOut(b))` of equal length (no gap), and of twice its length (the gap: `b`
  faded from the FadeOut's end to the play's);

each at 15, 30 and 60 fps; at 30 fps, two plays whose lengths differ only in float64 (Manim's 0.1 + 0.2 against
0.3), the remover's group the longer (no gap) and the shorter (a gap of one frame); and, as evidence of the case
the rule refuses, a top-level Circumscribe under `squish_rate_func(linear, 0, 0.5)`, where the flash ends at half
the play and Manim draws it ended (nothing) until the clean-up; at 30 and 60 fps, a `LaggedStart` of three
default Circumscribes at lag 0.5 (ap1-u5c01 S08b_TheAnswer's shape, refused too), where each flash but the last
ends before the play and Manim draws it ended until the clean-up.

Each case watches the remover's object (the flash's frame, or `b`) and records, per read, its points, style and
presence (`_scene_loop.record` with `clock`). Each `expect` was stated before the cases were first recorded, save
that the first read of a flash (alpha 0, an empty partial) was read off the release.
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import manim  # noqa: E402
from _golden import write  # noqa: E402
from _scene_loop import record  # noqa: E402

LINE = "C3 V3: the clean-up refusal admits a restoring remover the structure ends with the play"


def circ_squish(m):
    """`Circumscribe(m, rate_func=squish_rate_func(linear, 0, 0.5))` (a rate of a rate has no program form)."""
    return manim.Circumscribe(m, rate_func=manim.rate_functions.squish_rate_func(manim.rate_functions.linear, 0, 0.5))


EXTRA = {"CircSquish": circ_squish}
FRAME = "c.animations.0.mobject"  # the flash's frame (the Circumscribe's own group is empty: it leaves a remover out)
SUBJECTS = [["new", "a", "Square", {"side_length": 1.0}], ["do", "a", "move_to", [{"point": [1.0, 0.5, 0.0]}]],
            ["new", "b", "Square", {"side_length": 1.0, "fill_opacity": 1.0}],
            ["do", "b", "move_to", [{"point": [-1.5, -0.5, 0.0]}]]]


def extent(r, p, name, k) -> float:
    x0, y0, x1, y1 = r.box(p, name, k)
    return max(x1 - x0, y1 - y0)


def ok(**conds):
    bad = [k for k, v in conds.items() if not v]
    return True if not bad else "fails: " + ", ".join(bad)


def drawn_through(r):
    """The frame is in the play at every frame read and drawn (a flash of some length) at each after the first
    (alpha 0 draws an empty partial), the last included, and gone after."""
    pres = r.present(0, FRAME)
    n = len(pres) - 1
    return ok(present=all(pres[:n]), gone=not pres[n],
              drawn=all(extent(r, 0, FRAME, k) > 1e-9 for k in range(1, n)))


def fading_through(r):
    """`b` is in the play at every frame read, still drawn (fill opacity above 0) at the last, and gone after."""
    pres, op = r.present(0, "b"), r.opacity(0, "b")
    n = len(pres) - 1
    return ok(present=all(pres[:n]), gone=not pres[n], drawn_last=op[n - 1] > 0.0)


def ended_half_way(r):
    """Under the squish the flash ends at half the play: drawn early on, nothing (an empty partial) from the read
    whose alpha reaches 1 to the play's last frame, and gone after the clean-up."""
    pres = r.present(0, FRAME)
    n = len(pres) - 1
    late = [k for k in range(n) if k / n >= 0.5]
    early = [k for k in range(1, n) if (k / n) * 2 * 1.3 < 1.0]
    return ok(present=all(pres[:n]), gone=not pres[n], late=bool(late),
              empty_late=all(extent(r, 0, FRAME, k) <= 1e-9 for k in late),
              drawn_early=all(extent(r, 0, FRAME, k) > 1e-9 for k in early))


def unfinished_by_a_hair(r):
    """The play is 0.30000000000000004 s, ten frames at 30 fps; at the last (t = 0.3) the Succession's time is 0.3,
    short of the FadeOut's end, so it is still the active member at alpha (0.3 - 0.1) / 0.2 = 0.9999999999999998:
    `b` drawn at a fill opacity within 1e-9 of 0 (read off the release: the float of 1 - alpha), gone after."""
    pres, op = r.present(0, "b"), r.opacity(0, "b")
    n = len(pres) - 1
    return ok(present=all(pres[:n]), gone=not pres[n], ten=n == 10, hair=abs(op[n - 1]) <= 1e-9)


def faded_before_the_end(after: float, fps: int):
    """`b` in the play at every frame read, at fill opacity 0 from `after` seconds to the play's last frame (its
    FadeOut ended, the clean-up not yet run: the gap), and gone after."""
    def expect(r):
        pres, op = r.present(0, "b"), r.opacity(0, "b")
        n = len(pres) - 1
        late = [k for k in range(n) if k / fps >= after - 1e-9]
        return ok(present=all(pres[:n]), gone=not pres[n], late=bool(late), faded=all(op[k] <= 1e-12 for k in late))
    return expect


FLASHES = [f"c{i}.animations.0.mobject" for i in (1, 2, 3)]


def lagged_flashes_end_empty(fps: int):
    """`LaggedStart(Circumscribe(a), Circumscribe(b), Circumscribe(d), lag_ratio=0.5)`: the flashes run [0, 1],
    [0.5, 1.5] and [1, 2] of a play of 2 s. Each frame is in the play at every frame read and gone after the
    clean-up; drawn strictly inside its own run; and drawn as nothing (alpha 1: `ShowPassingFlash._get_bounds`
    gives (1, 1), an empty partial) from its own end to the play's last frame, the restore only at the clean-up.
    Reads within 1e-9 s of a flash's start or end are left out."""
    def expect(r):
        n = len(r.present(0, FLASHES[0])) - 1
        conds = {"frames": n == 2 * fps}
        for i, name in enumerate(FLASHES):
            pres, start, end = r.present(0, name), 0.5 * i, 0.5 * i + 1.0
            inside = [k for k in range(n) if start + 1e-9 < k / fps < end - 1e-9]
            after = [k for k in range(n) if k / fps > end + 1e-9]
            conds[f"present{i}"] = all(pres[:n])
            conds[f"gone{i}"] = not pres[n]
            conds[f"drawn{i}"] = bool(inside) and all(extent(r, 0, name, k) > 1e-9 for k in inside)
            conds[f"empty_after{i}"] = all(extent(r, 0, name, k) <= 1e-9 for k in after)
            conds[f"gap{i}"] = bool(after) == (i < 2)
        return ok(**conds)
    return expect


def case(name, steps, play, watch, expect, fps, **kw):
    plays = [play] if isinstance(play, list) else [[play]]
    return {"name": name, "line": LINE, "steps": SUBJECTS + steps, "plays": plays,
            "watch": watch if isinstance(watch, list) else [watch],
            "add": ["a", "b"], "expect": expect, "fps": fps, "clock": True, **kw}


CASES = []
for fps in (15, 30, 60):
    CASES.append(case(f"circumscribe top, {fps} fps", [["new", "c", "Circumscribe", "$a"]], "c", FRAME,
                      drawn_through, fps))
    CASES.append(case(f"circumscribe nested, {fps} fps: AnimationGroup(Circumscribe(a))",
                      [["new", "c", "Circumscribe", "$a"], ["new", "g", "AnimationGroup", "$c"]], "g", FRAME,
                      drawn_through, fps))
    for rate in ("linear", "smooth"):
        CASES.append(case(f"succession {rate}, {fps} fps: Succession(Indicate(a), FadeOut(b))",
                          [["new", "rf", f"rate_{rate}"], ["new", "i", "Indicate", "$a"], ["new", "f", "FadeOut", "$b"],
                           ["new", "s", "Succession", "$i", "$f", {"rate_func": "$rf"}]], "s", "b",
                          fading_through, fps))
    for side, expect in ((1.0, fading_through), (2.0, faded_before_the_end(1.0, fps))):
        CASES.append(case(f"parallel {'equal' if side == 1.0 else 'longer'}, {fps} fps: "
                          f"play(FadeIn(a, run_time={side:g}), Succession(FadeOut(b, run_time=1)))",
                          [["new", "i", "FadeIn", "$a", {"run_time": side}],
                           ["new", "f", "FadeOut", "$b", {"run_time": 1.0}], ["new", "s", "Succession", "$f"]],
                          ["i", "s"], "b", expect, fps))
# Inexact sums at 30 fps: Manim's 0.1 + 0.2 is 0.30000000000000004 (AnimationGroup's float64 accumulate), above 0.3.
CASES.append(case("inexact, remover's group the longer, 30 fps: play(Succession(Wait(0.1), FadeOut(b, run_time=0.2)), "
                  "FadeIn(a, run_time=0.3))",
                  [["new", "w", "Wait", {"run_time": 0.1}], ["new", "f", "FadeOut", "$b", {"run_time": 0.2}],
                   ["new", "s", "Succession", "$w", "$f"], ["new", "i", "FadeIn", "$a", {"run_time": 0.3}]],
                  ["s", "i"], "b", unfinished_by_a_hair, 30))
CASES.append(case("inexact, remover's group the shorter, 30 fps: play(Succession(FadeOut(b, run_time=0.3)), "
                  "Succession(Wait(0.1), FadeIn(a, run_time=0.2)))",
                  [["new", "f", "FadeOut", "$b", {"run_time": 0.3}], ["new", "s", "Succession", "$f"],
                   ["new", "w", "Wait", {"run_time": 0.1}], ["new", "i", "FadeIn", "$a", {"run_time": 0.2}],
                   ["new", "t", "Succession", "$w", "$i"]], ["s", "t"], "b", faded_before_the_end(0.3, 30), 30))
CASES.append(case("circumscribe squish, 30 fps: Circumscribe(a, rate_func=squish_rate_func(linear, 0, 0.5))",
                  [["new", "c", "CircSquish", "$a"]], "c", FRAME, ended_half_way, 30, extra=EXTRA))
# ap1-u5c01 S08b_TheAnswer's shape, which the rule refuses (the first two flashes are not the group's last member).
for fps in (30, 60):
    CASES.append(case(f"lagged circumscribes, {fps} fps: LaggedStart(Circumscribe(a), Circumscribe(b), "
                      "Circumscribe(d), lag_ratio=0.5)",
                      [["new", "d", "Square", {"side_length": 1.0}],
                       ["do", "d", "move_to", [{"point": [1.5, -1.5, 0.0]}]],
                       ["new", "c1", "Circumscribe", "$a"], ["new", "c2", "Circumscribe", "$b"],
                       ["new", "c3", "Circumscribe", "$d"],
                       ["new", "g", "LaggedStart", "$c1", "$c2", "$c3", {"lag_ratio": 0.5}]], "g", FLASHES,
                      lagged_flashes_end_empty(fps), fps, add=["a", "b", "d"]))

if __name__ == "__main__":
    out = write("clean_up_single", [record(**c) for c in CASES], __file__)
    print(f"{out.name}: {len(CASES)} cases, {out.stat().st_size} bytes")
