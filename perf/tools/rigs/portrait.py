"""The boy's face, close: he looks, sees something, and goes through nine expressions, one hand saying the same. A development scene
for `rig.face`, `rig.form` and hands as drawings (`rig.drawings`). His head without hair and features and his hair are two pictures of an image model that lie exactly over each other,
traced into shapes (`P.trace`'s SVG); the features are drawn here, from places read off a third picture of him.

    python3 perf/tools/rigs/portrait.py -o portrait.wire            # the scene
    python3 perf/tools/rigs/portrait.py --sheet faces.svg [--turn]  # expressions side by side, or one face turned, in numbers
"""
import argparse
import re
from pathlib import Path

import numpy as np

from palladion import expr as X
from palladion.core import Group, Path as Outline, Scene, Tracker
from palladion.core.nodes import Updater
from palladion.rig.bend import bendable, once
from palladion.rig.drawings import DrawnKeys
from palladion.rig.face import EXPRESSIONS, Face
from palladion.rig.form import Form, Turn
from palladion.rig.pose import Controls, Pose, Way, _slopes, act, mix
from palladion.rig.skeleton import Moves, Placed, Reach, Skeleton
from palladion.rig.skin import Added, Between, Later, OnJoint, Pull
from palladion.rig.spring import following

ART, FPS = Path(__file__).parent / "portrait", 24


def shapes(svg: str):
    """(fill, stroke, its width, verbs, points) of each path, back to front."""
    colour = lambda m: m and tuple(int(m.group(1)[j:j + 2], 16) / 255 for j in (0, 2, 4))  # noqa: E731
    for tag in re.findall(r"<path[^>]*>", svg):
        fill, stroke = colour(re.search(r'fill="#(\w{6})"', tag)), colour(re.search(r'stroke="#(\w{6})"', tag))
        width, d = re.search(r'stroke-width="([\d.]+)"', tag), re.search(r' d="([^"]*)"', tag)
        verbs, points, words, i, cmd = [], [], re.findall(r"[A-Za-z]|-?[\d.]+", d.group(1)), 0, ""
        while i < len(words):
            if words[i].isalpha():
                cmd, i = words[i], i + 1
                if cmd in "Zz":
                    verbs.append(4)
                    continue
            verbs.append({"M": 0, "L": 1, "Q": 2, "C": 3}[cmd])
            for _ in range({"M": 1, "L": 1, "Q": 2, "C": 3}[cmd]):
                points.append((float(words[i]), float(words[i + 1])))
                i += 2
        yield fill, stroke, float(width.group(1)) if width else 0.0, verbs, np.array(points)


def at(*p):
    """Places in the picture (1536 x 864, y up), read off an enlargement of the features."""
    return [(680 + .17 * x, -290 - .17 * y) for x, y in p]


CHIN, COLLAR = (890, -650), (770, -755)
FORM = Form((780, -420), (230, 300, 196), view=(.56, 0), raised=[((935, -490), 34, 26)], neck=(765, -640))
FACE = dict(
    eyes={"right": at((335, 975), (380, 770), (625, 592), (780, 720), (832, 850), (420, 1050), (580, 1093), (760, 1050)),
          "left": at((1690, 790), (1668, 660), (1590, 572), (1475, 690), (1425, 900), (1640, 1000), (1545, 1032), (1450, 990))},
    brows={"right": at((245, 480), (420, 310), (690, 231), (850, 265), (912, 318)), "left": at((1805, 400), (1755, 285), (1655, 228), (1545, 268), (1492, 325))},
    mouth=at((955, 1548), (1080, 1578), (1200, 1586), (1320, 1572), (1440, 1542)))
#: His hair by places: how much of it comes after the head, its tips wholly.
HAIR = [((760, -180), 0), ((620, -330), 0), ((1010, -280), .2), ((520, -470), .2), ((800, -250), 0), ((880, -200), 0),
        ((560, -75), 1), ((900, -30), 1), ((1110, -100), 1), ((1130, -320), .9), ((345, -240), 1), ((350, -440), 1), ((590, -640), .8), ((870, -350), .5), ((680, -520), .6)]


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
HAND = .72  # pixels of the picture a cell's unit is
#: The arm that carries it: the elbow is below the picture.
ARM = Skeleton({"shoulder": (420, -1010), "elbow": (420, -1130), "hand": (420, -1560)}, {"arm": "shoulder elbow hand"})


