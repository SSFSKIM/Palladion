"""How the pinned Manim CE 0.20.1 calls updaters across plays, waits and the body between them (C3 V10,
`goldens/updater_calls.json`, made by `generators/updater_calls.py`). V5's head 2 (C1-C7), M1's stage 1 of the
stepped bake and the AD18 lifecycle page's acceptance 7 port these behaviours; their tests read this golden.

The grammar of cases is fixed here, not read from the file: each case's row of V10's golden-gaps list, its name,
its scene items (`P`, a play; `W`, a wait, static where the release freezes it), the handles without a `dt`
parameter, and its calls in run notation, one line per run:

    <frames> <item> <place>: <handle>@<role>, ...

`<frames>` is `a` or `a-b`, the frames the run's calls fall before (each frame in the range gets the whole list, in
order); `<item>` and `<place>` are the golden's (`call_fields` in the generator's docstring); `M.` and `F.` stand
for `_MethodAnimation.` and `FadeOut.`. The dt of each call is not written: it is NaN for a handle without `dt`,
the frame's step in its item's time progression for `update_to_time` (Manim's `t - last_t` over
`np.arange(0, run_time, 1 / fps)`, 0 on the item's first frame), and 0 at every other place. So the call lists are
asserted exactly, dt bit for bit, and the tests after them sample the behaviours the heads rely on, each by a
reading a wrong recording would fail (the mutation each one catches is named in its docstring).
"""
from __future__ import annotations

import base64
import hashlib
import json
from dataclasses import dataclass
from pathlib import Path

import numpy as np
import pytest

HERE = Path(__file__).resolve().parent
GOLDEN = json.loads((HERE / "goldens" / "updater_calls.json").read_text())
FPS = 30
STEP = 1 / 64  # what the generator's counting updaters add to x per call, beside dt
COLUMNS = ["cx", "cy", "cz", "width", "height", "fill_r", "fill_g", "fill_b", "fill_a",
           "stroke_r", "stroke_g", "stroke_b", "stroke_a", "stroke_width", "in_family"]
CALL_FIELDS = ["frame", "item", "place", "handle", "role", "dt", "value"]
ALIASES = (("M.", "_MethodAnimation."), ("F.", "FadeOut."))


def decode(v) -> np.ndarray:
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])


@dataclass(frozen=True)
class Item:
    kind: str
    run_time: float
    static: bool = False

    @property
    def times(self) -> np.ndarray:
        return np.arange(0, self.run_time, 1 / FPS)

    @property
    def frames(self) -> int:
        """A static wait freezes `int(duration / dt)` frames (`freeze_current_frame`); anything else steps
        `np.arange(0, run_time, 1 / fps)`."""
        return int(self.run_time / (1 / FPS)) if self.static else len(self.times)


def P(run_time: float) -> Item:
    return Item("play", run_time)


def W(run_time: float, static: bool = False) -> Item:
    return Item("wait", run_time, static)


@dataclass(frozen=True)
class Case:
    row: int
    name: str
    items: tuple
    no_dt: tuple
    calls: str

    @property
    def starts(self) -> list[int]:
        out, f = [], 0
        for it in self.items:
            out.append(f)
            f += it.frames
        return out

    def expected(self) -> list[tuple]:
        """(frame, item, place, handle, role, dt) per call, expanded from the run notation."""
        out = []
        for line in self.calls.strip().splitlines():
            head, entries = line.strip().split(": ", 1)
            frames, item, place = head.split(" ")
            a, _, b = frames.partition("-")
            item = float(item)
            for f in range(int(a), int(b or a) + 1):
                for entry in entries.split(", "):
                    handle, role = entry.split("@")
                    for short, full in ALIASES:
                        if role.startswith(short):
                            role = full + role[len(short):]
                    out.append((float(f), item, place, handle, role, self.dt(f, item, place, handle)))
        return out

    def dt(self, frame: int, item: float, place: str, handle: str) -> float:
        if handle in self.no_dt:
            return float("nan")
        if place != "update_to_time":
            return 0.0
        i = int(item)
        t, j = self.items[i].times, frame - self.starts[i]
        return float(t[j] - (t[j - 1] if j else 0))


