"""The release-parity grid (C3 V10, for head 1's hold check and V3's `release_parity`, 2026-12-13): scenes composed
of a frozen holder of x, a live play on x and a move of another object, in every pairing and triple, each member bare,
as a `Succession`'s first or last member and inside a group, at two durations, with V5's further forms, each scene
played through the pinned release's own loop. Its six goldens are written by `release_parity_floor_step.py`,
`release_parity_floor_argument.py`, `release_parity_forms_step.py`, `release_parity_forms_argument.py`,
`release_parity_back_to_back.py` (the floor and the forms split by the updater's write, so each file stays under the
README's 1 MB) and `release_parity_exemption.py` (a top-level live animation of each live class with writes it does
not make itself, the cases that reach head 1's one exemption); this module holds the grid and the runner. Runs under
the pinned release's venv, never in a test:

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/release_parity_floor_step.py

A case is source text, one text for both sides: each play is a list of expressions over the objects `x`, `y`, `z`,
`w` and the names of Manim's vocabulary (`AnimationGroup`, `Succession`, `LaggedStart`, `LaggedStartMap`, `Wait`,
`Indicate`, `FadeIn`, `FadeOut`, `VGroup`, `RIGHT`, `UP`), which the SDK spells the same;
`release_parity.form(case)` gives the timeline as the SDK writes it, `Sequential(<play>, ..., Wait(1))`, a play of
several members a `Parallel`. The release side plays each list with `Scene.play`, then
`self.wait(1, frozen_frame=False)`.

The objects: x = Dot() at the origin, y = Dot((-2, -1, 0)), z = Dot((1, 1, 0)) (with x in `VGroup(x, z)`), w =
Dot((0, -2, 0)); `add` lists those on the scene before the first play (x is left off for the form-4 introducer,
`AnimationGroup(FadeIn(x), Wait(d))`; the exemption cases' top-level `FadeIn(x)` plays on an x already added).
The updater, attached to x before the first play (`write`):
- `step`: `lambda m, dt: m.shift(RIGHT * dt)`, a stateful write of x's position; the value is x's centre x;
- `argument`: `x.other = w`, `lambda m, dt: m.other.shift(RIGHT * dt)`, a write through the argument to another
  object; the value is w's centre x;
- `stroke`: `lambda m, dt: m.set_stroke(width=m.get_stroke_width() + dt)`, a stateful write of a property none of
  Indicate, FadeIn, FadeOut and `.animate.shift` writes (with form 2's `.animate` and in the exemption cases); the
  value is x's stroke width.

Per drawn frame k (10 fps; the scene time is k / 10), as holder_ends.py records it (the V5 head-1 runs' ledger), and
with what V5's comparator and V3's read need (C3, 2026-12-13):
- `rows[k] = [value, y's centre x]`, read before the frame is drawn, exact;
- `marks[k]`: `u` where the updater was called with x itself since the frame before, `c` where only with an
  animation's copies, `-` where not at all;
- `calls`, frames separated by `|`: each updater call since the frame before, in order, two characters: where the
  release made it (the innermost of its functions on the stack: `call_sources` in the golden's header; L a frame's
  update with dt not 0, P the same with dt 0, a play's first update; W a wait's entry; R a finish's resume; F a
  finish; C a clean-up; B a begin; U add_updater; A the after-loop update; O other), upper case on x itself, lower
  case on a copy; then the call's dt, an index into the header's `dt_table` (f64, exact);
- `flags[k]`, a hex digit of x's state at the scene's last update pass before the frame (else as the frame is
  drawn): 1 `updating_suspended`, 2 on the scene's list (`scene.mobjects`), 4 in the scene's family;
- `flag_events`, `;`-separated: each `suspend_updating` (`s`) and `resume_updating` (`c`) on x itself, `=` after the
  letter where it left the flag as it was, with the frames drawn before it and the index path, in the case's plays, of
  the innermost animation running it (`play.item.member...`, items as listed; `-` if none).
`tests/parity/release_parity.py` reads a case (`cases`, `rows`, `form`, `rows_text`)."""

from __future__ import annotations

import inspect
import itertools
import multiprocessing
import os
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

FPS = 10
WRITES = ("step", "argument")
DIGITS = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
SOURCE_NAMES = (("L", "loop: a frame's update (update_to_time), dt not 0"), ("P", "play entry: update_to_time with dt 0"),
                ("W", "wait entry: compile_animation_data"), ("R", "resume_updating (an animation's finish)"),
                ("F", "finish"), ("C", "clean_up_from_scene"), ("B", "begin"), ("U", "add_updater"),
                ("A", "after-loop update (play_internal)"), ("O", "other"))