def in_hand(x, y):
    """A place of a cell, about the wrist."""
    return ((x - 200) * HAND, (392 - y) * HAND)


#: The cut end of the arm on every drawing of the hand: it stays with the forearm, so the drawing bends at the wrist.
CUT = {"arm l": in_hand(144, 480), "arm r": in_hand(254, 480)}


def held(turn, m=np) -> dict:
    """How far the cut end goes in the hand's own frame as the hand turns on the forearm by `turn`."""
    c, s = m.cos(turn), m.sin(turn)
    return {n: (c * x + s * y - x, c * y - s * x - y) for n, (x, y) in CUT.items()}


class Portrait:
    def __init__(self):
        self.hands = DrawnKeys({n: {s: in_hand(*p) for s, p in zip(SPOTS, ps) if p} for n, ps in HANDS.items()})
        self.hand_art = {}
        for n in HANDS:
            traced = [(fill, verbs, np.stack(in_hand(*(points / 3).T), axis=1)) for fill, _, _, verbs, points in shapes((ART / f"hand-{n}.svg").read_text())]
            self.hand_art[n] = [(f, v, p) for f, v, p in traced if np.prod(np.ptp(p, axis=0)) > 25]
        ink, skin, shade, light = (.227, .102, .031), (.910, .565, .310), (.659, .353, .173), (.988, .784, .565)
        strip = lambda a, b, c, d, colour: (colour, [0, 1, 1, 1, 4], np.array([in_hand(a, 470), in_hand(b, 470), in_hand(d, 1000), in_hand(c, 1000)]))  # noqa: E731
        self.forearm = [strip(140, 149, 116, 126, ink), strip(248, 256, 282, 290, ink), strip(148, 250, 124, 284, skin), strip(148, 166, 124, 156, shade), strip(241, 250, 272, 284, light)]
        self.face = Face(FORM, **FACE)
        over = FORM.larger(1.32)
        neck = Between(FORM, OnJoint(COLLAR), (790, -655), (770, -745))
        # Turned towards us, the far side of his face comes out from under the hair that hung before it.
        self.ways = {"back": Added(over, Pull((985, -385), 110)), "head": Added(Added(neck, Pull(CHIN, 95)), Pull((985, -385), 80)), "hair": Added(Later(over, HAIR), Pull((980, -410), 125))}
        temple = Pull((965, -335), 95)
        self.art = {n: [] for n in self.ways}
        for name in ("bald", "hair"):
            for fill, _, _, verbs, points in shapes((ART / f"{name}.svg").read_text()):
                p = points / 3 * (1, -1)
                if np.prod(np.ptp(p, axis=0)) < 60:
                    continue
                if name == "bald":  # the far temple, which his hair covers in the picture he was drawn from
                    p = p + temple.weights(p) * (34, 0)
                self.art["head" if name == "bald" else "hair"].append((fill, verbs, p))
        k = .5522847498
        round_ = np.array([(1, 0), (1, k), (k, 1), (0, 1), (-k, 1), (-1, k), (-1, 0), (-1, -k), (-k, -1), (0, -1), (k, -1), (1, -k), (1, 0)])
        for at_, r in (((770, -330), (270, 210)), ((645, -480), (165, 142)), ((985, -400), (60, 95))):  # what one sees between the strands
            self.art["back"].append(((.205, .072, .01), [0, 3, 3, 3, 3, 4], round_ * r + at_))

    @staticmethod
    def poses(turn: Turn, jaw=0.0, body=Placed(*COLLAR, 0.0), late=None) -> dict:
        """The pose of each layer's way of bending; `late`: the head's turn as the tips of the hair have it."""
        towards = lambda v, m: m * .5 * ((v * v + .0009) ** .5 - v)  # noqa: E731  (0 for a turn away, rounded at 0)
        return {"back": (turn, (towards(turn.yaw, 90), 0.0)), "head": (((turn, body), (0.0, -1.0 * jaw)), (towards(turn.yaw, 60), 0.0)), "hair": ((turn, late or turn), (towards((late or turn).yaw, 200), 0.0))}

    @staticmethod
    def arm(at, turn, m=X) -> tuple:
        """The forearm's turn and the wrist's place, the hand at a point."""
        p = ARM.placed(Moves(reaches=(Reach("hand", at, bend=1.0, soft=.02),)), m)
        return p["elbow"].turn + np.pi, p["hand"], p["elbow"].turn + np.pi + turn

    def drawn(self, pose, look=(0.0, 0.0), blink=0.0, turn=Turn(), body=Placed(*COLLAR, 0.0), hand=None, wrist=0.0):
        """(verbs, points, colour, name, inside) back to front, in numbers."""
        poses = self.poses(turn, self.face.jaw(pose), body)
        for layer in ("back", "head", "face", "hair"):
            if layer == "face":
                for piece, p in self.face.drawn(self.face.values(pose, look=look, blink=blink, turn=turn, m=np)):
                    yield piece.draws.verbs, p, piece.colour, piece.name, piece.inside
                continue
            moved = self.ways[layer].moved(*poses[layer])
            for fill, verbs, points in self.art[layer]:
                o = bendable(verbs, points, self.ways[layer], moves=[moved], tolerance=.3)
                yield o.verbs, o.bent(moved), fill, "", None
        if hand is None:
            return
        lower, at, upper = self.arm(hand, wrist, np)
        weights = {n: pose.get(("hand", ("drawing", n)), 0.0) for n in HANDS}
        shown = max(weights, key=weights.get)
        outlines = [(self.hands.outline(shown, v, p, hands=tuple(CUT), reach=30, tolerance=.3), f) for f, v, p in self.hand_art[shown]]
        for a, art in ((upper, [(o.shape.verbs, o.points(weights, held(wrist)), f) for o, f in outlines]), (lower, [(v, p, f) for f, v, p in self.forearm])):
            c, s = np.cos(a), np.sin(a)
            for verbs, p, fill in art:
                yield verbs, p @ np.array([[c, s], [-s, c]]) + (at.x, at.y), fill, "", None


