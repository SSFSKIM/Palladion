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
    outer = outer[outer[:, 1] < TOP - .05]
    lip = [(4 + THICK*.5 + THICK*.52*math.cos(a), TOP + THICK*.42*math.sin(a)) for a in np.linspace(.15, math.pi*.93, 9)]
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

def ring(r0, r1, a, b, color="#d9edf9", gap=.05, **kw):
    """A flat ring from r0 to r1 round the axis, standing from a to b."""
    h = (b - a)/2 - gap/2
    return P.SolidOfRevolution(P.Polygon((r0, -h, 0), (r1, -h, 0), (r1, h, 0), (r0, h, 0)), color=color, resolution=160,
                               **(dict(roughness=.3) | kw)).shift((0, 0, (a + b)/2))

def clay(wet=1., rings=1.):
    return P.ShaderMaterial("shaders/clay.slang", "Clay", body="#74412f", slip="#95614a", cut="#e6b795", wet=wet, rings=rings)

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

def wheel(turned=0.):
    head = P.ShaderMaterial("shaders/clay.slang", "WheelHead", metal="#77716a", slip="#6b4132", pot=4.2)
    top = P.Cylinder(15, 1.2, material=head).shift((0, 0, -FLOOR - .6)).rotate(turned)
    rim = P.Torus(15, .32, color="#6e675e", metalness=.8, roughness=.4).shift((0, 0, -FLOOR - .45))
    tray = P.Cylinder(26, 1, color="#33241b", roughness=.6).shift((0, 0, -FLOOR - 5))
    return P.Group(top, rim, tray)

def room(light=.4):
    wide, high = 110, 110*9/16
    shine = P.ShaderMaterial("shaders/clay.slang", "Backdrop", picture="art/room.png", light=light)
    return P.ParametricSurface(lambda u, v: (wide*(u - .5), 90, high*(v - .5) - 13), material=shine, resolution=1, casts_shadows=False)
