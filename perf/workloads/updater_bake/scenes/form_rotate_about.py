"""A square turning about the origin by dt: a recurrence on its own state. One of the updater forms head 1 admits, so it builds both ways."""

from palladion import Square
from palladion.theme import constants as C
from palladion.timeline import Scene, Sequential, Wait

CLASS = "a"
Y_ROWS: list = []
CAUSES: list = []
SOURCE = "synthetic: an admitted form of head 1's tests"
NAMED_DIFFERENCES: list = []


def turn(m, dt):
    m.rotate(0.8 * dt, about_point=C.ORIGIN)


def make() -> Scene:
    m = Square(side_length=0.5).shift(C.RIGHT * 2.0)
    m.node.key = "subject"
    m.add_updater(turn)
    s = Scene(fps=30)
    s.add(m)
    s.timeline = Sequential(Wait(3.0))
    return s
