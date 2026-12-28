"""An old scholar reads by lamplight in a library at night. He stops; he sees something; he takes the lamp and turns to the window.
The shot of the study "cinematic 2D" (`s2_scholar`) in the engine's own words, from the study's drawings, painted plates and brush marks
(`scholar_shot/`). A development scene."""
import json
from pathlib import Path

import numpy as np

import palladion as P
from palladion import expr as X

ART, D, PX = Path(__file__).parent / "scholar_shot", P.DEGREES, 135  # PX: the layout's pixels, 1920 by 1080, in a unit of the scene
at = lambda x, y: np.array(((x - 960) / PX, (540 - y) / PX, 0))  # noqa: E731  (a place in the layout)
by = lambda x, y: np.array((x, -y, 0)) / PX  # noqa: E731  (a way in it)
apart = lambda a, b: float(np.linalg.norm(a - b)) * PX  # noqa: E731
flat = dict(fill_opacity=1, stroke_width=0)


# -- light: the lamp's and the moon's, and what they make of each stuff: shade, the seam where light turns, light, hot light, moonlight
fire = P.VectorizedPoint(at(271, 880))                         # where the flame is; it goes with the lamp, below
now = X.floor(12 * X.time())                                   # the flame is drawn on twos
flicker = 1 + .035 * X.sin(1.9 * now) * X.sin(.73 * now + 1) + .03 * X.sin(3.1 * now + 2)
risen = X.clip((fire.live.get_center()[1] - at(0, 880)[1]) / 3.1, 0, 1)      # how high he holds the lamp
candle = P.Lamp(fire, front=2.67 - 1.1 * risen, reach=4.4, strength=1.66 * flicker)
turn = P.TAU * (X.time() - 3.05) / 2                           # the lighthouse's light goes round, and shines at him as he looks up
flash = X.exp(7 * (X.cos(turn) - 1))
moon = P.Lamp(direction=(.80, .52, .10), color="#5989ff", strength=.75 + .3 * flash)
FAR_ARM = P.Lamp(fire, front=2.67, reach=4.4, strength=.95 * flicker), P.Lamp(direction=(.80, .52, .30), color="#5989ff", strength=.9 + .3 * flash)      # what of him is far from the lamp and near the window
import os  # noqa: E402
BR, SOFT = float(os.environ.get("BR", ".45")), float(os.environ.get("SOFT", "6"))
light = dict(edge=1.15, grain=1.0, brush=BR)


def fold(p, dark=(.8, .8, .8), lit=.2):
    """The same stuff where the draughtsman drew a fold: it stays in the shade."""
    tone = lambda c, k=1.0: "#" + "".join(f"{round(255 * v * d * k):02x}" for v, d in zip(P.color_to_rgb(c), dark))  # noqa: E731
    seam = tone(P.interpolate_color(p.seam, p.light, lit), 1.05)
    return P.Palette(tone(p.shade), tone(p.seam), seam, seam, tone(p.other))


SKIN, HAIR = P.Palette("#46263f", "#b23f1e", "#ea8a42", "#ffc684", "#5b74bb"), P.Palette("#594a6e", "#ab6440", "#f0ca88", "#fff2c8", "#a2b3e8")
CLOTH, CLOAK = P.Palette("#473c60", "#a35f3e", "#e8b872", "#ffe6ac", "#7488c4"), P.Palette("#1d1946", "#3c234c", "#563b63", "#94676f", "#3b56a6")
LINES = fold(SKIN, (.66, .46, .46), .5)
STUFF = {"#f9e4c9": HAIR, "#fae5cb": HAIR, "#d4bfa0": fold(HAIR), "#d6c0a2": fold(HAIR), "#f8e1c0": CLOTH, "#cdb48c": fold(CLOTH), "#2f3f8a": CLOAK, "#222d66": fold(CLOAK, (.72, .72, .8), .3),
         "#8f7350": fold(CLOTH, (.8, .8, .9), 0), "#ef9a67": SKIN, "#f19968": SKIN, "#ee9862": SKIN}      # by the drawings' own colours; all others are lines on the skin


def lit(shapes, form=None, lamps=(candle, moon)):
    """Lights shapes, each as the stuff that its colour says."""
    by_stuff = {}
    for m in shapes:
        by_stuff.setdefault(id(p := STUFF.get(P.rgb_to_hex(P.color_to_rgb(m.get_fill_color())).lower(), LINES)), (p, []))[1].append(m)
    for palette, them in by_stuff.values():
        plain = palette in (SKIN, HAIR, CLOTH, CLOAK)            # folds and lines have clean borders: a brush of their own is 4 MB each
        P.VGroup(*them).set_light(*lamps, palette=palette, form=form, **(light | dict(brush=.55 * BR if palette is HAIR else BR) if plain else dict(grain=0, brush=0)))


def capsule(a, za, ra, b=None, zb=None, rb=None, flat=.9):
    """A rounded piece of his form from `a` to `b`: how high over the picture and how wide at each, in the layout's pixels."""
    b, zb, rb = (a, za, ra) if b is None else (b, zb, rb)
    return P.Capsule(a, b, (ra / PX, rb / PX), height=(za / PX, zb / PX), flat=flat)