GRAMMAR = [
    Case(1, 'dt-off-scene: the only dt updater on an object off the scene; a 0.52 s wait',
         (P(0.2), W(0.52, static=True), P(0.2),), ('plain',), """
        0-5 0 update_to_time: plain@original
        6 0 play_internal: plain@original
        21-26 2 update_to_time: plain@original
        27 2 play_internal: plain@original
    """),
    Case(1, "control: the dt updater on the scene's object; a 0.52 s wait",
         (P(0.2), W(0.52), P(0.2),), ('plain',), """
        0-5 0 update_to_time: plain@original, tick@original
        6 0 play_internal: plain@original, tick@original
        6 1 compile_animation_data: plain@original, tick@original
        6-21 1 update_to_time: plain@original, tick@original
        22 1 play_internal: plain@original, tick@original
        22-27 2 update_to_time: plain@original, tick@original
        28 2 play_internal: plain@original, tick@original
    """),
    Case(2, 'dt-faded-out: the dt holder faded out and removed; a 0.52 s wait',
         (P(0.2), W(0.52, static=True), P(0.2),), ('plain',), """
        0-5 0 update_to_time: plain@F.starting_mobject, tick@F.starting_mobject, plain@F.target_mobject, tick@F.target_mobject, plain@F.target_copy, tick@F.target_copy
        6 0 finish: plain@original, tick@original
    """),
    Case(3, 'boundary counts: static',
         (P(0.2), W(0.2, static=True), P(0.2),), ('plain',), """
        0-5 0 update_to_time: plain@original
        6 0 play_internal: plain@original
        12-17 2 update_to_time: plain@original
        18 2 play_internal: plain@original
    """),
    Case(3, 'boundary counts: non-static',
         (P(0.2), W(0.2), P(0.2),), ('plain',), """
        0-5 0 update_to_time: plain@original, tick@original
        6 0 play_internal: plain@original, tick@original
        6 1 compile_animation_data: plain@original, tick@original
        6-11 1 update_to_time: plain@original, tick@original
        12 1 play_internal: plain@original, tick@original
        12-17 2 update_to_time: plain@original, tick@original
        18 2 play_internal: plain@original, tick@original
    """),
    Case(3, 'boundary counts: static after a play that leaves no time-based updater',
         (P(0.2), W(0.2, static=True), P(0.2),), ('plain',), """
        0-5 0 update_to_time: tick@F.starting_mobject, tick@F.target_mobject, tick@F.target_copy, plain@original
        6 0 finish: tick@original
        6 0 play_internal: plain@original
        12-17 2 update_to_time: plain@original
        18 2 play_internal: plain@original
    """),
    Case(4, 'body op: d.remove_updater, without the keeper, then a wait',
         (P(0.1), W(0.1, static=True),), (), """
        0-2 0 update_to_time: step@M.starting_mobject, step@M.target_mobject, step@M.target_copy
        3 0 finish: step@original
        3 0 play_internal: step@original
    """),
    Case(4, 'body op: d.remove_updater, without the keeper, then a FadeIn',
         (P(0.1), P(0.1),), (), """
        0-2 0 update_to_time: step@M.starting_mobject, step@M.target_mobject, step@M.target_copy
        3 0 finish: step@original
        3 0 play_internal: step@original
    """),
    Case(4, 'body op: d.remove_updater, with the keeper, then a wait',
         (P(0.1), W(0.1),), (), """
        0-2 0 update_to_time: step@M.starting_mobject, step@M.target_mobject, step@M.target_copy, keeper@original
        3 0 finish: step@original
        3 0 play_internal: step@original, keeper@original
        3 1 compile_animation_data: keeper@original
        3-5 1 update_to_time: keeper@original
        6 1 play_internal: keeper@original
    """),
    Case(4, 'body op: d.remove_updater, with the keeper, then a FadeIn',
         (P(0.1), P(0.1),), (), """
        0-2 0 update_to_time: step@M.starting_mobject, step@M.target_mobject, step@M.target_copy, keeper@original
        3 0 finish: step@original
        3 0 play_internal: step@original, keeper@original
        3-5 1 update_to_time: keeper@original
        6 1 play_internal: keeper@original
    """),
    Case(4, 'body op: d.clear_updaters, without the keeper, then a wait',
         (P(0.1), W(0.1, static=True),), (), """
        0-2 0 update_to_time: step@M.starting_mobject, step@M.target_mobject, step@M.target_copy
        3 0 finish: step@original
        3 0 play_internal: step@original
    """),
    Case(4, 'body op: d.clear_updaters, without the keeper, then a FadeIn',
         (P(0.1), P(0.1),), (), """
        0-2 0 update_to_time: step@M.starting_mobject, step@M.target_mobject, step@M.target_copy
        3 0 finish: step@original
        3 0 play_internal: step@original
    """),
    Case(4, 'body op: d.clear_updaters, with the keeper, then a wait',
         (P(0.1), W(0.1),), (), """
        0-2 0 update_to_time: step@M.starting_mobject, step@M.target_mobject, step@M.target_copy, keeper@original
        3 0 finish: step@original
        3 0 play_internal: step@original, keeper@original
        3 1 compile_animation_data: keeper@original
        3-5 1 update_to_time: keeper@original
        6 1 play_internal: keeper@original
    """),
    Case(4, 'body op: d.clear_updaters, with the keeper, then a FadeIn',
         (P(0.1), P(0.1),), (), """
        0-2 0 update_to_time: step@M.starting_mobject, step@M.target_mobject, step@M.target_copy, keeper@original
        3 0 finish: step@original
        3 0 play_internal: step@original, keeper@original
        3-5 1 update_to_time: keeper@original
        6 1 play_internal: keeper@original
    """),
    Case(4, 'body op: d.add_updater, without the keeper, then a wait',
         (P(0.1), W(0.1),), (), """
        3 1 compile_animation_data: step@original
        3-5 1 update_to_time: step@original
        6 1 play_internal: step@original
    """),
    Case(4, 'body op: d.add_updater, without the keeper, then a FadeIn',
         (P(0.1), P(0.1),), (), """
        3-5 1 update_to_time: step@original
        6 1 play_internal: step@original
    """),
    Case(4, 'body op: d.add_updater, with the keeper, then a wait',
         (P(0.1), W(0.1),), (), """
        0-2 0 update_to_time: keeper@original
        3 0 play_internal: keeper@original
        3 1 compile_animation_data: step@original, keeper@original
        3-5 1 update_to_time: step@original, keeper@original
        6 1 play_internal: step@original, keeper@original
    """),
    Case(4, 'body op: d.add_updater, with the keeper, then a FadeIn',
         (P(0.1), P(0.1),), (), """
        0-2 0 update_to_time: keeper@original
        3 0 play_internal: keeper@original
        3-5 1 update_to_time: step@original, keeper@original
        6 1 play_internal: step@original, keeper@original
    """),
    Case(5, 'attach: before the first play',
         (P(0.2), P(0.2),), ('plain',), """
        0-5 0 update_to_time: plain@original
        6 0 play_internal: plain@original
        6-11 1 update_to_time: plain@original
        12 1 play_internal: plain@original
    """),
    Case(5, 'attach: between plays, then a play',
         (P(0.2), P(0.2),), ('plain',), """
        6-11 1 update_to_time: plain@original
        12 1 play_internal: plain@original
    """),
    Case(5, 'attach: between plays, then a non-static wait',
         (P(0.2), W(0.2), P(0.2),), (), """
        6 1 compile_animation_data: tick@original
        6-11 1 update_to_time: tick@original
        12 1 play_internal: tick@original
        12-17 2 update_to_time: tick@original
        18 2 play_internal: tick@original
    """),
    Case(5, 'attach: between plays, then a static wait',
         (P(0.2), W(0.2, static=True), P(0.2),), ('plain',), """
        12-17 2 update_to_time: plain@original
        18 2 play_internal: plain@original
    """),
    Case(6, 'attach set_x where the ending play shifts x: dt',
         (P(0.2), W(0.2), P(0.2),), (), """
        6 1 compile_animation_data: set_x@original
        6-11 1 update_to_time: set_x@original
        12 1 play_internal: set_x@original
        12-17 2 update_to_time: set_x@original
        18 2 play_internal: set_x@original
    """),
    Case(6, 'attach set_x where the ending play shifts x: no dt',
         (P(0.2), W(0.2, static=True), P(0.2),), ('set_x',), """
        12-17 2 update_to_time: set_x@original
        18 2 play_internal: set_x@original
    """),
    Case(7, 'suspend and resume a two-level holder between plays: waits',
         (P(0.1), W(0.1), W(0.1),), (), """
        0-2 0 update_to_time: P@original, C@original
        3 0 play_internal: P@original, C@original
        6 1.5 resume_updating: C@original, P@original, C@original
        6 2 compile_animation_data: P@original, C@original
        6-8 2 update_to_time: P@original, C@original
        9 2 play_internal: P@original, C@original
    """),
    Case(7, 'suspend and resume a two-level holder between plays: .animates',
         (P(0.1), P(0.1), P(0.1),), (), """
        0-2 0 update_to_time: P@original, C@original
        3 0 play_internal: P@original, C@original
        6 1.5 resume_updating: C@original, P@original, C@original
        6-8 2 update_to_time: P@original, C@original
        9 2 play_internal: P@original, C@original
    """),
    Case(7, 'suspend and resume a two-level holder between plays: a wait and an .animate',
         (P(0.1), W(0.1), P(0.1), W(0.1), P(0.1),), (), """
        0-2 0 update_to_time: P@original, C@original
        3 0 play_internal: P@original, C@original
        9 2.5 resume_updating: C@original, P@original, C@original
        9 3 compile_animation_data: P@original, C@original
        9-11 3 update_to_time: P@original, C@original
        12 3 play_internal: P@original, C@original
        12-14 4 update_to_time: P@original, C@original
        15 4 play_internal: P@original, C@original
    """),
    Case(7, 'suspend and resume a two-level holder between plays: the holder animated while suspended',
         (P(0.1), P(0.1), W(0.1),), (), """
        0-2 0 update_to_time: P@original, C@original
        3 0 play_internal: P@original, C@original
        6 1 finish: C@original, P@original, C@original
        6 1 play_internal: P@original, C@original
        6 1.5 resume_updating: C@original, P@original, C@original
        6 2 compile_animation_data: P@original, C@original
        6-8 2 update_to_time: P@original, C@original
        9 2 play_internal: P@original, C@original
    """),
    Case(8, 'call_updater=True between plays: static boundary, then a wait',
         (P(0.1), W(0.1, static=True), P(0.1),), ('f',), """
        3 0.5 add_updater: f@original
        6-8 2 update_to_time: f@original
        9 2 play_internal: f@original
    """),
    Case(8, 'call_updater=True between plays: static boundary, then a FadeIn',
         (P(0.1), P(0.1), P(0.1),), ('f',), """
        3 0.5 add_updater: f@original
        3-5 1 update_to_time: f@original
        6 1 play_internal: f@original
        6-8 2 update_to_time: f@original
        9 2 play_internal: f@original
    """),
    Case(8, 'call_updater=True between plays: non-static boundary, then a wait',
         (P(0.1), W(0.1), P(0.1),), (), """
        3 0.5 add_updater: f@original
        3 1 compile_animation_data: f@original
        3-5 1 update_to_time: f@original
        6 1 play_internal: f@original
        6-8 2 update_to_time: f@original
        9 2 play_internal: f@original
    """),
    Case(8, 'call_updater=True between plays: non-static boundary, then a FadeIn',
         (P(0.1), P(0.1), P(0.1),), (), """
        3 0.5 add_updater: f@original
        3-5 1 update_to_time: f@original
        6 1 play_internal: f@original
        6-8 2 update_to_time: f@original
        9 2 play_internal: f@original
    """),
    Case(9, 'follower: a counter and its follower',
         (P(0.1), W(0.1),), (), """
        0-2 0 update_to_time: counter@original, follower@original
        3 0 play_internal: counter@original, follower@original
        3 1 compile_animation_data: counter@original, follower@original
        3-5 1 update_to_time: counter@original, follower@original
        6 1 play_internal: counter@original, follower@original
    """),
    Case(9, 'follower: three handles',
         (P(0.1), W(0.1),), (), """
        0-2 0 update_to_time: counter@original, follower@original, follower2@original
        3 0 play_internal: counter@original, follower@original, follower2@original
        3 1 compile_animation_data: counter@original, follower@original, follower2@original
        3-5 1 update_to_time: counter@original, follower@original, follower2@original
        6 1 play_internal: counter@original, follower@original, follower2@original
    """),
    Case(9, 'follower: the follower listed first',
         (P(0.1), W(0.1),), (), """
        0-2 0 update_to_time: follower@original, counter@original
        3 0 play_internal: follower@original, counter@original
        3 1 compile_animation_data: follower@original, counter@original
        3-5 1 update_to_time: follower@original, counter@original
        6 1 play_internal: follower@original, counter@original
    """),
    Case(10, 'resume_counts: a single .animate on P; P and its child C each have a dt updater (two levels)',
         (P(0.1), P(0.1),), (), """
        0-2 0 update_to_time: P@M.starting_mobject, C@M.starting_mobject member, P@M.target_mobject, C@M.target_mobject member, P@M.target_copy, C@M.target_copy member
        3 0 finish: C@original, P@original, C@original
        3 0 play_internal: P@original, C@original
        3-5 1 update_to_time: P@original, C@original
        6 1 play_internal: P@original, C@original
    """),
    Case(10, 'resume_counts: the same with three levels (P > C > G)',
         (P(0.1), P(0.1),), (), """
        0-2 0 update_to_time: P@M.starting_mobject, C@M.starting_mobject member, G@M.starting_mobject member, P@M.target_mobject, C@M.target_mobject member, G@M.target_mobject member, P@M.target_copy, C@M.target_copy member, G@M.target_copy member
        3 0 finish: G@original, C@original, G@original, P@original, C@original, G@original
        3 0 play_internal: P@original, C@original, G@original
        3-5 1 update_to_time: P@original, C@original, G@original
        6 1 play_internal: P@original, C@original, G@original
    """),
    Case(10, 'resume_counts: AnimationGroup(P.animate.shift, C.animate.shift), P the parent of C',
         (P(0.1), P(0.1),), (), """
        1-2 0 update_to_time: P@M.target_mobject, C@M.target_mobject member, P@M.target_copy, C@M.target_copy member, C@M.target_mobject, C@M.target_copy
        3 0 finish: C@original, P@original, C@original, C@original, C@original, P@original, C@original, C@original, P@original, C@original, C@original
        3 0 play_internal: P@original, C@original, C@original
        3-5 1 update_to_time: P@original, C@original, C@original
        6 1 play_internal: P@original, C@original, C@original
    """),
    Case(10, 'resume_counts: Succession(P.animate.shift(RIGHT), P.animate.shift(UP)), each 0.1 s',
         (P(0.2), P(0.1),), (), """
        0-3 0 update_to_time: P@M.starting_mobject, C@M.starting_mobject member, P@M.target_mobject, C@M.target_mobject member, P@M.target_copy, C@M.target_copy member
        3 0 finish: C@original, P@original, C@original
        4-5 0 update_to_time: P@M.starting_mobject, C@M.starting_mobject member, P@M.target_mobject, C@M.target_mobject member, P@M.target_copy, C@M.target_copy member
        6 0 finish: C@original, P@original, C@original
        6 0 play_internal: P@original, C@original
        6-8 1 update_to_time: P@original, C@original
        9 1 play_internal: P@original, C@original
    """),
    Case(10, 'resume_counts: a single .animate on P with suspend_mobject_updating=False (two levels)',
         (P(0.1), P(0.1),), (), """
        0-2 0 update_to_time: P@M.starting_mobject, C@M.starting_mobject member, P@M.target_mobject, C@M.target_mobject member, P@M.target_copy, C@M.target_copy member, P@original, C@original
        3 0 play_internal: P@original, C@original
        3-5 1 update_to_time: P@original, C@original
        6 1 play_internal: P@original, C@original
    """),
    Case(10, 'resume_counts: a non-dt updater listed before a dt updater on one mobject P (no child)',
         (P(0.1), P(0.1),), ('P plain',), """
        0-2 0 update_to_time: P plain@M.starting_mobject, P dt@M.starting_mobject, P plain@M.target_mobject, P dt@M.target_mobject, P plain@M.target_copy, P dt@M.target_copy
        3 0 finish: P plain@original, P dt@original
        3 0 play_internal: P plain@original, P dt@original
        3-5 1 update_to_time: P plain@original, P dt@original
        6 1 play_internal: P plain@original, P dt@original
    """),
    Case(10, 'resume_counts: a non-dt updater listed before a dt updater on a holder P, whose child C has a dt updater; a single .animate on P',
         (P(0.1), P(0.1),), ('P plain',), """
        0-2 0 update_to_time: P plain@M.starting_mobject, P dt@M.starting_mobject, C@M.starting_mobject member, P plain@M.target_mobject, P dt@M.target_mobject, C@M.target_mobject member, P plain@M.target_copy, P dt@M.target_copy, C@M.target_copy member
        3 0 finish: C@original, P plain@original, P dt@original, C@original
        3 0 play_internal: P plain@original, P dt@original, C@original
        3-5 1 update_to_time: P plain@original, P dt@original, C@original
        6 1 play_internal: P plain@original, P dt@original, C@original
    """),
    Case(11, 'forked number: n += dt under FadeOut',
         (W(0.1), P(0.2), P(0.1),), (), """
        0 0 compile_animation_data: n@original
        0-2 0 update_to_time: n@original
        3 0 play_internal: n@original
        3-8 1 update_to_time: n@F.starting_mobject, n@F.target_mobject, n@F.target_copy
        9 1 finish: n@original
    """),
    Case(11, 'forked number: n += dt under .animate.shift',
         (W(0.1), P(0.2), W(0.1),), (), """
        0 0 compile_animation_data: n@original
        0-2 0 update_to_time: n@original
        3 0 play_internal: n@original
        3-8 1 update_to_time: n@M.starting_mobject, n@M.target_mobject, n@M.target_copy
        9 1 finish: n@original
        9 1 play_internal: n@original
        9 2 compile_animation_data: n@original
        9-11 2 update_to_time: n@original
        12 2 play_internal: n@original
    """),
    Case(12, "member of a suspended holder: AnimationGroup(Indicate(P), Succession(Indicate(C), Wait)), 0.3, 0.1 and 0.1 s: C resumed by its Indicate's finish while P's Indicate runs",
         (P(0.3), W(0.1),), (), """
        3 0 finish: C@original
        3-8 0 update_to_time: C@original, C@original
        9 0 finish: C@original, P@original, C@original, C@original, P@original, C@original, C@original, C@original, P@original, C@original, C@original
        9 0 play_internal: P@original, C@original, C@original
        9 1 compile_animation_data: P@original, C@original, C@original
        9-11 1 update_to_time: P@original, C@original, C@original
        12 1 play_internal: P@original, C@original, C@original
    """),
    Case(12, 'member of a suspended holder: ResumeUpdating(C, recursive=False) with P suspended, then a play of P with suspend_mobject_updating=False and a wait',
         (P(0.1), P(0.1), W(0.1),), (), """
        0-2 0 update_to_time: P@original, C@original
        3 0 play_internal: P@original, C@original
        3 0.5 resume_updating: C@original
        3-5 1 update_to_time: C@M.starting_mobject member, C@M.target_mobject member, C@M.target_copy member, C@original
        6 1 play_internal: C@original
        6 2 compile_animation_data: C@original
        6-8 2 update_to_time: C@original
        9 2 play_internal: C@original
    """),
    Case(12, 'member of a suspended holder: SuspendUpdating(P, recursive=False), a wait, ResumeUpdating(P, recursive=False), a wait: C never suspended',
         (P(0.1), W(0.1), W(0.1),), (), """
        0-2 0 update_to_time: P@original, C@original
        3 0 play_internal: P@original, C@original
        3 1 compile_animation_data: C@original
        3-5 1 update_to_time: C@original
        6 1 play_internal: C@original
        6 1.5 resume_updating: P@original
        6 2 compile_animation_data: P@original, C@original
        6-8 2 update_to_time: P@original, C@original
        9 2 play_internal: P@original, C@original
    """),
]
NAMES = [c.name for c in GRAMMAR]
VALUES = {  # per case, the sha256 of its calls' `value` vector as little-endian float64 bytes
    'dt-off-scene: the only dt updater on an object off the scene; a 0.52 s wait': "99bc3d02076a84940843ae4875aad21fa27ac3f70d9f13ab3856d1d7a8bf3139",
    "control: the dt updater on the scene's object; a 0.52 s wait": "93a2a2b8ae78f02caef74f98bd46e9769069091611ba2f45530a401abf6087e3",
    'dt-faded-out: the dt holder faded out and removed; a 0.52 s wait': "3b6f01eda16894ff0abd8a30163e599d2dba5a88fa4b2ec022488ceb78ff76c6",
    'boundary counts: static': "99bc3d02076a84940843ae4875aad21fa27ac3f70d9f13ab3856d1d7a8bf3139",
    'boundary counts: non-static': "58ab7ddd5dc28c20eb66eddeed190e51b9c9148ca70fec069974a4e62eb162a8",
    'boundary counts: static after a play that leaves no time-based updater': "b31a1e6c60c17286437eeb85d52850596b1c5d84d7eac1afec49b0111e7f50f7",
    'body op: d.remove_updater, without the keeper, then a wait': "f60184a22e04e5c5347a600d0b6ccf96e58363c27d3a6ed6711bcde4e321c7fc",
    'body op: d.remove_updater, without the keeper, then a FadeIn': "f60184a22e04e5c5347a600d0b6ccf96e58363c27d3a6ed6711bcde4e321c7fc",
    'body op: d.remove_updater, with the keeper, then a wait': "d1a85e088e55a48209e77d45b9bdbcb2c249be72c7c79e08a2e07342ef6f6359",
    'body op: d.remove_updater, with the keeper, then a FadeIn': "3741db4e5dbef4b753edc4a7a4fe494ed1c96df75b48549841d3286a35437662",
    'body op: d.clear_updaters, without the keeper, then a wait': "f60184a22e04e5c5347a600d0b6ccf96e58363c27d3a6ed6711bcde4e321c7fc",
    'body op: d.clear_updaters, without the keeper, then a FadeIn': "f60184a22e04e5c5347a600d0b6ccf96e58363c27d3a6ed6711bcde4e321c7fc",
    'body op: d.clear_updaters, with the keeper, then a wait': "d1a85e088e55a48209e77d45b9bdbcb2c249be72c7c79e08a2e07342ef6f6359",
    'body op: d.clear_updaters, with the keeper, then a FadeIn': "3741db4e5dbef4b753edc4a7a4fe494ed1c96df75b48549841d3286a35437662",
    'body op: d.add_updater, without the keeper, then a wait': "45634be5fa290477a008a8a81670acbe80bbd7d0f155b1dda1e70d7434ed9294",
    'body op: d.add_updater, without the keeper, then a FadeIn': "dcd4ae7807eaf33cc56dc0fd439560490259ecede26de6760d240fec68860f41",
    'body op: d.add_updater, with the keeper, then a wait': "a64f985629c10245b0c565450b7cc81f6171e8fe18f735684d0ad6f420bad6d1",
    'body op: d.add_updater, with the keeper, then a FadeIn': "6345b7ffc3e7be9f36f826048522515160c611a8020ab7f0b317527a9f7a1c70",
    'attach: before the first play': "99bc3d02076a84940843ae4875aad21fa27ac3f70d9f13ab3856d1d7a8bf3139",
    'attach: between plays, then a play': "fdbc3bc3d46d1af3ed55f3189af58385ba4a898c82f09f50895e9816683ea26d",
    'attach: between plays, then a non-static wait': "7e754d92ced6e4ff718b46cd4c7281d01e3a4ae16dfeb7d489327b46422d0afd",
    'attach: between plays, then a static wait': "fdbc3bc3d46d1af3ed55f3189af58385ba4a898c82f09f50895e9816683ea26d",
    'attach set_x where the ending play shifts x: dt': "21febaa40d4aa93a4144675a9f456ec4f3a1eba7b17ffcd601549b7791e538b9",
    'attach set_x where the ending play shifts x: no dt': "51cbe036d64dbad3a48056e57a773ccee7260d1a086271e6225f579e1bf126fb",
    'suspend and resume a two-level holder between plays: waits': "aba59c658fd4bcf8da57f408f15bd8a744310da6d9a2f272595abf528589ded7",
    'suspend and resume a two-level holder between plays: .animates': "0c4aae7d0ea90c477d3207a261f1f33f420ab2912be5c91dc49375643a389a68",
    'suspend and resume a two-level holder between plays: a wait and an .animate': "aff2cfbd34c76d4818b7dced5f1be0e85f8479cde5dc5dd57aef4d2d9d442b66",
    'suspend and resume a two-level holder between plays: the holder animated while suspended': "806159a7b1103d4482e3fca65149c8df1cf382cd49f22c2350cd4e06f3b91575",
    'call_updater=True between plays: static boundary, then a wait': "26f5275094e403f95a30bd3eb3ab700d7dd225ffa457805219e94117f00500a6",
    'call_updater=True between plays: static boundary, then a FadeIn': "5620f3a3440b76f9f1b988d8ede90682ab479db3ddffc956ee2c2a373222bb64",
    'call_updater=True between plays: non-static boundary, then a wait': "b45dd461ae97913ce88662da08f4b82f2e59e1548666e5e1043bfa0c7d6743c9",
    'call_updater=True between plays: non-static boundary, then a FadeIn': "6204d36a79e22e61b798c091696bb0674bbaf0af4f4c10707c253a6a8ca53cf0",
    'follower: a counter and its follower': "5dd9a09b2b89ed35bacad3abb1297f05444220b8edd96f86a12babea95aaa3ff",
    'follower: three handles': "fb20d437cc084b72c464d65682831a5b0356ff7a6bd0ac537c032f7f9716c098",
    'follower: the follower listed first': "6264053ba5e7281ce29910405880c389f62369c5ccc9ea6ab671003cd530070d",
    'resume_counts: a single .animate on P; P and its child C each have a dt updater (two levels)': "d227c86a1b462e6ede6232a29bde974beef447643a85fe714ad61910c9ebaf94",
    'resume_counts: the same with three levels (P > C > G)': "d7ebf6b6ba97389ea66b3634222305c0b31903311cf423a795e0a02272cc212b",
    'resume_counts: AnimationGroup(P.animate.shift, C.animate.shift), P the parent of C': "730b561eafc80b6645818eff85bae9528301dce2246e8642cf60177e71f27ded",
    'resume_counts: Succession(P.animate.shift(RIGHT), P.animate.shift(UP)), each 0.1 s': "270ccbcc15ce63365b1a97be64a3b18f6e5fde74d944a26703a885a732979f2b",
    'resume_counts: a single .animate on P with suspend_mobject_updating=False (two levels)': "3eb210ba55f1de2b0e8acb66b0aa6689ac24bda6fa2f0332f1c143e9c2b37c0b",
    'resume_counts: a non-dt updater listed before a dt updater on one mobject P (no child)': "d0dcf8ac9bd440469274d4784af52464fb8eb99dd08ad32dfaa7863677ce1547",
    'resume_counts: a non-dt updater listed before a dt updater on a holder P, whose child C has a dt updater; a single .animate on P': "474b351d13b349f2dc6578575387977531629a951401c216bc451221d6ebec4b",
    'forked number: n += dt under FadeOut': "6bdf2938237b08805d2af42a884fc69c833cad891efa3e05c65512e279af3ffc",
    'forked number: n += dt under .animate.shift': "a39e272ce41d3d172edb5199ea7aaed9a0a9951871970705abee0e50c376f862",
    "member of a suspended holder: AnimationGroup(Indicate(P), Succession(Indicate(C), Wait)), 0.3, 0.1 and 0.1 s: C resumed by its Indicate's finish while P's Indicate runs": "6a32b9c3c7826989f8268e513e271aa07645ed0ef714367a23782838f2b446d9",
    'member of a suspended holder: ResumeUpdating(C, recursive=False) with P suspended, then a play of P with suspend_mobject_updating=False and a wait': "45e16c21442f40b8e45eefe4029ed2e893ddfd0b8d0f57d65f8361ea3e883d4d",
    'member of a suspended holder: SuspendUpdating(P, recursive=False), a wait, ResumeUpdating(P, recursive=False), a wait: C never suspended': "2c76ff3a08c57e2ca6ff959ff5282538602aa516a3febf59d1396fc9f861283c",
}
CASES = {c["name"]: c for c in GOLDEN["cases"]}


