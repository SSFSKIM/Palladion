"""A no-dt updater shifting a dot a fixed step each frame it is called. One of the updater forms head 1 admits, so it builds both ways."""

from palladion import Dot
from palladion.theme import constants as C
from palladion.timeline import Scene, Sequential, Wait

CLASS = "a"
Y_ROWS: list = []
CAUSES: list = []
SOURCE = "synthetic: an admitted form of head 1's tests"
NAMED_DIFFERENCES: list = []


def nudge(m):
    m.shift(C.RIGHT * 0.01)


def make() -> Scene:
    m = Dot((-3.0, 0.0, 0.0))
    m.node.key = "subject"
    m.add_updater(nudge)
    s = Scene(fps=30)
    s.add(m)
    s.timeline = Sequential(Wait(3.0))
    return s