def body_form(m, leans):
    """Chest, shoulders, sleeve, the arm under the cloak and what falls from it, between his marks."""
    hem, chest, sleeve, cuff = (m["hemT"] + m["hemM"]) / 2, min(apart(m["shL"], m["shR"]) / 2, 200), .54 * apart(m["slT"], m["slB"]), .56 * apart(m["rsT"], m["rsB"])
    elbow = m["crook"] + by(-40, 96)
    right = [capsule(m["shR"] + by(-30, 60), 10, 70, (m["rsT"] + m["rsB"]) / 2 + by(-14, 0), 44, cuff, .8)] if leans else \
        [capsule(m["shR"] + by(-40, 80), 0, 92, elbow, 24, 100, .7), capsule(elbow, 24, 100, m["hemR"] * .75 + m["hemM"] * .25 + by(0, 10), 10, 84, .7)]
    return P.Form(capsule(m["shL"] * .55 + m["shR"] * .45 + by(0, .9 * chest), 0, chest, hem, 0, chest, .62), capsule(m["shL"] + by(70, 120), -10, 118, m["shR"] + by(-70, 120), -10, 118, .7),
                  capsule(m["shL"] * .35 + m["shLo"] * .65 + by(10, .55 * sleeve), 22, .82 * sleeve, (m["slT"] + m["slB"]) / 2, 40, sleeve, .85), *right,
                  capsule(m["diagM"] * .4 + m["crook"] * .6 + by(0, 40), 0, 70, m["hemR"] * .7 + m["hemM"] * .3, 0, 84, .6), capsule(m["clL"], -70, 46, m["hemL"] + by(44, 0), -70, 60, .6), melt=(70 if leans else 44) / PX)


def head_forms(m, u, turn):
    """His skull and face; and his hair, brows, moustache and beard."""
    d, c = lambda x, y: by(x * u, y * u), lambda a, za, ra, b=None, zb=0, rb=0, flat=.9: capsule(a, za * u, ra * u, b, zb * u, rb * u, flat)  # noqa: E731
    R = .52 * apart(m["skL"], m["skR"]) / u
    mid, z = (m["skL"] + m["skR"]) / 2, lambda k: .92 * R * k  # noqa: E731
    top = m["crown"] + (mid - m["crown"]) / apart(mid, m["crown"]) * R * u
    skin = [c(top, 0, R, m["root"] * .35 + (m["mth"] + m["jaw"]) * .325, 4, 62, .92), c(m["root"] + d(0, 6), z(.93) - 6, 10, m["tip"] + d(-4 * turn, -19), z(.93) + 8 + 30 * np.cos(turn), 21, 1),
            c(m["wL"] + d(4, -4), z(.9) + 6, 12), c(m["wR"] + d(-3, -4), z(.86) + 4, 11), c(m["eyL"] + d(-6, 50), z(.5), 30), c(m["eyR"] + d(6, 50), z(.5), 28)]
    hair, rows = [], [((m[f"r{k}L"] + m[f"r{k}R"]) / 2, .52 * apart(m[f"r{k}L"], m[f"r{k}R"]) / u) for k in range(4)]
    for s, g in (("L", 1), ("R", -1)):
        inner, outer, ear = m[f"b{s}i"], m[f"b{s}o"], m[f"ea{s}"]
        skin += [c(inner + d(0, 13), z(.88) + 2, 13, inner * .35 + outer * .65 + d(0, 12), z(.72), 13), c(ear + d(-4 * g, -20), 26, 20, ear + d(6 * g, 22), 26, 14, .8),
                 P.Dent(ear + d(2 * g, 0), 13 * u / PX, 9 * u / PX), P.Dent(m[f"ey{s}"] + d(0, -2), 25 * u / PX, 20 * u / PX)]
        hair += [c(m[f"h{s}t"] + d(16 * g, 34), -6, 36, m[f"h{s}x"] + d(38 * g, 0), -6, 38, .8), c(m[f"h{s}x"] + d(40 * g, 4), -10, 40, ear + d(-20 * g, 30), -12, 34, .8), c(inner, z(.95) + 8, 13, outer, z(.78) + 8, 13, 1),
                 c(m["mth"] + d(-16 * g, -32), z(.95) + 12, 17, m[f"st{s}"] * .55 + m["mth"] * .45 + d(0, 6), z(.75) + 6, 22, .9)]
    hair += [c(m["mth"] + d(0, 4), z(.62), 62, rows[0][0], z(.62), rows[0][1], .72), *(c(a, z(.62) + 4 * k, ra, b, z(.62) + 4 * k + 4, rb, .72) for k, ((a, ra), (b, rb)) in enumerate(zip(rows, rows[1:]))),
             c(rows[3][0], z(.62) + 16, rows[3][1], m["btip"], z(.62) + 18, 6, .72)]
    return P.Form(*skin, melt=9 * u / PX), P.Form(*hair, melt=9 * u / PX)


# -- the drawings
BRUSH = json.loads((ART / "brush.json").read_text())


def drawing(name, pixel, to, size=1.0):
    """A drawing of 1536 by 864 pixels, its `pixel` at `to` in the layout, `size` as large; and where any of its pixels then is."""
    sx, sy = np.broadcast_to(size, 2)
    there = lambda x, y: at(to[0] + (x - pixel[0]) * sx, to[1] + (y - pixel[1]) * sy)  # noqa: E731
    art = P.SVGMobject(ART / f"{name}.svg", height=864 / PX, page=True)
    return art.stretch(sx, 0, about_point=P.ORIGIN).stretch(sy, 1, about_point=P.ORIGIN).shift(there(768, 432)), there


def brushed(shapes, name, size, there=None):
    """A painter's tones and hairs over a drawing: a grey picture on its silhouette, which goes with it however it bends."""
    x, y, w, h = BRUSH[name]
    sx, sy = np.broadcast_to(size, 2) / PX
    grey = P.ImageMobject(ART / f"brush-{name.replace(', ', '-').replace(' ', '-')}.webp").get_pixel_array() / 255
    grey[..., :3] = np.clip(.5 + 1.6 * (grey[..., :3] - .5), 0, 1)
    return P.Union(*shapes, fill_color=P.ImagePaint(grey, width=w * sx, height=h * sy, at=there and there(x, y)), blend="overlay", **flat)


