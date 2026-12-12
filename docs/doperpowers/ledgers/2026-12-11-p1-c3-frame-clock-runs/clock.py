"""Manim's frame clock, run through the pinned release's real scene loop (CairoRenderer,
dry_run, no file written). Each frame written is recorded through renderer.add_frame.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I clock.py"""
import sys, tempfile
import numpy as np
from manim import (FadeOut, Scene, Dot, Square, VGroup, ValueTracker, RIGHT, UP, tempconfig, config, __version__)

FPS = 30
LOG = []          # (event, ...) in order

def run(scene_cls):
    global LOG
    LOG = []
    with tempfile.TemporaryDirectory() as media, tempconfig({
            "frame_rate": FPS, "pixel_width": 160, "pixel_height": 90, "dry_run": True,
            "disable_caching": True, "media_dir": media, "verbosity": "ERROR", "progress_bar": "none"}):
        sc = scene_cls()
        r = sc.renderer
        orig = r.add_frame
        def add_frame(frame, num_frames=1):
            LOG.append(("frame", num_frames, float(round(r.time, 9))))
            # keep the release's clock (dry_run skips nothing; add_frame advances r.time)
            return orig(frame, num_frames=num_frames)
        r.add_frame = add_frame
        sc.render()
    return LOG

def item(sc, label):
    LOG.append(("item", label))

# (a) and (d): one time-step updater, across play, wait, play, with a plain updater beside it
class A_TimeStep(Scene):
    def construct(self):
        self.acc = 0.0
        d = Dot(); s = Square()
        def tick(m, dt):
            self.acc += dt
            LOG.append(("dt", float(round(dt, 12)), float(round(self.acc, 12)), float(round(self.renderer.time, 9))))
        def plain(m):
            LOG.append(("plain",))
        d.add_updater(tick); d.add_updater(plain)
        self.add(d, s)
        item(self, "play 0.5 s"); self.play(s.animate.shift(RIGHT), run_time=0.5)
        item(self, "wait 0.5 s"); self.wait(0.5)
        item(self, "play 0.5 s"); self.play(s.animate.shift(UP), run_time=0.5)
        item(self, "end")

# (b) static waits: which waits run updaters, and how many frames they hold
def make_b(variant):
    class B(Scene):
        def construct(self):
            d = Dot(); s = Square()
            def plain(m): LOG.append(("plain",))
            def tick(m, dt): LOG.append(("dt", float(round(dt, 12))))
            if variant == "plain-only":
                d.add_updater(plain); self.add(d, s)
            elif variant == "dt-off-scene":
                d.add_updater(plain); self.add(d, s)
                Dot().add_updater(tick)                     # never added to the scene
            elif variant == "dt-suspended":
                d.add_updater(plain); d.add_updater(tick); self.add(d, s); d.suspend_updating()
            elif variant == "dt-on-submobject":
                g = VGroup(d); d.add_updater(tick); self.add(g, s)
            elif variant == "dt-named-other":
                d.add_updater(lambda m, delta=0.0: LOG.append(("delta", float(delta)))); self.add(d, s)  # second param not named dt: called as fn(m), not time-based
            elif variant == "scene-updater":
                d.add_updater(plain); self.add(d, s); self.add_updater(lambda dt: LOG.append(("scene-dt", float(round(dt, 12)))))
            elif variant == "frozen_frame=False":
                d.add_updater(plain); self.add(d, s)
            elif variant == "dt-faded-out":
                d.add_updater(plain); d.add_updater(tick); self.add(d, s)
            elif variant == "pause":
                d.add_updater(plain); d.add_updater(tick); self.add(d, s)
            item(self, "play 0.5 s")
            if variant == "dt-faded-out": self.play(FadeOut(d), s.animate.shift(RIGHT), run_time=0.5)
            else: self.play(s.animate.shift(RIGHT), run_time=0.5)
            item(self, "wait 1 s")
            if variant == "pause": self.pause(1)
            elif variant == "frozen_frame=False": self.wait(1, frozen_frame=False)
            else: self.wait(1)
            item(self, "play 0.5 s"); self.play(s.animate.shift(UP), run_time=0.5)
            item(self, "end")
    B.__name__ = "B_" + variant
    return B

