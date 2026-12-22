"""One raindrop's round trip: a thirty-second illustrated film in six scenes, original art throughout.

Run through tools/env python3 scene.py --build --out DIR (or --encode).
A drop leaves the sea at dawn, grows inside a cloud, falls on a forest in a storm, follows a river through a town,
reaches the sea again, and is last seen as the planet it goes round. Every shape is drawn by the code below; what
sways, swims, walks or breaks is a path whose points move, not a rigid sprite.
"""
import math
from random import Random

import palladion
from palladion.core import ExprPath, Group, Path, Scene, Tracker
from palladion.expr import Expr, cos, maximum, minimum, mod, sin, sqrt, where

W, H, TAU = 1600, 900, 2*math.pi

# The director's note: the mill wheel sets the pace of the street, in degrees a second.
WHEEL_SPEED = 62


# --- The drawing kit. Artboard coordinates: 1600 x 900, y down, angles in degrees clockwise. ---

def rgb(ink):
    return tuple(v / 255 for v in bytes.fromhex(ink))


def ramp(inks, n):
    """`n` flat steps through `inks`: what this film has in place of a gradient."""
    stops, out = [rgb(i) for i in inks], []
    for k in range(n):
        at = k*(len(stops) - 1)/max(1, n - 1)
        i = min(int(at), len(stops) - 2)
        out.append(tuple(a + (b - a)*(at - i) for a, b in zip(stops[i], stops[i + 1])))
    return out


def mix(a, b, share):
    a, b = (rgb(i) if isinstance(i, str) else i for i in (a, b))
    return tuple(x + (y - x)*share for x, y in zip(a, b))


def draw(verbs, points, ink, width=0, opacity=1, x=0, y=0):
    """A path. Its points stay with the renderer if none is an expression of the clock."""
    moving = any(isinstance(c, Expr) for p in points for c in p)
    shape = (ExprPath if moving else Path)(verbs, [(px, -py) for px, py in points], cap="round", join="round")
    ink = rgb(ink) if isinstance(ink, str) else ink
    shape.stroke_width = width
    if width:
        shape.stroke_color = ink
    else:
        shape.fill_color = ink
        shape.fill_opacity = 1
    if isinstance(opacity, Expr) or opacity != 1:
        shape.opacity = opacity
    if isinstance(x, Expr) or isinstance(y, Expr) or x or y:
        shape.translation = (x, -y, 0)
    return shape


def through(points, closed):
    """The cubics of a smooth curve through `points`."""
    n, verbs, out = len(points), [0], [points[0]]
    for i in range(n if closed else n - 1):
        a, b, c, d = (points[j % n] if closed else points[min(max(j, 0), n - 1)] for j in range(i - 1, i + 3))
        out += [(b[0] + (c[0] - a[0])/6, b[1] + (c[1] - a[1])/6), (c[0] - (d[0] - b[0])/6, c[1] - (d[1] - b[1])/6), c]
        verbs.append(3)
    return verbs, out


def smooth(points, ink, **kw):
    verbs, out = through(points, True)
    return draw([*verbs, 4], out, ink, **kw)


def line(points, ink, width, **kw):
    return draw(*through(points, False), ink, width, **kw)


def poly(points, ink, **kw):
    return draw([0, *[1]*(len(points) - 1), 4], points, ink, **kw)


def band(top, floor, ink, **kw):
    """Ground, water, sky: a smooth edge, filled down (or up) to `floor`."""
    verbs, out = through(top, False)
    return draw([*verbs, 1, 1, 4], [*out, (top[-1][0], floor), (top[0][0], floor)], ink, **kw)


def ribbon(top, low, ink, **kw):
    """Between two smooth edges that run the same way."""
    (over, a), (under, b) = through(top, False), through(low[::-1], False)
    return draw([*over, 1, *under[1:], 4], [*a, *b], ink, **kw)


def puff(anchors, ink, bulge=.6, flat=False, **kw):
    """A scalloped outline, clockwise: cloud, foam, tree crown, smoke. `flat` leaves the last side straight."""
    n, verbs, out = len(anchors), [0], [anchors[0]]
    for i in range(n - flat):
        (ax, ay), (bx, by) = anchors[i], anchors[(i + 1) % n]
        dx, dy = bx - ax, by - ay
        out += [(ax + dy*bulge, ay - dx*bulge), (bx + dy*bulge, by - dx*bulge), (bx, by)]
        verbs.append(3)
    return draw([*verbs, 4], out, ink, **kw)


ROUND = .5523


def disc(x, y, r, ink, ry=None, **kw):
    b, k = r if ry is None else ry, ROUND
    return draw([0, 3, 3, 3, 3, 4], [(r, 0), (r, k*b), (k*r, b), (0, b), (-k*r, b), (-r, k*b), (-r, 0), (-r, -k*b), (-k*r, -b),
                                     (0, -b), (k*r, -b), (r, -k*b), (r, 0)], ink, x=x, y=y, **kw)


def box(x, y, w, h, ink, r=0, **kw):
    """Corner at x, y, its corners rounded by r."""
    if not r:
        return poly([(x, y), (x + w, y), (x + w, y + h), (x, y + h)], ink, **kw)
    k = r*(1 - ROUND)
    return draw([0, 1, 3, 1, 3, 1, 3, 1, 3, 4],
                [(x + r, y), (x + w - r, y), (x + w - k, y), (x + w, y + k), (x + w, y + r),
                 (x + w, y + h - r), (x + w, y + h - k), (x + w - k, y + h), (x + w - r, y + h),
                 (x + r, y + h), (x + k, y + h), (x, y + h - k), (x, y + h - r),
                 (x, y + r), (x, y + k), (x + k, y), (x + r, y)], ink, **kw)


def place(*parts, x=0, y=0, scale=1, angle=0, squash=1, facing=1, key=None):
    """A group with its own origin. Any of these may be an expression of the clock; `squash` is of the height, `facing`
    of the width: -1 mirrors left to right."""
    group = Group(*parts, key=key)
    group.translation = (x, -y, 0)
    if isinstance(angle, Expr) or angle:
        group.angle = angle*(-math.pi/180)
    group.scale = (scale*facing, scale*squash, 1)
    group.stroke_scale = scale
    return group


def turned(points, a, x=0, y=0):
    """Points swung about x, y by the angle a, in radians."""
    c, s = cos(a), sin(a)
    return [(x + (px - x)*c - (py - y)*s, y + (px - x)*s + (py - y)*c) for px, py in points]


def ease(p):
    p = minimum(maximum(p, 0), 1)
    return p*p*(3 - 2*p)


def between(t, a, b):
    """0 before a, 1 after b, eased."""
    return ease((t - a)/(b - a))


# --- The cast. ---

INK, WHITE, CHEEK = "14224D", "FFFFFF", "FF8FA3"
BLUE = ("3DB4F2", "1C86D8", "A9E6FF", "6FD0FA")  # body, shade, light, rim
ROUGH = ("2F93C9", "1B6BA6", "8CD0EA", "57B2DA")
PEARL = ("8FDDF5", "5BBBE4", "E8FBFF", "B9EEFB")

BODY = [(0, -1.5), (.16, -1.02), (.96, -.42), (.96, .22), (.96, .76), (.53, 1.1), (0, 1.1),
        (-.53, 1.1), (-.96, .76), (-.96, .22), (-.96, -.42), (-.16, -1.02), (0, -1.5)]
SHADE = [(.93, -.02), (1.02, .7), (.55, 1.1), (0, 1.1), (-.5, 1.1), (-.9, .82), (-.95, .36),
         (-.62, .92), (.62, 1.02), (.93, -.02)]
GLINT = [(-.5, -.42), (-.72, -.16), (-.8, .08), (-.74, .34), (-.68, .5), (-.55, .42), (-.58, .24),
         (-.62, 0), (-.54, -.18), (-.38, -.34), (-.32, -.46), (-.42, -.52), (-.5, -.42)]


def drop(r, inks=BLUE, lean=0, stretch=1, face=None, x=0, y=0, angle=0, scale=1):
    """A drop of radius r. `lean` drags its tip sideways and `stretch` pulls it long, by how high a point is."""
    def pull(points):
        return [((px + lean*((.4 - py)/1.9)**2 if py < .4 else px)*r/stretch, py*r*stretch) for px, py in points]

    body, shade, light, rim = inks
    parts = [draw([0, 3, 3, 3, 3, 4], pull(BODY), body), draw([0, 3, 3, 3, 4], pull(SHADE), shade)]
    if r > 14:
        parts += [draw([0, 3, 3, 3, 3, 4], pull(GLINT), light),
                  draw([0, 3], pull([(.2, 1.0), (.55, .92), (.84, .66), (.87, .26)]), rim, .045*r)]
    else:
        parts.append(disc(-.45*r, .02*r, .16*r, light, ry=.26*r))
    return place(*parts, *(face or ()), x=x, y=y, angle=angle, scale=scale)


def eyes(r, t, phase=0., gaze=(0, 0), gap=.36, y=.12, ink=INK):
    """Two eyes that blink every few seconds, a glint in each."""
    beat = mod(t*.42 + phase, 1)
    lid = 1 - .92*maximum(0, 1 - abs(beat - .5)*26)
    pair = []
    for side in (-1, 1):
        pair.append(place(disc(0, 0, .125*r, ink, ry=.175*r), disc(-.035*r, -.065*r, .045*r, WHITE),
                          x=side*gap*r + gaze[0]*r, y=y*r + gaze[1]*r, squash=lid))
    return pair


def smile(r, open_=0., y=.42, wide=.2, ink=INK):
    """A mouth from a closed curve (0) to a laugh (1)."""
    deep, lip = .10 + .24*open_, .11*(1 - open_) + .03
    mouth = [draw([0, 3, 3, 4], [(-wide*r, y*r), (-wide*.85*r, (y + deep*1.3)*r), (wide*.85*r, (y + deep*1.3)*r), (wide*r, y*r),
                                 (wide*.6*r, (y + lip)*r), (-wide*.6*r, (y + lip)*r), (-wide*r, y*r)], ink)]
    if r > 40:
        mouth.append(disc(0, (y + .76*deep)*r, .42*wide*r, "FF7D8C", ry=.17*deep*r))
    return mouth


def cheeks(r, y=.34, gap=.64):
    return [disc(s*gap*r, y*r, .12*r, CHEEK, ry=.08*r, opacity=.75) for s in (-1, 1)]


def hero(r, t, lean=0, stretch=1, joy=.3, gaze=(0, 0), inks=BLUE, **kw):
    """The one drop with cheeks and a curl on top: the film follows it."""
    face = [*cheeks(r), *eyes(r, t, .1, gaze), *smile(r, joy)]
    curl = line([((-.02 + lean)*r/stretch, -1.42*r*stretch), ((.2 + lean*1.15)*r/stretch, -1.72*r*stretch),
                 ((.42 + lean*1.1)*r/stretch, -1.55*r*stretch), ((.3 + lean)*r/stretch, -1.38*r*stretch)], inks[0], .11*r)
    return place(curl, drop(r, inks, lean, stretch, face), **kw)


def droplet(r, t, phase, inks=BLUE, lean=0, stretch=1, **kw):
    """One of the crowd."""
    return drop(r, inks, lean, stretch, [*eyes(r, t, phase, gap=.33), *(smile(r, .2, y=.4, wide=.16) if r > 14 else ())], **kw)


def cloud(w, h, inks, seed, t=0, bumps=7, layers=3):
    """Heaped layers with flat feet, each one's bumps breathing. Its origin is the middle of its foot."""
    rnd, parts = Random(f"cloud {seed}"), []
    for k, ink in enumerate(inks[:layers]):
        fall, shift = 1 - .27*k, rnd.uniform(-.06, .06)*w + (.05*w*k)
        edge = []
        for i in range(bumps + 1):
            a = math.pi*(1 - i/bumps)
            lift = math.sin(a)**.8*rnd.uniform(.78, 1.12)
            breath = 1 + .035*sin(1.3*t + rnd.uniform(0, TAU)) if 0 < i < bumps else 1
            edge.append((shift + fall*w/2*math.cos(a), -fall*h*lift*breath))
        parts.append(puff(edge, ink, .52, flat=True))
    return parts


def star(r, inner=.28, points=4):
    return [(r*(inner if i % 2 else 1)*math.sin(math.pi*i/points), -r*(inner if i % 2 else 1)*math.cos(math.pi*i/points))
            for i in range(2*points)]


# --- 1. The sea at dawn. ---

def gull(t, size, phase, x, y, ink="FFF4E6", shade="C9B4CE", tip="4A3A6B"):
    """Wings of three joints, the outer one late."""
    a, b = sin(7*t + phase), sin(7*t + phase - .9)
    parts = []
    for s, dark in ((1, shade), (-1, ink)):
        mid, end = (s*26, -14*a), (s*58, -10*a - 22*b)
        parts += [smooth([(0, -4), (s*13, -9 - 7*a), mid, (s*44, -13*a - 9*b), end, (s*36, 6 - 12*a - 5*b), (s*12, 7 - 3*a)], dark),
                  smooth([(s*46, -5 - 12*a - 11*b), end, (s*50, 2 - 11*a - 14*b), (s*41, 3 - 12*a - 8*b)], tip)]
    body = [smooth([(-24, 3), (-6, -7), (14, -6), (22, 0), (10, 8), (-8, 8)], ink), smooth([(-24, 3), (-40, -2), (-38, 7)], tip),
            disc(20, -4, 7.5, ink), poly([(26, -6), (37, -2), (26, -1)], "FFA53C"), disc(22.5, -6, 1.5, INK)]
    return place(*parts, *body, x=x, y=y, scale=size)


