"""What every scene of the film shares: the pot, its light, its colours."""
import math
import os
import numpy as np
import palladion as P
from palladion import expr as X
from palladion.core import Light

HERE = os.path.dirname(os.path.abspath(__file__))
# A polished thing mirrors one with a shader in one plain colour: without these `color`s the wet clay had blue in it.
CLAY, GLAZE, WOOD, IRON, FAR = "#74381f", "#3d6e6c", "#3a2616", "#4d3a2e", "#33291f"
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
    return P.SolidOfRevolution(P.Polygon(*np.c_[p, np.zeros(len(p))]), angle=angle, material=material, **dict(color=CLAY) | kw)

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

def water(plates, tone="blue", dim=1., glow=1., lamp=(-46., -8., 30.), first=0, stripe=0., stretches=None, whole=0, lean=0.):
    """Blue is what the pot holds, rose what lies between the small and the large plates."""
    deep, body, edge = TONES[tone]
    return P.ShaderMaterial("shaders/water.slang", "Water", deep=deep, body=body, edge=edge, toLamp=lamp, glow=glow, dim=dim,
                            stretches=stretches or 4*plates - 1, first=first, stripe=stripe, whole=whole, lean=lean)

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

def ring(r0, r1, a, b, number=0, *, tone="rose", stripe=.85, sides=288, start=0., turn=1., **kw):
    """A flat ring round the axis from r0 to r1, standing from a to b, all of which may be values; a disc where r0 is 0."""
    m = water(1, tone, first=number, stripe=stripe, stretches=4, **kw)
    q, w = tabled((0, 1, 1, 0, 0), corners=True), tabled((0, 0, 1, 1, 0), corners=True)
    def at(u, v):
        r, t = r0 + (r1 - r0)*X.sampled(q, v), start + u*turn
        return r*X.cos(t), r*X.sin(t), a + (b - a)*X.sampled(w, v)
    return P.ParametricSurface(at, u_range=(0, P.TAU), v_range=(0, 4), resolution=(sides, 4), material=m)  # lint: ok GOES_THROUGH[*] rings that fit round the discs and into each other slide along one axis, touching; at the end they shrink into the discs

def whole(radius, a, b, *, pieces=120, sides=144, on=1., tone="blue", **kw):
    """The body itself: `radius` is a formula of the height, a and b may be values."""
    def at(u, v):
        t = X.clip((v - 1)/pieces, 0, 1)
        z = a + (b - a)*t
        r = radius(z)*X.where(v < 1, v, X.where(v > pieces + 1, pieces + 2 - v, 1.))*on
        return r*X.cos(u), r*X.sin(u), z
    return P.ParametricSurface(at, u_range=(0, P.TAU), v_range=(0, pieces + 2), resolution=(sides, pieces + 2),
                               material=water(1, tone, stretches=pieces + 2, whole=pieces, **kw))

def panel(at, size, lux, color, to=(0, 0, 6), shadows=True, on=1.):
    """A bright panel at `at` that sends `lux` to the point `to`, and `on` of it, which may be a value."""
    lamp = Light(kind="rectangle", size=size, casts_shadows=shadows)
    lamp.translation, lamp.color = at, color
    lamp.aim(to, illuminance=lux)
    lamp.power = lamp.power*on
    return P.Mobject(lamp)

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

STILL = 2.2                                                # the angle at which the pot has stopped
def skin(wet=1., light=.72, glazed=0., lay=0., heat=0., dusk=0., turned=-STILL/P.TAU):
    """The clay. `lay`: how much of a quarter turn the pot lies on its side. `dusk`: 1 where the low lamp is, whose light would make
    a pale cut as yellow as the curve on it."""
    return photo("Skin", picture="plates/clay1.png", cut=P.interpolate_color("#cfa88e", "#7d6154", dusk), glaze="#3d6e6c", wet=wet, light=light, glazed=glazed, relief=1.,
                 up=(X.sin(lay*P.PI/2), 0., X.cos(lay*P.PI/2)), heat=heat, turned=turned)

