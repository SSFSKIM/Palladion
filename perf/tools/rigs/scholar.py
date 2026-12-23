"""The scholar of the cinematic study lifts his head from his scroll, sees something, and sinks back: five drawings of one
head, traced from two pictures (`P.trace`'s SVG), bent toward one another by his 40 marks (`scholar_marks.json`), beard and
hair coming after on springs. A development scene for `rig.drawings`.

    python3 perf/tools/rigs/scholar.py ~/.local/share/palladion-trace -o scholar.wire      # then pld-ir build, and any frame of it
"""
import argparse
import json
import re
from pathlib import Path

import numpy as np

from palladion import rate
from palladion.core import Group, Path as Outline, Scene, Tracker
from palladion.expr import eq, where
from palladion.rig.drawings import DrawnKeys, along, largest
from palladion.rig.spring import following

UNIT = 6.6 / 600  # units a pixel of the pictures: the head some 6.6 units high
HAIR = ("hLx", "hRx", "hLt", "hRt")
BEARD = ("stL", "stR", "r0L", "r0R", "r1L", "r1R")
TIP = ("r2L", "r2R", "r3L", "r3R", "btip")
FPS = 24
# Where along the row of drawings he stands, by the frame: he is still, goes down a little, comes up and past, settles.
ACT = [(0, 0.0), (18, 0.0), (23, -.14), (31, 1.07), (38, 1.0), (54, 1.0), (58, .93), (67, 3.08), (74, 3.0), (96, 3.0), (124, -.03),
       (134, 0.0), (150, 0.0)]


def shapes(svg: str):
    """(fill, verbs, points in the picture's pixels) of each path, back to front."""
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
                points.append((float(words[i]), float(words[i + 1])))
                i += 2
        yield tuple(int(fill.group(1)[j:j + 2], 16) / 255 for j in (0, 2, 4)), verbs, np.array(points)


def nearest(notes, picture: str, place) -> str:
    """The view of a picture that has a mark nearest to a place."""
    away = {v["name"]: min(np.hypot(*np.subtract(m, place)) for m in v["marks"].values())
            for v in notes["views"] if v["picture"] == picture}
    return min(away, key=away.get)


def drawings(folder: Path):
    """The drawings as (name, place along the row, marks, unseen marks, shapes), all with the point he turns about at 0."""
    notes = json.loads((Path(__file__).parent / "scholar_marks.json").read_text())
    traced = {p: list(shapes((folder / f"set-{p}.svg").read_text())) for p in notes["pictures"]}
    for v in notes["views"]:
        jaw, k = np.array(v["marks"]["jaw"]), v["size_against_others"] * UNIT
        here = lambda p: (np.asarray(p, dtype=float) - jaw) * (k, -k)  # noqa: E731
        own = [(fill, verbs, here(p)) for fill, verbs, p in traced[v["picture"]]
               if np.ptp(p[:, 0]) < 900 and nearest(notes, v["picture"], p.mean(0)) == v["name"]]
        yield v["name"], v["at"], {m: here(p) for m, p in v["marks"].items() if m != "jaw"}, v["unseen"], own


def scene(folder: Path) -> Scene:
    s = Scene(fps=FPS)
    beats = [s.beat((b - a) / FPS) for (a, _), (b, _) in zip(ACT, ACT[1:])]
    s.timeline = s.seq(*beats)
    turn = Tracker(key="turn")
    turn.value = (ACT[0][1], 0)
    for beat, (_, was), (_, to) in zip(beats, ACT, ACT[1:]):
        if to != was:
            turn.tween("value", to=(to, 0), during=beat, rate=rate.ease_in_out_sine)
    s.add(turn)
    art = list(drawings(folder))
    keys = DrawnKeys({name: marks for name, _, marks, _, _ in art}, unseen={name: unseen for name, _, _, unseen, _ in art})
    weights = along(turn.read("value", 0), [at for _, at, _, _, _ in art])

    def later(name: str, frequency: float, damping_ratio: float) -> dict:
        """The weights as a spring has them that follows them."""
        out = {}
        for i, w in enumerate(weights):
            t = Tracker(key=f"{name}{i}")
            t.value = (1.0 if i == 0 else 0.0, 0)
            t.step("value", following(w, frequency=frequency, damping_ratio=damping_ratio, dt=1 / FPS), during=s.timeline)
            s.add(t)
            out[keys.names[i]] = t.read("value", 0)
        return out

    sets = [dict(zip(keys.names, weights)), later("hair", 3.4, .42), later("beard", 3.0, .5), later("tip", 1.9, .42)]
    brows = Tracker(key="brows")
    brows.value = (0, 0)
    for k, up in ((3, .16), (5, .0), (7, .2), (9, 0.0)):
        brows.tween("value", to=(0, up), during=beats[k], rate=rate.ease_in_out_sine)
    lift = (0.0, brows.read("value", 1))
    shown = Tracker(key="shown")
    shown.step("value", lambda _: (largest(weights), 0), during=s.timeline, hold=True)
    s.add(brows, shown)
    paper = Outline([0, 1, 1, 1, 4], [(-8, -4.5), (8, -4.5), (8, 4.5), (-8, 4.5)], key="paper")
    paper.fill_color, paper.fill_opacity, paper.stroke_opacity = (.86, .72, .52), 1, 0
    s.add(paper)
    count = curves = 0
    for i, (name, _, _, _, own) in enumerate(art):
        g = Group(key=name)
        g.visible = where(eq(shown.read("value", 0), float(i)), 1.0, 0.0)
        g.translation = (0, 1.0, 0)
        for fill, verbs, points in own:
            o = keys.outline(name, verbs, points, late=[HAIR, BEARD, TIP], hands=["bLm", "bRm"])
            n = o.path(sets, {"bLm": lift, "bRm": lift}, key=f"shape{count}")
            n.fill_color, n.fill_opacity, n.stroke_opacity = fill, 1, 0
            g.add(n)
            count, curves = count + 1, curves + int(o.shape.pieces.sum())
        s.add(g)
    print(f"{count} shapes, {curves} curves; the farthest a mark goes to the next drawing: "
          + ", ".join(f"{a} to {b} {keys.farthest(a, [b]):.2f}" for a, b in zip(keys.names, keys.names[1:])))
    return s


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("folder", type=Path), ap.add_argument("-o", type=Path, required=True)
    a = ap.parse_args()
    wire = scene(a.folder.expanduser()).to_wire()
    a.o.write_bytes(wire)
    print(f"{len(wire) / 1e6:.2f} MB")
