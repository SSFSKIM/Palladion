"""Manim CE 0.20.1's own cost per updater call on the updater_bake workload's class (a) scenes (V10 for C3/V5).

    python percall.py <scene> <mode> <out.jsonl>      mode: fn | pass

Drawing is stubbed: CairoRenderer.update_frame and add_frame are no-ops and config.dry_run writes no file, so the
frame loop runs (update_to_time, the scene's update pass, every updater per frame) with no rasterisation.
- fn:   every updater added through Mobject.add_updater is wrapped, keeping its parameter names (Manim tells a dt
        updater by its `dt` parameter), in a perf_counter_ns pair around the original call; also counts the calls
        made inside each Scene.update_mobjects pass.
- pass: no wrapper; Scene.update_mobjects (the scene's per-frame update pass) timed with perf_counter_ns.
Each run is one fresh process; one JSON line per run."""
import json
import sys
import time

from manim import (Circle, Dot, FadeIn, ORIGIN, RIGHT, UP, Scene, Square, config, tempconfig)
from manim.mobject.mobject import Mobject
from manim.renderer.cairo_renderer import CairoRenderer

NAME, MODE, OUT = sys.argv[1], sys.argv[2], sys.argv[3]
ns = time.perf_counter_ns
S = {"fn_ns": [], "pass_ns": [], "pass_calls": [], "calls": 0, "in_pass": False, "pass_calls_now": 0}

CairoRenderer.update_frame = lambda self, *a, **k: None
CairoRenderer.add_frame = lambda self, *a, **k: None

if MODE == "fn":
    _add = Mobject.add_updater

    def add_updater(self, update_function, index=None, call_updater=False):
        f = update_function
        if "dt" in f.__code__.co_varnames[:f.__code__.co_argcount]:
            def w(m, dt):
                t0 = ns(); r = f(m, dt); S["fn_ns"].append(ns() - t0); S["calls"] += 1
                if S["in_pass"]:
                    S["pass_calls_now"] += 1
                return r
        else:
            def w(m):
                t0 = ns(); r = f(m); S["fn_ns"].append(ns() - t0); S["calls"] += 1
                if S["in_pass"]:
                    S["pass_calls_now"] += 1
                return r
        return _add(self, w, index=index, call_updater=call_updater)
    Mobject.add_updater = add_updater

_upd = Scene.update_mobjects


def update_mobjects(self, dt):
    S["in_pass"] = True; S["pass_calls_now"] = 0
    t0 = ns(); _upd(self, dt); t = ns() - t0
    S["in_pass"] = False
    S["pass_ns"].append(t); S["pass_calls"].append(S["pass_calls_now"])


Scene.update_mobjects = update_mobjects


def drift(m, dt):
    m.shift(RIGHT * 0.05 * dt)
    m.rotate(1.5 * dt)


def spin_n(n, secs):
    class Sc(Scene):
        def construct(self):
            for i in range(n):
                sq = Square(side_length=0.3)
                sq.move_to((-6.0 + 0.6 * (i % 20), 3.0 - 0.6 * (i // 20), 0.0))
                sq.add_updater(drift)
                self.add(sq)
            self.wait(secs)
    return Sc, 60


class CompileHeavy(Scene):
    def construct(self):
        for i in range(200):
            c = Circle(radius=0.08)
            c.move_to((-6.5 + 0.65 * (i % 20), 3.5 - 0.7 * (i // 20), 0.0))
            self.add(c)
        sq = Square(side_length=1.0)
        sq.add_updater(lambda m, dt: m.rotate(1.0 * dt))
        self.add(sq)
        self.wait(5.0)


class FormNoDtShift(Scene):
    def construct(self):
        m = Dot((-3.0, 0.0, 0.0))
        m.add_updater(lambda m: m.shift(RIGHT * 0.01))
        self.add(m)
        self.wait(3.0)


class FormNoDtShiftUnfrozen(Scene):  # as form_no_dt_shift, the wait made to run its frames (Manim freezes a wait
    def construct(self):              # whose mobjects have no dt updater, so as written the updater is never called)
        m = Dot((-3.0, 0.0, 0.0))
        m.add_updater(lambda m: m.shift(RIGHT * 0.01))
        self.add(m)
        self.wait(3.0, frozen_frame=False)


class FormRotateAbout(Scene):
    def construct(self):
        m = Square(side_length=0.5).shift(RIGHT * 2.0)
        m.add_updater(lambda m, dt: m.rotate(0.8 * dt, about_point=ORIGIN))
        self.add(m)
        self.wait(3.0)


class FormScaleBreathe(Scene):
    def construct(self):
        m = Circle(radius=0.5)
        m.add_updater(lambda m, dt: m.scale(1.0 + 0.1 * dt))
        self.add(m)
        self.wait(3.0)


class FormSpinUnderPlay(Scene):
    def construct(self):
        m = Square(side_length=0.8)
        m.add_updater(lambda m, dt: m.rotate(1.2 * dt))
        other = Square(side_length=0.4).shift(UP * 2.0)
        self.add(m)
        self.wait(0.5)
        self.play(FadeIn(other, run_time=1.5))
        self.wait(1.0)


SCENES = {"spin_10s_60": spin_n(1, 10.0), "spin_60s_60": spin_n(1, 60.0), "spin20_10s_60": spin_n(20, 10.0),
          "compile_heavy": (CompileHeavy, 30), "form_no_dt_shift": (FormNoDtShift, 30),
          "form_no_dt_shift_unfrozen": (FormNoDtShiftUnfrozen, 30),
          "form_rotate_about": (FormRotateAbout, 30), "form_scale_breathe": (FormScaleBreathe, 30),
          "form_spin_under_play": (FormSpinUnderPlay, 30)}

cls, fps = SCENES[NAME]
with tempconfig({"frame_rate": fps, "dry_run": True, "disable_caching": True, "verbosity": "ERROR",
                 "progress_bar": "none", "pixel_width": 854, "pixel_height": 480}):
    t0 = ns(); cls().render(); wall = ns() - t0
pc = sum(S["pass_calls"])
rec = {"scene": NAME, "mode": MODE, "fps": fps, "passes": len(S["pass_ns"]), "wall_ms": wall / 1e6}
if MODE == "fn":
    f = sorted(S["fn_ns"])
    rec.update(calls=S["calls"], calls_in_passes=pc, calls_per_pass=sorted(set(S["pass_calls"])),
               fn_mean_us=sum(f) / len(f) / 1e3 if f else None, fn_median_us=f[len(f) // 2] / 1e3 if f else None)
else:
    p = sorted(S["pass_ns"])
    rec.update(pass_total_ms=sum(p) / 1e6, pass_median_us=p[len(p) // 2] / 1e3 if p else None)
with open(OUT, "a") as fh:
    fh.write(json.dumps(rec) + "\n")
