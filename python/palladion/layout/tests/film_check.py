"""Reads a built package and says where its picture is wrong: texts that touch, text cut by the
frame, a label left half faded, a line through a text. It evaluates the package with `pld-ir`
and looks at the outlines that are drawn, so it knows nothing of how the layout was made.

    python film_check.py lesson.pldn [--every 5] [--excuse NAME] [--cross 'leader*:curve']

It is for acceptance and tests, not for authors: lint is C8's. A finding is a span of frames.
"Strong" findings are meant to be read as defects; "weak" ones need a look at the picture.

    film = Film.read("lesson.pldn")
    film.findings()                                 # every check, strong ones first
    film.against_data({"dot3": lambda f: (x, y)})   # {name: Miss(distance, frame, ...)}

How a text that replaces another is told from two texts on top of each other: a contact counts
in the frames where both are fully there, which means that neither is fading, being written or
in the middle of a morph, or that both show more than 60% of the opacity they reach. In a
cross-fade one of the two is always below that. A copy lying exactly on its original counts as
one text, and so does its flight away from it or back.

What it does not see: 3D content and text placed in the 3D world; traced paths, coordinate
lattices, meshes and kernels; arrow heads and other filled shapes over a text; images; text that
is drawn as a plain path; low contrast; a gap too small to read well but larger than a pixel;
text in the wrong place that touches nothing. Dash gaps count as line. `Film.unseen` counts what
was skipped in this film.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import multiprocessing
import os
import re
import subprocess
import sys
from collections import Counter, defaultdict
from concurrent.futures import ProcessPoolExecutor
from dataclasses import dataclass, field, replace
from fnmatch import fnmatchcase
from pathlib import Path

import numpy as np

SEEN = 0.1            # an opacity below this is not visible
THERE = 0.6           # both texts above this share of their own opacity are read at once
HALF = (0.1, 0.9)     # a rest strictly inside is half faded
REST = 0.5            # seconds a half fade, or a line through a text, must stand
BLINK = 0.1           # seconds; a contact shorter than this is not reported
JOIN = 0.5            # seconds; spans of one finding closer than this are one
GRID = 6              # this many lines of one name are a grid, reported once
STEPS = 12            # chords per curve of an outline
NODE = re.compile(rb'"(\d+)":\{"world":')


# -- outlines -------------------------------------------------------------------------------

def flatten(verbs, points) -> np.ndarray:
    """A path as chords, n x 4 (x0, y0, x1, y1). Verbs are PathVerb's numbers."""
    pts, out, at, cur, start = np.asarray(points, float).reshape(-1, 2), [], 0, None, None
    t = np.linspace(0, 1, STEPS + 1)[:, None]
    for v in verbs:
        if v == 0:
            cur = start = pts[at]
            at += 1
            continue
        if v == 4:
            run = np.array([cur, start])
        elif v == 1:
            run = np.array([cur, pts[at]])
            at += 1
        elif v == 2:
            b, c = pts[at:at + 2]
            run = (1 - t) ** 2 * cur + 2 * t * (1 - t) * b + t * t * c
            at += 2
        else:
            b, c, d = pts[at:at + 3]
            run = (1 - t) ** 3 * cur + 3 * t * (1 - t) ** 2 * b + 3 * t * t * (1 - t) * c + t ** 3 * d
            at += 3
        cur = run[-1]
        out.append(np.hstack([run[:-1], run[1:]]))
    return np.concatenate(out) if out else np.zeros((0, 4))


def trimmed(seg: np.ndarray, a: float, b: float) -> np.ndarray:
    """The part of a line drawn between two shares of its length."""
    if a <= 0 and b >= 1 or not len(seg):
        return seg
    n = np.hypot(seg[:, 2] - seg[:, 0], seg[:, 3] - seg[:, 1])
    end = np.cumsum(n)
    lo, hi = a * end[-1], b * end[-1]
    keep = (end > lo) & (end - n < hi) & (n > 0)
    s, n, end = seg[keep], n[keep], end[keep]
    u, w = np.clip((lo - end + n) / n, 0, 1)[:, None], np.clip((hi - end + n) / n, 0, 1)[:, None]
    d = s[:, 2:] - s[:, :2]
    return np.hstack([s[:, :2] + u * d, s[:, :2] + w * d])


def _to_segments(p: np.ndarray, s: np.ndarray) -> np.ndarray:
    """Distances from points (n x 2) to segments (m x 4), n x m."""
    a, d = s[:, :2], s[:, 2:] - s[:, :2]
    v = p[:, None] - a
    u = np.clip((v * d).sum(-1) / np.maximum((d * d).sum(-1), 1e-18), 0, 1)
    return np.linalg.norm(v - u[..., None] * d, axis=-1)


def _inside(p: np.ndarray, s: np.ndarray) -> bool:
    """Whether a point is inside filled chords (non-zero winding)."""
    x0, y0, x1, y1 = (s - np.tile(p, 2)).T
    side = x0 * y1 - x1 * y0
    return bool(((y0 <= 0) & (y1 > 0) & (side > 0)).sum() - ((y0 > 0) & (y1 <= 0) & (side < 0)).sum())


