"""A circle growing by a factor of (1 + 0.1 dt) a frame: a multiplicative recurrence. One of the updater forms head 1 admits, so it builds both ways."""

from palladion import Circle
from palladion.theme import constants as C
from palladion.timeline import Scene, Sequential, Wait

CLASS = "a"
Y_ROWS: list = []
CAUSES: list = []
SOURCE = "synthetic: an admitted form of head 1's tests"
NAMED_DIFFERENCES: list = []


def grow(m, dt):
    m.scale(1.0 + 0.1 * dt)


def make() -> Scene:
    m = Circle(radius=0.5)
    m.node.key = "subject"
    m.add_updater(grow)
    s = Scene(fps=30)
    s.add(m)
    s.timeline = Sequential(Wait(3.0))
    return s
