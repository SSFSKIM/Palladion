"""A small boy looks up, walks, stops, waves and runs out of the picture: a development scene for the whole of `rig`, a figure
cut from one picture. His parts are drawings of an image model, traced into shapes (`P.trace`'s SVG) with no change by hand:
one arm and one leg, each a whole drawing that bends; a tunic whose hem goes with his thighs; hair and a sash that come after.

    python3 perf/tools/rigs/boy.py -o boy.wire [--backdrop ~/.local/share/palladion-trace] [--walk natural --push 1.4]
"""
import argparse
import re
from pathlib import Path

import numpy as np

from palladion import expr as X
from palladion.core import Group, Path as Outline, Scene, Tracker
from palladion.rig.bend import Marks, bendable
from palladion.rig.chain import Chain
from palladion.rig.loose import Loose, hanging
from palladion.rig.pose import Controls, act
from palladion.rig.skeleton import Skeleton
from palladion.rig.skin import Between, OnJoint
from palladion.rig.spring import following
from palladion.rig.walk import GAITS, Sole, Walk, together

ART, FPS, ZOOM, GROUND, DEG = Path(__file__).parent / "boy", 24, 4.3, -2.95, np.pi / 180


class Part:
    """A piece of the sheet: `at` is where its pixel `pixel` lies on the figure as drawn, `size` how many units a pixel is."""

    def __init__(self, name, pixel, at, size):
        self.name, self.pixel, self.at, self.size = name, np.array(pixel, float), np.array(at, float), size

    def __call__(self, *p):
        return self.at + (np.asarray(p, float) - self.pixel) * (self.size, -self.size)

    def shapes(self):
        for fill, _, _, verbs, points in shapes((ART / f"{self.name}.svg").read_text()):
            if fill != (0, 192 / 255, 96 / 255):  # the sheet's green, seen through a gap
                if self.name == "tunic" and np.ptp(points[:, 1]) / 3 < 130 and np.hypot(*(points.mean(0) / 3 - (117, 71))) < 12 and fill[0] < .6:
                    fill = (.71, .45, .25)  # through the armhole one sees his side, not the cloth's back
                yield fill, verbs, self.at + (points / 3 - self.pixel) * (self.size, -self.size)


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


LEG, ARM, TUNIC = Part("leg", (59, 35), (0, .52), .0014), Part("arm", (36, 39), (.004, .855), .00118), Part("tunic", (117, 62), (.004, .855), .0018)
BELT, HEAD = Part("belt", (112, 40), (-.002, .625), .00096), Part("head", (98, 205), (0, .955), .00145)
HAIR = Part("hair", (195, 186), HEAD(102, 136), .0013)
KNOT = BELT(98, 39)
TAIL, TAIL2, HAND = Part("tail", (112, 29), KNOT, .00112), Part("tail2", (53, 16), KNOT, .00125), Part("hand", (87, 178), ARM(43, 291), .00092)
JOINTS = {"hips": (0, .54), "chest": (0, .73), "neck": (0, .90), "head": HEAD(98, 190), "shoulder": ARM(36, 39), "elbow": ARM(30, 176), "hand": ARM(43, 291),
          "hip": LEG(59, 35), "knee": LEG(50, 181), "foot": LEG(41, 363)}
SOLE = Sole(LEG(41, 363)[1], .0014 * 28, .0014 * 69)
TIP = ARM(47, 388)
SASH = [TAIL(*p) for p in ((112, 29), (107, 101), (95, 181), (72, 261), (55, 351), (35, 433))]
SASH2 = [TAIL2(*p) for p in ((53, 16), (48, 90), (40, 160), (35, 228))]


def figure() -> Skeleton:
    return Skeleton(JOINTS, {"body": "hips chest neck head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot"}, sides=("arm", "leg"), profile="right")


