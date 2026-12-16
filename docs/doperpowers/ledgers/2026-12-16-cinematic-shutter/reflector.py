"""2D transfer: paraboloid slope field, directional specular, swept disk visibility."""
from dataclasses import dataclass
from math import atan, cos, log, pi, sin, sqrt
from typing import NamedTuple

from shot import finish, pool

W, H, FRAMES = 12, 8, 6
K = .065
LX, LY, VX, VY = .89, 1.21, 1.45, .75
# Centre at u=0, velocity, radius. Fixed depths; pane in front of everything.
PANE = (11.1, 1.9, -1.15, .58, 1.87)
DISK = (5.3, -.22, -.36, 1.12, .83)
SHADOW = (10.1, 7.6, -.41, -.74, .68)
BEAM = (-1.79, 2.81, 2.32, .23, .27)
GAIN = 12.
LANES = ((.375, .125), (.875, .375), (.125, .625), (.625, .875))
S1 = (11,109,61,125,85,41,31,67,48,79,99,21,9,117,91,33,
      45,63,1,101,119,73,27,87,112,55,43,23,107,71,83,13,
      47,123,103,5,29,89,69,53,16,105,75,35,57,127,93,3,
      15,77,37,115,51,95,25,111,80,59,65,7,121,19,97,39)


def screen(x, y):
    # Static black diagonal. Same state throughout, so there is one class.
    def ink(p, q):
        return abs((y+q) - .53*(x+p) - .92) < .16
    count = sum(ink(s/128, (2*i+(0 if i in (8,24,40,56) else 1))/128)
                for i, s in enumerate(S1))
    return count/64, tuple(ink(*p) for p in LANES)


def direct(x, y, u, a):
    """Independent vector shading: metal, F0=.75, view=(0,0,1)."""
    dx, dy = K*(x-W/2), K*(y-H/2)
    nv = 1/sqrt(1+dx*dx+dy*dy)
    tx, ty = K*(LX+VX*u-W/2), K*(LY+VY*u-H/2)
    z = 2/(1+tx*tx+ty*ty)
    l, m, n = tx*z, ty*z, z-1
    nl = nv*(dx*l+dy*m+n)
    if nl <= 0:
        return 0.
    inv = 1/sqrt(l*l+m*m+(1+n)**2)
    nh = nv*(dx*l+dy*m+1+n)*inv
    vh = (1+n)*inv
    f = .75 + .25*(1-vh)**5
    d = a*a/(pi*(1+(a*a-1)*nh*nh)**2)
    v = .5/(nl*sqrt(nv*nv*(1-a*a)+a*a) + nv*sqrt(nl*nl*(1-a*a)+a*a))
    return (.25*a)*f*d*v*nl


def point(x, y, u, a, beam, work):
    def sq(body):
        cx, cy, vx, vy, r = body
        return ((x-cx-u*vx)**2 + (y-cy-u*vy)**2)/(r*r)
    opaque = sq(DISK) < 1
    g = 0.
    work.spans += 1
    if not opaque and sq(SHADOW) >= 1:
        work.shade += 1
        g = direct(x, y, u, a)
        if beam:
            g *= 1+GAIN*max(0., 1-sq(BEAM))
    base = .012 if opaque else .055
    if sq(PANE) < 1:
        base, g = .114+.4*base, .4*g
    return base+g, g


@dataclass
class Count:
    roots: int = 0
    cuts: int = 0
    sort: int = 0
    spans: int = 0
    projects: int = 0
    measures: int = 0
    shade: int = 0


# Eight-point Gauss-Legendre on independently partitioned time panels.
GL = tuple((s*z, w) for z, w in ((.1834346424956498, .362683783378362),
                                  (.525532409916329, .3137066458778873),
                                  (.7966664774136267, .2223810344533745),
                                  (.9602898564975363, .1012285362903763)) for s in (-1,1))


