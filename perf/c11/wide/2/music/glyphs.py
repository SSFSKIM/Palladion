"""Music as an engraver cuts it: every sign is a few rings, in staff spaces, y up from the staff's lowest line; and what they weigh as solids."""

import math

import numpy as np

from people import soft, spline, triangles


# ---------------------------------------------------------------- a piece: rings, how thick it is, how round its edge
def ring(points, deep=.16, bevel=.03):
    return ("ring", np.asarray(points, float), deep, bevel)


def band(line, widths, deep=.16, bevel=.025, n=None, at=None):
    """A stroke along a smooth open line, as wide as `widths` say at the shares `at` of its length."""
    p = np.asarray(line, float)
    k = len(p)
    q = np.concatenate([[2*p[0] - p[1]], p, [2*p[-1] - p[-2]]])
    out = []
    for i in range(1, k):
        a, b, c, d = q[i - 1], q[i], q[i + 1], q[i + 2]
        t = np.linspace(0, 1, 20, endpoint=False)[:, None]
        out.append(.5*(2*b + (c - a)*t + (2*a - 5*b + 4*c - d)*t**2 + (3*b - a - 3*c + d)*t**3))
    c = np.concatenate([*out, p[-1:]])
    s = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(c, axis=0), axis=1))])
    n = n or max(int(s[-1]/.16), 8)
    u = np.linspace(0, s[-1], n)
    c = np.stack([np.interp(u, s, c[:, 0]), np.interp(u, s, c[:, 1])], 1)
    d = np.gradient(c, axis=0)
    d /= np.linalg.norm(d, axis=1, keepdims=True)
    w = spline(np.linspace(0, 1, len(widths)) if at is None else at, widths, u/s[-1])[:, None]/2
    side = np.stack([-d[:, 1], d[:, 0]], 1)*w
    return ("band", c + side, c - side, deep, bevel)


def hoop(outer, inner, deep=.2, bevel=.04):
    """A ring with a hole."""
    return ("hoop", np.asarray(outer, float), np.asarray(inner, float), deep, bevel)


def oval(x, y, a, b, turn=0., n=28):
    t = np.linspace(0, math.tau, n, endpoint=False)
    c, s = math.cos(turn), math.sin(turn)
    u, v = a*np.cos(t), b*np.sin(t)
    return np.stack([x + c*u - s*v, y + s*u + c*v], 1)


def box(x0, y0, x1, y1, deep=.13, bevel=.02):
    return ring([(x0, y0), (x1, y0), (x1, y1), (x0, y1)], deep, bevel)


# ---------------------------------------------------------------- signs
STEM = .13


def head(x, y, kind):
    """`kind` 4 is black, 2 is half, 1 a whole note."""
    if kind >= 4:
        return [ring(oval(x, y, .64, .46, .36, 30), .46, .17)]
    if kind == 2:
        return [hoop(oval(x, y, .64, .46, .36, 30), oval(x, y, .54, .235, .52, 30), .34, .05)]
    return [hoop(oval(x, y, .86, .50, 0, 34), oval(x, y, .33, .42, .35, 34), .34, .05)]


def ledgers(x, step):
    out = []
    for s in range(10, step + 1, 2):
        out.append(box(x - .95, s/2 - .075, x + .95, s/2 + .075))
    for s in range(-2, step - 1, -2):
        out.append(box(x - .95, s/2 - .075, x + .95, s/2 + .075))
    return out


def flag(x, y, up):
    k = 1 if up else -1
    return [band([(x, y), (x + .25, y - .75*k), (x + .95, y - 1.5*k), (x + .72, y - 2.7*k)], (.30, .42, .26, .07), .12)]


