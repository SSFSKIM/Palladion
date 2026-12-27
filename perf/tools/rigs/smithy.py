"""A boy brings a tray into a smithy. The smith takes the mug from it, drinks and gives it back; then he hoists the lamp on a rope that goes over two
pulleys. Hands take, carry, hand over and put down, two of them on one tray, and two fists round one rope. The drawings are an image model's
(`smithy/`), cut and not otherwise changed; the boy's body is that of `boy.py`. A development scene."""
from pathlib import Path

import numpy as np

import palladion as P
from palladion import expr as X

HERE, D = Path(__file__).parent, P.DEGREES
ART, FLOOR = HERE / "smithy", -2.95


def piece(name, pixel, to, size, turn=0.0):
    """One of the drawings, its pixel `pixel` at `to` and a pixel `size` wide, turned about that; and where its pixels lie."""
    art = P.ImageMobject(ART / f"{name}.webp")
    h, w = art.get_pixel_array().shape[:2]
    at = lambda x, y: (to[0] + (x - pixel[0]) * size, to[1] - (y - pixel[1]) * size, 0)  # noqa: E731
    art.set_height(h * size).move_to(at(w / 2, h / 2)).rotate(turn, about_point=(*to[:2], 0))
    there = lambda x, y: tuple(float(v) for v in P.rotate_vector([a - b for a, b in zip(at(x, y), (*to[:2], 0))], turn) + (*to[:2], 0))  # noqa: E731
    return art, there


# -- the smith, seen from his right side, his feet at 0
U = .00505
leg, LEG = piece("smith-leg", (98, 52), (0, 372 * U), U)
torso, TORSO = piece("smith-torso", (150, 384), (0, 372 * U), U)
skirt, SKIRT = piece("smith-skirt", (100, 12), TORSO(196, 330), U)
head, HEAD = piece("smith-head", (92, 246), TORSO(170, 54), U)
arm, ARM = piece("smith-arm", (87, 64), TORSO(128, 128), 1.2 * U)
wrist = ARM(86, 305)
hand, HAND = piece("smith-hand", (51, 26), wrist, 1.2 * U)
fist, FIST = piece("smith-grip", (36, 32), wrist, 1.44 * U, -32 * D)
lid = P.VGroup(P.Ellipse(width=27 * U, height=38 * U, fill_color="#ee9d68", fill_opacity=1, stroke_width=0).move_to(HEAD(214, 97)),
               P.VMobject(stroke_color="#4a2513", stroke_width=3).set_points_smoothly([HEAD(203, 106), HEAD(213, 112), HEAD(225, 108)]))
far = lambda part: part.copy().fade_to("#2a1a33", .38)  # noqa: E731

smith = P.Rig(profile="right", alive=1, sole=(0, .1, .1),
              joints={"hips": (0, 372 * U), "chest": TORSO(150, 200), "neck": TORSO(170, 54), "head": HEAD(100, 150), "shoulder": TORSO(128, 128), "elbow": ARM(80, 174), "hand": wrist,
                      "hip": LEG(98, 52), "knee": LEG(76, 200), "foot": LEG(82, 372), "toe": LEG(170, 400)},
              chains={"body": "hips chest neck head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot toe"}, sides=("arm", "leg"))
for side, of in (("left", far), ("right", lambda part: part)):
    if side == "right":
        smith.add(of(leg), on="right leg")
        smith.add(skirt, on="hips", name="skirt")
        smith.add(torso, on="body", name="coat")
        smith.add(head, on="neck", name="face")
        smith.add(P.Drawings({"open": P.VGroup(), "shut": lid}), on="neck", name="eyes")
    else:
        smith.add(of(leg), on="left leg")
    smith.add(P.Drawings({"relaxed": of(hand), "fist": of(fist)}), on=f"{side} hand", name=f"{side} hand")
    smith.add(of(arm), on=f"{side} arm")
    smith.hand(f"{side} hand", palm=FIST(92, 72), fingers=FIST(128, 60), holds="fist")

