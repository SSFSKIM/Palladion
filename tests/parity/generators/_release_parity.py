"""The release-parity grid (C3 V10, for head 1's hold check and V3's `release_parity`, 2026-12-13): scenes composed
of a frozen holder of x, a live play on x and a move of another object, in every pairing and triple, each member bare,
as a `Succession`'s first or last member and inside a group, at two durations, with V5's further forms, each scene
played through the pinned release's own loop. Its three goldens are written by `release_parity_floor.py`,
`release_parity_forms.py` and `release_parity_back_to_back.py` (the floor and the forms split by the updater's write,
`_step` and `_argument`, so each file stays under the README's 1 MB); this module holds the grid and the runner. Runs under
the pinned release's venv, never in a test:

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/release_parity_floor.py

A case is source text, one text for both sides: each play is a list of expressions over the objects `x`, `y`, `z`,
`w` and the names of Manim's vocabulary (`AnimationGroup`, `Succession`, `LaggedStart`, `LaggedStartMap`, `Wait`,
`Indicate`, `FadeIn`, `VGroup`, `RIGHT`, `UP`), which the SDK spells the same; `release_parity.form(case)` gives the
timeline as the SDK writes it, `Sequential(<play>, ..., Wait(1))`, a play of several members a `Parallel`. The
release side plays each list with `Scene.play`, then `self.wait(1, frozen_frame=False)`.

The objects: x = Dot() at the origin, y = Dot((-2, -1, 0)), z = Dot((1, 1, 0)) (with x in `VGroup(x, z)`), w =
Dot((0, -2, 0)); `add` lists those on the scene before the first play (x is left off where a member introduces it).
The updater, attached to x before the first play (`write`):
- `step`: `lambda m, dt: m.shift(RIGHT * dt)`, a stateful write of x's position; the value is x's centre x;
- `argument`: `x.other = w`, `lambda m, dt: m.other.shift(RIGHT * dt)`, a write through the argument to another
  object; the value is w's centre x;
- `stroke`: `lambda m, dt: m.set_stroke(width=m.get_stroke_width() + dt)`, a stateful write of a property `.animate`
  does not write (with `x.animate` only); the value is x's stroke width.

Per drawn frame k (10 fps; the scene time is k / 10), as holder_ends.py records it (the V5 head-1 runs' ledger):
`rows[k] = [value, y's centre x]` before the frame is drawn, and `marks[k]`: `u` where the updater was called with
x itself since the frame before, `c` where only with an animation's copies, `-` where not at all; and `zero[k]`, a
hex digit of the places the release called the updater with dt 0 since the frame before, read from its own frames
on the stack: 1 a wait's entry (`compile_animation_data`), 2 a play's first update (`update_to_time` at its first
frame), 4 a finish, a resume or the after-loop update (`finish`, `resume_updating`, `play_internal`), 8 `begin`.
`tests/parity/release_parity.py` reads a case (`rows`, `form`, `rows_text`); its `zero_step` is bits 1 and 2, the two
named differences, so the comparator's whitelist is the release's own record."""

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
            (f"9 retimed AnimationGroup over H d={d}", f"AnimationGroup({h}, Wait(2), run_time=2)", WRITES, False),
            (f"9 retimed AnimationGroup over L d={d}", f"AnimationGroup({l_}, Wait(2), run_time=2)", WRITES, False),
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
        plays = [[f]]
        plays += [[f, b] for k in CORE for b in B[k]]
        plays += [[f, *p] for ks in (("H", "L"), ("H", "M"), ("L", "M")) for p in itertools.product(B[ks[0]], B[ks[1]])]
        out += [case([p], wr, introduces=intro) for p in plays for wr in ws if wr in writes]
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
def _run(c):
    import numpy as np
    import manim
    from manim import Dot, Scene, tempconfig

    ns = {n: getattr(manim, n) for n in ("AnimationGroup", "Succession", "LaggedStart", "LaggedStartMap", "Wait",
                                         "Indicate", "FadeIn", "VGroup", "RIGHT", "UP")}
    rows, marks, zeros = [], [], []
    manim_dir = os.path.dirname(manim.__file__)

    def zero_place():
        f, bits = inspect.currentframe(), 0
        while f is not None:
            if f.f_code.co_filename.startswith(manim_dir):
                n = f.f_code.co_name
                bits |= {"compile_animation_data": 1, "update_to_time": 2, "finish": 4, "resume_updating": 4,
                         "begin": 8}.get(n, 0)
                if n == "play_internal" and not bits:
                    bits |= 4
                if bits:
                    return bits
            f = f.f_back
        return 0

    class Case(Scene):
        def construct(self):
            objs = {"x": Dot(), "y": Dot(np.array([-2.0, -1.0, 0.0])), "z": Dot(np.array([1.0, 1.0, 0.0])),
                    "w": Dot(np.array([0.0, -2.0, 0.0]))}
            x, y = objs["x"], objs["y"]
            called, zbits = [], [0]

            def note(m, dt):
                called.append("u" if m is x else "c")
                if dt == 0:
                    zbits[0] |= zero_place()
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
                marks.append("u" if "u" in called else ("c" if called else "-"))
                zeros.append(format(zbits[0], "x"))
                zbits[0] = 0
                rows.append([float(value()), float(y.get_x())])
                called.clear()
                real(scene, time, moving)

            self.renderer.render = render
            env = {**ns, **objs}
            for p in c["plays"]:
                self.play(*(eval(t, {"__builtins__": {}}, env) for t in p))  # noqa: S307  the grid's own text
            self.wait(1, frozen_frame=False)
            self.renderer.render = real

    with tempfile.TemporaryDirectory() as media, tempconfig({
            "frame_rate": FPS, "pixel_width": 160, "pixel_height": 90, "dry_run": True, "disable_caching": True,
            "media_dir": media, "verbosity": "ERROR", "progress_bar": "none"}):
        Case().render()
    return rows, "".join(marks), "".join(zeros)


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
    for c, (rows, marks, zeros) in zip(cases, results):
        c["rows"], c["marks"], c["zero"] = f64(rows), marks, zeros
    out = write(stem, cases, generator, fps=FPS, row_fields=["value", "y.x"])
    print(out, len(cases), "cases", out.stat().st_size, "bytes")
    return out

