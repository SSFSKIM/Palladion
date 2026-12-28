"""A woman drawn in ink and flat colour from the front, from three quarters, from the side and twice from behind, 45 degrees from one to the next, who turns all
the way: her hair is up in a knot and two locks hang before her ears. A development scene."""
import math

import numpy as np

import palladion as P

K, D = 4.2, P.DEGREES  # how high her head is without its hair
SKIN, INK, HAIR, SHINE, BLUSH, NOSE, GOLD = "#f4c09a", "#3a1a2a", "#b4472b", "#d9713d", "#ea8f72", "#c4644f", "#f2b63c"
COAT, LAPEL, SCARF, FOLD, SHADE = "#1f5560", "#2b6f78", "#f0c25a", "#cf9434", "#dc9a78"


def both(half):
    """A line down one side and up the other."""
    return [*half, *[(-x, y) for x, y in half[::-1] if x]]


# All by how far round she is. The skin: from the crown down the side that is turned from us, round the chin and up the face.
FACE = {0: both([(0, .46), (-.21, .415), (-.345, .25), (-.372, .06), (-.352, -.10), (-.305, -.245), (-.205, -.375), (-.085, -.455), (0, -.472)]),
        45: [(-.02, .46), (-.26, .40), (-.39, .22), (-.40, .02), (-.31, -.16), (-.20, -.325), (-.02, -.44), (.15, -.478), (.255, -.445), (.300, -.365), (.325, -.285), (.352, -.19),
             (.356, -.10), (.327, 0), (.343, .10), (.33, .24), (.20, .41)],
        90: [(-.04, .46), (-.24, .42), (-.40, .28), (-.44, .08), (-.36, -.10), (-.20, -.14), (-.145, -.24), (-.06, -.35), (.09, -.448), (.205, -.478), (.266, -.428), (.258, -.370),
             (.290, -.340), (.279, -.305), (.304, -.276), (.289, -.232), (.343, -.215), (.366, -.182), (.342, -.142), (.292, -.06), (.268, .03), (.290, .16), (.255, .30), (.13, .42)],
        135: [(0, .46), (-.24, .40), (-.38, .20), (-.36, -.05), (-.24, -.22), (-.02, -.30), (.13, -.385), (.235, -.445), (.30, -.41), (.335, -.30), (.363, -.17), (.358, -.07), (.335, .02),
              (.35, .12), (.32, .26), (.20, .41)],
        180: both([(0, .46), (-.21, .415), (-.345, .25), (-.372, .06), (-.35, -.10), (-.30, -.23), (-.20, -.33), (-.10, -.375), (0, -.385)])}
# Her hair, and which of its places are corners.
CAP = {0: ([(-.37, -.02), (-.425, .14), (-.365, .36), (-.2, .50), (0, .54), (.2, .50), (.365, .36), (.425, .14), (.37, -.02), (.31, .13), (.18, .25), (0, .345), (-.18, .25), (-.31, .13)], (0, 8, 11)),
       45: ([(-.12, -.02), (-.17, .035), (-.25, .02), (-.305, -.06), (-.335, -.16), (-.375, -.255), (-.455, -.10), (-.475, .10), (-.40, .36), (-.22, .505), (0, .54), (.19, .50), (.325, .355),
             (.372, .18), (.352, .02), (.328, .14), (.285, .25), (.195, .335), (.08, .26), (-.03, .14)], (0, 5, 14, 17)),
       90: ([(.05, -.02), (0, .03), (-.085, .02), (-.15, -.05), (-.20, -.16), (-.27, -.255), (-.40, -.13), (-.495, .06), (-.465, .30), (-.30, .475), (-.06, .54), (.14, .495), (.265, .375),
             (.315, .235), (.245, .215), (.155, .14), (.09, .06)], (0, 5, 13)),
       135: ([(.335, .03), (.28, .05), (.195, .03), (.15, -.06), (.115, -.17), (.06, -.28), (-.07, -.235), (-.21, -.275), (-.37, -.14), (-.455, .06), (-.42, .30), (-.26, .475), (-.02, .54),
              (.20, .497), (.335, .36), (.388, .17)], (0, 5, 7)),
       180: ([(-.40, -.03), (-.425, .14), (-.365, .36), (-.2, .50), (0, .54), (.2, .50), (.365, .36), (.425, .14), (.40, -.03), (.33, -.16), (.19, -.285), (.09, -.225), (0, -.275), (-.09, -.225),
              (-.19, -.285), (-.33, -.16)], (10, 12, 14))}