def fish(t, size, inks, phase, x=0, y=0, speed=9, **kw):
    """It swims by its spine: a wave that grows towards the tail."""
    body, belly, fin = inks

    def spine(px):
        return sin(speed*t + phase + px*.035)*((30 - px)/80)**1.5*9

    def swim(points):
        return [(px, py + spine(px)) for px, py in points]

    parts = [smooth(swim([(-30, 0), (-52, -17), (-46, 0), (-52, 17)]), fin), smooth(swim([(-6, -13), (-20, -26), (-24, -9)]), fin),
             smooth(swim([(30, 0), (20, -10), (0, -15), (-20, -8), (-34, 0), (-20, 8), (0, 14), (20, 9)]), body),
             smooth(swim([(28, 4), (0, 6), (-30, 1), (-18, 8), (0, 14), (20, 9)]), belly),
             smooth(swim([(4, 4), (-10, 14), (-12, 3)]), fin),
             line(swim([(10, -9), (7, 0), (10, 8)]), fin, 1.8), line(swim([(-4, -10), (-7, 0), (-4, 9)]), fin, 1.5),
             disc(20, spine(20) - 2.5, 3.4, WHITE), disc(21, spine(20) - 2.5, 1.9, INK)]
    return place(*parts, x=x, y=y, scale=size, **kw)


def boat(t):
    """A small sailing boat, its skipper waving."""
    hull = [draw([0, 3, 1, 3, 4], [(-150, -34), (-140, 20), (-110, 42), (-70, 44), (80, 44), (120, 42), (150, 6), (168, -44)], "7A2E3E"),
            draw([0, 3, 1, 3, 4], [(-150, -34), (-147, -18), (-143, -8), (-138, 2), (148, 2), (156, -10), (162, -26), (168, -44)], "C9484F"),
            draw([0, 3, 1, 3, 4], [(-150, -34), (-149, -28), (-148, -24), (-147, -20), (161, -22), (164, -28), (166, -36), (168, -44)], "FFE3B3")]
    hull += [line([(-128 + 8*k, 12 + 10*k), (0, 15 + 10*k), (140 - 12*k, 10 + 10*k)], "5B2033", 2.2) for k in range(3)]
    hull += [disc(-90 + 44*k, -9, 6, "FFE3B3") for k in range(5)] + [disc(-90 + 44*k, -9, 3.4, "3B1D3A") for k in range(5)]
    mast = [box(-6, -330, 10, 300, "4B2A3D", 4), line([(-120, -48), (0, -60), (118, -52)], "4B2A3D", 8),
            line([(-2, -326), (-148, -36)], "F9D9B0", 1.6), line([(0, -326), (164, -46)], "F9D9B0", 1.6)]

    def sail(rows, foot, side, belly, inks):
        """Panels between the mast and an edge that fills with the wind."""
        out = []
        for k in range(rows):
            a, b = k/rows, (k + 1)/rows
            full = 1 + .16*sin(2.1*t + 3*a)

            def edge(v):
                return side*(8 + foot*v), -318 + 262*v

            (x0, y0), (x1, y1) = edge(a), edge(b)
            bulge = side*belly*full
            out.append(draw([0, 1, 3, 1, 3, 4],
                            [(side*6, y0), (x0, y0), (x0 + bulge*math.sin(math.pi*a) + side*6, y0 + 14), (x1 + bulge*math.sin(math.pi*b), y1 - 14),
                             (x1, y1), (side*6, y1), (side*(6 + 5*full), y1 - 16), (side*(6 + 5*full), y0 + 16), (side*6, y0)], inks[k % 2]))
            out.append(line([(side*6, y1), (side*(6 + foot*b*.5), y1 + 7*full), (x1, y1)], inks[2], 1.6))
        return out

    flag = [(0, -332)] + [(-14*k, -332 + 7*sin(9*t - .9*k)*k/3) for k in range(1, 5)]
    pennant = smooth([*flag, *[(px, py + 20 - 3*k) for k, (px, py) in reversed(list(enumerate(flag)))]], "FFC44D")
    wave = 24*sin(8*t)
    skipper = [box(-15, -92, 30, 48, "2B5D8C", 10), box(-15, -92, 30, 14, "F6F1E7", 6), box(-15, -70, 30, 6, "F6F1E7"),
               line([(-12, -80), (-24, -66), (-16, -52)], "2B5D8C", 9), disc(-16, -50, 5, "F1B48E"),
               line([(12, -82), (28 + .2*wave, -94), (34 + .6*wave, -118)], "2B5D8C", 9), disc(35 + .65*wave, -123, 5.6, "F1B48E"),
               disc(0, -108, 15, "F1B48E"), puff([(-15, -110), (-9, -122), (4, -125), (15, -113)], "D9E3EA", .35, flat=True),
               puff([(12, -102), (4, -92), (-8, -93), (-13, -103)], "D9E3EA", .3, flat=True), disc(5, -109, 1.9, INK), disc(-5, -109, 1.9, INK)]
    return [*mast, *sail(6, 128, 1, 26, ("FFF3DC", "FFD9B0", "E8A889")), *sail(5, 96, -1, 18, ("F8876F", "FFB27A", "C9484F")), pennant,
            place(*skipper, x=-104, y=4), *hull]


def sea(t, seconds):
    rnd = Random("sea")
    sun = (1030, 418 - 7*t)
    sky = []
    for r, ink in zip((1330, 1150, 990, 850, 730, 620, 520, 430, 350, 280, 215, 160),
                      ramp(("2B2362", "4A2F7D", "8A3F8C", "D45B86", "F98A78", "FFB777", "FFD98A"), 12)):
        sky.append(disc(*sun, r, ink))
    rays = [poly([(150*math.cos(a - .05), 150*math.sin(a - .05)), (900*math.cos(a - .035), 900*math.sin(a - .035)),
                  (900*math.cos(a + .035), 900*math.sin(a + .035)), (150*math.cos(a + .05), 150*math.sin(a + .05))], "FFF0B8", opacity=.13)
            for a in (TAU*k/22 for k in range(22))]
    sky += [place(*rays, x=sun[0], y=sun[1], angle=2.6*t), disc(*sun, 112, "FFE9A6"), disc(*sun, 92, "FFF6D6")]
    for k in range(64):
        x, y = rnd.uniform(0, 760), rnd.uniform(0, 300)
        sky.append(place(poly(star(rnd.uniform(3, 7)), "FFE9D8"), x=x, y=y, scale=.75 + .35*sin(3*t + rnd.uniform(0, TAU))))

    dusk = (("B4568F", "D96F8D", "F59A8C"), ("6B3B86", "8F4A90", "C2618F"), ("FFC48F", "FFD7A3", "FFECC4"))
    clouds = []
    for k, (x, y, w, h, tone, pace) in enumerate(((180, 150, 380, 74, 1, 9), (610, 88, 250, 52, 1, 6), (420, 268, 330, 60, 0, 13),
                                                  (820, 196, 220, 42, 0, 8), (1380, 120, 420, 88, 0, 12), (1210, 262, 300, 46, 2, 16),
                                                  (1530, 304, 360, 58, 2, 18), (90, 330, 300, 48, 0, 15), (700, 338, 260, 30, 2, 20),
                                                  (1010, 64, 200, 36, 1, 5), (1180, 60, 160, 30, 1, 7), (20, 262, 220, 40, 1, 11),
                                                  (560, 214, 180, 34, 0, 9), (1420, 218, 210, 36, 2, 14))):
        lines = [line([(-.36*w + 26*j, 12 + 9*j), (.1*w, 13 + 9*j), (.34*w - 34*j, 12 + 9*j)], dusk[tone][1], 5, opacity=.8) for j in range(2)]
        clouds.append(place(*cloud(w, h, dusk[tone], k, t, 15), *lines, x=x + pace*t, y=y))

    def hill(points, ink, light):
        x0, x1 = points[0][0], points[-1][0]
        slope = [(x + (x1 - x0)*.09*math.sin(math.pi*(x - x0)/(x1 - x0)), y + .3*(440 - y)) for x, y in points[1:]]
        return [band(points, 460, ink), poly([(slope[0][0] - 46, 460), *slope, (x1, 460)], light)]

    shore = [*hill([(-40, 420), (60, 360), (150, 322), (240, 350), (330, 396), (420, 432)], "5A3A7E", "7A4A8C"),
             *hill([(-60, 430), (20, 392), (90, 380), (170, 408), (260, 434)], "3E2D6B", "53397A"),
             *hill([(1290, 434), (1380, 396), (1470, 372), (1560, 386), (1660, 356)], "9C4F86", "BD6489")]
    for k in range(26):  # firs along the near shore
        x = -10 + 10*k
        y = 392 + .00055*(x - 90)**2 + rnd.uniform(-5, 4)
        h = rnd.uniform(16, 30)
        shore.append(poly([(x - 6, y + 4), (x, y - h), (x + 6, y + 4)], "2E2459" if k % 2 else "38296A"))
    light = [poly([(-9, 0), (-6, -74), (6, -74), (9, 0)], "FFE9D2"), poly([(-8.4, -14), (-7.6, -32), (7.6, -32), (8.4, -14)], "D9505A"),
             poly([(-7, -48), (-6.4, -62), (6.4, -62), (7, -48)], "D9505A"), box(-8, -80, 16, 6, "3E2D6B"), box(-5, -92, 10, 12, "FFF2A8"),
             poly([(-8, -92), (0, -102), (8, -92)], "D9505A")]
    beam = poly([(0, -3), (1900, -150), (1900, 150), (0, 3)], "FFF2B8", opacity=.16 + .1*sin(2.4*t))
    shore += [place(*light, x=150, y=330), place(beam, x=150, y=244, angle=-16 + 9*t)]

    for k in range(9):  # a village under the lighthouse
        x, y, w = 196 + 21*k, 372 + 6*k + 3*math.sin(5*k), 15 + 3*math.sin(3*k)
        shore += [box(x, y, w, 30, ("F2C9A8", "E8A889", "F7DDBE")[k % 3]), poly([(x - 3, y), (x + w/2, y - 11), (x + w + 3, y)], ("A8485F", "8A3F66")[k % 2]),
                  box(x + 3, y + 7, 4, 5, "FFF2A8"), box(x + w - 6, y + 7, 4, 5, "FFF2A8", opacity=.55 + .45*sin(4*t + 2*k))]
    # The water, far to near: a swell, its lit back, foam on the crest, short strokes that ride it.
    rows, water = 11, []
    inks = ramp(("E48A86", "A9689C", "6A62AB", "3B6CB3", "2379BA", "1C68A8", "17528E", "113F75", "0C2E5D"), rows)
    lit = ramp(("FFC79A", "D98BA0", "8E86C4", "5B93CF", "46A0D6", "3D90CB", "2F78B3", "245E96", "1A477A"), rows)

    def swell(j, x):
        far = j/(rows - 1)
        size, long, pace = 3 + 27*far**1.3, 150 + 520*far, .7 + .75*far
        return (436 + 440*far**1.45 + size*sin(TAU*x/long - pace*TAU*.5*t + 1.7*j)
                + .45*size*sin(TAU*x/(long*.57) + pace*t*1.7 + 2.9*j))

    for j in range(rows):
        far, step = j/(rows - 1), 36 + 20*j/(rows - 1)
        xs = [-80 + step*k for k in range(int(1760/step) + 2)]
        crest = [(x, swell(j, x)) for x in xs]
        water.append(band(crest, 940, inks[j]))
        back = 5 + 26*far
        water.append(ribbon(crest, [(x, y + back*(.55 + .4*math.sin(1.3*i + j))) for i, (x, y) in enumerate(crest)], lit[j]))
        water.append(line(crest, mix(lit[j], WHITE, .55), 1.2 + 3*far))
        for k in range(26):
            x = mod(rnd.uniform(0, 1720) + (12 + 46*far)*t, 1720) - 60
            half, y = (10 + 34*far)*rnd.uniform(.6, 1.3), rnd.uniform(.3, 1)*(10 + 40*far)
            stroke = line([(-half, 0), (0, -.16*half*(1 + sin(2*t + k))), (half, 0)], lit[j], 1.4 + 3.4*far, opacity=.75)
            water.append(place(stroke, x=x, y=436 + 440*far**1.45 + 18*far + y))
        if j < 7:  # the sun's road
            for k in range(7):
                y = 442 + 440*far**1.45 + (5 + 6*k)*(.35 + far)
                half = (16 + 20*far + 9*k)*(1 + .4*sin(3*t + 2.1*k + j))
                road = [(half, -2.5 - 2*far), (half, 2.5 + 2*far), (-half, 2.5 + 2*far), (-half, -2.5 - 2*far)]
                water.append(place(smooth(road, "FFE3A0"), x=sun[0] + 14*math.sin(5*k + j), y=y))
        if j in (1, 2, 3):  # other boats, a long way out
            for k in range(2):
                x = 640 + 210*j - 420*k + (5 + 3*j)*t*(1 - 2*k)
                water.append(place(poly([(-15, -4), (17, -4), (11, 5), (-10, 5)], "5B2B55"), smooth([(1, -36), (14, -20), (15, -7), (1, -7)], "FFE8CC"),
                                   smooth([(-1, -33), (-11, -18), (-12, -7), (-1, -7)], "F6A98C"), line([(0, -38), (0, -4)], "3A2350", 1.6),
                                   x=x, y=447 + 440*far**1.45 + 2*sin(1.9*t + j + k), angle=4*sin(1.6*t + 2*k + j), scale=.8 + 1.2*far, facing=1 - 2*k))
        if j == 5:
            water.append(place(*boat(t), x=430 + 16*t, y=632 + 8*sin(1.7*t), angle=3.2*sin(1.7*t + .8), scale=1.02))
        if j == 7:
            for k, (x, late) in enumerate(((1180, .3), (1290, .75), (1420, 1.1), (1240, 3.1), (1370, 3.5), (620, 1.9), (700, 2.25), (1080, 4.2), (980, -.4))):
                p = (t - late)/1.5
                leap = 4*p*(1 - p)
                water.append(place(fish(t, 1.15, ("FF8E5E", "FFD39A", "D9505A"), k), x=x - 150 + 260*p, y=770 - 270*leap,
                                   angle=-58 + 116*p))

    drops = []
    for k in range(96):
        r = rnd.choice((6, 7, 8, 9, 11, 13, 16, 20))
        x, start, rise = rnd.uniform(20, 1580), rnd.uniform(0, 1), rnd.uniform(46, 88)
        p = mod(start + rise*t/620, 1)
        born = minimum(1, 9*p)*minimum(1, 9*(1 - p))
        drops.append(droplet(r, t, start, PEARL if k % 3 else BLUE, lean=.25*sin(2.3*t + k), x=x + 16*sin(1.6*t + k), y=800 - 640*p, scale=born))
    up = between(t, .5, seconds)
    drops.append(hero(66, t, lean=.32*sin(2.6*t), stretch=1 + .07*sin(5.2*t), joy=.35 + .3*sin(1.9*t), gaze=(.05*sin(1.1*t), -.05),
                      x=800 + 50*sin(1.3*t), y=690 - 400*up, angle=5*sin(1.3*t + .7)))

    birds = [gull(t, s, 1.7*k, x + (44 + 9*k)*t, y - 6*t + 9*sin(1.4*t + k)) for k, (x, y, s) in enumerate((
        (230, 210, .95), (330, 262, .7), (120, 282, .62), (1180, 150, .8), (1290, 206, .6), (60, 120, .5), (1380, 96, .48), (640, 190, .55)))]

    front = []
    for far, ink, top, low in ((0, "0A2450", 836, "DDF5FF"), (1, "071B40", 868, "FFFFFF")):  # breakers under the lens
        crest = [(x, top + 24*sin(TAU*x/760 - 2.2*t + 2*far) + 10*sin(TAU*x/330 + 1.7*t + far)) for x in range(-120, 1840, 56)]
        front.append(band(crest, 960, ink))
        lace = [(x, y + 15 + 11*math.sin(1.9*k + far) + 4*sin(3*t + k)) for k, (x, y) in enumerate(crest)]
        (over, a), under = through(crest, False), lace[::-1]
        for (x0, y0), (x1, y1) in zip(under, under[1:]):  # hanging scallops
            a += [(x0 + 3, y0 + 26), (x1 - 3, y1 + 26), (x1, y1)]
        front.append(draw([*over, 1, *[3]*(len(under) - 1), 4], [*a[:3*len(crest) - 2], under[0], *a[3*len(crest) - 2:]], low))
        front.append(line([(x, y + 7) for x, y in crest], "A6DDF5", 4))
        for k, (x, y) in enumerate(crest[1:-1]):
            front.append(disc(x + 20*math.sin(5*k), y - 10 - 12*maximum(0, sin(2.2*t + 1.9*k)), 3 + 3*math.sin(2.7*k)**2, low))
    return [place(*sky), place(*clouds), place(*shore), place(*water), place(*birds), place(*drops), place(*front)]


