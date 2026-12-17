"""Golden: how the pinned Manim CE 0.20.1 calls updaters across a scene's plays, waits and the body between them
(C3 V10, for V5 head 2's cuts C1-C7, M1's stage 1 of the stepped bake and the AD18 lifecycle page's acceptance 7).
Runs under the pinned release's venv, never in a test:

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I -B tests/parity/generators/updater_calls.py

Each case is a real `Scene` played through the release's full loop at 30 fps with the raster stubbed (the
renderer draws nothing; its frame writes are counted and its clock advanced as the release advances it). Every
updater is a counting updater: each call appends one record and then does the case's write. A call record (the
golden's `call_fields`) is:

- `frame`: the absolute index of the frame the call falls before (the frames written so far; after the last frame,
  the scene's frame count);
- `item`: the scene item running: i during the i-th `play` or `wait` (counted from 0), i - 0.5 in the body before
  it (so -0.5 is the body before the first item, and the frame count's item the body after the last);
- `place`: the release function that leads to the call, the innermost of `update_to_time` (a frame's update),
  `begin`, `compile_animation_data` (a non-static wait's entry), `finish` (an animation's finish and the
  `resume_updating` it runs), `clean_up_from_scene`, `play_internal` (its after-loop `update_mobjects(0)`); in the
  body, `resume_updating` and `add_updater` (`call_updater=True`); `other` if none (no case has one);
- `handle`: the updater's name in the case;
- `role`: `original` (the object the case built), or the animation copy the call is on, by the animation's class
  and the attribute that holds it (`_MethodAnimation.target_copy`), with ` member` when the object is a member of
  that copy's family rather than the copy itself;
- `dt`: the dt the updater received (NaN for an updater without a `dt` parameter, which Manim calls as `fn(m)`);
- `value`: the number the call wrote (the case's write; for most, the holder's x after it).

Per case, `state` reads each watched object in the golden's 15 `columns` (the writers golden's): at every frame
the renderer writes (a static wait's one frozen write is `n` rows of the state it froze) with phase `frame`, and
once after each item returns (its finish, clean-up and after-loop update done) with phase `after`; `frame` and
`item` give each row's place as for calls (an `after` row's frame is the next frame to be written). Paint is read
from the object's first family member that has points, as Manim stores it; `in_family` is membership in
`scene.get_mobject_family_members()`. A case may add columns of its own (`extra_columns`), read the same way.
`writes` lists each frame write as (first frame, frames in the write): a static wait is one write of all its frames.

The cases (`CASES`, in order) are V10's golden-gaps list for updaters, rows 1-11, each composed here with plain
shapes; `row` names the list's row. Row 12, after the list, is a member called through its suspended holder.
"""

from __future__ import annotations

import inspect
import os
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np  # noqa: E402
import manim  # noqa: E402
from manim import (DOWN, LEFT, RIGHT, UP, AnimationGroup, Dot, FadeIn, FadeOut, Indicate, Scene,  # noqa: E402
                   Square, Succession, Triangle, VGroup, Wait, tempconfig)
from manim.animation.animation import Animation  # noqa: E402
from manim.renderer.cairo_renderer import CairoRenderer  # noqa: E402

from _golden import f64, write  # noqa: E402

FPS = 30
STEP = 1 / 64  # what a counting updater adds to x per call, beside dt, so every call shows in the state
COLUMNS = ["cx", "cy", "cz", "width", "height", "fill_r", "fill_g", "fill_b", "fill_a",
           "stroke_r", "stroke_g", "stroke_b", "stroke_a", "stroke_width", "in_family"]
CALL_FIELDS = ["frame", "item", "place", "handle", "role", "dt", "value"]
PLACES = ("update_to_time", "begin", "compile_animation_data", "finish", "clean_up_from_scene", "play_internal")
BODY_PLACES = ("resume_updating", "add_updater")
MANIM = os.path.dirname(manim.__file__)

# ---- the record of one case
R: dict = {}


def reset(watch, extra):
    R.clear()
    R.update(frames=0, item=-0.5, next_item=0, calls=[], writes=[], phase=[], row_frame=[], row_item=[],
             watch=watch, extra=extra, rows={n: [] for n in watch}, originals={}, scene=None, items=[])