# -- his body: leaning on the table, half way up, upright, and stepped towards the window
body_notes, bodies, marks = json.loads((ART / "body.json").read_text())["views"], {}, {}
for name, view, move, narrow in (("lean", "lean", 0, 1), ("half", "half", 0, 1), ("up", "up", 0, 1), ("turned", "up", 116, .95)):
    v = body_notes[view]
    size = v["size"][0] * narrow, v["size"][1]
    art, there = drawing(view, v["pixel"], (v["to"][0] + move, v["to"][1]), size)
    bodies[name] = P.VGroup(art, brushed([s for s in art.split() if s.width > .5], view, size, there))
    marks[name] = {m: there(*p) for m, p in v["marks"].items()}
body = P.Drawings(bodies, along={"rise": (0, 1, 2, 3)}, marks=marks,
                  loose={("slT", "slB", "slO", "clL", "pit"): P.Spring(2.3, .33), ("crook", "rsT", "rsO", "rsB", "diagM", "diagB"): P.Spring(2.0, .36)})
for name, (art, _) in bodies.items():
    lit(art.split(), body_form(marks[name], name == "lean"))
    art.select("#taupe-1, .navy2").set_light(None).set_fill("#372a4d")       # what one sees in a sleeve
between = lambda a, b: P.interpolate(body[a].live.get_center(), body[b].live.get_center(), .5)  # noqa: E731

# -- his head: five drawings along its turn, on a beard that hangs loose
head_notes, LOW = json.loads((Path(__file__).parent / "scholar_marks.json").read_text()), (964, 716)
EYES = {"reading": ((116, 329, 16, 20), (184, 316, 24.5, 22.5)), "half raised": ((672, 266, 20, 26), (751, 266, 24, 26)), "front, turned left": ((555, 273, 21.8, 23.5), (626, 273, 19.5, 23)),
        "front, turned right": ((930, 272, 21.8, 23.5), (1003, 272, 20.3, 23.5)), "three-quarter right": ((1375, 253, 21.8, 25), (1427, 241, 13.6, 20.5))}  # middle, half width and height
heads, forms, marks = {}, {}, {}
for v in head_notes["views"]:
    name, size = v["name"], v["size_against_others"] * {"reading": .955, "half raised": .92}.get(v["name"], .875)
    sheet, there = drawing({"s2_heads4": "heads", "s2_headmid": "head-half"}[v["picture"]], v["marks"]["jaw"], LOW, size)
    xs = [p[0] for p in v["marks"].values()]
    box = P.Rectangle(width=(max(xs) - min(xs) + 50) * size / PX, height=864 * size / PX).move_to(there((min(xs) + max(xs)) / 2, 432))
    art = [s for s in sheet.select(inside=box) if s.width < 400 * size / PX]
    marks[name] = {m: there(*p) for m, p in v["marks"].items() if m not in ("jaw", "eyL", "eyR")}
    forms[name] = head_forms({m: there(*p) for m, p in v["marks"].items()}, size, float(np.interp(v["at"], (0, 1, 2, 3), (-.7, -.18, .18, .8))))
    for side, (x, y, rx, ry) in zip("LR", EYES[name]):  # his eyes are drawn below, on places of their own: the drawing gives them up
        marks[name] |= {f"eye{side} {n}": there(x + a * rx, y + b * ry) for n, a, b in (("l", -1, 0), ("r", 1, 0), ("t", 0, -1), ("b", 0, 1))}
        art = [s for s in art if apart(s.get_center(), there(x, y)) > .7 * ry * size or max(s.width, s.height) * PX > 2.8 * max(rx, ry) * size]
    heads[name] = P.VGroup(P.VGroup(*art), brushed(art, name, size))
face = P.Drawings(heads, along={"turn": [v["at"] for v in head_notes["views"]]}, marks=marks, unseen={v["name"]: v["unseen"] for v in head_notes["views"]})
for name, (art, _) in heads.items():
    for is_hair, form in zip((False, True), forms[name]):
        lit([m for m in art if (P.color_to_rgb(m.get_fill_color())[2] > .55) == is_hair], form)

# -- where his head is, and, as places that are only numbers, how he looks
man = P.Rig(joints={"man": at(960, 905)})
man.mark({"head": at(*LOW), "gaze": (0, 0), "lids": (0, 0), "brows": (0, 0), "pupils": (0, 0), "hold": (0, 0), "offer": (0, 0)}, on="man")
says = lambda n, k: man[n].live.get_center()[k] - man[n].get_center()[k]  # noqa: E731
for m, much in {"bLm": 1.05, "bLi": .9, "bLo": .8, "bRm": 1.05, "bRi": .9, "bRo": .8}.items():
    face[m].shift((0, much * says("brows", 1), 0))
