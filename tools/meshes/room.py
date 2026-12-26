"""The room that both engines draw: a wooden table by a window at the left, a cool light from behind, a dim room. Things are 1 along their longer side."""
import numpy as np

PRESS = .006  # it sinks into the table by this much
S = 1.35
# where, size, colour, lux at the thing, casts shadows
LAMPS = [
    ((-1.9 * S, -.9 * S, 1.3 * S + .4), (1.6 * S, 2 * S), "#e9f0ff", 7.0, True),
    ((1.5 * S, 1.9 * S, 1.0 * S + .4), (.5 * S, .9 * S), "#ffd9ad", 5.0, True),
    ((1.6 * S, -2.4 * S, .7 * S + .4), (3 * S, 2 * S), "#ffe9d2", 1.3, False),
]
BEHIND = 4.0


def placed(shot, fov):
    """The photograph of a room behind the thing, wide enough for the whole view."""
    far = shot["wide"] / 2 / (np.tan(fov / 2) * 16 / 9)
    way = np.radians(90 + shot["side"])
    wide = (far + BEHIND) * np.tan(fov / 2) * 16 / 9 * 2 * 1.6
    to = shot["to"]
    return {"wall": dict(wide=float(wide), way=float(way), at=(float(to[0] + BEHIND * np.cos(way)), float(to[1] + BEHIND * np.sin(way)), float(to[2] + .12 * wide)))}
