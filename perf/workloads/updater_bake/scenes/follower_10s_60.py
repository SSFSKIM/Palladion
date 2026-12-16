"""seed_tracker_follower at 60 fps over 10 s: a dot's stateless updater follows a tracker a play
animates. The bake refuses it today (BAKE_ANIMATED_READ) until the stage's table serves the read."""

from palladion import Dot, ValueTracker
from palladion.timeline import Scene, Sequential, Wait

CLASS = "c"
Y_ROWS: list = []
CAUSES: list = []
SOURCE = "synthetic: seed_tracker_follower scaled"
NAMED_DIFFERENCES: list = []


def make() -> Scene:
    t = ValueTracker(0.0)
    d = Dot((0.0, 0.0, 0.0))
    d.node.key = "dot"
    d.add_updater(lambda m: m.set_x(t.get_value()))
    s = Scene(fps=60)
    s.add(d)
    s.timeline = Sequential(t.animate(run_time=8.0).set_value(4.0), Wait(2.0))
    return s