beard = {"chin": (12, 62), "beard 1": (12, 125), "beard 2": (12, 190), "beard 3": (12, 255), "tip": (12, 325)}
head = P.Rig(joints={"head": at(*LOW), **{j: at(LOW[0] + x, LOW[1] + y) for j, (x, y) in beard.items()}}, chains={"beard": ["head", *beard]},
             loose={j: P.Spring(2.4 * .85**i, .3, weight=.3) for i, j in enumerate(("beard 2", "beard 3", "tip"))})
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
    lid = P.Polygon(*(middle + a * 1.12 * wide + c * 1.12 * high for a, c in zip(x, y)), *over[-2:0:-1], fill_color="#ee9862", **flat)
    lid.set_light(candle, moon, palette=SKIN, form=P.Form(P.Ball(middle, 1.2 * wide[0], flat=.8)), grain=0, brush=0, edge=2)
    ball = P.Polygon(*over, *under[-2:0:-1], fill_color="#e9dccb", **flat)
    ball.set_light(candle, moon, palette=P.Palette("#6d6488", "#a08a90", "#f4dcb4", "#ffe9c2", "#b9cdf6"), form=P.Form(P.Ball(middle, wide[0], flat=.8)), grain=0, brush=0, edge=2)
    pupil = middle + .58 * says("gaze", 0) * wide + .6 * says("gaze", 1) * high
    size = .42 * high[1] * (1 + says("pupils", 1))
    shade = P.VMobject(stroke_color="#2a1c40", stroke_width=9, stroke_opacity=.3).set_points_as_corners(over)
    lash = P.Polygon(*over, *(p + (0, c * 6.5 / PX, 0) for p, c in zip(over[-2:0:-1], y[-2:0:-1])), fill_color="#1c0d10", **flat)
    rim = P.VMobject(stroke_color="#4a1a18", stroke_width=1.6).set_points_as_corners(under)
    return P.VGroup(lid, P.Layer(ball, P.Dot(pupil, radius=size, color="#160b0a"), P.Dot(pupil + .42 * size * P.RIGHT + .42 * size * P.UP, radius=.3 * size, color="#dfe8ff"),
                            P.Dot(pupil + .46 * size * P.LEFT + .34 * size * P.DOWN, radius=.2 * size, color="#ffcf8a"), shade, clip=P.Polygon(*over, *under[-2:0:-1])), rim, lash)


eyes = P.VGroup(eye("L"), eye("R"))


# -- his arms and his neck, out of his clothes; and the two hands that lie on the table as long as he reads
def limb(root, bones, width, name="hand", hands={}, sleeve=False, lamps=(candle, moon)):  # noqa: B006
    """A limb out of a place between two marks of his body, and its hands, each by its wrist and the way of its forearm in its picture. In a
    wide `sleeve` one sees nothing over the elbow."""
    first = (body[root[0]].get_center() + body[root[1]].get_center()) / 2
    joints = {"root": first, "elbow": first + by(0, bones[0]), name: first + by(0, bones[0] + bones[1])}         # hanging straight, as a limb is drawn
    rig = P.Rig(joints=joints, chains={"arm": f"root elbow {name}"})
    grey = P.ImagePaint(P.ImageMobject(ART / "brush-restL.webp").get_pixel_array(), width=sum(bones) / PX, angle=90 * D, spread="reflect")
    e, q = bones[0] / sum(bones), np.linspace(0, 1, 7)**2          # a round end at the elbow, by its widths: a limb's own ends are at the chain's
    round_end = [(e + x * width[0] / 2 / sum(bones), width[0] * np.sqrt(1 - (1 - x)**2)) for x in q]
    places = [(0, 0), (e - .001, 0), *round_end, *zip(np.linspace(e, 1, len(width))[1:], width[1:])] if sleeve else list(zip(np.linspace(0, 1, len(width)), width))
    shape = dict(at=[x for x, _ in places], width=[w / PX for _, w in places])
    rig.add(plain := P.Limb(**shape, color="#ee9862"), P.Limb(**shape, fill_color=grey, blend="overlay"), on="arm", round=.06 if sleeve else .25)
    drawn = {}
    for n, (wrist, degrees, size) in hands.items():
        art = drawing(n, wrist, (0, 0), size)[0]
        drawn[n] = P.VGroup(art, *([brushed(art.split(), n, size)] if n in BRUSH else [])).rotate((degrees - 90) * D, about_point=at(0, 0)).shift(joints[name] - at(0, 0))
    if drawn:
        rig.add(P.Drawings(drawn), on=name, name=name)
    [lit(shapes, lamps=lamps) for shapes in ([plain], *(hand[0].split() for hand in drawn.values()))]
    return rig


left = limb(("slT", "slB"), (95, 205), (63, 62, 57, 50), sleeve=True, hands={"liftR": ((1215, 372), 56, .67), "liftL": ((292, 368), 128, .67), "grip": ((311, 372), -98, 1.12)})
right = limb(("rsT", "rsB"), (110, 130), (80, 72, 52), hands={"liftR": ((1215, 372), 56, .70), "openR": ((968, 520), -14, 1.10)}, lamps=FAR_ARM)
fingers = P.VectorizedPoint(left["hand"].get_center() + P.rotate_vector(by(266 - 311, 285 - 372) * 1.12, (-98 - 90) * D))     # where they hold a thing
left.add(fingers, on="hand")
left["elbow"].bend = right["elbow"].bend = -1
for part, (a, b) in ((left, ("slT", "slB")), (right, ("rsT", "rsB"))):
    part.shift(between(a, b) - (body[a].get_center() + body[b].get_center()) / 2)
neck = P.Polygon(*(P.interpolate(body["nkL"].live.get_center(), body["nkR"].live.get_center(), k) for k in (.35, 1)), *(man["head"].live.get_center() + by(x, -30) for x in (50, -16)), fill_color="#6b2e24", **flat)      # dark under his head
lies_l, lies_r = (P.VGroup(art := drawing(n, pixel, to, .85)[0], brushed(art.split(), n, .85)) for n, pixel, to in (("restL", (205, 700), (490.4, 884.9)), ("holdR", (1185, 615), (1400, 834.7))))
lies_l.rotate(-.075, about_point=at(490.4, 884.9))
lit(lies_l[0].split()), lit(lies_r[0].split(), lamps=FAR_ARM)

