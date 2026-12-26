"""The clockmaker's room, late on a night of snow: one lamp, a long-case clock that goes, a moth, a cat asleep.

The room is five planes in true size, metres from where the camera first stands: a floor of boards and a ceiling
(`lay_flat`), two side walls (cards turned by 90 degrees) and the wall at the back, with a window cut out of it and the
snowy town standing far behind. A rug, the moon's light through the panes and the shadows lie on the boards (`lay_on`); the
bench has a top of its own, where wheels, a plan and the lamp lie and stand. Every surface is painted in its own colours, as
by day, and then darkened by one sheet that multiplies: `lit()` says how much of the lamp and of the night reaches a place.

The camera goes sideways past the door post and a little forward while the focus goes from the lamp to the clock.
"""

import sys
from pathlib import Path

sys.path[:0] = [str(Path(__file__).resolve().parents[2] / "python"), str(Path(__file__).resolve().parents[1])]

import numpy as np  # noqa: E402

import palladion as P  # noqa: E402
import planes  # noqa: E402, F401  the words lay_flat, lay_on, stand_on until the SDK has them
from palladion import expr as X  # noqa: E402

FLAT = dict(fill_opacity=1, stroke_width=0)
EYE, LEFT, RIGHT, BACK, TOP = 1.5, -2.9, 2.9, 7.6, 2.75  # the room: how high the eye is, and where its walls are
LAMP = np.array((-.95, 1.24, 3.3))  # the flame: to the right, up from the floor, ahead
BENCH = dict(left=-2.1, right=-.1, near=2.75, far=3.85, top=.8)
WINDOW = dict(left=-1.35, right=.05, low=1.0, high=2.35)
rng = np.random.default_rng(7)


# -- light and colour ------------------------------------------------------------------------------------
def linear(color):
    c = np.array([int(color[i:i + 2], 16) for i in (1, 3, 5)]) / 255
    return np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)


def shown(light):
    c = np.clip(light, 0, 1)
    c = np.where(c <= .0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - .055)
    return "#" + "".join(f"{round(float(v) * 255):02x}" for v in c)


NIGHT, GLOW = np.array((.020, .032, .085)), np.array((1.0, .52, .20))


def lit(place, facing, strength=1.7):
    """The light at a place (x, y, z) of a surface that faces so: the night's, and the lamp's by its distance and slant."""
    to = LAMP - np.array(place, float)
    d = np.linalg.norm(to)
    slant = 1.0 if facing is None else max(float(np.dot(to, facing)) / d, 0)
    return NIGHT + GLOW * (1 - np.exp(-strength * slant / d ** 2))


def shade(color, place, facing=None, strength=1.7):
    return shown(linear(color) * lit(place, facing, strength))


def across(color, place, half, facing=(-.55, .1, -.83), strength=1.7):
    """A thing `2 * half` wide at a place, lit on the side of the lamp and dark on the other, as a rounded thing is."""
    x, y, z = place
    ends = (np.array(facing), np.array((-.2, .1, -.97)), np.array((.75, 0, -.66)))
    return P.LinearGradient(*(shade(color, (x + s * half, y, z), n, strength) for s, n in zip((-1, 0, 1), ends)), direction=P.RIGHT)


def light_on(middle, spread, peak):
    """The light on a surface, to lie over it: `middle` is the place nearest to the lamp, where it is `peak`; a `spread` further
    a quarter of that is left. It is larger than any surface here: cut both by one clip, for two edges at one outline would leave a rim of paint without light."""
    out = 9.0
    r = out * np.linspace(0, 1, 22) ** 1.8
    stops = {float(a / out): shown(NIGHT + GLOW * peak * (spread ** 2 / (spread ** 2 + a ** 2)) ** 2) for a in r}
    return P.Circle(out, fill_color=P.RadialGradient(stops), blend="multiply", **FLAT).move_to((*middle, 0))


def box(left, right, low, high, color="#ffffff", **more):
    return P.Rectangle(width=right - left, height=high - low, fill_color=color, **{**FLAT, **more}).move_to(((left + right) / 2, (low + high) / 2, 0))


