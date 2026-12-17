"""Which starts have taken effect when Indicate's copies read a + 2*b?

On palladion-cpu, under flock ~/c1/c3-rows.lock at load < 48, one process:
nice -n 10 ~/c1/c3-v10-suspension/env/bin/python -I -B mixed_starts.py
Cairo draws the actual frames. Only the order of the two groups changes.
"""

import tempfile

import manim as M


def group(tracker):
    change = tracker.animate(rate_func=M.linear).set_value(2)
    reverse = M.AnimationGroup(change, rate_func=lambda p: 1 - p)
    return M.AnimationGroup(reverse, rate_func=M.linear, run_time=0.2)


class MixedStarts(M.Scene):
    def construct(self):
        a, b = M.ValueTracker(1), M.ValueTracker(1)
        dot = M.Dot(radius=0.5)
        self.add(a, b, dot)

        def record(event, obj):
            x, y = float(a.get_value()), float(b.get_value())
            print(self.order, self.time, event, x, y, x + 2 * y, float(obj.get_fill_opacity()))

        def read(m, dt):
            value = a.get_value() + 2 * b.get_value()
            m.set_opacity(1.0 if value == 4 else 0.25)
            role = next(name for name in ("mobject", "starting_mobject", "target_mobject", "target_copy")
                        if getattr(indicate, name) is m)
            record(role, m)

        dot.add_updater(read)
        indicate = M.Indicate(dot, run_time=0.2)
        first, last = (a, b) if self.order == "ab" else (b, a)
        begin = self.begin_animations
        draw = self.renderer.add_frame

        def enter():
            begin()
            record("begun", dot)

        def frame(image, num_frames=1):
            record("draw", dot)
            return draw(image, num_frames=num_frames)

        self.begin_animations = enter
        self.renderer.add_frame = frame
        record("before", dot)
        self.play(group(first), indicate, group(last))
        record("return", dot)


if __name__ == "__main__":
    assert M.__version__ == "0.20.1"
    print("Manim CE", M.__version__, "Cairo, 10 fps")
    print("order time event a b a+2*b fill_opacity")
    with tempfile.TemporaryDirectory() as media, M.tempconfig({
        "renderer": "cairo", "frame_rate": 10, "pixel_width": 160, "pixel_height": 90,
        "dry_run": True, "disable_caching": True, "media_dir": media, "verbosity": "ERROR", "progress_bar": "none",
    }):
        for order in ("ab", "ba"):
            scene = MixedStarts()
            scene.order = order
            scene.render()