def calls(name: str) -> list[tuple]:
    """The golden's calls of a case: (frame, item, place, handle, role, dt, value)."""
    c = CASES[name]["calls"]
    cols = [decode(c["frame"]), decode(c["item"]), c["place"], c["handle"], c["role"], decode(c["dt"]),
            decode(c["value"])]
    return [(float(f), float(i), p, h, r, float(d), float(v)) for f, i, p, h, r, d, v in zip(*cols, strict=True)]


def state(name: str, obj: str, column: str = "cx") -> tuple[list[str], np.ndarray, np.ndarray, np.ndarray]:
    """(phase, frame, item, values of `column`) of one watched object's rows."""
    c = CASES[name]
    cols = GOLDEN["columns"] + c.get("extra_columns", [])
    rows = decode(c["state"]["objects"][obj])
    return c["state"]["phase"], decode(c["state"]["frame"]), decode(c["state"]["item"]), rows[:, cols.index(column)]


def drawn(name: str, obj: str, frame: int, column: str = "cx") -> float:
    """The value a frame shows: the object's `frame`-phase row at that frame."""
    phase, frames, _, values = state(name, obj, column)
    (k,) = [k for k in range(len(phase)) if phase[k] == "frame" and frames[k] == frame]
    return float(values[k])


def at(name: str, handle: str, frame: int) -> list[str]:
    """The places of a handle's calls on its original that fall before `frame`."""
    return [c[2] for c in calls(name) if c[3] == handle and c[4] == "original" and c[0] == frame]


