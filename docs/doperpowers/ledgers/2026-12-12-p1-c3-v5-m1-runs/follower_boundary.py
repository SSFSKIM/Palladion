"""M1 page, item 1: a stateful follower of another updater's write, across a play's end and a wait's entry.

Pinned Manim CE 0.20.1, Cairo renderer, dry run, 10 fps. Dot `a` has a counter updater (each call adds 1 to
its x, whatever dt is); dot `b` has a stateful follower that adds `a`'s current x to an accumulator and
sets its own x to it. Neither is animated by the play (an `Indicate` of a third dot), so neither is
suspended. Every call is logged with its frame time, dt and the value read, so the order of the calls at
the boundary (the play's finish, the after-loop update, the wait's entry) shows whether the follower sees
the counter's successive values or one value several times."""
import manim
from manim import Dot, Indicate, Scene, config, LEFT, RIGHT

config.dry_run = True
config.frame_rate = 10
config.disable_caching = True
config.verbosity = "ERROR"

LOG = []


class Boundary(Scene):
    def construct(self):
        a, b, c = Dot(LEFT), Dot(RIGHT), Dot()
        self.add(a, b, c)
        st = {"acc": 0.0}

        def counter(m, dt):
            m.set_x(m.get_x() + 1)
            LOG.append(("counter", round(self.renderer.time, 4), dt, round(m.get_x(), 6)))

        def follower(m, dt):
            v = a.get_x()
            st["acc"] += v
            m.set_x(st["acc"])
            LOG.append(("follower", round(self.renderer.time, 4), dt, round(v, 6), round(st["acc"], 6)))

        a.add_updater(counter)
        b.add_updater(follower)
        LOG.append(("--- play Indicate(c), run_time 0.2",))
        self.play(Indicate(c), run_time=0.2)
        LOG.append(("--- wait 0.2",))
        self.wait(0.2)
        LOG.append(("--- end",))


print("manim", manim.__version__)
Boundary().render()
for row in LOG:
    print(*row)