def watch(objects):
    """The objects whose state the case reads, by name."""
    R["watch"] = objects
    R["rows"] = {n: [] for n in objects}


def original(name, m):
    """Mark `m` as an object the case built (role `original`); the record keeps it alive, so ids stay unique."""
    R["originals"][id(m)] = (name, m)
    return m


def where(m):
    """(place, role) of an updater call on `m`, read from the release's frames on the stack."""
    place = body = None
    role = "original" if id(m) in R["originals"] else None
    f = sys._getframe(3)
    while f is not None:
        if f.f_code.co_filename.startswith(MANIM):
            name = f.f_code.co_name
            if role is None and name == "update_mobjects" and isinstance(f.f_locals.get("self"), Animation) \
                    and "mob" in f.f_locals:
                anim, mob = f.f_locals["self"], f.f_locals["mob"]
                attr = next((a for a in ("starting_mobject", "target_mobject", "target_copy", "ending_mobject",
                                         "mobject") if getattr(anim, a, None) is mob), "?")
                role = f"{type(anim).__name__}.{attr}" + ("" if mob is m else " member")
            if place is None and name in PLACES:
                place = name
            if body is None and name in BODY_PLACES:
                body = name
        f = f.f_back
    return place or body or "other", role or "other"


def counting(handle, write, takes_dt=True):
    """A counting updater: one record per call, then the case's write, whose number is the record's `value`."""
    def call(m, dt):
        place, role = where(m)
        rec = [float(R["frames"]), float(R["item"]), place, handle, role, float("nan") if dt is None else float(dt)]
        rec.append(float(write(m, 0.0 if dt is None else dt)))
        R["calls"].append(rec)

    if takes_dt:
        def updater(m, dt):
            call(m, dt)
    else:
        def updater(m):
            call(m, None)
    updater.__name__ = handle
    return updater


def shift_x(m, dt):
    m.shift(RIGHT * (STEP + dt))
    return m.get_x()


def read(m, scene):
    c = m.get_center()
    drawn = next((f for f in m.get_family() if f.has_points()), m)
    fill, stroke = drawn.get_fill_rgbas()[0], drawn.get_stroke_rgbas()[0]
    on = m in scene.get_mobject_family_members()
    row = [float(c[0]), float(c[1]), float(c[2]), float(m.width), float(m.height), *map(float, fill),
           *map(float, stroke), float(drawn.get_stroke_width()), 1.0 if on else 0.0]
    return row + [float(fn(m)) for fn in R["extra"].values()]


def read_all(phase, n=1):
    for _ in range(n):
        R["phase"].append(phase)
        R["row_frame"].append(float(R["frames"]))
        R["row_item"].append(float(R["item"]))
    for name, m in R["watch"].items():
        row = read(m, R["scene"])
        R["rows"][name].extend([row] * n)


# ---- the release's loop with the raster stubbed: frames are counted and read, never drawn
def add_frame(self, frame, num_frames=1):
    if self.skip_animations:
        return
    for i in range(num_frames):
        R["phase"].append("frame")
        R["row_frame"].append(float(R["frames"] + i))
        R["row_item"].append(float(R["item"]))
    for name, m in R["watch"].items():
        R["rows"][name].extend([read(m, R["scene"])] * num_frames)
    R["writes"].append([float(R["frames"]), float(num_frames)])
    R["frames"] += num_frames
    self.time += num_frames / self.camera.frame_rate


CairoRenderer.add_frame = add_frame
CairoRenderer.update_frame = lambda self, *a, **k: None
CairoRenderer.get_frame = lambda self: None
CairoRenderer.save_static_frame_data = lambda self, scene, static_mobjects: setattr(self, "static_image", None)
Scene.add_sound = lambda self, *a, **k: None
_play = Scene.play


def play(self, *a, **k):
    i = R["next_item"]
    R["item"] = float(i)
    _play(self, *a, **k)
    read_all("after")
    R["item"] = i + 0.5
    R["next_item"] = i + 1


Scene.play = play