def test_header():
    assert GOLDEN["manim"] == "0.20.1"
    assert GOLDEN["generator"] == "tests/parity/generators/updater_calls.py"
    assert GOLDEN["columns"] == COLUMNS and GOLDEN["call_fields"] == CALL_FIELDS and GOLDEN["fps"] == FPS
    assert len(NAMES) == len(set(NAMES))


def test_the_golden_holds_exactly_the_grammar_in_order():
    """Catches a case dropped, added, renamed or moved, or one whose scene items changed."""
    assert [(c["row"], c["name"]) for c in GOLDEN["cases"]] == [(c.row, c.name) for c in GRAMMAR]
    assert sorted({c.row for c in GRAMMAR}) == list(range(1, 13))  # the golden-gaps list's rows, and row 12
    for c in GRAMMAR:
        got = [(k, float(decode(rt)[0])) for k, rt in CASES[c.name]["items"]]
        assert got == [(it.kind, it.run_time) for it in c.items], c.name


@pytest.mark.parametrize("case", GRAMMAR, ids=lambda c: c.name[:70])
def test_calls_exactly(case):
    """Counts, order, frames, items, places, handles, roles and dt of every call. Catches any change to the
    recording: a call lost or added, a place or role mislabelled, a frame off by one, a dt rounded, signed (-0.0) or
    taken from another clock."""
    got = calls(case.name)
    exp = case.expected()
    assert [c[:5] for c in got] == [e[:5] for e in exp]
    got_dt, exp_dt = np.array([c[5] for c in got], "<f8"), np.array([e[5] for e in exp], "<f8")
    assert np.isnan(got_dt).tolist() == np.isnan(exp_dt).tolist()  # NaN exactly where the handle has no dt
    keep = ~np.isnan(exp_dt)
    assert got_dt[keep].view("<u8").tolist() == exp_dt[keep].view("<u8").tolist()  # bit for bit