(st, sb), (rt, rb) = ((body[m].live.get_center() for m in names) for names in (("slT", "slB"), ("rsT", "rsB")))
way, out = rt - rb, 420 * X.smoothstep(X.time(), over=(4.42, 4.7))
bare_r = P.Layer(right, clip=P.Polygon(rb - .35 * way + by(14, 0), rt + .35 * way + by(14, 0), rt + 7 * way, rb - 6 * way + 9 * P.RIGHT))
st, sb = st + by(1, 0) * out, sb + by(1, 0) * out                  # the left one is all before his clothes once he holds the lamp up
bare_l = P.Layer(left, clip=P.Polygon(st + .5 * (st - sb), sb + 7 * P.rotate_vector(sb - st, 42 * D), at(2400, 2400), at(-900, 2400), at(-900, -300)))

# -- the lamp: on the table until his fingers have its ring, then it hangs from them and swings
FOOT, RING, GRIP = np.array((352, 956)), (424, 906), 3.71
rounded = lambda points, **how: P.VMobject(**{**flat, **how}).set_points_smoothly([at(*(FOOT + p)) for p in (*points, points[0])])  # noqa: E731
shone = lambda a, b: P.LinearGradient({0: b, .3: P.interpolate_color(a, b, .5), .8: a}, direction=P.RIGHT)  # noqa: E731  (by its own flame)
wick = P.VectorizedPoint(at(*(FOOT + (-81, -54))))
lamp = P.Layer(P.Ellipse(width=31 / PX, height=33 / PX, stroke_color="#8a4326", stroke_width=6).move_to(at(*(FOOT + (72, -50)))),
               rounded([(-24, 0), (0, 2), (24, 0), (43, -13), (55, -32), (58, -44), (20, -49), (-40, -50), (-80, -56), (-95, -53), (-92, -44), (-68, -33), (-48, -15)], fill_color=shone("#2a0f10", "#c4541f")),
               rounded([(-94, -53), (-70, -53), (-30, -47), (10, -46), (56, -43), (50, -36), (0, -39), (-60, -44)], fill_color=shone("#5a2116", "#ffa654")),
               P.Ellipse(width=92 / PX, height=13 / PX, fill_color="#2c1212", **flat).move_to(at(*(FOOT + (-4, -47)))), wick)
held = P.ValueTracker(0)
hangs = P.interpolate(at(*RING), fingers.live.get_center(), held.value)
swing = 1.1 * (hangs[0] - P.Spring(1.75, .16).follow(hangs[0]))
lamp.rotate(X.clip(swing, -.25, .25), about_point=at(*RING)).shift(hangs - at(*RING))
fire.move_to(wick.live.get_center() + 24 / PX * P.UP)

tongue = lambda w, h, up, **how: P.VMobject(**{**flat, **how}).set_points_smoothly([wick.get_center() + np.array((a * w, b * h + up, 0)) / PX for a, b in (  # noqa: E731
    (0, 0), (.8, .12), (1, .3), (.62, .62), (.18, .9), (0, 1), (-.12, .88), (-.5, .62), (-.95, .3), (-.8, .12), (0, 0))])
flame = P.VGroup(tongue(13, 70, -2, fill_color="#ff7a12").set_blur(.014), tongue(7.6, 45, 2, fill_color="#fff0a0").set_blur(.014), tongue(4.6, 16, 0, fill_color="#8a7cff").set_opacity(.5).set_blur(.014))
flame.stretch(1 + .13 * X.sin(2.3 * now) * X.sin(1.1 * now + .5), 1, about_point=wick.get_center())
flame.rotate(X.clip(.9 * (wick.live.get_center()[0] - P.Spring(2.5, .5).follow(wick.live.get_center()[0])), -.7, .7) + .07 * X.sin(1.7 * now), about_point=wick.get_center())
flame.shift(wick.live.get_center() - wick.get_center())

# -- the room by moonlight, and by lamplight as far as the lamp's goes, his shadow in it
plate = lambda name, x, y, w: P.ImageMobject(ART / f"{name}.webp", width=w / PX).move_to(at(x, y))  # noqa: E731


def pool(reach, power, bright, across, up, shift=(0, 0), grows=0, takes=False):
    """How far the lamp's light goes on a plate: `bright` under it, falling off as the lamp's does, `grows` as he lifts it; or `takes`: how much moonlight it takes away."""
    falls = {}
    for k in map(float, np.linspace(0, 1, 16)**1.5):
        e = bright / (1 + (4 * k)**2)**power
        much = 1 - np.clip(1 - 2.3 * e, .08, 1)**.8 if takes else 1.05 * e**.66
        falls[k] = "#000000" if takes else "#ffffff", float(np.clip(much * (1 - k**6), 0, 1))
    return P.Ellipse(width=8 * reach * across / PX, height=8 * reach * up / PX, fill_color=P.RadialGradient(falls), **flat).scale(1 + grows * risen).move_to(fire.live.get_center() + by(*shift))


def shadows(*of, dark, **how):
    return P.Layer(*(P.CastShadow(m, fire, opacity=1, **how) for m in of), opacity=dark)


wall = dict(size=1.36 + .12 * risen, offset=(.15 + .45 * risen, -.07 - .74 * risen), blur=.17 + .06 * risen)
corner = P.FullScreenRectangle(fill_color=P.LinearGradient({0: ("#000000", 0), .73: ("#000000", 0), .82: ("#000000", .8), 1: ("#000000", .9)}, direction=P.RIGHT), **flat).scale(1.1)


def beam(off, wide, much):
    """Moonlight in the air, from the window down to the left."""
    place = lambda u, k: np.array((u, off * (1 + u / 1700) + k * wide * (1 + u / 1500), 0)) / PX  # noqa: E731  (drawn level, then turned)
    falls = {k: ("#3d56a8", much * float(np.interp(k, (0, .12, .25, 1), (0, .75, .7, 0)))) for k in (0, .12, .25, .5, .75, 1)}
    shape = P.Polygon(place(40, -1), place(1250, -1), place(1250, 1), place(40, 1), fill_color=P.LinearGradient(falls, direction=P.RIGHT), blend="screen", **flat)
    return shape.rotate(216.87 * D, about_point=P.ORIGIN).shift(at(1700, 150)).set_blur(.1)