def sample(x, y, start, a, beam, work, n, reference):
    if reference:
        # Perpendicular distance to the line and half-chord duration, not
        # candidate quadratic roots. Uniform panel boundaries limit peak width.
        knots = [start+i/n for i in range(n+1)]
        for cx, cy, vx, vy, r in ((PANE, DISK, SHADOW, BEAM) if beam else (PANE, DISK, SHADOW)):
            speed = sqrt(vx*vx+vy*vy)
            dist = ((x-cx)*vy-(y-cy)*vx)/speed
            if abs(dist) < r:
                mid = ((x-cx)*vx+(y-cy)*vy)/(speed*speed)
                half = sqrt(r*r-dist*dist)/speed
                knots.extend(t for t in (mid-half, mid+half) if start < t < start+1)
        knots.sort()
        steps = ((.5*(l+h+z*(h-l)), .5*w*(h-l)) for l, h in zip(knots, knots[1:]) for z, w in GL)
    else:
        steps = ((start+(i+.5)/n, 1/n) for i in range(n))
    light = energy = 0.
    for u, weight in steps:
        v, g = point(x, y, u, a, beam, work)
        light += v*weight
        energy += g*weight
    return light, energy

def events(x, y, start, body):
    cx, cy, vx, vy, r = body
    dx, dy = cx+start*vx-x, cy+start*vy-y
    a, b, c = vx*vx+vy*vy, dx*vx+dy*vy, dx*dx+dy*dy-r*r
    d = b*b-a*c
    if d <= 0:
        return []
    s = sqrt(d)
    return [start+v/a for v in (-b-s, -b+s) if 0 < v < a]


class Lobe(NamedTuple):
    nx: float
    ny: float
    nv: float
    alpha: float
    peak: float
    width: float
    scale: float


def project(x, y, a):
    # Q = |H|² − (1−a²)(N·H)² = A(u−peak)² + C. H is unnormalised.
    nx, ny = K*(x-W/2), K*(y-H/2)
    nv = 1/sqrt(1+nx*nx+ny*ny)
    h, k = K*(LX-W/2), K*(LY-H/2)
    vx, vy = K*VX, K*VY
    factor = (1-a*a)*nv*nv
    dot = nx*vx+ny*vy
    aa = vx*vx+vy*vy-factor*dot*dot
    peak = (factor*(1+nx*h+ny*k)*dot - h*vx-k*vy)/aa
    p, q = h+vx*peak, k+vy*peak
    # Equivalent |N × H|² + a²(N·H)², stable at mirror alignment.
    c = nv*nv*((nx-p)**2 + (ny-q)**2 + (nx*q-ny*p)**2 + a*a*(1+nx*p+ny*q)**2)
    width = sqrt(c/aa)
    return Lobe(nx, ny, nv, a, peak, width, (.25*a)*a*a*width/(pi*c*c))


def moments(lo, hi, peak, width):
    # Under z=atan((u−peak)/width), du/Q² is proportional to cos² z dz.
    a, b = atan((lo-peak)/width), atan((hi-peak)/width)
    diff = sin(b-a)
    m = .5*((b-a)+cos(b+a)*diff)
    t = .5*sin(b+a)*diff/m
    var = width*width*((b-a-m)/m-t*t)
    return m, min(hi, max(lo, peak+width*t)), max(0., var)


def pair(lo, hi, u, var):
    # Match moments 0,1,2 without leaving the interval. For offsets -a,b,
    # choose weights b/(a+b), a/(a+b); the variance is ab.
    var = min(var, (u-lo)*(hi-u))
    if var <= 0:
        return ((u, 1.),)
    a = min(u-lo, sqrt(var))
    b = min(hi-u, var/a)
    a = var/b
    return ((max(lo, u-a), b/(a+b)), (min(hi, u+b), a/(a+b)))


def gauss(lo, hi, peak, width, mass, u, var):
    # The third central moment divided by variance fixes b−a. Fall back to
    # the quadratic rule if subtracting large, close moments loses support.
    if var <= 0:
        return ((u, 1.),)
    p, q = (lo-peak)/width, (hi-peak)/width
    l, h = 1+p*p, 1+q*q
    raw3 = .5*(log(h/l)+1/h-1/l)/mass
    delta = u-peak
    d = (width**3*raw3-delta**3)/var - 3*delta
    a = 2*var/(sqrt(d*d+4*var)+d) if d > 0 else (sqrt(d*d+4*var)-d)/2
    b = var/a
    if u-a < lo or u+b > hi:
        return pair(lo, hi, u, var)
    return ((u-a, b/(a+b)), (u+b, a/(a+b)))