def controls(face: Face) -> Controls:
    return Controls(None, face.drawings | {"hand": tuple(HANDS)}, pairs=face.pairs, whole={"face": EXPRESSIONS})


class Acting:
    """What he does, as functions of the seconds."""

    #: When each expression has come, and how long it takes.
    SHOWS = [(1.62, "suspicious", .22), (3.12, "surprised", .13), (4.36, "happy", .20), (5.36, "laughing", .20), (7.05, "content", .40), (8.15, "sad", .60),
             (9.82, "angry", .16), (11.42, "afraid", .15), (13.50, "sleepy", .55), (15.30, "content", .35)]
    #: Where he looks: when, to positive x and up.
    LOOKS = [(1.10, .90, .05), (2.35, .60, .0), (2.60, .95, .1), (4.30, .75, .05), (7.70, .25, -.55), (9.00, .05, -.60), (9.72, .85, .0), (11.36, 1.0, .12), (13.2, .3, -.15),
             (15.02, -.75, .02)]
    #: What his hand shows, and where it is (from the picture's left upper corner, y up) and how far it bends at the wrist.
    SIGNS = [(0, "loose"), (3.30, "point"), (4.40, "spread"), (6.3, "loose"), (9.72, "fist"), (11.44, "flat"), (15.0, "loose"), (15.55, "thumb")]
    HAND = [(0, 300, -1250, 0), (3.02, 300, -1250, 0), (3.34, 262, -590, -.22), (3.5, 258, -622, -.12), (4.1, 258, -632, -.14), (4.42, 250, -600, .16), (4.62, 200, -606, -.24),
            (4.82, 262, -596, .14), (5.02, 205, -606, -.24), (5.22, 260, -600, .13), (5.42, 212, -616, -.20), (5.65, 250, -640, .0), (6.3, 290, -1250, 0), (9.60, 290, -1250, .1),
            (9.86, 240, -640, -.20), (10.02, 246, -672, -.10), (10.5, 246, -672, -.10), (10.62, 243, -636, -.16), (10.72, 247, -682, -.06), (11.2, 246, -672, -.10),
            (11.52, 268, -560, -.02), (11.75, 262, -582, -.08), (12.9, 260, -600, -.08), (13.6, 290, -1250, .0), (15.1, 290, -1250, .1), (15.58, 262, -612, -.30),
            (15.76, 258, -644, -.20), (17, 258, -646, -.21)]
    BLINKS = (.70, 3.02, 4.26, 6.98, 8.72, 9.70, 12.95, 15.05, 16.3)
    #: The head: when, yaw, pitch, roll, and how far up.
    HEAD = [(0, 0, 0, 0, 0), (1.14, 0, 0, 0, 0), (1.55, .16, -.02, -.02, -4), (2.9, .19, -.05, -.05, -8), (3.02, .20, -.07, -.05, -12), (3.20, .04, .09, .02, 14), (3.45, .06, .06, .01, 9),
            (4.22, .07, .05, .0, 7), (4.32, .07, -.02, .0, 0), (4.55, .12, .06, -.06, 6), (5.25, .10, .03, -.05, 2), (5.50, .02, .17, -.09, 8), (6.8, .04, .12, -.07, 4),
            (7.3, .06, .0, -.02, 0), (8.5, .02, -.19, .05, -14), (9.62, .0, -.21, .06, -16), (9.88, .20, -.08, -.03, -6), (11.2, .23, -.10, -.05, -10), (11.30, .24, -.11, -.05, -12),
            (11.52, -.08, .07, .05, -4), (13.0, -.05, .04, .03, -10), (13.35, .0, -.06, .0, -14), (13.95, .02, .18, -.06, 6), (14.7, .02, .14, -.05, 2), (15.0, .0, -.04, .0, -8),
            (15.45, -.30, .02, .05, 2), (17, -.31, .03, .06, 0)]
    END = 17.0

    def __init__(self, of: Controls):
        now, keys = of.pose({"face": "calm"}), {}
        keys[0.0] = now
        for t, name, quick in self.SHOWS:  # it holds, goes a little past, and settles
            to = of.pose({"face": name})
            keys[t - quick], keys[t], keys[t + .20] = now, mix(now, to, 1.10), to
            now = to
        rest = of.pose({"face": "calm"})
        sign = of.pose({"hand": "loose"})
        for t, name in self.SIGNS[1:]:
            keys[t - .17], sign = keys.get(t - .17, of.pose()) | sign, of.pose({"hand": name})
            keys[t] = keys.get(t, of.pose()) | sign
        rest = rest | {"hand": "loose"}
        t = np.array([h[0] for h in self.HAND], float)
        self.hand = [Way(t, y, _slopes(t, y)) for y in np.array([h[1:] for h in self.HAND], float).T]
        self.ways = act(keys, rest, overlap={"mouth": .05, "right brow": -.03, "left brow": -.03})
        t = np.array([h[0] for h in self.HEAD], float)
        self.head = [Way(t, y, _slopes(t, y)) for y in np.array([h[1:] for h in self.HEAD], float).T]
        x, y, was = [0.0], [(0.0, 0.0)], (0.0, 0.0)
        for when, *to in self.LOOKS:
            x += [when, when + .085]
            y += [was, tuple(to)]
            was = tuple(to)
        self.look = [Way(np.array(x), v, np.zeros(len(x))) for v in np.array(y).T]

    def blink(self, t):
        """1 with the lids shut: quick to close, slower to open."""
        out = np.zeros_like(np.asarray(t, float))
        for b in self.BLINKS:
            u = np.asarray(t, float) - b
            smooth = lambda v: np.clip(v, 0, 1) ** 2 * (3 - 2 * np.clip(v, 0, 1))  # noqa: E731
            out = np.maximum(out, smooth((u + .09) / .09) * (1 - smooth((u - .05) / .17)))
        return out

    def shakes(self, t) -> tuple:
        """How far he bobs as he laughs, and trembles in fear."""
        t = np.asarray(t, float)
        within = lambda a, b: np.clip((t - a) / .25, 0, 1) * np.clip((b - t) / .3, 0, 1)  # noqa: E731
        return within(5.4, 6.9) * np.sin(2 * np.pi * 4.2 * t), within(11.5, 12.9) * np.sin(2 * np.pi * 8.2 * t)

    def rows(self, t) -> dict:
        """Everything in numbers at the seconds t: the face's controls that ever change, and the rest by name."""
        t = np.asarray(t, float)
        laugh, fear = self.shakes(t)
        breath = np.sin(2 * np.pi * t / 3.4)
        yaw, pitch, roll, up = (w(t) for w in self.head)
        body = -2.0 * breath * 0 + 3.0 * breath + 5.0 * laugh
        out = {"yaw": yaw + .008 * np.sin(1.7 * t), "pitch": pitch + .022 * laugh, "roll": roll + .008 * fear + .006 * np.sin(1.1 * t + 1), "x": 2.0 * fear, "y": up + 1.3 * body, "body": body,
               "look x": self.look[0](t), "look y": self.look[1](t), "blink": self.blink(t),
               "hand x": self.hand[0](t) + 7 * fear, "hand y": self.hand[1](t) + body, "wrist": self.hand[2](t) + .03 * fear}
        for (part, (_, name)), way in self.ways.items():
            v = way(t)
            if np.any(way.values != 0):
                out[part, name] = v
        return out