HOUSE, rng = at(1805, 491), np.random.default_rng(7)
rays = P.Polygon(*(HOUSE + by(x, y) for x, y in ((-300, 0), (0, -5), (300, 0), (0, 5))), fill_color=P.RadialGradient({0: ("#ffe2a8", .8), .3: ("#ffc880", .35), 1: ("#ffc880", 0)}), blend="screen", **flat).set_blur(.012)
sky = [plate("sky", 1710, 400, 420), rays.stretch(.03 + .97 * X.abs(X.sin(turn)), 0, about_point=HOUSE),
       P.Circle(90 / PX, fill_color=P.RadialGradient({0: "#fff0c8", .07: ("#ffd890", .8), .2: ("#ffb860", .28), 1: ("#ffb060", 0)}), blend="screen", **flat).move_to(HOUSE).set_opacity(.18 + .82 * flash),
       *(P.Ellipse(width=w / PX, height=2.6 / PX, fill_color="#dcebff", **flat).move_to(at(1780 + x * (.35 + .65 * d), 576 + 135 * d)).set_opacity(.8 * X.clip(X.sin(X.time() * v + a) * X.sin(X.time() * .37 * v + 2 * a), 0, 1))
         for x, d, w, v, a in zip(rng.normal(0, 38, 44), rng.uniform(0, 1, 44)**1.4, rng.uniform(9, 30, 44), rng.uniform(3, 7, 44), rng.uniform(0, 6.3, 44)))]      # moonlight on the sea
WALL = (400, 1.4, .42, 1.12, .93, (110, -40), .3)
room = [plate("room-moon", 960, 540, 1920), P.Layer(pool(*WALL, takes=True), mask=plate("room-moon", 960, 540, 1920)), shadows(body, man, dark=.4, color="#04051a", **wall),
        P.Layer(plate("room-lamp", 960, 540, 1920), mask=P.Layer(pool(*WALL), shadows(body, man, dark=.8, **wall), corner), mask_by="luminance", opacity=.8 + .2 * risen, blend="screen"),
        *(beam(*b) for b in ((-70, 46, .3), (40, 62, .4), (150, 40, .28), (245, 46, .36)))]
top = P.Rectangle(width=16, height=2.2).move_to(at(960, 884) + 1.1 * P.DOWN)
DESK, NEAR = (520, 1.5, 1.75, 1, .5, (0, 40), .9), (330, 1.4, .8, 1, 1)
table = [plate("table-moon", 960, 960, 1920), P.Layer(pool(*DESK, takes=True), mask=plate("table-moon", 960, 960, 1920)), P.Layer(plate("table-lamp", 960, 960, 1920), mask=pool(*DESK), opacity=1 - .2 * risen, blend="screen"),
         P.Ellipse(width=130 / PX, height=22 / PX, fill_color="#1a0510", **flat).set_blur(.05).move_to(at(368, 958)).set_opacity(.75 * (1 - held.value)),
         P.Layer(shadows(man, dark=.42, size=1.03, offset=(.12, -.07), blur=.07), clip=top)]
props = [plate("props-moon", 960, 735, 1920), P.Layer(plate("props-lamp", 960, 735, 1920), mask=pool(*NEAR), blend="screen")]


def halo(much):
    """The flame's glow in the air: close and strong, wide, and wider."""
    falls = lambda d: much * (.75 * np.exp(-(d / 46)**1.5) + .22 * np.exp(-(d / 150)**1.35) + .07 * np.exp(-(d / 420)**1.5))  # noqa: E731
    return P.Circle(1000 / PX, blend="screen", fill_color=P.RadialGradient({k: ("#ff7521", float(min(falls(1000 * k), 1))) for k in (0, .01, .02, .035, .05, .08, .12, .18, .25, .35, .5, .7, .85, 1)}), **flat).move_to(fire.live.get_center())


def warm(much):
    """What is near the lamp has more of its colour."""
    return P.Circle(1500 / PX, blend="overlay", fill_color=P.RadialGradient({k: ("#c8862c", much * v) for k, v in ((0, 1), (.15, .92), (.35, .68), (.6, .32), (1, 0))}), **flat).move_to(fire.live.get_center())



chest = P.Polygon(*(body[m].live.get_center() for m in ("shLo", "shL", "nkL", "nkV", "nkR", "shR", "crook", "rsT", "hemR", "hemM", "hemT", "hemL", "slB")))
on_him = P.Layer(*(P.CastShadow(m, fire, size=1.05, offset=(.12, -.16), blur=.09, color="#2a1838", opacity=.5) for m in (man, left)), clip=chest)      # what stands before his chest

dust = P.VGroup()
for x, y, size, a, b, c in zip(rng.uniform(60, 1150, 70), rng.uniform(200, 960, 70), rng.uniform(.8, 2.4, 70), *rng.uniform(0, 6.3, (3, 70))):
    p = at(x, y) + np.array((.1, 0, 0)) * X.sin(X.time() * (.4 + .08 * a) + b) + np.array((0, .06, 0)) * X.sin(X.time() * (.5 + .1 * b) + c) + .045 * X.time() * P.UP
    d = fire.live.get_center() - p
    glint = X.exp(-X.sqrt(d[0]**2 + d[1]**2) / 1.6) * (.45 + .55 * X.sin(X.time() * (1.5 + .4 * c) + a)**2)
    dust.add(P.Dot(p, radius=size / PX, color="#ffb060").set_opacity(.9 * glint))

scene = P.Scene(fps=24, background="#05060f")