# -- the room --------------------------------------------------------------------------------------------
def boards():
    """The floor from above."""
    out, x = [box(LEFT, RIGHT, .3, BACK, "#3c2417")], LEFT
    while x < RIGHT - .02:
        wide, z = min(rng.uniform(.17, .24), RIGHT - x), .3 - rng.uniform(0, 1.5)
        while z < BACK:
            long = rng.uniform(1.4, 2.8)
            a, b = max(z, .3), min(z + long, BACK)
            tone = rng.uniform(-.06, .06)
            colors = [P.interpolate_color(P.ManimColor(c), P.ManimColor("#e0a868" if tone > 0 else "#5a3018"), abs(tone) * 3)
                      for c in ("#b47a48", "#a56c3e", "#b98150")]
            if b - a > .05:
                out.append(box(x + .006, x + wide - .006, a + .005, b - .005, P.LinearGradient(*colors, direction=P.UP, grain=.35)))
                for _ in range(2):  # its grain
                    g = x + rng.uniform(.2, .8) * wide
                    out.append(P.Line((g, a + .06, 0), (g + rng.uniform(-.015, .015), b - .06, 0), stroke_width=.6, stroke_color="#7a4a28", stroke_opacity=.6))
            z += long
        x += wide
    return P.VGroup(*out)


def paper(left, right, low=0.0, high=TOP):
    """A papered wall, face on: a sprig on stripes, a dado of panels below."""
    dado = .82
    left, right = left + .001, right - .001
    out = [box(left, right, dado, high, P.LinearGradient("#4f7f78", "#5d8f84", direction=P.DOWN, grain=.3))]
    for i, x in enumerate(np.arange(left + .14, right, .28)):
        out.append(box(x - .045, x + .045, dado, high, "#6b9c8f", fill_opacity=.5))
        for y in np.arange(dado + .16 + .14 * (i % 2), high - .08, .28):
            out += [P.Ellipse(width=.05, height=.1, fill_color="#d9c894", fill_opacity=.75, stroke_width=0).rotate(a).move_to((x + .14 + dx, y + dy, 0))
                    for a, dx, dy in ((0, 0, .035), (.95, .035, -.02), (-.95, -.035, -.02))]
    out += [box(left, right, low, dado, "#7a4a2c"), box(left, right, dado - .03, dado + .035, "#9a6238"), box(left, right, low, low + .13, "#8d5832")]
    for x in np.arange(left + .1, right - .3, .62):
        out += [box(x, x + .52, low + .2, dado - .1, "#8a5532"), box(x + .035, x + .485, low + .235, dado - .135, "#6c4026")]
    return P.VGroup(*out)


def round_clock(radius, color, hour, minute, x=0.0, y=0.0):
    ticks = [P.Line(.8 * radius * P.UP, .92 * radius * P.UP, stroke_width=1.4, stroke_color="#3a2a20").rotate(-k * P.TAU / 12, about_point=P.ORIGIN) for k in range(12)]
    hands = [P.Line(P.ORIGIN, r * radius * P.UP, stroke_width=w, stroke_color="#241812").rotate(-a * P.TAU, about_point=P.ORIGIN)
             for r, w, a in ((.5, 3, hour / 12 + minute / 720), (.76, 2, minute / 60))]
    return P.VGroup(P.Circle(1.17 * radius, fill_color=color, **FLAT), P.Circle(1.06 * radius, fill_color="#2c1c12", **FLAT),
                    P.Circle(radius, fill_color=P.RadialGradient("#fff6dc", "#e8d5a8"), **FLAT), *ticks, *hands,
                    P.Circle(.06 * radius, fill_color="#241812", **FLAT)).shift((x, y, 0))


def wheel(radius, teeth, color, hole=.3):
    """A clock's wheel, from above."""
    points = []
    for k in range(teeth):
        for share, r in ((0, .86), (.22, 1), (.5, 1), (.72, .86)):
            a = (k + share) / teeth * P.TAU
            points.append((radius * r * np.cos(a), radius * r * np.sin(a), 0))
    spokes = [P.Circle(.2 * radius).shift(.5 * radius * np.array((np.cos(a), np.sin(a), 0))) for a in np.arange(4) * P.TAU / 4 + .4]
    return P.Difference(P.Polygon(*points), P.Union(P.Circle(hole * .4 * radius), *spokes), fill_color=color, **FLAT)


