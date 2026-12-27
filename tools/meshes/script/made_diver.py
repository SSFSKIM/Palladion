"""A salvage diver of 1910 from the chest up in his copper helmet, by script alone: `thing()`, 1 high, his face towards -y."""
import numpy as np
from scipy.spatial import cKDTree

import palladion as P
from kit import (Piece, away, ball, bar, box, cast, clipped, common, curve, cut, disc, drawn, egg, facing_out, hairs, hexagon, join, material, merged, near, noise, normals,
                 ring, sheet, smooth, sweep)

MIDDLE = np.array([0, 0, .72])   # of the helmet's ball
SIGHT = .652                     # the height of the front window's middle
SIDE = np.array([np.sin(np.radians(74)), -np.cos(np.radians(74)), 0])   # where the right window looks
COPPER = dict(room=1.0, bright="#c98e70", brown="#5e3a29", green="#6f8f7e")
BRASS = dict(room=1.0, bright="#b3976b", brown="#56442c", green="#6a8576")


# ---- the copper --------------------------------------------------------------------------------------------------------

def girth(z):
    """The helmet's radius at a height: a ball above, and below it drawn in to the neck."""
    z = np.asarray(z, float)
    low = np.interp(z, [.36, .40, .43, .47, .52, .58, .64, .69, .72], [.215, .217, .2225, .2325, .2445, .2555, .2615, .2636, .264])
    return np.where(z > .72, np.sqrt(np.maximum(.264**2 - (z - .72)**2, 0)), low)


def helm(p):
    """How far outside the helmet a place lies."""
    r, z = np.hypot(p[..., 0], p[..., 1]), p[..., 2]
    return np.where(z > .72, np.hypot(r, z - .72) - .264, (r - girth(z)) * .97)


def on_helm(x, z, front=True):
    """The place on it with this x and height, and the way it faces."""
    y = np.sqrt(max(float(girth(z))**2 - x * x, 0)) * (-1 if front else 1)
    v = np.array([x, y, z])
    e = np.eye(3) * 1e-3
    n = np.array([float(helm(v + e[k]) - helm(v - e[k])) for k in range(3)])
    return v, n / np.linalg.norm(n)


@P.cached
def shell(inner=0.0):
    a = np.linspace(0, 2 * np.pi, 720, endpoint=False)
    z = np.concatenate([np.linspace(.385, .72, 170)[:-1], .72 + .264 * np.sin(np.linspace(0, np.pi / 2 - .004, 210))])
    r = girth(z) - inner
    p = np.stack([np.sin(a)[:, None] * r, -np.cos(a)[:, None] * r, np.broadcast_to(z, (720, len(z)))], -1)
    p[..., 2] = np.where(z > .72, .72 + (z - .72) * (1 - inner / .264), z)
    q = facing_out(sheet(p, (True, False)))
    top = len(q.v)  # the crown's last hole
    ringed = np.arange(720) * len(z) + len(z) - 1
    q = Piece(np.concatenate([q.v, [[0, 0, .984 - inner]]]), np.concatenate([q.f, np.stack([np.full(720, top), ringed, np.roll(ringed, -1)], 1)]), np.concatenate([q.n, [[0, 0, 1.]]]), np.concatenate([q.uv, [[0, 0]]]))
    if not inner:  # the hammer's marks, and dents
        q.v = q.v + q.n * (.0016 * noise(q.v, .12, 5, 2) + .0006 * noise(q.v, .045, 8, 1))[:, None]
        q.n = normals(q.v, q.f)
    level = np.minimum(np.where(q.v[:, 1] < 0, np.hypot(q.v[:, 0], q.v[:, 2] - SIGHT) - .172, 1), 1)
    for s in (-1, 1):
        d = SIDE * [s, 1, 1]
        along = q.v @ d
        level = np.minimum(level, np.where(along > 0, np.sqrt(np.maximum((q.v[:, :2] ** 2).sum(1) - along**2 + (q.v[:, 2] - .674)**2, 0)) - .090, 1))
    return clipped(q, level)


def rim(a):
    """The breastplate's edge round the body, a from the front."""
    c = np.sqrt(np.cos(a)**2 + .006) - np.sqrt(.006) * np.sin(a)**2
    return np.stack([.345 * np.sin(a), -.300 * np.cos(a), .080 + .295 * (1 - c)], -1)


def plate(a, s, off=0.0):
    """The breastplate: s from the neck's seam (0) to its edge (1), `off` above it."""
    def at(a, s):
        a, s = np.broadcast_arrays(np.asarray(a, float), np.asarray(s, float))
        c = np.abs(np.cos(a))
        c = np.sqrt(c * c + .006) - np.sqrt(.006) * np.sin(a)**2
        way = np.stack([np.sin(a), -np.cos(a), 0 * a], -1)
        p0 = way * .212 + np.stack([0 * a, 0 * a, .305 + .068 * (1 - c)], -1)
        p3 = rim(a)
        p1 = p0 + way * (.050 + .01 * c)[..., None] + np.stack([0 * a, 0 * a, -.004 + .010 * (1 - c)], -1)
        p2 = p3 + np.stack([0 * a, 0 * a, .012 + .088 * c], -1) - way * (.045 * (1 - c) - .006 * c)[..., None]
        s = s[..., None]
        return (1 - s)**3 * p0 + 3 * s * (1 - s)**2 * p1 + 3 * s * s * (1 - s) * p2 + s**3 * p3
    p = at(a, s)
    if np.isscalar(off) and off == 0:
        return p
    h = 1e-3
    n = np.cross(at(np.asarray(a) + h, s) - at(np.asarray(a) - h, s), at(a, np.asarray(s) + h) - at(a, np.asarray(s) - h))
    n /= np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-12)
    n *= np.where((n * at(a, s) * [1, 1, 0]).sum(-1) + n[..., 2] < 0, -1, 1)[..., None]
    return p + n * np.asarray(off, float)[..., None], n