KNOT = {0: (0, .575), 45: (-.065, .575), 90: (-.095, .575), 135: (-.075, .555), 180: (0, .54)}
LOCK = {0: [(.275, .16), (.365, .04), (.385, -.12), (.352, -.24), (.372, -.345), (.308, -.25), (.322, -.12), (.315, 0)],
        45: [(-.06, .13), (-.115, .02), (-.135, -.12), (-.105, -.24), (-.14, -.345), (-.055, -.26), (-.065, -.12), (-.045, 0)],
        90: [(.115, .10), (.045, 0), (.025, -.12), (.055, -.24), (.02, -.345), (.105, -.25), (.092, -.12), (.115, 0)],
        135: [(.372, .13), (.335, .02), (.315, -.12), (.345, -.24), (.318, -.33), (.385, -.25), (.382, -.12), (.392, 0)]}
FAR_LOCK = [(.335, .16), (.372, .04), (.392, -.10), (.37, -.20), (.39, -.29), (.348, -.21), (.352, -.10), (.345, .02)]
STRANDS = {0: ([(.02, .36), (.17, .39), (.31, .25)], [(-.02, .36), (-.17, .39), (-.31, .25)], [(.05, .44), (.24, .40), (.385, .16)], [(-.05, .44), (-.24, .40), (-.385, .16)]),
           45: ([(.18, .355), (0, .37), (-.15, .16)], [(.16, .43), (-.12, .43), (-.29, .12)], [(.12, .49), (-.24, .44), (-.41, .06)], [(.215, .36), (.29, .31), (.345, .16)]),
           90: ([(.29, .275), (.12, .30), (-.04, .10)], [(.24, .37), (.0, .39), (-.17, .06)], [(.15, .45), (-.16, .44), (-.32, .02)], [(.05, .50), (-.27, .42), (-.41, .06)]),
           135: ([(.35, .24), (.22, .28), (.08, .0)], [(.28, .38), (.06, .30), (-.06, -.10)], [(-.08, .27), (-.16, .1), (-.17, -.14)], [(-.33, .32), (-.38, .14), (-.33, -.06)]),
           180: ([(.17, .35), (.30, .24), (.28, -.06)], [(-.17, .35), (-.30, .24), (-.28, -.06)], [(.08, .28), (.13, .1), (.10, -.14)], [(-.08, .28), (-.13, .1), (-.10, -.14)])}
#: The light on her hair, from the left before her: it stays as she turns.
GLEAM = {0: [(-.30, .30), (-.24, .40), (-.10, .455), (-.13, .41), (-.23, .335)], 45: [(-.34, .28), (-.28, .39), (-.13, .455), (-.17, .40), (-.27, .33)],
         90: [(-.36, .27), (-.29, .385), (-.14, .455), (-.18, .40), (-.29, .325)], 135: [(-.37, .17), (-.355, .26), (-.32, .32), (-.325, .25), (-.35, .19)],
         180: [(-.35, .24), (-.30, .35), (-.17, .44), (-.21, .385), (-.30, .30)]}