def coat(z):
    """A coat, a scarf and a hat on a hook, face on."""
    cloth = P.Polygon((-.1, 1.78, 0), (.1, 1.78, 0), (.25, 1.66, 0), (.31, 1.1, 0), (.22, 1.08, 0), (.24, .62, 0), (-.24, .6, 0), (-.2, 1.08, 0), (-.3, 1.08, 0), (-.25, 1.66, 0),
                      fill_color=P.LinearGradient("#31466a", "#41598a", "#2a3a5c", direction=P.RIGHT, grain=.3), **FLAT).round_corners(.05)
    folds = [P.Line((a, 1.6, 0), (b, .66, 0), stroke_width=2.5, stroke_color="#1e2c48") for a, b in ((-.14, -.12), (.0, .01), (.13, .15))]
    scarf = P.VGroup(P.RoundedRectangle(corner_radius=.03, width=.09, height=.62, fill_color="#b8453a", **FLAT).move_to((-.07, 1.45, 0)),
                     *(box(-.115, -.025, y, y + .03, "#e8c890") for y in (1.17, 1.24)))
    hat = P.Union(P.Ellipse(width=.42, height=.09).move_to((0, 1.93, 0)), P.RoundedRectangle(corner_radius=.05, width=.24, height=.17).move_to((0, 2.0, 0)), fill_color="#4a3426", **FLAT)
    return [part.shift((z, 0, 0)) for part in (box(-.35, .35, 1.82, 1.89, "#9a6238"), cloth, *folds, scarf, hat)]


# -- what stands in it -------------------------------------------------------------------------------------
def tall_clock(at):
    """A long-case clock, and its pendulum, which swings: two seconds there and back."""
    x, z = at
    wood = lambda c, y, half: across(c, (x, y, z), half)
    parts = [box(-.33, .33, 0, .5, wood("#8a4b2a", .3, .33)), box(-.36, .36, 0, .1, wood("#6e3a20", .1, .36)),
             box(-.25, .25, .5, 1.6, wood("#94522e", 1, .25)), box(-.3, .3, .48, .54, wood("#a9653a", .5, .3)),
             box(-.33, .33, 1.6, 2.16, wood("#8a4b2a", 1.9, .33)), box(-.36, .36, 1.56, 1.62, wood("#a9653a", 1.6, .36)),
             P.Union(box(-.36, .36, 2.12, 2.2), P.Circle(.2).stretch(.8, 1).move_to((0, 2.2, 0)), fill_color=wood("#a9653a", 2.2, .36), **FLAT)]
    glass = box(-.17, .17, .66, 1.48, P.LinearGradient("#1a1210", "#2c1d16", direction=P.DOWN))
    swing = 6.8 * P.DEGREES * X.sin(P.PI * X.time())
    brass = P.RadialGradient(shade("#ffe9a8", (x - .1, 1, z), None, 7), shade("#e0a03c", (x, 1, z), None, 7), shade("#7a4a18", (x, 1, z), None, 5), focus=.45 * P.UL)
    pendulum = P.Layer(P.Line((0, 1.62, 0), (0, .84, 0), stroke_width=2.4, stroke_color=shade("#e8b860", (x, 1, z), None, 6)),
                        P.Circle(.085, fill_color=brass, **FLAT).move_to((0, .84, 0))).rotate(swing, about_point=(0, 1.62, 0))
    face = round_clock(.2, shade("#e2a850", (x, 1.9, z), None, 4), 11, 52, 0, 1.88)
    for dial in face[2:3]:
        dial.set_fill(P.RadialGradient(shade("#fff6dc", (x, 1.9, z), None, 5), shade("#dcc898", (x, 1.9, z), None, 4)))
    frame = P.Difference(box(-.2, .2, .63, 1.51), box(-.165, .165, .665, 1.475), fill_color=wood("#b9733f", 1, .2), **FLAT)
    return P.VGroup(*parts, glass), pendulum, P.VGroup(frame, face)