@P.cached
def breast():
    a = np.linspace(0, 2 * np.pi, 900, endpoint=False)[:, None]
    # the neck's collar runs down in a sweep to its seam, and the plate goes on from there
    t = np.linspace(0, 1, 40)[None]
    foot = plate(a, np.zeros((1, 1)))
    top = np.stack([.199 * np.sin(a), -.199 * np.cos(a), np.full_like(a, .40)], -1)
    bow = (np.stack([np.sin(a), -np.cos(a), 0 * a], -1)) * (-.006 * np.sin(np.pi * t))[..., None]
    neck = top * (1 - t[..., None]) + foot * t[..., None] + bow
    body = plate(a, np.linspace(.004, 1, 150)[None])
    p = np.concatenate([neck, body], 1)
    q = facing_out(sheet(p, (True, False)))
    s = np.broadcast_to(np.concatenate([np.linspace(-1, 0, 40), np.linspace(.004, 1, 150)]), (900, 190)).ravel()
    joint = np.exp(-(np.abs(s) / .035)**1.0) * .8
    q.v = q.v + q.n * (.0014 * np.exp(-(s / .012)**2) + (.0022 * noise(q.v, .11, 15, 2) + .0007 * noise(q.v, .045, 18, 1)) * (s > .02))[:, None]
    q.n = normals(q.v, q.f)
    q.uv[:, 0] = joint
    return q


# ---- small things of brass, each cast about its own z -------------------------------------------------------------------

def winged(tall=.030, wide=.028, seat=.017):
    """A washer, a stud and a wing nut on it."""
    def shape(p):
        d = join(disc(p, seat, 0, .0055, .0015), disc(p, .0085, .004, tall * .62, .002), .003)
        hub = common(ball(p, (0, 0, tall * .5), .0135), np.abs(p[..., 2] - tall * .52) - .0085, .002)
        for s in (-1, 1):
            wing = egg(p, (s * wide * .78, 0, tall * .80), (.0125, .0036, .0088))
            hub = join(hub, join(wing, bar(p, (s * .006, 0, tall * .5), (s * wide * .75, 0, tall * .78), .0046, .0036), .005), .005)
        d = join(d, hub, .002)
        stud = disc(p, .0056, tall * .4, tall * 1.02, .0012) + .00035 * np.sin(p[..., 2] * 2 * np.pi / .0022)
        return join(d, stud, .0008)
    return cast(shape, (-wide * 1.35, -.02, -.001), (wide * 1.35, .02, tall * 1.1), .00065, .005)


def screw(r=.0062, dome=.0034):
    def shape(p):
        d = common(egg(p, (0, 0, 0), (r, r, dome)), -p[..., 2] - .0005, .0005)
        return cut(d, box(p, (0, 0, dome), (r * 1.3, .0007, .0013), .0002))
    return cast(shape, (-r * 1.1, -r * 1.1, -.001), (r * 1.1, r * 1.1, dome * 1.1), .0004, .002)


def bolt(r=.010, tall=.012):
    def shape(p):
        d = join(disc(p, r * 1.75, 0, .003, .001), hexagon(p, r, .002, tall, .0015), .001)
        return join(d, disc(p, r * .55, tall * .8, tall * 1.45, .001), .0012)
    return cast(shape, (-r * 1.9,) * 2 + (-.001,), (r * 1.9,) * 2 + (tall * 1.6,), .0005, .004)


@P.cached
def valve():
    """The exhaust: a stepped drum with a lid, a hole in its middle and screws in it."""
    def shape(p):
        d = join(disc(p, .058, -.02, .006, .002), disc(p, .050, 0, .016, .002), .003)
        d = join(d, disc(p, .0465, .014, .042, .0025), .002)
        d = cut(d, ring(p, .0478, .06, .022, .0245, .0005), .0008)
        d = cut(d, disc(p, .0065, .034, .06, .001), .002)
        d = join(d, disc(p, .0035, .03, .0415, .001))
        for k in range(6):
            a = k * np.pi / 3 + .3
            q = away(p, (.033 * np.cos(a), .033 * np.sin(a), .042))
            d = cut(join(d, egg(q, (0, 0, 0), (.0042, .0042, .0022)), .0006), box(q, (0, 0, .002), (.006, .0005, .001), .0002))
        return d
    return cast(shape, (-.062, -.062, -.012), (.062, .062, .046), .0008, .006)


@P.cached
def cap():
    """A stopper with a six-sided head."""
    def shape(p):
        d = join(disc(p, .030, -.012, .005, .002), disc(p, .021, 0, .017, .0015), .004)
        d = join(d, disc(p, .0245, .013, .019, .0015), .001)
        return join(d, common(hexagon(p, .0205, .018, .042, .001), ball(p, (0, 0, .018), .0285), .002), .001)
    return cast(shape, (-.032, -.032, -.01), (.032, .032, .045), .0007, .005)


@P.cached
def tap():
    """A cock low on the helmet: flange with screws, barrel, a round grip and a lever."""
    def shape(p):
        d = join(disc(p, .040, -.02, .005, .002), disc(p, .024, 0, .038, .002), .006)
        d = cut(d, ring(p, .0225, .03, .026, .028, .0005), .0008)
        d = join(d, disc(p, .0155, .03, .056, .001) + .0004 * np.sin(p[..., 2] * 2 * np.pi / .0032), .001)
        d = join(d, join(disc(p, .024, .054, .066, .0035), egg(p, (0, 0, .066), (.020, .020, .008)), .003), .002)
        d = join(d, bar(p, (0, -.012, .048), (.006, -.046, .058), .0055, .0068), .003)
        for k in range(5):
            a = k * 2 * np.pi / 5 + .4
            d = join(d, egg(p, (.0325 * np.cos(a), .0325 * np.sin(a), .005), (.0042, .0042, .0026)), .0006)
        return d
    return cast(shape, (-.042, -.056, -.012), (.042, .042, .078), .0008, .006)


def lug():
    """A clamp over the strap: a plate, a swinging bolt and its flared nut that hangs over the edge (towards its -y)."""
    def shape(p):
        d = join(box(p, (0, .012, .002), (.017, .026, .0035), .003), disc(p, .0165, -.002, .0055, .0025, (0, .034)), .002)
        d = join(d, egg(p, (0, .036, .0055), (.0058, .0058, .0035)), .001)
        for s in (-1, 1):
            d = join(d, box(p, (s * .0135, -.006, .011), (.0035, .010, .011), .003), .003)
        d = join(d, bar(p, (-.024, -.006, .015), (.024, -.006, .015), .0045), .0008)
        d = join(d, bar(p, (0, .014, .016), (0, -.036, .012), .0062) + .0004 * np.sin(p[..., 1] * 2 * np.pi / .0028), .001)
        nut = common(np.linalg.norm(p[..., [0, 2]] - np.array([0, .012], np.float32), axis=-1) - (.0085 + .010 * smooth(-.036, -.060, p[..., 1])), np.abs(p[..., 1] + .046) - .016, .003)
        return join(d, nut, .002)
    return cast(shape, (-.031, -.066, -.004), (.031, .055, .034), .0008, .005)


