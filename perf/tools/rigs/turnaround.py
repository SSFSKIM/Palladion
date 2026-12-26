"""The boy of `portrait_painted.py` turns his head all the way: from the front, from three quarters and from the side, each two pictures of an
image model that lie exactly over each other, and one body that stays. A light comes to him in the evening, goes round behind him, and he looks after it.
A development scene."""
from pathlib import Path

import numpy as np

import palladion as P
from palladion import expr as X

HERE, S, D = Path(__file__).parent, 8.2 / 864, P.DEGREES
at = lambda x, y: ((x - 760) * S, (435 - y) * S, 0)  # noqa: E731  (a place in the pictures, 1536 x 864)
near = lambda x0, y0, k, *p: [at(x0 + x / k, y0 + y / k) for x, y in p]  # noqa: E731  (in an enlargement of a part of one)
down, SWAY = P.LinearGradient, P.Spring(2.4, .26)
PAINT = dict(white=down({0: "#b99a86", .35: "#efe0cc", 1: "#f3e6d6"}), shade="#a98672", iris=down({0: "#1c0a08", .5: "#3d1c10", 1: "#8a4a24"}), glow="#9a5a2e", line="#2a120c",
             brow=down("#5a2c14", "#2a120c", direction=P.RIGHT), mouth=down("#3a0f10", "#7a2a22"), teeth=down("#cbb6a2", "#f4e9da"), tongue=down("#d8705e", "#a83c38"))


def view(bald, hair, behind, nape=None, **places):
    """The head from one side: his bald head to below the neck, what is dark behind the strands, the hair at his nape and the hair, which comes after."""
    skull = P.ImageMobject(HERE / bald, crop=(0, 0, 1536, 712), height=712 * S).shift(at(768, 356))
    face = P.Face(skull, neck=at(738, 640), collar=at(738, 712), ink=PAINT, **places)
    face.add(*(P.Ellipse(width=2 * w * S, height=2 * h * S, fill_color="#2c1210", fill_opacity=1, stroke_width=0).move_to(at(x, y)) for x, y, w, h in behind),
             over=1.32, behind=True)
    if nape is not None:
        face.add(P.ImageMobject(HERE / nape, height=864 * S).shift(at(768, 432)), over=1.32, behind=True, loose=SWAY)
    locks = P.ImageMobject(HERE / hair, height=864 * S).shift(at(768, 432))
    return face.add(locks.set_shadow(P.Shadow(atop=True, color="#4a1420", opacity=.55, blur=.09, offset=(-.12, -.2))), over=1.32, loose=SWAY)