# --- 2. Inside the cloud. ---

def hollow(cx, cy, rx, ry, n, ink, seed, t, bulge=.6):
    """Cloud all round an opening: everything but the hole, whose rim billows inwards."""
    rnd, rim = Random(f"hollow {seed}"), []
    for i in range(n):
        a = -TAU*(i + rnd.uniform(-.28, .28))/n
        far = rnd.uniform(.9, 1.1)*(1 + .028*sin(1.2*t + rnd.uniform(0, TAU)))
        rim.append((cx + rx*math.cos(a)*far, cy + ry*math.sin(a)*far))
    out = [(-80, -80), (W + 80, -80), (W + 80, H + 80), (-80, H + 80), rim[0]]
    for i in range(n):
        (ax, ay), (bx, by) = rim[i], rim[(i + 1) % n]
        dx, dy = bx - ax, by - ay
        out += [(ax + dy*bulge, ay - dx*bulge), (bx + dy*bulge, by - dx*bulge), (bx, by)]
    return draw([0, 1, 1, 1, 4, 0, *[3]*n, 4], out, ink)


def flake(r, ink, width):
    """An ice crystal: one path of thirty strokes."""
    points = []
    for k in range(6):
        c, s = math.cos(TAU*k/6), math.sin(TAU*k/6)
        for a, b in (((0, 0), (1, 0)), ((.42, 0), (.62, .22)), ((.42, 0), (.62, -.22)), ((.68, 0), (.86, .17)), ((.68, 0), (.86, -.17))):
            points += [(r*(px*c - py*s), r*(px*s + py*c)) for px, py in (a, b)]
    return draw([0, 1]*30, points, ink, width)


def joining(t, at, r, inks=PEARL, **kw):
    """Two drops touch and become one: an oval of Cassini, pinched at first, round in the end."""
    u = between(t, at, at + .55)
    c, big = 1.6*r*(1 - u), r*(1.6 - .19*u)
    wobble = 1 + .1*sin(16*(t - at))*(1 - between(t, at + .3, at + 1.3))*between(t, at, at + .3)
    points = []
    for k in range(24):
        a = TAU*k/24
        rho = sqrt(maximum(0, c*c*math.cos(2*a) + sqrt(maximum(0, big*big*big*big - c*c*c*c*math.sin(2*a)**2))))
        points.append((rho*math.cos(a)*wobble, rho*math.sin(a)/wobble))
    away = r*(1 + 3.4*(1 - between(t, at - 1.6, at)))
    apart = [place(disc(0, 0, r, inks[1]), disc(-.04*r, -.09*r, .92*r, inks[0], ry=.88*r), disc(-.42*r, -.4*r, .2*r, inks[2]), x=side*away) for side in (-1, 1)]
    whole = [smooth(points, inks[1]), smooth([(.93*x - .04*r, .88*y - .09*r) for x, y in points], inks[0]),
             disc(-.5*r, -.55*r, .2*r, inks[2]), *smile(r, .6, y=.28, wide=.2*(.2 + .8*u))]
    before, after = place(*apart), place(*whole)
    before.visible, after.visible = t < at, t >= at
    slide, gap = where(t < at, away, r*(1 - .68*u)), .14*r*(1 - u)  # two pairs of eyes that end as one
    face = [place(disc(0, 0, .13*r, INK, ry=.18*r), disc(-.04*r, -.06*r, .045*r, WHITE), x=side*slide + g*gap, y=-.02*r) for side in (-1, 1) for g in (-1, 1)]
    return place(before, after, *face, **kw)


def swirl(turns, r, ink, width, t, phase, **kw):
    """A curl of wind that draws itself in and out."""
    pts = [(r*(1 - .82*k/22)*math.cos(TAU*turns*k/22), r*(1 - .82*k/22)*math.sin(TAU*turns*k/22)) for k in range(23)]
    curl = line([(-3.1*r, .55*r), (-1.7*r, 1.02*r), (-.4*r, 1.08*r), *[(y, x) for x, y in pts]], ink, width)
    at = mod(.34*t + phase, 1.5)
    curl.trim_start, curl.trim_end = minimum(1, maximum(0, at - .5)), minimum(1, maximum(.001, at))
    return place(curl, **kw)


GROWS = (1., 1.85, 2.7, 3.5, 4.2)


def cloudland(t, seconds):
    rnd = Random("cloudland")
    heavy = between(t, 3.9, seconds)
    glow = [disc(800, 430, r, ink) for r, ink in zip((900, 640, 520, 420, 330, 250, 180), ramp(("F6B5C6", "FFD0C4", "FFE6CC", "FFFBEF"), 7))]
    walls = []
    tones = ramp(("FBD3D3", "E9B1D3", "BE96DB", "8E83D6", "6272C6", "4159A8", "293D80"), 8)
    for k, ink in enumerate(tones):
        rx, ry = 330 + 82*k + 3*k*k, 170 + 40*k + 2.2*k*k
        turn = dict(cx=800 + 12*math.sin(2*k), cy=440 + 9*math.cos(3*k), n=40 - k)
        walls.append(hollow(rx=rx - 16 - 2*k, ry=ry - 12 - 2*k, ink=mix(ink, "D6DCFF", .42), seed=k, t=t, **turn))
        walls.append(hollow(rx=rx, ry=ry, ink=ink, seed=k, t=t, **turn))
        for m in range(7):  # curls on the billows
            a = TAU*(m + rnd.random())/7
            x, y = 800 + (rx + 78)*math.cos(a), 440 + (ry + 56)*math.sin(a)
            w = 30 + 6*k
            curl = line([(-w, 6), (-.5*w, -.5*w), (.3*w, -.45*w), (.55*w, .1*w), (.1*w, .3*w), (-.1*w, 0)], mix(ink, "D6DCFF", .3), 3 + .4*k)
            walls.append(place(curl, x=x + 5*sin(.8*t + m), y=y + 4*cos(t + k + m), angle=6*sin(t + m)))
    ice = []
    for k in range(64):
        a, r = rnd.uniform(0, TAU), rnd.uniform(.34, 1.05)
        size = rnd.uniform(9, 30)
        ice.append(place(flake(size, "FFFFFF" if k % 3 else "BFE3FF", 1.4 + .05*size), x=800 + 830*r*math.cos(a) + 14*sin(.9*t + k),
                         y=mod(500 + 470*r*math.sin(a) + 26*t, 1020) - 60, angle=(20 + 3*(k % 9))*t*(1 - 2*(k % 2)) + 13*k))
    wind = [swirl(1.5, rnd.uniform(18, 34), "FFFFFF", 3.4, t, k/14, x=rnd.uniform(60, 1540), y=rnd.uniform(70, 830), angle=rnd.uniform(-14, 14)) for k in range(18)]
    crowd = []
    for k in range(156):
        r = 5 + 25*(k/155)**2.2
        a, far = rnd.uniform(0, TAU), rnd.uniform(.42, 1.08)
        turn = a + (.10 + .09*rnd.random())*t
        crowd.append(droplet(r, t, rnd.random(), (PEARL, BLUE, ROUGH)[k % 3], lean=.3*sin(2.1*t + k), stretch=1 + .1*sin(4.4*t + 1.3*k),
                             x=800 + 790*far*cos(turn) + 9*sin(2.7*t + k), y=450 + 430*far*sin(turn) + 11*sin(2.2*t + 2*k), angle=9*sin(1.7*t + k)))
    pairs = [joining(t, at, r, PEARL if k % 2 else BLUE, x=x, y=y + 9*sin(1.8*t + k), angle=a) for k, (x, y, r, at, a) in enumerate((
        (300, 250, 34, .7, 20), (1330, 300, 40, 1.5, -24), (260, 640, 42, 2.3, -12), (1300, 690, 36, 3., 30), (560, 170, 26, 3.4, 8),
        (1080, 760, 28, .9, -8), (500, 770, 30, 4.0, 14), (1090, 150, 27, 2.6, -30)))]
    size, shake = 1., 0.
    guests = []
    for k, at in enumerate(GROWS):  # it takes in one neighbour after another
        size = size + .17*between(t, at, at + .22)
        late = maximum(0, t - at)
        shake = shake + where(t >= at, sin(17*late)*maximum(0, 1 - 1.1*late)*.16, 0)
        a, go = 1.1 + 2.2*k, between(t, at - 1.1, at)
        guest = droplet(30, t, k/5, PEARL if k % 2 else ROUGH, lean=.5*math.cos(a), x=800 + 560*(1 - go)*math.cos(a), y=470 + 360*(1 - go)*math.sin(a))
        guest.visible = t < at + .05
        guests.append(guest)
    star_ = hero(74, t, lean=.22*sin(2.2*t), stretch=1 + shake, joy=.75 - .6*heavy, gaze=(.06*sin(1.6*t), .02), x=800 + 5*heavy*sin(31*t), y=470 + 12*sin(1.5*t) + 34*heavy,
                 angle=4*sin(1.4*t), scale=size)
    halo = [disc(800, 470, r, WHITE, opacity=.13) for r in (250, 200, 158)]
    dim = box(-40, -40, W + 80, H + 80, "1A2458", opacity=.46*heavy)
    flash = box(-40, -40, W + 80, H + 80, "FFFBE0", opacity=.6*(maximum(0, 1 - abs(t - 4.75)*14) + maximum(0, 1 - abs(t - 5.2)*11)))
    return [place(*glow), place(*walls), place(*ice), place(*wind), place(*crowd[:110]), place(*halo), place(*pairs), place(*guests), dim, flash, star_, place(*crowd[110:])]


# --- 3. Storm over the forest. ---

def bent(points, push, h):
    """Points of something rooted at y = 0 and h tall, its top pushed `push` sideways."""
    return [(px + push*(max(0, -py)/h)**1.7 if py < 0 else px, py) for px, py in points]


def fir(h, inks, push, tiers=6, wet=None, **kw):
    """Boughs in tiers, lit on one side, that bend as one."""
    dark, light, wood = inks
    parts = [poly(bent([(-.035*h, 0), (-.028*h, -.2*h), (-.012*h, -.9*h), (.012*h, -.9*h), (.028*h, -.2*h), (.035*h, 0)], push, h), wood)]
    for k in range(tiers):
        low, top = -h*(.13 + .72*k/tiers), -h*(.13 + .72*k/tiers + 1.75*.72/tiers)
        top, w = max(top, -h), h*.25*(1 - .8*k/tiers)
        drop_ = .035*h
        right = [(0, top), (.12*w, top + .4*(low - top)), (.5*w, low - .22*(low - top)), (w, low)]
        hem = [p for i in range(4) for p in ((w*(1 - .5*i) - .1*w, low + drop_), (w*(.5 - .5*i) + .1*w, low + drop_), (w*(.5 - .5*i), low - .1*drop_))]
        left = [(-.5*w, low - .22*(low - top)), (-.12*w, top + .4*(low - top)), (0, top)]
        parts.append(draw([0, 3, *[3]*4, 3, 4], bent([*right, *hem, *left], push, h), dark))
        parts.append(draw([0, 3, 3, 3, 3, 4], bent([(0, top), (.12*w, top + .4*(low - top)), (.5*w, low - .22*(low - top)), (w, low), *hem[:6],
                                                    (-.05*w, low - .3*(low - top)), (.1*w, top + .6*(low - top)), (0, top)], push, h), light))
        if wet:
            parts.append(line(bent([(.2*w, low - .32*(low - top)), (.5*w, low - .13*(low - top)), (.86*w, low - .02*(low - top))], push, h), wet, .008*h))
    return place(*parts, **kw)