# ---- the members: (label, text) at a duration d
CORE = {
    "H": "AnimationGroup(Wait({d}), group=x)",
    "L": "Indicate(x, run_time={d})",
    "M": "y.animate(run_time={d}).shift(RIGHT)",
}
WRAPS = {
    "bare": "{m}",
    "Succession first": "Succession({m}, Wait(0.5))",
    "Succession last": "Succession(Wait(0.5), {m})",
    "in a group": "AnimationGroup({m})",
}
DURATIONS = (1, 2)


def core_variants(kind, wraps=WRAPS):
    return [(f"{kind} {w} d={d}", t.format(m=CORE[kind].format(d=d))) for w, t in wraps.items() for d in DURATIONS]


def form_variants():
    """V5's forms (C3's relay, 2026-12-13) and C3's retimed wrapper: (label, text, writes, introduces x)."""
    out = []
    for d in DURATIONS:
        h, l_ = CORE["H"].format(d=d), CORE["L"].format(d=d)
        out += [
            (f"1 LaggedStart, H staggered d={d}", f"LaggedStart(Wait(1), {h}, lag_ratio=0.5)", WRITES, False),
            (f"1 LaggedStart, L staggered d={d}", f"LaggedStart(Wait(1), {l_}, lag_ratio=0.5)", WRITES, False),
            (f"1 LaggedStartMap of Indicate over VGroup(x, z) d={d}",
             f"LaggedStartMap(Indicate, VGroup(x, z), lag_ratio=0.5, run_time={d})", WRITES, False),
            (f"2 .animate on x d={d}", f"x.animate(run_time={d}).shift(UP)", ("stroke",), False),
            (f"3 a play on x's group d={d}", f"Indicate(VGroup(x, z), run_time={d})", WRITES, False),
            (f"3 a holder over x's group d={d}", f"AnimationGroup(Wait({d}), group=VGroup(x, z))", WRITES, False),
            (f"4 an introducer member with no group= d={d}", f"AnimationGroup(FadeIn(x), Wait({d}))", WRITES, True),
            (f"6 H, its Wait frozen_frame=True d={d}", f"AnimationGroup(Wait({d}, frozen_frame=True), group=x)", WRITES,
             False),
            (f"6 H, its Wait frozen_frame=False d={d}", f"AnimationGroup(Wait({d}, frozen_frame=False), group=x)",
             WRITES, False),
            (f"7 H in a group in a Succession in a group d={d}",
             f"AnimationGroup(Succession(AnimationGroup({h}), Wait(0.5)))", WRITES, False),
            (f"7 L in a group in a Succession in a group d={d}",
             f"AnimationGroup(Succession(AnimationGroup({l_}), Wait(0.5)))", WRITES, False),
            (f"9 retimed Succession over H d={d}", f"Succession({h}, Wait(2), run_time=2)", WRITES, False),
            (f"9 retimed Succession over L d={d}", f"Succession({l_}, Wait(2), run_time=2)", WRITES, False),
            (f"9 retimed AnimationGroup over H d={d}", f"AnimationGroup({h}, Wait(3), run_time=2)", WRITES, False),
            (f"9 retimed AnimationGroup over L d={d}", f"AnimationGroup({l_}, Wait(3), run_time=2)", WRITES, False),
            # the retiming's witness (the second high read): y's move inside the retimed wrapper, so a build that
            # ignores the remap shows in y.x (crossed without M, which would animate y twice)
            (f"9w retimed AnimationGroup over H with y's move inside d={d}",
             f"AnimationGroup({h}, y.animate(run_time=3).shift(RIGHT), run_time=2)", WRITES, False),
            (f"9w retimed AnimationGroup over L with y's move inside d={d}",
             f"AnimationGroup({l_}, y.animate(run_time=3).shift(RIGHT), run_time=2)", WRITES, False),
            (f"9w retimed Succession over H with y's move inside d={d}",
             f"Succession({h}, y.animate(run_time=2).shift(RIGHT), run_time=2)", WRITES, False),
            (f"9w retimed Succession over L with y's move inside d={d}",
             f"Succession({l_}, y.animate(run_time=2).shift(RIGHT), run_time=2)", WRITES, False),
        ]
    out.append(("5 a hold too short to take a frame", "AnimationGroup(Wait(0.01), group=x)", WRITES, False))
    return out


def floor_cases(writes=WRITES):
    V = {k: core_variants(k) for k in CORE}
    timelines = [[a] for a in V["H"]]
    for ks in (("H", "L"), ("H", "M"), ("L", "M"), ("H", "L", "M")):
        timelines += [list(p) for p in itertools.product(*(V[k] for k in ks))]
    return [case([play], wr) for play in timelines for wr in writes]


