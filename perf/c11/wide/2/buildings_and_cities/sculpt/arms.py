"""The raised arm with its sleeve and its fist, the hand under the tablet, the torch, the tablet, the crown's rays."""
import numpy as np
from solid import *
from robe import smooth

SHOULDER, ELBOW, WRIST = np.array((-3.15, .1, 25.2)), np.array((-4.75, -.2, 30.9)), np.array((-5.0, -.55, 36.3))
FIST = np.array((-5.0, -.75, 37.5))
TORCH = np.array((-5.0, -1.2, 0))                                                # the torch's axis


def right_arm(p):
    x, y, z = np.moveaxis(p, -1, 0)
    bare = chain(p, [ELBOW - (0, 0, 1.5), ELBOW, .45*ELBOW + .55*WRIST, WRIST, FIST], [1.2, 1.12, 1.05, .66, .70], .25)
    # The fist round the handle.
    q = p - TORCH
    d = melt(bare, ball(p, FIST + (0, .12, 0), (.72, .55, .95)), .2)
    for k, h in enumerate((36.78, 37.24, 37.70, 38.16)):
        a = np.linspace(2.5, -1.25, 7) - .1*k
        ring = .50 + .035*np.sin(np.linspace(0, 3, 7))
        d = melt(d, chain(p, [TORCH + (r*np.cos(t), r*np.sin(t), h + .05*np.cos(t)) for t, r in zip(a, ring)], [.235]*5 + [.22, .19], .05), .045)
    d = melt(d, chain(p, [FIST + (.45, .0, .5), FIST + (.6, -.45, .85), FIST + (.35, -.92, 1.02)], [.3, .25, .2]), .12)
    # The sleeve: cloth that has slid down to the elbow, in rings that hang through, and falls from there to the hip.
    ax = ELBOW - SHOULDER; long = np.linalg.norm(ax); ax = ax/long
    t = (p - SHOULDER) @ ax
    off = p - SHOULDER - t[..., None]*ax
    ang = np.arctan2(off[..., 0], -off[..., 1])
    sl = rod(p, SHOULDER - .5*ax, ELBOW - .15*ax, 1.95, 1.52)
    swing = t + .75*np.cos(ang + 1.2) + .25*np.sin(2*ang + 1)
    sl = sl - .17*(1 - np.abs(np.sin(2.15*swing + .5*np.sin(1.3*t)))**.75*1.7)*smooth(-.5, 1.5, t)
    sl = np.maximum(sl, t - (long + .1 + .3*np.sin(3*ang)))
    d = np.minimum(d, sl)
    fall = chain(p, [ELBOW + (-.35, .35, -1.6), (-4.75, .4, 26.2), (-4.55, .45, 21.5), (-4.3, .3, 18)], [.85, 1.25, 1.0, .5], .3)
    fold = 3.0*np.arctan2(y - .3, x + 3.4)*2.2 + .5*np.sin(.5*z)
    fall = fall - .16*(1 - np.abs(np.sin(fold))**.8*1.7)
    return melt(d, fall, .12)


T_AT = np.array((5.15, -2.75, 21.2))
_n = np.array((np.sin(.62)*np.cos(.2), -np.cos(.62)*np.cos(.2), np.sin(.2)))
_u = np.array((np.cos(.62), np.sin(.62), 0))
T_AXES = np.stack([_u, np.cross(_n, _u), _n])                                     # across, up, out


def left_hand(p):
    q = (p - T_AT) @ T_AXES.T
    d = chain(q, [(3.0, -2.2, -2.8), (2.2, -3.3, -.9), (1.2, -3.95, -.25)], [.95, .72, .55], .2)
    d = melt(d, ball(q, (.55, -4.0, -.1), (.95, .36, .6)), .25)
    for k in range(4):
        x0 = 1.15 - .42*k
        d = melt(d, chain(q, [(x0, -4.0, .1), (x0 - .06, -3.95, .55), (x0 - .1, -3.35, .60), (x0 - .1, -2.85 - .06*k, .5)], [.22, .21, .2, .16]), .05)
    return d


