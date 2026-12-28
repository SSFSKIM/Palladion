"""What every scene of the film shares: the pot, its light, its colours."""
import math
import os
import numpy as np
import palladion as P
from palladion import expr as X
from palladion.core import Light

HERE = os.path.dirname(os.path.abspath(__file__))
CREAM, DIM, GROUND = "#f4ead9", "#b9ab98", "#120e0c"
GOLD, MINT, WATER = "#ffc45a", "#8fe6b4", "#3f9ee2"      # the radius and the curve it comes from; the thickness; what the pot holds
TOP, THICK, FLOOR = 12, .55, .8                             # cm

def square(x):
    return (x*x*x - 22*x*x + 120*x + 144) / 9             # r^2, cm^2: 16 + x(x - 10)(x - 12)/9

def f(x):
    return X.sqrt(square(x))

def fn(x):
    return math.sqrt(square(x))

def profile():
    """The wall cut through on one side: (distance from the axis, height), counter-clockwise."""
    z = np.linspace(0, TOP, 73)
    r = np.array([fn(a) for a in z])
    slope = np.gradient(r, z)
    n = np.hypot(1, slope)
    outer = np.c_[r + THICK/n, z - THICK*slope/n]
    outer = outer[outer[:, 1] < TOP - .38]
    # the rim is highest at its inner edge, where the curve ends: that is the brim, and the pot is full there and nowhere else
    lip = [(4 + THICK*.86*math.cos(a), TOP - .32 + .32*math.sin(a)) for a in np.linspace(0, math.pi/2, 25)]
    foot = [(0, -FLOOR), (3.7, -FLOOR), (3.95, -FLOOR + .12), (4.05, -.35)]
    inner = np.c_[r, z][::-1]
    p = np.array([*foot, *outer[outer[:, 1] > -.12], *lip, *inner[1:], (0, 0)])
    return p

def pot(material, angle=P.TAU, **kw):
    p = profile()
    return P.SolidOfRevolution(P.Polygon(*np.c_[p, np.zeros(len(p))]), angle=angle, material=material, **kw)

def least(a, b):
    """The smallest radius of the pot between two heights: the largest disc that fits there."""
    return min(fn(a + (b - a)*j/60) for j in range(61))

def disc(r, a, b, color=WATER, gap=.05, round_=.07, **kw):
    """A disc of radius r standing from a to b on the axis, its edges broken so that they catch the light."""
    h, q = (b - a)/2 - gap/2, min(round_, (b - a)/5)
    turn = [(1 - math.cos(t), 1 - math.sin(t)) for t in np.linspace(0, math.pi/2, 4)]
    side = [(r - q*x, h - q*y, 0) for x, y in turn]
    line = [(0, -h, 0), *[(x, -y, 0) for x, y, _ in side[::-1]], *side, (0, h, 0)]
    look = dict(roughness=.22) | kw
    return P.SolidOfRevolution(P.Polygon(*line), color=color, resolution=160, **look).shift((0, 0, (a + b)/2))

def most(a, b):
    """The largest radius of the pot between two heights: the smallest disc that covers the wall there."""
    return max(fn(a + (b - a)*j/600) for j in range(601))

def clay(wet=1., rings=1.):
    return P.ShaderMaterial("shaders/clay.slang", "Clay", body="#74412f", slip="#95614a", cut="#e6b795", wet=wet, rings=rings)

TONES = dict(blue=("#06306e", "#1668b4", "#35b4ff"), rose=("#8d3f55", "#c25f78", "#ff9fb2"))

def water(plates, tone="blue", dim=1., glow=1., lamp=(-46., -8., 30.), first=0, stripe=0., stretches=None, whole=0):
    """Blue is what the pot holds, rose what lies between the small and the large plates."""
    deep, body, edge = TONES[tone]
    return P.ShaderMaterial("shaders/water.slang", "Water", deep=deep, body=body, edge=edge, toLamp=lamp, glow=glow, dim=dim,
                            stretches=stretches or 4*plates - 1, first=first, stripe=stripe, whole=whole)

def tabled(values, **kw):
    return X.SampledTable(0, len(values) - 1, [float(v) for v in values], **kw)

