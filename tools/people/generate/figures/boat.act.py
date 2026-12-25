"""One stroke of both oars by nobody that is seen: out over the water, in, through, out again, and the boat gives a little with each."""
ACT = {
    0: {"stroke": .2, "dip": -.3, "feather": .8},
    (.0, .55): {"stroke": -.9, "dip": -.35},
    (.45, .65): {"feather": 0, "dip": .8},
    (.62, .8): {"hips": {"shift": (0, -.02, 0), "nod": -.006}},
    (.65, 1.35): {"stroke": .85},
    (.8, 1.4): {"hips": {"shift": (0, .12, 0), "nod": .012}},
    (1.32, 1.5): {"dip": -.35, "feather": .8},
    (1.5, 2.0): {"stroke": -.1, "hips": {"shift": (0, .15, 0), "nod": 0}},
}
TURN = -38
FACE, HEAD = (.35, -.25, .78), 1.15
