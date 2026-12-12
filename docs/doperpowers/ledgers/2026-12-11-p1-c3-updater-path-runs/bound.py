"""Bound-method and attribute-state updaters under a top-level Indicate (live copies), Manim CE pinned.
Each case: wait 0.1 s (3 frames), play 0.3 s (9 frames; a tracker 0 -> 3 linear beside Indicate), wait 0.1 s.
Printed per frame at renderer.add_frame: the watched value; then whether a fresh bound method removes its
updater, and whether a copy's bound updater is bound to the copy.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I bound.py"""
import tempfile
from manim import (Scene, Dot, VGroup, Indicate, ValueTracker, linear, tempconfig, UP)

FPS = 30
T = None  # the module-global tracker of the running case


class Own(Dot):
    def tick(self, m):
        self.set_y(T.get_value())


class OwnState(Dot):
    def __init__(self, **kw):
        super().__init__(**kw)
        self.n = 0.0

    def tick(self, m, dt):
        self.n += dt
        self.set_y(self.n)


def arg_state(m, dt):
    m.n += dt
    m.set_y(m.n)


class Parent(VGroup):
    def __init__(self):
        super().__init__()
        self.n = 0.0
        self.mols = Dot()
        self.add(self.mols)
        self.mols.add_updater(self._adv)

    def _adv(self, m, dt):
        self.n += dt
        self.mols.set_y(self.n)


def run(name, build):
    vals = []

    class S(Scene):
        def follow(self, m):
            m.set_y(self.t.get_value())

        def push(self, m, dt):
            self.other.shift(UP * dt)
            self.count += 1

        def construct(self):
            global T
            T = self.t = ValueTracker(0.0)
            self.add(self.t)
            self.count = 0
            animated, self.watch = build(self)
            self.wait(0.1)
            self.play(self.t.animate(rate_func=linear).set_value(3.0), Indicate(animated), run_time=0.3)
            self.wait(0.1)
    with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": FPS, "pixel_width": 160,
            "pixel_height": 90, "dry_run": True, "disable_caching": True, "media_dir": media,
            "verbosity": "ERROR", "progress_bar": "none"}):
        sc = S(); r = sc.renderer; orig = r.add_frame

        def add_frame(frame, num_frames=1):
            vals.extend([round(float(sc.watch()), 3)] * num_frames)
            return orig(frame, num_frames=num_frames)
        r.add_frame = add_frame
        sc.render()
    print(f"{name:22s} wait: {vals[:3]}\n{'':22s} play: {vals[3:12]}\n{'':22s} wait: {vals[12:15]}  count={sc.count}")


def own(s):
    c = Own(); c.add_updater(c.tick); s.add(c)
    return c, lambda: c.get_center()[1]


def own_state(s):
    c = OwnState(); c.add_updater(c.tick); s.add(c)
    return c, lambda: c.get_center()[1]


def argstate(s):
    c = Dot(); c.n = 0.0; c.add_updater(arg_state); s.add(c)
    return c, lambda: c.get_center()[1]


def parent_whole(s):
    g = Parent(); s.add(g)
    return g, lambda: g.mols.get_center()[1]


def parent_child(s):
    g = Parent(); s.add(g)
    return g.mols, lambda: g.mols.get_center()[1]


def parent_child_n(s):
    g = Parent(); s.add(g)
    return g.mols, lambda: g.n


def scene_follow(s):
    d = Dot(); d.add_updater(s.follow); s.add(d)
    return d, lambda: d.get_center()[1]


def closure_follow(s):
    d = Dot(); t = s.t; d.add_updater(lambda m: m.set_y(t.get_value())); s.add(d)
    return d, lambda: d.get_center()[1]


def scene_push(s):
    d = Dot(); s.other = Dot(); d.add_updater(s.push); s.add(d, s.other)
    return d, lambda: s.other.get_center()[1]


def closure_push(s):
    d = Dot(); other = Dot()

    def push(m, dt):
        other.shift(UP * dt); s.count += 1
    d.add_updater(push); s.add(d, other)
    return d, lambda: other.get_center()[1]


def attr_label(s):
    d = Dot(); d.label = Dot(); t = s.t
    d.add_updater(lambda m: m.label.set_y(t.get_value())); s.add(d, d.label)
    return d, lambda: d.label.get_center()[1]


for name, build in [("own_bound", own), ("own_state", own_state), ("arg_state", argstate),
                    ("parent_bound/whole", parent_whole), ("parent_bound/child", parent_child),
                    ("parent_bound/child n", parent_child_n),
                    ("scene_follow", scene_follow), ("closure_follow", closure_follow),
                    ("scene_push", scene_push), ("closure_push", closure_push), ("attr_label", attr_label)]:
    try:
        run(name, build)
    except Exception as e:  # noqa: BLE001
        print(f"{name:22s} RAISED {type(e).__name__}: {str(e)[:200]}")

# finding 3: remove_updater by a fresh bound method
class R(Scene):
    def f(self, m): pass
r = R.__new__(R); d = Dot(); d.add_updater(r.f); d.remove_updater(r.f); print("remove by fresh bound method leaves", len(d.updaters), "updaters;  r.f is r.f:", r.f is r.f, " r.f == r.f:", r.f == r.f)
c = Own(); c.add_updater(c.tick); k = c.copy(); print("copy's bound __self__ is the copy:", k.updaters[0].__self__ is k)