# ---- the cases: each `build(scene)` returns {name: object} to watch and plays its items itself
def item(sc, kind, run_time, *anims, **kw):
    """Play one scene item and note it: kind `play` or `wait`."""
    R["items"].append([kind, run_time])
    if kind == "wait":
        sc.wait(run_time, **kw)
    else:
        sc.play(*anims, run_time=run_time, **kw)


# rows 1 and 2 (clock.py's (b)), at a wait whose length is not whole frames
def row1(variant):
    def build(sc):
        d, s = original("d", Dot()), original("s", Square())
        d.add_updater(counting("plain", shift_x, takes_dt=False))
        seen = {"d": d, "s": s}
        if variant == "dt-off-scene":
            off = original("off", Dot(DOWN))
            off.add_updater(counting("tick", shift_x))  # never added to the scene
            seen["off"] = off
        else:
            d.add_updater(counting("tick", shift_x))
        sc.add(d, s)
        watch(seen)
        if variant == "dt-faded-out":
            item(sc, "play", 0.2, FadeOut(d), s.animate.shift(RIGHT))
        else:
            item(sc, "play", 0.2, s.animate.shift(RIGHT))
        item(sc, "wait", 0.52)
        item(sc, "play", 0.2, s.animate.shift(UP))
    return build


# row 3 (boundary.py): a stateful updater without dt, around a static and a non-static wait
def row3(variant):
    def build(sc):
        d, s = original("d", Dot()), original("s", Square())
        d.add_updater(counting("plain", shift_x, takes_dt=False))
        seen = {"d": d, "s": s}
        if variant == "non-static":
            d.add_updater(counting("tick", shift_x))
        sc.add(d, s)
        first = [s.animate.shift(RIGHT)]
        if variant == "static after a play that leaves no time-based updater":
            e = original("e", Dot(UP))
            e.add_updater(counting("tick", shift_x))
            sc.add(e)
            seen["e"] = e
            first = [FadeOut(e)] + first
        watch(seen)
        item(sc, "play", 0.2, *first)
        item(sc, "wait", 0.2)
        item(sc, "play", 0.2, s.animate.shift(UP))
    return build


# row 4 (boundary_ops_toy.py): an updater removed, cleared or added in the body between two plays
def row4(op, keeper_on, nxt):
    def build(sc):
        d = original("d", Dot())
        step = counting("step", shift_x)
        if op != "add_updater":
            d.add_updater(step)
        sc.add(d)
        seen = {"d": d}
        if keeper_on:
            e = original("e", Dot().shift(2 * UP))
            e.add_updater(counting("keeper", shift_x))
            sc.add(e)
            seen["e"] = e
        sq = original("sq", Square().shift(2 * RIGHT))
        seen["sq"] = sq
        watch(seen)
        item(sc, "play", 0.1, d.animate.shift(UP))
        {"remove_updater": lambda: d.remove_updater(step), "clear_updaters": d.clear_updaters,
         "add_updater": lambda: d.add_updater(step)}[op]()
        if nxt == "wait":
            item(sc, "wait", 0.1)
        else:
            item(sc, "play", 0.1, FadeIn(sq))
    return build


# row 5 (attach_first_frame.py and its waits): the first calls of an updater attached between plays
def row5(variant):
    def build(sc):
        d, s = original("d", Dot()), original("s", Square())
        sc.add(d, s)
        watch({"d": d, "s": s})
        if variant == "before the first play":
            d.add_updater(counting("plain", shift_x, takes_dt=False))
        item(sc, "play", 0.2, s.animate.shift(RIGHT))
        if variant == "between plays, then a non-static wait":
            d.add_updater(counting("tick", shift_x))
        elif variant != "before the first play":
            d.add_updater(counting("plain", shift_x, takes_dt=False))
        if variant in ("before the first play", "between plays, then a play"):  # two plays, as the ledger's runs
            item(sc, "play", 0.2, s.animate.shift(UP))
        else:
            item(sc, "wait", 0.2)
            item(sc, "play", 0.2, s.animate.shift(UP))
    return build


# row 6: form (3)'s conflict, an updater attached where the ending play animates the x it writes
def set_x(m, dt):
    m.set_x(m.get_x() + STEP + dt)
    return m.get_x()


