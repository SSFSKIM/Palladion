"""An old scholar reads by lamplight in a library at night. He stops; he sees something; he takes the lamp and turns to the window.
The shot of the study "cinematic 2D" (`s2_scholar`) in the engine's own words, from the study's drawings and painted plates (`scholar_shot/`).
A development scene."""
import json
from pathlib import Path

import numpy as np

import palladion as P
from palladion import expr as X

ART, D, PX = Path(__file__).parent / "scholar_shot", P.DEGREES, 135  # PX: the layout's pixels, 1920 by 1080, in a unit of the scene
at = lambda x, y: np.array(((x - 960) / PX, (540 - y) / PX, 0))  # noqa: E731
flat = dict(fill_opacity=1, stroke_width=0)


def drawing(name, pixel, to, size=1.0):
    """A drawing of 1536 by 864 pixels, its `pixel` at `to` in the layout, `size` as large; and where any of its pixels then is."""
    sx, sy = np.broadcast_to(size, 2)
    there = lambda x, y: at(to[0] + (x - pixel[0]) * sx, to[1] + (y - pixel[1]) * sy)  # noqa: E731
    art = P.SVGMobject(ART / f"{name}.svg", height=864 / PX, page=True)
    return art.stretch(sx, 0, about_point=P.ORIGIN).stretch(sy, 1, about_point=P.ORIGIN).shift(there(768, 432)), there


# -- his body: leaning on the table, half way up, upright, and stepped towards the window
body_notes, bodies, marks = json.loads((ART / "body.json").read_text())["views"], {}, {}
for name, view, move, narrow in (("lean", "lean", 0, 1), ("half", "half", 0, 1), ("up", "up", 0, 1), ("turned", "up", 116, .95)):
    v = body_notes[view]
    bodies[name], there = drawing(view, v["pixel"], (v["to"][0] + move, v["to"][1]), (v["size"][0] * narrow, v["size"][1]))
    marks[name] = {m: there(*p) for m, p in v["marks"].items()}
body = P.Drawings(bodies, along={"rise": (0, 1, 2, 3)}, marks=marks,
                  loose={("slT", "slB", "slO", "clL", "pit"): P.Spring(2.3, .33), ("crook", "rsT", "rsO", "rsB", "diagM", "diagB"): P.Spring(2.0, .36)})
on_body = lambda *names: P.interpolate(body[names[0]].live.get_center(), body[names[1]].live.get_center(), .5)  # noqa: E731

# -- his head: five drawings along its turn, on a beard that hangs loose
head_notes, LOW = json.loads((Path(__file__).parent / "scholar_marks.json").read_text()), (964, 716)
EYES = {"reading": ((116, 329, 16, 20), (184, 316, 24.5, 22.5)), "half raised": ((672, 266, 20, 26), (751, 266, 24, 26)), "front, turned left": ((555, 273, 21.8, 23.5), (626, 273, 19.5, 23)),
        "front, turned right": ((930, 272, 21.8, 23.5), (1003, 272, 20.3, 23.5)), "three-quarter right": ((1375, 253, 21.8, 25), (1427, 241, 13.6, 20.5))}  # middle, half width and height
heads, marks = {}, {}
for v in head_notes["views"]:
    size = v["size_against_others"] * {"reading": .955, "half raised": .92}.get(v["name"], .875)
    sheet, there = drawing({"s2_heads4": "heads", "s2_headmid": "head-half"}[v["picture"]], v["marks"]["jaw"], LOW, size)
    xs = [p[0] for p in v["marks"].values()]
    box = P.Rectangle(width=(max(xs) - min(xs) + 50) * size / PX, height=864 * size / PX).move_to(there((min(xs) + max(xs)) / 2, 432))
    art = P.VGroup(*(s for s in sheet.select(inside=box) if s.width < 400 * size / PX))
    marks[v["name"]] = {m: there(*p) for m, p in v["marks"].items() if m not in ("jaw", "eyL", "eyR")}
    for side, (x, y, rx, ry) in zip("LR", EYES[v["name"]]):  # his eyes are drawn below, on places of their own: the drawing gives them up
        marks[v["name"]] |= {f"eye{side} {n}": there(x + a * rx, y + b * ry) for n, a, b in (("l", -1, 0), ("r", 1, 0), ("t", 0, -1), ("b", 0, 1))}
        white = P.Ellipse(width=2.7 * rx * size / PX, height=2.7 * ry * size / PX).move_to(there(x, y))
        art = P.VGroup(*(s for s in art if np.linalg.norm(s.get_center() - white.get_center()) > .7 * ry * size / PX or s.width > white.width or s.height > white.height))
    heads[v["name"]] = art
