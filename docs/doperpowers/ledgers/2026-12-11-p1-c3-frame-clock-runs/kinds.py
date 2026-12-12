"""Which kind of follower Manim freezes under a short animation of its object, and until when.
A tracker goes from 0 to 3.0, linearly, over a 0.3 s play (9 frames at 30 fps). Beside it, a 0.1 s leaf on the
follower: Indicate, Rotate or .animate.set_opacity. Then a wait of 0.1 s, whose first two frames are printed.
Followers: `arg`   m.add_updater(lambda m: m.set_y(t.get_value()))   writes through its parameter
           `cap`   m.add_updater(lambda _: m.set_y(t.get_value()))   writes through the captured name
           `redraw` always_redraw(lambda: Dot().set_y(t.get_value()))
Printed: y of the follower at each frame of the play, then at the first two frames of the wait.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I kinds.py"""
import tempfile
from manim import Scene, Dot, Indicate, Rotate, ValueTracker, always_redraw, linear, tempconfig

FPS = 30
LEAVES = {
    "Indicate": lambda m: Indicate(m, run_time=0.1),
    "Rotate": lambda m: Rotate(m, angle=1.0, run_time=0.1),
    ".animate.set_opacity": lambda m: m.animate(run_time=0.1).set_opacity(0.5),
}


def follower(kind, t):
    if kind == "arg":
        m = Dot()
        m.add_updater(lambda mob: mob.set_y(t.get_value()))
    elif kind == "cap":
        m = Dot()
        m.add_updater(lambda _: m.set_y(t.get_value()))
    else:
        m = always_redraw(lambda: Dot().set_y(t.get_value()))
    return m


for leaf_name, leaf in LEAVES.items():
    for kind in ("arg", "cap", "redraw"):
        ys = []

        class S(Scene):
            def construct(self):
                t = ValueTracker(0.0)
                m = follower(kind, t)
                self.m = m
                self.add(t, m)
                self.play(t.animate(rate_func=linear).set_value(3.0), leaf(m), run_time=0.3)
                self.wait(0.1)
        with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": FPS, "pixel_width": 160,
                "pixel_height": 90, "dry_run": True, "disable_caching": True, "media_dir": media,
                "verbosity": "ERROR", "progress_bar": "none"}):
            sc = S(); r = sc.renderer; orig = r.add_frame

            def add_frame(frame, num_frames=1):
                ys.extend([round(float(sc.m.get_center()[1]), 3)] * num_frames)
                return orig(frame, num_frames=num_frames)
            r.add_frame = add_frame
            sc.render()
        print(f"{leaf_name:21s} {kind:6s} play: {ys[:9]}  wait: {ys[9:11]}")