# -- the boy, with other arms: his hand hangs, is closed on something, or lies flat under it
told = (HERE / "boy.py").read_text().split("boy.add(dark(arm)")
body = told[0].replace("__file__", repr(str(HERE / "boy.py")))
rest = told[1].split("\n", 1)[1].split("boy.scale(")[0]
names = {}
shoulder = (.004, .855)
S = .000644
arms = {n: piece(f"boy-arm{k}", px, shoulder, S) for n, k, px in (("relaxed", 1, (79, 80)), ("hold", 2, (79, 80)), ("flat", 3, (79, 80)))}
ARM1 = arms["relaxed"][1]
body = body.replace('"elbow": ARM(30, 176),\n                    "hand": ARM(43, 291), "tip": ARM(47, 388),', f'"elbow": {ARM1(74, 330)[:2]},\n                    "hand": {ARM1(80, 560)[:2]},').replace("elbow hand tip", "elbow hand")
rest = "\n".join(line for line in rest.splitlines() if '"closed": arm' not in line)
exec(compile(body, "boy.py", "exec"), names)
boy = names["boy"]
hold = arms["hold"][1]
boy.add(P.Drawings({n: a.copy().fade_to("#3b2145", .2) for n, (a, _) in arms.items()}), on="left arm", name="left hand")
exec(compile(rest, "boy.py", "exec"), names)
boy.add(P.Drawings({n: a for n, (a, _) in arms.items()}), on="right arm", name="right hand")
for side in ("left", "right"):
    boy.hand(f"{side} hand", palm=hold(118, 590), holds="hold")

# -- the place
scene = P.Scene(fps=24, background="#1b1420")
back = P.ImageMobject(ART / "set1.webp").set_height(8)
table, TABLE = piece("table", (0, 365), (-2.1, FLOOR + .1), .00486)
top = TABLE(0, 11)[1]
tray, TRAY = piece("tray", (295, 108), (0, 0), .0021)
mug, MUG = piece("mug", (113, 184), (0, 0), .0025)
bread, _ = piece("bread", (132, 163), (0, 0), .0021)

smith.shift((-3.1, FLOOR, 0))
boy.scale(2.95, about_point=P.ORIGIN).stretch(-1, 0, about_point=P.ORIGIN).shift((6.6, FLOOR + .22, 0))

GO, STOP = 6.6, -.7
carried = lambda: tuple(boy["chest"].get_center() + (-.78, .02, 0))  # noqa: E731
tray.move_to(carried())
on_tray = lambda x, y: tray.live.get_center() + (x, y, 0)  # noqa: E731
mug.move_to(on_tray(-.27, .19))
bread.move_to(on_tray(.29, .135))

# -- the rope: from the lamp up over two pulleys and down to his hands
AX, BX, PY, R = -2.1, 1.0, 2.98, .19
wheels = P.VGroup(*(piece("pulley", (142, 370), (x, PY), .00142)[0] for x in (AX + R, BX - R)))
lantern, LAMP = piece("lantern", (178, 712), (BX, top), .0016)
ring = LAMP(178, 12)