face = P.Drawings(heads, along={"turn": [v["at"] for v in head_notes["views"]]}, marks=marks, unseen={v["name"]: v["unseen"] for v in head_notes["views"]})

# -- where his head is, and, as places that are only numbers, how he looks
man = P.Rig(joints={"man": at(960, 905)})
man.mark({"head": at(*LOW), "gaze": (0, 0), "lids": (0, 0), "brows": (0, 0), "pupils": (0, 0)}, on="man")
says = lambda n, k: man[n].live.get_center()[k] - man[n].get_center()[k]  # noqa: E731
for m, much in {"bLm": 1.05, "bLi": .9, "bLo": .8, "bRm": 1.05, "bRi": .9, "bRo": .8}.items():
    face[m].shift((0, much * says("brows", 1), 0))
beard = {"chin": (12, 62), "beard 1": (12, 125), "beard 2": (12, 190), "beard 3": (12, 255), "tip": (12, 325)}
head = P.Rig(joints={"head": at(*LOW), **{j: at(LOW[0] + x, LOW[1] + y) for j, (x, y) in beard.items()}}, chains={"beard": ["head", *beard]},
             loose={j: P.Spring(2.4 * .85**i, .3, weight=.7) for i, j in enumerate(("beard 2", "beard 3", "tip"))})
head.add(face, on="beard", name="face")
man.add(head, on="head")


def eye(side):
    """An eye on the places his drawings have for it: a ball with a pupil on it, seen as far as the lids are open."""
    l, r, t, b = (face[f"eye{side} {n}"].live.get_center() for n in "lrtb")
    middle, wide, high, lid = (l + r) / 2, (r - l) / 2, (t - b) / 2, says("lids", 1)
    x = np.linspace(-1, 1, 11)
    y = np.sqrt(1 - x * x)
    over = [middle + a * wide + (c * (1 - 2 * lid) - .22 * c * X.sin(P.PI * X.clip(lid, 0, 1))) * high for a, c in zip(x, y)]
    under = [middle + a * wide - c * high for a, c in zip(x, y)]
    ball = P.Polygon(*over, *under[-2:0:-1], fill_color="#e9dccb", **flat)
    pupil = middle + .58 * says("gaze", 0) * wide + .6 * says("gaze", 1) * high
    size = .4 * high[1] * (1 + says("pupils", 1))
    shade = P.VMobject(stroke_color="#3a2a50", stroke_width=9, stroke_opacity=.35).set_points_as_corners(over)
    lash = P.VMobject(stroke_color="#1c0d10", stroke_width=3.4).set_points_as_corners(over)
    return P.VGroup(P.Layer(ball, P.Dot(pupil, radius=size, color="#160b0a"), P.Dot(pupil + .42 * size * P.RIGHT + .42 * size * P.UP, radius=.3 * size, color="#dfe8ff"),
                            P.Dot(pupil + .46 * size * P.LEFT + .34 * size * P.DOWN, radius=.2 * size, color="#ffcf8a"), shade, clip=ball.copy()), lash)


eyes = P.VGroup(eye("L"), eye("R"))

# -- his arms, each from its sleeve; and the two hands that lie on the table as long as he reads
SKIN = "#ee9862"


