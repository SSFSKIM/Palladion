"""A no-dt updater shifting a dot a fixed step each frame it is called. One of the updater forms head 1 admits, so it builds both ways."""

from palladion import Dot
from palladion.theme import constants as C
from palladion.timeline import Scene, Sequential, Wait

CLASS = "a"
Y_ROWS: list = []
CAUSES: list = []
SOURCE = "synthetic: an admitted form of head 1's tests"
_NAMED = ("M1 stepped-bake page, section 4, the binding first-sample instant: the bake's sample 0 is its first recorded call (the call at the window's first frame, at dt 0: schedule.FIRST_FRAME), while the traced form keeps head 1's named difference (a window's first write shows one frame late). A no-dt step writes the same amount at that call, so the traced build stays one call behind at every frame of the window; a dt step's call there, at dt 0, writes nothing, which is why only this form shows it. Neither is Manim's frame: its lone wait here is static (no updater takes dt) and calls nothing, head 1's named lone-wait step on the default clock; frame_clock=\"manim\" reproduces the static wait on both paths.")
NAMED_DIFFERENCES: list = [
    {"key": "subject", "property": p, "frames": "0:91", "named": _NAMED} for p in ("translation", "world")
]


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
