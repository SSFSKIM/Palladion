"""Her head: 5.26 m from the chin to the top of the skull. The origin is in its middle, she looks along -y."""
import numpy as np
from solid import *


def side(p):
    """The face is the same left and right."""
    q = p.copy(); q[..., 0] = np.abs(q[..., 0]); return q


def face(p):
    m = side(p)
    d = ball(p, (0, .25, .75), (1.58, 1.95, 1.85))
    d = melt(d, ball(p, (0, -.45, -.1), (1.36, 1.42, 2.3)), .35)
    d = melt(d, ball(m, (.62, -1.08, -.55), (.62, .62, .75)), .4)              # cheeks
    d = melt(d, ball(p, (0, -1.42, -2.02), (.5, .46, .42)), .4)                # chin
    d = melt(d, rod(m, (1.0, -.1, -1.35), (.35, -1.2, -2.0), .42, .36), .35)   # jaw
    d = melt(d, chain(m, [(0, -1.72, .92), (.5, -1.74, .98), (1.02, -1.38, .78)], [.13, .17, .12]), .22)  # brow
    d = cut(d, ball(m, (.60, -2.02, .50), (.47, .36, .30)), .16)              # eye sockets
    d = cut(d, ball(m, (.24, -2.06, .42), (.14, .3, .3)), .14)
    d = np.minimum(d, ball(m, (.6, -1.40, .48), (.42, .40, .38)))             # eyes
    d = cut(d, ball(m, (.585, -1.86, .50), (.13, .13, .14)), .03)                 # the gaze
    d = melt(d, chain(m, [(.25, -1.64, .46), (.42, -1.78, .70), (.68, -1.77, .75), (1.0, -1.48, .52)], [.05, .08, .08, .05]), .04)
    d = melt(d, chain(m, [(.27, -1.63, .41), (.48, -1.74, .23), (.75, -1.70, .22), (.99, -1.47, .44)], [.04, .06, .06, .04]), .05)
    d = melt(d, chain(p, [(0, -1.72, .95), (0, -1.95, .45), (0, -2.22, -.2), (0, -2.34, -.52)], [.15, .15, .185, .2]), .14)  # nose
    d = melt(d, ball(m, (.2, -2.02, -.58), (.15, .23, .15)), .08)
    d = cut(d, ball(m, (.1, -2.2, -.76), (.07, .13, .07)), .05)
    d = cut(d, rod(p, (0, -2.02, -.78), (0, -1.98, -1.0), .05), .08)
    d = melt(d, ball(p, (0, -1.55, -1.2), (.62, .42, .5)), .25)                # the mouth stands forward
    d = melt(d, chain(m, [(0, -1.96, -1.04), (.12, -1.97, -1.01), (.33, -1.84, -1.12), (.5, -1.66, -1.2)], [.09, .10, .075, .03]), .05)
    d = melt(d, chain(m, [(0, -1.93, -1.36), (.2, -1.89, -1.34), (.46, -1.66, -1.22)], [.115, .11, .03]), .05)
    d = cut(d, chain(m, [(0, -2.12, -1.18), (.26, -1.98, -1.185), (.56, -1.72, -1.2)], [.035, .035, .03]), .04)
    d = cut(d, rod(m, (0, -1.98, -1.62), (.2, -1.9, -1.6), .1), .18)
    return d


def hair(p):
    m = side(p)
    x, y, z = m[..., 0], m[..., 1], m[..., 2]
    # Parted in the middle, it is swept back over the ears in thick waves to a knot.
    d = ball(p, (0, .42, .85), (1.98, 2.12, 2.02))
    d = melt(d, chain(m, [(.1, -1.42, 1.78), (.85, -1.3, 1.42), (1.45, -.78, .72), (1.62, -.05, -.12), (1.3, .95, -.6)], [.30, .44, .52, .54, .55]), .3)
    d = melt(d, ball(p, (0, 2.35, -.1), (.95, .85, .9)), .4)
    d = melt(d, ball(p, (0, 1.4, -1.0), (1.15, 1.0, .9)), .5)
    along = 1.05*x + .5*y - .62*z
    lock = 3.9*(z + .55*x) + .75*np.sin(2.4*along) + 1.2*y
    return d - .085*(1 - np.abs(np.sin(1.35*lock))**.8*1.9) - .03*np.sin(5.1*lock + 2*along)


def neck(p):
    x, y, z = np.moveaxis(p, -1, 0)
    d = rod(p, (0, .35, -4.6), (0, .15, -1.2), 1.34, 1.02)
    d = melt(d, chain(side(p), [(1.0, .5, -1.2), (.25, -.95, -3.9)], [.16, .2]), .3)
    return d


def tiara(p):
    """The diadem: a band that leans outward and stands highest over her brow."""
    x, y, z = np.moveaxis(p, -1, 0)
    q = z - .16*(-y)                                                             # it is tipped back
    r = np.hypot(x, y - .3)
    lean = 2.02 + .16*(q - 1.3)
    high = 2.12 + .22*np.clip(-(y - .3)/2, -1.2, 1)
    d = np.maximum(np.abs(r - lean) - .10, np.maximum(1.18 - q, q - high))
    for at, w in ((1.24, .11), (0, 0)):
        if w:
            d = np.minimum(d, np.hypot(r - (2.02 + .16*(at - 1.3)), q - at) - w)
    d = np.minimum(d, np.hypot(r - (2.02 + .16*(high - 1.3)), q - high) - .13)
    return np.maximum(d, y - 1.7)


def head(p):
    d = melt(face(p), neck(p), .35)
    d = np.minimum(d, hair(p))
    d = np.minimum(d, tiara(p))
    return d


BOX = ((-2.75, -2.9, -4.5), (2.75, 3.5, 3.35))
