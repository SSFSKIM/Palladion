"""One act for any figure that stands: waiting, a thought, a sound behind, someone known, a wave.

    PALLADION_FIGURES=<folder of figure files> python3 tools/figures/waiting.py out.png [figure [start stop every]]

It says nothing of the figure's size or rig: places are the figure's own, or in the measure of its height."""
import sys

from palladion.figures import draft
from palladion.figures.figure import Figure

NAME = sys.argv[2] if len(sys.argv) > 2 else "rain"
F = Figure(NAME)
TALL = F.eye(F.state(), "left")[0, 2]                        # how high its eyes are
at = lambda left, forward, up: (left * TALL, -forward * TALL, up * TALL)  # noqa: E731
YOU, FLOOR, ABOVE = at(.35, 2.2, 1.0), at(-.5, 1.0, 0), at(.9, 1.4, 1.6)

A = F.act({
    0: {"gaze": FLOOR, "head": {"nod": -.10, "tilt": .06}, "eyes": {"low": .35}, "mouth": {"press": .4}, "hips": {"shift": (.02, 0, -.004), "tilt": .03}, "chest": {"tilt": -.05}},
    (.5, 1.3): {"right hand": {"at": "chin", "with": "fingers", "point": .5, "relaxed": .5, "palm": "back", "fingers": {"up": 1, "in": .5}}, "brows": {"low": .5}, "head": {"nod": -.05, "tilt": .14}},
    1.6: {"gaze": ABOVE, "eyes": {"narrow": .3}, "mouth": {"smirk": .7}, "right brow": {"up": .7}},                  # a thought
    3.2: {"gaze": {"at": YOU, "head": .7}, "head": {"nod": .02, "tilt": 0}, "eyes": {"wide": .8}, "brows": {"up": .9}, "mouth": {"oh": .35}},        # someone calls
    3.9: {"chest": {"turn": .16, "tilt": 0}, "right hand": {"at": "right side", "relaxed": 1}},
    4.3: {"face": "happy", "head": {"nod": .06, "tilt": -.08}},
    (4.2, 4.8): {"left hand": {"at": at(.24, .20, 1.02), "open": 1, "fingers": {"up": 1, "out": .1}, "palm": "forward"}},
    5.05: {"left hand": {"at": at(.29, .20, 1.01), "fingers": {"up": 1, "out": .5}}},
    5.30: {"left hand": {"at": at(.23, .20, 1.02), "fingers": {"up": 1, "in": .15}}},
    5.55: {"left hand": {"at": at(.29, .20, 1.01), "fingers": {"up": 1, "out": .5}}},
    5.85: {"left hand": {"at": at(.25, .20, 1.02), "fingers": {"up": 1, "out": .1}}},
    6.3: {"face": "laughing", "head": {"nod": .14, "tilt": -.14}, "chest": {"nod": .05}},
    6.9: {"left hand": {"at": "left side", "relaxed": 1}},
    7.3: {"face": "tender", "head": {"nod": 0, "tilt": -.05}, "chest": {"nod": 0}},
}, seconds=8)

if __name__ == "__main__":
    start, stop, every = (float(v) for v in sys.argv[3:6] or (0, 8, .25))
    A.strip(start, stop, every, sys.argv[1], columns=11, size=240, eye=draft.Eye(at(.5, 2.0, .98), at(.02, 0, .84), .62 * TALL))