def row6(takes_dt):
    def build(sc):
        d, s = original("d", Dot()), original("s", Square().shift(DOWN))
        sc.add(d, s)
        watch({"d": d, "s": s})
        item(sc, "play", 0.2, d.animate.shift(RIGHT))
        d.add_updater(counting("set_x", set_x, takes_dt=takes_dt))
        item(sc, "wait", 0.2)
        item(sc, "play", 0.2, s.animate.shift(UP))
    return build


# row 7: suspend_updating / resume_updating in the body between plays, on a two-level holder
def holder():
    p, c = original("P", Square(2.0)), original("C", Square(1.0))
    p.add(c)
    p.add_updater(counting("P", shift_x))
    c.add_updater(counting("C", shift_x))
    return p, c


def row7(variant):
    def build(sc):
        p, c = holder()
        s = original("s", Square(0.5).shift(3 * LEFT))
        sc.add(p, s)
        watch({"P": p, "C": c, "s": s})
        item(sc, "play", 0.1, s.animate.shift(UP))
        p.suspend_updating()
        if variant in ("waits", "a wait and an .animate"):
            item(sc, "wait", 0.1)
        if variant in (".animates", "a wait and an .animate"):
            item(sc, "play", 0.1, s.animate.shift(DOWN))
        if variant == "the holder animated while suspended":
            item(sc, "play", 0.1, p.animate.shift(UP))
        p.resume_updating()
        if variant in ("waits", "a wait and an .animate", "the holder animated while suspended"):
            item(sc, "wait", 0.1)
        if variant in (".animates", "a wait and an .animate"):
            item(sc, "play", 0.1, s.animate.shift(UP))
    return build


# row 8: AddUpdater(..., call_updater=True) between plays
def row8(boundary, nxt):
    def build(sc):
        d, s = original("d", Dot()), original("s", Square().shift(DOWN))
        sq = original("sq", Square(0.5).shift(2 * RIGHT))
        sc.add(d, s)
        watch({"d": d, "s": s, "sq": sq})
        item(sc, "play", 0.1, s.animate.shift(RIGHT))
        d.add_updater(counting("f", shift_x, takes_dt=(boundary == "non-static")), call_updater=True)
        if nxt == "wait":
            item(sc, "wait", 0.1)
        else:
            item(sc, "play", 0.1, FadeIn(sq))
        item(sc, "play", 0.1, s.animate.shift(UP))
    return build


# row 9 (follower_boundary.py): a counter and its stateful followers across a play's end and a wait's entry
def row9(variant):
    def build(sc):
        a = original("a", Dot(2 * LEFT))
        b = original("b", Dot(DOWN))
        c = original("c", Dot(3 * RIGHT))
        acc = {"b": 0.0, "b2": 0.0}

        def counter(m, dt):
            m.set_x(m.get_x() + 1)
            return m.get_x()

        def follower(m, dt):  # adds a's x as it reads it to its sum, and sets its own x to the sum
            acc["b"] += a.get_x()
            m.set_x(acc["b"])
            return m.get_x()

        a.add_updater(counting("counter", counter))
        b.add_updater(counting("follower", follower))
        seen = {"a": a, "b": b}
        listed = [a, b]
        if variant == "three handles":
            b2 = original("b2", Dot(2 * DOWN))

            def follower2(m, dt):  # the same, of b
                acc["b2"] += b.get_x()
                m.set_x(acc["b2"])
                return m.get_x()

            b2.add_updater(counting("follower2", follower2))
            listed.append(b2)
            seen["b2"] = b2
        if variant == "the follower listed first":
            listed.reverse()
        sc.add(*listed, c)
        watch(seen)
        item(sc, "play", 0.1, Indicate(c))
        item(sc, "wait", 0.1)
    return build


# row 10 (resume_counts.py): every call around one play, then a play of an unrelated triangle
def levels(n):
    names = "PCG"[:n]
    mobs = [Square(2.0), Square(1.0), Dot()][:n]
    for parent, child in zip(mobs, mobs[1:]):
        parent.add(child)
    for name, m in zip(names, mobs):
        original(name, m)
        m.add_updater(counting(name, shift_x))
    return mobs