has = P.ValueTracker(0)                                         # 1 from when both his fists are round the rope
pulls, NEAR, FURTHER = has.value > .5, .95, 1.62
near, further = (smith[f"{side} palm"].live.get_center() for side in ("right", "left"))
rise = X.where(pulls, X.maximum(NEAR - near[1], 0), 0)
flame = P.Polygon(*((LAMP(178 + x, 446 - y)) for x, y in ((0, 0), (-13, 12), (-14, 30), (0, 74), (13, 32), (12, 12))), fill_color="#fff0b8", fill_opacity=1, stroke_width=0, glow=P.Glow(color="#ffb24a", size=.9)).round_corners(.02)
shine = P.Circle(.62, fill_color=P.RadialGradient({0: "#ffd27a", 1: "#ffd27a00"}), fill_opacity=.55, stroke_width=0).move_to(LAMP(178, 400))
hangs = P.VGroup(shine, lantern, flame).shift((0, rise, 0))
at_near = (X.where(pulls, near[0], AX), X.where(pulls, near[1], NEAR), 0)
at_far = (X.where(pulls, further[0], AX), X.where(pulls, further[1], FURTHER), 0)
over = [(BX, PY, 0), (BX, ring[1] + rise, 0)]
bow = lambda x, a, b: [(x + R * np.cos(t), PY + R * np.sin(t), 0) for t in np.linspace(a, b, 7)]  # noqa: E731
line = [(at_near[0], FLOOR + .16, 0), at_near, at_far, (AX, PY, 0), *bow(AX + R, P.PI, P.PI / 2), *bow(BX - R, P.PI / 2, 0), *over]
rope = P.VGroup(*(P.VMobject(stroke_color=c, stroke_width=w).set_points_as_corners(line) for c, w in (("#3a1d14", 13), ("#b47a42", 7.5))))
STEP = .15                                                      # and the turns of its strands, which go along with it
strand = lambda x, y, seen=1.0: P.Line((x - .026, y - .035, 0), (x + .026, y + .035, 0), stroke_color="#5b3019", stroke_width=2.4, stroke_opacity=seen)  # noqa: E731
for k in range(int((PY - FLOOR - .3) / STEP)):
    y = FLOOR + .3 + (k + 1) * STEP - X.mod(rise, STEP)
    rope.add(strand(at_near[0] + (at_far[0] - at_near[0]) * X.clip((y - at_near[1]) / (at_far[1] - at_near[1]), 0, 1)
                    + (AX - at_far[0]) * X.clip((y - at_far[1]) / (PY - at_far[1]), 0, 1), y))
for k in range(int((PY - ring[1]) / STEP)):
    y = PY - (k + 1) * STEP + X.mod(rise, STEP)
    rope.add(strand(BX, y, X.where(y > ring[1] + rise + .05, 1.0, 0.0)))
for k in range(int((BX - AX - 2 * R) / STEP)):
    x = BX - R - k * STEP - X.mod(rise, STEP)
    rope.add(P.Line((x - .035, PY + R - .026, 0), (x + .035, PY + R + .026, 0), stroke_color="#5b3019", stroke_width=2.4))

coil = piece("coil", (246, 190), (AX - .02, FLOOR + .02), .00165)[0]
ground = lambda x, y, w: P.Ellipse(width=w, height=.2, fill_color="#140a12", fill_opacity=.5, stroke_width=0).move_to((x, y, 0)).set_blur(.07)  # noqa: E731
under = P.VGroup(ground(-2.95, FLOOR + .03, 1.5), ground(boy["hips"].live.get_center()[0] - .05, FLOOR + .25, 1.0), ground(-.45, FLOOR + .1, 3.2))
scene.add(back, under, wheels, smith, coil, boy, tray, bread, mug, table, hangs, rope)
rope.set_order(in_front_of=smith["face"])                    # before his apron and his beard, and behind the arm that he reaches past it

R_, L_ = "right hand", "left hand"
smith["right elbow"].bend = smith["left elbow"].bend = -1

# -- the light: the candle's, and what comes in by the door
flicker = 1 + .05 * X.sin(9.1 * X.time()) * X.sin(4.3 * X.time() + 1)
candle = P.Lamp(flame, front=1.5, reach=3.2, strength=1.15 * flicker, color="#ffc878")
door = P.Lamp(direction=(.85, .3, .25), color="#ffb27a", strength=.55)
forge = P.Lamp(direction=(-.9, -.15, .2), color="#ff7434", strength=.5)
for one in (smith, boy, mug, bread, tray, table, coil):
    one.set_light(candle, door, forge, shade="#553b58")