def steel(light=1.6, tint="#d5d2cd", blur=3., lamp=(38, -34, 30), under="#5a4636"):
    """`under`: the colour of what lies below it."""
    return photo("Steel", picture="plates/room1.png", tint=tint, light=light, blur=blur, lamp=lamp, under=under)

def wheel(turned=0., light=.95, stands=1.):
    head = photo("Wheel", picture="plates/wheel1.png", radius=WHEEL, pot="#5a2413", stands=stands, light=light)
    # a plate a little under a centimetre thick, its upper edge worn round
    edge = [(WHEEL - .3*(1 - math.cos(a)), -.3*(1 - math.sin(a))) for a in np.linspace(0, math.pi/2, 9)]
    line = [(0, -.95, 0), (WHEEL - .12, -.95, 0), (WHEEL, -.83, 0), *((x, y, 0) for x, y in edge), (0, 0, 0)]
    return P.SolidOfRevolution(P.Polygon(*line), material=head, color=IRON, resolution=288).shift((0, 0, -FLOOR)).rotate(turned, about_point=P.ORIGIN)

def table(light=1.):
    m = photo("Table", picture="plates/real1.png", light=light, dark=GROUND, eye=tuple(map(float, EYE)), look=SHOT["look_at"], half=HALF)
    return P.Cylinder(28, 1, material=m, color=WOOD, resolution=192).shift((0, 0, -FLOOR - 6.))

def room(light=1., away=100., ceiling=0.):
    """`ceiling`: 1 where the camera sees more than was photographed; it is dark up there then."""
    m = photo("Room", picture="plates/room1.png", light=light, ceiling=ceiling, dark=GROUND)
    ahead = (np.array(SHOT["look_at"]) - EYE)/64
    high = 2*HALF*(64 + away)
    middle, right, up = EYE + ahead*(64 + away), np.array((1., 0, 0)), np.array((0, _se, _ce))
    def at(u, v):
        x, y = 2*high*16/9*(u - .5), 2*high*(v - .5)
        return tuple(middle[k] + right[k]*x + up[k]*y for k in range(3))
    return P.ParametricSurface(at, material=m, color=FAR, resolution=1, casts_shadows=False)

def daylight(key=9., rim=1.4, low=.42, on=1.):
    """The window as its panes, a warm wall on the right, and what the room sends back."""
    panes = [panel((-44, y, z), (9, 9), key/4, "#f4f6ff", to=(0, 0, 6), on=on) for y in (-14, 0) for z in (18, 32)]
    return [*panes, panel((30, 30, 18), (10, 36), rim, "#ffd9b0", on=on), *([fill(low, "#ffe4cc")] if low else [])]

VOICE = dict(provider="elevenlabs", model="eleven_multilingual_v2", voice="JBFqnCBsd6RMkjVDRZzb")
D = P.DEGREES

def flat_marks(*lines):
    return [m for m in lines]

SHINE = P.Glow(size=.08, strength=.4)                      # what is written with light: as bright on the side away from the lamp
def rod(a, b, color=CREAM, thickness=.035):
    return P.Line3D(a, b, thickness=thickness, color=color, glow=SHINE if color == MINT else None, casts_shadows=False)

def shell(open_, way=STILL, **kw):
    """The pot's wall round the angle `open_`, which ends always at the profile on the left: TAU is all of it, PI the back half.
    `way`: the angle by which the clay has gone round; the rest is what its `skin` takes."""
    wall = pot(skin(turned=(P.PI - open_ - way)/P.TAU, **kw), angle=open_, color=P.interpolate_color(CLAY, GLAZE, kw.get("glazed", 0.))).rotate(P.PI - open_, about_point=P.ORIGIN)
    # its two cut faces meet on the axis, where a hair of dark is left between them
    return P.Group(wall, P.Line3D((0, .035, -FLOOR + .01), (0, .035, -.01), thickness=X.where(open_ > .05, .03, .0001), color=P.interpolate_color("#cfa88e", "#7d6154", kw.get("dusk", 0.)), roughness=.85, casts_shadows=False))