@pytest.mark.parametrize("case", GRAMMAR, ids=lambda c: c.name[:70])
def test_values_exactly(case):
    """The ordered vector of what each call wrote, pinned as the sha256 of its little-endian float64 bytes. Catches a
    value changed anywhere, a sign of zero included, in a case whose behaviour samples below do not read values."""
    v = CASES[case.name]["calls"]["value"]
    assert v["shape"] == [len(case.expected())]
    assert hashlib.sha256(base64.b64decode(v["f64le"])).hexdigest() == VALUES[case.name]


@pytest.mark.parametrize("case", GRAMMAR, ids=lambda c: c.name[:70])
def test_frames_writes_and_state_rows(case):
    """Each item's frames are Manim's count; a static wait is one frozen write of all its frames and any other
    item one write a frame; the state has a `frame` row per frame and an `after` row per item. Catches a static wait
    recorded as stepped (or the reverse), and state rows read off the frame grid."""
    c = CASES[case.name]
    exp_writes, phase, frames, items = [], [], [], []
    for i, (it, start) in enumerate(zip(case.items, case.starts)):
        exp_writes += [[start, it.frames]] if it.static else [[start + j, 1] for j in range(it.frames)]
        phase += ["frame"] * it.frames + ["after"]
        frames += list(range(start, start + it.frames)) + [start + it.frames]
        items += [i] * (it.frames + 1)
    assert decode(c["writes"]).astype(int).tolist() == exp_writes
    assert c["frames"] == sum(it.frames for it in case.items)
    assert c["state"]["phase"] == phase
    assert decode(c["state"]["frame"]).tolist() == frames and decode(c["state"]["item"]).tolist() == items
    width = len(COLUMNS) + len(c.get("extra_columns", []))
    for rows in c["state"]["objects"].values():
        r = decode(rows)
        assert r.shape == (len(phase), width) and np.isfinite(r[:, :len(COLUMNS)]).all()
        assert set(r[:, COLUMNS.index("in_family")].tolist()) <= {0.0, 1.0}


