"""Two hundred still circles and one square with a dt recurrence, at 30 fps for 5 s: the second
compile of a large scene is most of what the bake adds here, the loop little."""

from palladion import Circle, Square
from palladion.theme import constants as C
from palladion.timeline import Scene, Sequential, Wait

CLASS = "a"
Y_ROWS: list = []
CAUSES: list = []
SOURCE = "synthetic: compile-heavy"
NAMED_DIFFERENCES: list = []


def spin(m, dt):
    m.rotate(1.0 * dt)


def make() -> Scene:
    s = Scene(fps=30)
    for i in range(200):
        c = Circle(radius=0.08)
        c.move_to((-6.5 + 0.65 * (i % 20), 3.5 - 0.7 * (i // 20), 0.0))
        c.node.key = f"c{i}"
        s.add(c)
    sq = Square(side_length=1.0)
    sq.node.key = "square"
    sq.add_updater(spin)
    s.add(sq)
    s.timeline = Sequential(Wait(5.0))
    return s