def bracket(a, b, color=MINT, thickness=.06, ends=.35, across=(1, 0, 0)):
    """A bar from a to b with an end mark at each side, as on a drawing."""
    a, b, c = (np.asarray(q, float) for q in (a, b, across))
    return [rod(tuple(a), tuple(b), color, thickness), *(rod(tuple(q - ends*c), tuple(q + ends*c), color, thickness*.7) for q in (a, b))]

# The wall of any pot by a formula of its inside, cut like the first one (`profile`): under the foot, round it, up the outside,
# over the lip, down the inside, over the floor; a stretch of v each.
def _where(goal, t):
    k = (fn(t + 1e-4) - fn(t - 1e-4))/2e-4
    return t - THICK*k/math.hypot(1, k) - goal

def _root(goal, a, b):
    for _ in range(50):
        m = (a + b)/2
        a, b = (m, b) if _where(goal, m) < 0 else (a, m)
    return a

T_LOW, T_HIGH = _root(-.12, .01, 2.), _root(TOP - .38, 11., 11.99)

def outside(radius, v):
    """(r, z) of the wall's outside at v from 0, under the axis, to 4, at the brim."""
    R0, R1, e = radius(0.), radius(12.), .02
    def out(t):
        slope = (radius(t + e) - radius(t - e))/(2*e)
        n = X.sqrt(1 + slope*slope)
        return radius(t) + THICK/n, t - THICK*slope/n
    p = [X.clip(v - k, 0, 1) for k in range(4)]
    w = X.clip(3*p[1] - 2, 0, 1)
    low, high = out(T_LOW)
    r1 = P.interpolate(X.maximum(R0 + X.sampled(tabled((-.3, -.05, .05, .05)), 3*p[1]), 0), low, w)
    z1 = P.interpolate(X.sampled(tabled((-FLOOR, -FLOOR + .12, -.35, -.35)), 3*p[1]), high, w)
    r2, z2 = out(P.interpolate(T_LOW, T_HIGH, p[2]))
    r = X.where(v < 1, X.maximum(R0 - .3, 0)*p[0], X.where(v < 2, r1, X.where(v < 3, r2, R1 + THICK*.86*X.cos(P.PI/2*p[3]))))
    z = X.where(v < 1, -FLOOR, X.where(v < 2, z1, X.where(v < 3, z2, TOP - .32 + .32*X.sin(P.PI/2*p[3]))))
    return r, z

def vessel(radius, material, angle=P.TAU):
    """It ends at the profile on the left, as `shell`; one that is cut open has its two cut faces."""
    def at(u, v):
        r_out, z_out = outside(radius, X.minimum(v, 4))
        t = 12*(1 - X.clip(v - 4, 0, 1))
        r = X.where(v < 4, r_out, X.where(v < 5, radius(t), radius(0.)*(1 - X.clip(v - 5, 0, 1))))
        w = P.PI - angle*(1 - u)
        return r*X.cos(w), r*X.sin(w), X.where(v < 4, z_out, X.where(v < 5, t, 0.))
    wall = P.ParametricSurface(at, u_range=(0, 1), v_range=(0, 6), resolution=(160, 420), material=material, color=CLAY)
    if angle == P.TAU:
        return wall
    def cut(w):
        def face(u, v):
            r_out, z_out = outside(radius, v)
            t = X.where(v < 2, T_LOW*X.clip(v - 1, 0, 1), X.where(v < 3, P.interpolate(T_LOW, T_HIGH, X.clip(v - 2, 0, 1)), P.interpolate(T_HIGH, 12, X.clip(v - 3, 0, 1))))
            r = P.interpolate(X.where(v < 1, radius(0.)*v, radius(t)), r_out, u)
            return r*math.cos(w), r*math.sin(w), P.interpolate(X.where(v < 1, 0., t), z_out, u)
        return P.ParametricSurface(face, u_range=(0, 1), v_range=(0, 4), resolution=(1, 280), material=material, color=CLAY)
    return P.Group(wall, cut(P.PI - angle), cut(P.PI))