# (c) frame counts
def make_c(kind, dur):
    class C(Scene):
        def construct(self):
            d = Dot(); s = Square(); self.add(d, s)
            if kind == "wait-step": d.add_updater(lambda m, dt: None)
            item(self, kind)
            if kind == "play": self.play(s.animate.shift(RIGHT), run_time=dur)
            else: self.wait(dur)
            item(self, "end")
    return C

def frames_between(log):
    """frames written per item, from the log"""
    out, cur = [], None
    for e in log:
        if e[0] == "item":
            if cur: out.append(cur)
            cur = [e[1], 0]
        elif e[0] == "frame" and cur: cur[1] += e[1]
    return [tuple(c) for c in out]

if __name__ == "__main__":
    print("manim", __version__, "fps", FPS)
    print("\n== (a)(d) A_TimeStep: per event, in order. dt events: (dt, accumulated, renderer.time at the call); frame events: (num_frames, renderer.time before write)")
    log = run(A_TimeStep)
    k = 0
    for e in log:
        print("  ", e)
    print("  frames per item:", frames_between(log))
    # (d) at each frame written: absolute frame k, item index i, accumulated dt; check acc == (k - i)/30
    item_i, k, acc, ok, rows = -1, 0, 0.0, True, []
    for e in log:
        if e[0] == "item": item_i += 1
        elif e[0] == "dt": acc = e[2]
        elif e[0] == "frame":
            exp = (k - item_i) / FPS
            ok &= abs(acc - exp) < 1e-9
            if k in (0, 1, 14, 15, 16, 29, 30, 31, 44): rows.append((k, item_i, acc))
            k += e[1]
    print("  (d) frame k, item i, accumulated dt at frame end:", rows)
    print("  (d) accumulated dt == (k - i)/30 at every one of", k, "frames:", ok)
    # boundary call counts of the plain (no-dt) updater between two frame writes
    runs, n = [], 0
    for e in log:
        if e[0] == "plain": n += 1
        elif e[0] == "frame": runs.append(n); n = 0
    runs.append(n)
    print("  plain-updater calls before each frame write (last entry: after the last frame):", runs)
    print("\n== (b) static waits")
    for v in ["plain-only", "dt-off-scene", "dt-suspended", "dt-on-submobject", "dt-named-other", "scene-updater", "frozen_frame=False", "dt-faded-out", "pause"]:
        log = run(make_b(v))
        # calls inside the wait item
        seg, inwait = [], False
        for e in log:
            if e[0] == "item": inwait = (e[1] == "wait 1 s")
            elif inwait: seg.append(e)
        calls = [e for e in seg if e[0] != "frame"]
        frames = [e for e in seg if e[0] == "frame"]
        print(f"  {v:20s} frames per item {frames_between(log)}; in the wait: {len(calls)} updater calls,"
              f" frame writes {[f[1] for f in frames][:3]}{'...' if len(frames)>3 else ''} (writes {len(frames)}),"
              f" first calls {calls[:3]}")
    print("\n== (c) frame counts at 30 fps")
    for n in [23, 31, 46, 30, 15]:
        log = run(make_c("play", n / 30))
        print(f"  play run_time={n}/30: frames {frames_between(log)[0][1]}; len(np.arange(0,{n}/30,1/30))={len(np.arange(0, n/30, 1/30))}")
    for dur in [4.1, 8.2, 0.52, 1.0]:
        for kind in ["wait-static", "wait-step"]:
            log = run(make_c(kind, dur))
            print(f"  {kind:11s} {dur}: frames {frames_between(log)[0][1]}; int({dur}/(1/30))={int(dur/(1/30))},"
                  f" int({dur}*30)={int(dur*30)}, len(arange)={len(np.arange(0, dur, 1/30))}")