def told(row) -> dict:
    """What `Face.values` and `Portrait.poses` take, from a row's values."""
    return dict(pose={(k[0], ("drawing", k[1])): v for k, v in row.items() if isinstance(k, tuple)}, look=(row["look x"], row["look y"]), blink=row["blink"],
                turn=Turn(row["yaw"], row["pitch"], row["roll"], row["x"], row["y"]), body=Placed(COLLAR[0], COLLAR[1] + row["body"], 0.0),
                hand=(row["hand x"], row["hand y"]), wrist=row["wrist"])


def scene() -> Scene:
    boy, s, now = Portrait(), Scene(fps=FPS), X.time()
    acting = Acting(controls(boy.face))
    s.timeline = s.seq(s.beat(acting.END))
    t = np.arange(0, round(acting.END * FPS) + 1) / FPS
    rows = acting.rows(t)
    table = X.SampledTable(0, acting.END, np.stack(list(rows.values()), axis=1))
    say = told({n: X.sampled(table, now, i) for i, n in enumerate(rows)})
    moments = [told({n: float(v[k]) for n, v in rows.items()}) for k in range(0, len(t), 4)]
    turn, pose = say["turn"], say["pose"]

    def after(name, target, frequency, damping):
        """A little more than the head does, on a spring."""
        k = Tracker(key=f"late {name}")
        k.value = (0, 0)
        one = Updater()
        for node, step in following(k, 1.35 * target, frequency=frequency, damping_ratio=damping, dt=1 / FPS):
            node.step("value", step, during=s.timeline, updater=one)
            s.add(node)
        return k.read("value", 0)

    late = Turn(*(after(n, v, f, .26) for (n, v), f in zip(turn._asdict().items(), (2.3, 2.5, 2.1, 2.6, 2.7))))
    poses, jaw = boy.poses(turn, boy.face.jaw(pose), say["body"], late), boy.face.jaw
    figure, count = Group(key="boy"), [0, 0]
    for layer in ("back", "head", "face", "hair"):
        if layer == "face":
            values = boy.face.values(pose, look=say["look"], blink=say["blink"], turn=turn)
            figure.add(boy.face.nodes({p: once(v, s.add, f"face {p}") for p, v in values.items()}))
            continue
        way, into = boy.ways[layer], Group(key=layer)
        goes = once(way.moves(*poses[layer]), s.add, layer)
        most = [way.moved(*boy.poses(m["turn"], jaw(m["pose"]), m["body"], Turn(*(1.5 * v for v in m["turn"])))[layer]) for m in moments]
        for i, (fill, verbs, points) in enumerate(boy.art[layer]):
            o = bendable(verbs, points, way, moves=most[::3], tolerance=.06)
            n = o.path(goes, key=f"{layer} {i}")
            n.fill_color, n.fill_opacity, n.stroke_opacity = fill, 1, 0
            into.add(n)
            count = [count[0] + 1, count[1] + int(o.pieces.sum())]
        figure.add(into)
    lower, at, upper = boy.arm(say["hand"], say["wrist"])
    forearm = Group(key="forearm")
    for i, (fill, verbs, points) in enumerate(boy.forearm):
        n = Outline(verbs, points, key=f"forearm {i}")
        n.fill_color, n.fill_opacity, n.stroke_opacity = fill, 1, 0
        forearm.add(n)
    hand = boy.hands.nodes(boy.hand_art, {n: pose.get(("hand", ("drawing", n)), 0.0) for n in HANDS}, keep=s.add, during=s.timeline, key="hand", moved=held(say["wrist"], X), reach=30, tolerance=.06)
    for g, a in ((hand, upper), (forearm, lower)):
        g.translation, g.rotation = (at.x, at.y, 0), (0, 0, X.sin(a / 2), X.cos(a / 2))
        figure.add(g)
    size = 8.2 / 864
    figure.scale, figure.translation = (size, size, 1), (-760 * size, 435 * size, 0)
    sky = Outline([0, 1, 1, 1, 4], [(-8, -5), (8, -5), (8, 5), (-8, 5)], key="sky")
    sky.fill_color, sky.fill_opacity, sky.stroke_opacity = (.80, .88, .86), 1, 0
    s.add(sky, figure)
    print(f"{count[0]} shapes of the head and hair in {count[1]} curves, {len(boy.face.pieces)} of the face")
    return s