class Boy:
    """The figure in a scene: `walks` as (walk, when it begins), `ways` his controls through an act, `waving` when his hand is
    open, `blinks` the moments his eyes close. `group` holds him, in units where he is 1.26 high and began at 0."""

    def __init__(self, s: Scene, seconds: float, walks, ways=None, waving=None, blinks=(), key=""):
        sk = walks[0][0].of
        self.s, self.sk, self.walks, self.key, self.count, now = s, sk, walks, key, [0, 0, 0], X.time()
        ways = ways or {}
        times = np.arange(0, round(seconds * FPS) + 1) / FPS
        names = list(ways)
        table = X.SampledTable(0, times[-1], np.stack([ways[n](times) for n in names], axis=1)) if names else None
        self.joints = joints = self._solved({n: X.sampled(table, now, i) for i, n in enumerate(names)}, now, X)
        poses = [self._solved({n: float(ways[n](t)) for n in names}, t, np) for t in times[::3]]
        layer = {}
        for name in ("far arm", "far leg", "near leg", "head", "tunic", "hair", "sash", "belt", "near arm"):
            layer[name] = Group(key=key + name)

        # Legs: one drawing from the thigh to the toes. Arms: one from the shoulder to the fingers.
        leg = Between(Chain([JOINTS[j] for j in ("hip", "knee", "foot")], round=.10, across=.05), OnJoint(JOINTS["foot"]), LEG(41, 330), LEG(41, 378))
        arm = Chain([JOINTS["shoulder"], JOINTS["elbow"], JOINTS["hand"], TIP], round=(.07, .04), across=(.03, .025))
        for side, near in (("left", "far"), ("right", "near")):
            tint = 0.0 if near == "near" else .30
            a, b, d = (joints[f"{side} {j}"] for j in ("hip", "knee", "foot"))
            self._draw(layer[f"{near} leg"], LEG, leg, leg.moves([a[:2], b[:2], d[:2]], d),
                       [leg.moved([p[f"{side} {j}"][:2] for j in ("hip", "knee", "foot")], p[f"{side} foot"]) for p in poses], f"{near} leg", tint)
            a, b, d = (joints[f"{side} {j}"] for j in ("shoulder", "elbow", "hand"))

            def tip(p, m):
                x, y = np.subtract(TIP, JOINTS["hand"])
                return p.x + m.cos(p.turn) * x - m.sin(p.turn) * y, p.y + m.sin(p.turn) * x + m.cos(p.turn) * y

            sample = [arm.moved([p[f"{side} {j}"][:2] for j in ("shoulder", "elbow", "hand")] + [tip(p[f"{side} hand"], np)]) for p in poses]
            moves = arm.moves([a[:2], b[:2], d[:2], tip(d, X)])
            if near == "far" or waving is None:
                self._draw(layer[f"{near} arm"], ARM, arm, moves, sample, f"{near} arm", tint)
            else:  # he waves with his hand open: another drawing of it, and an arm that ends at the wrist
                closed, opened = Group(key=key + "hand closed"), Group(key=key + "hand open")
                closed.visible, opened.visible = 1.0 - waving, waving
                self._draw(closed, ARM, arm, moves, sample, "near arm")
                self._draw(opened, Part("bare", ARM.pixel, ARM.at, ARM.size), arm, moves, sample, "near arm bare")
                on = OnJoint(JOINTS["hand"])  # the hand is drawn upwards, the arm downwards
                self._draw(opened, HAND, on, on.moves(d._replace(turn=d.turn + np.pi)), [np.zeros((3, 2))], "open hand")
                layer["near arm"].add(closed, opened)

        half = joints["chest"].turn * .4
        self._cloth(layer, half)
        self._head(layer, blinks)
        self.group = Group(key=key + "boy")
        self.group.add(*layer.values())

    def _solved(self, controls, t, m):
        q = [m.minimum(m.maximum((t - start) * walk.gait.pace, 0.0), walk.end) for walk, start in self.walks]
        if m is np:
            q = [float(v) for v in q]
        move = together(*(walk.moves(v, m=m) for (walk, _), v in zip(self.walks, q)))
        turn, swing = dict(move.turn), dict(move.swing)
        for (joint, what), v in controls.items():
            into = {"turn": turn, "swing": swing}.get(what)
            if into is not None:
                into[joint] = into.get(joint, 0.0) + v
        kept = {} if m is np else {"keep": self._keep}
        return self.sk.solve(turn, swing=swing, shift=move.shift, reaches=move.reaches, at=move.at, m=m, **kept)

    def far(self, t: float) -> float:
        """How far he has gone at a moment."""
        return sum(float(w.rows(np.clip((t - at) * w.gait.pace, 0, w.end))["x"][0]) for w, at in self.walks)

    def _keep(self, kind, joint, v):
        t = Tracker(key=f"{self.key}{joint} {kind}")
        t.value = (*v, 0.0)[:2]
        self.s.add(t)
        return tuple(t.read("value", i) for i in range(len(v)))

    def _rigid(self, joint, p, turn=None):
        """Where a point of the figure as drawn is, carried by a joint."""
        j, (x, y) = self.joints[joint], np.subtract(p, self.sk.rest[joint])
        turn = j.turn if turn is None else turn
        co, si = X.cos(turn), X.sin(turn)
        return j.x + co * float(x) - si * float(y), j.y + si * float(x) + co * float(y)

    def _late(self, key, target, frequency, damping_ratio, start=0.0):
        t = Tracker(key=self.key + key)
        t.value = (start, 0)
        t.step("value", following(target, frequency=frequency, damping_ratio=damping_ratio, dt=1 / FPS), during=self.s.timeline)
        self.s.add(t)
        return t.read("value", 0)

    def _draw(self, into, part, way, moves, sample, key, tint=0.0, tolerance=.1 * 8 / 2160 / ZOOM):
        kept = []  # what its shapes share is worked out once
        for i, (x, y) in enumerate(moves):
            t = Tracker(key=f"{self.key}{key} way {i}")
            t.value = (x, y)
            kept.append((t.read("value", 0), t.read("value", 1)))
            self.s.add(t)
        for i, (fill, verbs, points) in enumerate(part.shapes()):
            o = bendable(verbs, points, way, moves=sample, tolerance=tolerance)
            n = o.path(kept, key=f"{self.key}{key} {i}")
            into.add(with_(n, tuple((1 - tint) * a + tint * b for a, b in zip(fill, (.23, .13, .27)))))
            self._counted(verbs, int(o.pieces.sum()))

    def _counted(self, verbs, pieces):
        n = sum(v in (1, 2, 3) for v in verbs)
        self.count = [a + b for a, b in zip(self.count, (1, n, pieces))]

    def _cloth(self, layer, half):
        """The tunic and its belt: carried by the chest and the hips, its hem before and behind by the thighs, a little late."""
        joints, here = self.joints, self.joints["hips"]
        chest = {"neck": (125, 15), "back shoulder": (80, 50), "front shoulder": (172, 62), "back": (66, 110), "front": (172, 120)}
        waist, hem = {"back waist": (62, 190), "front waist": (166, 190)}, {"back hem": (18, 288), "mid hem": (110, 306), "front hem": (204, 292)}
        marks = Marks({n: TUNIC(*p) for n, p in (chest | waist | hem).items()})
        goes = {n: self._rigid("chest", TUNIC(*p)) for n, p in chest.items()}
        goes |= {n: self._rigid("hips", TUNIC(*p), turn=half) for n, p in waist.items()}
        thigh = [tuple(joints[f"{side} hip"][k] + .62 * (joints[f"{side} knee"][k] - joints[f"{side} hip"][k]) for k in (0, 1)) for side in ("left", "right")]
        rest = np.add(JOINTS["hip"], .62 * np.subtract(JOINTS["knee"], JOINTS["hip"]))
        (lx, ly), (rx, ry) = thigh
        apart = X.sqrt((lx - rx) * (lx - rx) + .0009)  # the farther of the two, rounded where they pass
        ahead, behind = .5 * (lx + rx + apart) - here.x - .015, .5 * (lx + rx - apart) - here.x + .015
        up = X.maximum(X.maximum(ly, ry) - here.y - float(rest[1] - .54), 0.0)
        ahead, behind, up = self._late("hem ahead", ahead, 4.5, .55), self._late("hem behind", behind, 3.6, .45), self._late("hem up", up, 4.5, .6)
        bob = self._late("hem bob", here.y, 3.2, .35, .54) - here.y  # the cloth floats as he comes down
        for n, (dx, dy) in {"front hem": (ahead * 1.05, up * .9 + bob * .5), "back hem": (behind * .95 - .02 * X.absolute(behind), bob * .7 - behind * .10),
                            "mid hem": ((ahead + behind) * .5, bob * .6)}.items():
            x, y = TUNIC(*hem[n])
            goes[n] = here.x + float(x) + dx, here.y - .54 + float(y) + dy
        went = [(goes[n][0] - float(marks.rest[i][0]), goes[n][1] - float(marks.rest[i][1])) for i, n in enumerate(marks.names)]
        self._draw(layer["tunic"], TUNIC, marks, went, None, "tunic")
        self._draw(layer["belt"], BELT, marks, went, None, "belt")
        # The sash hangs from the knot, which lies on the belt.
        at = tuple(float(KNOT[k]) + sum((float(v) * went[i][k] for i, v in enumerate(marks.weights([KNOT])[0])), X.lift(0.0)) for k in (0, 1))
        for part, line, how, key in ((TAIL2, SASH2, Loose(frequency=2.2, damping_ratio=.28, weight=.8, limit=1.45, air=.75, inertia=.6, flutter=.34, beat=4.2), "short"),
                                     (TAIL, SASH, Loose(frequency=1.9, damping_ratio=.24, weight=.8, limit=1.5, air=.85, inertia=.6, bend=.3, flutter=.38, beat=3.4,
                                                        slower=.93), "long")):
            chain = Chain(line, across=.04)
            places, _ = hanging(np.diff(line, axis=0), at, half, how, during=self.s.timeline, dt=1 / FPS, keep=self.s.add, key=f"{self.key}sash {key}")
            self._draw(layer["sash"], part, chain, chain.moves(places), chain.poses((.5, 1.0)), f"sash {key}")

    def _head(self, layer, blinks):
        """The head is one piece on its joint; the hair bends on it, its tips late."""
        j, g = self.joints["head"], layer["head"]
        for i, (fill, verbs, points) in enumerate(HEAD.shapes()):
            g.add(with_(Outline(verbs, points - JOINTS["head"], key=f"{self.key}head {i}"), fill))
            self._counted(verbs, sum(v in (1, 2, 3) for v in verbs))
        if blinks:
            shut = X.lift(0.0)
            for t in blinks:
                shut = shut + X.where((X.time() >= t) & (X.time() < t + 3.5 / FPS), 1.0, 0.0)
            lid = with_(Outline([0, 3, 3, 3, 3, 4], [HEAD(176.5 + 14 * a, 105 + 19 * b) - JOINTS["head"] for a, b in circle()], key=self.key + "lid"), (.859, .576, .333))
            lash = Outline([0, 3], [HEAD(*p) - JOINTS["head"] for p in ((163, 107), (166, 120), (180, 123), (189, 113))], key=self.key + "lash")
            lash.fill_opacity, lash.stroke_color, lash.stroke_opacity, lash.stroke_width = 0, (.216, .13, .04), 1, .0062
            lid.visible = lash.visible = shut
            g.add(lid, lash)
        g.translation, g.rotation = (j.x, j.y, 0), (0, 0, X.sin(j.turn / 2), X.cos(j.turn / 2))
        held = {"temple": (232, 152), "ear": (184, 178), "crown": (170, 95), "nape": (150, 215), "brow": (262, 128)}
        tips = {"top": (232, 12), "back": (18, 112), "low": (62, 205), "front": (336, 100), "under": (168, 272), "left top": (110, 60)}
        how_far = {"top": 1.0, "back": 1.25, "low": 1.0, "front": .9, "under": .8, "left top": 1.0}
        hx, hy = self._late("hair x", j.x, 3.0, .32), self._late("hair y", j.y, 3.3, .28, float(JOINTS["head"][1]))
        ht = self._late("hair turn", j.turn, 2.8, .3)
        limit = lambda v, most: most * X.tanh(v / most)  # noqa: E731
        hx, hy, ht = limit(hx - j.x, .05), limit(hy - j.y, .06), limit(ht - j.turn, .35)
        marks = Marks({n: HAIR(*p) for n, p in (held | tips).items()})
        moves = []
        for n, p in zip(marks.names, marks.rest):
            x, y = self._rigid("head", p) if n in held else self._rigid("head", p, turn=j.turn + ht * how_far[n])
            k = how_far.get(n, 0.0)
            moves.append((x + hx * k - float(p[0]), y + hy * k - float(p[1])))
        self._draw(layer["hair"], HAIR, marks, moves, None, "hair")

    def shadow(self):
        n = with_(Outline([0, 3, 3, 3, 3, 4], [(r[0] * .27, r[1] * .024) for r in circle()], key=self.key + "shadow"), (.42, .24, .20))
        here = self.joints["hips"]
        high = X.clip(1 - 1.6 * (here.y - .54), .5, 1.1)
        n.fill_opacity, n.translation, n.scale = .38, (here.x + .02, -.004, 0), (high, high, 1)
        return n