def test_boundary_counts_k2_k3_and_the_static_split():
    """Head 2 A4 / C3: a stateful updater without dt gets 2 calls at an ordinary boundary (the after-loop update and
    the next item's first frame), 3 before a non-static wait (its entry between them), and at a static wait one at
    the play's end and one on the next item's first frame, none between. Catches the wait's entry call lost or
    doubled, and a static wait that calls its updaters."""
    nonstatic, static = "boundary counts: non-static", "boundary counts: static"
    assert at(nonstatic, "plain", 6) == ["play_internal", "compile_animation_data", "update_to_time"]
    assert at(nonstatic, "plain", 12) == ["play_internal", "update_to_time"]
    assert at(static, "plain", 6) == ["play_internal"]
    assert [c for c in calls(static) if c[1] == 1] == []  # nothing during the static wait
    assert at(static, "plain", 12) == ["update_to_time"]
    left = "boundary counts: static after a play that leaves no time-based updater"  # splits the same way
    assert at(left, "plain", 6) == ["play_internal"] and at(left, "plain", 12) == ["update_to_time"]


def test_a_wait_is_static_when_its_only_dt_updater_is_off_the_scene():
    """Head 2 A1 (`clock.py`'s dt-off-scene and dt-faded-out): at 0.52 s a static wait freezes 15 frames and calls
    nothing, where one with a dt updater on the scene steps 16. Catches the off-scene or faded-out holder counted as
    on the scene (16 frames), and a wait length rounded to whole frames."""
    for name in ("dt-off-scene: the only dt updater on an object off the scene; a 0.52 s wait",
                 "dt-faded-out: the dt holder faded out and removed; a 0.52 s wait"):
        assert [6, 15] in decode(CASES[name]["writes"]).astype(int).tolist() and CASES[name]["frames"] == 27
        assert [c for c in calls(name) if c[1] == 1] == []
    control = "control: the dt updater on the scene's object; a 0.52 s wait"
    assert CASES[control]["frames"] == 28
    assert sum(1 for c in calls(control) if c[1] == 1 and c[3] == "tick" and c[2] == "update_to_time") == 16