def note(steps, kind=4, up=True, dots=0, tail=False, x=0., long=3.5):
    """A note or a chord on one stem: `steps` count from the staff's lowest line, two to a space."""
    out, ys = [], sorted(s/2 for s in steps)
    for i, s in enumerate(sorted(steps)):
        out += head(x, s/2, kind) + ledgers(x, s)
        if dots:
            out += [ring(oval(x + 1.15 + .55*d, s/2 + (.5 if s % 2 == 0 else 0), .20, .20, n=14), .30, .10) for d in range(dots)]
    if kind != 1:
        if up:
            top = max(ys[-1] + long, 2)
            out.append(box(x + .60 - STEM, ys[0] + .12, x + .60, top, .13, .02))
            out += flag(x + .60 - STEM/2, top, True) if tail else []
        else:
            low = min(ys[0] - long, 2)
            out.append(box(x - .60, low, x - .60 + STEM, ys[-1] - .12, .13, .02))
            out += flag(x - .60 + STEM/2, low, False) if tail else []
    return out


def beamed(xs, steps, up=True, beams=1, long=3.4, lean=None):
    """Notes under one beam."""
    ys = [s/2 for s in steps]
    k = 1 if up else -1
    side = .60 - STEM/2 if up else -.60 + STEM/2
    lean = np.clip((ys[-1] - ys[0])*.35, -1, 1) if lean is None else lean
    at = lambda x: (x - xs[0])/(xs[-1] - xs[0])*lean  # noqa: E731
    base = (max if up else min)(y + k*long - at(x) for x, y in zip(xs, ys))
    out = []
    for x, y, s in zip(xs, ys, steps):
        end = base + at(x)
        lo, hi = sorted((y + .12*k, end))
        out += head(x, y, 4) + ledgers(x, s) + [box(x + side - STEM/2, lo, x + side + STEM/2, hi)]
    for b in range(beams):
        y0, y1 = base - k*.75*b, base + lean - k*.75*b
        a, c = xs[0] + side - STEM/2, xs[-1] + side + STEM/2
        out.append(ring([(a, y0 - .25), (c, y1 - .25), (c, y1 + .25), (a, y0 + .25)], .30, .03))
    return out


def sharp(x, y):
    out = [box(x - .27, y - 1.35, x - .15, y + 1.15), box(x + .15, y - 1.15, x + .27, y + 1.35)]
    for d in (-.5, .5):
        out.append(ring([(x - .5, y + d - .28), (x + .5, y + d + .04), (x + .5, y + d + .30), (x - .5, y + d - .02)], .18, .02))
    return out


def natural(x, y):
    out = [box(x - .33, y - .75, x - .21, y + 1.4), box(x + .21, y - 1.4, x + .33, y + .75)]
    for d in (-.5, .5):
        out.append(ring([(x - .3, y + d - .24), (x + .3, y + d - .04), (x + .3, y + d + .24), (x - .3, y + d + .04)], .18, .02))
    return out


def flat(x, y):
    return [box(x - .42, y - .65, x - .30, y + 1.75),
            band([(x - .36, y + .28), (x + .05, y + .50), (x + .30, y + .22), (x + .02, y - .25), (x - .36, y - .60)], (.10, .20, .30, .20, .08), .16)]


def treble(x=0., y=1.):
    """The G clef; y is where the G line runs."""
    line = [(.02, -.52), (-.42, -.22), (-.36, .42), (.22, .72), (.86, .26), (.78, -.62), (.08, -1.02), (-.86, -.72), (-1.20, .20), (-.78, 1.42), (.12, 2.42),
            (.70, 3.35), (.66, 4.42), (.36, 4.86), (.02, 4.30), (-.06, 3.30), (.16, 1.50), (.46, -.60), (.62, -1.80), (.44, -2.52), (-.12, -2.74), (-.46, -2.30)]
    p = np.array(line) + (x, y)
    w = [.10, .16, .30, .36, .40, .30, .20, .40, .50, .42, .36, .42, .26, .12, .34, .30, .17, .16, .16, .15, .16, .20]
    s = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(p, axis=0), axis=1))])
    return [band(p, w, .22, .035, at=s/s[-1]), ring(oval(x - .28, y - 2.22, .34, .34), .36, .12)]


