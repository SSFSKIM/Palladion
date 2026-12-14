"""A square that drifts right and spins by `dt`: a recurrence on its own state, which the
tracer follows today and the narrowed allow-list would bake."""

from palladion import Square
from palladion.theme import constants as C
from palladion.timeline import Scene, Sequential, Wait

CLASS = "a"
Y_ROWS: list = []
SOURCE = "synthetic seed"
NAMED_DIFFERENCES: list = []


def drift(m, dt):
    m.shift(C.RIGHT * 0.5 * dt)
    m.rotate(1.5 * dt)


def make() -> Scene:
    sq = Square(side_length=1.0)
    sq.node.key = "square"
    sq.add_updater(drift)
    s = Scene(fps=10)
    s.add(sq)
    s.timeline = Sequential(Wait(0.5), Wait(0.3))
    return s