def test_a_faded_out_holder_gets_its_finish_round_and_no_after_loop_round():
    """A remover's holder is resumed at `finish` (one round at dt 0) and removed by `clean_up_from_scene` before the
    after-loop update, so its boundary has one round, not two. Catches the after-loop round recorded on a removed
    object, and the removal read late."""
    name = "dt-faded-out: the dt holder faded out and removed; a 0.52 s wait"
    end = [c[2:6] for c in calls(name) if c[0] == 6]
    assert [e[:3] for e in end] == [("finish", "plain", "original"), ("finish", "tick", "original")]
    assert end[1][3] == 0.0
    phase, frames, _, on = state(name, "d", "in_family")
    assert {o for p, f, o in zip(phase, frames, on) if f >= 6} == {0.0}


def test_resume_gives_a_member_at_depth_k_k_plus_1_calls_at_dt_0():
    """AD18 acceptance 7 (`resume_counts.out`): `resume_updating` recurses and then updates the whole family, so at
    `finish` a member at depth k gets k + 1 calls, all at dt 0, innermost first; the same in the body. Catches resume
    recorded as one call per object, a member's calls folded into its parent's, and a non-zero dt there."""
    three = "resume_counts: the same with three levels (P > C > G)"
    fin = [(c[3], c[5]) for c in calls(three) if c[2] == "finish"]
    assert [h for h, _ in fin] == ["G", "C", "G", "P", "C", "G"] and {d for _, d in fin} == {0.0}
    two = "resume_counts: a single .animate on P; P and its child C each have a dt updater (two levels)"
    assert [c[3] for c in calls(two) if c[2] == "finish"] == ["C", "P", "C"]
    # a holder's updaters in list order inside each recursion level, the child's alone first (V5's family case)
    fam = "resume_counts: a non-dt updater listed before a dt updater on a holder P, whose child C has a dt updater; a single .animate on P"
    assert [c[3] for c in calls(fam) if c[2] == "finish"] == ["C", "P plain", "P dt", "C"]
    body = "suspend and resume a two-level holder between plays: waits"
    assert [(c[1], c[3], c[5]) for c in calls(body) if c[2] == "resume_updating"] == [
        (1.5, "C", 0.0), (1.5, "P", 0.0), (1.5, "C", 0.0)]


def test_boundary_calls_interleave_across_handles_round_by_round():
    """Head 2 C3 (binding) and M1's `Schedule.calls`: each round (a frame, the after-loop update, the wait's entry)
    calls every handle in the scene's list order, so a follower adds the counter's value of the same round, 2 + 3 + 4
    across a play's end, a wait's entry and its first frame. Catches a handle's boundary calls recorded as one block
    (the follower would add one value three times) and the scene's list order lost."""
    name = "follower: a counter and its follower"
    rounds = [c for c in calls(name) if (c[0], c[1]) in ((3, 0), (3, 1))]
    assert [(c[2], c[3]) for c in rounds] == [
        ("play_internal", "counter"), ("play_internal", "follower"),
        ("compile_animation_data", "counter"), ("compile_animation_data", "follower"),
        ("update_to_time", "counter"), ("update_to_time", "follower")]
    assert [c[6] for c in rounds if c[3] == "counter"] == pytest.approx([2.0, 3.0, 4.0], abs=1e-9)
    before = [c[6] for c in calls(name) if c[3] == "follower" and c[0] == 2]
    sums = before + [c[6] for c in rounds if c[3] == "follower"]
    assert np.diff(sums).tolist() == pytest.approx([2.0, 3.0, 4.0], abs=1e-9)
    # every round of each run: the follower's sum grows by its lead's value of the same round, or, listed before
    # its lead, of the round before (a's x is -2 before its first call)
    for name, lead, follow, first in (("follower: a counter and its follower", "counter", "follower", None),
                                      ("follower: three handles", "follower", "follower2", None),
                                      ("follower: the follower listed first", "counter", "follower", -2.0)):
        led = [c[6] for c in calls(name) if c[3] == lead]
        grew = np.diff([0.0] + [c[6] for c in calls(name) if c[3] == follow]).tolist()
        assert grew == pytest.approx(led if first is None else [first] + led[:-1], abs=1e-9), name


def test_a_body_removal_takes_effect_before_the_next_item():
    """Head 2 C3, the removal order (`boundary_ops_toy.py`): `remove_updater` and `clear_updaters` between two items
    keep the ending play's `finish` and after-loop calls and lose every call of the next item; `add_updater` gets the
    next item's first-frame call, and before a non-static wait its entry call first. Catches a body operation applied
    after the next item's entry, or before the ending play's after-loop update."""
    for op in ("remove_updater", "clear_updaters"):
        for keeper in ("without", "with"):
            for nxt in ("wait", "FadeIn"):
                name = f"body op: d.{op}, {keeper} the keeper, then a {nxt}"
                step = [(c[1], c[2]) for c in calls(name) if c[3] == "step" and c[4] == "original"]
                assert step == [(0.0, "finish"), (0.0, "play_internal")], name
    for keeper in ("without", "with"):
        wait = [c[2] for c in calls(f"body op: d.add_updater, {keeper} the keeper, then a wait") if c[3] == "step"]
        fade = [c[2] for c in calls(f"body op: d.add_updater, {keeper} the keeper, then a FadeIn") if c[3] == "step"]
        assert wait[:2] == ["compile_animation_data", "update_to_time"] and fade[0] == "update_to_time"


