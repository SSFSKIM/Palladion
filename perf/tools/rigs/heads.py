"""A head that turns, made of five drawings of it: each drawing bends by its own marks toward where the next one has them,
and the two change places on the frame halfway, at the fastest moment. A development scene for `LinearPath` and marks; the
drawings are a traced picture (`P.trace`'s SVG of the cinematic study's scholar).

    python3 perf/tools/rigs/heads.py heads.svg -o heads.wire      # then pld-ir build, and any frame of it
"""
import argparse
import re
from pathlib import Path

import numpy as np

from palladion import rate
from palladion.core import Group, Path as Outline, Scene, Tracker
from palladion.expr import where
from palladion.rig.bend import Marks, bendable

# Where the marks stand on each drawing, in the picture's pixels at 2000 x 1125; the drawings from left to right.
NAMES = "crown browL browR eyeL eyeR nose mouth jawL jawR beard hairL hairR".split()
PLACES = [
    [(212, 226), (95, 365), (205, 340), (127, 438), (202, 425), (143, 574), (187, 572), (95, 640), (300, 640), (188, 898), (45, 400), (405, 390)],
    [(612, 226), (568, 312), (680, 306), (590, 385), (674, 382), (653, 522), (643, 545), (520, 640), (735, 640), (633, 906), (430, 415), (775, 400)],
    [(1000, 226), (945, 312), (1072, 306), (966, 380), (1051, 380), (1011, 522), (1011, 545), (895, 640), (1130, 640), (1023, 907), (810, 415), (1172, 400)],
    [(1385, 226), (1405, 310), (1500, 306), (1425, 388), (1497, 382), (1522, 520), (1485, 545), (1325, 640), (1550, 640), (1441, 905), (1197, 420), (1545, 310)],
    [(1770, 226), (1850, 312), (1895, 312), (1876, 392), (1886, 392), (1960, 520), (1912, 545), (1740, 640), (1945, 660), (1868, 905), (1582, 440), (1910, 300)],
]
CENTRE = [(212, 560), (612, 560), (1000, 560), (1385, 560), (1770, 560)]
# Marks a drawing doesn't show: their places above say only where the other drawings' go. In profile the far eye stands
# behind the near one, and a mark there would pull the near eye wide.
UNSEEN = {4: ("eyeR", "browR")}
UNIT = 6.4 / 680  # the head 6.4 units high


def shapes(svg: str):
    """(fill, verbs, points in the picture's pixels) of each path, back to front."""
    size = re.search(r'viewBox="0 0 ([\d.]+)', svg)
    k = 2000 / float(size.group(1)) if size else 2000 / 3072
    for tag in re.findall(r"<path[^>]*>", svg):
        fill, d = re.search(r'fill="#(\w{6})"', tag), re.search(r' d="([^"]*)"', tag)
        if not fill or not d:
            continue
        verbs, points, words, i, cmd = [], [], re.findall(r"[A-Za-z]|-?[\d.]+", d.group(1)), 0, ""
        while i < len(words):
            if words[i].isalpha():
                cmd, i = words[i], i + 1
                if cmd in "Zz":
                    verbs.append(4)
                    continue
            verbs.append({"M": 0, "L": 1, "Q": 2, "C": 3}[cmd])
            for _ in range({"M": 1, "L": 1, "Q": 2, "C": 3}[cmd]):
                points.append((float(words[i]) * k, float(words[i + 1]) * k))
                i += 2
        yield tuple(int(fill.group(1)[j:j + 2], 16) / 255 for j in (0, 2, 4)), verbs, np.array(points)


def scene(svg: str, seconds: float = 5.0, fps: int = 24) -> Scene:
    s = Scene(fps=fps)
    beats = [s.beat(seconds * w) for w in (.12, .08, .2, .12, .18, .1, .2)]
    s.timeline = s.seq(*beats)
    turn, late = Tracker(key="turn"), Tracker(key="late")
    turn.value, at = (2, 0), 2
    for beat, to in zip(beats, (2, 4, 4, 0, 0, 2, 2)):
        if to != at:
            turn.tween("value", to=(to, 0), during=beat, rate=rate.ease_in_out_sine)
        at = to
    x = turn.read("value", 0)
    # The hair and the beard come after, on a spring: its place and its speed, once a frame.
    late.value, pull, hold = (2, 0), 130.0, 13.0

    def follow(v):
        speed = v.value[1] + (pull * (x - v.value[0]) - hold * v.value[1]) * v.dt
        return v.value[0] + speed * v.dt, speed

    late.step("value", follow, during=s.timeline)
    s.add(turn, late)
    places = np.array([[((px - cx) * UNIT, (cy - py) * UNIT) for px, py in row] for row, (cx, cy) in zip(PLACES, CENTRE)])
    # Where each mark is at any turn: on the straight way from one drawing's place to the next one's, and on past the ends.
    aim = []
    for m, name in enumerate(NAMES):
        share = {"beard": 1.0, "hairL": .4, "hairR": .4}.get(name, 0.0)
        t = x + (late.read("value", 0) - x) * share if share else x
        xy = []
        for c in (0, 1):
            way = [float(places[i, m, c]) + (t - i) * float(places[i + 1, m, c] - places[i, m, c]) for i in range(4)]
            xy.append(where(t < 1, way[0], where(t < 2, way[1], where(t < 3, way[2], way[3]))))
        aim.append(tuple(xy))
    paper = Outline([0, 1, 1, 1, 4], [(-8, -4.5), (8, -4.5), (8, 4.5), (-8, 4.5)], key="paper")
    paper.fill_color, paper.fill_opacity, paper.stroke_opacity = (.478, .635, .482), 1, 0
    s.add(paper)
    heads = [Group(key=f"head{i}") for i in range(5)]
    for i, g in enumerate(heads):
        g.visible = where((x >= i - .5) & (x < i + .5) if i else x < .5, 1.0, 0.0)
        seen = [m for m, name in enumerate(NAMES) if name not in UNSEEN.get(i, ())]
        g.marks = Marks({NAMES[m]: places[i, m] for m in seen})
        g.moves = [(aim[m][0] - float(places[i, m, 0]), aim[m][1] - float(places[i, m, 1])) for m in seen]
    count = 0
    for fill, verbs, points in shapes(svg):
        i = int(np.argmin([abs(points[:, 0].mean() - cx) for cx, _ in CENTRE]))
        if np.ptp(points[:, 0]) > 450:
            continue  # the paper behind them all
        b = bendable(verbs, (points - CENTRE[i]) * (UNIT, -UNIT), heads[i].marks)
        n = b.path(heads[i].moves, key=f"shape{count}")
        n.fill_color, n.fill_opacity, n.stroke_opacity = fill, 1, 0
        heads[i].add(n)
        count += 1
    s.add(*heads)
    return s


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("svg", type=Path), ap.add_argument("-o", type=Path, required=True)
    a = ap.parse_args()
    wire = scene(a.svg.read_text()).to_wire()
    a.o.write_bytes(wire)
    print(f"{len(wire) / 1e6:.2f} MB")