def limb(root, bones, width, name="hand", hands={}):  # noqa: B006
    """An arm or a neck out of a place between two marks of his body, and its hands, each by its wrist and the way of its forearm in its picture."""
    first = P.interpolate(body[root[0]].get_center(), body[root[1]].get_center(), .5)
    joints = {"root": first, "elbow": first + at(*bones[0]) - at(0, 0)}
    joints[name] = joints["elbow"] + at(*bones[1]) - at(0, 0)
    rig = P.Rig(joints=joints, chains={"arm": f"root elbow {name}"})
    rig.add(P.Limb(width=[w / PX for w in width], color=SKIN), on="arm", round=.22)
    way, drawn = np.arctan2(bones[1][1], bones[1][0]), {}
    for n, (wrist, degrees, size) in hands.items():
        drawn[n] = drawing(n, wrist, (0, 0), size)[0].rotate(degrees * D - way, about_point=at(0, 0)).shift(joints[name] - at(0, 0))
    if drawn:
        rig.add(P.Drawings(drawn), on=name, name=name)
    return rig


left = limb(("slT", "slB"), ((60, 73), (-98, -180)), (56, 64, 62, 50), hands={"liftL": ((292, 368), 128, .67), "reachL": ((640, 432), 178, .67), "grip": ((311, 372), -98, 1.12)})
right = limb(("rsT", "rsB"), ((74, 60), (76, 62)), (74, 66, 50), hands={"liftR": ((1215, 372), 56, .70), "openR": ((968, 520), -14, 1.10)})
neck = limb(("nkL", "nkR"), ((8, -40), (-8, -60)), (112, 68, 62), "chin")
neck["chin"].reach(man["head"].live.get_center() + 30 / PX * P.UP)
fingers = P.VectorizedPoint(left["hand"].get_center() + (at(266, 285) - at(311, 372)) * 1.12)     # where they hold a thing
left.add(fingers, on="hand")
for part, root in ((left, ("slT", "slB")), (right, ("rsT", "rsB")), (neck, ("nkL", "nkR"))):
    part.shift(on_body(*root) - P.interpolate(body[root[0]].get_center(), body[root[1]].get_center(), .5))
lies_l = drawing("restL", (205, 700), (490.4, 884.9), .85)[0].rotate(-.075, about_point=at(490.4, 884.9))
lies_r = drawing("holdR", (1185, 615), (1400, 834.7), .85)[0]

# -- the lamp: on the table until his fingers have its ring, then it hangs from them and swings
FOOT, RING, GRIP = np.array((352, 956)), (424, 906), 3.71
of_lamp = lambda *points: [at(*(FOOT + p)) for p in points]  # noqa: E731
rounded = lambda points, **how: P.VMobject(**{**flat, **how}).set_points_smoothly(of_lamp(*points, points[0]))  # noqa: E731
shone = lambda a, b: P.LinearGradient({0: b, .35: P.interpolate_color(a, b, .55), .9: a}, direction=P.RIGHT)  # by its own flame
wick = P.VectorizedPoint(at(*(FOOT + (-81, -54))))
lamp = P.Layer(P.Ellipse(width=31 / PX, height=33 / PX, stroke_color="#7a3a24", stroke_width=5).move_to(at(*(FOOT + (72, -50)))),
               rounded([(-24, 0), (0, 2), (24, 0), (43, -13), (55, -32), (58, -44), (20, -49), (-40, -50), (-80, -56), (-95, -53), (-92, -44), (-68, -33), (-48, -15)], fill_color=shone("#3a1512", "#d4622a")),
               rounded([(-94, -53), (-70, -53), (-30, -47), (10, -46), (56, -43), (50, -36), (0, -39), (-60, -44)], fill_color=shone("#6a2a1a", "#ffa654")),
               P.Ellipse(width=92 / PX, height=13 / PX, fill_color="#3a1a16", **flat).move_to(at(*(FOOT + (-4, -47)))), wick)
held = P.ValueTracker(0)
hangs = P.interpolate(at(*RING), fingers.live.get_center(), held.value)
swing = 1.1 * (hangs[0] - P.Spring(1.75, .16).follow(hangs[0]))
lamp.rotate(X.clip(swing, -.25, .25), about_point=at(*RING)).shift(hangs - at(*RING))

now = X.floor(12 * X.time())                    # the flame is drawn on twos
flicker = 1 + .035 * X.sin(1.9 * now) * X.sin(.73 * now + 1) + .03 * X.sin(3.1 * now + 2)
tongue = lambda w, h, up, **how: P.VMobject(**{**flat, **how}).set_points_smoothly([wick.get_center() + np.array((a * w, b * h + up, 0)) / PX for a, b in (  # noqa: E731
    (0, 0), (.8, .12), (1, .3), (.62, .62), (.18, .9), (0, 1), (-.12, .88), (-.5, .62), (-.95, .3), (-.8, .12), (0, 0))])