def row10(variant):
    def build(sc):
        if variant == "a non-dt updater listed before a dt updater on one mobject P (no child)":
            p = original("P", Square())
            p.add_updater(counting("P plain", shift_x, takes_dt=False))
            p.add_updater(counting("P dt", shift_x))
            mobs = [p]
        elif variant.startswith("a non-dt updater listed before a dt updater on a holder P"):
            p, c = original("P", Square(2.0)), original("C", Square(1.0))
            p.add(c)
            p.add_updater(counting("P plain", shift_x, takes_dt=False))
            p.add_updater(counting("P dt", shift_x))
            c.add_updater(counting("C", shift_x))
            mobs = [p, c]
        else:
            mobs = levels(3 if variant.startswith("the same with three levels") else 2)
        p = mobs[0]
        sc.add(p)
        watch(dict(zip("PCG", mobs)))
        if variant.startswith("AnimationGroup"):
            item(sc, "play", 0.1, AnimationGroup(p.animate.shift(RIGHT), mobs[1].animate.shift(UP)))
        elif variant.startswith("Succession"):
            R["items"].append(["play", 0.2])
            sc.play(Succession(p.animate(run_time=0.1).shift(RIGHT), p.animate(run_time=0.1).shift(UP)))
        elif "suspend_mobject_updating=False" in variant:
            item(sc, "play", 0.1, p.animate(suspend_mobject_updating=False).shift(RIGHT))
        else:
            item(sc, "play", 0.1, p.animate.shift(RIGHT))
        item(sc, "play", 0.1, Triangle().animate.shift(UP))
    return build


# row 11: a number on the object (m.n += dt) under a copying play
def add_n(m, dt):
    m.n = getattr(m, "n", 0.0) + dt
    return m.n


def row11(variant):
    def build(sc):
        d, s = original("d", Dot()), original("s", Square().shift(DOWN))
        d.n = 0.0
        d.add_updater(counting("n", add_n))
        sc.add(d, s)
        watch({"d": d, "s": s})
        item(sc, "wait", 0.1)
        if variant == "FadeOut":
            item(sc, "play", 0.2, FadeOut(d))
            item(sc, "play", 0.1, s.animate.shift(UP))
        else:
            item(sc, "play", 0.2, d.animate.shift(RIGHT))
            item(sc, "wait", 0.1)
    return build


# row 12: a member whose holder stays suspended. `Mobject.update` skips a suspended object's own updaters and still
# updates its members (mobject.py:932-941), so a member resumed alone is called through its suspended holder.
ROW12 = ["AnimationGroup(Indicate(P), Succession(Indicate(C), Wait)), 0.3, 0.1 and 0.1 s: C resumed by its "
         "Indicate's finish while P's Indicate runs",
         "ResumeUpdating(C, recursive=False) with P suspended, then a play of P with suspend_mobject_updating=False "
         "and a wait",
         "SuspendUpdating(P, recursive=False), a wait, ResumeUpdating(P, recursive=False), a wait: C never suspended"]


def row12(variant):
    def build(sc):
        p, c = holder()
        s = original("s", Square(0.5).shift(3 * LEFT))
        sc.add(p, s)
        watch({"P": p, "C": c, "s": s})
        if variant == ROW12[0]:
            R["items"].append(["play", 0.3])
            sc.play(AnimationGroup(Indicate(p, run_time=0.3), Succession(Indicate(c, run_time=0.1), Wait(0.1))))
        elif variant == ROW12[1]:
            item(sc, "play", 0.1, s.animate.shift(UP))
            p.suspend_updating()
            c.resume_updating(recursive=False)
            item(sc, "play", 0.1, p.animate(suspend_mobject_updating=False).shift(RIGHT))
        else:  # resume_updating(recursive=False) updates P alone: update(dt=0, recursive=False)
            item(sc, "play", 0.1, s.animate.shift(UP))
            p.suspend_updating(recursive=False)
            item(sc, "wait", 0.1)
            p.resume_updating(recursive=False)
        item(sc, "wait", 0.1)
    return build


OPS = [(op, keeper, nxt) for op in ("remove_updater", "clear_updaters", "add_updater")
       for keeper in (False, True) for nxt in ("wait", "FadeIn")]
