"""A small boy looks up, walks, stops, waves and runs out of the picture. His parts are drawings of an image model, traced into
shapes with no change by hand: one arm and one leg, each a whole drawing that bends; a tunic whose hem goes with his knees; hair and
a sash that come after. A development scene."""
import re
from pathlib import Path

import palladion as P

ART, D = Path(__file__).parent / "boy", P.DEGREES


def piece(name, pixel, at, size):
    """One of the drawings, its pixel `pixel` at `at` and a pixel `size` wide; and where its pixels lie."""
    w, h = (int(v) / 3 for v in re.search(r'width="(\d+)" height="(\d+)"', (ART / f"{name}.svg").read_text()).groups())
    there = lambda x, y: (at[0] + (x - pixel[0]) * size, at[1] - (y - pixel[1]) * size, 0)  # noqa: E731
    return P.SVGMobject(ART / f"{name}.svg", height=h * size, page=True).shift(there(w / 2, h / 2)), there


def dark(part):
    """The same limb on his far side."""
    far = part.copy()
    for shape in far.get_family()[1:]:
        if isinstance(shape, P.VMobject):
            shape.set_fill(P.interpolate_color(shape.get_fill_color(), "#3b2145", .3))
    return far


leg, LEG = piece("leg", (59, 35), (0, .52), .0014)
arm, ARM = piece("arm", (36, 39), (.004, .855), .00118)
bare, _ = piece("bare", (36, 39), (.004, .855), .00118)
hand, _ = piece("hand", (87, 178), ARM(43, 291), .00092)
tunic, TUNIC = piece("tunic", (117, 62), (.004, .855), .0018)
tunic.select("#brown-1").set_fill("#c46f36")  # in the armhole is his bare side, not the dark of an empty tunic
belt, BELT = piece("belt", (112, 40), (-.002, .625), .00096)
head, HEAD = piece("head", (98, 205), (0, .955), .00145)
hair, HAIR = piece("hair", (195, 186), HEAD(102, 136), .0013)
sash, SASH = piece("tail", (112, 29), BELT(98, 39), .00112)
end, END = piece("tail2", (53, 16), BELT(98, 39), .00125)
for gap in list(hair.select(".green")):
    gap.set_opacity(0)

line = {f"s{i}": SASH(*p) for i, p in enumerate(((107, 101), (95, 181), (72, 261), (55, 351), (35, 433)))}
short = {f"e{i}": END(*p) for i, p in enumerate(((48, 90), (40, 160), (35, 228)))}
flies = P.Spring(1.9, .24, weight=.8, limit=1.5, air=.85, inertia=.6, bend=.3, flutter=.38, beat=3.4, slower=.93)
boy = P.Rig(profile="right", alive=1, sole=(LEG(41, 363)[1], .039, .097),
            joints={"hips": (0, .54), "chest": (0, .73), "neck": (0, .9), "head": HEAD(98, 190), "shoulder": ARM(36, 39), "elbow": ARM(30, 176),
                    "hand": ARM(43, 291), "tip": ARM(47, 388), "hip": LEG(59, 35), "knee": LEG(50, 181), "foot": LEG(41, 363), "toe": LEG(95, 385),
                    "knot": BELT(98, 39), **line, **short},
            chains={"body": "hips chest neck head", "waist": "hips knot", "sash": ["knot", *line], "end": ["knot", *short],
                    "arm": "chest shoulder elbow hand tip", "leg": "hips hip knee foot toe"},
            sides=("arm", "leg"), loose={"sash": flies, "end": flies.but(frequency=2.2, limit=1.45, beat=4.2)})