# ---- the larger fittings -----------------------------------------------------------------------------------------------

def around(x, y, z):
    """Places as a window sees them: its own axis z towards us."""
    return np.stack([x, y, z], -1)


@P.cached
def front_window():
    """The seat follows the helmet; the door's ring stands on it, hung on a hinge at the right and held by a bolt at the left."""
    def shape(q):   # q: x right, y up, z out, about the window's middle
        p = around(q[..., 0], -q[..., 2], q[..., 1] + SIGHT)
        r = np.hypot(q[..., 0], q[..., 1])
        seat = common(helm(p) - .0065, np.maximum(r - .216, .175 - r), .003)
        d = join(seat, ring(q, .176, .194, .10, .236, .003), .004)
        door = join(ring(q, .168, .200, .238, .258, .004), ring(q, .163, .186, .250, .268, .003), .002)
        door = cut(door, np.hypot(r - .186, q[..., 2] - .2695) - .0035, .002)
        d = np.minimum(d, door)
        for s in (-1, 1):       # hinge
            d = join(d, box(q, (.214, .016 + s * .034, .232), (.030, .010, .013), .004), .004)
            d = join(d, disc(np.stack([q[..., 0] - .243, q[..., 2] - .226, q[..., 1] - .016 - s * .034], -1), .0135, -.0125, .0125, .003), .003)
        d = join(d, disc(np.stack([q[..., 0] - .243, q[..., 2] - .226, q[..., 1] - .016], -1), .0125, -.0205, .0205, .002), .0006)
        d = join(d, disc(np.stack([q[..., 0] - .243, q[..., 2] - .226, q[..., 1] - .016], -1), .0072, -.052, .052, .002), .0006)
        d = join(d, common(box(q, (.236, .016, .19), (.014, .040, .04), .004), helm(p) - .05, .003), .004)
        for s in (-1, 1):       # bolt
            d = join(d, box(q, (-.216, .008 + s * .030, .234), (.028, .0085, .012), .004), .004)
        d = join(d, common(box(q, (-.232, .008, .18), (.012, .036, .05), .004), helm(p) - .045, .003), .004)
        d = join(d, bar(q, (-.236, -.034, .236), (-.236, .050, .236), .0055), .001)
        d = join(d, bar(q, (-.198, .008, .240), (-.262, .004, .246), .0085) + .0003 * np.sin(q[..., 0] * 2 * np.pi / .003), .002)
        d = join(d, join(egg(q, (-.268, .004, .247), (.0145, .0135, .0135)), egg(q, (-.250, .004, .245), (.007, .012, .012)), .003), .001)
        return d
    window = cast(shape, (-.286, -.222, .10), (.262, .222, .275), .0016, .008)
    window.uv[:, 0] = np.maximum(window.uv[:, 0], 1.6 * smooth(.1745, .1735, np.hypot(*window.v[:, :2].T)) * smooth(.252, .247, window.v[:, 2]) + 1.6 * smooth(.180, .177, np.hypot(*window.v[:, :2].T)) * smooth(.245, .240, window.v[:, 2]))
    window = window.at((0, 0, SIGHT), (0, -1, 0))
    out = [window]
    for k in range(8):
        a = np.pi / 2 + (k + (0 if k else 0)) * np.pi / 4
        x, z = .2065 * np.cos(a), .2065 * np.sin(a) + SIGHT
        if abs(np.sin(a)) < .3:
            continue
        v, n = on_helm(x, z)
        out.append(screw(.0066).at(v + n * .0062, n, spin=k * 1.3))
    return merged(out)


@P.cached
def side_window(high=.674):
    """At the right: a ring with bars before the glass."""
    def shape(q):
        side = np.cross([0, 0, 1.], SIDE)
        p = q[..., :1] * side.astype(np.float32) + q[..., 1:2] * np.array([0, 0, 1], np.float32) + q[..., 2:] * SIDE.astype(np.float32) + np.array([0, 0, high], np.float32)
        r = np.hypot(q[..., 0], q[..., 1])
        d = common(helm(p) - .006, np.maximum(r - .118, .088 - r), .003)
        d = join(d, ring(q, .090, .1065, .18, .296, .003), .005)
        d = join(d, ring(q, .087, .110, .288, .306, .0045), .002)
        for x in (-.034, .034):  # bars, bowed out
            for a, b in ((0, 1), (1, 0)):
                reach = .0975
                bow = .300 + .032 * (1 - np.clip(q[..., b] / reach, -1, 1)**2)
                line = np.hypot(q[..., a] - x * (1 - .10 * (q[..., b] / reach)**2), (q[..., 2] - bow - (.0012 if a else -.0012)) * .84) - .0040
                d = join(d, np.maximum(line, np.abs(q[..., b]) - .1005 * np.sqrt(1 - .12)), .0025)
        return d
    q = cast(shape, (-.121, -.121, .17), (.121, .121, .342), .0011, .006)
    q.uv[:, 0] = np.maximum(q.uv[:, 0], 1.6 * smooth(.0925, .0912, np.hypot(*q.v[:, :2].T)) * smooth(.294, .289, q.v[:, 2]))
    return q.at((0, 0, high), SIDE)


@P.cached
def neck_rings():
    def shape(p):
        d = ring(p, .205, .247, .4165, .4385, .003)
        d = join(d, ring(p, .200, .236, .432, .446, .003), .003)
        d = np.minimum(d, ring(p, .205, .249, .388, .4085, .003))
        return np.minimum(d, ring(p, .205, .240, .404, .420, .002))
    out = [cast(shape, (-.252, -.252, .384), (.252, .252, .45), .0018, .008)]
    for k in range(12):
        a = k * np.pi / 6
        out.append(screw(.0052, .003).at((.240 * np.sin(a), -.240 * np.cos(a), .4385), (0, 0, 1), spin=k))
    catch = lambda p: join(join(box(p, (0, 0, .004), (.020, .022, .012), .004), bar(p, (0, -.030, .010), (0, .034, .010), .0068), .003),  # noqa: E731
                           join(bar(p, (.0, .020, .010), (.004, .030, .034), .0055), disc(np.stack([p[..., 0], p[..., 2] - .010, p[..., 1] + .036], -1), .0125, -.005, .007, .003), .002), .002)
    one = cast(catch, (-.024, -.046, -.01), (.024, .044, .044), .0008, .005)
    for a in np.radians([62, -62, 118, -118]):
        n = np.array([np.sin(a), -np.cos(a), 0])
        out.append(one.at(n * .246 + [0, 0, .414], n, spin=0 if a > 0 else 0))
    return merged(out)


