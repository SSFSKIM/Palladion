"""Disc-method cue 7: geometry-derived visibility challenge, not the delivered shot.

Work in pivot coordinates. A diagnostic unit-red plane, black static layers,
opaque black backing isolate order and coverage from lighting and styling.
"""
from collections import Counter
from math import acos, atan2, cos, pi, radians, sin, sqrt, tau, ulp

from shot import encode

TURN, N = .55, 96
STEP = TURN/N
LANES = ((.375, .125), (.875, .375), (.125, .625), (.625, .875))
PHI, THETA = radians(68), radians(-56)
BACK = (sin(PHI)*cos(THETA), sin(PHI)*sin(THETA), cos(PHI))
RIGHT = (-sin(THETA), cos(THETA), 0.)
UP = (-cos(PHI)*cos(THETA), -cos(PHI)*sin(THETA), sin(PHI))
EYE = (20*BACK[0]+.25, 20*BACK[1], 20*BACK[2])
SOLID, COIN, PLANE = 1, 2, 3  # local draw order; larger id wins a depth tie
OPACITY = (0., .22, .75, .28)


def ray(x, y):
    return tuple(-20*n+(x-960)*r/135+(540-y)*u/135 for n, r, u in zip(BACK, RIGHT, UP))


def sub(a, b):
    return (a[0]-b[0], a[1]-b[1], a[2]-b[2])


def dot(a, b):
    return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]


def cross(a, b):
    return (a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0])


def point(d, t):
    return tuple(e+t*v for e, v in zip(EYE, d))


def triangle(d, a, b, c):
    # Independent point query for the moving plane; shared static geometry.
    e, f = sub(b, a), sub(c, a)
    q = cross(d, f)
    det = dot(e, q)
    if abs(det) < 1e-12:
        return None
    r = sub(EYE, a)
    u = dot(r, q)/det
    if not 0 <= u <= 1:
        return None
    s = cross(r, e)
    v = dot(d, s)/det
    if v < 0 or u+v > 1:
        return None
    t = dot(f, s)/det
    return t if t > 0 else None


def mesh():
    # Same faceted ring counts as s02_lit. A frustum's sides are planar.
    def ring(x, r, n, sign=1):
        return [(x, r*sin(i*tau/n), sign*r*cos(i*tau/n)) for i in range(n)]

    def join(k, a, b):
        for i in range(len(a)):
            yield k, (a[i-1], b[i-1], a[i])
            yield k, (a[i], b[i-1], b[i])

    prev = ring(-2, 0, 26)
    for i in range(1, 19):
        u = 2*i/18
        cur = ring(u*u-2, u, 26)
        yield from join(SOLID, prev, cur)
        prev = cur
    left, right = (ring(x, sqrt(2), 20, -1) for x in (-.21, .21))
    yield from join(COIN, left, right)
    for face in (left, right):
        for i in range(20):
            yield COIN, ((face[i][0], 0., 0.), face[i-1], face[i])


def fixed(d, triangles):
    hits = sorted((t, k) for k, abc in triangles if (t := triangle(d, *abc)) is not None)
    return [(t, k) for i, (t, k) in enumerate(hits)
            if not i or k != hits[i-1][1] or abs(t-hits[i-1][0]) > 1e-11]


def corners(angle):
    c, s = cos(angle), sin(angle)
    return [(.5*u*c-v*s, .5*u*s+v*c, 1.15*u) for u, v in ((-2,-2), (-2,2), (2,2), (2,-2))]


def sample(d, angle):
    a, b, c, e = corners(angle)
    return triangle(d, a, b, c) or triangle(d, c, e, a)


def signed(p, angle):
    return 1.15*(cos(angle)*p[0]+sin(angle)*p[1])-.5*p[2]


def intersect(d, angle):
    slope = signed(d, angle)
    if abs(slope) < 1e-13:
        return None
    t = -signed(EYE, angle)/slope
    x, y, z = point(d, t)
    if t > 0 and abs(z) <= 2.3 and abs(y*cos(angle)-x*sin(angle)) <= 2:
        return t
    return None


def state(hits, moving):
    # Front-to-back: plane coefficient and opening frontmost nonzero ID.
    layers = hits if moving is None else hits+[(moving, PLANE)]
    front = 0
    trans = 1.
    for t, k in sorted(layers, key=lambda h: (h[0], -h[1])):
        front = front or k
        if k == PLANE:
            return trans*OPACITY[k], front
        trans *= 1-OPACITY[k]
    return 0., front


def roots(fn):
    # Each boundary is a cos + b sin + c. Opposite angles isolate c.
    p, n = fn(0.), fn(pi)
    c, a = (p+n)/2, (p-n)/2
    b = fn(pi/2)-c
    r = sqrt(a*a+b*b)
    # Coefficient reconstruction can put a double root just outside the
    # unit circle. A conservative extra cut carries no visibility by itself.
    if r == 0 or abs(c) > r + 16*ulp(max(r, abs(c))):
        return []
    offset = acos(min(1., max(-1., -c/r)))
    return sorted({t for delta in (-offset, offset)
                   if 0 < (t := (atan2(b, a)+delta) % tau) < TURN})


