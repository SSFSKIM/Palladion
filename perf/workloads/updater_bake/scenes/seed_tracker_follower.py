"""A dot whose stateless updater follows a tracker that a play animates: Manim's commonest
updater, a pure function of time through the tracker (`lambda m: m.set_x(t.get_value())`)."""

from palladion import Dot, ValueTracker
from palladion.timeline import Scene, Sequential, Wait

CLASS = "c"
Y_ROWS: list = []
SOURCE = "synthetic seed"
NAMED_DIFFERENCES: list = []


def make() -> Scene:
    t = ValueTracker(0.0)
    d = Dot((0.0, 0.0, 0.0))
    d.node.key = "dot"
    d.add_updater(lambda m: m.set_x(t.get_value()))
    s = Scene(fps=10)
    s.add(d)
    s.timeline = Sequential(t.animate(run_time=0.5).set_value(2.0), Wait(0.2))
    return s