#: Where the middle of an ear, an eye, a cheek is, and half of its width; the mouth, and the nose, which seen from the side is the edge of her face.
EARS = {0: ((-.392, .05), (.392, .05)), 45: ((-.225, .055),), 90: ((-.08, .058),), 135: ((.225, .05),), 180: ((-.392, .05), (.392, .05))}
EYES = {0: {"right": (-.165, .078), "left": (.165, .078)}, 45: {"right": (.045, .072), "left": (.256, .046)}, 90: {"right": (.185, .046)}}
CHEEKS = {0: ((-.235, .062), (.235, .062)), 45: ((-.045, .062), (.292, .030)), 90: ((.118, .055),)}
MOUTHS = {0: [(-.078, -.300), (0, -.318), (.078, -.300)], 45: [(.10, -.303), (.18, -.320), (.243, -.300)], 90: [(.182, -.298), (.235, -.310), (.279, -.305)]}
NOSES = {0: [(.006, -.170), (.030, -.206), (-.006, -.218)], 45: [(.215, -.145), (.258, -.200), (.212, -.218)]}
EYE = (-1, -.25), (-.84, .42), (-.08, 1), (.72, .66), (1, .02), (-.70, -.76), (-.02, -1), (.72, -.74)
BROW = (-1, -.012), (-.4, .016), (.2, .022), (.7, .010), (1, -.004)


def at(places):
    return [np.array([K * x, K * y, 0]) for x, y in places]


def shape(places, corners=(), colour=SKIN, line=5.5):
    """A closed outline through places, round but at the `corners`."""
    p, m, ends = at(places), P.VMobject(fill_color=colour, fill_opacity=1, stroke_color=INK, stroke_width=line), sorted(corners) or [0]
    for i, a in enumerate(ends):
        run = p[a:ends[i + 1] + 1] if i + 1 < len(ends) else [*p[a:], *p[:ends[0] + 1]]
        m.append_points(P.VMobject().set_points_smoothly(run).points)
    return m


def oval(x, y, wide, high, colour=SKIN, line=5.5, opacity=1):
    return P.Ellipse(width=2 * wide * K, height=2 * high * K, fill_color=colour, fill_opacity=opacity, stroke_color=INK, stroke_width=line).move_to((K * x, K * y, 0))


def strand(places, colour=INK, wide=3.5):
    return P.VMobject(stroke_color=colour, stroke_width=wide, fill_opacity=0).set_points_smoothly(at(places))


def knot(v):
    x, y = KNOT[v]
    turns = [[(-.13, .02), (-.03, .10), (.10, .06)], [(-.10, -.07), (.03, -.02), (.12, -.04)]]
    return [oval(x, y, .165, .155, HAIR), shape([(x + a, y + b) for a, b in ((-.125, .03), (-.085, .095), (-.01, .125), (-.03, .09), (-.09, .045))], (), SHINE, 0),
            *(strand([(x + a, y + b) for a, b in t]) for t in turns)]