def oil_lamp():
    """The lamp with its flame at the origin's height over the bench; what shines has a brightness."""
    brass = P.LinearGradient("#5a3210", "#d89a3c", "#ffe2a0", "#a8641e", "#3c200c", direction=P.RIGHT)
    foot = P.VGroup(P.Ellipse(width=.24, height=.07, fill_color=brass, **FLAT).move_to((0, .035, 0)),
                    P.Polygon((-.1, .05, 0), (.1, .05, 0), (.03, .15, 0), (-.03, .15, 0), fill_color=brass, **FLAT),
                    P.Ellipse(width=.24, height=.17, fill_color=brass, **FLAT).move_to((0, .22, 0)),
                    box(-.05, .05, .29, .33, brass))
    glass = P.Union(P.Ellipse(width=.17, height=.24).move_to((0, .44, 0)), P.Polygon((-.05, .45, 0), (.05, .45, 0), (.047, .54, 0), (-.047, .54, 0)), inner_radius=.06,
                    fill_color=P.LinearGradient(("#ffe2b0", .55), ("#ffb050", .12), ("#ffb050", .05), ("#ffb050", .1), ("#fff0d0", .5), direction=P.RIGHT), **FLAT)
    fade = box(-.12, .12, .3, .74, P.LinearGradient({0: ("#ffffff", .62), .4: ("#ffffff", .85), .8: P.WHITE}))
    shine = [P.ArcBetweenPoints((-.062, .4, 0), (-.05, .52, 0), angle=-.5, stroke_width=2.2, stroke_color="#fff6e0", stroke_opacity=.8)]
    tube = P.Polygon((-.047, .53, 0), (.047, .53, 0), (.038, .7, 0), (-.038, .7, 0),  # above the belly: thick glass at both its edges
                     fill_color=P.LinearGradient(("#fff0d0", .62), ("#ffe2b0", .2), ("#ffc880", .09), ("#ffe2b0", .2), ("#fff0d0", .5), direction=P.RIGHT), **FLAT).set_edge(.006)
    shine.append(tube)
    lip = P.Ellipse(width=.077, height=.02, stroke_color="#ffe6bc", stroke_width=1.3, stroke_opacity=.7).move_to((0, .7, 0))
    chimney = P.VGroup(P.Layer(glass, mask=fade), *shine, lip)
    flicker = 1 + .06 * X.sin(9 * X.time()) + .04 * X.sin(23 * X.time() + 1)
    flame = P.Ellipse(width=.05, height=.15, fill_color=P.LinearGradient("#ffb040", "#fff0c0", "#ffd070"), **FLAT).move_to((0, .43, 0))
    flame.stretch(flicker, 1, about_point=(0, .36, 0)).set_brightness(9)
    return foot, flame, chimney


def cat(at):
    x, z = at
    fur = lambda y, half: across("#c98a56", (x, y, z), half, strength=4)
    breath = 1 + .025 * X.sin(1.9 * X.time())
    body = P.Ellipse(width=.62, height=.3, fill_color=fur(.15, .31), **FLAT).move_to((.06, .15, 0)).stretch(breath, 1, about_point=P.ORIGIN)
    head = P.Union(P.Ellipse(width=.24, height=.2).move_to((-.24, .14, 0)), P.Polygon((-.33, .18, 0), (-.325, .3, 0), (-.25, .225, 0)),
                   P.Polygon((-.23, .225, 0), (-.165, .3, 0), (-.15, .18, 0)), inner_radius=.012, fill_color=fur(.15, .12), **FLAT)
    ink = dict(stroke_color=shade("#5a2c18", (x, .1, z), None, 4), stroke_width=1.8)
    eyes = [P.ArcBetweenPoints((a, .145, 0), (a + .05, .145, 0), angle=1.2, **ink) for a in (-.31, -.225)]
    stripes = [P.ArcBetweenPoints((a, .27 - .35 * abs(a - .06) ** 1.6, 0), (a + .04, .12, 0), angle=-.6, **{**ink, "stroke_width": 4, "stroke_opacity": .55}) for a in (0, .09, .18, .26)]
    lit_back = P.Ellipse(width=.62, height=.3).move_to((.06, .15, 0))
    moon = P.Difference(lit_back, lit_back.copy().shift((.012, -.034, 0)), fill_color="#8fb0ff", fill_opacity=.5, stroke_width=0).set_edge(.02).stretch(breath, 1, about_point=P.ORIGIN)
    ear = P.Line((-.325, .295, 0), (-.262, .235, 0), stroke_width=1.6, stroke_color="#8fb0ff", stroke_opacity=.6)
    curl = .5 + .5 * X.sin(.9 * X.time())
    tail = P.CubicBezier((.34, .07, 0), (.2, -.02, 0), (-.05, .0, 0), (-.16, .05, 0), stroke_width=13, stroke_color=shade("#b87a48", (x, .1, z), None, 3))
    tip = P.Circle(.034, fill_color=shade("#e8c090", (x - .2, .1, z), None, 5), **FLAT).move_to((-.17, .05, 0)).shift((0, .012 * curl, 0))
    return P.VGroup(body, *stripes, moon, head, ear, *eyes, tail, tip)