def oak(h, inks, push, t, seed, **kw):
    """A round crown on a forked trunk, its leaves in scallops that shiver."""
    rnd, (dark, mid, light, wood) = Random(f"oak {seed}"), inks
    trunk = draw([0, 3, 3, 1, 3, 3, 4], bent([(-.06*h, 0), (-.03*h, -.12*h), (-.04*h, -.3*h), (-.1*h, -.62*h), (-.03*h, -.5*h), (0, -.46*h), (0, -.44*h), (.02*h, -.5*h),
                                              (.02*h, -.45*h), (.05*h, -.52*h), (.12*h, -.64*h), (.03*h, -.3*h), (.03*h, -.12*h), (.07*h, 0)], push, h), wood)
    parts = [trunk]
    for ink, size, dx, dy in ((dark, .36, 0, 0), (mid, .28, .05, -.04), (light, .17, .1, -.1)):
        ring = []
        for i in range(13):
            a = TAU*i/13
            far = size*h*rnd.uniform(.88, 1.12)*(1 + .035*sin(9*t + rnd.uniform(0, TAU)))
            ring.append((dx*h + 1.12*far*math.cos(a), (dy - .68)*h + far*math.sin(a)))
        parts.append(puff([(x + push*.85, y) for x, y in ring], ink, .5))
    return place(*parts, **kw)


def hedgehog(t, size, look, **kw):
    spikes = []
    for i in range(23):
        a = math.pi*(1.02 - .84*i/22)
        far = 33 if i % 2 else 24
        spikes.append((far*math.cos(a)*1.12 + .7*sin(7*t + i) - 2, -far*math.sin(a) - 4))
    coat = poly([(-38, 2), *spikes, (22, 2)], "4A3558")
    inner = poly([(-30, 1), *[(x*.72 - 1, y*.7) for x, y in spikes], (18, 1)], "6B4C74")
    face = [smooth([(8, -22), (22, -20), (40, -7), (42, -3), (30, 3), (6, 4)], "F0C59A"), disc(42, -5, 3.2, INK), disc(25, -11, 2.8, INK),
            disc(24, -12, 1, WHITE), disc(18, -4, 3, CHEEK, opacity=.7), disc(12, -20, 4.4, "D9A77E")]
    feet = [disc(x + 1.2*sin(6*t + x), 4, 5, "D9A77E", ry=3) for x in (-22, -8, 12, 24)]
    return place(*feet, coat, inner, *face, scale=size, facing=look, **kw)


def mushroom(size, cap, t, k, **kw):
    dots = [disc(x, y, r, "FFF3E0", ry=.8*r) for x, y, r in ((-30, -58, 7), (-8, -72, 8), (18, -64, 6), (34, -52, 5), (2, -53, 5))]
    lean = 2.5*sin(2.2*t + k)
    return place(draw([0, 3, 1, 3, 4], [(-11, 0), (-8, -20), (-9, -34), (-12, -48), (12, -48), (9, -34), (9, -20), (13, 0)], "F6E3C5"),
                 draw([0, 3, 1, 3, 4], [(2, 0), (4, -20), (4, -34), (3, -48), (12, -48), (9, -34), (9, -20), (13, 0)], "D9BFA0"),
                 poly([(-40, -44), (40, -44), (30, -38), (-30, -38)], "C9A98C"),
                 draw([0, 3, 3, 3, 4], [(-50, -44), (-46, -78), (-22, -92 + .2*lean), (0, -92), (22, -92), (46, -78), (50, -44), (20, -50), (-20, -50), (-50, -44)], cap),
                 *dots, scale=size, angle=lean*.6, **kw)


STRIKES = (.7, 2.35, 3.9)


def storm(t, seconds):
    rnd = Random("storm")
    fall = 1 - between(t, 0, 3.1)  # the camera comes down with the rain
    flash = 0.
    for at in STRIKES:
        late = t - at
        flash = flash + where(late < 0, 0, maximum(0, 1 - 2.6*late)*(.6 + .4*cos(46*late)))
    gust = 1 + .45*sin(1.3*t) + .3*sin(3.1*t + 1)

    def down(depth):
        return 230*depth*fall

    sky = [band([(x, 70*k + 26*math.sin(.004*x + 2*k)) for x in range(-60, 1800, 160)], 960, ink)
           for k, ink in enumerate(ramp(("0E1838", "17264F", "20386A", "2C5480", "447C93", "7DA9A2"), 9))]
    sky.append(box(-40, -40, W + 80, H + 80, "CFE4FF", opacity=.5*flash))
    bolts = []
    for k, (at, x) in enumerate(zip(STRIKES, (1180, 420, 980))):
        zig, y = [(x, 250)], 250
        while y < 640:
            y += rnd.uniform(34, 62)
            zig.append((zig[-1][0] + rnd.uniform(-46, 46), y))
        width = [9*(1 - i/len(zig)) + 2 for i in range(len(zig))]
        shape = poly([*[(px - w, py) for (px, py), w in zip(zig, width)], *[(px + w, py + 6) for (px, py), w in reversed(list(zip(zig, width)))]], "FFF9D6")
        arms = [poly([(px, py), (px + s*50, py + 44), (px + s*44, py + 78), (px + s*96, py + 130), (px + s*54, py + 82), (px + s*62, py + 50), (px, py + 12)], "FFF1A8")
                for (px, py), s in ((zig[1], 1), (zig[3], -1), (zig[5], 1))]
        bolt = place(*arms, shape)
        bolt.visible = t >= at
        bolt.opacity = where(t < at, 0, maximum(0, 1 - 2.4*(t - at)))
        bolts.append(bolt)

    roof = []
    for k, ink in enumerate(ramp(("5A7C96", "456585", "324C72", "243760", "18264B", "0F1836"), 6)):
        foot = 330 - 52*k
        n = 20
        edge = [(1720 - 2120*i/n + rnd.uniform(-20, 20), foot + rnd.uniform(-20, 20) + 7*sin(1.4*t + rnd.uniform(0, TAU))) for i in range(n + 1)]
        body = [(-400, -140), (1720, -140), *edge]
        for grow, tone in ((9, mix(ink, WHITE, .16)), (0, ink)):  # bellies that hang down
            pts = [(px, py + grow) for px, py in edge]
            out = [(1720, -140), pts[0]]
            for (ax, ay), (bx, by) in zip(pts, pts[1:]):
                dx, dy = bx - ax, by - ay
                out += [(ax + dy*.55, ay - dx*.55), (bx + dy*.55, by - dx*.55), (bx, by)]
            roof.append(place(draw([0, 1, *[3]*n, 1, 4], [*out, body[0]], tone), x=(9 + 5*k)*t - 30, y=-down(.35 + .07*k)*.5))
        for m in range(9):  # and roll
            x, w = -60 + 200*m + 40*math.sin(5*m + k), 26 + 5*k
            curl = [(-w, 6), (-.6*w, -.45*w), (0, -.62*w), (.45*w, -.35*w), (.42*w, .1*w), (.05*w, .24*w), (-.18*w, -.02*w), (.05*w, -.2*w)]
            roof.append(place(line(curl, mix(ink, WHITE, .13), 3 + .3*k), x=x + (9 + 5*k)*t, y=foot - 24 + 14*math.sin(9*m + 3*k) - down(.35 + .07*k)*.5 + 4*sin(1.2*t + m), angle=8*sin(.9*t + m + k)))

    land = []
    for k, (y, ink) in enumerate(((560, "34607C"), (606, "28506B"), (650, "1D415A"))):
        ridge = [(x, y - 90*abs(math.sin(.0031*x + 1.7*k)) + 14*math.sin(.02*x + k)) for x in range(-60, 1720, 74)]
        firs = []
        for i in range(46 - 7*k):
            x = -20 + 1660*(i + rnd.random())/(46 - 7*k)
            foot, h = y - 90*abs(math.sin(.0031*x + 1.7*k)) + 14*math.sin(.02*x + k), rnd.uniform(26, 44)*(1 + .4*k)
            push = (5 + 3*k)*gust
            half = [(.2*h, 6), (.09*h, -.24*h), (.16*h, -.22*h), (.06*h, -.48*h), (.12*h, -.46*h), (.04*h, -.72*h), (.07*h, -.7*h)]
            firs.append(place(poly(bent([*[(-px, py) for px, py in half], (0, -h), *half[::-1]], push, h), ink), x=x, y=foot))
        land.append(place(*firs, band(ridge, 980, ink), y=down(.35 + .15*k)))

    def stand(count, y, spread, tall, inks, tiers, wet, depth, reach):
        out = []
        for i in range(count):
            x = -40 + 1680*(i + rnd.uniform(.15, .85))/count
            h = rnd.uniform(*tall)
            out.append(fir(h, inks, reach*h*gust*rnd.uniform(.8, 1.2)*.1 + .018*h*sin(5*t + i), tiers, wet, x=x, y=y + rnd.uniform(-spread, spread)))
        return place(*out, y=down(depth))

    ground = [band([(x, 742 + 16*math.sin(.006*x)) for x in range(-60, 1720, 120)], 1300, "17394C"),
              band([(x, 806 + 14*math.sin(.007*x + 2)) for x in range(-60, 1720, 120)], 1300, "112D40"),
              band([(x, 868 + 12*math.sin(.008*x + 4)) for x in range(-60, 1720, 120)], 1300, "0A1F30")]
    far = stand(21, 722, 14, (120, 180), ("1E5560", "2B6E70", "16303F"), 4, None, .8, 1.3)
    near = stand(11, 800, 18, (250, 350), ("143F4C", "1F5C62", "10202F"), 6, "6FB7B4", 1, 1.7)
    oaks = place(*[oak(h, ("17434A", "23635C", "3C8A6C", "1B2436"), .16*h*gust, t, k, x=x, y=y) for k, (x, y, h) in enumerate(((210, 818, 300), (1010, 806, 250), (1480, 822, 330)))], y=down(1))

    grass = []
    for i in range(200):
        x, h = -10 + 1620*(i + rnd.random())/200, rnd.uniform(26, 66) if i % 4 != 1 else rnd.uniform(18, 34)
        push = (13 + 9*sin(3.1*t + .011*x) + 6*gust)*h/50
        base = rnd.uniform(866, 912)
        grass.append(draw([0, 3, 3, 4], [(x - 3.4, base), (x - 3 + .1*push, base - .4*h), (x + .4*push, base - .8*h), (x + push, base - h), (x + .5*push + 2, base - .7*h),
                                         (x + 4 + .1*push, base - .4*h), (x + 3.6, base)], ("2B6B5E", "1E5350", "3F8A6B", "17434A")[i % 4]))
    ferns = []
    for i in range(15):
        x, size = -20 + 118*i + rnd.uniform(-30, 30), rnd.uniform(70, 120)
        for m in range(5):
            a, long = -1.15 + .575*m + rnd.uniform(-.1, .1), size*(1 - .1*abs(m - 2))
            sway = (.10*sin(2.7*t + .7*i + m) + .10*gust)*long
            rib = [(long*u*math.sin(a) + sway*u*u, -long*u*math.cos(a) + .34*long*u*u*abs(math.sin(a))) for u in (j/9 for j in range(10))]
            leaflets = []
            for side in (1, -1):
                teeth = [(rib[j], .17*long*math.sin(math.pi*(j + .6)/10)) for j in range(1, 9)]
                for (px, py), w in teeth if side > 0 else teeth[::-1]:
                    leaflets += [(px + side*w*math.cos(a) + .3*w*math.sin(a), py + side*w*math.sin(a) - .3*w*math.cos(a)), (px + side*.18*w*math.cos(a), py + side*.18*w*math.sin(a))]
                if side > 0:
                    leaflets.append(rib[9])
            ferns.append(place(poly([rib[0], *leaflets], ("1F5B52", "2A7560", "35906C")[(i + m) % 3]), line(rib[::3], "173F40", 1.8), x=x, y=880))
    shelter = [mushroom(2.1, "D9505A", t, 0, x=1290, y=872), mushroom(1.05, "F08A4B", t, 1, x=1426, y=878), mushroom(.8, "D9505A", t, 2, x=1178, y=880),
               hedgehog(t, 1.45, -1, x=1262, y=880), hedgehog(t + 1.3, .8, 1, x=1346, y=884), hedgehog(t + .6, .7, -1, x=1200, y=888)]

    rain = []
    for i in range(380):
        depth = rnd.uniform(.35, 1)
        long = 26 + 46*depth
        speed, x0, y0 = 900*depth + 500, rnd.uniform(-100, 1900), rnd.uniform(0, 1100)
        drop_ = mod(y0 + speed*t, 1100)
        w = .8 + 1.3*depth
        streak = draw([0, 3, 3, 4], [(0, 0), (-1.3*w, -.02*long), (.06*long - w, -.4*long), (.2*long, -long), (.06*long + w, -.4*long), (1.3*w, -.02*long), (0, 0)],
                      ("9CC9E8", "CDE7F7", "6FA3CC")[i % 3], opacity=.35 + .45*depth)
        streak.translation = (x0 - .2*drop_, 60 - drop_, 0)
        rain.append(streak)
    leaves = []
    for i in range(34):
        x0, y0, pace = rnd.uniform(0, 1800), rnd.uniform(240, 800), rnd.uniform(260, 520)
        curl = 5*sin(8*t + i)
        leaves.append(place(draw([0, 3, 3, 4], [(-13, 0), (-5, -9 - curl), (6, -8 + curl), (14, 0), (6, 7 + curl), (-5, 8 - curl), (-13, 0)], ("7DB36B", "D9A441", "4F9A6E")[i % 3]),
                            line([(-13, 0), (0, .5*curl), (14, 0)], "2B5E4B", 1.4), x=mod(x0 + pace*t, 1800) - 100, y=y0 + 40*sin(3*t + i), angle=(200 + 9*i)*t))
    rings = []
    for i in range(20):
        x, y, p = rnd.uniform(40, 1560), rnd.uniform(846, 892), mod(1.7*t + rnd.random(), 1)
        ring = disc(0, 0, 26, "9CC9E8", ry=7, opacity=1 - p)
        ring.fill_opacity, ring.stroke_width, ring.stroke_color = 0, 2.2, rgb("BFE3F5")
        hop = 4*p*(1 - p)
        rings += [place(ring, x=x, y=y, scale=.2 + p), *[place(disc(0, 0, 2.6, "DDF3FF"), x=x + s*20*p, y=y - (24 - 5*abs(s))*hop, scale=minimum(1, 10*(1 - p))) for s in (-1.3, -.5, .5, 1.3)]]
    falling = []
    for i in range(66):
        r, x0, y0, pace = rnd.uniform(7, 23), rnd.uniform(40, 1560), rnd.uniform(0, 1120), rnd.uniform(420, 760)
        y = mod(y0 + pace*t, 1120) - 110
        falling.append(droplet(r, t, rnd.random(), (BLUE, PEARL, ROUGH)[i % 3], lean=.22*sin(3*t + i), stretch=1.17 + .05*sin(9*t + i), x=x0 - .16*(y - 450), y=y, angle=10))
    speed = []
    for i in range(12):
        side = -120 + 22*i
        dash = mod(rnd.random() + 2.6*t, 1)
        speed.append(line([(side, -170 - 70*dash), (side + .1, -230 - 70*dash - 24*(i % 3))], "DDF3FF", 3.2, opacity=.75*(1 - dash)))
    dive = hero(84, t, lean=.16*sin(6*t), stretch=1.13 + .05*sin(9*t), joy=.55 + .45*sin(1.8*t), gaze=(.03*sin(2*t), .05), angle=8 + 3*sin(2.4*t))
    lead = place(*speed, dive, x=720 + 40*sin(1.1*t), y=360 + 40*sin(1.7*t) + 130*between(t, 3.2, seconds))
    return [place(*sky), place(*roof), place(*bolts), *land, far, place(*ground[:1], y=down(.8)), oaks, near, place(*ground[1:], y=down(1)),
            place(*rings, y=down(1)), place(*ferns, y=down(1.05)), place(*grass[::2], y=down(1.1)), place(*shelter, y=down(1.1)), place(*grass[1::4], y=down(1.1)), place(*rain), place(*leaves), place(*falling), lead]