@P.cached
def strap():
    """The brass band along the breastplate's edge, its corners rounded, with bolts, clamps and wing nuts."""
    a = np.linspace(0, 2 * np.pi, 1200, endpoint=False)[:, None]
    e, half, high = .0025, 1, .009
    s0, s1 = .865, .995
    wide = np.linalg.norm(plate(a, np.array([[s1]])) - plate(a, np.array([[s0]])), axis=-1)     # it stays as wide where the plate grows narrow
    s0 = 1 - (1 - s0) * np.minimum(.034 / wide, 2.4)
    corner = np.array([(0, 0), (0, .4), (0, .75), (.02, .92), (.06, 1), (.2, 1), (.4, 1), (.6, 1), (.8, 1), (.94, 1), (.98, .92), (1, .75), (1, .4), (1, 0)])
    s = s0 + (s1 - s0) * corner[None, :, 0]
    p, _ = plate(np.broadcast_to(a, s.shape), s, np.broadcast_to(corner[None, :, 1] * high, s.shape))
    uv = np.stack([np.broadcast_to(np.where(corner[:, 1] < .5, .8, .08), s.shape), np.broadcast_to(np.where((corner[:, 1] > .8) & ((corner[:, 0] < .1) | (corner[:, 0] > .9)), .9, 0), s.shape)], -1)
    band = facing_out(sheet(p, (True, False), uv))
    band.v = band.v + band.n * (.0007 * noise(band.v, .05, 31, 2))[:, None]
    out = [band]
    middle = .5 * (.865 + .995) - .02

    def put(piece, angle, s, up=(0, 0, 1), spin=0.0, off=high):
        v, n = plate(np.array(angle), np.array(s), np.array(off))
        out.append(piece.at(v, n, up, spin))
    wing, stud, clamp = winged(), bolt(), lug()
    for half in (0, 1):
        turn = lambda d: np.radians(d if not half else 180 - d)  # noqa: E731,B023
        for side in (1, -1):
            put(stud, side * turn(70), .925)
            v, n = plate(np.array(side * turn(46)), np.array(.95), np.array(high))
            d = rim(side * turn(46)) - plate(np.array(side * turn(46)), np.array(.8))
            out.append(clamp.at(v, n, -d))
            w = side * turn(37 if not half else 35)
            v, n = plate(np.array(w), np.array(.44), np.array(.0005))
            out.append(winged(.044, .034, .024).at(v, n, spin=.25 * side))
    for side in (1, -1):
        put(winged(.036, .030), side * np.pi / 2, .93, up=(0, 1, 0), spin=.5)
        for d in (81, 99):  # where the front and the back half meet
            put(screw(.007), side * np.radians(d), .92)
    for back in (0, np.pi):
        def medal(p):
            d = join(disc(p, .0245, -.01, .010, .002), disc(p, .0205, 0, .0135, .002), .0015)
            d = cut(d, ring(p, .0165, .018, .0125, .02, .0003), .0008)
            return cut(d, ball(p, (0, 0, .0165), .0045), .001)
        put(cast(medal, (-.027, -.027, -.008), (.027, .027, .016), .0006, .004), back, .80, off=.002)
        hasp = lambda p: join(join(bar(p, (-.036, 0, .010), (.036, 0, .010), .0052), join(ball(p, (-.040, 0, .009), .0085), ball(p, (.040, 0, .009), .0085)), .003),  # noqa: E731
                              join(join(disc(p, .011, 0, .005, .002, (-.040, 0)), disc(p, .011, 0, .005, .002, (.040, 0))), box(p, (0, -.004, .003), (.016, .010, .004), .002)), .002)
        put(cast(hasp, (-.054, -.017, -.001), (.054, .014, .021), .0007, .005), back, .955)
    return merged(out)


@P.cached
def lamp():
    """The right lamp, along its own z."""
    def shape(p):
        d = disc(p, .041, -.075, .0, .004)
        d = join(d, egg(p, (0, 0, -.072), (.036, .036, .018)), .004)
        d = cut(d, disc(p, .0365, -.045, .05, .001))
        d = join(d, ring(p, .036, .0465, -.012, .004, .0035), .002)
        d = join(d, ring(p, .040, .0435, -.055, -.050, .001), .002)
        for x in (-.0135, .0135):
            for a in (0, 1):
                bow = .004 + .020 * (1 - np.clip(p[..., 1 - a] / .043, -1, 1)**2)
                d = join(d, np.maximum(np.hypot(p[..., a] - x, p[..., 2] - bow) - .0021, np.abs(p[..., 1 - a]) - .0425), .0015)
        d = join(d, disc(np.stack([p[..., 0], p[..., 2] + .035, p[..., 1] + .052], -1), .012, -.014, .012, .002), .004)
        return join(d, disc(np.stack([p[..., 0], p[..., 2] + .035, p[..., 1] + .052], -1), .0155, -.010, -.003, .002), .001)
    body = cast(shape, (-.05, -.068, -.095), (.05, .05, .03), .0009, .006)
    bowl = facing_out(sheet(dish(.0365, -.045, -.004), (True, False)))
    return body, Piece(bowl.v, bowl.f[:, ::-1], -bowl.n, bowl.uv), glass(.0375, .001, .006)


def dish(r, low, high, n=64):
    a = np.linspace(0, 2 * np.pi, n, endpoint=False)[:, None]
    t = np.linspace(0.02, 1, 20)[None]
    return np.stack([r * t * np.cos(a), r * t * np.sin(a), low + (high - low) * t**2.2 + 0 * a], -1)


def glass(r, z, bow, n=128):
    """A pane, a little bowed, dirt in its corner."""
    a = np.linspace(0, 2 * np.pi, n, endpoint=False)[:, None]
    t = np.linspace(.004, 1, 48)[None]
    uv = np.stack([np.broadcast_to(smooth(.72, 1, t), (n, 48)), np.zeros((n, 48))], -1)
    return facing_front(sheet(np.stack([r * t * np.cos(a), r * t * np.sin(a), z + bow * (1 - t**2) + 0 * a], -1), (True, False), uv))


def facing_front(p):
    return p if p.n[:, 2].mean() > 0 else Piece(p.v, p.f[:, ::-1], -p.n, p.uv)


