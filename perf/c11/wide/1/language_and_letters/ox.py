"""An ox's head that turns into the letter A: five poses of the same strokes, and how they pass into each other.

Every pose is written with the snout (later the peak of the A) at the bottom; the whole then turns by half a turn, clockwise.
Strokes: the left side from the snout over the brow to the tip of the horn, the right one, the bar across, two eyes, two feet
(the serifs) and the cut at the peak."""

import numpy as np

SIDE, BAR = 22, 7


def smooth(x):
    x = np.clip(x, 0, 1)
    return x * x * x * (x * (6 * x - 15) + 10)


def run(points, widths, n):
    """`n` places evenly along a smooth line through `points`, with their half widths."""
    p = np.array(points, float)
    if len(p) > 2:
        q = np.vstack([2 * p[0] - p[1], p, 2 * p[-1] - p[-2]])
        fine = [.5 * (2 * b + (c - a) * u + (2 * a - 5 * b + 4 * c - d) * u * u + (3 * b - a - 3 * c + d) * u ** 3)
                for a, b, c, d in zip(q, q[1:], q[2:], q[3:]) for u in np.linspace(0, 1, 24, endpoint=False)]
        p = np.array([*fine, p[-1]])
    s = np.r_[0, np.cumsum(np.hypot(*np.diff(p, axis=0).T))]
    at = np.linspace(0, s[-1], n)
    w = np.interp(at / s[-1], np.linspace(0, 1, len(widths)), widths)
    return np.column_stack([np.interp(at, s, p[:, 0]), np.interp(at, s, p[:, 1]), w])


def pose(left, right, bar, eyes, feet, peak):
    return np.vstack([left, right, bar, eyes, *feet, peak])


def foot(x, y, wide, w):
    return np.array([(x - wide, y + w * .7, w * .3), (x, y, w), (x + wide, y + w * .7, w * .3)])


def poses():
    # Sinai, about 1800 BC: an ox's head
    horn = [(0, -.98), (-.17, -.86), (-.25, -.5), (-.37, -.05), (-.47, .2), (-.8, .38), (-.98, .68), (-.86, 1.02), (-.66, 1.13)]
    wide = [.07, .078, .078, .078, .085, .092, .085, .06, .022]
    ox = pose(run(horn, wide, SIDE), run([(-x, y) for x, y in horn], wide, SIDE),
              run([(-.8, .06), (-.47, .2), (0, .24), (.47, .2), (.8, .06)], [.05, .075, .08, .075, .05], BAR),
              np.array([(-.17, -.1, .075), (.17, -.1, .075)]), [foot(-.66, 1.13, .01, .0), foot(.66, 1.13, .01, .0)], foot(0, -.98, .02, .02))
    # Byblos, about 1000 BC: three straight cuts
    aleph = pose(run([(0, -.92), (-.33, -.05), (-.63, .72)], [.075, .08, .07], SIDE), run([(.0, -.92), (.3, -.05), (.52, .62)], [.075, .08, .07], SIDE),
                 run([(-1.02, .06), (0, .0), (.98, -.1)], [.07, .082, .065], BAR),
                 np.array([(-.12, -.0, -.5), (.12, -.0, -.5)]), [foot(-.63, .72, .01, .0), foot(.52, .62, .01, .0)], foot(0, -.92, .02, .02))
    # Attica, about 600 BC
    alpha = pose(run([(0, -.95), (-.36, .0), (-.66, .95)], [.07, .075, .07], SIDE), run([(0, -.95), (.34, .0), (.6, .95)], [.07, .075, .07], SIDE),
                 run([(-.47, .40), (-.09, .16), (.29, -.08)], [.06, .068, .06], BAR),
                 np.array([(-.1, .1, -.6), (.1, .1, -.6)]), [foot(-.66, .95, .01, .0), foot(.6, .95, .01, .0)], foot(0, -.95, .02, .02))
    # Rome, AD 113
    roman = pose(run([(.0, -1.0), (-.38, .0), (-.74, .95)], [.125, .125, .13], SIDE), run([(-.03, -1.02), (.35, .0), (.7, .95)], [.045, .05, .055], SIDE),
                 run([(-.5, .30), (0, .30), (.45, .30)], [.045, .043, .045], BAR),
                 np.array([(-.1, .1, -.6), (.1, .1, -.6)]), [foot(-.75, .965, .30, .062), foot(.71, .965, .25, .05)], foot(-.0, -1.0, .05, .04))
    return [ox, aleph, alpha, roman]


# When the light that runs through the sign from its peak comes to each point, 0 to 1.
ORDER = np.r_[np.linspace(0, .85, SIDE), np.linspace(0, .85, SIDE), np.linspace(.55, .9, BAR), 0, 0, 1, .85, 1, 1, .85, 1, 0, 0, 0]
LINKS = np.r_[np.ones(SIDE - 1), 0, np.ones(SIDE - 1), 0, np.ones(BAR - 1), 0, 0, 0, 1, 1, 0, 1, 1, 0, 1, 1, 0]


def at(times, keys, turns):
    """Points at each of `times`: `keys` are (start, end) of the way from a pose to the next, `turns` the angle of each pose."""
    p = poses()
    out = []
    for t in times:
        now, angle = p[0], turns[0]
        for k, (a, b) in enumerate(keys):
            s = smooth((t - a) / (b - a))
            now, angle = now + s * (p[k + 1] - p[k]), angle + s * (turns[k + 1] - turns[k])
        out.append(turned(now, angle))
    return np.array(out)


def turned(p, degrees):
    c, s = np.cos(np.radians(degrees)), np.sin(np.radians(degrees))
    return np.column_stack([c * p[:, 0] - s * p[:, 1], s * p[:, 0] + c * p[:, 1], p[:, 2]])


TURNS = (0, -90, -174, -180)

if __name__ == "__main__":
    from PIL import Image
    c = np.linspace(-1.35, 1.35, 300)
    x, y = np.meshgrid(c, -c)
    row = []
    keys = [(0, 1), (1, 2), (2, 3)]
    for t in np.linspace(0, 3, 10):
        q = at([t], keys, TURNS)[0]
        d = np.full(x.shape, 9.)
        for i in range(len(q)):
            a, b = q[i], q[i + 1] if LINKS[i] else q[i]
            v = b[:2] - a[:2]
            h = np.clip(((x - a[0]) * v[0] + (y - a[1]) * v[1]) / max(v @ v, 1e-9), 0, 1)
            d = np.minimum(d, np.hypot(x - a[0] - h * v[0], y - a[1] - h * v[1]) - (a[2] + h * (b[2] - a[2])))
        row.append(np.uint8(np.clip(.5 + d / .02, 0, 1) * 255))
    Image.fromarray(np.vstack([np.hstack(row[:5]), np.hstack(row[5:])])).save("/tmp/ox_sheet.png")
