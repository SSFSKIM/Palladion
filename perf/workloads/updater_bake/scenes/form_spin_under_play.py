"""A square spinning by dt while another square fades in: a recurrence beside a play on another object. One of the updater forms head 1 admits, so it builds both ways."""

from palladion import FadeIn, Square
from palladion.theme import constants as C
from palladion.timeline import Scene, Sequential, Wait

CLASS = "a"
Y_ROWS: list = []
CAUSES: list = []
SOURCE = "synthetic: an admitted form of head 1's tests"
NAMED_DIFFERENCES: list = []


def spin(m, dt):
    m.rotate(1.2 * dt)


def make() -> Scene:
    m = Square(side_length=0.8)
    m.node.key = "subject"
    m.add_updater(spin)
    other = Square(side_length=0.4).shift(C.UP * 2.0)
    other.node.key = "other"
    s = Scene(fps=30)
    s.add(m)
    s.timeline = Sequential(Wait(0.5), FadeIn(other, run_time=1.5), Wait(1.0))
    return s