@P.cached
def pipes():
    """Brass elbows and their unions, and the black hoses that go on from them."""
    brass, rubber = [], []
    bend = curve([(.178, .045, .885), (.206, .052, .922), (.238, .058, .945), (.262, .062, .928), (.274, .064, .895), (.281, .066, .84), (.283, .070, .77)], 70)
    brass.append(sweep(bend[:44], .0185, 28, uv=(.06, .1)))
    nut = lambda r, tall: cast(lambda p: join(hexagon(p, r, -tall / 2, tall / 2, .0015), disc(p, r * .92, -tall * .8, tall * .8, .0015), .001), (-r * 1.25, -r * 1.25, -tall), (r * 1.25, r * 1.25, tall), .0008, .005)  # noqa: E731
    collar = cast(lambda p: ring(p, .010, .0235, -.006, .006, .0025), (-.026, -.026, -.008), (.026, .026, .008), .0008, .005)
    way = np.gradient(bend, axis=0)
    brass += [collar.at(bend[k], way[k]) for k in (6, 13, 40)]
    brass += [nut(.0225, .018).at(bend[52], way[52]), collar.at(bend[59], way[59], size=.9), sweep(bend[44:62], .0165, 24, uv=(.1, .1))]
    brass.append(cast(lambda p: join(disc(p, .034, -.02, .006, .002), disc(p, .024, 0, .02, .002), .006), (-.036, -.036, -.01), (.036, .036, .022), .0008, .005).at(*on_helm_to((.178, .045, .885))))
    rubber.append(sweep(curve([bend[60], (.285, .085, .70), (.272, .150, .60), (.235, .215, .50), (.180, .262, .40), (.150, .285, .33)], 90), .0135, 20, uv=(0, 0)))
    brass.append(nut(.019, .022).at((.152, .283, .335), (-.3, .25, -.7)))
    # the air comes from behind
    air = curve([(-.09, .235, .66), (-.10, .285, .668), (-.112, .318, .640), (-.118, .325, .59)], 40)
    brass += [sweep(air, .024, 28, uv=(.06, .1)), nut(.030, .026).at(air[-1], (0, .05, -1)), collar.at(air[6], air[8] - air[4], size=1.25), collar.at(air[28], air[30] - air[26], size=1.25)]
    brass.append(cast(lambda p: join(disc(p, .046, -.02, .006, .002), disc(p, .032, 0, .02, .002), .006), (-.048, -.048, -.012), (.048, .048, .022), .0009, .005).at(*on_helm_to((-.09, .235, .66))))
    rubber.append(sweep(curve([air[-1], (-.122, .333, .52), (-.130, .345, .40), (-.128, .352, .27), (-.10, .356, .14), (-.07, .352, .0)], 120), .0225 + .0009 * np.sign(np.sin(np.arange(120) * 1.6)), 28))
    for s in (1, -1):  # the lamps' arms and wires
        arm = curve([(s * .318, .028, .512), (s * .312, .032, .492), (s * .288, .060, .484), (s * .250, .092, .492), (s * .214, .108, .500)], 50)
        brass += [sweep(arm, .0085, 18, uv=(.1, .1)), nut(.0125, .014).at(arm[3], arm[6] - arm[0]), collar.at(arm[-3], arm[-1] - arm[-6], size=.95)]
        rubber.append(sweep(curve([(s * .335, .070, .545), (s * .318, .110, .515), (s * .270, .150, .490), (s * .225, .165, .47), (s * .235, .185, .43), (s * .215, .235, .37), (s * .19, .262, .33)], 80), .0042, 10))
    # the rubber collar outside the band, and the gasket under the neck
    a = np.linspace(0, 2 * np.pi, 700, endpoint=False)
    out = np.stack([np.sin(a), -np.cos(a), 0 * a], -1)
    rubber.append(sweep(rim(a) + out * .010 + [0, 0, -.004], .0155 + .0006 * noise(rim(a), .06, 3, 2), 24, close=True))
    rubber.append(sweep(np.stack([.224 * np.sin(a), -.224 * np.cos(a), 0 * a + .379], -1), .0125, 20, close=True))
    return merged(brass), merged(rubber)


def on_helm_to(p):
    d = np.asarray(p, float) - MIDDLE
    d /= np.linalg.norm(d)
    if p[2] < .72:
        d = np.array([p[0], p[1], 0]) / np.hypot(p[0], p[1])
        return d * float(girth(p[2])) + [0, 0, p[2]], d
    return MIDDLE + d * .264, d


# ---- the cloth ---------------------------------------------------------------------------------------------------------