def boundaries(d, hits):
    # A rotating edge A,B projects across the ray when det(d,A−eye,B−eye)
    # vanishes. Its quadratic terms cancel: A×B rotates with the patch.
    cuts = set(roots(lambda t: signed(EYE, t)) + roots(lambda t: signed(d, t)))
    for i in range(4):
        def edge(t):
            v = corners(t)
            return dot(d, cross(sub(v[i-1], EYE), sub(v[i], EYE)))
        cuts.update(roots(edge))
    order = set()
    for depth, _ in hits:
        p = point(d, depth)
        order.update(roots(lambda t: signed(p, t)))
    return cuts, order


def expose(d, hits, lo, hi, cuts):
    times = sorted([lo, hi] + [t for t in cuts if min(lo, hi) < t < max(lo, hi)],
                   reverse=lo > hi)
    values = [state(hits, intersect(d, (a+b)/2))[0] for a, b in zip(times, times[1:])]
    energy = sum((b-a)*v for a, b, v in zip(times, times[1:], values))/(hi-lo)
    variation = sum(abs(a-b) for a, b in zip(values, values[1:]))
    return energy, variation, len(values)


def direct(d, hits, lo, hi, n):
    return sum(state(hits, sample(d, lo+(hi-lo)*(i+.5)/n))[0] for i in range(n))/n


def check_special():
    # The plane is later at a tie, and must not claim an earlier, nearer layer.
    assert state([(1., COIN)], 1.) == (.28, PLANE)
    assert state([(1., COIN)], 1.+1e-9) == (.25*.28, COIN)
    assert state([(1., COIN)], 1.-1e-9) == (.28, PLANE)
    # A grazing touch (double root) bounds no finite exposure.
    touch = roots(lambda t: cos(t-.25)-1)
    assert touch and all(abs(t-.25) < 1e-7 for t in touch)
    assert not roots(lambda t: cos(t-.25)-1.000001)
    edge, = roots(lambda t: signed(EYE, t))
    assert abs(signed(EYE, edge)) < 1e-11
    return edge


def code(signal):
    light = signal/4
    return 255*encode(light*(1+light/16)/(1+light))


def main():
    print("edge-on angle", check_special())
    triangles = list(mesh())
    counts, errors, picks = Counter(), Counter(), Counter()
    worst = {}
    for y in range(393, 674, 35):
        for x in range(792, 1073, 35):
            lanes = []
            for dx, dy in LANES:
                d = ray(x+dx, y+dy)
                hits = fixed(d, triangles)
                span, order = boundaries(d, hits)
                counts["static triangles"] += len(triangles)
                counts["root functions"] += 6+len(hits)
                counts["roots"] += len(span|order)
                lanes.append((d, hits, span, order))

            for f in range(N):
                lo, hi = f*STEP, (f+1)*STEP
                signal = Counter()
                counts["pixel windows"] += 1
                for k, (d, hits, span, order) in enumerate(lanes):
                    exact, variation, cost = expose(d, hits, lo, hi, span|order)
                    rev = expose(d, hits, hi, lo, span|order)[0]
                    assert abs(exact-rev) < 1e-12
                    signal["exact"] += exact
                    counts["interval evaluations"] += cost
                    counts["changing lanes"] += variation > 0
                    signal["omit order roots"] += expose(d, hits, lo, hi, span)[0]
                    for n in (1, 8):
                        value = direct(d, hits, lo, hi, n)
                        assert abs(value-exact) <= variation/(2*n)+1e-9, (x,y,f,k,n,exact,value)
                        signal[f"U{n}"] += value
                    if variation > 0:
                        dense = direct(d, hits, lo, hi, 512)
                        assert abs(dense-exact) <= variation/1024+1e-9
                        errors["dense lane coefficient"] = max(errors["dense lane coefficient"],
                                                               abs(dense-exact))
                    if k == 0:
                        ids = []
                        for opening in (lo, hi):
                            pick = state(hits, intersect(d, opening))[1]
                            assert pick == state(hits, sample(d, opening))[1]
                            ids.append(pick)
                        picks["checked"] += 2
                        picks["reverse changes opening"] += ids[0] != ids[1]
                        mid = state(hits, sample(d, (lo+hi)/2))[1]
                        picks["forward midpoint wrong"] += ids[0] != mid
                for mode in ("U1", "U8", "omit order roots"):
                    err = abs(code(signal[mode])-code(signal["exact"]))
                    counts[mode+" >1 code"] += err > 1
                    if err > errors[mode]:
                        errors[mode] = err
                        worst[mode] = (x, y, f, code(signal[mode]), code(signal["exact"]))
    print("counts", dict(counts))
    print("peak error", dict(errors))
    print("worst x,y,angular bin,approx,exact", worst)
    print("opening sample 0", dict(picks))
    assert counts["changing lanes"] and picks["reverse changes opening"]


if __name__ == "__main__":
    main()