def stack(radii, a, b, *, tone="blue", before=None, mix=1., fill=None, gap=.02, sides=144, material=None, casts_shadows=True,
          start=0., turn=1., **kw):
    """Plates of these radii on the axis from height a to b, as one surface: near face, rim, far face, seam, near face...
    `turn`: how much of the way round they go, from the direction `start`. `before`: the radii they had until `mix` is 1. `fill`: how many of them have come."""
    n, d = len(radii), (b - a)/len(radii)
    out = np.array([(0, 1, 1, 0)]*n, float)
    now, was = (tabled((out*np.asarray(q)[:, None]).ravel(), corners=True) for q in (radii, radii if before is None else before))
    high = tabled(np.array([(k*d + gap*d/2,)*2 + ((k + 1)*d - gap*d/2,)*2 for k in range(n)]).ravel() + a, corners=True)
    def at(u, v):
        r = X.sampled(now, v) if before is None else P.interpolate(X.sampled(was, v), X.sampled(now, v), mix)
        if fill is not None:
            come = X.clip(fill - X.floor((v + .001)/4), 0, 1)
            r = r*come*(2 - come)
        w = start + u*turn
        return r*X.cos(w), r*X.sin(w), X.sampled(high, v)
    return P.ParametricSurface(at, u_range=(0, P.TAU), v_range=(0, 4*n - 1), resolution=(sides, 4*n - 1),
                               material=material or water(n, tone, **kw), casts_shadows=casts_shadows)

def ring(r0, r1, a, b, number=0, *, tone="rose", stripe=.85, sides=288, start=0., turn=1.):
    """A flat ring round the axis from r0 to r1, standing from a to b, which may be values; a disc where r0 is 0."""
    m = water(1, tone, first=number, stripe=stripe, stretches=4)
    r, w = tabled((r0, r1, r1, r0, r0), corners=True), tabled((0, 0, 1, 1, 0), corners=True)
    return P.ParametricSurface(lambda u, v: (X.sampled(r, v)*X.cos(start + u*turn), X.sampled(r, v)*X.sin(start + u*turn), a + (b - a)*X.sampled(w, v)),
                               u_range=(0, P.TAU), v_range=(0, 4), resolution=(sides, 4), material=m)

def whole(radius, a, b, *, pieces=120, sides=144, on=1., tone="blue"):
    """The body itself: `radius` is a formula of the height, a and b may be values."""
    def at(u, v):
        t = X.clip((v - 1)/pieces, 0, 1)
        z = a + (b - a)*t
        r = radius(z)*X.where(v < 1, v, X.where(v > pieces + 1, pieces + 2 - v, 1.))*on
        return r*X.cos(u), r*X.sin(u), z
    return P.ParametricSurface(at, u_range=(0, P.TAU), v_range=(0, pieces + 2), resolution=(sides, pieces + 2),
                               material=water(1, tone, stretches=pieces + 2, whole=pieces))

def panel(at, size, lux, color, to=(0, 0, 6), shadows=True):
    lamp = Light(kind="rectangle", size=size, casts_shadows=shadows)
    lamp.translation, lamp.color = at, color
    return P.Mobject(lamp.aim(to, illuminance=lux))

def fill(lux, color="#ffe9d2"):
    lamp = Light(kind="fill")
    lamp.color, lamp.illuminance = color, lux
    return P.Mobject(lamp)

def lamps(key=11., rim=6., low=.16):
    return [panel((-46, -8, 30), (22, 30), key, "#fff3e2"), panel((30, 34, 20), (8, 40), rim, "#ffc891"),
            fill(low)]

# The camera of the filmed shots: what is photographed lies where this one sees it.
SHOT = dict(look_at=(0, 0, 5.2), distance=64, azimuth=-90*P.DEGREES, elevation=13*P.DEGREES, fov=20*P.DEGREES)
_ce, _se = math.cos(SHOT["elevation"]), math.sin(SHOT["elevation"])
EYE = np.array(SHOT["look_at"]) + 64*np.array((0, -_ce, _se))
HALF = math.tan(SHOT["fov"]/2)
WHEEL, SPIN = 15.6, P.TAU                                     # its radius in cm; a turn a second

def photo(kind, **kw):
    return P.ShaderMaterial("shaders/photo.slang", kind, **kw)