# --- 4. Down the river, through the town. ---

def blossom(t, crown, x, y, h, k, fruit):
    """A garden tree."""
    rnd, (dark, mid, light) = Random(f"blossom {k}"), crown
    sway = 3*sin(1.5*t + k)
    parts = [draw([0, 3, 1, 3, 4], [(-.05*h, 0), (-.03*h, -.1*h), (-.03*h, -.3*h), (-.02*h + .3*sway, -.5*h), (.02*h + .3*sway, -.5*h), (.03*h, -.3*h), (.03*h, -.1*h), (.06*h, 0)], "6A4250")]
    for ink, size, dx, dy in ((dark, .34, 0, 0), (mid, .27, -.04, -.05), (light, .15, -.1, -.12)):
        ring = [((dx + size*far*math.cos(a))*h + sway, (dy - .64 + .92*size*far*math.sin(a))*h) for a, far in
                ((TAU*i/12, rnd.uniform(.9, 1.1)*(1 + .03*sin(2.6*t + 2.4*i))) for i in range(12))]
        parts.append(puff(ring, ink, .5))
    for i in range(9):
        a, far = rnd.uniform(0, TAU), rnd.uniform(.1, .28)
        parts.append(disc(h*far*math.cos(a) + sway, h*(-.64 + .9*far*math.sin(a)), .017*h + 1, fruit))
    return place(*parts, x=x, y=y)


def house(t, x, y, w, h, wall, roof, seed):
    """Timber, tiles, shutters, flowers and a smoking chimney."""
    rnd, tall = Random(f"house {seed}"), h*rnd_share(seed)
    (light, shade), (tile, dark) = wall, roof
    beam, parts = "6B3F3A", []
    chimney = w*rnd.choice((.2, .72))
    for k in range(6):  # smoke thins out as it climbs
        p = mod(.22*t + k/6 + .13*seed, 1)
        ring = [((10 + 26*p)*math.cos(TAU*i/9)*(1 + .1*sin(3*t + 2*i + k)), (8 + 20*p)*math.sin(TAU*i/9)) for i in range(9)]
        parts.append(place(puff(ring, "FFFFFF", .5, opacity=.62*(1 - p)*minimum(1, 8*p)), x=chimney + 10 + 60*p*p + 7*sin(2*t + 5*p), y=-h - tall*.62 - 20 - 150*p))
    parts += [box(chimney, -h - tall*.75, 20, tall*.6, "A85B52"), box(chimney - 3, -h - tall*.78, 26, 8, "7C3F42"),
              box(0, -h, w, h, light), box(w*.8, -h, w*.2, h, shade), box(-2, -14, w + 4, 14, "A79C97")]
    parts += [line([(at*w, -h), (at*w, -14)], beam, 5) for at in (.02, .34, .66, .98)] + [line([(0, -h*at), (w, -h*at)], beam, 5) for at in (.98, .5)]
    parts += [line([(.02*w, -h*.5), (.34*w, -h*.97)], beam, 4), line([(.98*w, -h*.5), (.66*w, -h*.97)], beam, 4)]
    over = .09*w
    parts.append(poly([(-over, -h + 5), (.2*w, -h - tall), (.8*w, -h - tall), (w + over, -h + 5)], dark))
    rows = 6
    for k in range(rows):  # tiles, a scalloped row at a time
        a, b = k/rows, (k + 1)/rows
        x0, x1 = -over + (over + .2*w)*(1 - b), w + over - (over + .2*w)*(1 - b)
        top, low, n = -h - tall + (tall + 5)*a, -h - tall + (tall + 5)*b, 8
        lip = [(x1 - (x1 - x0)*i/n, low - 5) for i in range(n + 1)]
        out = [(x0 + 4, top), (x1 - 4, top), lip[0]]
        for (ax, ay), (bx, by) in zip(lip, lip[1:]):
            out += [(ax, ay + 9), (bx, by + 9), (bx, by)]
        parts.append(draw([0, 1, 1, *[3]*n, 4], out, mix(tile, dark, .12*(k % 2) + .06*k)))
    for row, foot in enumerate((-h*.62, -h*.16)):
        for col in range(3):
            if row and col == 1:
                continue
            cx, ww, hh = (.18 + .32*col)*w, .15*w, .26*h
            lit = rnd.random() < .5
            parts += [box(cx - ww*.5 - 3, foot - hh - 3, ww + 6, hh + 6, "FFF6E4"), box(cx - ww*.5, foot - hh, ww, hh, "FFE08A" if lit else "4C7FA6"),
                      poly([(cx - ww*.5, foot - hh*.3), (cx - ww*.5, foot - hh), (cx + ww*.1, foot - hh)], "FFF2C0" if lit else "7FB2D1"),
                      line([(cx, foot - hh), (cx, foot)], "FFF6E4", 2.4), line([(cx - ww*.5, foot - hh*.5), (cx + ww*.5, foot - hh*.5)], "FFF6E4", 2.4),
                      box(cx - ww*.5 - 11, foot - hh - 2, 7, hh + 4, dark), box(cx + ww*.5 + 4, foot - hh - 2, 7, hh + 4, dark), box(cx - ww*.5 - 6, foot + 2, ww + 12, 6, beam)]
            parts.append(puff([(cx + ww*.55, foot + 2), (cx + ww*.2, foot - 5 + 1.5*sin(2*t + col)), (cx - ww*.2, foot - 5 + 1.5*sin(2*t + col + 2)), (cx - ww*.55, foot + 2)][::-1], "4F9A5E", .4, flat=True))
            parts += [disc(cx + ww*d, foot - 4 + 1.5*sin(2*t + col + 5*d), 3.4, rnd.choice(("FF6F7D", "FFD15C", "FFFFFF"))) for d in (-.35, 0, .35)]
    door = .5*w
    parts += [draw([0, 1, 3, 3, 1, 4], [(door - .1*w, -14), (door - .1*w, -h*.3), (door - .1*w, -h*.44), (door - .04*w, -h*.46), (door, -h*.46),
                                      (door + .04*w, -h*.46), (door + .1*w, -h*.44), (door + .1*w, -h*.3), (door + .1*w, -14)], dark),
              box(door - .07*w, -h*.36, .14*w, h*.12, "FFE9B8", 3), disc(door + .06*w, -h*.17, 2.6, "FFD15C"), box(door - .14*w, -14, .28*w, 7, "8C817E")]
    return place(*parts, x=x, y=y)


def rnd_share(seed):
    return (.78, .95, .7, .86, 1.02)[seed % 5]


def walker(t, size, coat, trousers, skin, hair, phase, look=1, hat=None, **kw):
    """A townsperson mid-stride."""
    a, parts = 5.4*t + phase, []
    for s, ink in ((math.pi, mix(trousers, "14224D", .3)), (0, trousers)):
        fx, fy = 15*cos(a + s), -7*maximum(0, sin(a + s)) - 3
        parts += [line([(0, -36), (.5*fx + 5, -19 + .4*fy), (fx, fy)], ink, 8), smooth([(fx - 5, fy - 3), (fx + 6, fy - 2), (fx + 9, fy + 3), (fx - 6, fy + 3)], "3A2A3C")]
    swing = 14*cos(a + math.pi)
    parts.append(line([(-2, -68), (-5 - .5*swing, -54), (2 - swing, -42)], mix(coat, "14224D", .25), 7))
    flare = 2.5*sin(a)
    parts += [draw([0, 3, 3, 1, 4], [(-9, -74), (-15, -60), (-15 - .5*flare, -44), (-14 - flare, -30), (-6 - .5*flare, -27), (7 + .5*flare, -27), (14 + flare, -30), (10, -74)], coat),
              line([(1, -72), (2 + .3*flare, -29)], mix(coat, WHITE, .3), 1.8), line([(-10, -72), (0, -69), (10, -72)], mix(coat, WHITE, .55), 6),
              disc(1, -86, 12, skin), puff([(-12, -85), (-8, -98), (5, -100), (13, -90)], hair, .35, flat=True), disc(-6, -88, 7, hair),
              disc(6, -86, 1.6, INK), disc(4, -81, 2.4, CHEEK, opacity=.6), line([(6, -80), (8, -79.4), (10, -80.4)], INK, 1.2)]
    parts += [line([(3, -68), (6 + .5*swing, -54), (3 + swing, -42)], coat, 7), disc(3 + swing, -41, 3.8, skin)]
    if hat:
        parts += [box(-15, -97, 32, 4.5, hat, 2), box(-9, -111, 20, 15, hat, 4)]
    return place(*parts, scale=size, facing=look, **kw)


def duck(t, size, look, body, x, y, phase=0.):
    nod = 2.4*sin(3.2*t + phase)
    return place(smooth([(-34, -14), (-22, -10), (0, -17), (16, -14), (22, -2), (8, 9), (-16, 9), (-30, 0)], body[0]),
                 smooth([(-24, -9), (-4, -13 + .5*nod), (8, -5), (-8, 3), (-22, 0)], body[1]), smooth([(12, -8), (14 + .3*nod, -24), (20 + nod, -36), (30 + nod, -28), (24, -8)], body[2]),
                 disc(23 + nod, -34, 9.5, body[2]), smooth([(31 + nod, -36), (43 + nod, -32), (31 + nod, -30)], "F6A03C"), disc(26 + nod, -37, 1.9, INK),
                 line([(-40, 10), (0, 13 + .5*nod), (38, 9)], "D8F1FA", 2.6), line([(-60, 15), (-46, 17), (-30, 15)], "D8F1FA", 2),
                 x=x, y=y + 3*sin(1.8*t + phase), scale=size, facing=look, angle=2*sin(1.8*t + phase + 1))


def balloon(t, size, inks, x, y, phase):
    gores = []
    for k in range(6):
        a, b = -1 + k/3, -1 + (k + 1)/3
        gores.append(draw([0, 3, 1, 3, 4], [(0, -150), (a*64, -148), (a*92, -70), (a*16, -18), (b*16, -18), (b*92, -70), (b*64, -148), (0, -150)], inks[k % len(inks)]))
    ropes = [line([(s*14, -18), (s*9, 4)], "6A4250", 1.6) for s in (-1, 1)]
    flags = [poly([(-52 + 21*k, -76 + 9*math.sin(math.pi*k/5)), (-31 + 21*k, -76 + 9*math.sin(math.pi*(k + 1)/5)), (-41 + 21*k + 2.5*sin(4*t + k), -56 + 9*math.sin(math.pi*(k + .5)/5))], "FFD95A") for k in range(5)]
    return place(*gores, *flags, *ropes, box(-11, 4, 22, 17, "B5713F", 4), box(-12, 3, 24, 5, "8A4F33", 2), disc(-4, -1, 4.5, "F1C09A"), disc(5, 0, 4, "8D5A41"),
                 x=x, y=y + 9*sin(.9*t + phase), scale=size, angle=2.5*sin(.8*t + phase))


def mill(t, x, y):
    """The wheel the river turns."""
    parts = [disc(0, 0, r, "7A4B3A") for r in (112,)]
    parts[0].fill_opacity, parts[0].stroke_width, parts[0].stroke_color = 0, 13, rgb("7A4B3A")
    rim = disc(0, 0, 84, "93604A")
    rim.fill_opacity, rim.stroke_width, rim.stroke_color = 0, 8, rgb("93604A")
    spokes = [place(box(-4, -112, 8, 112, "93604A"), box(-21, -134, 42, 27, "A9714F", 3), box(-21, -134, 42, 8, "C98F66", 3), line([(-15, -118), (15, -118)], "7A4B3A", 1.8), angle=30*k)
              for k in range(12)]
    wheel = place(*parts, rim, *spokes, disc(0, 0, 20, "5E3830"), disc(0, 0, 8, "C98F66"), angle=-WHEEL_SPEED*t)
    spray = []
    for k in range(26):
        p, side = mod(1.25*t + k*.381966, 1), .4 + .6*math.sin(7*k)**2
        spray.append(disc(-86 - 96*side*p, 74 - 150*side*p + 210*p*p, 3 + 5*side, ("E4F7FF", "A9DDF2")[k % 2], opacity=1 - p*p))
    return place(wheel, *spray, x=x, y=y)