flame = P.VGroup(tongue(10.5, 58, 0, fill_color="#ff8a1e").set_blur(.012), tongue(6.6, 41, 3, fill_color="#fff3b8").set_blur(.014), tongue(4.6, 18, 0, fill_color="#8a7cff", ).set_opacity(.5).set_blur(.014))
flame.stretch(1 + .13 * X.sin(2.3 * now) * X.sin(1.1 * now + .5), 1, about_point=wick.get_center())
flame.rotate(X.clip(.9 * (wick.live.get_center()[0] - P.Spring(2.5, .5).follow(wick.live.get_center()[0])), -.7, .7) + .07 * X.sin(1.7 * now), about_point=wick.get_center())
flame.shift(wick.live.get_center() - wick.get_center())

# -- the light
fire = wick.live.get_center() + 24 / PX * P.UP
candle = P.Lamp(fire, front=2.67, reach=4.4, strength=1.3 * flicker)
moon = P.Lamp(direction=(.80, .52, .10), color="#5989ff", strength=.6)
for part in (body, head, left, right, neck, lies_l, lies_r):
    part.set_light(candle, moon)
fingers.set_light(None)

# -- the room by moonlight and by lamplight, in register
plate = lambda name, x, y, w: P.ImageMobject(ART / f"{name}.webp", width=w / PX).move_to(at(x, y))  # noqa: E731


def pool(reach, power, bright, across, up, shift=(0, 0)):
    """How far the lamp's light goes on a plate: `bright` under it, falling off as the lamp's does."""
    r = np.linspace(0, 1, 14)
    enc = lambda v: 1.055 * v ** (1 / 2.4) - .055  # noqa: E731
    falls = {float(k): ("#ffffff", float(np.clip(enc(bright / (1 + (4 * k)**2)**power) * (1 - k**6), 0, 1))) for k in r}
    return P.Ellipse(width=8 * reach * across / PX, height=8 * reach * up / PX, fill_color=P.RadialGradient(falls), **flat).move_to(fire + (at(*shift) - at(0, 0)))


him = [body, neck, man, left, right]
shadows = lambda dark, **how: [P.CastShadow(m, fire, opacity=dark, size=1.42, offset=(.3, -.35), blur=.13, **how) for m in (body, man)]  # noqa: E731
corner = P.FullScreenRectangle(fill_color=P.LinearGradient({0: ("#000000", 0), .73: ("#000000", 0), .82: ("#000000", .8), 1: ("#000000", .9)}, direction=P.RIGHT), **flat).scale(1.1)
room = [plate("sky", 1710, 400, 420), plate("room-moon", 960, 540, 1920), *shadows(.5),
        P.Layer(plate("room-lamp", 960, 540, 1920), mask=P.Layer(pool(400, 1.35, .5, 1.12, .93, (110, -40)), *shadows(.93), corner), mask_by="luminance")]
table = [plate("table-moon", 960, 960, 1920), P.Layer(plate("table-lamp", 960, 960, 1920), mask=pool(520, 1.5, 1.2, 1, .5))]
props = [plate("props-moon", 960, 735, 1920), P.Layer(plate("props-lamp", 960, 735, 1920), mask=pool(330, 1.4, .6, 1, 1))]
halo = lambda much, z=0: P.Circle(1000 / PX, blend="screen", fill_color=P.RadialGradient({float(k): ("#ff9a4a", float(much * (.52 * np.exp(-(k * 1000 / 46)**1.5) + .24 * np.exp(-(k * 1000 / 150)**1.35) + .13 * np.exp(-(k * 1000 / 420)**1.5))))  # noqa: E731
                                                                     for k in (0, .01, .02, .035, .05, .08, .12, .18, .25, .35, .5, .7, .85, 1)}), **flat).move_to(fire)

scene = P.Scene(fps=24, background="#05060f")

