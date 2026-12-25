"""A brass telescope on a wooden tripod by script alone, 1.6 m high: `telescope(round=0, up=.26)` is a P.Group that stands at the origin.
Its eyepiece looks towards us (-y). By hand in one sitting, to set beside the generated one."""
import numpy as np

import palladion as P
from stuff import block, brass, lathe, rod, wood

BRASS = dict(color=P.ImagePaint(brass(1)), metalness=.9, roughness=.3)
BRIGHT = dict(color="#d9b45c", metalness=.85, roughness=.2)
DARK = dict(color="#2a2622", metalness=.4, roughness=.45)
OAK = dict(color=P.ImagePaint(wood(4, ("#3c1f0f", "#7a4320", "#a5683a"), rings=5)), roughness=.42)
PIVOT = np.array([0, 0, 1.30])


def tube():
    """Lying along y, its eyepiece at -y: a lathe's work, turned about z and laid down."""
    outline = [(0, -.5), (.021, -.5), (.021, -.462), (.026, -.462), (.026, -.40), (.033, -.395), (.033, -.33), (.052, -.325), (.052, -.315), (.047, -.31),
               (.047, 0), (.054, .002), (.054, .022), (.049, .026), (.0505, .42), (.058, .424), (.058, .44), (.0615, .445), (.0615, .56), (.066, .565), (.066, .58),
               (.056, .58), (.056, .545), (0, .54)]
    body = lathe(outline, **BRASS)
    lens = P.Sphere(radius=.055, color="#1c2a3c", roughness=.06, metalness=.2).stretch(.18, 2).move_to((0, 0, .545))
    eye = P.Cylinder(radius=.012, height=.004, color="#0c0f14", roughness=.1).move_to((0, 0, -.501))
    finder = lathe([(0, -.13), (.009, -.13), (.009, -.1), (.012, -.1), (.012, .08), (.016, .085), (.016, .12), (.012, .12), (.012, .11), (0, .11)], sides=40, **BRIGHT)
    finder.shift((-.045, -.062, -.17))
    rings = [P.Torus(.0145, .0035, **BRIGHT).move_to((-.045, -.062, z)) for z in (-.23, -.1)]
    feet = [rod((-.033, -.045, z), (-.045, -.06, z), .005, **BRIGHT) for z in (-.23, -.1)]
    knob = [rod((.03, 0, -.36), (.066, 0, -.36), .005, **BRIGHT), P.Cylinder(radius=.017, height=.012, direction=P.RIGHT, **BRIGHT).move_to((.07, 0, -.36))]
    # z of the lathe becomes y, and what lay at -y comes to lie on top.
    return P.Group(body, lens, eye, finder, *rings, *feet, *knob).rotate(-P.PI / 2, axis=P.RIGHT, about_point=P.ORIGIN)


def leg(angle):
    """Two rails with a slide between them, spread by 17 degrees; it leans out along x and is turned to its place."""
    top, foot = np.array([.075, 0, 1.12]), np.array([.40, 0, 0])
    down = (foot - top) / np.linalg.norm(foot - top)
    at = lambda s, y=0, out=0: top + down * s + np.array([0, y, 0]) + out * np.array([-down[2], 0, down[0]])  # noqa: E731
    lean = float(np.arctan2(foot[0] - top[0], top[2] - foot[2]))
    rail = lambda s0, s1, y, w, d: block(d, w, s1 - s0, bevel=.003, **OAK).rotate(-lean, axis=P.UP).move_to(tuple(at((s0 + s1) / 2, y)))  # noqa: E731
    long = float(np.linalg.norm(foot - top))
    parts = [rail(0, .80, y, .016, .03) for y in (-.026, .026)] + [rail(.45, long - .05, 0, .034, .026)]
    parts += [block(.036, .072, .035, bevel=.004, **BRASS).rotate(-lean, axis=P.UP).move_to(tuple(at(s))) for s in (.012, .46, .79)]
    parts += [rod(at(.79, -.05, .0), at(.79, .05, .0), .005, **BRIGHT), P.Cylinder(radius=.013, height=.012, direction=P.UP, **BRIGHT).move_to(tuple(at(.79, -.052)))]
    parts += [P.Cone(base_radius=.017, height=.07, direction=tuple(down), **BRASS).move_to(tuple(at(long - .02))), rod(at(long - .09), at(long - .04), .019, **BRASS)]
    parts += [rod(at(.80), (.02, 0, .315), .005, **BRIGHT)]
    return P.Group(*parts).rotate(angle, axis=P.OUT, about_point=P.ORIGIN)


def telescope(round=0.0, up=.26):  # noqa: A002
    """`round`, `up`: which way the tube looks, in radians."""
    legs = [leg(a) for a in np.radians([30, 150, 270])]
    head = lathe([(0, 1.075), (.07, 1.075), (.095, 1.09), (.095, 1.115), (.06, 1.125), (.06, 1.14), (.034, 1.15), (.028, 1.2), (.034, 1.225), (.034, 1.24), (0, 1.24)], **BRASS)
    hub = P.Cylinder(radius=.022, height=.02, **BRIGHT).move_to((0, 0, .315))
    yoke = [block(.012, .05, .1, bevel=.004, **BRASS).move_to((x, 0, 1.28)) for x in (-.036, .036)]
    bolt = [rod((-.055, 0, 1.30), (.055, 0, 1.30), .008, **BRIGHT), P.Cylinder(radius=.02, height=.014, direction=P.RIGHT, **BRIGHT).move_to((.058, 0, 1.30)), P.Cylinder(radius=.014, height=.01, direction=P.RIGHT, **BRIGHT).move_to((-.05, 0, 1.30))]
    seat = block(.055, .09, .03, bevel=.006, **BRASS).move_to((0, 0, 1.318))
    handle = [rod((0, -.05, 1.27), (0, -.3, 1.17), .006, **BRIGHT), P.Cylinder(radius=.011, height=.09, direction=(0, -.25, -.1), **DARK).move_to((0, -.34, 1.154))]
    tilted = P.Group(tube().shift((0, 0, 1.378)), seat, *handle).rotate(up, axis=P.RIGHT, about_point=tuple(PIVOT))
    turned = P.Group(tilted, *yoke, *bolt).rotate(round, axis=P.OUT, about_point=P.ORIGIN)
    return P.Group(*legs, head, hub, turned)
