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


face = boy_face(alive=1)
scene = P.Scene(fps=24, background="#cce0db")
scene.add(face)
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