def svg(cells, out: Path, cols=4, box=(-8, 0, 1190, 864), width=1600) -> None:
    """Pictures side by side: `cells` (name, what `Portrait.drawn` gives)."""
    x0, y0, w, h = box
    rows, defs, body = -(-len(cells) // cols), [], []
    for i, (name, pieces) in enumerate(cells):
        inside = []
        for verbs, p, colour, called, within in pieces:
            d, k = [], 0
            for v in map(int, verbs):
                n = (1, 1, 2, 3, 0)[v]
                d.append("MLQCZ"[v] + " ".join(f"{x:.1f},{-y:.1f}" for x, y in p[k:k + n]))
                k += n
            d, key = "".join(d), f"c{i}-{called}".replace(" ", "-")
            if called.endswith(("white", "inside")):
                defs.append(f'<clipPath id="{key}"><path d="{d}"/></clipPath>')
            clip = f' clip-path="url(#c{i}-{within.replace(" ", "-")})"' if within else ""
            inside.append(f'<path d="{d}" fill="#{"".join("%02x" % round(255 * c) for c in colour)}"{clip}/>')
        body.append(f'<svg x="{i % cols * w}" y="{i // cols * h}" width="{w}" height="{h}" viewBox="{x0} {y0} {w} {h}"><rect x="{x0}" y="{y0}" width="{w}" height="{h}" fill="#e9dcc3"/>'
                    f'{"".join(inside)}<text x="{x0 + 14}" y="{y0 + 40}" font-size="34">{name}</text></svg>')
    out.write_text(f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{width * rows * h / (cols * w):.0f}" viewBox="0 0 {cols * w} {rows * h}">'
                   f'<defs>{"".join(defs)}</defs>{"".join(body)}</svg>')


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("-o", type=Path), ap.add_argument("--sheet", type=Path), ap.add_argument("--turn", action="store_true"), ap.add_argument("--at", type=float, nargs="*")
    a = ap.parse_args()
    if a.sheet:
        boy = Portrait()
        of = controls(boy.face)
        if a.at:
            acting = Acting(of)
            rows = [{n: float(v) for n, v in acting.rows(t).items()} for t in a.at]
            cells = [(f"{t:.2f}", boy.drawn(**told(row))) for t, row in zip(a.at, rows)]
        elif a.turn:
            cells = [(f"{name} {yaw:+.2f} {pitch:+.2f}", boy.drawn(of.pose({"face": name}), look=(yaw, pitch), turn=Turn(yaw, pitch, -.25 * yaw)))
                     for name, pitch in (("calm", .22), ("happy", 0.0), ("angry", -.22)) for yaw in (-.45, -.2, .2, .4)]
        else:
            cells = [(n, boy.drawn(of.pose({"face": n}), look=(.5, 0))) for n in EXPRESSIONS]
        svg(cells, a.sheet, cols=5)
    else:
        wire = scene().to_wire()
        a.o.write_bytes(wire)
        print(f"{len(wire) / 1e6:.2f} MB")