def forms_cases(writes=("step", "argument", "stroke")):
    B = {k: core_variants(k, {"bare": "{m}"}) for k in CORE}
    out = []
    for label, text, ws, intro in form_variants():
        f = (label, text)
        kinds = ("H", "L") if label.startswith("9w") else tuple(CORE)
        plays = [[f]]
        plays += [[f, b] for k in kinds for b in B[k]]
        plays += [[f, *p] for ks in itertools.combinations(kinds, 2) for p in itertools.product(B[ks[0]], B[ks[1]])]
        out += [case([p], wr, introduces=intro) for p in plays for wr in ws if wr in writes]
    return out


LIVE = {  # V5's exemption: a top-level live animation, each with the writes it does not itself make
    "Indicate": ("Indicate(x, run_time=1.5)", ("stroke", "argument")),
    "FadeIn": ("FadeIn(x, run_time=1.5)", ("stroke", "step", "argument")),
    "FadeOut": ("FadeOut(x, run_time=1.5)", ("stroke", "step", "argument")),
    ".animate": ("x.animate(run_time=1.5).shift(UP)", ("stroke", "argument")),
}


def exemption_cases():
    """A top-level live animation on x (1.5 s) alone, beside M at 1 s and 2 s (shorter and longer), and back to back
    (with itself, before M, after M), with a write the class does not make itself (C3's relay of V5, 2026-12-13)."""
    m1, m2 = ((f"M bare d={d}", CORE["M"].format(d=d)) for d in (1, 2))
    out = []
    for cls, (text, writes) in LIVE.items():
        lv = (f"{cls} top-level 1.5 s", text)
        for plays in ([[lv]], [[lv, m1]], [[lv, m2]], [[lv], [lv]], [[lv], [m1]], [[m1], [lv]]):
            out += [case(plays, wr) for wr in writes]
    return out


def back_to_back_cases():
    first = core_variants("H")
    second = [b for k in CORE for b in core_variants(k, {"bare": "{m}"})]
    return [case([[a], [b]], wr) for a in first for b in second for wr in WRITES]


def case(plays, write, introduces=False):
    objs = ["x", "y"] + (["z"] if any("VGroup(x, z)" in t for p in plays for _l, t in p) else []) \
        + (["w"] if write == "argument" else [])
    add = [o for o in objs if not (introduces and o == "x")]
    name = " ; ".join(" + ".join(lab for lab, _t in p) for p in plays) + f" | {write}"

    return {"name": name, "write": write, "objects": objs, "add": add, "plays": [[t for _l, t in p] for p in plays]}


# ---- the release side
SOURCES = (("update_to_time", "L"), ("compile_animation_data", "W"), ("resume_updating", "R"), ("finish", "F"),
           ("clean_up_from_scene", "C"), ("begin", "B"), ("add_updater", "U"), ("play_internal", "A"))