def scene(walk="happy", push=1.0, backdrop: Path | None = None) -> Scene:
    """He looks up, walks, stops, waves, and runs off."""
    sk, s, now = figure(), Scene(fps=FPS), X.time()
    first = Walk(sk, 3.0, GAITS[walk].pushed(push).but(pace=2.5), sole=SOLE)
    last = Walk(sk, 6.4, GAITS["run"].but(pace=3.7), sole=SOLE)
    go = .7
    stop = go + first.closed / first.gait.pace
    off = stop + 2.55
    frames = round((off + 1.75) * FPS)
    s.timeline = s.seq(s.beat(frames / FPS))
    print(f"walks at {go:.2f} s, {first.steps} steps; stands at {stop:.2f}; runs at {off:.2f}, {last.steps} steps; {frames} frames")
    # What he does besides walking: a glance up, and a wave.
    c = Controls(sk)
    P = lambda **kw: c.pose({k.replace("_", " "): v * DEG for k, v in kw.items()})  # noqa: E731
    UP, OUT = P(right_shoulder=106, right_elbow=46, right_hand=14, head=8), P(right_shoulder=100, right_elbow=2, right_hand=-18, head=11)
    w = stop + .28
    ways = act({.32: P(head=12, chest=2), go: P(head=2, chest=-3), stop - .15: P(chest=0), stop + .12: P(chest=4, head=-3), w: P(chest=-3, right_shoulder=-14, right_elbow=26),
                w + .33: UP, w + .52: OUT, w + .74: UP, w + .94: OUT, w + 1.16: UP | P(chest=3), w + 1.36: OUT,
                w + 1.95: c.rest.only("body", "right arm") | P(chest=7, head=-4), off + .3: c.rest.only("body")}, c.rest, overlap=.045)
    boy = Boy(s, frames / FPS, [(first, go), (last, off)], ways, X.where((now >= w + .1) & (now < w + 1.7), 1.0, 0.0), (.36, stop + .12, stop + 2.1))
    # The world: the camera goes with him a little late.
    x = np.minimum([boy.far(t) for t in np.arange(0, frames + 1) / FPS], 3.0 + 1.6)
    kernel = np.hanning(2 * int(.55 * FPS) + 1)
    pad = len(kernel) // 2
    camera = X.sampled(X.SampledTable(0, frames / FPS, np.convolve(np.pad(x, pad, mode="edge"), kernel / kernel.sum(), "valid") + .28), now)
    world = Group(key="world")
    world.scale, world.translation = (ZOOM, ZOOM, 1), (-camera * ZOOM, GROUND, 0)
    world.add(boy.shadow(), boy.group)
    s.add(*(scenery(backdrop, camera) if backdrop else []), world)
    print("{} shapes, {} curves, {} once cut to bend".format(*boy.count))
    return s


