"""A head that is drawn in shapes from the front, from three quarters, from the side and twice from behind, 45 degrees from one to the next, and turns all the
way: the same places round its outline and that of its hair in the first three, other strands in each. A development scene."""
import math

import numpy as np
from head_shapes import FACE, HAIR, V

import palladion as P

K = 4.2  # how high it is
SKIN, INK, BROWN, BLUSH = "#f0b98a", "#3a1a1e", "#8e3a24", "#e88a6a"
EYE = (-1, -.25), (-.84, .42), (-.08, 1), (.72, .66), (1, .02), (-.70, -.76), (-.02, -1), (.72, -.74)
BROW = (-1, -.01), (-.4, .015), (.2, .022), (.7, .012), (1, 0)
STRANDS = ([(-.1, .55), (-.25, .3), (-.40, -.05)], [(.06, .55), (.2, .35), (.38, -.05)], [(0, .54), (-.02, .42), (.02, .35)]), \
          ([(-.1, .55), (-.3, .3), (-.42, -.1)], [(.06, .52), (.18, .44), (.29, .36)], [(-.05, .54), (-.14, .3), (-.2, .05)]), \
          ([(-.1, .55), (-.38, .25), (-.47, -.1)], [(-.02, .54), (-.2, .2), (-.28, -.2)], [(.05, .52), (.18, .42), (.30, .24)])
BEHIND = [(0, .56), (-.30, .47), (-.44, .20), (-.46, -.12), (-.38, -.36), (-.2, -.30), (0, -.38), (.2, -.30), (.38, -.36), (.46, -.12), (.44, .20), (.30, .47)]
#: And from three quarters behind, where the cheek is seen past the hair.
CHEEK = [(0, .50), (-.28, .43), (-.42, .20), (-.40, -.10), (-.25, -.30), (-.05, -.38), (.14, -.44), (.25, -.39), (.32, -.24), (.35, -.08), (.35, .08), (.35, .22), (.24, .43)]
PAST = [(-.02, .56), (-.33, .48), (-.50, .20), (-.51, -.12), (-.44, -.37), (-.2, -.31), (.06, -.37), (.17, -.28), (.21, -.05), (.28, .12), (.36, .24), (.36, .36), (.22, .50)]
#: From each side: where the middle of an eye is and half of its width, the mouth, the nose, and the middle and half of the width of the ears and the cheeks.
EYES = {"right": (-.155, .062), "left": (.155, .062)}, {"right": (.045, .058), "left": (.268, .036)}, {"right": (.20, .036)}
MOUTHS = [(-.085, -.27), (0, -.295), (.085, -.27)], [(.105, -.275), (.175, -.295), (.235, -.27)], [(.20, -.27), (.24, -.28), (.28, -.275)]
NOSES = [(-.012, -.10), (.026, -.145), (-.012, -.165)], [(.20, -.10), (.245, -.145), (.20, -.165)], None
EARS = ((-.39, .05), (.39, .05)), ((-.24, .055),), ((-.08, .06),)
CHEEKS = ((-.23, .07), (.23, .07)), ((-.03, .07), (.28, .035)), ((.13, .055),)


def at(places):
    return [np.array([K * x, K * y, 0]) for x, y in places]


def shape(places, corners=(), **style):
    """A closed outline through places, round but at the `corners`."""
    p, m, ends = at(places), P.VMobject(fill_opacity=1, stroke_color=INK, **style), sorted(corners) or [0]
    for i, a in enumerate(ends):
        run = p[a:ends[i + 1] + 1] if i + 1 < len(ends) else [*p[a:], *p[:ends[0] + 1]]
        m.append_points(P.VMobject().set_points_smoothly(run).points)
    return m


def oval(x, y, wide, high, colour, line=5, opacity=1):
    return P.Ellipse(width=wide * K, height=high * K, fill_color=colour, fill_opacity=opacity, stroke_color=INK, stroke_width=line).move_to((K * x, K * y, 0))


def strand(places, colour=INK, wide=4):
    return P.VMobject(stroke_color=colour, stroke_width=wide, fill_opacity=0).set_points_smoothly(at(places))


