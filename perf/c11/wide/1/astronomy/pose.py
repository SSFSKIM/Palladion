"""Where the astronaut, the window and the light stand: metres, x to the right, y out of the window, z up."""
import math

import numpy as np

DEG = math.pi / 180


def turn(axis, a):
    x, y, z = np.asarray(axis, float) / np.linalg.norm(axis)
    K = np.array([[0, -z, y], [z, 0, -x], [-y, x, 0]])
    return np.eye(3) + math.sin(a) * K + (1 - math.cos(a)) * K @ K


FOV = 28 * DEG
EYE = np.array([0.0, -1.36, 0.0])                      # the lens we look through, as it starts
W, H, CORNER = .80, .55, .115                          # the window
AT = np.array([.055, 0, .0])
MOONLIGHT = np.array([.20, 1.0, .27]) / np.linalg.norm([.20, 1.0, .27])   # the way to it
LAMP = np.array([-1.3, -1.5, .75])
BOUNCE = np.array([.88, -.60, .10])                    # what the wall beside the window sends back

f = 28 * DEG                                           # she looks along the window and out of it
HEAD = np.array([-0.190, -0.43, 0.008])
Rh = turn((0, 0, 1), f) @ turn((0, 1, 0), -7 * DEG) @ turn((1, 0, 0), 4 * DEG)
Rb = turn((0, 0, 1), f - 14 * DEG) @ turn((0, 1, 0), 9 * DEG)
CAMERA = HEAD + Rh @ np.array([.150, -.036, -.031])
Rc = Rh @ turn((0, 1, 0), -3 * DEG)
NECK = HEAD + Rh @ np.array([-.044, 0, -.145])
ELBOW = CAMERA + Rc @ np.array([-.07, -.02, -.32])
NAPE = HEAD + Rh @ np.array([-.03, 0, -.10])           # what the head turns about


def window_open(p):
    """How much of the moonlight comes through the window to each point of p (n x 3)."""
    s = -p[:, 1] / MOONLIGHT[1]
    q = np.abs(p + s[:, None] * MOONLIGHT - AT)
    dx, dz = q[:, 0] - (W / 2 - CORNER), q[:, 2] - (H / 2 - CORNER)
    d = np.hypot(np.maximum(dx, 0), np.maximum(dz, 0)) + np.minimum(np.maximum(dx, dz), 0) - CORNER
    return np.clip(.5 - d / (.36 * np.maximum(s, .02)), 0, 1)
