"""Twenty squares, each with the same dt recurrence, at 60 fps for 10 s: twenty handles in force every frame."""

from palladion import Square
from palladion.theme import constants as C
from palladion.timeline import Scene, Sequential, Wait

CLASS = "a"
Y_ROWS: list = []
CAUSES: list = []
SOURCE = "synthetic: seed_dt_spin scaled"
NAMED_DIFFERENCES: list = []


def drift(m, dt):
    m.shift(C.RIGHT * 0.05 * dt)
    m.rotate(1.5 * dt)


def make() -> Scene:
    s = Scene(fps=60)
    for i in range(20):
        sq = Square(side_length=0.3)
        sq.move_to((-6.0 + 0.6 * (i % 20), 3.0 - 0.6 * (i // 20), 0.0))
        sq.node.key = f"square{i}"
        sq.add_updater(drift)
        s.add(sq)
    s.timeline = Sequential(Wait(10.0))
    return s