# ---- the place where the mathematics is done: a bench beside the wheel, and a last warm light on it
LAID = dict(axis=P.UP, about_point=(0, 0, 6))

def laid(thing, lay=1., lift=0., along=0.):
    """What stands about the z-axis, laid on its side by a quarter turn: height x is then x - 6 to the right, a radius goes up from z = 6."""
    return thing.rotate(lay*P.PI/2, **LAID).shift((along, 0, lift))

def on_bench(x, r, y=0.):
    """Where the laid pot's height x and its radius r, straight up, are in the world."""
    return (x - 6, y, 6 + r)

def bench(light=1., along=0., middle=(0, -2, -.8), reach=26., left=-40, right=150):
    m = photo("Bench", picture="plates/wood1.png", wide=52, light=light, origin=(along, 0., 0.), middle=middle, reach=reach, dark="#0a0705")
    return P.Box(right - left, 44, 5, bevel=.25, material=m, color=WOOD).shift(((left + right)/2 + along, 8, -.8 - 2.5))

SUN = (38., -34., 30.)
def evening(key=8., window=1.6, low=.3, on=1.):
    """The sun is low: warm from the right and before the bench; the window on the left has only sky."""
    return [panel(SUN, (10, 10), key, "#ffd3a0", to=(0, 0, 4), on=on), panel((-44, -7, 26), (24, 26), window, "#a9c4ff", to=(0, 0, 6), on=on),
            *([fill(low, "#ffe4cc")] if low else [])]

# Cameras at the bench: the body has the lower three fifths of the frame, writing the band above it.
BAND = dict(look_at=(0, 0, 9.1), distance=70, azimuth=-68*D, elevation=11*D, fov=18.5*D)
SQUARE = BAND | dict(azimuth=-90*D, elevation=2*D)
UPRIGHT = BAND | dict(look_at=(5.6, 0, 7.2), azimuth=-90*D, elevation=11*D, fov=17*D)
LINES = (3.03, 1.86)                                       # the heights of the band's two lines

def seen(shot, point):
    """Where such a camera shows a point, in the frame."""
    a, e = shot["azimuth"], shot["elevation"]
    ahead = -np.array((math.cos(e)*math.cos(a), math.cos(e)*math.sin(a), math.sin(e)))
    right = np.array((-math.sin(a), math.cos(a), 0.))
    d = np.asarray(point, float) - np.asarray(shot["look_at"], float) + shot["distance"]*ahead
    k = 4/math.tan(shot["fov"]/2)/(d @ ahead)
    return np.array((d @ right*k, d @ np.cross(right, ahead)*k, 0.))

# A teaspoon: its bowl is half an ellipsoid that holds 5 ml, 2/3 pi A B C.
LONG, BROAD = 2.1, 1.45
DEEP = 5/(2/3*math.pi*LONG*BROAD)

def spoon(full=1.):
    """Its bowl's rim lies in the plane z = 0, its middle at the origin, the handle goes to the right."""
    m = steel(under="#2f6f9f")
    def cup(t):
        return P.ParametricSurface(lambda u, a: ((LONG + t)*X.sin(a)*X.cos(u), (BROAD + t)*X.sin(a)*X.sin(u), -(DEEP + t)*X.cos(a)), u_range=(0, P.TAU),
                                   v_range=(1e-3, P.PI/2), resolution=(96, 28), material=m, color="#8f8b86")
    lip = P.Curve3D(lambda u: ((LONG + .04)*X.cos(u), (BROAD + .04)*X.sin(u), 0), t_range=(0, P.TAU), thickness=.045, color="#cfccc6", metalness=.6, roughness=.3)
    def stem(u, s):
        w = (.17 + .42*s*s + .26*X.exp(-s/.03))*X.sqrt(X.clip((1 - s)/.06, 0, 1))
        return LONG - .07 + 10.5*s + .2*X.sin(s*3), w*X.cos(u), 1.15*X.sin(s*2.1) + .12*X.sin(u) - .03
    held = P.ParametricSurface(lambda u, v: (LONG*v*X.cos(u)*X.sqrt(full), -BROAD*.98 + BROAD*(1 + v*X.sin(u))*full, -.03 - .10*(1 - full)), u_range=(0, P.TAU), v_range=(0, 1), resolution=(64, 2),
                               color="#2f86d2", roughness=.08, lines=False, casts_shadows=False)
    return P.Group(cup(0.), cup(.08), lip,
                   P.ParametricSurface(stem, u_range=(0, P.TAU), v_range=(0, 1), resolution=(32, 80), material=m, color="#8f8b86"), held)

