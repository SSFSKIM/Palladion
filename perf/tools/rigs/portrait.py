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

from palladion.rig.bend import Marks, bendable
from palladion.rig.face import EXPRESSIONS, Face
from palladion.rig.form import Form, Turn
from palladion.rig.pose import Controls
from palladion.rig.skeleton import Placed
from palladion.rig.skin import Added, Between, OnJoint, Pull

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
#: The tips of his hair, which come after the head.
TIPS = {"top left": (560, -75), "top": (900, -30), "top right": (1110, -100), "right": (1130, -320), "left": (345, -240), "low left": (350, -440), "nape": (590, -640),
        "fringe": (870, -350), "side": (680, -520)}
ROOTS = {"crown": (760, -180), "temple": (620, -330), "far temple": (1010, -280), "behind": (520, -470), "brow": (800, -250)}


class Portrait:
    def __init__(self):
        self.face = Face(FORM, **FACE)
        over = FORM.larger(1.32)
        neck = Between(FORM, OnJoint(COLLAR), (790, -655), (770, -745))
        self.marks = Marks(TIPS | ROOTS)
        self.ways = {"back": over, "head": Added(neck, Pull(CHIN, 95)), "hair": Added(over, self.marks)}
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

    def poses(self, turn: Turn, jaw=0.0, body=Placed(*COLLAR, 0.0), late=None) -> dict:
        """The pose of each layer's way of bending."""
        late = late or [(0.0, 0.0)] * len(self.marks)
        return {"back": (turn,), "head": ((turn, body), (0.0, -jaw)), "hair": (turn, late)}

    def drawn(self, pose, look=(0.0, 0.0), blink=0.0, turn=Turn()):
        """(verbs, points, colour, name, inside) back to front, in numbers."""
        poses = self.poses(turn, self.face.jaw(pose))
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
    ap.add_argument("-o", type=Path), ap.add_argument("--sheet", type=Path), ap.add_argument("--turn", action="store_true")
    a = ap.parse_args()
    if a.sheet:
        boy = Portrait()
        of = controls(boy.face)
        if a.turn:
            cells = [(f"{name} {yaw:+.2f} {pitch:+.2f}", boy.drawn(of.pose({"face": name}), look=(yaw, pitch), turn=Turn(yaw, pitch, -.25 * yaw)))
                     for name, pitch in (("calm", .22), ("happy", 0.0), ("angry", -.22)) for yaw in (-.45, -.2, .2, .4)]
        else:
            cells = [(n, boy.drawn(of.pose({"face": n}), look=(.5, 0))) for n in EXPRESSIONS]
        svg(cells, a.sheet)