def skin(wet=1., light=.72, glazed=0.):
    return photo("Skin", picture="plates/clay1.png", cut="#d9a27c", glaze="#3d6e6c", wet=wet, light=light, glazed=glazed, relief=1.)

def wheel(turned=0., light=.95, stands=1.):
    head = photo("Wheel", picture="plates/wheel1.png", radius=WHEEL, top=-FLOOR, pot="#5a2413", stands=stands, light=light, window=(-46., -8., 30.))
    top = P.Cylinder(WHEEL, 1.3, material=head, resolution=192).shift((0, 0, -FLOOR - .65)).rotate(turned, about_point=P.ORIGIN)
    return top

def table(light=1.):
    m = photo("Table", picture="plates/real1.png", light=light, dark=GROUND, eye=tuple(map(float, EYE)), look=SHOT["look_at"], half=HALF)
    return P.Cylinder(28, 1, material=m, resolution=192).shift((0, 0, -FLOOR - 6.))

def room(light=1., away=100., ceiling=0.):
    """`ceiling`: 1 where the camera sees more than was photographed; it is dark up there then."""
    m = photo("Room", picture="plates/room1.png", light=light, ceiling=ceiling, dark=GROUND)
    ahead = (np.array(SHOT["look_at"]) - EYE)/64
    high = 2*HALF*(64 + away)
    middle, right, up = EYE + ahead*(64 + away), np.array((1., 0, 0)), np.array((0, _se, _ce))
    def at(u, v):
        x, y = 2*high*16/9*(u - .5), 2*high*(v - .5)
        return tuple(middle[k] + right[k]*x + up[k]*y for k in range(3))
    return P.ParametricSurface(at, material=m, resolution=1, casts_shadows=False)

def daylight(key=9., rim=1.4, low=.42):
    """The window as its panes, a warm wall on the right, and what the room sends back."""
    panes = [panel((-44, y, z), (9, 9), key/4, "#f4f6ff", to=(0, 0, 6)) for y in (-14, 0) for z in (18, 32)]
    return [*panes, panel((30, 30, 18), (10, 36), rim, "#ffd9b0"), fill(low, "#ffe4cc")]

VOICE = dict(provider="elevenlabs", model="eleven_multilingual_v2", voice="JBFqnCBsd6RMkjVDRZzb")
D = P.DEGREES

def flat_marks(*lines):
    return [m for m in lines]

def rod(a, b, color=CREAM, thickness=.035):
    return P.Line3D(a, b, thickness=thickness, color=color, casts_shadows=False)

def shell(open_, material):
    """The pot's wall round the angle `open_`, which ends always at the profile on the left: TAU is all of it, PI the back half."""
    return pot(material, angle=open_).rotate(P.PI - open_, about_point=P.ORIGIN)

def bracket(a, b, color=MINT, thickness=.06, ends=.35, across=(1, 0, 0)):
    """A bar from a to b with an end mark at each side, as on a drawing."""
    a, b, c = (np.asarray(q, float) for q in (a, b, across))
    return [rod(tuple(a), tuple(b), color, thickness), *(rod(tuple(q - ends*c), tuple(q + ends*c), color, thickness*.7) for q in (a, b))]

VESSEL = 260
def vessel(radius, material, top=TOP):
    """The wall of any pot by a formula of its inside: up the outside, over the lip, down the inside, over the floor."""
    def at(u, v):
        t = X.clip(v - X.floor(X.minimum(v, 3.9999)), 0, 1)
        z_out, z_in = -FLOOR + (top - .32 + FLOOR)*t, top*(1 - t)
        foot = X.minimum(1, .72 + .28*X.sqrt(X.clip((z_out + FLOOR)/1.6, 0, 1)))
        r = X.where(v < 1, (radius(X.maximum(z_out, 0)) + THICK)*foot, X.where(v < 2, radius(top*1.) + THICK*X.cos(P.PI/2*t),
                    X.where(v < 3, radius(z_in), radius(0.*t)*(1 - t))))
        z = X.where(v < 1, z_out, X.where(v < 2, top - .32 + .32*X.sin(P.PI/2*t), X.where(v < 3, z_in, 0.)))
        return r*X.cos(u), r*X.sin(u), z
    return P.ParametricSurface(at, u_range=(0, P.TAU), v_range=(0, 4), resolution=(144, VESSEL), material=material)