def town(t, seconds):
    rnd = Random("town")
    pan = 560*between(t, -.6, seconds + .6)
    sky = [disc(1180, 640, r, ink) for r, ink in zip((1500, 1180, 1010, 860, 730, 620, 520, 430), ramp(("79C7EC", "A5DDF2", "D2EFF2", "FBF3D9", "FFE4AE"), 8))]
    bow = []
    for k, ink in enumerate(("F0616D", "FF9E4F", "FFD95A", "6CCB82", "4FB0E8", "8A74D6")):
        arc = [(700 + (560 - 17*k)*math.cos(math.pi*i/16), 640 - (560 - 17*k)*math.sin(math.pi*i/16)) for i in range(17)]
        bow.append(line(arc, ink, 17, opacity=.5))
    white = ("CDE9F5", "E6F5FB", "FFFFFF")
    clouds = [place(*cloud(w, h, white, 40 + k, t, 10), x=x + p*t - .1*pan, y=y) for k, (x, y, w, h, p) in enumerate((
        (170, 170, 330, 84, 9), (560, 120, 230, 54, 6), (1010, 190, 300, 70, 11), (1480, 130, 360, 92, 7), (1830, 210, 260, 60, 9), (790, 300, 210, 44, 12), (1300, 320, 260, 50, 14)))]
    air = [balloon(t, .95, ("F0616D", "FFF3D6", "FF9E4F"), 640 - .16*pan + 9*t, 300, 0), balloon(t, .6, ("4FB0E8", "FFF3D6", "8A74D6"), 1120 - .13*pan + 7*t, 230, 2),
           balloon(t, .42, ("6CCB82", "FFF3D6", "FFD95A"), 1560 - .11*pan + 5*t, 280, 4)]
    flock = [gull(t, .42 + .05*(k % 3), 2.1*k, 200 + 62*k + 30*math.sin(3*k) + 58*t, 230 + 26*math.sin(2*k) - 7*t) for k in range(7)]

    hills = []
    for k, (y, high, inks) in enumerate(((520, 120, ("9CCFB4", "B4DCBB", "88C0AA")), (580, 96, ("74B98B", "8FCB93", "62A880")), (640, 66, ("4F9F74", "6CB57B", "43906C")))):
        ridge = [(x, y - high*(.5 + .5*math.sin(.0036*x + 2.2*k + .5))) for x in range(-80, 2340, 80)]
        layer = [band(ridge, 780, inks[0])]
        for m in range(15):  # ploughed strips and hedges, over the hill
            x = -60 + 160*m + rnd.uniform(-30, 30)
            top = [(x + 22*i, y - high*(.5 + .5*math.sin(.0036*(x + 22*i) + 2.2*k + .5)) + 9 + 2*i) for i in range(6)]
            layer.append(ribbon(top, [(px - 34, py + 44 + 7*math.sin(m)) for px, py in top], inks[1 + m % 2]))
            layer.append(line([(px - 17, py + 24) for px, py in top], inks[2 - m % 2], 2.4))
        for m in range(20):
            x = -40 + 118*m + rnd.uniform(-30, 30)
            foot, r = y - high*(.5 + .5*math.sin(.0036*x + 2.2*k + .5)) + 6, 9 + 4*k + rnd.uniform(0, 5)
            layer += [disc(x, foot - r, r, mix(inks[2], "1E5F52", .35), ry=1.25*r), disc(x - .25*r, foot - 1.2*r, .55*r, inks[2], ry=.7*r)]
        hills.append(place(*layer, x=-pan*(.2 + .14*k)))

    walls = (("FBE3C0", "E9C79D"), ("F7B8A0", "E39B86"), ("CFE3E8", "AECBD4"), ("FCD98B", "EDBF68"), ("E9D3E8", "CFB2D2"))
    roofs = (("D9634F", "A9443F"), ("5E7FA8", "41608A"), ("C9774B", "96533A"), ("7A8F6A", "566B4E"))
    street, x = [], -70
    for k in range(13):
        w, h = rnd.uniform(136, 178), rnd.uniform(118, 168)
        street.append(house(t, x, 694, w, h, walls[k % 5], roofs[k % 4], k))
        x += w + rnd.choice((22, 30, 60))
    crowns = (("3F8F63", "5CAD6B", "86C878"), ("C9607F", "E3849A", "F7B0B8"), ("4A9A7A", "69B889", "9BD6A0"), ("D98B3D", "EBAA52", "F9CC7C"))
    garden = [blossom(t, crowns[k % 4], 40 + 186*k + rnd.uniform(-20, 20), 700, rnd.uniform(120, 165), k, ("FFE38A", "FFFFFF", "F0616D", "C9483F")[k % 4]) for k in range(12)]
    quay = [box(-100, 690, 2500, 34, "D8CBBE"), box(-100, 690, 2500, 7, "EFE5D8"), box(-100, 722, 2500, 34, "A3978F")]
    for row in range(2):
        for k in range(52):
            quay.append(box(-90 + 46*k + 22*row, 726 + 14*row, 42, 12, ("B8ABA1", "ADA097", "C4B8AD")[(k*7 + row) % 3], 4))
    ropes = []
    for k, (x0, x1, y) in enumerate(((250, 560, 560), (900, 1230, 556), (1530, 1880, 562))):  # bunting and washing between the roofs
        sag = [(x0 + (x1 - x0)*i/12, y + 44*math.sin(math.pi*i/12) + 2.5*sin(2*t + i)) for i in range(13)]
        ropes.append(line(sag, "6A4250", 2))
        for i, (px, py) in enumerate(sag[1:-1]):
            sway = 6*sin(3.4*t + .8*i + k)
            if k == 1:
                ropes.append(smooth([(px - 12, py), (px + 12, py), (px + 14 + sway, py + 18), (px + 11 + 1.5*sway, py + 38), (px + 1.5*sway, py + 35), (px - 13 + 1.5*sway, py + 38), (px - 13 + sway, py + 18)],
                                    ("FFFFFF", "F7B8A0", "8FC7E8", "FFE38A")[i % 4]))
                ropes += [disc(px + d, py, 2, "C98F66") for d in (-9, 9)]
            else:
                ropes.append(poly([(px - 11, py), (px + 11, py), (px + 1.6*sway, py + 26)], ("F0616D", "FFD95A", "4FB0E8", "6CCB82")[i % 4]))
    skins, hairs = ("F1C09A", "8D5A41", "E0A57C", "C98A63"), ("3A2A3C", "7A3E2E", "E0B354", "2A2030", "D9D9E3")
    folk = [walker(t, .82 + .12*math.sin(5*k)**2, ("E85D66", "3F87C4", "F2A33C", "5BAA7A", "8A6BC8")[k % 5], ("34466E", "6B4A58", "3E5F5B")[k % 3], skins[k % 4], hairs[k % 5], 1.9*k, 1 if k % 3 else -1,
                   ("6B3F4A", None, None, "2F4E78")[k % 4], x=90 + 210*k + (44 if k % 3 else -40)*t, y=712 + 5*(k % 2)) for k in range(10)]
    lamps = []
    for k in range(7):
        x = 170 + 330*k
        lamps += [box(x - 3, 580, 6, 114, "3A4663"), box(x - 8, 688, 16, 7, "3A4663", 2), poly([(x - 9, 578), (x - 6, 558), (x + 6, 558), (x + 9, 578)], "FFE9A8"), poly([(x - 10, 558), (x, 546), (x + 10, 558)], "3A4663")]

    # The river: bands that slide past one another, what they mirror, and what floats.
    river = []
    for k, ink in enumerate(ramp(("8FD8EC", "5FC0E4", "3FA7DA", "2F8FCB", "2577B5"), 6)):
        y, size = 752 + 27*k, 3 + 1.3*k
        crest = [(x, y + size*sin(TAU*x/(190 + 40*k) - (1.6 + .3*k)*t + k) + .5*size*sin(TAU*x/(97 + 13*k) - 2.3*t + 2*k)) for x in range(-60, 1700, 36)]
        river.append(band(crest, 960, ink))
        river.append(line(crest, mix(ink, WHITE, .5), 1.6 + .3*k))
        for m in range(17):
            x, half = mod(rnd.uniform(0, 1720) + (60 + 22*k)*t - .9*pan, 1720) - 60, rnd.uniform(14, 40)
            river.append(place(line([(-half, 0), (-.3*half, -3 - 2*sin(2.4*t + m)), (.4*half, 2 + 2*sin(2.4*t + m + 1)), (half, 0)], mix(ink, WHITE, .34), 2 + .5*k), x=x, y=y + 14))
        if k == 1:
            for m in range(13):  # the houses, upside down
                x, c = -10 + 178*m, walls[m % 5][0]
                sides = [[(s*(46 - 5*i) + 7*sin(2.6*t + 1.3*i + m), 4 + 15*i) for i in range(6)] for s in (-1, 1)]
                river.append(place(ribbon(*sides, c, opacity=.3), x=x + 70 - pan*.92, y=764))
    drake, hen, chick = ("B9C6CF", "8FA0AD", "2E8B6D"), ("C99B6B", "A87B50", "B98A5C"), ("FFD95A", "F2BE3C", "FFD95A")
    birds = [duck(t, 1.15, 1, drake, 250 + 34*t, 812), duck(t, 1., 1, hen, 130 + 34*t, 822, 1.5), *[duck(t, .5, 1, chick, 60 - 36*k + 34*t, 826 + 3*(k % 2), 2 + k) for k in range(4)],
             duck(t, 1., -1, hen, 1420 - 22*t, 806, .7), duck(t, 1.1, -1, drake, 1530 - 22*t, 816, 2.2)]
    bob = 6*sin(2*t)
    raft = [draw([0, 3, 3, 3, 3, 4], [(-150, -10), (-96, 30), (50, 40), (142, 2), (166, -8), (182, -26), (196, -34), (176, -36), (160, -26), (140, -22), (60, -40), (-90, -40), (-150, -10)], "3F9A5E"),
            draw([0, 3, 3, 3, 4], [(-150, -10), (-96, 30), (50, 40), (142, 2), (90, 12), (40, 18), (-10, 16), (-60, 14), (-110, 4), (-150, -10)], "2E7C52"),
            line([(-140, -8), (0, 0), (140, -14)], "BFE59A", 4), *[line([(-90 + 44*k, -4), (-76 + 44*k, -14), (-66 + 44*k, -28)], "7CC47A", 2.6) for k in range(5)]]
    crew = [droplet(30, t, .3, PEARL, lean=.2*sin(2*t), x=-84, y=-42, angle=6*sin(2.2*t)), droplet(24, t, .7, ROUGH, lean=.2*sin(2*t + 1), x=84, y=-36, angle=6*sin(2.2*t + 1)),
            hero(62, t, lean=.24*sin(1.9*t), stretch=1 + .05*sin(4*t), joy=.7 + .3*sin(1.4*t), gaze=(.07, -.02), x=2, y=-78, angle=5*sin(2*t + .5))]
    raft_ = place(*raft, *crew, x=730 + 60*sin(.6*t), y=846 + bob, angle=3*sin(2*t + .8))
    front = [ribbon([(x, 884 + 7*sin(TAU*x/300 - 2.4*t)) for x in range(-60, 1700, 60)], [(x, 960) for x in range(-60, 1700, 60)], "1D639E")]
    reeds = []
    for k in range(44):
        x, h = -40 + 62*k + rnd.uniform(-22, 22), rnd.uniform(90, 210)
        if 520 < x < 1500 and k % 4:
            h *= .5
        push = (.14 + .05*sin(1.6*t + .9*k))*h
        reeds.append(draw([0, 3, 3, 4], bent([(-5, 0), (-4, -.4*h), (-1, -.8*h), (0, -h), (3, -.7*h), (5, -.35*h), (6, 0)], push, h), ("2C6E57", "3C8A63", "1F5A50")[k % 3]))
        if k % 3 == 0:
            reeds.append(line(bent([(12, 0), (12, -.5*h), (12, -1.02*h)], .8*push, h), "2C6E57", 3.4))
            reeds.append(line(bent([(12, -1.0*h), (12, -1.1*h), (12, -1.22*h)], .8*push, h), "7A4B3A", 11))
        reeds[-1].translation = (x, -920, 0)
        for r in reeds[-3 if k % 3 == 0 else -1:]:
            r.translation = (x, -920, 0)
    move = -pan*.92
    return [place(*sky), place(*bow), place(*clouds), place(*air), place(*flock), *hills, place(*garden[::2], x=move), place(*street, *ropes, x=move), place(*garden[1::2], x=move, y=4),
            place(*quay, *lamps, *folk, x=move), place(*river[:18]), place(mill(t, 1010, 742), x=move), place(*river[18:]), place(*birds), raft_, place(*front), place(*reeds, x=-1.35*pan)]


# --- 5. Under the sea. ---

def kelp(t, h, inks, phase, x, y, blades=9):
    """A ribbon of weed with blades on both sides, all of it carried by the swell."""
    def drift(up):
        return (30*sin(1.1*t + phase - 2.4*up) + 16*sin(1.9*t + 1.7*phase - 4*up))*up

    steps = [k/8 for k in range(9)]
    stem = ribbon([(drift(u) - 5*(1 - .7*u), -h*u) for u in steps], [(drift(u) + 5*(1 - .7*u), -h*u) for u in steps], inks[0])
    parts = [stem]
    for k in range(blades):
        u, side = .1 + .86*k/blades, 1 - 2*(k % 2)
        root, long = drift(u), (.30 - .13*u)*h*.62
        tip = side*long + 9*sin(1.6*t + phase - 3*u)
        leaf = [(root, -h*u), (root + .3*tip, -h*u - .22*long), (root + .72*tip, -h*u - .42*long), (root + tip, -h*u - .72*long), (root + .62*tip, -h*u - .06*long), (root + .25*tip, -h*u + .05*long)]
        parts.append(smooth(leaf, inks[1 + k % 2]))
        parts.append(line([leaf[0], ((leaf[1][0] + leaf[5][0])*.5, -h*u - .09*long), leaf[3]], inks[0], 1.5))
    return place(*parts, x=x, y=y)