# -- the camera goes in, and what is far goes with it less, what is near more
near = P.ValueTracker(0)
FAR, CLOSE = (scene.camera.frame.width / 1.035, at(962, 541)), (scene.camera.frame.width / 1.2, at(1000, 475))      # the frame's width and middle
zoom, view = scene.camera.frame.width / P.interpolate(FAR[0], CLOSE[0], near.value), P.interpolate(FAR[1], CLOSE[1], near.value)
scene.camera.frame.set(width=FAR[0]).move_to(FAR[1])
for things, share in ((room[:1], .22), (room[1:], .8), (props, 1.34)):
    k = (1 + (zoom - 1) * share) / zoom
    for thing in things:
        if not isinstance(thing, P.CastShadow):
            thing.scale(k, about_point=P.ORIGIN).shift(view * (1 - k * share))
scene.add(*room, halo(.6), body, neck, *table, lies_r, right, lies_l, man, eyes, lamp, left, flame, halo(.45), *props)

# -- what he does
HIGH, TURNED = at(840, 302), at(966, 304)
BEARD = {"beard 1": 25 * D, "beard 2": 25 * D, "beard 3": 25 * D}
man.set_pose({"head": {"at": at(*LOW)}, "lids": (0, .46), "gaze": (-.6, -.75)})
head.set_pose(BEARD)
left.set_pose({"hand": {"at": at(723, 850)}})
right.set_pose({"hand": {"at": at(1268, 832)}})
left.set_opacity(X.where(X.time() > 3.4, 1, 0)), lies_l.set_opacity(X.where(X.time() > 3.4, 0, 1))
right.set_opacity(X.where(X.time() > 3.6, 1, 0)), lies_r.set_opacity(X.where(X.time() > 3.6, 0, 1))
sleeve, drape, px = body["slT"].live.get_center(), on_body("rsT", "rsB"), lambda x, y: (x / PX, -y / PX)
scene.play(
    P.Act(body, {3.2: {"rise": 0}, 4.4: {"rise": 2}, 4.9: {"rise": 2}, 5.9: {"rise": 3}}),
    P.Act(man, {3.1: {"head": {"at": at(*LOW)}}, 4.15: {"head": {"at": HIGH}}, 4.8: {"head": {"at": HIGH}}, 5.6: {"head": {"at": TURNED}}}, push=.6),
    P.Act(head, {3.1: BEARD | {"head": 4 * D}, 3.3: {"head": 7 * D}, 3.67: {"head": -3 * D, "face": {"turn": .55}}, 3.9: {"beard 1": 0, "beard 2": 0, "beard 3": 0}, 4.05: {"head": 0, "face": {"turn": 1.02}},
                 4.67: {"head": -1 * D, "face": {"turn": 1.06}}, 4.85: {"head": -4 * D, "face": {"turn": 1.8}}, 5.2: {"head": 4 * D, "face": {"turn": 3}}, 5.9: {"head": 4 * D}}, push=0),
    P.Act(left, {3.35: {"hand": {"at": at(723, 850), "drawing": "liftL"}}, 3.52: {"hand": {"at": at(600, 930), "drawing": "liftL"}}, 3.56: {"hand": {"drawing": "reachL"}}, 3.67: {"hand": {"drawing": "reachL"}},
                 3.71: {"hand": {"at": at(490, 866), "drawing": "grip"}}, 3.8: {"hand": {"at": at(490, 864)}}, 4.87: {"hand": {"at": sleeve, "by": px(0, -34)}}}),
    P.Act(right, {3.6: {"hand": {"at": at(1268, 832)}}, 4.3: {"hand": {"at": drape, "by": px(128, 122)}}, 5.0: {"hand": {"at": drape, "by": px(128, 122), "drawing": "liftR"}}, 5.4: {"hand": {"drawing": "openR"}},
                  5.75: {"hand": {"at": drape, "by": px(176, -60)}}}),
    held.animate(run_time=.12).set_value(1).at(GRIP),
    near.animate(run_time=7.5, rate_func=P.ease_in_out_sine).set_value(1),
    scene.camera.frame.animate(run_time=7.5, rate_func=P.ease_in_out_sine).set(width=CLOSE[0]).move_to(CLOSE[1]))

if __name__ == "__main__":
    P.run(scene)