def view(i: int) -> P.Face:
    """From the front, from three quarters and from the side."""
    face, nose = shape(FACE[V[i]], fill_color=SKIN, stroke_width=6), NOSES[i]
    ears = [oval(x, -.05, 2 * w, .17, SKIN) for x, w in EARS[i]]
    cheeks = [oval(x, -.185, 2 * w, .075, BLUSH, 0, .8) for x, w in CHEEKS[i]]
    art = P.VGroup(*([*ears, face] if i == 0 else [face, *ears]), *cheeks, *([strand(nose, "#c9705c", 5)] if nose else []))
    out = {"right": 1, "left": -1}
    f = P.Face(art, round=((-.03 * K * i, 0), .8 * K, 1.2 * K), view=V[i], neck=(-.03 * K * (i > 0), -.36 * K), chin=(K * (0, .11, .17)[i], -.455 * K),
               eyes={s: [(K * (x + out[s] * w * a), K * (.075 * b - .035)) for a, b in EYE] for s, (x, w) in EYES[i].items()},
               brows={s: [(K * (x + out[s] * 1.2 * w * a), K * (.11 + b)) for a, b in BROW] for s, (x, w) in EYES[i].items()},
               mouth=[(K * x, K * y) for x, y in MOUTHS[i]], **{"nose": (K * nose[1][0], K * nose[1][1])} if nose else {})
    hair = P.VGroup(shape(HAIR[V[i]], (4, 12), fill_color=BROWN, stroke_width=6), *map(strand, STRANDS[i]))
    return f.add(hair, over=1.2, loose=P.Spring(2.4, .3))


def back() -> P.Face:
    skull = P.VGroup(oval(-.39, -.05, .11, .17, SKIN), oval(.39, -.05, .11, .17, SKIN), oval(0, 0, .76, .96, SKIN, 6))
    strands = [(-.05, .55), (-.2, .2), (-.24, -.25)], [(.05, .55), (.2, .2), (.24, -.25)], [(0, .5), (.02, .1), (0, -.3)]
    hair = P.VGroup(shape(BEHIND, (4, 6, 8), fill_color=BROWN, stroke_width=6), *map(strand, strands))
    f = P.Face(skull, round=((0, 0), .8 * K, 1.2 * K), view=math.pi, neck=(0, -.36 * K), chin=(0, -.42 * K))
    return f.add(hair, over=1.2, loose=P.Spring(2.4, .3), lined=False)


def quarter_back() -> P.Face:
    strands = [(-.08, .55), (-.3, .25), (-.36, -.25)], [(.0, .55), (-.05, .2), (-.12, -.25)], [(.08, .54), (.16, .3), (.12, .05)]
    f = P.Face(shape(CHEEK, fill_color=SKIN, stroke_width=6), round=((-.03 * K, 0), .8 * K, 1.2 * K), view=3 * math.pi / 4, neck=(-.03 * K, -.36 * K), chin=(.1 * K, -.42 * K))
    return f.add(P.VGroup(shape(PAST, (4, 6), fill_color=BROWN, stroke_width=6), *map(strand, strands)), over=1.2, loose=P.Spring(2.4, .3), lined=False)


def head(**more) -> P.Head:
    neck = P.Polygon(*at([(-.12, -.3), (.1, -.3), (.12, -.6), (.42, -.72), (.42, -.95), (-.42, -.95), (-.42, -.72), (-.14, -.6)]), fill_color=SKIN, fill_opacity=1,
                     stroke_color=INK, stroke_width=6)
    return P.Head(*map(view, range(3)), quarter_back(), back(), body=neck, collar=(0, -.62 * K), **more)


# -- all the way round, and slowly back with a stop in the middle of each change of view
if __name__ != "drawn_head":
    boy = head(alive=1).shift((0, .6, 0))
    scene = P.Scene(fps=24, background="#f6dcb8")
    scene.add(boy)
    boy.set(turn=0)
    scene.play(P.Act(boy, {4.5: {"turn": 2 * math.pi, "happy": .8}}))
    for change in sorted((m[0] for m in boy._met if m[0] > 0), reverse=True):
        scene.play(P.Act(boy, {1.0: {"turn": change + 2 * math.pi, "nod": .1}}))
        scene.wait(.5)
    scene.play(P.Act(boy, {.6: {"turn": 2 * math.pi, "surprised": .8, "nod": 0}}))
    scene.wait(.4)

if __name__ == "__main__":
    P.run(scene)