@P.cached
def suit():
    zs = [-.02, 0, .08, .106, .15, .21, .27, .324, .352, .375, .39]
    wide = [.405, .405, .41, .415, .425, .432, .418, .372, .33, .26, .20]
    thick = [.315, .315, .292, .275, .243, .196, .140, .096, .070, .045, .02]

    def shape(p):
        x, y, z = np.abs(p[..., 0]), p[..., 1], p[..., 2]
        w, d = np.interp(z, zs, wide).astype(np.float32), np.interp(z, zs, thick).astype(np.float32)
        k = ((x / w)**2.3 + (np.abs(y) / d)**2.3)**(1 / 2.3)
        body = np.maximum((k - 1) * np.minimum(w, d) * .9, z - .385)
        q = np.stack([x, y * .80, z], -1)
        arm = join(bar(q, (.385, 0, .195), (.428, -.004, .085), .096, .099), bar(q, (.428, -.004, .085), (.446, -.012, -.08), .099, .092), .02)
        return join(body, arm, .035)

    def folds(p, n):
        x, y, z = np.abs(p[:, 0]), p[:, 1], p[:, 2]
        rng = np.random.default_rng(41)
        crest = lambda d, w: np.exp(-(np.sqrt(d * d + 9e-6) - .003) / w)  # noqa: E731 - a crease: a sharp back, soft flanks
        h = .009 * noise(p, .13, 74, 3) + .0018 * noise(p, (.045, .045, .030), 75, 3)
        wander = .012 * noise(p, .09, 72, 3)
        for s in (-1, 1):
            for back in (0, 1):
                here = (p[:, 0] * s > 0) & ((y > 0) == back)
                # pulled from the armpit over the chest
                ax, az = .372, .118 - .02 * back
                r = np.hypot(x - ax, z - az)
                for way in np.linspace(-1.35, .62, 9) + rng.normal(0, .06, 9):
                    along, off = (ax - x) * np.cos(way) + (z - az) * np.sin(way), (z - az) * np.cos(way) - (ax - x) * np.sin(way)
                    long = rng.uniform(.10, .24)
                    h = h + here * rng.uniform(.006, .015) * crest(off + wander, .009 + .055 * np.maximum(along, 0)) * smooth(0, .05, along) * smooth(long, .35 * long, along) * smooth(.012, .05, r)
                # hung from the collar
                for at in np.linspace(.03, .27, 6) + rng.normal(0, .012, 6):
                    h = h + here * rng.uniform(.004, .010) * crest(x - at - rng.uniform(-.25, .25) * (z - .1) + wander, rng.uniform(.010, .020)) * smooth(.17, .04, z - .5 * x * x)
            # the sleeve, bunched in slanting rings
            round_ = np.arctan2(y, (x - .40) * 1.2 + .02)
            for k in range(13):
                mid, low, tilt = rng.uniform(-1.9, 1.9), .012 + .018 * k + rng.normal(0, .006), rng.uniform(-.055, .055)
                h = h + (p[:, 0] * s > 0) * rng.uniform(.006, .015) * crest(z - low - tilt * (round_ - mid) - .012 * (round_ - mid)**2 + wander, rng.uniform(.008, .016)) * np.exp(-((round_ - mid) / rng.uniform(.55, 1.1))**2) * smooth(.405, .44, x) * smooth(.29, .22, z)
        # the seams: the sleeve's, laid flat, and the front's
        hole = x - (.405 + .10 * (z - .2))
        h = h - .0045 * np.exp(-(hole / .0022)**2) + .0022 * smooth(-.0165, -.0145, hole) * smooth(.001, -.001, hole)
        pucker = np.sin((z + y * .8) * 2 * np.pi / .017 + 3 * noise(p, .05, 76, 1))
        h = h + .0011 * pucker * np.exp(-(hole / .016)**2)
        fly = smooth(-.030, -.028, p[:, 0]) * smooth(.010, .008, p[:, 0]) * (y < 0)
        h = h + .0026 * fly
        # it is held down under the plate
        c = np.arctan2(p[:, 0] / .345, -y / .30)
        over = z - rim(c)[:, 2]
        return h * smooth(.03, -.035, over) - .012 * smooth(-.034, -.012, over)
    q = cast(shape, (-.56, -.345, 0.0), (.56, .345, .40), .0034, .02, bump=folds)
    c = np.arctan2(q.v[:, 0] / .345, -q.v[:, 1] / .30)
    under = smooth(-.055, .0, q.v[:, 2] - rim(c)[:, 2])
    hollow = np.clip(-24 * bent(q), 0, 1)
    q.uv = np.stack([smooth(-.05, .05, np.abs(q.n[:, 0]) - np.abs(q.n[:, 1])), np.clip(.75 * under + .5 * hollow + .3 * smooth(.05, 0, q.v[:, 2]), 0, 1)], 1)
    return q


def bent(q, rounds=6):
    """How much a mesh bulges at each place, after some smoothing: below 0 it is hollow. In parts of the step between places."""
    e = np.concatenate([q.f[:, [0, 1]], q.f[:, [1, 2]], q.f[:, [2, 0]]])
    n = len(q.v)
    count = np.bincount(e[:, 0], minlength=n)[:, None]
    mean = lambda w: np.stack([np.bincount(e[:, 0], w[e[:, 1], k], n) for k in range(w.shape[1])], -1) / np.maximum(count, 1)  # noqa: E731
    w = ((q.v - mean(q.v)) * q.n).sum(1, keepdims=True) / .0034
    for _ in range(rounds):
        w = mean(w)
    return w[:, 0]


# ---- the man -----------------------------------------------------------------------------------------------------------

EYE = np.array([.0505, -.1335, .686])
FORWARD = np.array([0, -.022, -.004])   # he is made about the helmet's axis and stands a little before it


