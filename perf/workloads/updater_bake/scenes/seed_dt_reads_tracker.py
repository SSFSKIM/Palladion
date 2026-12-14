"""A dot integrating a speed that a play animates (`m.shift(RIGHT * v.get_value() * dt)`): a
recurrence reading a value that varies with time. The tracer follows it today (the read
stays live in the step); the bake can write only numbers it reads, so it refuses."""

from palladion import Dot, ValueTracker
from palladion.theme import constants as C
from palladion.timeline import Scene, Sequential, Wait

CLASS = "b-served"
Y_ROWS: list = ["row 1, shown, at O, class .animate"]
SOURCE = "synthetic seed"
NAMED_DIFFERENCES: list = []


def make() -> Scene:
    v = ValueTracker(1.0)
    d = Dot((0.0, 0.0, 0.0))
    d.node.key = "dot"
    d.add_updater(lambda m, dt: m.shift(C.RIGHT * v.get_value() * dt))
    s = Scene(fps=10)
    s.add(d)
    s.timeline = Sequential(v.animate(run_time=0.5).set_value(3.0), Wait(0.2))
    return s