def shelf_things(x, y, z):
    """Books, a jar and a small clock on a shelf."""
    out, at = [], -.6
    for wide, high, color in ((.07, .26, "#a8483a"), (.05, .22, "#4a6a8a"), (.08, .28, "#c8a050"), (.06, .24, "#5a7a4a"), (.05, .27, "#8a4a6a")):
        out.append(box(at, at + wide - .006, 0, high, shade(color, (x + at, y, z), None)))
        out.append(box(at, at + wide - .006, high * .75, high * .8, shade("#e8d8a0", (x + at, y, z), None), fill_opacity=.7))
        at += wide
    jar = P.Union(P.Ellipse(width=.18, height=.24).move_to((.02, .12, 0)), box(-.04, .08, .2, .29), inner_radius=.03, fill_color=across("#a8e0d4", (x, y, z), .1, strength=5), **FLAT)
    small = round_clock(.105, shade("#c88a40", (x + .4, y, z), None, 4), 4, 20, .4, .15)
    small[2].set_fill(shade("#f4e6c0", (x + .4, y, z), None, 3))
    board = box(-.68, .68, -.05, 0, shade("#9a6238", (x, y, z), None))
    under = box(-.64, .64, -.13, -.05, P.LinearGradient(("#000000", .5), ("#000000", 0)))
    return P.VGroup(under, board, *out, jar, small)


def town(floor):
    """What the window shows: a sky, the moon, roofs under snow, and the snow that falls, in three depths."""
    sky = box(-40, 40, -10, 40, P.LinearGradient("#1a2a58", "#4a5e94", "#8a93b8")).stand_on(floor, at=(0, 60), foot=P.ORIGIN, above=0)
    moon = P.Circle(1.15, fill_color="#fff6e0", brightness=3, **FLAT).stand_on(floor, at=(-13.2, 58), foot=P.ORIGIN, above=7.6)
    roofs = []
    for x, wide, high, color in ((-15, 6, 1.0, "#26305a"), (-9.4, 5, 1.9, "#2c376a"), (-3.6, 6, 1.0, "#232c54"), (3, 6, 2.0, "#2a3566"), (9.5, 6, 1.4, "#262f5a")):
        house = P.Polygon((x - wide / 2, -6, 0), (x + wide / 2, -6, 0), (x + wide / 2, high, 0), (x, high + 1.9, 0), (x - wide / 2, high, 0), fill_color=color, **FLAT)
        snow = P.Polygon((x - wide / 2 - .3, high - .1, 0), (x, high + 2.2, 0), (x + wide / 2 + .3, high - .1, 0), (x + wide / 2, high - .3, 0),
                         (x, high + 1.6, 0), (x - wide / 2, high - .3, 0), fill_color="#b8c4ec", **FLAT)
        pane = box(x - .9, x - .3, high - 1.2, high - .4, "#ffc060", brightness=2.2)
        roofs.append(P.VGroup(house, snow, pane))
    roofs = P.VGroup(*roofs).stand_on(floor, at=(0, 30), foot=P.ORIGIN, above=0)
    falling = []
    for z, count, size, speed in ((9.5, 420, .015, .7), (12, 640, .018, .75), (17, 900, .022, .8)):
        high, half = .6 * z + 8 * speed, .55 * z  # enough for the shot: a fall that began again would smear over the frame it does so in
        flakes = [P.Circle(size * rng.uniform(.6, 1.3), fill_color="#eef3ff", fill_opacity=.9, stroke_width=0).move_to((rng.uniform(-half, half), y, 0))
                  for y in rng.uniform(0, high, count)]
        falling.append(P.Layer(*flakes).stand_on(floor, at=(0, z), foot=P.ORIGIN, motion_blur=True,
                                                 above=EYE - .3 * z - X.time() * speed))
    return sky, moon, roofs, *falling