@P.cached
def man():
    def lids(p):
        """|x| is folded over, so one eye serves for both."""
        q = away(p, EYE)
        x, z = q[..., 0], q[..., 2]
        shell = np.linalg.norm(q, axis=-1)
        t = np.clip(x / .0235, -1.2, 1.2)
        top = .0061 * (1 - np.abs(t + .12)**2.2) + .0010 * t
        low = -.0066 * (1 - np.abs(t - .08)**2.4) + .0010 * t
        gap = np.maximum(np.maximum(z - top, low - z), np.abs(x) - .0235)
        d = np.maximum(np.abs(shell - .0224) - .0018, -gap * .8)
        return np.maximum(d, -np.maximum(gap, shell - .0216)), gap

    def shape(p):
        m = np.stack([np.abs(p[..., 0]), p[..., 1], p[..., 2]], -1)
        d = join(egg(p, (0, -.010, .725), (.110, .132, .125)), egg(p, (0, -.045, .610), (.094, .098, .150)), .05)
        d = join(d, egg(m, (.064, -.094, .636), (.034, .034, .026)), .045)          # cheekbones
        d = join(d, bar(m, (.018, -.143, .716), (.072, -.113, .720), .0135, .011), .020)   # brows
        d = cut(d, egg(m, (.0485, -.158, .688), (.030, .0185, .0170)), .020)             # the sockets
        d = join(d, egg(p, (0, -.118, .556), (.052, .040, .042)), .03)               # round the mouth
        d = join(d, egg(m, (.052, -.078, .540), (.034, .042, .055)), .04)
        d = join(d, egg(p, (.0, -.118, .497), (.044, .030, .028)), .040)             # chin
        nose = join(bar(p, (0, -.143, .698), (0, -.180, .634), .0098, .0145), egg(p, (0, -.187, .624), (.0175, .0165, .0150)), .012)
        nose = join(nose, egg(m, (.0195, -.163, .6185), (.0115, .0185, .0125)), .009)
        nose = join(nose, egg(p, (0, -.156, .630), (.020, .024, .034)), .015)
        d = join(d, nose, .014)
        d = cut(d, egg(m, (.0095, -.178, .6075), (.0058, .0095, .0065)), .004)
        d = cut(d, bar(m, (.031, -.160, .628), (.054, -.129, .572), .0014, .0030), .016)       # from the nose to the mouth
        lids_, gap = lids(m)
        d = join(d, lids_, .012)
        crease = join(bar(m, EYE + [-.018, -.0165, .0088], EYE + [.001, -.0222, .0128], .0004), bar(m, EYE + [.001, -.0222, .0128], EYE + [.022, -.0135, .0070], .0004))
        d = cut(d, crease, .006)
        d = np.maximum(d, -np.maximum(gap, np.linalg.norm(away(m, EYE), axis=-1) - .0216))
        d = join(d, egg(m, EYE + np.array([.002, -.0050, -.0200]), (.025, .0115, .0110)), .026)     # the lower lid goes over into the cheek
        d = join(d, egg(p, (0, -.1555, .5385), (.026, .0085, .0068)), .008)            # the lower lip
        d = join(d, egg(p, (0, -.1560, .5515), (.030, .0085, .0062)), .006)
        d = cut(d, bar(m, (0, -.168, .5452), (.034, -.150, .5432), .0012), .005)
        d = cut(d, egg(p, (0, -.158, .5215), (.024, .008, .007)), .012)
        return d

    def lined(p, n):
        """Lines of the brow, crow's feet, the rest of a life at sea."""
        x, z = p[:, 0], p[:, 2]
        m = np.abs(x)
        off_eye = smooth(.026, .036, np.linalg.norm(np.stack([m, p[:, 1], z], -1) - EYE, axis=1))
        k = .0026 * noise(p, .035, 91, 2) * smooth(.62, .66, z)
        bag = EYE[2] - .0265 + 9 * (m - .050)**2
        k -= .0006 * np.exp(-((z - bag) / .0018)**2) * smooth(.026, .036, m) * smooth(.082, .068, m)
        brow = smooth(.728, .738, z) * smooth(.80, .775, z) * smooth(.085, .05, np.abs(x))
        k -= .0014 * brow * np.exp(-((((z - .7 + .006 * np.cos(x * 40) + .004 * noise(p, .05, 92, 2)) / .0145) % 1 - .5) / .13)**2)
        for s in (-1, 1):
            k -= .0009 * np.exp(-((x - s * (.0085 + .15 * (z - .705)) - .001) / .0016)**2) * smooth(.690, .702, z) * smooth(.735, .718, z)
        m = np.abs(x) - (EYE[0] + .026)
        crow = smooth(.0, .012, m) * smooth(.05, .025, m)
        k -= .0011 * crow * np.exp(-((((np.arctan2(z - EYE[2] + .002, m + .03)) / .19) % 1 - .5) / .16)**2) * (np.abs(z - EYE[2]) < .025)
        return (k + .0006 * noise(p, .010, 93, 3)) * (.12 + .88 * off_eye)
    face = cast(shape, (-.118, -.21, .47), (.118, .02, .86), .0012, .008, bump=lined)
    v, m = face.v, np.stack([np.abs(face.v[:, 0]), face.v[:, 1], face.v[:, 2]], -1)
    spot = lambda c, r: np.exp(-(((m - c) / r)**2).sum(1))  # noqa: E731
    red = .20 + .62 * spot((0, -.185, .622), (.026, .04, .024)) + .42 * spot((.062, -.13, .628), (.036, .05, .028)) + .38 * spot((0, -.16, .543), (.032, .02, .009))
    red += .5 * spot(EYE + [0, -.02, -.010], (.026, .03, .009)) + .25 * spot(EYE + [0, -.02, .012], (.028, .03, .010))
    dark = .30 * smooth(.575, .54, v[:, 2]) * (1 - spot((0, -.16, .543), (.034, .03, .010))) + .55 * face.uv[:, 0] + .22 * spot(EYE + [-.006, -.02, -.020], (.024, .03, .008)) + .35 * smooth(-.105, -.03, v[:, 1])
    e = m - EYE     # the lids' rims, dark with lashes
    t = np.clip(e[:, 0] / .0235, -1.1, 1.1)
    rim_ = np.abs(e[:, 2] - .0061 * (1 - np.abs(t + .12)**2.2) - .0010 * t)
    dark += .85 * np.exp(-(rim_ / .0011)**2) * (np.abs(t) < 1) * (e[:, 1] < -.012)
    face.uv = np.stack([np.clip(red, 0, 1), np.clip(dark, 0, 1)], 1)

    rng = np.random.default_rng(12)

    def grown(places, way, long, radius, shade, stray=.25, droop=0.0, n=None):
        """Hairs that start on the skin nearest to `places` and lie along `way`."""
        _, k = near_tree.query(places)
        root, out = face.v[k], face.n[k]
        way = way / np.linalg.norm(way, axis=1, keepdims=True)
        way = way - out * (way * out).sum(1, keepdims=True) * .85 + rng.normal(0, stray, way.shape) * .5
        way /= np.linalg.norm(way, axis=1, keepdims=True)
        t = np.linspace(0, 1, 7)[None, :, None]
        lift = np.sin(t * np.pi * .62)
        go = way[:, None] * t * long[:, None, None] + out[:, None] * lift * (.24 * long[:, None, None]) + np.array([0, 0, -1.]) * t**2 * droop * long[:, None, None]
        return hairs(root - out * .0006, go, radius, shade, sides=4)
    near_tree = cKDTree(face.v)
    n = 8000    # the moustache: parted under the nose, combed out and down
    x = rng.uniform(-1, 1, n)
    x = np.sign(x) * np.abs(x)**.9 * .050
    at = np.stack([x, np.full(n, -.17) + .5 * np.abs(x), .5760 + rng.uniform(-.013, .015, n) - 3.2 * np.maximum(np.abs(x) - .018, 0)**1.35 * 1.2 - .0], -1)
    way = np.stack([np.sign(x) * (.25 + 26 * np.abs(x)), -.28 + 0 * x, -1.05 + 7 * np.abs(x)], -1)
    beard = grown(at, way, rng.uniform(.017, .029, n) * (1 - .25 * (np.abs(x) < .008)), .00036, np.clip(rng.normal(.55, .22, n) + 3 * (np.abs(x) - .02), 0, 1), .22, .30)
    more = [beard]
    n = 900
    for s in (-1, 1):   # brows
        t = rng.uniform(0, 1, n)
        at = np.stack([s * (.018 + .062 * t), -.16 + .05 * t, .7135 + .011 * np.sin(t * 2.2) - .010 * t + rng.normal(0, .0032, n) * (1.1 - .6 * t)], -1)
        more.append(grown(at, np.stack([s * (.5 + t), -.1 + 0 * t, .75 - 1.1 * t], -1), rng.uniform(.006, .012, n), .00022, np.clip(rng.normal(.50, .22, n), 0, 1), .32, .1))
    n = 7000            # stubble
    at = np.stack([rng.uniform(-.10, .10, n), np.full(n, -.11), rng.uniform(.470, .615, n)], -1)
    at = at[~((np.abs(at[:, 0]) < .036) & (np.abs(at[:, 2] - .545) < .010)) & (at[:, 2] < .53 + 1.0 * np.abs(at[:, 0]))]
    more.append(grown(at, np.stack([0 * at[:, 0], 0 * at[:, 0] - .3, -1 + 0 * at[:, 0]], -1), rng.uniform(.0015, .0035, len(at)), .00020, np.clip(rng.normal(.5, .25, len(at)), 0, 1), .4))
    n = 15000           # what shows of his hair, from under a cap of wool
    a = (.95 + 1.95 * rng.uniform(0, 1, n)**.8 + rng.normal(0, .07, n)) * rng.choice([-1, 1], n)
    at = np.stack([.112 * np.sin(a), -.030 - .125 * np.cos(a), rng.uniform(.62, .80, n)], -1)
    more.append(grown(at, np.stack([.2 * np.sin(a), .55 + 0 * a, -1 + 0 * a], -1), rng.uniform(.020, .045, n), .00032, np.clip(rng.normal(.30, .20, n), 0, 1), .32, .3))
    # his cap
    t = np.linspace(0, 2 * np.pi, 360, endpoint=False)[:, None]
    u = np.linspace(0, 1, 90)[None]
    low = .775 - .035 * np.sin(t / 2)**2
    e = u * np.pi / 2
    r = np.cos(e)**.8
    cap_ = np.stack([.117 * r * np.sin(t), -.012 - .139 * r * np.cos(t), low + (.872 - low) * np.sin(e)], -1)
    wool = facing_out(sheet(cap_, (True, False)))
    wool.v = wool.v + wool.n * (.0014 * np.sin(np.broadcast_to(t * 110, (360, 90)).ravel()) + .003 * noise(wool.v, .05, 44, 3) + .004 * (np.broadcast_to(u, (360, 90)).ravel() < .22))[:, None]
    wool.n = normals(wool.v, wool.f)
    return face, merged(more), wool