def pool(level, open_, stir=0., hit=(0., .55)):
    """What the opened pot holds up to `level`, cut by the same planes as its wall. `stir`: how much the surface moves where something falls into it."""
    deep, body, edge = TONES["blue"]
    m = P.ShaderMaterial("shaders/water.slang", "Pool", deep=deep, body=body, edge=edge, level=level, time=X.time(), stir=stir, hit=hit)
    here = X.where(level > .003, 1., 0.)
    def at(u, v):
        t = X.clip((v - 1)/60, 0, 1)
        z = level*X.where(v > 61, 1., t)
        r = (f(z) - .015)*X.where(v < 1, v, X.where(v > 61, 62 - v, 1.))*here
        w = P.PI - open_*(1 - u)
        return r*X.cos(w), r*X.sin(w), z
    def face(w):
        return P.ParametricSurface(lambda u, v: ((f(level*v) - .015)*u*X.cos(w)*here, (f(level*v) - .015)*u*X.sin(w)*here, level*v), u_range=(0, 1), v_range=(0, 1),
                                   resolution=(2, 60), material=m, casts_shadows=False)
    return P.Group(P.ParametricSurface(at, u_range=(0, 1), v_range=(0, 62), resolution=(144, 62), material=m, casts_shadows=False), face(P.PI - open_), face(P.PI*1.))

def jet(high, low, y=.55, thick=.2):
    """Water that falls from one height to another: never quite an even rod."""
    def at(u, v):
        z = P.interpolate(high, low, v)
        w = 1.7*z + 26*X.time()
        r = thick*(1 - .25*v)*(1 + .05*X.sin(w) + .03*X.sin(.41*w + 2*u))
        return r*X.cos(u), y + r*X.sin(u), z
    return P.ParametricSurface(at, u_range=(0, P.TAU), v_range=(0, 1), resolution=(24, 160), color="#8fd0ff", roughness=.08, lines=False, casts_shadows=False)

def spill(y, z, fall, head, tail):
    """Water that leaves a spoon at its lip (0, y, z) and falls by `fall`: a broad film over the edge that draws together on its way.
    It is there between `tail` and `head`, 0 at the lip and 1 below."""
    def at(u, v):
        s = P.interpolate(X.minimum(tail, head), head, v)
        q = s*(fall + .06)
        a = (.06 + .34*X.exp(-q/.22))*X.sqrt(X.clip(q/.07, .0001, 1))                        # half as wide
        b = .055*X.minimum(1, q/.09 + .05)                 # half as thick
        ends = X.sqrt(X.clip((1 - v)/.06, 0, 1)*X.clip(v/.04 + X.where(tail < .001, 1., 0.), 0, 1))*X.where(head > tail + .01, 1., 0.)
        ripple = 1 + .10*X.sin(9*q - 30*X.time())*X.minimum(1, q)
        return a*ends*ripple*X.cos(u) + .02*q*X.sin(5*q - 17*X.time()), y + .04 - .22*q/(q + .06) - .17*q + b*ends*X.sin(u), z + .06 - q
    return P.ParametricSurface(at, u_range=(0, P.TAU), v_range=(0, 1), resolution=(28, 120), color="#5aa9e6", roughness=.08, lines=False, casts_shadows=False)
