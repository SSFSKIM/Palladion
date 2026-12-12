from manim import *


class SelfRemove(Scene):  # a step that removes itself on a condition, and one that clears another object
    def construct(self):
        d, e = Dot(), Dot().shift(UP)
        e.add_updater(lambda m, dt: m.shift(RIGHT * dt))
        st = {"t": 0.0}

        def step(m, dt):
            st["t"] += dt
            m.shift(UP * dt)
            if st["t"] > 0.2:
                m.remove_updater(step)
                e.clear_updaters()
        d.add_updater(step)
        self.add(d, e)
        self.wait(0.5)