def build():
    scene = P.Scene(fps=24, background="#05060c")
    camera = scene.camera
    camera.set(fov=48 * P.DEGREES)

    # The floor, and what lies on it.
    floor = boards().lay_flat(below=EYE, near=.3)
    rug = P.VGroup(*(P.Ellipse(width=2.3 * k, height=1.5 * k, fill_color=c, **FLAT) for k, c in (
        (1, "#7a2f34"), (.93, "#d9b070"), (.89, "#8f3a3c"), (.6, "#d9b070"), (.57, "#34506a"), (.3, "#c98a50")))).move_to((.95, 4.9, 0)).lay_on(floor)
    slant = lambda x, y: (x + .5 * y, BACK - 1.25 * y, 0)  # where the moon through the window's point falls
    mid, half = (WINDOW["left"] + WINDOW["right"]) / 2, (WINDOW["low"] + WINDOW["high"]) / 2
    panes = [(a + .04, b - .04, c + .04, d - .04) for a, b in ((WINDOW["left"], mid), (mid, WINDOW["right"])) for c, d in ((WINDOW["low"], half), (half, WINDOW["high"]))]
    moonlight = [P.Polygon(slant(a, c), slant(b, c), slant(b, d), slant(a, d), fill_color="#7f9ce8", fill_opacity=.34, stroke_width=0, blend="plus").set_edge(.07).lay_on(floor)
                 for a, b, c, d in panes]
    lamplight = light_on(LAMP[[0, 2]], 2.0, .5).lay_on(floor)
    away = lambda x, z, y=BENCH["top"]: (LAMP[0] + (x - LAMP[0]) * LAMP[1] / (LAMP[1] - y), LAMP[2] + (z - LAMP[2]) * LAMP[1] / (LAMP[1] - y), 0)
    b = BENCH
    corners = [away(x, z) for x, z in ((b["left"], b["near"]), (b["right"], b["near"]), (b["right"], b["far"]), (b["left"], b["far"]))]
    shadow = P.Polygon(*[(min(max(x, LEFT - 1), RIGHT), min(max(z, .4), BACK - .02), 0) for x, z, _ in corners], fill_color="#080612", fill_opacity=.88, stroke_width=0).set_edge(.45).lay_on(floor)
    def cast(x, z, wide, high, dark):
        """The shadow on the boards of what stands at a place: away from the lamp, as long as the lamp is low, softer at its end."""
        way = np.array((x, z)) - LAMP[[0, 2]]
        long = np.linalg.norm(way) * min(high / max(LAMP[1] - high, .25), 1.2)
        a, u = np.arctan2(way[1], way[0]), way / np.linalg.norm(way)
        shape = P.Polygon((-.1, -wide / 2, 0), (long, -wide * .62, 0), (long + .1, 0, 0), (long, wide * .62, 0), (-.1, wide / 2, 0), fill_color="#080510", fill_opacity=dark, stroke_width=0)
        return shape.rotate(a, about_point=P.ORIGIN).shift((x, z, 0)).set_edge([((x, z, 0), .06), ((x + u[0] * long, z + u[1] * long, 0), .4)]).lay_on(floor)

    under_cat = [P.Ellipse(width=.72, height=.24, fill_color="#080510", fill_opacity=.8, stroke_width=0).set_edge(.1).move_to((1.12, 4.72, 0)).lay_on(floor), cast(1.05, 4.74, .5, .3, .72)]
    under_clock = [cast(1.05, 7.2, .6, 1.0, .8)]
    scene.add(floor, rug, lamplight, shadow, *under_cat, *under_clock, *moonlight)

    # The ceiling, and the walls.
    ceiling = P.VGroup(box(LEFT, RIGHT, .3, BACK, "#cdb890"), *(box(LEFT, RIGHT, z, z + .2, P.LinearGradient("#8a5a34", "#5a3820")) for z in np.arange(1.2, BACK, 1.25)))
    scene.add(P.Layer(ceiling, light_on(LAMP[[0, 2]], 1.5, .3), clip=box(LEFT, RIGHT, .3, BACK)).lay_flat(above=TOP - EYE, near=.3))
    for x, turn in ((LEFT, 1), (RIGHT, -1)):  # drawn face on, along the room; the right one from the far end to us
        wall = paper(.4, BACK + .3, high=TOP + .06)
        things = [round_clock(r, c, h, m, z, y) for r, c, h, m, z, y in (
            (.2, "#a8642e", 10, 8, 4.7, 1.75), (.14, "#c89040", 3, 40, 5.35, 2.05), (.24, "#6e4426", 7, 25, 5.85, 1.55), (.13, "#b87840", 1, 15, 4.2, 2.15),
            (.17, "#8a5830", 5, 50, 6.7, 1.95))] if turn > 0 else [box(4.4, 5.5, 0, 2.15, "#8a5532"), box(4.5, 5.4, 0, 2.06, "#6c4026"), box(4.62, 5.28, 1.2, 1.9, "#7d4c2c"),
                                                                 box(4.62, 5.28, .25, 1.0, "#7d4c2c"), P.Circle(.035, fill_color="#e8b850", **FLAT).move_to((4.58, 1.08, 0)), *coat(3.75)]
        light = light_on(LAMP[[2, 1]], 1.9, .42 if turn > 0 else .035)
        night = [] if turn > 0 else [box(5.465, 5.5, 0, 2.15, P.LinearGradient(("#7f9ce8", .4), ("#7f9ce8", .08), direction=P.DOWN))]  # on the door's frame, from the window
        side = P.Layer(wall, *things, light, *night, clip=box(.4, BACK + .3, 0, TOP + .06))
        side.stand_on(floor, at=(x, (.7 + BACK) / 2), foot=((.7 + BACK) / 2, TOP / 2, 0), above=TOP / 2).rotate(90 * P.DEGREES, axis=P.UP)
        scene.add(side)
    hole = box(WINDOW["left"], WINDOW["right"], WINDOW["low"], WINDOW["high"])
    wall = paper(LEFT - .56, RIGHT + .56, high=TOP + .06)
    light = light_on(LAMP[[0, 1]], 2.1, .3)
    seen = P.Difference(box(LEFT - .56, RIGHT + .56, 0, TOP + .06), hole, fill_color=P.WHITE, **FLAT)
    behind = [box(.9, 1.62, 0, 2.38, "#080510", fill_opacity=.7).set_edge(.14)]  # the clock's shadow on the wall, and the shelves'
    behind += [box(1.62, 3.0, y - .3, y - .02, P.LinearGradient(("#080510", .65), ("#080510", 0))) for y in (1.35, 1.9)]
    back = P.Layer(wall, *behind, light, clip=seen).stand_on(floor, at=(0, BACK), foot=P.ORIGIN, above=0)
    timber = shade("#b98a5a", (mid, 1.6, BACK), None, 3)
    bars = [P.Difference(box(WINDOW["left"] - .09, WINDOW["right"] + .09, WINDOW["low"] - .09, WINDOW["high"] + .09), hole, fill_color=timber, **FLAT),
            box(mid - .025, mid + .025, WINDOW["low"], WINDOW["high"], timber), box(WINDOW["left"], WINDOW["right"], half - .025, half + .025, timber),
            box(WINDOW["left"] - .16, WINDOW["right"] + .16, WINDOW["low"] - .14, WINDOW["low"] - .07, shade("#d8a870", (mid, 1, BACK), None, 4))]
    drift = P.Polygon((WINDOW["left"], WINDOW["low"], 0), (WINDOW["left"], WINDOW["low"] + .12, 0), (-1.0, WINDOW["low"] + .05, 0), (-.68, WINDOW["low"] + .07, 0),
                      (-.3, WINDOW["low"] + .03, 0), (WINDOW["right"], WINDOW["low"] + .1, 0), (WINDOW["right"], WINDOW["low"], 0), fill_color="#aebcf0", **FLAT).round_corners(.04)
    window = P.VGroup(drift, *bars).stand_on(floor, at=(0, BACK - .05), foot=P.ORIGIN, above=0)
    scene.add(*town(floor), back, window)

    # The clock at the back, the shelves beside it, the cat on the rug.
    case, pendulum, front = tall_clock((1.05, 7.2))
    for part, z in ((case, 7.22), (pendulum, 7.2), (front, 7.18)):  # what turns as a whole blurs as it swings, if it may
        scene.add(part.stand_on(floor, at=(1.05, z), foot=P.ORIGIN, above=0, motion_blur=part is pendulum or None))
    for y in (1.35, 1.9):
        scene.add(shelf_things(2.15, y, 7.4).stand_on(floor, at=(2.15, 7.4), foot=P.ORIGIN, above=y))
    scene.add(cat((1.05, 4.7)).stand_on(floor, at=(1.05, 4.7), foot=P.ORIGIN))

    # The bench, with a top to lie and stand on.
    top = P.VGroup(box(b["left"], b["right"], b["near"], b["far"], P.LinearGradient("#a8683c", "#b87848", "#9c6036", direction=P.RIGHT, grain=.4)),
                   *(P.Line((b["left"], z, 0), (b["right"], z + .02, 0), stroke_width=1, stroke_color="#6a3c20", stroke_opacity=.6) for z in np.arange(b["near"] + .12, b["far"], .21)))
    plan = P.VGroup(box(-.33, .33, -.23, .23, "#f0e4c4"), P.Circle(.13, stroke_width=1.2, stroke_color="#3a5a8a"), P.Circle(.07, stroke_width=1.2, stroke_color="#3a5a8a").shift((.17, .05, 0)),
                    *(P.Line((-.29, y, 0), (-.18, y, 0), stroke_width=1, stroke_color="#6a5a4a") for y in np.arange(-.15, .16, .05))).rotate(.25).move_to((-.5, 3.14, 0))
    wheels = [wheel(r, n, c).move_to((x, z, 0)) for r, n, c, x, z in (
        (.13, 22, "#f0c060", -1.42, 3.02), (.08, 16, "#e8a848", -1.23, 2.93), (.06, 14, "#d8d0c0", -1.6, 3.2), (.1, 18, "#f4d080", -.32, 3.5), (.045, 12, "#d8c8b0", -.78, 2.92))]
    cup_shadow = P.Ellipse(width=.3, height=.09, fill_color="#1a0c08", fill_opacity=.6, stroke_width=0).set_edge(.05).rotate(.5).move_to((-.4, 3.6, 0))
    foot_of_lamp = P.Ellipse(width=.36, height=.3, fill_color="#1a0c08", fill_opacity=.55, stroke_width=0).set_edge(.12).move_to((LAMP[0], LAMP[2], 0))
    bench = P.Layer(top, plan, *wheels, light_on(LAMP[[0, 2]], .95, .95), foot_of_lamp, cup_shadow, clip=box(b["left"], b["right"], b["near"], b["far"]))
    bench.lay_flat(below=EYE - b["top"], near=b["near"])
    front = P.VGroup(box(b["left"], b["right"], b["top"] - .13, b["top"], "#2c1a18"), box(b["left"], b["right"], b["top"] - .012, b["top"], "#c07a3c"), box(b["left"] + .06, b["left"] + .15, 0, b["top"], "#1e1216"),
                     box(b["right"] - .15, b["right"] - .06, 0, b["top"], "#1e1216")).stand_on(floor, at=(0, b["near"]), foot=P.ORIGIN, above=0)
    scene.add(bench, front)
    foot, flame, chimney = oil_lamp()
    here = dict(at=(LAMP[0], LAMP[2]), foot=P.ORIGIN)
    halo = P.Circle(1.1, fill_color=P.RadialGradient(("#ff9a40", .34), ("#ff8030", .1), ("#ff7020", 0)), blend="plus", **FLAT).stand_on(floor, at=(LAMP[0], LAMP[2] + .02), foot=P.ORIGIN, above=LAMP[1])
    cup = P.VGroup(P.Annulus(inner_radius=.03, outer_radius=.048, fill_color="#4a6a9a", **FLAT).move_to((.058, .052, 0)),
                   P.RoundedRectangle(corner_radius=.02, width=.1, height=.1, fill_color=P.LinearGradient("#dfeaff", "#7d93c4", "#2a3358", direction=P.RIGHT), **FLAT).move_to((0, .05, 0)),
                   P.Ellipse(width=.1, height=.026, fill_color="#3a2018", **FLAT).move_to((0, .1, 0))).stand_on(bench, at=(-.52, 3.55))
    scene.add(halo, foot.stand_on(bench, **here), flame.stand_on(bench, **here), chimney.stand_on(bench, **here), cup)

    # A moth that can't leave the lamp.
    turn = 2.6 * X.time() + .8 * X.sin(1.7 * X.time())
    beat = .35 + .65 * X.abs(X.sin(26 * X.time()))
    wing = lambda s: P.Ellipse(width=.05, height=.032, fill_color="#ffe9c4", **FLAT).rotate(.5 * s).shift((s * .024, .008, 0)).stretch(beat, 0, about_point=P.ORIGIN)
    moth = P.VGroup(wing(-1), wing(1), P.Ellipse(width=.012, height=.036, fill_color="#8a6038", **FLAT)).set_brightness(1.6)
    moth.stand_on(floor, at=(LAMP[0] + .3 * X.cos(turn), LAMP[2] + .2 * X.sin(turn)), foot=P.ORIGIN,
                  above=LAMP[1] + .16 + .1 * X.sin(1.3 * turn))
    scene.add(moth)

    # The door post that we come past.
    post = P.VGroup(box(-1.6, -.56, 0, 3, P.LinearGradient("#08070e", "#0e0a12", "#2a1812", direction=P.RIGHT)), box(-.6, -.56, 0, 3, "#6a3a1c"))
    scene.add(post.stand_on(floor, at=(0, 1.0), foot=P.ORIGIN, above=0))

    camera.set(focus=flame, aperture=.085, bloom=1, bloom_from=1, halation=.6, grain=1, contrast=1.08, saturation=1.05, tint_darks="#28407a", tint=.06)
    go = camera.animate(run_time=8).travel(1.35, aside=.62, up=-.12)
    scene.play(go, camera.animate(run_time=2.6).set(focus=pendulum).at(go.start + 3.4))
    return scene


if __name__ == "__main__":
    P.run(build())