def crossings(a: np.ndarray, b: np.ndarray) -> np.ndarray:
    """The points where chords of `a` properly cross chords of `b`."""
    d, e = a[:, None, 2:] - a[:, None, :2], b[None, :, 2:] - b[None, :, :2]
    w = b[None, :, :2] - a[:, None, :2]
    den = d[..., 0] * e[..., 1] - d[..., 1] * e[..., 0]
    safe = np.where(den == 0, 1, den)
    t = (w[..., 0] * e[..., 1] - w[..., 1] * e[..., 0]) / safe
    u = (w[..., 0] * d[..., 1] - w[..., 1] * d[..., 0]) / safe
    hit = (den != 0) & (t >= 0) & (t <= 1) & (u >= 0) & (u <= 1)
    i, _ = np.nonzero(hit)
    return a[i, :2] + t[hit][:, None] * (a[i, 2:] - a[i, :2])


def gap(a: np.ndarray, b: np.ndarray, limit: float, fill_b: bool = True) -> float | None:
    """The distance between two inks, 0 where they overlap; None when above `limit`. `a` is a
    filled outline; `b` one too, or a line."""
    whole = a, b
    for _ in range(2):  # only the chords near the other outline matter
        lo, hi = np.minimum(b[:, :2], b[:, 2:]).min(0) - limit, np.maximum(b[:, :2], b[:, 2:]).max(0) + limit
        a = a[(np.maximum(a[:, :2], a[:, 2:]) >= lo).all(1) & (np.minimum(a[:, :2], a[:, 2:]) <= hi).all(1)]
        a, b = b, a
        if not len(a) or not len(b):
            break
    else:
        if len(crossings(a, b)):
            return 0.0
        d = min(_to_segments(np.vstack([a[:, :2], a[:, 2:]]), b).min(),
                _to_segments(np.vstack([b[:, :2], b[:, 2:]]), a).min())
        if d <= limit:
            return float(d)
    a, b = whole
    return 0.0 if _inside(b[0, :2], a) or fill_b and _inside(a[0, :2], b) else None


# -- reading a package ------------------------------------------------------------------------

@dataclass
class Node:
    id: str
    parent: int
    key: str | None
    type: str
    kind: str
    source: str            # what a text or equation says
    line: int
    text: int = -1         # the index of the text this node draws for, or -1
    flat: bool = True      # 2D on the screen
    changes: dict = field(default_factory=dict)  # its Choice -> a change of shape: (start, end) in Flicks, its two ends' nodes


@dataclass
class Item:
    """One drawn outline in one frame."""
    node: int
    ink: bytes             # names its outline, placed (Film.boxes, for all of them)
    alpha: float
    line: float            # stroke width, 0 for none
    state: tuple           # its trim and how far it is into another shape: a change is a change of appearance
    flying: bool           # in the middle of a morph


@dataclass
class Frame:
    index: int
    items: list            # of Item
    touch: list            # (item, item, gap, exact copy) of texts that touch
    lines: list            # (line item, text item) of unmoved lines over unmoved texts
    crossed: list          # (line node, line node, point), for the pairs asked for
    view: tuple | None     # the camera's 2 x 3 matrix, None for the plain frame


def read_nodes(dump: dict) -> list[Node]:
    nodes, solved = [], dump["baked"]["solved"]
    for i, n in enumerate(dump["composition"]["nodes"]):
        kind, value = n["kind"]["type"], n["kind"]["value"]
        source = value.get("source")
        node = Node(str(n["id"]), n["parent"], n.get("key"), n.get("type_name", kind), kind,
                    source if isinstance(source, str) else "", n.get("provenance", {}).get("line", 0))
        above = nodes[node.parent] if node.parent >= 0 else None
        if kind in ("Text", "Equation"):
            node.text = i
        elif above is not None and above.text >= 0:
            node.text = above.text
        embedding = n.get("embedding", 0)
        node.flat = embedding == 1 or embedding == 0 and (above is None or above.flat)
        first, drawings = 1, []
        if kind == "Glyph":
            first, drawings = 1 + len(value.get("alternates") or ()), value.get("outlines") or ()
        elif isinstance(source, dict) and source["type"] == "PathSwitch":
            drawings = source["value"]["alternates"]
        for k, d in enumerate(drawings, first):
            if (captured := d["source"]["value"].get("captured")) is not None:
                span = solved[captured["interval"]]
                node.changes[k] = (span["start"], span["end"]), (captured["source"]["node"], captured["target"]["node"])
        nodes.append(node)
    for node in nodes:  # what an outline changes into may come after it
        if node.text < 0 and any(k < len(nodes) and nodes[k].text >= 0 for _, ends in node.changes.values() for k in ends):
            node.text = node.parent if node.parent > 0 else nodes.index(node)
    return nodes


