"""The boy's face, close: he looks, sees something, and goes through eight expressions. A development scene for `rig.face` and
`rig.form`. His head without hair and features and his hair are two pictures of an image model that lie exactly over each other,
traced into shapes (`P.trace`'s SVG); the features are drawn here, from places read off a third picture of him.

    python3 perf/tools/rigs/portrait.py -o portrait.wire            # the scene
    python3 perf/tools/rigs/portrait.py --sheet faces.svg [--turn]  # expressions side by side, or one face turned, in numbers
"""
import argparse
from pathlib import Path

import numpy as np

from boy import shapes  # the shapes of a traced SVG

from palladion import expr as X
from palladion.core import Group, Path as Outline, Scene, Tracker
from palladion.rig.bend import bendable, once
from palladion.rig.face import EXPRESSIONS, Face
from palladion.rig.form import Form, Turn
from palladion.rig.pose import Controls, Pose, Way, _slopes, act, mix
from palladion.rig.skeleton import Placed
from palladion.rig.skin import Added, Between, Later, OnJoint, Pull
from palladion.rig.spring import following

ART, FPS = Path(__file__).parent / "portrait", 24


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


class Portrait:
    def __init__(self):
        self.face = Face(FORM, **FACE)
        over = FORM.larger(1.32)
        neck = Between(FORM, OnJoint(COLLAR), (790, -655), (770, -745))
        self.ways = {"back": over, "head": Added(neck, Pull(CHIN, 95)), "hair": Later(over, HAIR)}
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
        for at_, r in (((770, -330), (270, 210)), ((640, -480), (150, 130)), ((985, -400), (60, 95))):  # what one sees between the strands
            self.art["back"].append(((.205, .072, .01), [0, 3, 3, 3, 3, 4], round_ * r + at_))

    @staticmethod
    def poses(turn: Turn, jaw=0.0, body=Placed(*COLLAR, 0.0), late=None) -> dict:
        """The pose of each layer's way of bending; `late`: the head's turn as the tips of the hair have it."""
        return {"back": (turn,), "head": ((turn, body), (0.0, -1.0 * jaw)), "hair": (turn, late or turn)}

    def drawn(self, pose, look=(0.0, 0.0), blink=0.0, turn=Turn(), body=Placed(*COLLAR, 0.0)):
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


def controls(face: Face) -> Controls:
    return Controls(None, face.drawings, pairs=face.pairs, whole={"face": EXPRESSIONS})


class Acting:
    """What he does, as functions of the seconds."""

    #: When each expression has come, and how long it takes.
    SHOWS = [(1.62, "suspicious", .22), (3.12, "surprised", .13), (4.36, "happy", .20), (5.36, "laughing", .20), (7.05, "content", .40), (8.15, "sad", .60),
             (9.82, "angry", .16), (11.42, "afraid", .15), (13.50, "sleepy", .55), (15.30, "content", .35)]
    #: Where he looks: when, to positive x and up.
    LOOKS = [(1.10, .90, .05), (2.35, .60, .0), (2.60, .95, .1), (4.30, .75, .05), (7.70, .25, -.55), (9.00, .05, -.60), (9.72, .85, .0), (11.36, 1.0, .12), (13.2, .3, -.15),
             (15.02, -.75, .02)]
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
               "look x": self.look[0](t), "look y": self.look[1](t), "blink": self.blink(t)}
        for (part, (_, name)), way in self.ways.items():
            v = way(t)
            if np.any(way.values != 0):
                out[part, name] = v
        return out


def told(row) -> dict:
    """What `Face.values` and `Portrait.poses` take, from a row's values."""
    return dict(pose={(k[0], ("drawing", k[1])): v for k, v in row.items() if isinstance(k, tuple)}, look=(row["look x"], row["look y"]), blink=row["blink"],
                turn=Turn(row["yaw"], row["pitch"], row["roll"], row["x"], row["y"]), body=Placed(COLLAR[0], COLLAR[1] + row["body"], 0.0))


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
        k.step("value", following(1.35 * target, frequency=frequency, damping_ratio=damping, dt=1 / FPS), during=s.timeline)
        s.add(k)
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
    size = 8 / 864
    figure.scale, figure.translation = (size, size, 1), (-760 * size, 440 * size, 0)
    sky = Outline([0, 1, 1, 1, 4], [(-8, -5), (8, -5), (8, 5), (-8, 5)], key="sky")
    sky.fill_color, sky.fill_opacity, sky.stroke_opacity = (.80, .88, .86), 1, 0
    s.add(sky, figure)
    print(f"{count[0]} shapes of the head and hair in {count[1]} curves, {len(boy.face.pieces)} of the face")
    return s


def svg(cells, out: Path, cols=4, box=(300, -20, 880, 884), width=1600) -> None:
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