def bass(x=0., y=3.):
    """The F clef; y is where the F line runs."""
    p = np.array([(-.72, -.02), (-.70, .52), (-.10, 1.0), (.62, .72), (.86, -.05), (.48, -1.10), (-.30, -2.0), (-1.05, -2.55)]) + (x, y)
    return [band(p, (.10, .16, .22, .40, .52, .38, .20, .06), .22, .035), ring(oval(x - .50, y - .02, .30, .30), .36, .12),
            *(ring(oval(x + 1.35, y + d, .20, .20, n=16), .30, .10) for d in (-.5, .5))]


def cut_time(x=0., y=2.):
    p = np.array([(.62, .52), (.30, .92), (-.22, .94), (-.68, .40), (-.70, -.40), (-.22, -.94), (.34, -.90), (.68, -.42)]) + (x, y)
    return [band(p, (.10, .16, .24, .42, .42, .24, .14, .06), .2), ring(oval(x + .50, y + .52, .22, .24, n=16), .28, .09), box(x - .02, y - 1.6, x + .11, y + 1.6)]


def rest4(x=0., y=2.):
    p = np.array([(-.22, 1.50), (.10, 1.02), (.30, .66), (-.12, .22), (.02, -.20), (.42, -.72)]) + (x, y)
    q = np.array([(.42, -.72), (-.10, -.50), (-.34, -.90), (.02, -1.46)]) + (x, y)
    return [band(p, (.08, .22, .46, .52, .30, .08), .2, .03), band(q, (.10, .34, .36, .05), .2, .03)]


def rest8(x=0., y=2.):
    return [ring(oval(x - .30, y + .52, .27, .27, n=16), .32, .10), band(np.array([(-.34, .30), (.02, .26), (.42, .66), (.12, -.30), (-.14, -1.20)]) + (x, y), (.08, .14, .12, .13, .13), .16)]


def slur(x0, x1, y, high, over=True, y1=None):
    y1 = y if y1 is None else y1
    k = 1 if over else -1
    t = np.linspace(0, 1, 9)
    p = np.stack([x0 + (x1 - x0)*t, y + (y1 - y)*t + k*high*(4*t*(1 - t))**.8], 1)
    return [band(p, (.07, .20, .27, .20, .07), .13, .03, n=40)]


def hairpin(x0, x1, y=0., wide=1.1):
    """It dies away."""
    return [band([(x0, y + k*wide/2), ((x0 + x1)/2, y + k*wide/4), (x1, y)], (.13, .13, .13), .13, .02, n=12) for k in (-1, 1)]


def fermata(x=0., y=0.):
    t = np.linspace(math.pi, 0, 9)
    return [band(np.stack([x + 1.25*np.cos(t), y + 1.25*np.sin(t)], 1), (.08, .22, .40, .22, .08), .16, .03, n=30), ring(oval(x, y + .28, .24, .24, n=16), .28, .09)]