def lineup(gaits, seconds=6.0) -> Scene:
    """Him in several ways of walking at once, each kept in its place while the ground goes by under him."""
    sk, s, now = figure(), Scene(fps=FPS), X.time()
    s.timeline = s.seq(s.beat(seconds))
    s.add(with_(Outline([0, 1, 1, 1, 4], [(-9, -5), (9, -5), (9, 5), (-9, 5)], key="paper"), (.975, .945, .885)))
    zoom, wide = 2.35, 14.2 / 3
    for i, (name, g) in enumerate(gaits):
        leg = Walk(sk, 1.0, g, sole=SOLE).leg
        pace = g.pace * 1.3  # he is small
        by = g.stride * leg * (round(pace * (seconds + 1)) + 2)
        boy = Boy(s, seconds, [(Walk(sk, by, g.but(pace=pace), sole=SOLE), -1.2 / pace * 2)], key=f"{name} ")
        x = np.array([boy.far(t) for t in np.arange(0, round(seconds * FPS) + 1) / FPS])
        smooth = np.poly1d(np.polyfit(np.arange(len(x)), x, 1))(np.arange(len(x)))
        camera = X.sampled(X.SampledTable(0, seconds, smooth), now)
        cell, world = Group(key=f"{name} cell"), Group(key=f"{name} world")
        world.scale, world.translation = (zoom, zoom, 1), (-camera * zoom, 0, 0)
        world.add(boy.shadow(), boy.group)
        ground = with_(Outline([0, 1, 1, 1, 4], [(-2.1, -.18), (2.1, -.18), (2.1, 0), (-2.1, 0)], key=f"{name} ground"), (.90, .78, .62))
        cell.add(ground)
        for k in range(8):  # stones on the ground, going by
            at = X.mod(k * .55 - camera * zoom + .37 * i, 4.4) - 2.2
            stone = with_(Outline([0, 3, 3, 3, 3, 4], [(r[0] * .06, r[1] * .022 - .09) for r in circle()], key=f"{name} stone {k}"), (.72, .56, .43))
            stone.translation, stone.visible = (at, 0, 0), X.where(abs(at) < 2.0, 1.0, 0.0)
            cell.add(stone)
        cell.add(world)
        cell.translation = ((i % 3 - 1) * wide, (.55, -3.55)[i // 3], 0)
        s.add(cell)
        print(name, "{} shapes, {} curves, {} cut".format(*boy.count), f"{boy.walks[0][0].steps} steps")
    return s


def circle():
    k = .5522847498
    return [(1, 0), (1, k), (k, 1), (0, 1), (-k, 1), (-1, k), (-1, 0), (-1, -k), (-k, -1), (0, -1), (k, -1), (1, -k), (1, 0)]


def scenery(folder: Path, camera):
    """The river, the houses and the ground, from the study's traced pictures, each going past at its own speed."""
    out = []
    flat = lambda pts, c, key: with_(Outline([0] + [1] * (len(pts) - 1) + [4], pts, key=key), c)  # noqa: E731
    out.append(flat([(-12, -6), (12, -6), (12, 6), (-12, 6)], (.985, .96, .90), "sky"))
    for name, size, at, depth in (("far", 17.6 / 1536, (1.2, .5), .10), ("houses", 14.5 / 1536, (2.6, .95), .42)):
        g = Group(key=name)
        for i, (fill, stroke, width, verbs, points) in enumerate(shapes((folder / f"set-{name}.svg").read_text())):
            n = Outline(verbs, (points - (768, 432)) * (size, -size), key=f"{name} {i}")
            n.fill_opacity = n.stroke_opacity = 0
            if fill:
                n.fill_color, n.fill_opacity = fill, 1
            if stroke:
                n.stroke_color, n.stroke_opacity, n.stroke_width = stroke, 1, width * size
            g.add(n)
        g.translation = (at[0] - camera * ZOOM * depth, at[1], 0)
        out.append(g)
    out.insert(3, flat([(-12, -6), (12, -6), (12, -2.3), (-12, -2.3)], (.955, .845, .69), "ground"))
    return out


def with_(n, colour):
    n.fill_color, n.fill_opacity, n.stroke_opacity = colour, 1, 0
    return n


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("-o", type=Path, required=True), ap.add_argument("--walk", default="happy"), ap.add_argument("--push", type=float, default=1.0)
    ap.add_argument("--backdrop", type=Path), ap.add_argument("--lineup", nargs="*", help="ways of walking side by side, each NAME or NAME*PUSH")
    a = ap.parse_args()
    if a.lineup is not None:
        asked = [(n, *n.split("*")) for n in a.lineup or GAITS]
        made = lineup([(n, GAITS[g].pushed(float(by[0]) if by else 1.0)) for n, g, *by in asked])
    else:
        made = scene(a.walk, a.push, a.backdrop and a.backdrop.expanduser())
    wire = made.to_wire()
    a.o.write_bytes(wire)
    print(f"{len(wire) / 1e6:.2f} MB")