def foot(p):
    d = chain(p, [(1.2, -3.6, .7), (1.35, -5.2, .5), (1.4, -5.9, .32)], [.7, .52, .34], .3)
    for k in range(5):
        d = melt(d, chain(p, [(1.05 + .2*k, -5.7, .32), (1.02 + .22*k, -6.3 + .07*abs(k - .8), .2)], [.17, .13 - .008*k]), .05)
    d = np.minimum(d, np.maximum(chain(p, [(1.2, -3.5, .0), (1.45, -6.0, .0)], [.85, .75]), np.abs(p[..., 2]) - .16))
    b = chain(p, [(-1.7, -3.3, .7), (-1.75, -4.7, .5), (-1.8, -5.3, .32)], [.65, .5, .33], .3)
    return np.minimum(d, b)


def lathe(profile, at, n=96):
    profile = np.asarray(profile, float)
    a = np.linspace(0, 2*np.pi, n + 1)
    r, z = profile[:, None, 0], np.repeat(profile[:, 1:2], n + 1, 1)
    return grid(np.stack([r*np.sin(a) + at[0], -r*np.cos(a) + at[1], z + at[2]], -1))


def grid(p):
    """Triangles over rows and columns of points, facing cross(d row, d column) turned over."""
    h, w = p.shape[:2]
    i = np.arange((h - 1)*w).reshape(h - 1, w)[:, :-1].ravel()
    f = np.concatenate([np.stack([i, i + 1, i + w + 1], 1), np.stack([i, i + w + 1, i + w], 1)])
    return p.reshape(-1, 3), f


HANDLE = [(0, 35.35), (.2, 35.4), (.3, 35.6), (.2, 35.85), (.33, 36.0), (.30, 36.3), (.36, 38.5), (.55, 38.7), (.55, 38.85), (.40, 39.05), (.48, 39.4),
          (.78, 39.8), (1.2, 40.1), (1.62, 40.32), (1.85, 40.4), (1.92, 40.55), (1.85, 40.72), (1.05, 40.74), (1.0, 40.8), (.95, 41.35), (1.12, 41.5),
          (1.28, 41.62), (1.26, 41.75), (.9, 41.8), (0, 41.8)]


def flame(n=220, m=200):
    t, a = np.meshgrid(np.linspace(0, 1, m), np.linspace(0, 2*np.pi, n + 1), indexing="ij")
    body = np.interp(t, [0, .05, .16, .32, .5, .68, .84, .95, 1], [.72, .95, 1.18, 1.22, 1.0, .68, .36, .13, 0])
    body = body*(1 + .0*t)
    tw = a + 1.5*t + .35*np.sin(5*t)
    lick = .20*np.abs(np.cos(3*tw))**.6*np.sign(1) + .10*np.abs(np.sin(5*tw + 4*t))**.7
    r = body*(.80 + 1.25*lick*smooth(0, .25, t))
    lean = .55*t**2
    p = np.stack([r*np.sin(a) + TORCH[0] + lean*np.sin(4*t), -r*np.cos(a) + TORCH[1] + .25*np.sin(3*t)*t, 41.75 + 4.35*t + .25*r*np.sin(3*tw)*t], -1)
    return grid(p)


def strokes():
    """JULY IV MDCCLXXVI, in lines and arcs, letter height 1."""
    arc = lambda cx, cy, rx, ry, a, b: [(cx + rx*np.cos(t), cy + ry*np.sin(t)) for t in np.linspace(a, b, 12)]
    pi = np.pi
    return {"J": (.55, [[(.4, 1), (.4, .25)] + arc(.22, .22, .18, .2, 0, -pi)]), "U": (.75, [[(.08, 1), (.08, .3)] + arc(.36, .3, .28, .28, -pi, 0) + [(.64, 1)]]),
            "L": (.58, [[(.08, 1), (.08, .03), (.52, .03)]]), "Y": (.75, [[(.04, 1), (.35, .5), (.35, 0)], [(.66, 1), (.35, .5)]]), "I": (.3, [[(.12, 1), (.12, 0)]]),
            "V": (.75, [[(.04, 1), (.36, 0), (.68, 1)]]), "M": (.95, [[(.06, 0), (.12, 1), (.44, .1), (.76, 1), (.82, 0)]]),
            "D": (.78, [[(.08, .03), (.08, .97), (.25, .97)] + arc(.25, .5, .43, .47, pi/2, -pi/2) + [(.08, .03)]]),
            "C": (.74, [arc(.42, .5, .36, .48, pi/4, 2*pi - pi/4)]), "X": (.72, [[(.05, 1), (.64, 0)], [(.64, 1), (.05, 0)]])}