def _run(c):
    import numpy as np
    import manim
    from manim import Dot, Scene, tempconfig
    from manim.animation.animation import Animation, prepare_animation

    ns = {n: getattr(manim, n) for n in ("AnimationGroup", "Succession", "LaggedStart", "LaggedStartMap", "Wait",
                                         "Indicate", "FadeIn", "FadeOut", "VGroup", "RIGHT", "UP")}
    rows, marks, frames_calls, flags, events = [], [], [], [], []
    manim_dir = os.path.dirname(manim.__file__)
    paths: dict = {}  # id(animation) -> its index path in the case's plays ("play.item.member...")
    st = {"x": None, "scene": None, "frame": 0, "flag": None, "calls": []}

    def source(dt):
        f = inspect.currentframe()
        while f is not None:
            if f.f_code.co_filename.startswith(manim_dir):
                n = f.f_code.co_name
                for name, ch in SOURCES:
                    if n == name:
                        return "P" if ch == "L" and dt == 0 else ch
            f = f.f_back
        return "O"

    def opener():
        f = inspect.currentframe()
        while f is not None:
            me = f.f_locals.get("self")
            if isinstance(me, Animation) and id(me) in paths:
                return paths[id(me)]
            f = f.f_back
        return "-"

    def state():
        x, sc = st["x"], st["scene"]
        return (1 if x.updating_suspended else 0) | (2 if x in sc.mobjects else 0) \
            | (4 if x in sc.get_mobject_family_members() else 0)

    susp, resume, upd = manim.Mobject.suspend_updating, manim.Mobject.resume_updating, Scene.update_mobjects

    def suspend_updating(self, *a, **k):
        if self is st["x"]:
            was = self.updating_suspended
            r = susp(self, *a, **k)
            events.append(f"{st['frame']}:s{'' if not was else '='}:{opener()}")
            return r
        return susp(self, *a, **k)

    def resume_updating(self, *a, **k):
        if self is st["x"]:
            was = self.updating_suspended
            r = resume(self, *a, **k)
            events.append(f"{st['frame']}:c{'' if was else '='}:{opener()}")
            return r
        return resume(self, *a, **k)

    def update_mobjects(self, dt):
        r = upd(self, dt)
        st["flag"] = state()
        return r

    def walk(a, path):
        paths[id(a)] = path
        for j, m in enumerate(getattr(a, "animations", None) or []):
            walk(m, f"{path}.{j}")

    class Case(Scene):
        def construct(self):
            objs = {"x": Dot(), "y": Dot(np.array([-2.0, -1.0, 0.0])), "z": Dot(np.array([1.0, 1.0, 0.0])),
                    "w": Dot(np.array([0.0, -2.0, 0.0]))}
            x, y = objs["x"], objs["y"]
            st["x"], st["scene"] = x, self

            def note(m, dt):
                ch = source(dt)
                st["calls"].append((ch if m is x else ch.lower(), float(dt)))
            if c["write"] == "argument":
                x.other = objs["w"]

                def f(m, dt):
                    note(m, dt)
                    m.other.shift(manim.RIGHT * dt)
                value = lambda: objs["w"].get_x()  # noqa: E731
            elif c["write"] == "step":
                def f(m, dt):
                    note(m, dt)
                    m.shift(manim.RIGHT * dt)
                value = x.get_x
            else:
                def f(m, dt):
                    note(m, dt)
                    m.set_stroke(width=m.get_stroke_width() + dt)
                value = x.get_stroke_width
            x.add_updater(f)
            self.add(*(objs[o] for o in c["add"]))
            real = self.renderer.render

            def render(scene, time, moving):
                calls = st["calls"]
                marks.append("u" if any(ch.isupper() for ch, _dt in calls) else ("c" if calls else "-"))
                frames_calls.append(list(calls))
                calls.clear()
                flags.append(format(st["flag"] if st["flag"] is not None else state(), "x"))
                st["flag"] = None
                rows.append([float(value()), float(y.get_x())])
                real(scene, time, moving)
                st["frame"] += 1

            self.renderer.render = render
            env = {**ns, **objs}
            for i, p in enumerate(c["plays"]):
                anims = [prepare_animation(eval(t, {"__builtins__": {}}, env)) for t in p]  # noqa: S307  the grid's text
                for j, a in enumerate(anims):
                    walk(a, f"{i}.{j}")
                self.play(*anims)
            self.wait(1, frozen_frame=False)
            self.renderer.render = real

    manim.Mobject.suspend_updating, manim.Mobject.resume_updating = suspend_updating, resume_updating
    Scene.update_mobjects = update_mobjects
    try:
        with tempfile.TemporaryDirectory() as media, tempconfig({
                "frame_rate": FPS, "pixel_width": 160, "pixel_height": 90, "dry_run": True, "disable_caching": True,
                "media_dir": media, "verbosity": "ERROR", "progress_bar": "none"}):
            Case().render()
    finally:
        manim.Mobject.suspend_updating, manim.Mobject.resume_updating = susp, resume
        Scene.update_mobjects = upd
    return rows, "".join(marks), frames_calls, "".join(flags), ";".join(events)


def generate(stem, cases, generator):
    from _golden import f64, write

    workers = int(os.environ.get("WORKERS", "1"))
    if workers > 1:
        with multiprocessing.get_context("fork").Pool(workers) as pool:
            results = pool.map(_run, cases, chunksize=4)
    else:
        results = [_run(c) for c in cases]
    names = [c["name"] for c in cases]
    assert len(set(names)) == len(names), "two cases share a name"
    dts = sorted({dt for _r, _m, fc, _f, _e in results for calls in fc for _ch, dt in calls})
    assert len(dts) <= len(DIGITS), f"{len(dts)} distinct dt values"
    code = {dt: DIGITS[i] for i, dt in enumerate(dts)}
    for c, (rows, marks, fc, flags, events) in zip(cases, results):
        c["rows"], c["marks"], c["flags"], c["flag_events"] = f64(rows), marks, flags, events
        c["calls"] = "|".join("".join(ch + code[dt] for ch, dt in calls) for calls in fc)
    out = write(stem, cases, generator, fps=FPS, row_fields=["value", "y.x"], dt_table=f64(dts),
                call_sources=dict(SOURCE_NAMES))
    print(out, len(cases), "cases", out.stat().st_size, "bytes")
    return out

