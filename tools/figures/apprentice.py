"""The apprentice hears her clock tick: the study's shot of 24 December in the words of a figure. The bench's top is z = 0.

    PALLADION_FIGURES=<folder of figure files> python3 tools/figures/apprentice.py out.png [start stop every [figure]]

A strip by the shot's own camera, under plain light."""
import sys

import numpy as np

from palladion.figures import draft
from palladion.figures.figure import Figure

F = Figure(sys.argv[5] if len(sys.argv) > 5 else "rain", place=(0, 0, -.86))
RF, RP = (.82, .33, .47), (.48, .05, -.87)      # how the hand lies that has the tool
CLOCK = (-.085, -.515, .115)
WHEELS, ASIDE = (-.12, -.535, .10), (.115, -.595, .07)
RIM = (-.051, -.503, .117)
TOOL = np.array([.68, -.30, -.60]); TOOL /= np.linalg.norm(TOOL)
grip = lambda x, y, z, d=TOOL: tuple(np.array(RIM) + (x, y, z) - np.array(d) * .058)

BENT = {"hips": {"nod": -.98, "shift": (.055, -.29, -.10)}, "chest": {"nod": -.30, "turn": .05, "tilt": .06}, "neck": {"nod": .15},
        "head": {"nod": .78, "turn": -.30, "tilt": .10}, "breath": .9}
AT_WORK = {**BENT, "gaze": {"at": CLOCK, "head": 0}, "brows": {"low": .55}, "eyes": {"narrow": .25}, "mouth": {"press": 1.0}, "mouthLeft": .35,
           "right hand": {"at": grip(.008, .006, .012), "with": "pinch", "fingers": RF, "palm": RP, "pinch": 1},
           "left hand": {"at": (.215, -.355, .043), "with": "wrist", "fingers": (-.62, .75, -.16), "palm": (.10, .1, -1), "relaxed": 1}}
A = F.act({
    0: AT_WORK,
    (.2, 1.4): {"right hand": {"at": grip(.0042, .002, .001)}, "head": {"nod": .75}},
    1.67: {"right hand": {"at": grip(-.005, -.004, .001)}, "eyes": {"wide": .15}},                               # the push
    1.95: {"right hand": {"at": grip(.012, .004, .030)}, "chest": {"nod": -.28}},                                # it springs back, and nothing
    2.67: {"gaze": {"at": WHEELS, "head": .1}},
    3.25: {"gaze": {"at": CLOCK, "head": 0}},
    (2.7, 3.7): {"brows": {"sad": .85}, "mouth": {"frown": .4}, "mouthLeft": 0, "breath": .45},                   # doubt
    3.92: {"gaze": {"at": ASIDE, "head": .25}, "head": {"nod": .86, "turn": -.10, "tilt": .03}},
    4.55: {"eyes": {"wide": .1}},                                                                                # it ticks
    4.80: {"gaze": {"at": CLOCK, "head": .3}, "head": {"nod": .77, "turn": -.24, "tilt": .10}, "eyes": {"wide": .8}},
    5.20: {"brows": {"up": .9}, "mouth": {"oh": .5}, "breath": 1.15},
    (5.5, 7.3): {"brows": {"up": .3, "sad": .15}, "mouthSmileLeft": .85, "mouth": {"oh": .05}, "breath": .1},
    (5.9, 7.5): {"mouthSmileRight": .68, "eyes": {"smile": .6}, "head": {"tilt": .28}},
}, blinks=(2.56, 6.42, 8.2), alive=.6, seconds=9)


def eye(t):
    """The study's camera: it creeps nearer."""
    s = t * 24 / 215
    e = np.clip(s, 0, 1)
    u = .7 * s + .3 * e * e * (3 - 2 * e)
    at, to = ((1 - u) * np.array(a) + u * np.array(b) + (0, 0, .86) for a, b in (((.075, -1.22, .25), (.07, -1.13, .25)), ((.025, -.3, .185), (.03, -.3, .198))))
    return draft.Eye(at, to, np.linalg.norm(at - to) * 36 / 42)


if __name__ == "__main__":
    start, stop, every = (float(v) for v in sys.argv[2:5] or (0, 8.8, .375))
    t = np.arange(start, stop + 1e-6, every)
    A.strip(start, stop, every, sys.argv[1], columns=6, size=320, eye=[eye(x) for x in t])