def test_call_updater_true_adds_exactly_one_call_at_its_instant():
    """Head 2 C7: `add_updater(f, call_updater=True)` between items makes one more call at its own instant (dt 0, or
    no dt for an updater without one), before every call of the next item. Catches `call_updater` ignored, its call
    recorded as part of the next item, and a second call."""
    for boundary in ("static", "non-static"):
        for nxt in ("wait", "FadeIn"):
            name = f"call_updater=True between plays: {boundary} boundary, then a {nxt}"
            got = calls(name)
            assert [c[:3] for c in got if c[2] == "add_updater"] == [(3.0, 0.5, "add_updater")]
            assert got[0][2] == "add_updater"  # the first call of all, before the next item's
            assert np.isnan(got[0][5]) if boundary == "static" else got[0][5] == 0.0
            # what the next item's first frame shows: the calls before it, this one included
            first = {("static", "wait"): 1, ("static", "FadeIn"): 2, ("non-static", "wait"): 3,
                     ("non-static", "FadeIn"): 2}[boundary, nxt]
            assert drawn(name, "d", 3) == pytest.approx(first * STEP, abs=1e-12)
    # the same attach without call_updater: one call fewer before the next item's first frame
    assert at("body op: d.add_updater, without the keeper, then a wait", "step", 3) == [
        "compile_animation_data", "update_to_time"]
    assert at("call_updater=True between plays: non-static boundary, then a wait", "f", 3) == [
        "add_updater", "compile_animation_data", "update_to_time"]


def test_the_first_frame_after_an_attach():
    """Head 2 A5 / C4, forms (1) and (2): the first drawn frame shows the calls made before it. At the scene's start
    and, for an updater attached between plays, before the next play, one (two at a boundary it was attached
    before); before a non-static wait, two (its entry and its first frame); before a static wait none,
    until the next play's first frame. Form (3)'s conflict: an updater attached where the ending play shifted x
    starts from the play's end. Catches state read before the frame's update, or after a later one."""
    assert drawn("attach: before the first play", "d", 0) == pytest.approx(STEP, abs=1e-12)
    # `attach_first_frame.out`: across two plays, attached before the first, 2 calls fall before frame 6 (the
    # after-loop update and the next play's first frame); attached between them, 1 (that first frame)
    assert at("attach: before the first play", "plain", 6) == ["play_internal", "update_to_time"]
    assert at("attach: between plays, then a play", "plain", 6) == ["update_to_time"]
    assert drawn("attach: before the first play", "d", 6) == pytest.approx(8 * STEP, abs=1e-12)
    assert drawn("attach: between plays, then a play", "d", 5) == 0.0
    assert drawn("attach: between plays, then a play", "d", 6) == pytest.approx(STEP, abs=1e-12)
    assert drawn("attach: between plays, then a non-static wait", "d", 6) == pytest.approx(2 * STEP, abs=1e-12)
    static = "attach: between plays, then a static wait"
    assert [drawn(static, "d", f) for f in range(6, 12)] == [0.0] * 6
    assert drawn(static, "d", 12) == pytest.approx(STEP, abs=1e-12)
    dt, no_dt = "attach set_x where the ending play shifts x: dt", "attach set_x where the ending play shifts x: no dt"
    assert drawn(dt, "d", 5) < 1.0  # the play's last frame, short of its end
    assert drawn(dt, "d", 6) == pytest.approx(1.0 + 2 * STEP, abs=1e-12)
    assert [drawn(no_dt, "d", f) for f in range(6, 12)] == pytest.approx([1.0] * 6, abs=1e-12)
    assert drawn(no_dt, "d", 12) == pytest.approx(1.0 + STEP, abs=1e-12)


def test_suspension_by_hand_between_plays():
    """Head 2 C7: after `suspend_updating()` a holder gets no call through the next items, though its dt updater
    keeps a wait non-static (stepped frames); `resume_updating()` calls at its own instant (k + 1 per member). A play
    of the suspended holder itself resumes it at its `finish`. Catches suspension recorded as removal (a static
    wait), calls leaking into a suspended item, and the play's resume lost."""
    waits = "suspend and resume a two-level holder between plays: waits"
    assert [c for c in calls(waits) if c[1] == 1] == []
    assert decode(CASES[waits]["writes"]).astype(int).tolist()[3:6] == [[3, 1], [4, 1], [5, 1]]
    both = "suspend and resume a two-level holder between plays: a wait and an .animate"
    assert [c for c in calls(both) if 0 < c[1] < 2.5] == []
    held = "suspend and resume a two-level holder between plays: the holder animated while suspended"
    assert [(c[2], c[3]) for c in calls(held) if c[1] == 1] == [
        ("finish", "C"), ("finish", "P"), ("finish", "C"), ("play_internal", "P"), ("play_internal", "C")]


def test_a_group_leaves_the_child_updated_twice_a_frame():
    """AD18 acceptance 7: an AnimationGroup of a parent and its child leaves its Group on the scene, so the child is
    updated through the parent and through the Group each frame after. Catches the scene's list deduplicated."""
    name = "resume_counts: AnimationGroup(P.animate.shift, C.animate.shift), P the parent of C"
    for f in range(3, 6):
        assert [c[3] for c in calls(name) if c[1] == 1 and c[0] == f] == ["P", "C", "C"]


def test_a_number_on_the_object_forks_under_a_copying_play():
    """The follow-up head's forked number: `m.n += dt` under a play with 3 copies gives each copy its own n, from the
    original's n at the play's begin, advanced by its own calls; the original holds its n through the play (its
    finish call adds 0) and after it, and the copies' advance is dropped. Catches one number shared by the copies (it
    would advance three times a frame) and the original advanced during the play."""
    for name, cls in (("forked number: n += dt under FadeOut", "FadeOut"),
                      ("forked number: n += dt under .animate.shift", "_MethodAnimation")):
        got = calls(name)
        n0 = [c[6] for c in got if c[1] == 0][-1]
        for attr in ("starting_mobject", "target_mobject", "target_copy"):
            mine = [c for c in got if c[4] == f"{cls}.{attr}"]
            assert len(mine) == 6
            assert [c[6] for c in mine] == pytest.approx((n0 + np.cumsum([c[5] for c in mine])).tolist(), abs=1e-12)
        assert [(c[4], c[5], c[6]) for c in got if c[2] == "finish"] == [("original", 0.0, n0)]
        phase, frames, items, n = state(name, "d", "n")
        assert [v for i, v in zip(items, n) if i == 1] == [n0] * 7  # held over the play's frames and after it
        if cls == "_MethodAnimation":
            assert [c[6] for c in got if c[1] == 2][0] == n0  # the next wait continues from the original's n