def jelly(t, size, inks, phase, x, y, **kw):
    """A bell that closes and opens, and what trails behind it."""
    beat = sin(2.6*t + phase)
    wide, tall = 60 - 9*beat, 58 + 9*beat
    dome, inner, veil = inks
    parts = []
    for k in range(9):
        root = (-.8 + .2*k)*wide
        parts.append(line([(root*(1 - .05*j) + (3 + 2.4*j)*sin(2.6*t + phase - .8*j + .5*k), 4 + 21*j + 3*beat) for j in range(6 + k % 3)], veil if k % 2 else inner, 3.4 - .2*(k % 3), opacity=.8))
    hem = [(wide*(1 - k/3.5), 2 + 3*sin(4*t + k)) for k in range(8)]
    out = [(-wide, 0), (-wide*1.06, -tall*.8), (-wide*.5, -tall*1.25), (0, -tall*1.25), (wide*.5, -tall*1.25), (wide*1.06, -tall*.8), (wide, 0)]
    for (ax, ay), (bx, by) in zip(hem, hem[1:]):
        out += [(ax, ay + 9), (bx, by + 9), (bx, by)]
    parts += [draw([0, 3, 3, *[3]*7, 4], out, dome, opacity=.92),
              smooth([(-.72*wide, -10), (-.6*wide, -.7*tall), (0, -1.02*tall), (.6*wide, -.7*tall), (.72*wide, -10), (0, -3)], inner, opacity=.8),
              smooth([(-.62*wide, -.42*tall), (-.44*wide, -.78*tall), (-.16*wide, -.95*tall), (-.36*wide, -.62*tall)], WHITE, opacity=.65)]
    parts += [disc(d*wide, -tall*(.42 - .5*d*d), 4.2, veil) for d in (-.3, 0, .3)]
    parts += [disc(d*wide, -.2*tall, 3.6, INK, ry=5) for d in (-.2, .2)] + [line([(-.07*wide, -.1*tall), (0, -.05*tall), (.07*wide, -.1*tall)], INK, 2)]
    return place(*parts, scale=size, x=x, y=y, angle=5*sin(.9*t + phase), **kw)


def turtle(t, size, x, y):
    stroke, late = sin(1.9*t), sin(1.9*t - .8)
    skin, spot, shell = "5FB58A", "3F8F73", ("3E7A5C", "79B35F", "A9CF6E")

    def flipper(x, y, long, wide, a, trail):
        """A blade that beats about its root, its tip behind the beat."""
        blade = [(-.5*wide, 0), (-.62*wide, .45*long), (-.25*wide + .5*trail, .85*long), (.3*wide + trail, long), (.55*wide + .4*trail, .6*long), (.5*wide, .1*long)]
        return turned([(x + px, y + py) for px, py in blade], a, x, y)

    far = smooth(flipper(58, 12, 74, 26, -.35 - .5*stroke, -9*late), spot)
    back = [smooth(flipper(-92, 4 + dy, 58, 24, 1.05 + .22*(late if dy else stroke), 7*late), ink) for ink, dy in ((spot, -9), (skin, 0))]
    neck = smooth([(76, -8), (104, -24), (132, -30), (152, -20), (150, -2), (126, 8), (90, 16)], skin)
    front = flipper(36, 14, 112, 36, .55 + .62*stroke, 20*late)
    marks = turned([(33, 46), (31 + 3*late, 72), (34 + 9*late, 98)], .55 + .62*stroke, 36, 14)
    parts = [far, *back, neck, smooth([(-104, 10), (-60, 34), (20, 38), (86, 14), (40, 22), (-50, 20)], "E9DDA6"),
             smooth([(-108, 10), (-92, -28), (-44, -62), (12, -64), (62, -40), (90, 6), (40, 20), (-50, 22)], shell[0])]
    for k, (cx, cy, r) in enumerate(((-62, -20, 19), (-24, -36, 22), (20, -36, 21), (56, -14, 17), (-34, 0, 17), (4, -4, 19), (36, 4, 14), (-78, 4, 11))):
        cell = [(cx + r*math.cos(TAU*i/6 + .3), cy + .82*r*math.sin(TAU*i/6 + .3)) for i in range(6)]
        parts += [poly(cell, shell[1]), poly([(cx + .55*(px - cx) - 2, cy + .55*(py - cy) - 2) for px, py in cell], shell[2])]
    parts.append(smooth(front, skin))
    parts += [disc(px, py, 4.5 - .5*i, spot) for i, (px, py) in enumerate(marks)]
    parts += [disc(136, -18, 5.4, WHITE), disc(137.6, -18, 3.4, INK), line([(136, -4), (144, -2), (151, -8)], INK, 2), disc(127, -7, 4.6, CHEEK, opacity=.7), *[disc(98 + 11*i, -12 + 4*(i % 2), 3, spot) for i in range(3)]]
    return place(*parts, x=x, y=y, scale=size, angle=-7 + 4*sin(1.9*t + 1))


def coral(t, k, size, ink, light, x, y):
    """Antlers, a fan or a cluster of tubes."""
    rnd, parts = Random(f"coral {k}"), []
    if k % 3 == 0:
        def limb(px, py, a, long, wide, depth):
            sway = 2.5*sin(1.2*t + k + depth)*(3 - depth)
            tip = (px + long*math.sin(a) + sway, py - long*math.cos(a))
            parts.append(line([(px, py), (px + .4*(tip[0] - px) + 5*math.sin(3*a), py + .5*(tip[1] - py)), tip], ink if depth else light, wide))
            parts.append(disc(tip[0], tip[1], wide*.62, light))
            if depth:
                for d in (-.55, .1, .6):
                    limb(tip[0], tip[1], a + d + rnd.uniform(-.12, .12), long*.68, wide*.72, depth - 1)
        limb(0, 0, rnd.uniform(-.1, .1), 58, 15, 2)
    elif k % 3 == 1:
        for i in range(13):
            a = -1.1 + 2.2*i/12
            tip = 120*(1 - .16*abs(a)) + 5*math.sin(5*i)
            sway = 6*sin(1.3*t + k)
            parts.append(line([(0, 0), (.45*tip*math.sin(.8*a) + .3*sway, -.5*tip*math.cos(.8*a)), (tip*math.sin(a) + sway, -tip*math.cos(a))], ink, 6 - .2*abs(i - 6)))
        for r in (42, 66, 90, 110):
            parts.append(line([(r*math.sin(-1.05 + .3*i) + .055*r*sin(1.3*t + k), -r*math.cos(-1.05 + .3*i)) for i in range(8)], light, 3))
    else:
        for i in range(8):
            px, h, w = -52 + 15*i + rnd.uniform(-3, 3), rnd.uniform(44, 118), rnd.uniform(9, 13)
            sway = 3*sin(1.4*t + i)
            parts += [draw([0, 3, 1, 3, 4], [(px - .6*w, 0), (px - .7*w, -.4*h), (px - w + sway, -.7*h), (px - w + sway, -h), (px + w + sway, -h), (px + w + sway, -.7*h), (px + .7*w, -.4*h), (px + .6*w, 0)], ink),
                      disc(px + sway, -h, w, light, ry=4.5), disc(px + sway, -h, .66*w, mix(ink, INK, .55), ry=2.8)]
    return place(*parts, x=x, y=y, scale=size)


def reef(t, seconds):
    rnd = Random("reef")
    water = [band([(x, -40 + 92*k + 16*sin(.006*x + .8*t + 1.4*k) if k else -60.) for x in range(-60, 1760, 90)], 960, ink)
             for k, ink in enumerate(ramp(("C9F4EE", "86DDE0", "44B8D3", "2590C0", "1B6BA8", "174D8A", "14366D"), 10))]
    shafts = [poly([(x + 20*sin(.7*t + k), -40), (x + w + 20*sin(.7*t + k), -40), (x + 1.9*w - 260 + 60*sin(.5*t + k), 900), (x - 300 + 60*sin(.5*t + k), 900)], "F2FFF4", opacity=.10 + .05*sin(1.1*t + 2*k))
              for k, (x, w) in enumerate(((340, 70), (560, 120), (820, 60), (1010, 150), (1330, 90), (1560, 120)))]
    glints = [place(line([(-rnd.uniform(20, 60), 0), (0, -7 - 5*sin(2*t + k)), (rnd.uniform(20, 60), 0)], WHITE, 3.4, opacity=.7), x=mod(rnd.uniform(0, 1720) + 24*t, 1720) - 60, y=10 + 44*rnd.random()) for k in range(30)]

    rocks = []
    for k, (y, inks) in enumerate(((640, ("22659C", "2F7BB0")), (730, ("1A4F86", "25649A")))):
        for m in range(8):
            x, w, h = -40 + 236*m + rnd.uniform(-60, 60), rnd.uniform(150, 260), rnd.uniform(90, 210)
            pts = [(x - .5*w, 940), (x - .42*w, y - .2*h), (x - .2*w, y - .7*h), (x + .02*w, y - h), (x + .2*w, y - .62*h), (x + .4*w, y - .3*h), (x + .52*w, 940)]
            rocks += [smooth(pts, inks[0]), smooth([(px*.8 + .2*x - .06*w, py + 16 + 12*(i % 2)) for i, (px, py) in enumerate(pts[1:5])] + [(x - .1*w, 930)], inks[1])]
    sand = [band([(x, 806 + 18*math.sin(.005*x + 1)) for x in range(-60, 1760, 90)], 980, "D9B98A"), band([(x, 844 + 14*math.sin(.007*x)) for x in range(-60, 1760, 90)], 980, "EBCF9D"),
            *[line([(x - 40, y), (x - 10, y - 5), (x + 18, y + 2), (x + 44, y - 2)], "CFAA79", 3) for x, y in ((rnd.uniform(0, 1600), rnd.uniform(850, 896)) for _ in range(34))],
            *[disc(rnd.uniform(0, 1600), rnd.uniform(836, 896), rnd.uniform(2, 5), rnd.choice(("FFF1D0", "C99C6C", "B98A7E"))) for _ in range(60)]]
    greens = (("1C6A5C", "2A8A6E", "3FA77C"), ("28726A", "3B9C86", "5BBF9B"), ("4A5B2C", "7C8F3A", "A5B24A"))
    back = [kelp(t, rnd.uniform(300, 520), greens[k % 2], 1.7*k, x, 850, 11) for k, x in enumerate((60, 150, 236, 420, 1130, 1240, 1400, 1490, 1570))]
    fore = [kelp(t, rnd.uniform(170, 300), greens[2 - k % 2], 2.3*k + 1, x, 900, 9) for k, x in enumerate((-6, 96, 330, 1040, 1330, 1590))]
    tones = (("E8566F", "FF8FA0"), ("F2913D", "FFBE73"), ("8A5BC7", "B58CE6"), ("E3568F", "FF93BE"), ("F6C445", "FFE38A"), ("3FA9A0", "7BD6C6"))
    garden = [coral(t, k, size, *tones[k % 6], x, y) for k, (x, y, size) in enumerate(((250, 846, 1.0), (380, 862, .95), (520, 858, .8), (700, 866, .72), (846, 862, .8), (960, 868, .85), (1150, 856, .95), (1270, 870, .8), (1440, 858, 1.05)))]
    anemones = []
    for m, (cx, cy, ink, tip) in enumerate(((610, 882, "E3568F", "FFC1D8"), (1080, 890, "8A5BC7", "D9BFF6"), (160, 892, "F2913D", "FFE0B5"))):
        for i in range(17):
            a, h = -1.15 + 2.3*i/16, 62 - 6*(i % 3)
            wave = 9*sin(2*t + .5*i + m)
            end = (cx + 70*math.sin(a) + wave, cy - h*math.cos(.7*a) - 6)
            anemones += [line([(cx + 26*math.sin(a), cy), (cx + 46*math.sin(a) - .3*wave, cy - .5*h), end], ink, 8), disc(*end, 5.4, tip)]

    shoal = []
    dress = (("FFC94D", "FFF0B8", "F28C3A"), ("FF7F6B", "FFD0B8", "C9485F"), ("6FD0E8", "D8F7FF", "2F7FB8"))
    for k in range(69):  # three shoals that wheel round
        s, i = k % 3, k // 3
        a = .55*t*(1 if s != 1 else -1) + .273*i + 2.1*s
        rx, ry = (560, 470, 640)[s] + 13*(i % 5) - 26, (150, 120, 210)[s] + 17*(i % 4)
        cx, cy = ((760, 300), (980, 470), (800, 400))[s]
        go = 1 if s != 1 else -1
        shoal.append(fish(t, .52 + .07*(i % 3), dress[s], .9*k, cx - rx*cos(a), cy - ry*sin(a), speed=11, angle=-16*go*cos(a), facing=minimum(1, maximum(-1, 6*go*sin(a)))))
    jellies = [jelly(t, 1.1, ("FF9BC4", "FFC7DD", "FFE3EE"), 0, 1260 + 14*sin(.5*t), 330 - 14*t + 16*sin(2.6*t + 1.4)), jelly(t, .74, ("B79BF2", "D6C4FA", "EFE6FF"), 1.7, 1420, 250 - 11*t + 12*sin(2.6*t + 3.1)),
               jelly(t, .6, ("8EE3E6", "C2F4F0", "E8FFFC"), 3.2, 190, 250 - 9*t + 10*sin(2.6*t + 4.6)), jelly(t, .5, ("FFC48E", "FFE0BF", "FFF3E3"), 4.4, 330, 380 - 9*t + 8*sin(2.6*t + 5.8))]
    foam = []
    for k in range(100):
        r = rnd.uniform(3, 13)
        x, p = rnd.choice((rnd.uniform(0, 1600), rnd.gauss(760, 80))), mod(rnd.random() + (.1 + .9/(r + 4))*t, 1)
        ring = disc(0, 0, r, WHITE, opacity=.85)
        ring.fill_opacity, ring.stroke_width, ring.stroke_color = .22, 1.6, rgb("E8FFFF")
        foam.append(place(ring, disc(-.35*r, -.35*r, .22*r, WHITE), x=x + 8*sin(3*t + k), y=880 - 900*p, scale=(.7 + .5*p)*minimum(1, 12*p)))
    sink = between(t, -.4, 3.4)
    dive = hero(78, t, lean=.26*sin(1.7*t), stretch=1 + .06*sin(3.4*t), joy=.8 + .2*sin(2*t), gaze=(.05*sin(.9*t), .04), inks=("55C3F7", "2A96E0", "C9F1FF", "8FE0FF"), x=720 + 46*sin(1.1*t), y=120 + 380*sink + 10*sin(1.6*t), angle=6*sin(1.3*t))
    ring = disc(0, 0, 150, WHITE)
    ring.fill_opacity, ring.stroke_width, ring.stroke_color, ring.opacity = 0, 5, rgb("E8FFFF"), .5*maximum(0, 1 - .9*t)
    splash = place(ring, x=720, y=130 + 300*sink, scale=.7 + 1.4*t)
    return [place(*water), place(*shafts[:3]), place(*rocks[:16]), place(*back), place(*rocks[16:]), place(*shoal[1::3]), place(*jellies), place(*sand), place(*garden), place(turtle(t, 1.25, 1040 + 46*t, 560 - 22*t)),
            place(*anemones), place(*shoal[::3]), place(*glints), place(*shafts[3:]), splash, dive, place(*shoal[2::3]), place(*foam), place(*fore)]


