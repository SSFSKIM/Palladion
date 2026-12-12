"""M1 page, item 2: what the release draws when live copies of a Transform diverge.

Pinned Manim CE 0.20.1, Cairo renderer, dry run, 10 fps. Dot `d` carries an updater that moves its
argument right by dt times the argument's own `speed`; the target `t` is a copy with speed 3 (d has 1).
`Transform(d, t)` suspends `d`'s own updaters and updates its live copies (the starting copy and the
target copy), each by its own speed, so they diverge. Logged each frame: the drawn `d`'s x, the starting
copy's and the target copy's x, and the play's progress. The drawn value is the interpolation of the two
copies, not either copy's last write."""
import manim
from manim import Dot, Scene, Transform, config, linear, ORIGIN

config.dry_run = True
config.frame_rate = 10
config.disable_caching = True
config.verbosity = "ERROR"

LOG = []


class Blend(Scene):
    def construct(self):
        d = Dot(ORIGIN)
        d.speed = 1.0
        d.add_updater(lambda m, dt: m.shift([dt * m.speed, 0, 0]))
        t = d.copy()
        t.speed = 3.0
        anim = Transform(d, t, run_time=0.5, rate_func=linear)
        orig = anim.interpolate

        def logged(alpha):
            orig(alpha)
            LOG.append((round(alpha, 4), round(d.get_x(), 6), round(anim.starting_mobject.get_x(), 6),
                        round(anim.target_copy.get_x(), 6)))

        anim.interpolate = logged
        self.play(anim)


print("manim", manim.__version__)
Blend().render()
print("alpha drawn_x start_copy_x target_copy_x blend_check")
for alpha, x, s, tc in LOG:
    print(alpha, x, s, tc, round((1 - alpha) * s + alpha * tc, 6))