def boy_head(**more):
    quarter = view("portrait/bald-painted.png", "turnaround/quarter-hair.png", [(770, 330, 260, 200), (640, 470, 130, 120), (955, 380, 60, 80)],
                   round=(at(780, 420), 460 * S, 600 * S), view=.56, nose=at(935, 490), chin=at(890, 650),
                   eyes={"right": near(680, 290, 1 / .17, (335, 975), (380, 770), (625, 592), (780, 720), (832, 850), (420, 1050), (580, 1093), (760, 1050)),
                         "left": near(680, 290, 1 / .17, (1690, 790), (1668, 660), (1590, 572), (1475, 690), (1425, 900), (1640, 1000), (1545, 1032), (1450, 990))},
                   brows={"right": near(680, 290, 1 / .17, (245, 480), (420, 310), (690, 231), (850, 265), (912, 318)),
                          "left": near(680, 290, 1 / .17, (1805, 400), (1755, 285), (1655, 228), (1545, 268), (1492, 325))},
                   mouth=near(680, 290, 1 / .17, (955, 1548), (1080, 1578), (1200, 1586), (1320, 1572), (1440, 1542)))
    front = view("turnaround/front-bald.png", "turnaround/front-hair.png", [(765, 330, 250, 200), (560, 474, 50, 56), (976, 474, 50, 56), (600, 536, 50, 44), (672, 540, 90, 44), (866, 540, 90, 44), (940, 530, 44, 40)], "turnaround/front-nape.png",
                 round=(at(760, 420), 446 * S, 600 * S), nose=at(784, 495), chin=at(772, 650),
                 eyes={"right": near(560, 300, 4, (268, 575), (305, 470), (445, 392), (588, 432), (645, 565), (308, 658), (452, 720), (592, 680)),
                       "left": near(560, 300, 4, (1465, 560), (1435, 468), (1300, 395), (1165, 440), (1110, 570), (1430, 655), (1290, 720), (1160, 680))},
                 brows={"right": near(560, 300, 4, (190, 282), (300, 188), (428, 160), (545, 180), (622, 228)),
                        "left": near(560, 300, 4, (1560, 305), (1480, 205), (1350, 168), (1220, 190), (1130, 255))},
                 mouth=near(560, 300, 4, (694, 1030), (770, 1053), (888, 1066), (1005, 1053), (1081, 1030)))
    late = view("turnaround/late-bald.png", "turnaround/late-hair.png", [(720, 330, 250, 200), (620, 480, 120, 110)],
                round=(at(727, 420), 530 * S, 600 * S), view=1.07, chin=at(925, 635),
                eyes={"right": near(760, 300, 5, (437, 672), (480, 560), (640, 455), (745, 452), (800, 600), (480, 755), (610, 822), (735, 800)),
                      "left": near(760, 300, 5, (1062, 600), (1058, 530), (1035, 490), (1012, 515), (1000, 600), (1048, 745), (1028, 740), (1008, 690))},
                brows={"right": near(760, 300, 5, (345, 380), (470, 240), (640, 150), (790, 135), (893, 210)),
                       "left": near(760, 300, 5, (1064, 262), (1050, 264), (1034, 272), (1015, 290), (994, 310))},
                mouth=near(760, 300, 5, (795, 1193), (880, 1228), (980, 1244), (1060, 1225), (1100, 1195)))
    side = view("turnaround/side-bald.png", "turnaround/side-hair.png", [(700, 330, 250, 200), (610, 480, 120, 110)],
                round=(at(735, 420), 510 * S, 600 * S), chin=at(925, 632),
                eyes={"right": near(800, 300, 5, (472, 640), (508, 525), (640, 408), (738, 425), (768, 590), (505, 745), (610, 815), (722, 826))},
                brows={"right": near(800, 300, 5, (380, 335), (500, 178), (640, 92), (750, 82), (822, 135))},
                mouth=near(800, 300, 5, (732, 1198), (790, 1225), (850, 1240), (903, 1240)))
    return P.Head(quarter, front, late, side, **more)


def boy_body():
    return P.ImageMobject(HERE / "turnaround/bust.png", height=864 * S).shift(at(768, 432))


# -- the light that flies round him: its places at their seconds, and when it is behind him
FLIGHT = {0: (8.6, 3.2), .9: (5.6, 1.5), 1.5: (4.7, .3), 2.1: (3.5, .2), 2.6: (3.9, 1.2), 3.0: (3.3, 3.0), 3.4: (1.5, 3.3), 3.9: (-.9, 2.0), 4.4: (-3.6, 1.1), 5.2: (-4.9, .1),
          5.85: (-4.3, -.7), 6.35: (-3.3, -.2), 6.72: (-2.55, -.55), 7.05: (-3.5, .3), 7.55: (-3.9, -1.0), 8.1: (-2.4, -2.6), 8.75: (.6, -2.9), 9.3: (3.6, -1.5), 9.85: (5.3, .9), 10.9: (8.8, 3.9)}
BEHIND = 3.0, 4.45


def flight():
    """Its place at the scene's time, a smooth way through the places and a little unsteady, and how much of its light is on him."""
    t, p = np.array(list(FLIGHT)), np.array(list(FLIGHT.values()), float)
    way = np.gradient(p, t, axis=0)
    s = np.linspace(0, t[-1], 437)
    k = np.clip(np.searchsorted(t, s, "right") - 1, 0, len(t) - 2)
    h = t[k + 1] - t[k]
    u = ((s - t[k]) / h)[:, None]
    h = h[:, None]
    at = (1 + 2 * u) * (1 - u) ** 2 * p[k] + u * (1 - u) ** 2 * h * way[k] + u * u * (3 - 2 * u) * p[k + 1] - u * u * (1 - u) * h * way[k + 1]
    at += .09 * np.c_[np.sin(7.3 * s) + .5 * np.sin(12.1 * s + 1), np.cos(8.9 * s) + .5 * np.sin(14.3 * s)]
    lit = np.exp(-((at - (0, -.4)) ** 2).sum(1) / 30)  # how much of its light is on him
    table = X.SampledTable(0, t[-1], np.c_[at, lit])
    return tuple(X.sampled(table, P.time(), i) for i in range(3))