def _floats(values) -> tuple:
    return tuple(map(float.fromhex, values))


class Reader:
    """Evaluated frames, one at a time. Most nodes repeat their last frame byte for byte, so
    what was read of a node is kept by its text."""

    def __init__(self, path: str, nodes: list[Node], pairs=(), view: int | None = None, limit: float = 0.0, fps: float = 1.0):
        from palladion.ir import container
        from palladion.ir import schema_fb as fb

        self.fb, self.nodes, self.view, self.limit, self.frame_flicks = fb, nodes, view, limit, 705_600_000 / fps
        self.index = {n.id.encode(): i for i, n in enumerate(nodes)}
        self.resources = {h.hex(): d for h, d in container.read(Path(path).read_bytes()).resources}
        self.pairs = pairs
        self.parsed, self.local, self.placed, self.memo = {}, {}, {}, {}
        self.boxes, self.unseen, self.before = {}, Counter(), {}

    def parse(self, i: int, raw: bytes):
        """What matters of one node's evaluated text."""
        e = json.loads(raw)
        if not e["visible"]:
            return None
        p, g = e["properties"], e["geometry"]
        one = {k: float.fromhex(p[k][0]) for k in (
            "fill_opacity", "stroke_opacity", "stroke_width", "stroke_scale", "trim_start", "trim_end",
            "choice", "z_index", "paint_rank")}
        w = _floats(e["world"])
        world = w[0], w[4], w[12], w[1], w[5], w[13]  # rows of x and y; column-major
        order = one["z_index"], one["paint_rank"], i
        kind = g["kind"]
        if kind == "None":
            return order, world, None, 0.0
        if not self.nodes[i].flat or kind not in ("Path", "PathResource") or g.get("lattice"):
            self.unseen[(i, "3D" if not self.nodes[i].flat else "lattice" if g.get("lattice") else kind)] += 1
            return order, world, None, 0.0
        trim = one["trim_start"], one["trim_end"]
        ink = hashlib.blake2b(repr((world, trim, g)).encode(), digest_size=8).digest()
        if ink not in self.placed:
            shape = g.get("resource") or repr((g["verbs"], g["points"]))
            if shape not in self.local:
                if kind == "PathResource":
                    data = self.fb.PathData.GetRootAs(self.resources[shape], 0)
                    self.local[shape] = flatten(data.VerbsAsNumpy().tolist() if data.VerbsLength() else [],
                                                data.PointsAsNumpy() if data.PointsLength() else [])
                else:
                    names = {"MoveTo": 0, "LineTo": 1, "QuadTo": 2, "CubicTo": 3, "Close": 4}
                    self.local[shape] = flatten([names[v] for v in g["verbs"]], _floats(g["points"]))
            s, m = self.local[shape], np.array(world).reshape(2, 3)
            s = np.hstack([s[:, :2] @ m[:, :2].T + m[:, 2], s[:, 2:] @ m[:, :2].T + m[:, 2]])
            if self.nodes[i].text < 0:
                s = trimmed(s, *trim)
            self.placed[ink] = s
            if len(s):
                x, y = s[:, ::2], s[:, 1::2]
                self.boxes[ink] = x.min(), y.min(), x.max(), y.max()
        opacity = float.fromhex(e["opacity"])
        width = one["stroke_width"] * one["stroke_scale"] if one["stroke_opacity"] > 0 else 0.0
        fill, stroke = opacity * one["fill_opacity"], opacity * one["stroke_opacity"] * (width > 0)
        text = self.nodes[i].text >= 0
        item = Item(i, ink, max(fill, stroke) if text or not stroke else stroke, width if stroke else 0.0,
                    (trim, int(one["choice"])), False)
        # A stroke cannot hide a text; a fill hides what is behind it when opaque.
        return order, world, item if item.alpha > 0 and ink in self.boxes else None, fill

    def frame(self, line: bytes) -> Frame:
        marks = list(NODE.finditer(line))
        ends = [m.start() - 1 for m in marks[1:]] + [len(line.rstrip()) - 2]
        order, items, covers, view = {-1: ()}, [], [], None
        index = int(re.match(rb'\{"frame":(\d+)', line).group(1))
        for m, end in zip(marks, ends, strict=True):
            i, raw = self.index[m.group(1)], line[m.end() - 9:end]
            slot = i, raw
            if slot not in self.parsed:
                self.parsed[slot] = self.parse(i, raw)
            got = self.parsed[slot]
            if got is None:  # nothing under a hidden node is drawn either
                order[i] = order.get(self.nodes[i].parent, ())
                continue
            place, world, item, fill = got
            order[i] = order.get(self.nodes[i].parent, ()) + (place,)
            if i == self.view and max(abs(a - b) for a, b in zip(world, (1, 0, 0, 0, 1, 0), strict=True)) > 1e-9:
                view = world
            if item is not None:
                if (change := self.nodes[i].changes.get(item.state[1])) is not None:
                    start, end = change[0]
                    share = min(max((index * self.frame_flicks - start) / max(end - start, 1), 0.0), 1.0)
                    item = replace(item, state=(*item.state, share), flying=0 < share < 1)
                items.append(item)
                if fill > 0.98 and self.nodes[i].text < 0:
                    covers.append(item)
        if len(self.parsed) > 60000:  # moving nodes never repeat
            self.parsed.clear()
        if len(self.placed) > 60000:
            keep = {it.ink for it in items}
            self.placed = {k: v for k, v in self.placed.items() if k in keep}
            self.parsed.clear()
            self.memo.clear()
        texts = [it for it in items if self.nodes[it.node].text >= 0 and it.alpha > SEEN]
        if covers:
            hidden = {id(t) for t in texts for c in covers
                      if order[c.node] > order[t.node] and self.covers(c.ink, t.ink)}
            texts = [t for t in texts if id(t) not in hidden]
            items = [it for it in items if id(it) not in hidden]
        still = {it.node for it in items if self.before.get(it.node) == it.ink}
        lines = [it for it in items if it.line and self.nodes[it.node].text < 0 and it.alpha > SEEN]
        out = Frame(index, items, self.touching(texts),
                    self.over([it for it in lines if it.node in still], [t for t in texts if t.node in still],
                              covers, order),
                    self.crossing([it for it in lines if it.node in still]), view)
        self.before = {it.node: it.ink for it in items}
        return out

    def covers(self, cover: bytes, ink: bytes) -> bool:
        a, b = self.boxes[cover], self.boxes[ink]
        if not (a[0] <= b[0] and a[1] <= b[1] and a[2] >= b[2] and a[3] >= b[3]):
            return False
        key = "cover", cover, ink
        if key not in self.memo:
            box = np.array([(b[0], b[1], b[2], b[1]), (b[2], b[1], b[2], b[3]),
                            (b[2], b[3], b[0], b[3]), (b[0], b[3], b[0], b[1])])
            s = self.placed[cover]
            self.memo[key] = _inside(box[0, :2], s) and not len(crossings(box, s))
        return self.memo[key]

    def near(self, a: list, b: list, limit) -> list:
        """The pairs whose boxes are within `limit` of each other."""
        if not a or not b:
            return []
        p, q = (np.array([self.boxes[it.ink] for it in side]) for side in (a, b))
        hit = ((p[:, None, :2] <= q[None, :, 2:] + limit) & (q[None, :, :2] <= p[:, None, 2:] + limit)).all(-1)
        return [(a[i], b[j]) for i, j in zip(*np.nonzero(hit), strict=True)]

    def touching(self, texts: list) -> list:
        out = []
        for a, b in self.near(texts, texts, self.limit):
            if a.node >= b.node or self.nodes[a.node].text == self.nodes[b.node].text:
                continue
            key = a.ink, b.ink
            if key not in self.memo:
                s, t = self.placed[a.ink], self.placed[b.ink]
                same = s.shape == t.shape and np.abs(s - t).max() < 0.02
                self.memo[key] = 0.0 if same else gap(s, t, self.limit), same
            d, same = self.memo[key]
            if d is not None:
                out.append((a, b, d, same))
        return out

    def over(self, lines: list, texts: list, covers: list, order: dict) -> list:
        out = []
        for a, b in self.near(lines, texts, 0.0):
            if any(order[a.node] < order[c.node] < order[b.node] and self.covers(c.ink, b.ink) for c in covers):
                continue  # a panel between them
            key = a.ink, b.ink, a.line
            if key not in self.memo:
                self.memo[key] = gap(self.placed[b.ink], self.placed[a.ink], a.line / 2, fill_b=False)
            if self.memo[key] is not None:
                out.append((a, b))
        return out

    def crossing(self, lines: list) -> list:
        """Where a line named on the left crosses one named on the right, away from its own
        ends: a leader may start on the curve its mark lies on."""
        out = []
        for left, right in self.pairs:
            for a, b in self.near([it for it in lines if it.node in left], [it for it in lines if it.node in right], 0):
                if a.node == b.node:
                    continue
                key = "x", a.ink, b.ink
                if key not in self.memo:
                    s = self.placed[a.ink]
                    at = crossings(s, self.placed[b.ink])
                    ends = np.array([s[0, :2], s[-1, 2:]])
                    at = at[(np.linalg.norm(at[:, None] - ends, axis=-1) > 0.1).all(1)]
                    self.memo[key] = tuple(map(float, at[0])) if len(at) else None
                if self.memo[key]:
                    out.append((a.node, b.node, self.memo[key]))
        return out