# -- the camera goes in, and what is far goes with it less, what is near more
near = P.ValueTracker(0)
FAR, CLOSE = (scene.camera.frame.width / 1.035, at(962, 541)), (scene.camera.frame.width / 1.2, at(1000, 475))      # the frame's width and middle
zoom, view = scene.camera.frame.width / P.interpolate(FAR[0], CLOSE[0], near.value), P.interpolate(FAR[1], CLOSE[1], near.value)
scene.camera.frame.set(width=FAR[0]).move_to(FAR[1])
for things, share in ((sky, .22), (room, .8), (props, 1.34)):
    k = (1 + (zoom - 1) * share) / zoom
    for thing in things:
        if thing is not room[2]:                                # his shadow goes by where he and the lamp are
            thing.scale(k, about_point=P.ORIGIN).shift(view * (1 - k * share))
frames = X.floor(24 * X.time())
grain = P.ImagePaint(np.clip(rng.normal(.5, .02, (512, 512)), 0, 1), width=5, offset=(.379 * frames, .618 * frames))
finish = [P.FullScreenRectangle(fill_color=c, blend=b, **flat).scale(1.02).fix_in_frame() for c, b in ((P.RadialGradient({0: ("#05030c", 0), .5: ("#05030c", 0), 1: ("#05030c", .30)}, radius=1.42), "normal"), (grain, "overlay"))]
# -- TRIAL: what takes the lamp from what, in capsules between his marks
import os  # noqa: E402
from palladion import light as _L  # noqa: E402
if os.environ.get("CAST", "1") != "0":
    on_him.set_opacity(0)
    bent, up_, out_ = 1 - X.smoothstep(X.time(), over=(3.3, 4.3)), X.smoothstep(X.time(), over=(3.75, 4.75)), X.smoothstep(X.time(), over=(4.0, 5.0))
    zh = 150 * bent + 52 * (1 - bent)
    L = lambda n: face[n].live.get_center()  # noqa: E731
    mid = lambda a, b, k=.5: P.interpolate(L(a), L(b), k)  # noqa: E731
    u, R = .875, 104.0
    row = [(mid(f"r{k}L", f"r{k}R"), .52 * apart(face[f"r{k}L"].get_center(), face[f"r{k}R"].get_center())) for k in range(4)]
    zz = .92 * R * .62
    HEAD = P.Form(capsule(mid("skL", "skR"), zh, .92 * R * u, L("mth"), zh + 4, 62 * u, .92), capsule(L("mth"), zh + zz * u, 62 * u, row[0][0], zh + zz * u, row[0][1], .72),
                  *(capsule(a, zh + (zz + 4 * k) * u, ra, b, zh + (zz + 4 * k + 4) * u, rb, .72) for k, ((a, ra), (b, rb)) in enumerate(zip(row, row[1:]))),
                  capsule(row[3][0], zh + (zz + 16) * u, row[3][1], L("btip"), zh + (zz + 18) * u, 6 * u, .72))
    J = lambda rig, n: rig[n].live.get_center()  # noqa: E731
    ze, zw = 74 + 50 * (1 - up_)**3, 118 - 26 * (1 - up_)**3
    ARM_L = P.Form(capsule(J(left, "root"), 40, 31, J(left, "elbow"), ze, 31), capsule(J(left, "elbow"), ze, 31, J(left, "hand"), zw, 26))
    ARM_R = P.Form(capsule(J(right, "root"), 30, 44, J(right, "hand"), 150 * (1 - out_) + 90 * out_, 42 * (1 - out_) + 26 * out_))
    amount = float(os.environ.get("CAST", "1"))
    _L.TRIAL = [([(HEAD, 1.0), (ARM_L, X.clip(2.5 * up_ - .25, 0, 1)), (ARM_R, 1.0)], [body], amount, (130 / PX, SOFT / PX, 11 / PX)),
                ([(ARM_L, X.clip(2.5 * up_ - .25, 0, 1))], [man], amount, (130 / PX, SOFT / PX, 11 / PX))]

scene.add(fire, *sky, *room, warm(.2), halo(.75), neck, body, on_him, *table, lies_r, bare_r, lies_l, man, eyes, lamp, bare_l, flame, halo(.5), dust, *props, warm(.13), *finish)

# -- what he does
HIGH, TURNED = at(840, 302), at(966, 304)
BEARD = {"beard 1": 40 * D, "beard 2": 45 * D, "beard 3": 40 * D}
STANDS = {"beard 1": 0, "beard 2": 0, "beard 3": 0}
px = lambda x, y: (x / PX, -y / PX)  # noqa: E731
by_left, by_right = (body[m].live.get_center() + np.array((says(n, 0), says(n, 1), 0)) for m, n in (("shLo", "hold"), ("shR", "offer")))      # beside his shoulders
f = lambda keys, **more: {k / 24: v for k, v in keys.items()} | more  # noqa: E731  (the study's frames, in seconds)
man.set_pose({"head": {"at": at(*LOW)}, "lids": (0, .46), "gaze": (-.59, -.74), "hold": px(-34, -10), "offer": px(262, 226)})
head.set_pose(BEARD)
left.set_pose({"hand": {"at": at(690, 888), "turn": -22 * D}, "arm": {"stretch": .92}})
right.set_pose({"hand": {"at": at(1332, 846), "turn": -62 * D}, "arm": {"stretch": .45}})
for late, early, when in ((left, lies_l, 3.4), (right, lies_r, 3.7)):       # the hands that lay give way to his arms
    late.set_opacity(X.where(X.time() > when, 1, 0)), early.set_opacity(X.where(X.time() > when, 0, 1))