ROW10 = ["a single .animate on P; P and its child C each have a dt updater (two levels)",
         "the same with three levels (P > C > G)",
         "AnimationGroup(P.animate.shift, C.animate.shift), P the parent of C",
         "Succession(P.animate.shift(RIGHT), P.animate.shift(UP)), each 0.1 s",
         "a single .animate on P with suspend_mobject_updating=False (two levels)",
         "a non-dt updater listed before a dt updater on one mobject P (no child)",
         "a non-dt updater listed before a dt updater on a holder P, whose child C has a dt updater; a single .animate on P"]

CASES = (
    [(1, "dt-off-scene: the only dt updater on an object off the scene; a 0.52 s wait", row1("dt-off-scene"), {}),
     (1, "control: the dt updater on the scene's object; a 0.52 s wait", row1("dt-on-scene"), {}),
     (2, "dt-faded-out: the dt holder faded out and removed; a 0.52 s wait", row1("dt-faded-out"), {})]
    + [(3, f"boundary counts: {v}", row3(v), {})
       for v in ("static", "non-static", "static after a play that leaves no time-based updater")]
    + [(4, f"body op: d.{op}, {'with' if k else 'without'} the keeper, then a {n}", row4(op, k, n), {})
       for op, k, n in OPS]
    + [(5, f"attach: {v}", row5(v), {})
       for v in ("before the first play", "between plays, then a play", "between plays, then a non-static wait",
                 "between plays, then a static wait")]
    + [(6, f"attach set_x where the ending play shifts x: {v}", row6(v == "dt"), {}) for v in ("dt", "no dt")]
    + [(7, f"suspend and resume a two-level holder between plays: {v}", row7(v), {})
       for v in ("waits", ".animates", "a wait and an .animate", "the holder animated while suspended")]
    + [(8, f"call_updater=True between plays: {b} boundary, then a {n}", row8(b, n), {})
       for b in ("static", "non-static") for n in ("wait", "FadeIn")]
    + [(9, f"follower: {v}", row9(v), {}) for v in ("a counter and its follower", "three handles",
                                                    "the follower listed first")]
    + [(10, f"resume_counts: {v}", row10(v), {}) for v in ROW10]
    + [(11, f"forked number: n += dt under {v}", row11(v), {"n": lambda m: getattr(m, "n", float("nan"))})
       for v in ("FadeOut", ".animate.shift")]
    + [(12, f"member of a suspended holder: {v}", row12(v), {}) for v in ROW12]
)



def run(build, extra):
    from _ce_plays import recording

    reset({}, extra)

    class Case(Scene):
        def construct(self):
            R["scene"] = self
            build(self)

    with tempfile.TemporaryDirectory() as media, tempconfig({
            "frame_rate": FPS, "pixel_width": 160, "pixel_height": 90, "dry_run": True, "disable_caching": True,
            "media_dir": media, "verbosity": "ERROR", "progress_bar": "none"}):
        case = Case()
        with recording(case) as plays:
            case.render()
    calls = R["calls"]
    col = lambda i: [c[i] for c in calls]  # noqa: E731
    out = {"frames": R["frames"], "items": [[k, f64([rt])] for k, rt in R["items"]], "writes": f64(R["writes"]),
           "calls": {"frame": f64(col(0)), "item": f64(col(1)), "place": col(2), "handle": col(3), "role": col(4),
                     "dt": f64(col(5)), "value": f64(col(6))},
           "state": {"phase": R["phase"], "frame": f64(R["row_frame"]), "item": f64(R["row_item"]),
                     "objects": {n: f64(rows) for n, rows in R["rows"].items()}}}
    if extra:
        out["extra_columns"] = list(extra)
    # what the release played and called as it ran the case (_ce_plays.py): records the bake admits a play by
    # (python/palladion/animation/bake.py, `_RECORD_FILES`)
    out["plays"] = plays
    return out


def main():
    rows = []
    for row, name, build, extra in CASES:
        rows.append({"row": row, "name": name, **run(build, extra)})
        assert "other" not in rows[-1]["calls"]["place"] + rows[-1]["calls"]["role"], name
    out = write("updater_calls", rows, __file__, columns=COLUMNS, call_fields=CALL_FIELDS, fps=FPS)
    print(out, len(rows), "cases")


if __name__ == "__main__":
    main()