# --- 6. All the water there is. ---

def globe(points, turn, r, tilt=0):
    """Places on a ball that has turned by the angle whose cosine and sine are given; what is behind lies on the rim."""
    c, s = turn
    out = []
    for lon, lat in points:
        lon, lat = math.radians(lon), math.radians(lat)
        a, b = math.cos(lat)*math.sin(lon), math.cos(lat)*math.cos(lon)
        x, z = a*c + b*s, b*c - a*s
        y = -math.sin(lat)
        out.append((r*where(z > 0, x, x/sqrt(maximum(1e-9, x*x + y*y))), r*where(z > 0, y, y/sqrt(maximum(1e-9, x*x + y*y)))))
    return out


def facing(shape, lon, lat, turn):
    """Seen only while its middle is on this side."""
    lon, lat = math.radians(lon), math.radians(lat)
    shape.visible = math.cos(lat)*(math.cos(lon)*turn[0] - math.sin(lon)*turn[1]) > -.12
    return shape


def shore(lon, lat, size, seed, n=20, grow=1., rough=.32):
    """An island or a cloud, in degrees."""
    rnd = Random(f"shore {seed}")
    far = [rnd.uniform(1 - rough, 1 + .75*rough) for _ in range(n)]
    return [(lon + grow*size*far[i]*math.cos(TAU*i/n)/math.cos(math.radians(lat)), lat + grow*size*.8*far[i]*math.sin(TAU*i/n)) for i in range(n)]


def planet(t, seconds):
    rnd = Random("planet")
    space = [disc(800, 450, r, ink) for r, ink in zip((1000, 860, 740, 640, 560, 490, 430), ramp(("0B0E2C", "151A45", "232A66", "33408A", "4A63B4"), 7))]
    mist = [puff([(x + r*far*math.cos(TAU*i/11), y + .55*r*far*math.sin(TAU*i/11)) for i, far in enumerate(rnd.uniform(.8, 1.15)*(1 + .02*sin(t + i)) for i in range(11))], ink, .5, opacity=.16)
            for x, y, r, ink in ((210, 180, 210, "8A5BC7"), (330, 250, 130, "E3568F"), (1390, 700, 240, "3F7FD0"), (1260, 790, 140, "8A5BC7"), (1430, 160, 160, "2F9FB8"), (150, 760, 170, "3F5FC0"))]
    stars = []
    for k in range(600):
        x, y, r = rnd.uniform(-20, 1620), rnd.uniform(-20, 920), rnd.uniform(1.6, 6.5)
        if (x - 800)**2 + (y - 450)**2 < 300**2:
            continue
        body = poly(star(r, .3), ("FFFFFF", "FFE9B8", "BFD9FF")[k % 3]) if k % 3 else disc(0, 0, .42*r, "FFFFFF")
        away = 1 + .10*(1 - between(t, 0, 2.4))
        stars.append(place(body, x=800 + (x - 800)*away, y=450 + (y - 450)*away, scale=.8 + .35*sin(3.2*t + 2.4*k)))

    r = 236
    spin, faster = .34*t + .2, .5*t
    turn, drift = (cos(spin), sin(spin)), (cos(faster), sin(faster))
    air = [disc(0, 0, r + 14*k, "7FD3FF", opacity=.10) for k in range(5, 0, -1)]
    ball = [disc(0, 0, r, "1C6BB8"), disc(-14, -14, r - 20, "2380CC"), disc(-34, -34, r - 62, "2F95DC"), disc(-54, -54, r - 112, "45A9E8")]
    lands = []
    places = ((-60, 28, 26), (-30, -18, 22), (20, 44, 20), (28, 4, 25), (66, 30, 22), (96, -22, 18), (128, 20, 24), (160, -34, 14), (-150, 40, 24), (-118, -12, 20), (-92, 62, 14), (0, -52, 15), (60, -58, 13), (200, 8, 13), (232, -30, 17), (-8, 70, 15))
    for k, (lon, lat, size) in enumerate(places):
        isle = [smooth(globe(shore(lon, lat, size, k, grow=1.2), turn, r), "5CC4EC"), smooth(globe(shore(lon, lat, size, k), turn, r), "5FB872"),
                smooth(globe(shore(lon - 2, lat + 2, size, 40 + k, 14, .58), turn, r), "8FD07A"), smooth(globe(shore(lon + .25*size, lat - .2*size, size, 80 + k, 10, .26), turn, r), "E6C77E")]
        for m in range(4):  # a range of hills
            x, y = lon - .36*size + .2*size*m, lat + .2*size + .1*size*(m % 2)
            isle += [poly(globe([(x - 2.8, y - 2), (x, y + 3.4), (x + 2.8, y - 2)], turn, r), "4E9A63"), poly(globe([(x - 1, y + 1.5), (x, y + 3.4), (x + 1, y + 1.5)], turn, r), "F4FAF0")]
        lands += [facing(part, lon, lat, turn) for part in isle]
    waves = []
    for k in range(120):  # whitecaps, and woods on the land
        lon, lat = rnd.uniform(-180, 180), rnd.uniform(-58, 58)
        waves.append(facing(line(globe([(lon - 3, lat), (lon - 1, lat + 1), (lon + 1, lat - .4), (lon + 3, lat + .5)], turn, r), "8FD6F7", 1.6, opacity=.8), lon, lat, turn))
        lon, lat, size = places[k % 16]
        lon, lat = lon + rnd.uniform(-.55, .55)*size, lat + rnd.uniform(-.45, .45)*size
        lands.append(facing(smooth(globe([(lon + rnd.uniform(1, 1.8)*math.cos(TAU*i/6), lat + rnd.uniform(1, 1.6)*math.sin(TAU*i/6)) for i in range(6)], turn, r), ("3F9A63", "2F8258")[k % 2]), lon, lat, turn))
    sky = []
    for k in range(80):
        lon, lat, size = rnd.uniform(-180, 180), rnd.choice((-1, 1))*rnd.uniform(3, 54), rnd.uniform(5, 12)
        streak = [(lon + (px - lon)*1.9, lat + (py - lat)*.55) for px, py in shore(lon, lat, size, 200 + k, 17, rough=.2)]
        sky += [facing(smooth(globe([(px + 1.6, py - 2) for px, py in streak], drift, r), "124A86", opacity=.3), lon, lat, drift),
                facing(smooth(globe(streak, drift, r), "FFFFFF" if k % 3 else "DDF3FF"), lon, lat, drift)]
    for lon, lat in ((10, 24), (150, -26), (-100, 30)):  # storms seen from above
        for arm in range(4):
            curl = [(lon + 1.9*j*math.cos(.62*j + TAU*arm/4)/math.cos(math.radians(lat)), lat + 1.7*j*math.sin(.62*j + TAU*arm/4)) for j in range(8)]
            sky.append(facing(line(globe(curl, drift, r), "FFFFFF", 5.5), lon, lat, drift))
    dusk = [draw([0, 3, 3, 3, 3, 4], [(r*.5, -r*.866), (r*1.02, -r*.56), (r*1.18, r*.06), (r*.94, r*.5), (r*.72, r*.86), (r*.2, r*1.06), (-r*.34, r*.96),
                                    (-r*.5, r*.866), (r*w, r*.74), (r*(w + .5), r*.1), (r*(w + .32), -r*.42), (r*.5, -r*.866), (r*.5, -r*.866)], "0B1540", opacity=.22) for w in (0, .12)]
    lights = []
    for k in range(60):
        lon, lat, size = places[k % 16]
        lon, lat = math.radians(lon + rnd.uniform(-.6, .6)*size), math.radians(lat + rnd.uniform(-.5, .5)*size)
        a, b = math.cos(lat)*math.sin(lon), math.cos(lat)*math.cos(lon)
        x, z = a*turn[0] + b*turn[1], b*turn[0] - a*turn[1]
        dot = disc(r*x, -r*math.sin(lat), 2.4, "FFE38A", opacity=.7 + .3*sin(5*t + k))
        dot.visible = z > 0
        dot.scale = minimum(1, maximum(.01, 3*(x - .25 - .4*math.sin(lat))))
        lights.append(dot)

    # Round trips: up from the sea, along, and down as rain, out beyond the air.
    trips, crew = [], []
    for k in range(9):
        a0 = TAU*k/9
        arc = [((r + 26 + 64*math.sin(math.pi*i/10))*math.cos(a0 + .052*i), (r + 26 + 64*math.sin(math.pi*i/10))*math.sin(a0 + .052*i)) for i in range(11)]
        path = line(arc, "9FE0FF", 3.2, opacity=.75)
        at = mod(.42*t + .31*k, 1.4)
        path.trim_start, path.trim_end = minimum(1, maximum(0, at - .4)), minimum(1, maximum(.001, at))
        trips.append(path)
    for k in range(104):
        ring = k % 2
        u, a0 = mod(rnd.random() + .2*t, 1), TAU*k/104 + rnd.uniform(-.1, .1)
        a, up = a0 + .5*u + .16*t, r + 30 + (56 + 80*ring + rnd.uniform(-8, 30))*sin(math.pi*u)
        crew.append(droplet(rnd.uniform(6, 12) + 6*ring, t, rnd.random(), (PEARL, BLUE, ROUGH)[k % 3], lean=.2*sin(3*t + k), x=up*cos(a), y=up*sin(a), angle=a*(180/math.pi) + 90, scale=(.35 + .65*sin(math.pi*u))*minimum(1, 6*sin(math.pi*u))))

    out = between(t, -.5, 2.3)
    zoom = 3.1 - 2.15*out
    wink = between(t, 2.1, 2.7)
    face = place(*cheeks(r, y=.3, gap=.6), *eyes(r, t + 1.2, .1, (0, 0), gap=.3, y=.02), *smile(r, .75, y=.26, wide=.17), scale=maximum(.001, wink))
    skin = place(draw([0, 3, 3, 3, 3, 4], [(px*1.5*r, py*1.32*r) for px, py in BODY], "6FD0FA", opacity=.22), draw([0, 3, 3, 3, 4], [(px*1.5*r, py*1.32*r) for px, py in SHADE], "2A96E0", opacity=.30),
                 line([(px*r, py*r) for px, py in ((-.84, -.78), (-1.08, -.36), (-1.22, .06), (-1.25, .42))], "E8FBFF", 26, opacity=.85),
                 line([(px*r, py*r) for px, py in ((.34, 1.33), (.72, 1.2), (1.04, .93), (1.24, .56), (1.29, .24))], "BDEBFF", 9),
                 scale=maximum(.001, wink*(1 + .08*sin(9*(t - 2.1))*(1 - between(t, 2.2, 3.4)))))
    moon = place(disc(0, 0, 46, "F1E6CF"), disc(-6, -6, 38, "FBF4E2"), *[disc(x, y, q, "DCCDB2") for x, y, q in ((-14, -10, 9), (12, 8, 7), (-4, 18, 5), (18, -16, 5), (-24, 12, 4), (4, -24, 3.4))],
                 x=800 + 610*cos(.22*t - .75), y=450 + 330*sin(.22*t - .75), scale=1)
    craft = []
    for k in range(3):
        a = (.5 + .12*k)*t + 2.2*k + 1
        flame = 10 + 4*sin(30*t + k)
        craft.append(place(box(-34, -8, 22, 16, "4C7FD0"), box(12, -8, 22, 16, "4C7FD0"), *[line([(x, -8), (x, 8)], "BFD9FF", 1.4) for x in (-28, -21, 19, 26)], box(-10, -11, 20, 22, "E9EDF5", 4), box(-10, -11, 20, 7, "F0616D", 3),
                           line([(0, -11), (0, -20)], "E9EDF5", 2), disc(0, -22, 3.4, "FFD95A", opacity=.6 + .4*sin(8*t + k)), smooth([(-4, 11), (0, 11 + flame), (4, 11)], "FFB04D"),
                           x=(r + 150 + 34*k)*cos(a), y=(r + 60 + 24*k)*sin(a), angle=30*sin(a), scale=.62))
    world = place(*air, *ball, *waves, *lands, *lights, *dusk, *sky, scale=1, angle=-14)
    return [place(*space), place(*mist), place(*stars), moon, place(place(*trips), world, *craft, *crew, skin, face, x=800, y=540 + 100*(1 - out), scale=zoom)]


# --- The film. ---

SCENES = ((sea, 5.5, "2B2362"), (cloudland, 5.5, "F6B5C6"), (storm, 5, "0E1838"), (town, 6, "79C7EC"), (reef, 4.5, "C9F4EE"),
          (planet, 3.5, "0B0E2C"))


def build(only=None):
    scene = Scene(fps=60, frame_height=H, background=rgb("10133A"), key="raindrop")
    beats = []
    for picture, seconds, ink in SCENES:
        if only and picture.__name__ not in only:
            continue
        name, beat = picture.__name__, scene.beat(seconds, label=picture.__name__)
        # The scene's own clock, and whether it is on: both drop back to 0 when its time is over.
        clock = Tracker(key=f"{name}.clock")
        clock.follow("value", lambda t: (t, 1), during=beat, release=True)
        cut = place(box(-20, -20, W + 40, H + 40, ink), *picture(clock.read("value"), seconds), x=-W/2, y=-H/2, key=name)
        cut.visible = clock.read("value", 1) > .5
        scene.add(clock, cut)
        beats.append(beat)
    scene.timeline = scene.seq(*beats)
    return scene


if __name__ == "__main__":
    palladion.run(build())