def residual(lobe, u):
    nx, ny, nv, a, _, _, _ = lobe
    p, q = K*(LX+VX*u-W/2), K*(LY+VY*u-H/2)
    norm = 1+p*p+q*q
    nl = nv*(2*(1+nx*p+ny*q)/norm-1)
    if nl <= 0:
        return 0.
    fresnel = .75+.25*(1-1/sqrt(norm))**5
    smith = .5/(nl*sqrt(a*a+(1-a*a)*nv*nv)+nv*sqrt(a*a+(1-a*a)*nl*nl))
    return norm*norm*fresnel*smith*nl


def integrate(lobe, lo, hi, gain, mode='moment', work=None):
    mass, u, variance = moments(lo, hi, lobe.peak, lobe.width)
    if mode == 'gauss':
        nodes = gauss(lo, hi, lobe.peak, lobe.width, mass, u, variance)
    elif mode in ('pair', 'horizon'):
        nodes = pair(lo, hi, u, variance)
    else:
        nodes = ((u, 1.),)
    if work is not None:
        work.shade += len(nodes)
    value = 0.
    for t, w in nodes:
        intensity = gain(t, variance if mode == 'moment' else 0.) if gain else 1.
        value += w*residual(lobe, t)*intensity
    return lobe.scale*mass*value


def event_lane(x, y, start, a, beam, work, mode):
    bodies = [PANE, DISK, SHADOW]
    if beam and mode != 'blind':
        bodies.append(BEAM)
    if mode in ('horizon', 'gauss'):
        # n·l changes sign at |slope(H) - slope(N)|² = 1 + |slope(N)|².
        bodies.append((LX, LY, VX, VY, sqrt(1/(K*K)+(x-W/2)**2+(y-H/2)**2)))
    knots = [start, start+1]
    for body in bodies:
        work.roots += 1
        knots.extend(events(x, y, start, body))
    n = len(knots)-2
    work.cuts += n
    work.sort += n*(n-1).bit_length()
    knots.sort()
    work.projects += 1
    lobe = project(x, y, a)

    def margin(body, u):
        cx, cy, vx, vy, r = body
        return r*r - (x-cx-vx*u)**2 - (y-cy-vy*u)**2

    def gain(u, variance):
        # Once the support is split, the in-beam gain is quadratic in time.
        _, _, vx, vy, r = BEAM
        return 1+GAIN*max(0., margin(BEAM, u)-(vx*vx+vy*vy)*variance)/(r*r)

    light = energy = 0.
    for lo, hi in zip(knots, knots[1:]):
        if hi <= lo:
            continue
        work.spans += 1
        m = (lo+hi)/2
        pane = margin(PANE, m) > 0
        opaque = margin(DISK, m) > 0
        trans = .4 if pane else 1.
        base = (.114 if pane else 0.) + trans*(.012 if opaque else .055)
        light += (hi-lo)*base
        if not opaque and margin(SHADOW, m) <= 0:
            work.measures += 1
            energy += trans*integrate(lobe, lo, hi, gain if beam else None, mode, work)
    return light+energy, energy


def render(alpha, beam, mode, n=0):
    result = []
    for f in range(FRAMES):
        for y in range(H):
            for x in range(W):
                work = Count()
                signal, energy = [], 0.
                for dx, dy in LANES:
                    args = (x+dx, y+dy, 1.25*f, alpha, beam, work)
                    if mode in ('reference', 'uniform'):
                        light, g = sample(*args, n, mode == 'reference')
                    else:
                        light, g = event_lane(*args, mode)
                    signal.append(light)
                    energy += g/4
                state = screen(x, y)
                code = finish([(state, 1., pool(state, signal))])
                result.append((code, energy, work))
    return result