def tablet(step=.028):
    w, h, deep = 2.07, 3.6, .32
    nx, ny = int(2*w/step), int(2*h/step)
    x, y = np.meshgrid(np.linspace(-w, w, nx), np.linspace(-h, h, ny))
    rel = np.zeros_like(x)
    edge = np.minimum(w - np.abs(x), h - np.abs(y))
    rel += .10*smooth(.50, .44, edge)*1 - .10*smooth(.10, 0, edge)
    ink = np.full(x.shape, 9.)
    S = strokes()
    for text, cy, size in (("JULY", 1.75, .62), ("IV", .85, .62), ("MDCC", -.25, .62), ("LXXVI", -1.15, .62)):
        wide = sum(S[c][0] for c in text)*size
        x0 = -wide/2 + .04
        for c in text:
            adv, lines = S[c]
            for line in lines:
                pts = [(x0 + size*a, cy + size*(b - .5)) for a, b in line]
                for a, b in zip(pts, pts[1:]):
                    a, b = np.array(a), np.array(b); ab = b - a
                    t = np.clip(((x - a[0])*ab[0] + (y - a[1])*ab[1])/(ab @ ab + 1e-9), 0, 1)
                    ink = np.minimum(ink, np.hypot(x - a[0] - t*ab[0], y - a[1] - t*ab[1]))
            x0 += adv*size
    rel += .09*smooth(.085, .045, ink)
    front = np.stack([x, y, deep + rel], -1)
    ring = lambda q, z: np.stack([q[..., 0], q[..., 1], np.full(q.shape[:-1], z)], -1)
    v, f = [], []
    k = 0
    def put(p, turn):
        nonlocal k
        a, b = grid(p); v.append(a); f.append((b if turn else b[:, ::-1]) + k); k += len(a)
    put(front, True)
    back = front.copy(); back[..., 2] = -deep; put(back, False)
    for e, turn in ((front[0], False), (front[-1], True), (front[:, 0], True), (front[:, -1], False)):
        put(np.stack([e, ring(e, -deep)]), turn)
    v = np.concatenate(v)
    return v @ T_AXES + T_AT, np.concatenate(f)


HEAD = np.array((0, -.1, 30.95))


def rays():
    v, f = [], []
    for k in range(-3, 4):
        a = k*27*np.pi/180
        d = np.array((np.sin(a), .10 + .12*np.cos(a), np.cos(a))); d /= np.linalg.norm(d)
        side = np.array((np.cos(a), 0, -np.sin(a))); out = np.cross(d, side)
        c = HEAD + (0, .1, 1.35)
        r0 = 1.25 + .75*abs(np.sin(a))
        tip = c + d*(r0 + 3.7 - .12*abs(k))
        base = [c + d*r0 + s*.34*side + o*.24*out for s, o in ((-1, 0), (0, -1), (1, 0), (0, 1))]
        i = 3*np.arange(6)
        tris = [(base[j], base[(j + 1) % 4], tip) for j in range(4)] + [(base[0], base[2], base[1]), (base[0], base[3], base[2])]
        mid = (sum(base) + tip)/5
        for t in tris:
            n = np.cross(t[1] - t[0], t[2] - t[0])
            if n @ (t[0] - mid) < 0:
                t = (t[0], t[2], t[1])
            f.append((len(v), len(v) + 1, len(v) + 2)); v += list(t)
    return np.array(v), np.array(f)
