"""The bear walks two steps, one of its left legs and one of its right, and looks round at us."""
import math

TURN = -48                                        # degrees to its left; its head is turned to its left at rest, so this brings its face to us
FACE, HEAD = (.12, -.62, .98), .62
c, s = math.cos(math.radians(TURN)), math.sin(math.radians(TURN))
at = lambda x, y, z=0.0: (c * x - s * y, s * x + c * y, z)  # noqa: E731    of the figure's own ways, in the scene
PAWS = {"left hind": (.26, .64), "left front": (.12, -.235), "right hind": (-.13, .74), "right front": (-.16, -.245)}
FAR, BACK = .40, .26                              # it sets out from so far behind its place, for a camera that stands still
SETS_OUT = {"left hind": .05, "left front": .38, "right hind": .85, "right front": 1.18}
ACT = {0: {"head": {"nod": -.05}, "hips": {"shift": (0, -BACK, -.02)}, **{f"{paw} paw": {"at": at(x, y + BACK)} for paw, (x, y) in PAWS.items()}},
       (.05, 1.9): {"hips": {"shift": (0, FAR - BACK, -.02)}}}
for paw, (x, y) in PAWS.items():
    t, front = SETS_OUT[paw], "front" in paw
    ACT[t, t + .30] = {f"{paw} paw": {"at": at(x, y + BACK - .55 * FAR, .09 if front else .045), "nod": -.55 if front else -.25}}
    ACT[t + .26, t + .58] = {f"{paw} paw": {"at": at(x, y + BACK - FAR), "nod": 0}}
ACT[.55] = {"chest": {"turn": .03}, "head": {"nod": -.12, "turn": -.05}}
ACT[1.2] = {"chest": {"turn": -.03}, "head": {"nod": -.02, "turn": .05}}
ACT[1.75] = {"head": {"nod": .04, "turn": .22, "tilt": .06}, "left ear back": .5}
