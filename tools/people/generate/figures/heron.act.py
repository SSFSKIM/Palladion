"""The heron stalks two steps: each foot is lifted high with its toes shut, held, and set down without a ripple."""
import math

TURN = 55                                         # its head is turned to its right at rest
FACE, HEAD = (-.01, -.12, .87), .32
c, s = math.cos(math.radians(TURN)), math.sin(math.radians(TURN))
at = lambda x, y, z=0.0: (c * x - s * y, s * x + c * y, z)  # noqa: E731
RIGHT, LEFT, FAR = (-.064, .063), (.068, .107), .15
ACT = {
    0: {}, (0, .35): {"hips": {"shift": (-.02, .01, -.012), "tilt": .02}},
    (.1, .55): {"right foot": {"at": at(RIGHT[0], RIGHT[1] - .5 * FAR, .11), "nod": -.6}, "right toes shut": .8},
    (.65, .95): {"right foot": {"at": at(RIGHT[0], RIGHT[1] - FAR), "nod": 0}, "right toes shut": 0},
    (.5, 1.1): {"hips": {"shift": (.015, .5 * FAR, -.012), "tilt": -.02}, "neck out": .35},
    (1.0, 1.4): {"left foot": {"at": at(LEFT[0], LEFT[1] - .6 * FAR, .11), "nod": -.6}, "left toes shut": .8},
    (1.5, 1.8): {"left foot": {"at": at(LEFT[0], LEFT[1] - FAR), "nod": 0}, "left toes shut": 0},
    (1.3, 1.9): {"hips": {"shift": (0, FAR, 0), "tilt": 0}, "neck out": .1, "head": {"nod": -.12, "turn": .1}},
}
