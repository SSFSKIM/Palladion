"""The boy's face, close: he looks about, sees something, and goes through ten expressions. His head without its features, and his hair,
are two pictures of an image model that lie exactly over each other, traced into shapes; the features are `P.Face`'s, laid at places
read off a third picture of him. A development scene."""
from pathlib import Path

import palladion as P

ART, S, D = Path(__file__).parent / "portrait", 8.2 / 864, P.DEGREES
at = lambda x, y: ((x - 760) * S, (435 - y) * S, 0)  # noqa: E731  (a place in the pictures, 1536 x 864)
near = lambda *p: [at(680 + .17 * x, 290 + .17 * y) for x, y in p]  # noqa: E731  (in an enlargement of the features)


def drawing(name):
    return P.SVGMobject(ART / f"{name}.svg", height=864 * S, page=True).shift(at(768, 432))


def boy_face(**more):
    gap = [P.Ellipse(width=2 * w * S, height=2 * h * S, fill_color="#341203", fill_opacity=1, stroke_width=0).move_to(at(x, y))
           for x, y, w, h in ((770, 330, 270, 210), (645, 480, 165, 142), (985, 400, 60, 95))]  # what one sees between the strands
    face = P.Face(drawing("bald"), round=(at(780, 420), 460 * S, 600 * S), view=.56, nose=at(935, 490), neck=at(765, 640), collar=at(770, 755), chin=at(890, 650),
                  eyes={"right": near((335, 975), (380, 770), (625, 592), (780, 720), (832, 850), (420, 1050), (580, 1093), (760, 1050)),
                        "left": near((1690, 790), (1668, 660), (1590, 572), (1475, 690), (1425, 900), (1640, 1000), (1545, 1032), (1450, 990))},
                  brows={"right": near((245, 480), (420, 310), (690, 231), (850, 265), (912, 318)),
                         "left": near((1805, 400), (1755, 285), (1655, 228), (1545, 268), (1492, 325))},
                  mouth=near((955, 1548), (1080, 1578), (1200, 1586), (1320, 1572), (1440, 1542)), **more)
    face.add(*gap, over=1.32, behind=True)
    return face.add(drawing("hair"), over=1.32, loose=P.Spring(2.4, .26))


#: His right hand in eight drawings, by the places they have in common, in cells of 400 x 485: the arm's end and the wrist, left and
#: right, the palm's sides, the crotch of the thumb, and the tips from the little finger to the thumb (of a curled one its bend).
SPOTS = ("arm l", "arm r", "wrist l", "wrist r", "side l", "side r", "crotch", "little", "ring", "middle", "index", "thumb")
HANDS = {"loose": [(143, 480), (254, 480), (147, 372), (252, 372), (110, 260), (262, 235), (277, 272), (150, 198), (195, 148), (245, 118), (290, 172), (345, 228)],
         "spread": [(145, 480), (255, 480), (148, 372), (256, 370), (112, 255), (270, 205), (285, 255), (40, 180), (95, 95), (188, 50), (285, 80), (375, 228)],
         "flat": [(143, 480), (253, 480), (145, 370), (255, 370), (110, 250), (280, 195), (272, 282), (130, 115), (170, 68), (212, 45), (255, 75), (325, 200)],
         "fist": [(142, 480), (258, 480), (145, 372), (257, 372), (97, 270), (297, 215), None, (120, 208), (150, 180), (212, 160), (270, 157), (212, 238)],
         "point": [(145, 480), (256, 480), (148, 370), (257, 370), (102, 280), (262, 215), None, (125, 235), (148, 203), (195, 170), (218, 50), (210, 243)],
         "two": [(145, 480), (255, 480), (148, 370), (256, 370), (110, 280), (264, 215), None, (135, 235), (172, 195), (158, 63), (275, 65), (200, 255)],
         "thumb": [(144, 480), (250, 480), (148, 370), (250, 370), (117, 285), (292, 260), None, None, None, None, None, (250, 90)],
         "pinch": [(143, 480), (257, 480), (145, 370), (255, 370), (100, 260), (235, 215), (255, 255), (40, 185), (90, 95), (180, 55), (295, 175), (305, 195)]}
WRIST, HAND = (420, 450), .72  # where the wrist is drawn, in the pictures, and how large a cell is there
cell = lambda x, y: at(WRIST[0] + (x - 200) * HAND, WRIST[1] + (y - 392) * HAND)  # noqa: E731


def boy_arm():
    """An arm that comes up from below the picture, and the hand's eight drawings along it: the wrist bends in them as in the arm."""
    arm = P.Rig(joints={"shoulder": at(420, 1080), "elbow": at(420, 880), "hand": at(*WRIST), "fingers": at(420, 250)}, chains={"arm": "shoulder elbow hand fingers"})
    strip = lambda a, b, c, d, colour: P.Polygon(cell(a, 470), cell(b, 470), cell(d, 1000), cell(c, 1000), fill_color=colour, fill_opacity=1, stroke_width=0)  # noqa: E731
    arm.add(P.VGroup(strip(140, 256, 116, 290, "#3a1a08"), strip(148, 250, 124, 284, "#e89050"), strip(148, 166, 124, 156, "#a85a2c"), strip(241, 250, 272, 284, "#fcc890")), on="arm")
    hands = P.Drawings({n: P.SVGMobject(ART / f"hand-{n}.svg", height=485 * HAND * S, page=True).shift(cell(200, 242.5)) for n in HANDS},
                       marks={n: {m: cell(*p) for m, p in zip(SPOTS, places) if p} for n, places in HANDS.items()})
    return arm.add(hands, on="arm", name="hand")


face = boy_face(alive=1)
scene = P.Scene(fps=24, background="#cce0db")
scene.add(face, arm := boy_arm())
bird = P.VectorizedPoint((9, 1.5, 0))
scene.wait(.6)
scene.play(face.animate(run_time=.5).look_at(bird))
scene.play(P.Act(face, {.25: "suspicious", 1.5: "suspicious", 1.65: {"surprised": 1, "nod": 5 * D}, 2.6: {"surprised": 1, "nod": 3 * D}, 2.8: {"happy": 1, "nod": -1 * D},
                        3.5: "happy", 3.7: {"laughing": 1, "nod": 9 * D, "tilt": -4 * D}, 5: {"laughing": 1, "nod": 7 * D, "tilt": -3 * D}, 5.5: "content"}))
scene.play(face.animate(run_time=.6).look_at(at(1000, 1500)))
scene.play(P.Act(face, {.6: {"sad": 1, "nod": -9 * D, "tilt": 3 * D}, 1.7: {"sad": 1, "nod": -10 * D, "tilt": 4 * D}}))
scene.play(face.animate(run_time=.25).look_at(bird), P.Act(face, {.2: {"angry": 1, "nod": -4 * D, "tilt": -2 * D}, 1.4: {"angry": 1, "nod": -6 * D, "tilt": -3 * D},
                                                                 1.6: {"afraid": 1, "nod": 3 * D, "tilt": 3 * D}, 2.8: {"afraid": 1, "nod": 2 * D, "tilt": 2 * D}}))
scene.play(face.animate(run_time=.5).look_at(None), P.Act(face, {.6: {"sleepy": 1, "nod": 8 * D, "tilt": -4 * D}, 1.8: {"sleepy": 1, "nod": 6 * D, "tilt": -3 * D},
                                                                2.2: {"content": 1, "turn": -.3, "nod": 0, "tilt": 2 * D, "look": (-.6, 0)}}))
scene.wait(.8)

if __name__ == "__main__":
    P.run(scene)