# -- he comes in and puts the tray down
boy.set_pose({R_: {"at": tray, "by": (.2, -.02), "holds": tray}, L_: {"at": tray, "by": (-.25, -.02)}})
boy.set_pose({R_: {"at": "chest", "by": (.27, .0)}, L_: {"at": tray, "by": (-.25, -.02)}})
put = (STOP - .57, top + .097, 0)                    # where the tray comes to stand
frame = scene.camera.frame
scene.play(P.Walk(boy, by=STOP - GO, pace=2.4, stand="drawn"),
           P.Act(smith, {.9: {"head": -3 * D, "chest": 2 * D}, 2.4: {"head": 7 * D, "chest": -3 * D}}),
           frame.animate(rate_func=P.smooth).set(width=10.6).move_to((-1.55, -.55, 0)))
blinks = lambda who, eye, *at: P.Act(who, {u: {eye: how} for t in at for u, how in ((t, "shut"), (t + .13, "open"))}, within=0)  # noqa: E731
drinks, offers = (-2.28, .93), (-1.48, -.16)
scene.play(
    P.Act(boy, {.7: {R_: {"at": put, "holds": None}, L_: {"at": tray, "by": (-.12, -.02)}, "chest": 17 * D, "head": -4 * D, "hips": {"shift": (.02, -.055)}},
                1.35: {R_: {"at": None}, L_: {"at": None}, "chest": 0, "head": 8 * D, "hips": {"shift": (0, 0)}},
                4.1: {R_: {"at": mug, "by": (.05, -.02), "holds": mug}, "chest": 8 * D, "head": 0}}, within=.6),
    P.Act(smith, {1.15: {R_: {"at": mug, "by": (-.1, .0), "with": "fingers", "holds": mug}, "chest": -9 * D, "head": -9 * D},
                  2.0: {R_: {"at": drinks, "turn": 0}, "chest": 1 * D, "head": 2 * D},
                  2.35: {R_: {"at": drinks, "turn": 38 * D}, "chest": 5 * D, "head": 14 * D, "eyes": "shut"},
                  2.95: {R_: {"at": (drinks[0], drinks[1] + .06), "turn": 52 * D}, "chest": 7 * D, "head": 20 * D},
                  3.8: {R_: {"at": offers, "turn": 0}, "chest": -7 * D, "head": -5 * D, "eyes": "open"}}, within=.8),
    blinks(boy, "eye", 1.9, 3.3))

# -- the boy puts the mug back, and the smith hoists the lamp, both fists round the rope
scene.play(
    P.Act(boy, {.75: {R_: {"at": (put[0] - .25, put[1] + .19), "holds": None}, "chest": 28 * D, "head": -8 * D, "hips": {"shift": (.07, -.08)}},
                1.5: {R_: {"at": None}, "chest": 0, "head": 10 * D, "hips": {"shift": (0, 0)}},
                3.4: {"head": 24 * D, "chest": 3 * D}}, within=.7),
    P.Act(smith, {.55: {R_: {"at": None}, "chest": 0, "head": 14 * D},
                  1.5: {R_: {"at": (AX, NEAR), "round": rope}, L_: {"at": (AX, FURTHER), "round": rope}, "chest": 9 * D, "head": 12 * D, "hips": {"shift": (-.22, .0)}},
                  (1.75, 3.1): {R_: {"at": (AX - .12, -.85)}, L_: {"at": (AX - .12, -.17)}, "chest": 8 * D, "head": 8 * D, "hips": {"shift": (-.2, -.26)}},
                  3.9: {"head": 13 * D, "chest": 4 * D}}, within=.75, arc=0),
    P.Act(smith, {1.4: {"breath": {"deep": .8}}, 3.75: {"breath": "sigh"}}), P.Act(boy, {3.3: {"breath": {"gasp": .7}}}),
    P.Act(has, {1.5: 1}, within=0), blinks(boy, "eye", 1.2, 3.0), blinks(smith, "eyes", 1.0, 3.6),
    P.Succession(P.Wait(.3), frame.animate(run_time=3, rate_func=P.smooth).set(width=13.3).move_to((-.4, .05, 0))))
scene.wait(.2)

if __name__ == "__main__":
    P.run(scene)