def view(v: int) -> P.Face:
    """How she is drawn from there."""
    hung = [m for x, w in EARS[v] for m in (oval(x, -.09, w, .082), oval(x * 1.01, -.195, .017, .017, GOLD, 3))]
    cheeks = [oval(x, -.205, w, .036, BLUSH, 0, .75) for x, w in CHEEKS.get(v, ())]
    face = shape(FACE[v])
    art = [*([*hung, face] if v in (0, 180) else [face, *hung]), *cheeks, *([strand(NOSES[v], NOSE, 5)] if v in NOSES else [])]
    out, more = {"right": 1, "left": -1}, {}
    if v in EYES:
        more = dict(eyes={s: [(K * (x + out[s] * w * a), K * (.085 * b - .068)) for a, b in EYE] for s, (x, w) in EYES[v].items()},
                    brows={s: [(K * (x + out[s] * 1.15 * w * a), K * (.075 + b)) for a, b in BROW] for s, (x, w) in EYES[v].items()},
                    mouth=[(K * x, K * y) for x, y in MOUTHS[v]], ink={"line": INK, "iris": "#2f7a6b", "glow": "#59b394", "white": "#fffaf0", "shade": "#e6d3c8", "mouth": "#7a2338"})
    if v in NOSES:
        more["nose"] = K * NOSES[v][1][0], K * NOSES[v][1][1]
    turned = math.sin(v * D)
    f = P.Face(P.VGroup(*art), round=((-.02 * K * turned, 0), .78 * K, 1.1 * K), view=v * D, neck=(0, -.34 * K), chin=(K * {0: 0, 45: .15, 90: .205, 135: .235, 180: 0}[v], -.45 * K), **more)
    locks = [shape(LOCK[v], (0, 4), HAIR)] if v in LOCK else []
    if v == 0:
        locks.append(locks[0].copy().flip(about_point=P.ORIGIN))
    if v == 45:
        locks.insert(0, shape(FAR_LOCK, (0, 4), HAIR))
    cap = [shape(*CAP[v], HAIR), shape(GLEAM[v], (), SHINE, 0), *map(strand, STRANDS[v])]
    hair = [*cap, *locks, *knot(v)] if v >= 135 else [*knot(v), *cap, *locks]
    return f.add(P.VGroup(*hair), over=1.15, loose=P.Spring(2.6, .3), lined=False)


def bust() -> P.VGroup:
    neck = shape([(-.12, -.08), (.12, -.08), (.105, -.46), (.13, -.60), (.30, -.72), (-.30, -.72), (-.13, -.60), (-.105, -.46)], (0, 1, 4, 5))
    shade = shape([(-.115, -.10), (.115, -.10), (.104, -.50), (.0, -.565), (-.104, -.50)], (0, 1, 2, 4), SHADE, 0)
    coat = shape([(-.16, -.645), (.16, -.645), (.36, -.72), (.475, -.84), (.50, -1.05), (-.50, -1.05), (-.475, -.84), (-.36, -.72)], (0, 1, 4, 5), COAT)
    lapels = [shape([(s * x, y) for x, y in ((.10, -.66), (.24, -.70), (.27, -.84), (.13, -.99), (.03, -1.05), (.02, -.86))], (0, 1, 2, 4), LAPEL) for s in (-1, 1)]
    tail = shape([(.055, -.72), (.155, -.71), (.185, -.86), (.17, -1.0), (.065, -.99), (.075, -.85)], (0, 1, 3, 4), SCARF)
    loop = shape([(-.185, -.60), (-.10, -.585), (0, -.60), (.10, -.585), (.185, -.60), (.205, -.68), (.14, -.755), (0, -.785), (-.14, -.755), (-.205, -.68)], (), SCARF)
    folds = [strand(p, FOLD, 4) for p in ([(-.16, -.655), (-.02, -.705), (.15, -.66)], [(-.10, -.725), (.02, -.745), (.12, -.715)], [(.115, -.80), (.125, -.88), (.115, -.95)])]
    return P.VGroup(neck, shade, coat, *lapels, tail, loop, *folds)


def head(**more) -> P.Head:
    return P.Head(*(view(v) for v in FACE), body=bust(), collar=(0, -.60 * K), **more)


# -- all the way round, and slowly back with a stop in the middle of each change of view
if __name__ != "drawn_head":
    woman = head(alive=1).shift((0, .55, 0))
    scene = P.Scene(fps=24, background="#f3e3c8")
    scene.add(woman)
    woman.set(turn=0)
    scene.play(P.Act(woman, {(0, 4.5): {"turn": 2 * math.pi, "happy": .8}}))
    for change in sorted((m[0] for m in woman._met if m[0] > 0), reverse=True):
        scene.play(P.Act(woman, {(0, 1.0): {"turn": change + 2 * math.pi, "nod": .1}}))
        scene.wait(.5)
    scene.play(P.Act(woman, {.6: {"turn": 2 * math.pi, "surprised": .8, "nod": 0}}))
    scene.wait(.4)

if __name__ == "__main__":
    P.run(scene)