boy.mark({"neck band": TUNIC(125, 15), "back shoulder": TUNIC(80, 50), "front shoulder": TUNIC(172, 62), "back": TUNIC(66, 110), "front": TUNIC(172, 120)}, on="chest")
boy.mark({"back waist": TUNIC(62, 190), "front waist": TUNIC(166, 190)}, on={"hips": .6, "chest": .4})
boy.mark({"back hem": TUNIC(18, 288), "mid hem": TUNIC(110, 306), "front hem": TUNIC(204, 292)}, on="hips", loose=P.Spring(4, .5, limit=.2))
boy.mark({"temple": HAIR(232, 152), "ear": HAIR(184, 178), "crown": HAIR(170, 95), "nape": HAIR(150, 215), "brow": HAIR(262, 128)}, on="head")
boy.mark({"top": HAIR(232, 12), "tuft": HAIR(18, 112), "low": HAIR(62, 205), "fringe": HAIR(336, 100), "under": HAIR(168, 272), "left top": HAIR(110, 60)},
         on="head", loose=P.Spring(3, .32))
cloth = ("neck band", "back shoulder", "front shoulder", "back", "front", "back waist", "front waist", "back hem", "mid hem", "front hem")

boy.add(dark(arm), on="left arm", round=(.09, .05))
boy.add(dark(leg), on="left leg", round=(.15, .08))
boy.add(leg, on="right leg", round=(.15, .08))
lid = P.Ellipse(width=.0406, height=.0551, fill_color="#db9355", fill_opacity=1, stroke_width=0).move_to(HEAD(176.5, 105))
boy.add(head, on="head")
boy.add(P.Drawings({"open": P.VGroup(), "shut": lid}), on="head", name="eye")
boy.add(tunic, on=cloth)
boy.add(hair, on=("temple", "ear", "crown", "nape", "brow", "top", "tuft", "low", "fringe", "under", "left top"))
boy.add(end, on="end").add(sash, on="sash").add(belt, on=cloth)
boy.add(P.Drawings({"closed": arm, "open": P.VGroup(bare, hand.rotate(P.PI, about_point=ARM(43, 291)))}), on="right arm", name="right hand", round=(.09, .05))

boy.scale(4.3, about_point=P.ORIGIN).shift(2.95 * P.DOWN + 3 * P.LEFT)
ahead = [boy[f"{side} knee"].live.get_center()[0] - boy["hips"].live.get_center()[0] for side in ("left", "right")]  # the hem goes with his thighs
boy["front hem"].shift(.65 * P.maximum(*ahead) * P.RIGHT)
boy["back hem"].shift(.6 * P.minimum(*ahead) * P.RIGHT)

scene = P.Scene(fps=24, background="#fbf5e6")
ground = P.Rectangle(width=60, height=2.2, fill_color="#f4d7b0", fill_opacity=1, stroke_width=0).move_to((0, -4.05, 0))
scene.add(ground, boy)
scene.camera.frame.set_x(P.Spring(.55, 1).follow(P.minimum(boy["hips"].live.get_center()[0], 14)) + 1.5)
UP = boy.pose({"right shoulder": 106 * D, "right elbow": 46 * D, "right hand": {"turn": 14 * D, "drawing": "open"}, "head": 8 * D})
OUT = UP | {"right shoulder": 100 * D, "right elbow": 2 * D, "right hand": -18 * D, "head": 11 * D}
scene.play(P.Act(boy, {.32: {"head": 12 * D, "chest": 2 * D}, .7: {"head": 2 * D, "chest": -3 * D}}, overlap=0), P.Do(boy["eye"].set, drawing="shut").at(.36),
           P.Do(boy["eye"].set, drawing="open").at(.5))
scene.play(P.Walk(boy, by=13, mood="happy", pace=2.5, stand="easy"))
scene.play(P.Act(boy, {.3: {"chest": -3 * D, "right shoulder": -14 * D, "right elbow": 26 * D}, .63: UP, .82: OUT, 1.04: UP, 1.24: OUT, 1.46: UP, 1.66: OUT,
                       2.25: boy.rest.only("body", "right arm", "right hand") | {"chest": 7 * D, "head": -4 * D}}, overlap=.045))
scene.play(P.Walk(boy, by=27, mood="run", pace=3.7), P.Act(boy, {.3: boy.rest.only("body")}))

if __name__ == "__main__":
    P.run(scene)