def _read_part(job: tuple):
    exe, path, first, last, every, nodes, pairs, view, limit, fps = job
    reader = Reader(path, nodes, pairs, view, limit, fps)
    warm = max(first - every, 0)  # a line at rest is known from the frame before
    run = subprocess.Popen([exe, "evaluate", path, "--frames", f"{warm}:{last}"], stdout=subprocess.PIPE)
    frames = []
    for k, line in enumerate(run.stdout, warm):
        if (k - first) % every == 0:
            got = reader.frame(line)
            if k >= first:
                frames.append(got)
    if run.wait():
        raise RuntimeError(f"pld-ir evaluate failed on frames {warm}:{last} of {path}")
    return frames, reader.boxes, reader.unseen


# -- findings ---------------------------------------------------------------------------------

@dataclass
class Finding:
    kind: str              # "texts touch", "text cut", "half faded", "line over text", "lines cross"
    strong: bool
    names: tuple
    first: int             # frames, both included
    last: int
    detail: str
    nodes: tuple = field(default=(), repr=False)


@dataclass
class Miss:
    """The largest distance of a mark from its expected position, in scene units."""
    distance: float
    frame: int
    expected: tuple
    found: tuple


class Film:
    def __init__(self, path, nodes, frames, boxes, unseen, fps, size, every):
        self.path, self.nodes, self.frames, self.boxes, self.fps, self.size = path, nodes, frames, boxes, fps, size
        self.every = every
        self.at = {f.index: k for k, f in enumerate(frames)}
        self.unseen = Counter()
        for (i, why) in unseen:
            self.unseen[f"{why}: {self.name(i)}"] += unseen[i, why]
        self._track()

    @classmethod
    def read(cls, path, every: int = 1, cross=(), pld_ir: str | None = None, jobs: int | None = None) -> Film:
        """Evaluates every `every`-th frame of a built package. `cross` names pairs of lines
        that must not cross, as patterns: `[("leader*", "curve")]`."""
        path, exe = str(path), pld_ir or os.environ.get("PALLADION_PLD_IR") or "pld-ir"
        run = subprocess.run([exe, "dump", path], capture_output=True, text=True)
        if run.returncode:
            raise RuntimeError(f"pld-ir cannot read {path}: {run.stderr.strip()}")
        dump = json.loads(run.stdout)
        comp, nodes = dump["composition"], read_nodes(dump)
        rate = dump["frame_rate"]
        fps = rate["num"] / rate["den"]
        size = _double(comp["frame_size"]["x"]), _double(comp["frame_size"]["y"])
        view = comp.get("view_group", 0xFFFFFFFF)
        named = []
        blank = cls(path, nodes, [], {}, Counter(), fps, size, every)
        for left, right in cross:
            sides = [{i for i in range(len(nodes)) if blank.matches(i, p)} for p in (left, right)]
            for p, s in zip((left, right), sides, strict=True):
                if not s:
                    raise ValueError(f"no node of {path} is named {p!r}")
            named.append(tuple(sides))
        total = max(1, max(span["end"] for span in dump["baked"]["solved"]))
        jobs = jobs or min(8, os.cpu_count() or 1)
        cut = np.linspace(0, math.ceil(total / every), min(jobs, max(1, total // 60)) + 1).astype(int) * every
        parts = [(exe, path, int(a), min(int(b), total), every, nodes, named, view, size[1] / 1080, fps)
                 for a, b in zip(cut, cut[1:]) if a < b]
        if len(parts) == 1:
            done = [_read_part(parts[0])]
        else:
            with ProcessPoolExecutor(len(parts), multiprocessing.get_context("spawn")) as pool:
                done = list(pool.map(_read_part, parts))
        boxes, unseen = {}, Counter()
        for _, b, u in done:
            boxes |= b
            unseen += u
        return cls(path, nodes, [f for fs, _, _ in done for f in fs], boxes, unseen, fps, size, every)

    # names

    def says(self, i: int) -> str:
        """What the text drawn by node `i` says, shortened."""
        n = self.nodes[i]
        for _, (_, target) in reversed(n.changes.values()):  # what it is now
            if target < len(self.nodes) and self.nodes[target].text >= 0:
                return self.nodes[self.nodes[target].text].source
        return n.source or (self.nodes[n.text].source if n.text >= 0 else "")

    def name(self, i: int) -> str:
        """The node's key, or its nearest named ancestor's and what it is; a text says itself."""
        n, k = self.nodes[i], i
        t = n.text if n.text >= 0 else i
        said = " ".join(self.says(i).split())
        said = f'"{said if len(said) <= 32 else said[:31] + "…"}"' if said and "{0}{1}" not in said else ""
        while k > 0 and not self.nodes[k].key:
            k = self.nodes[k].parent
        key = self.nodes[k].key if k > 0 else None
        own = key and k == t
        what = said or ("" if own else f"{self.nodes[t].type} of line {n.line}")
        return " ".join(filter(None, (key, what)))

    def matches(self, i: int, pattern: str) -> bool:
        """Whether a pattern names node `i`: its key, an ancestor's, or what its text says."""
        names = [self.says(i), self.name(i)]
        while i > 0:
            names.append(self.nodes[i].key or "")
            i = self.nodes[i].parent
        return any(fnmatchcase(n, pattern) for n in names if n)

    # time

    def _track(self) -> None:
        """How each drawn thing changes: its opacity's peak, and per frame whether it is
        changing its appearance (fading, being written or erased, morphing)."""
        self.peak, self.changing = defaultdict(float), set()
        was, self.shown = {}, [{it.node: it for it in f.items} for f in self.frames]
        for k, now in enumerate(self.shown):
            for i, it in now.items():
                self.peak[i] = max(self.peak[i], it.alpha)
                old = was.get(i)
                if old and (abs(old.alpha - it.alpha) > 1e-4 or old.state != it.state):
                    self.changing |= {(k, i), (k - 1, i)}
            was = now

    def _there(self, k: int, it: Item) -> bool:
        """Whether a text is to be read in this frame, not on its way in or out."""
        if (k, it.node) not in self.changing:
            return True
        return not it.flying and it.alpha > THERE * self.peak[it.node]

    def _spans(self, ks, least: float) -> list[tuple[int, int]]:
        """Runs of frame positions, near ones joined, that hold at least `least` seconds."""
        out, join = [], max(1, round(JOIN * self.fps / self.every))
        for k in sorted(ks):
            if out and k - out[-1][1] <= join:
                out[-1][1] = k
                out[-1][2] += 1
            else:
                out.append([k, k, 1])
        return [(a, b) for a, b, n in out if n * self.every >= least * self.fps]

    def _found(self, kind, strong, names, a, b, detail, nodes) -> Finding:
        return Finding(kind, strong, names, self.frames[a].index, self.frames[b].index, detail, nodes)

    # the checks

    def texts_touch(self) -> list[Finding]:
        pairs = defaultdict(dict)
        for k, f in enumerate(self.frames):
            here = defaultdict(list)
            for hit in f.touch:
                here[tuple(sorted(self.nodes[it.node].text for it in hit[:2]))].append(hit)
            for pair, hits in here.items():
                pairs[pair][k] = hits
        found = []
        for pair, at in pairs.items():
            copies = {k for k, hits in at.items() if self._copy(hits)}
            real = {}
            for k, hits in at.items():
                gaps = [(d, a, b) for a, b, d, _ in hits if self._there(k, a) and self._there(k, b)]
                if gaps:
                    real[k] = min(gaps, key=lambda g: g[0])
            real = {k: g for k, g in real.items() if not self._flight(k, g, at, copies)}
            for a, b in self._spans(real, BLINK):
                d, one, two = min((real[k] for k in range(a, b + 1) if k in real), key=lambda g: g[0])
                still = sum(self._still(k, one.node) and self._still(k, two.node) for k in range(a, b + 1))
                strong = still * self.every >= REST * self.fps or (b - a + 1) * self.every >= 2 * REST * self.fps
                found.append(self._found("texts touch", strong, (self.name(one.node), self.name(two.node)), a, b,
                                         ("overlap" if d == 0 else f"{d:.3f} units apart")
                                         + ("" if strong else ", in passing"), (one.node, two.node)))
        return found

    @staticmethod
    def _copy(hits) -> bool:
        """Whether one of two texts lies exactly on the other: each of its outlines that
        touches the other has its double there."""
        sides = [({h[s].node for h in hits}, {h[s].node for h in hits if h[3]}) for s in (0, 1)]
        return any(touching == doubled for touching, doubled in sides)

    def _still(self, k: int, node: int) -> bool:
        old = self.shown[k - 1].get(node) if k else None
        new = self.shown[k].get(node)
        return bool(old and new and old.ink == new.ink)

    def _flight(self, k: int, g, at, copies) -> bool:
        """Whether a contact is a copy's way from or to its original: unbroken motion with the
        exact copy at one end."""
        if not copies:
            return False
        for step in (-1, 1):
            j = k
            while j in at and j not in copies and not (self._still(j, g[1].node) and self._still(j, g[2].node)):
                j += step
            if j in copies:
                return True
        return False

    def text_cut(self) -> list[Finding]:
        w, h = self.size[0] / 2, self.size[1] / 2
        slack, cut, out, seen, inside = self.size[1] / 1080, defaultdict(dict), defaultdict(set), {}, set()
        moved = 0
        for k, f in enumerate(self.frames):
            if k and f.view != self.frames[k - 1].view:
                moved = k
            reach = {}
            for it in f.items:
                t = self.nodes[it.node].text
                if t >= 0 and it.alpha > SEEN and not it.flying:
                    x0, y0, x1, y1 = self.boxes[it.ink]
                    o = reach.setdefault(t, [math.inf, math.inf, -math.inf, -math.inf, it.node, False])
                    o[:4] = min(o[0], x0), min(o[1], y0), max(o[2], x1), max(o[3], y1)
                    o[5] |= self._there(k, it)
            for t, (x0, y0, x1, y1, node, there) in reach.items():
                seen.setdefault(t, k)
                past = {"left": -w - x0, "right": x1 - w, "bottom": -h - y0, "top": y1 - h}
                side = max(past, key=past.get)
                if past[side] <= slack:
                    inside.add(t)
                    continue
                if x1 < -w or x0 > w or y1 < -h or y0 > h:
                    out[t].add(k)
                elif there:
                    zoomed = f.view is not None and seen[t] < moved
                    cut[t][k] = past[side], side, node, zoomed
        found = []
        for t, at in cut.items():
            for a, b in self._spans(at, BLINK):
                past, side, node, _ = max(at[k] for k in range(a, b + 1) if k in at)
                still = sum(self._still(k, at[k][2]) for k in range(a, b + 1) if k in at) * self.every / self.fps
                if (a - 1 in out[t] or b + 1 in out[t]) and still < REST / 2:
                    continue  # it slides in or out
                zoomed = all(at[k][3] for k in range(a, b + 1) if k in at)
                found.append(self._found("text cut", not zoomed, (self.name(node),), a, b, f"{past:.2f} units past the "
                                         f"{side} edge" + (" of a moved camera" if zoomed else ""), (node,)))
        for t, ks in out.items():
            if t in inside or t in cut:
                continue  # it was seen, and then moved or scrolled away
            for a, b in self._spans(ks, 2 * REST):
                node = next(it.node for it in self.frames[a].items if self.nodes[it.node].text == t)
                found.append(self._found("text cut", False, (self.name(node),), a, b, "never inside the frame", (node,)))
        return found

    def half_faded(self) -> list[Finding]:
        runs, open_ = [], {}
        for k in range(len(self.frames) + 1):
            now = self.shown[k] if k < len(self.frames) else {}
            for i in [i for i, (_, a) in open_.items() if i not in now or abs(now[i].alpha - a) > 1e-4]:
                start, a = open_.pop(i)
                if (k - start) * self.every > REST * self.fps:
                    runs.append((start, k - 1, a, i))
            for i, it in now.items():
                if self.nodes[i].text >= 0 and HALF[0] < it.alpha < HALF[1]:
                    open_.setdefault(i, (k, it.alpha))
        groups = {}  # what is dimmed together is one finding
        for start, end, a, i in sorted(runs):
            groups.setdefault((start, end, round(a, 2)), []).append(i)
        found = []
        for (start, end, a), ids in groups.items():
            names = tuple(dict.fromkeys(map(self.name, ids)))
            found.append(self._found("half faded", True, names, start, end, f"rests at opacity {a:.2f}", tuple(ids)))
        return found

    def lines_over_text(self) -> list[Finding]:
        pairs = defaultdict(set)
        for k, f in enumerate(self.frames):
            for a, b in f.lines:
                pairs[a.node, self.nodes[b.node].text].add(k)
        family = Counter(self.name(i) for i in {line for line, _ in pairs})
        crossed, grids = defaultdict(set), defaultdict(set)
        for (line, text), ks in pairs.items():
            for a, b in self._spans(ks, REST):
                if family[self.name(line)] >= GRID:
                    grids[self.name(line)].add((a, b, text))
                else:
                    crossed[text, a, b].add(line)

        def shown(k, text):
            return next(i for i in self.shown[k] if self.nodes[i].text == text)

        found = []
        for (text, a, b), ids in crossed.items():
            lines, i = sorted(ids), shown(a, text)
            found.append(self._found("line over text", False, (self.name(i), *dict.fromkeys(map(self.name, lines))),
                                     a, b, "crossed by the line", (i, *lines)))
        for name, hits in grids.items():  # one backdrop, however many lines and labels
            texts = dict.fromkeys(shown(a, text) for a, _, text in sorted(hits))
            found.append(self._found("line over text", False, (", ".join(dict.fromkeys(map(self.name, texts))), name),
                                     min(h[0] for h in hits), max(h[1] for h in hits),
                                     "crossed by a set of many such lines", tuple(texts)))
        return found

    def lines_cross(self) -> list[Finding]:
        pairs = defaultdict(dict)
        for k, f in enumerate(self.frames):
            for a, b, at in f.crossed:
                pairs[a, b][k] = at
        return [self._found("lines cross", True, (self.name(a), self.name(b)), s, e,
                            "at ({:.2f}, {:.2f})".format(*at[s]), (a, b))
                for (a, b), at in pairs.items() for s, e in self._spans(at, REST)]

    def findings(self, excuse=()) -> list[Finding]:
        """Every check's findings, strong ones first, without those that name an excused
        object (a pattern for its key or text; `a & b` excuses a pair only)."""
        found = [*self.texts_touch(), *self.text_cut(), *self.half_faded(), *self.lines_cross(), *self.lines_over_text()]
        for rule in excuse:
            wanted = [p.strip() for p in rule.split(" & ")]
            for f in found:
                if f.kind == "half faded" and len(wanted) == 1:  # one line names many
                    keep = [i for i in f.nodes if not self.matches(i, wanted[0])]
                    f.nodes, f.names = tuple(keep), tuple(dict.fromkeys(map(self.name, keep)))
            found = [f for f in found if f.nodes and not all(any(self.matches(i, p) for i in f.nodes) for p in wanted)]
        return sorted(self._piles(found), key=lambda f: (not f.strong, f.kind == "line over text", f.first))

    @staticmethod
    def _piles(found: list[Finding]) -> list[Finding]:
        """Pairs of texts that share a text at one time, as one finding: labels in a pile
        touch each other all at once."""
        out = []
        for f in sorted(found, key=lambda f: f.first):
            same = [g for g in out if f.kind == g.kind == "texts touch" and f.strong == g.strong
                    and set(f.nodes) & set(g.nodes) and f.first <= g.last]
            if not same:
                out.append(replace(f))
                continue
            into = same[0]
            for g in [f, *same[1:]]:
                into.last = max(into.last, g.last)
                into.nodes += tuple(n for n in g.nodes if n not in into.nodes)
                into.names += tuple(n for n in g.names if n not in into.names)
                into.detail = min(into.detail, g.detail, key=lambda d: d != "overlap")
            out = [g for g in out if not any(g is x for x in same[1:])]
        return out

    def against_data(self, marks: dict) -> dict[str, Miss]:
        """The largest distance of each mark from where its data says. `marks` maps a node's
        key to its position: a function of the frame number that gives (x, y), or None where
        the mark is not to be checked. Measured at the middle of what the node and its parts
        draw, in scene units, the camera undone. A mark that is never drawn is an error."""
        out = {}
        for key, where in marks.items():
            ids = {i for i, n in enumerate(self.nodes) if n.key == key}
            if not ids:
                raise KeyError(f"no node of {self.path} has the key {key!r}")
            for i, n in enumerate(self.nodes):
                if n.parent in ids:
                    ids.add(i)
            worst = None
            for f, shown in zip(self.frames, self.shown, strict=True):
                boxes = [self.boxes[shown[i].ink] for i in ids if i in shown and shown[i].alpha > SEEN]
                want = where(f.index) if boxes else None
                if want is None:
                    continue
                x0, y0 = np.min(boxes, axis=0)[:2]
                x1, y1 = np.max(boxes, axis=0)[2:]
                at = np.array([(x0 + x1) / 2, (y0 + y1) / 2])
                if f.view is not None:
                    m = np.array(f.view).reshape(2, 3)
                    at = np.linalg.solve(m[:, :2], at - m[:, 2])
                d = float(np.linalg.norm(at - np.asarray(want, float)[:2]))
                if worst is None or d > worst.distance:
                    worst = Miss(d, f.index, tuple(map(float, want[:2])), tuple(map(float, at)))
            if worst is None:
                raise ValueError(f"{key!r} is not drawn in any frame that was checked")
            out[key] = worst
        return out

    def report(self, found: list[Finding]) -> str:
        def span(f):
            a, b = f.first / self.fps, f.last / self.fps
            return f"{int(a // 60)}:{a % 60:05.2f}-{int(b // 60)}:{b % 60:05.2f}  frames {f.first}-{f.last}"

        def names(f):
            if f.kind == "line over text":
                return f"{f.names[0]}  by  " + ", ".join(f.names[1:])
            shown = f.names if len(f.names) <= 6 else (*f.names[:5], f"and {len(f.names) - 5} more")
            return ("  and  " if f.kind in ("texts touch", "lines cross") else ", ").join(shown)

        strong = sum(f.strong for f in found)
        lines = [f"{self.path}: {len(self.frames)} frames looked at, {strong} strong findings, {len(found) - strong} weak"]
        for f in found:
            lines.append(f"{'STRONG' if f.strong else 'weak  '}  {span(f)}  {f.kind}: {names(f)}; {f.detail}")
        if self.unseen:
            lines.append("not looked at: " + ", ".join(sorted(self.unseen)[:12])
                         + (f" and {len(self.unseen) - 12} more" if len(self.unseen) > 12 else ""))
        return "\n".join(lines)


def _double(value) -> float:
    """A double of `pld-ir dump`: `f64:` and its bits in hexadecimal."""
    if isinstance(value, str) and value.startswith("f64:"):
        return float(np.frombuffer(bytes.fromhex(value[4:]), ">f8")[0])
    return float(value)


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("package")
    ap.add_argument("--every", type=int, default=1, metavar="K", help="look at every K-th frame")
    ap.add_argument("--excuse", action="append", default=[], metavar="NAME",
                    help="leave out findings about this key or text (a pattern; 'A & B' for one pair)")
    ap.add_argument("--cross", action="append", default=[], metavar="A:B",
                    help="report lines named A that cross lines named B at rest")
    ap.add_argument("--jobs", type=int)
    a = ap.parse_args(argv)
    film = Film.read(a.package, a.every, [tuple(p.split(":", 1)) for p in a.cross], jobs=a.jobs)
    found = film.findings(a.excuse)
    print(film.report(found))
    return int(any(f.strong for f in found))


if __name__ == "__main__":
    sys.exit(main())