def glow(radius, strength, colour="#ffab42"):
    fall = np.linspace(0, 1, 9)
    return P.Circle(radius, fill_color=P.RadialGradient({float(r): (colour, float(strength * (np.exp(-4.5 * r * r) * (1 - r) ** .7))) for r in fall}), fill_opacity=1, stroke_width=0, blend="screen")


def spark(shown):
    """The light itself: a bright heart in its shine."""
    heart = P.Circle(.085, fill_color="#fff6da", fill_opacity=shown, stroke_width=0)
    return P.VGroup(glow(1.5, .8).set_opacity(shown), glow(.42, 1.0, "#ffd98a").set_opacity(shown), heart)


head = boy_head(alive=1)
x, y, lit = flight()
t = P.time()
hidden = X.where((t > BEHIND[0]) & (t < BEHIND[1]), 1.0, 0.0)
rng = np.random.default_rng(3)

scene = P.Scene(fps=24, background="#14262e")
dusk = P.Rectangle(width=15, height=8.6, fill_color=P.LinearGradient({0: "#16282f", .55: "#24444a", 1: "#3b5a55"}), fill_opacity=1, stroke_width=0)
motes = P.VGroup(*(P.Dot((a + .25 * X.sin(.5 * t + c), b + .18 * X.sin(.7 * t + 2 * c), 0), radius=r, color="#f3d9a0", fill_opacity=.12 + .1 * X.sin(1.3 * t + 5 * c))
                   for a, b, c, r in zip(rng.uniform(-7, 7, 34), rng.uniform(-3.9, 3.9, 34), rng.uniform(0, 6.3, 34), rng.uniform(.012, .04, 34))))
fly = P.VectorizedPoint((x, y, 0))
shine, far, before = glow(6.5, .55, "#e08a3c"), spark(hidden), spark(1 - hidden)
for g in (shine, far, before):
    g.move_to((x, y, 0))
evening = P.Rectangle(width=15, height=8.6, fill_color="#46609c", fill_opacity=.62 - .6 * lit * (1 - .45 * hidden), stroke_width=0, blend="multiply")
scene.add(dusk, shine, motes, far, head, boy_body(), evening, before, fly)

scene.wait(.6)
scene.play(head.animate(run_time=.2).look_at(fly, head=0), P.Act(head, {.2: {"surprised": .6}, .62: {"turn": 1.42, "surprised": 1, "nod": 2 * D}, 1.3: {"turn": 1.5, "surprised": .8, "nod": 0}, 1.7: {"turn": 1.5, "happy": 1, "nod": 1 * D},
                                                                    2.1: {"turn": 1.42, "happy": 1, "nod": 5 * D}, 2.55: {"turn": .95, "amazed": 1, "nod": 15 * D, "tilt": -2 * D}}))
scene.play(head.animate(run_time=.15).look_at(None), P.Act(head, {.35: {"turn": .3, "confused": 1, "nod": 6 * D, "look": (.5, .5)}, .7: {"turn": .08, "confused": 1, "nod": 2 * D, "tilt": 4 * D, "look": (.7, 0)},
                                                                  1.0: {"turn": 0, "confused": 1, "nod": 1 * D, "tilt": 5 * D, "look": (-.7, 0)}, 1.25: {"turn": -.1, "surprised": .8, "tilt": 2 * D, "look": (-1, 0)}}))
scene.play(head.animate(run_time=.1).look_at(fly, head=0), P.Act(head, {.4: {"turn": -1.4, "surprised": 1, "nod": -1 * D, "tilt": 0}, 1.0: {"turn": -1.5, "amazed": 1, "nod": -2 * D}, 1.45: {"turn": -1.5, "happy": 1, "nod": 0},
                                                                        1.75: {"turn": -1.5, "brows": "up", "eyes": "shut", "mouth": "press", "nod": 5 * D}, 2.05: {"turn": -1.42, "laughing": 1, "nod": 8 * D},
                                                                        2.75: {"turn": -1.3, "laughing": 1, "nod": 3 * D}, 3.3: {"turn": -.8, "happy": 1, "nod": -8 * D}, 4.0: {"turn": .1, "happy": 1, "nod": -9 * D},
                                                                        4.6: {"turn": .95, "happy": 1, "nod": -2 * D}, 5.1: {"turn": 1.2, "excited": .8, "nod": 5 * D}, 6.0: {"turn": 1.1, "tender": 1, "nod": 9 * D}}))
scene.wait(.4)

if __name__ == "__main__":
    P.run(scene)