# ---------------------------------------------------------------- solids
def mesh(pieces, scale):
    """Points and triangles of `pieces`, half of their depth to either side of z = 0; `scale` metres a staff space."""
    V, F = [], []
    n0 = 0

    def add(v, f):
        nonlocal n0
        V.append(np.asarray(v, float))
        F.append(np.asarray(f, int) + n0)
        n0 += len(v)

    def inset(p, b):
        d = np.roll(p, -1, 0) - np.roll(p, 1, 0)
        a, c = p - np.roll(p, 1, 0), np.roll(p, -1, 0) - p
        na = np.stack([a[:, 1], -a[:, 0]], 1)/(np.linalg.norm(a, axis=1, keepdims=True) + 1e-12)
        nc = np.stack([c[:, 1], -c[:, 0]], 1)/(np.linalg.norm(c, axis=1, keepdims=True) + 1e-12)
        m = na + nc
        m /= np.maximum((m*m).sum(1, keepdims=True), .35)/2
        return p - b*m

    def shell(p, deep, bevel, cap, steps=2):
        """A counter-clockwise ring as a body with rounded edges; `cap` its triangles."""
        k = len(p)
        rows = []
        for sgn in (1, -1):
            angles = np.linspace(0, math.pi/2, steps + 1)
            angles = angles[::-1] if sgn > 0 else angles
            for a in angles:
                rows.append((bevel*(1 - math.cos(a)), sgn*(deep/2 - bevel + bevel*math.sin(a))))
        v = np.concatenate([np.c_[inset(p, i) if i > 1e-9 else p, np.full(k, z)] for i, z in rows])
        f = []
        i = np.arange(k)
        j = (i + 1) % k
        for r in range(len(rows) - 1):
            a, b = r*k, (r + 1)*k                         # a is the higher
            f += [np.stack([a + i, b + i, b + j], 1), np.stack([a + i, b + j, a + j], 1)]
        last = (len(rows) - 1)*k
        f += [np.asarray(cap), np.asarray(cap)[:, ::-1] + last]
        add(v, np.concatenate(f))

    for p in pieces:
        kind, *rest = p
        if kind == "ring":
            q, deep, bevel = rest
            area = np.sum(q[:, 0]*np.roll(q[:, 1], -1) - np.roll(q[:, 0], -1)*q[:, 1])
            q = q if area > 0 else q[::-1]
            shell(q, deep, bevel, triangles(q))
        elif kind == "band":
            a, b, deep, bevel = rest
            n = len(a)
            q = np.concatenate([b, a[::-1]])            # b is the right side: counter-clockwise
            i = np.arange(n - 1)
            cap = np.concatenate([np.stack([i, i + 1, 2*n - 2 - i], 1), np.stack([i, 2*n - 2 - i, 2*n - 1 - i], 1)])
            shell(q, deep, bevel, cap)
        else:
            o, h, deep, bevel = rest
            k = len(o)
            j = np.argmin(((h[None] - o[:1, None])**2).sum(-1)[0])
            h = np.roll(h, -j, 0)
            i = np.arange(k)
            n = (i + 1) % k
            z = deep/2
            v = np.concatenate([np.c_[inset(o, bevel), np.full(k, z)], np.c_[inset(h, -bevel), np.full(k, z)], np.c_[o, np.full(k, z - bevel)], np.c_[h, np.full(k, z - bevel)],
                                np.c_[inset(o, bevel), np.full(k, -z)], np.c_[inset(h, -bevel), np.full(k, -z)], np.c_[o, np.full(k, bevel - z)], np.c_[h, np.full(k, bevel - z)]])
            quad = lambda a, b, c, d: np.concatenate([np.stack([a, b, c], 1), np.stack([a, c, d], 1)])  # noqa: E731
            O, H, OO, HH, o2, h2, oo2, hh2 = (m*k for m in range(8))
            f = [quad(O + i, O + n, H + n, H + i), quad(OO + i, OO + n, O + n, O + i), quad(H + i, H + n, HH + n, HH + i), quad(oo2 + i, oo2 + n, OO + n, OO + i),
                 quad(HH + i, HH + n, hh2 + n, hh2 + i), quad(o2 + i, o2 + n, oo2 + n, oo2 + i), quad(hh2 + i, hh2 + n, h2 + n, h2 + i), quad(h2 + i, h2 + n, o2 + n, o2 + i)]
            add(v, np.concatenate(f))
    return np.concatenate(V)*scale, np.concatenate(F)


def rings(pieces):
    """The outlines alone, to draw flat: (ring, is it a hole)."""
    out = []
    for p in pieces:
        if p[0] == "ring":
            out.append((p[1], False))
        elif p[0] == "band":
            out.append((np.concatenate([p[1], p[2][::-1]]), False))
        else:
            out += [(p[1], False), (p[2], True)]
    return out