READ = {0: -.95, 3: -.95, 5: -.5, 10: -.5, 12: -.02, 17: -.02, 19: .45, 24: .45, 26: .95, 30: .95, 33: -.95, 37: -.95, 39: -.45, 44: -.45, 46: .1, 55: .1, 57: -.28, 74: -.28}
scene.play(
    P.Act(body, {0: {"rise": 0}, 1.2: {"rise": .05}, 2.4: {"rise": 0}, 3.0: {"rise": .05}, 3.25: {"rise": 0}, 4.4: {"rise": 2}, 4.9: {"rise": 2}, 5.9: {"rise": 3}, 6.5: {"rise": 2.94}, 7.1: {"rise": 3}}),
    P.Act(man, {.17: {"head": {"at": at(954, 716)}}, 1.33: {"head": {"at": at(974, 716)}}, 1.8: {"head": {"at": at(954, 716)}}, 2.46: {"head": {"at": at(965, 716)}}, 3.1: {"head": {"at": at(961, 716)}},
                4.15: {"head": {"at": HIGH}}, 4.8: {"head": {"at": HIGH}}, 5.6: {"head": {"at": TURNED}}}, push=.5),
    P.Act(man, f({k: {"gaze": (.62 * v, -.74 if k < 32 else -.86)} for k, v in READ.items()} | {76: {"gaze": (-.1, -.5)}, 82: {"gaze": (.05, 0)}, 108: {"gaze": (.05, .02)}, 112: {"gaze": (.8, .02)}, 118: {"gaze": (.8, .1)}}), push=0),
    P.Act(man, f({0: {"lids": (0, .46)}, 31: {"lids": (0, .46)}, 32: {"lids": (0, .8)}, 34: {"lids": (0, .47)}, 55: {"lids": (0, .44)}, 58: {"lids": (0, .34)}, 73: {"lids": (0, .34)}, 76: {"lids": (0, -.02)}, 83: {"lids": (0, 0)},
                  85: {"lids": (0, .95)}, 87: {"lids": (0, .9)}, 90: {"lids": (0, 0)}, 112: {"lids": (0, 0)}, 114: {"lids": (0, .35)}, 116: {"lids": (0, .96)}, 118: {"lids": (0, .9)}, 121: {"lids": (0, 0)}}), push=0),
    P.Act(man, f({50: {"brows": (0, 0)}, 55: {"brows": px(0, 8)}, 72: {"brows": px(0, 8)}, 75: {"brows": px(0, -31)}, 79: {"brows": px(0, -26)}, 90: {"brows": px(0, -8)}, 98: {"brows": px(0, 2)}, 112: {"brows": px(0, 2)},
                  118: {"brows": px(0, -4)}, 126: {"brows": (0, 0)}, 152: {"brows": (0, 0)}, 160: {"brows": px(0, -4)}}) | {3: {"pupils": (0, 0)}, 3.2: {"pupils": (0, -.2)}}, push=0),
    P.Act(man, {4.87: {"hold": px(-34, -10)}, 5.9: {"hold": px(-22, -40), "offer": px(262, 226)}, 7.4: {"hold": px(-16, -52), "offer": px(266, 214)}}, push=0),
    P.Act(head, {0: {"head": 2 * D}, 1.25: {"head": -1 * D}, 1.42: {"head": 2 * D}, 2.38: {"head": 4 * D}, 3.1: BEARD | {"head": 4 * D}, 3.3: {"head": 7 * D}, 3.67: {"head": -3 * D, "face": {"turn": .55}}, 3.9: STANDS,
                 4.05: {"head": 0, "face": {"turn": 1.02}}, 4.67: {"head": -1 * D, "face": {"turn": 1.06}}, 4.85: {"head": -4 * D, "face": {"turn": 1.8}}, 5.04: {"head": 3 * D}, 5.2: {"face": {"turn": 3}}, 5.33: {"head": 5 * D},
                 5.9: {"head": 4 * D}, 7.2: {"head": 5 * D}}, push=0),
    P.Act(left, {3.35: {"hand": {"at": at(690, 888), "drawing": "liftR", "turn": -22 * D}, "arm": {"stretch": .92}}, 3.5: {"hand": {"at": at(672, 902), "turn": -18 * D}, "arm": {"stretch": .8}}, 3.6: {"hand": {"at": at(590, 912), "drawing": "liftL", "turn": 0}, "arm": {"stretch": .62}},
                 3.71: {"hand": {"at": at(490, 866), "drawing": "grip"}, "arm": {"stretch": .95}, "elbow": {"stretch": .45}}, 3.85: {"hand": {"at": at(490, 864)}, "arm": {"stretch": 1.08}, "elbow": {"stretch": .3}}, 4.3: {"arm": {"stretch": 1.08}, "elbow": {"stretch": .3}}, 4.87: {"hand": {"at": by_left}, "arm": {"stretch": 1}, "elbow": {"stretch": .5}}}),
    P.Act(right, {3.7: {"hand": {"at": at(1332, 846), "turn": -62 * D}, "arm": {"stretch": .45}}, 4.0: {"hand": {"turn": -30 * D}, "arm": {"stretch": .85}}, 4.4: {"arm": {"stretch": 1.14}}, 4.95: {"hand": {"at": at(1332, 846), "drawing": "liftR", "turn": -22 * D}, "arm": {"stretch": 1.14}},
                  5.4: {"hand": {"drawing": "openR"}}, 5.75: {"hand": {"at": by_right, "turn": 0}, "arm": {"stretch": .82}}, 7.0: {"hand": {"turn": 3 * D}}}),
    held.animate(run_time=.12).set_value(1).at(GRIP),
    near.animate(run_time=7.5, rate_func=P.ease_in_out_sine).set_value(1),
    scene.camera.frame.animate(run_time=7.5, rate_func=P.ease_in_out_sine).set(width=CLOSE[0]).move_to(CLOSE[1]))

if __name__ == "__main__":
    P.run(scene)