# ---- all of him --------------------------------------------------------------------------------------------------------

def thing():
    window, side = front_window(), side_window()
    sides = side + side.mirrored()
    brass_pipes, rubber = pipes()
    taps = []
    for s in (1, -1):
        v, n = on_helm(s * .207, .507)
        taps.append(tap().at(v, n + np.array([s * .12, -.10, -.12]), spin=.45 if s > 0 else -.45))
    v, n = on_helm(.206, .853)
    ex = valve().at(v - n * .002, n + np.array([.1, 0, 0]), spin=.4)
    v, n = on_helm(.158, .930)
    stopper = cap().at(v, n)
    body, bowl, pane = lamp()
    facing = np.array([.30, -1, -.04])
    where = np.array([.322, .000, .567])
    on = lambda q: q.at(where, facing)  # noqa: E731
    lamps = on(body) + on(body).mirrored()
    rings, band = neck_rings(), strap()
    fittings = merged([window, sides, *taps, ex, stopper, rings, brass_pipes, lamps])

    dome, chest = shell(), breast()
    green = near(dome, [window, sides, *taps, ex, stopper, brass_pipes], .014)
    seam = np.exp(-np.abs(dome.v[:, 0] + .003 * noise(dome.v, .05, 61, 2)) / .006) * smooth(.80, .88, dome.v[:, 2] + .06 * noise(dome.v, .07, 62, 2)) * .85
    dome.uv = np.stack([np.clip(np.maximum(.95 * green**1.3, seam) + .9 * smooth(.475, .440, dome.v[:, 2])**2, 0, 1), .8 * smooth(.52, .44, dome.v[:, 2]) + .4 * green], 1)
    green = near(chest, [band], .014)
    chest.uv = np.stack([np.clip(np.maximum(chest.uv[:, 0], .95 * green**1.3), 0, 1), np.clip(.5 * green - .25, -1, 1)], 1)
    copper, brass = material("Copper", **COPPER), material("Brass", **BRASS)
    black = material("Plain", color="#141416", dust="#4a4742", rough=.50, metal=0, room=.8)
    lining = material("Plain", color="#1a1613", dust="#2b231c", rough=.8, metal=0, room=0)
    inner = shell(.014)
    inner = Piece(inner.v, inner.f[:, ::-1], -inner.n, inner.uv)
    face, hair, wool = (Piece(q.v + FORWARD, q.f, q.n, q.uv) for q in man())
    balls = [P.Sphere(radius=.0214, material=material("Eye", middle=(0, 0, 0), gaze=(.14, -1, .01), radius=1, white="#c2b6a8", iris="#66797c")).move_to(tuple(EYE * [s, 1, 1] + FORWARD)) for s in (-1, 1)]
    eyeglass = material("Glass", room=.55, dirt=.20, body=.04)
    panes = [glass(.170, .252, .004, 256).at((0, 0, SIGHT), (0, -1, 0))]
    small = glass(.094, .290, .003).at((0, 0, .674), SIDE)
    panes += [small, small.mirrored(), on(pane), on(pane).mirrored()]
    bowls = on(bowl) + on(bowl).mirrored()
    scarf = sweep(curve([(.115 * np.sin(a), -.03 - .115 * np.cos(a), .470 + .012 * np.sin(3 * a)) for a in np.linspace(0, 2 * np.pi, 12, endpoint=False)], 200, close=True), .040, 24, close=True)
    scarf.v = scarf.v + scarf.n * (.008 * noise(scarf.v, .05, 77, 3))[:, None]
    scarf.n = normals(scarf.v, scarf.f)
    print("triangles", sum(len(q.f) for q in (dome, chest, fittings, band, rubber, inner, face, hair, wool, scarf, *panes, bowls)))
    return P.Group(
        drawn(dome, copper), drawn(chest, copper), drawn(fittings, brass), drawn(band, brass), drawn(rubber, black), drawn(inner, lining),
        drawn(suit(), material("Canvas", cloth="#ab8e66", dirt="#5f4a32", thread="#cdb68c", weave=.0026)),
        drawn(face, material("Skin", skin="#d2a88d", red="#ad6350", shade="#54392d", through=.03, wet=.22)), drawn(hair, material("Hair", dark="#2a1d13", light="#b08a5a")),
        drawn(wool, material("Plain", color="#5a2320", dust="#7a3a30", rough=.95, metal=0, room=0)), drawn(scarf, material("Plain", color="#2c2a2a", dust="#45403a", rough=.95, metal=0, room=0)), *balls,
        drawn(bowls, material("Plain", color="#cfd2d0", dust="#8f8c80", rough=.22, metal=.9, room=1.0)),
        *(drawn(q, eyeglass, casts_shadows=False) for q in panes))
