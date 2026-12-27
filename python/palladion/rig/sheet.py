"""What a figure's drawings are lit and painted by: how each lay as it was drawn, which of them are one body, and the net under
those that bend (`net`), by which a paint, a brush mark or a form goes with the drawing.

**What goes together is one body**: all that lies on one joint, all that bends along one chain, a whole face. Light takes a body
for one rounded thing, so an arm is a limb before the chest and not a swelling of it."""

from __future__ import annotations

from dataclasses import dataclass
from typing import Callable, Hashable, NamedTuple, Sequence

import numpy as np

from palladion.core import BentSurface, ImagePaint, LinearGradient, PaintUse, RadialGradient, RestMesh, Tracker
from palladion.core.linear import AT_REST, moving, outline_columns
from palladion.paint.node import _through, outline_box

from .bend import Marks
from .net import Net, net


class Sheet(NamedTuple):
    """One way in which a figure bends what is drawn on it: `way`, which has the `weights` of any place (`bend.Marks`), the `values`
    these are multiplied by, an (x, y) each, some `poses` of them in numbers, for which the net is made, `over`, which says
    what lies over what where it folds, and `edge`, by which the outline of what folds there goes, where that is not `way`."""

    way: object
    values: Sequence[tuple]
    poses: Sequence[np.ndarray]
    over: Callable | None = None
    edge: object = None


class Ways:
    """A way of bending by other values than how far its marks go: `share` says how far each mark goes for each value, marks x values."""

    def __init__(self, marks: Marks, share: np.ndarray):
        self.marks, self.share = marks, np.asarray(share, float)

    def __len__(self) -> int:
        return self.share.shape[1]

    def weights(self, points) -> np.ndarray:
        return self.marks.weights(points) @ self.share

    def slopes(self, points) -> np.ndarray:
        return self.marks.slopes(points) @ self.share


class Seen:
    """A way of bending as something sees it whose coordinates `M`, `t` take to its own."""

    def __init__(self, way, M: np.ndarray, t: np.ndarray):
        self.way, self.M, self.t = way, np.asarray(M, float), np.asarray(t, float)

    def __len__(self) -> int:
        return len(self.way)

    def weights(self, points) -> np.ndarray:
        return self.way.weights(np.asarray(points, float).reshape(-1, 2) @ self.M.T + self.t)

    def slopes(self, points) -> np.ndarray:
        return np.einsum("ji,njk->nik", self.M, self.way.slopes(np.asarray(points, float).reshape(-1, 2) @ self.M.T + self.t))


ANY = [False]  # whether a figure has ever bent a path here


class Nets:
    """The nets under a figure, each with the outlines it was made for. The figure and its copies share it: a copy's outlines are
    the figure's own until something bends them anew."""

    def __init__(self):
        self._of: dict = {}

    def under(self, name, outlines: Sequence[np.ndarray], make: Callable[[], Net]) -> Net:
        """The net under these outlines, bent in the way `name`; `make` gives the first."""
        key = name, *map(id, outlines)
        if key not in self._of:
            self._of[key] = make(), tuple(outlines)  # kept, or another could come to have the id of one of them
        return self._of[key][0]


def changes(node) -> bool:
    """Whether a path ever has another outline than the one it was given, in its own coordinates: it bends, or is drawn anew."""
    return isinstance(getattr(node, "points", None), tuple) or node.clips("geometry")


class Laid(NamedTuple):
    """A layer of what is laid on one another on a figure: its `name`, how `high` it lies over the lowest, and whether it is the figure's `own` drawing, on which
    the others are laid."""

    name: Hashable
    high: float
    own: bool


@dataclass
class Lying:
    """A path of a figure as that was drawn: `M`, `t` take its coordinates to the figure's, and `verbs`, `points` are its outline in
    the latter, None where it has no plain one. What has the same `body` is one body; `one` names the drawing it belongs to, of
    several that are seen in turn; `sheet` the way it is bent (`Posed._sheet`), None for what a joint carries whole; `throws`: a shadow; `turns`: all drawings seen in
    turn that it is on, those of the figure's own holders too, each after what it is one of; `layer`: as `Posed._layer` says it."""

    path: object
    by: object
    body: Hashable
    one: tuple
    sheet: Hashable
    M: np.ndarray
    t: np.ndarray
    verbs: np.ndarray | None
    points: np.ndarray | None
    throws: bool = True
    turns: tuple = ()
    layer: Laid | None = None


def lying(path, number: Callable | None = None) -> Lying | None:
    """How a path lies on the figure that moves it; None for one that is on none. `number`: how the values are read that it has of its
    own there, a hat's that grows."""
    from palladion.mobject.membership import owner_of

    from .drawn import One
    from .parts import Carried, map_of
    from .posed import Posed

    ones, turns, held, by, bent, top, found = [], [], None, None, getattr(path, "_bent", None), path, False
    while (top := owner_of(top)) is not None:
        if isinstance(top, One):
            turns.append((id(owner_of(top)), id(top)))
        if found:  # what is above it says only when it is seen
            continue
        if isinstance(top, One):
            ones.append(id(top))
        elif bent is None and isinstance(top, Carried):
            held = top
        elif isinstance(top, Posed):
            by, found = top, held is not None or bent is not None and bent.by() is top
    if by is None:
        return None
    node, plain = path.node, not isinstance(path.node.points, tuple)
    if bent is not None:
        (body, sheet), throws = by._lies(bent.how), by._throws(path)
        points, M, t = np.asarray(node.terms[0][0], float), bent.M, bent.t
        return Lying(path, by, (id(by), body if throws else ("behind", body)), tuple(ones), sheet, M, t, node.verbs, points @ M.T + t, throws, tuple(turns), by._layer(path))
    M, t = map_of(path, held or by, number=number)
    if held is not None:  # where the joint stood as the figure was drawn
        turn = np.linalg.inv(held._Mi)
        M, t = turn @ M, turn @ t + np.array(by._rest(held._joint.name))
    points = np.asarray(node.points, float).reshape(-1, 2) @ M.T + t if plain else None
    return Lying(path, by, (id(by), held and held._joint.name), tuple(ones), None, M, t, node.verbs if plain else None, points, turns=tuple(turns))


def at_rest(core, node, made: dict) -> RestMesh | None:
    """The net at rest under a path that a figure bends, in the path's own coordinates and put on the scene that is being written,
    into what keeps the path's time: it bends with the path. None for a path that nothing bends. `made` keeps those there are:
    what a figure bends in one way lies on one, and so do paths of one place in it."""
    bent = node.__dict__.get("bent")
    if bent is None or (by := bent.by()) is None:
        return None
    name, top = by._lies(bent.how)[1], _keeper(node)
    key = id(by), name, bent.M.tobytes(), bent.t.tobytes(), id(top)
    if key not in made:
        if id(by) not in made:
            made[id(by)] = _nets(by)
        n, sheet = made[id(by)][name]
        top.add(rest := on_node(n, sheet.values, bent.M, bent.t))  # its place counts nowhere
        bring(core.root, top, rest)
        made[key] = rest
    return made[key]


def _keeper(node):
    """What holds a node and keeps its time, or all of the scene that it is on."""
    while node.parent is not None and not node.keeps_time():
        node = node.parent
    return node


def _top(node):
    while node.parent is not None:
        node = node.parent
    return node


def ride(node, points: np.ndarray, own: bool = True) -> list[tuple]:
    """Where places of a figure as it was drawn now are, in the coordinates of a path that it bends, or not `own`: in the figure's. An (x, y) each."""
    bent = node.__dict__["bent"]
    by = bent.by()
    by._settle()
    sheet, (Mi, t) = by._sheet(by._lies(bent.how)[1]), (np.linalg.inv(bent.M), bent.t) if own else (np.eye(2), np.zeros(2))
    out = []
    for p, w in zip((points - t) @ Mi.T, np.asarray(sheet.way.weights(points), float)):
        x, y = (sum((float(w[k]) * sheet.values[k][a] for k in np.nonzero(np.abs(w) > 5e-4)[0]), 0.0) for a in (0, 1))
        out.append((p[0] + Mi[0, 0] * x + Mi[0, 1] * y, p[1] + Mi[1, 0] * x + Mi[1, 1] * y))
    return out


def cuts(node, a, b, off: float) -> list[float]:
    """Where a straight way from `a` to `b`, on a figure as it was drawn, is cut into straight pieces that are no farther `off` where it
    runs on a path that the figure bends, as shares of it with 0 and 1: an arm at the elbow."""
    bent = node.__dict__["bent"]
    sheet, t = bent.by()._sheet(bent.by()._lies(bent.how)[1]), np.linspace(0, 1, 25)
    points = np.asarray(a, float) + t[:, None] * np.subtract(b, a)
    weights = np.asarray(sheet.way.weights(points), float)
    every, out, todo = np.array([points, *(points + weights @ np.asarray(m, float) for m in sheet.poses)]), {0, len(t) - 1}, [(0, len(t) - 1)]
    while todo:
        i, j = todo.pop()
        if j - i < 2:
            continue
        way, q = every[:, j] - every[:, i], every[:, i + 1:j] - every[:, i][:, None]
        s = np.clip((q * way[:, None]).sum(2) / np.maximum((way ** 2).sum(1), 1e-300)[:, None], 0, 1)
        far = np.linalg.norm(q - s[..., None] * way[:, None], axis=2).max(0)
        k = int(far.argmax())
        if far[k] > off:
            out.add(i + 1 + k)
            todo += [(i, i + 1 + k), (i + 1 + k, j)]
    return [float(t[k]) for k in sorted(out)]


def bring(root, node, what) -> None:
    """Puts on the scene, where a node that a figure bends has its time, the values that `what` goes by and nothing drawn there does: how a
    head is turned of which only the features are drawn, or show at the one frame that is written."""
    from palladion.timeline.presence import _reads_in_scene

    top = _keeper(node)
    there, todo = {id(n) for n in (*root.children, *top.children)}, [what]
    while todo:
        for t in {id(r.node): r.node for r in _reads_in_scene(todo.pop(), ())}.values():
            if isinstance(t, Tracker) and id(t) not in there and (t.parent in (None, root, top) or _top(t) is not root):
                if t.parent not in (root, top):  # none, or what kept it as the package was written before
                    t.parent = None
                    top.add(t)
                else:  # the frame alone had left it out
                    t.parent.children.append(t)
                there.add(id(t))
                todo.append(t)


def _nets(by) -> dict:
    """The nets under what a figure bends, one for each of its ways, in numbers, with these ways."""
    by._settle()
    paths, out = {}, {}
    for h in by.get_family():
        if (bent := getattr(h, "_bent", None)) is not None and bent.by() is by:
            paths.setdefault(by._lies(bent.how)[1], []).append(h)
    for name, them in paths.items():
        sheet, outlines = by._sheet(name), [h.node.terms[0][0] for h in them]
        lines = ((h.node.verbs, p @ h._bent.M.T + h._bent.t) for h, p in zip(them, outlines))  # for a new net alone
        rim = any(_picture(h) is not None for h in them)
        out[name] = by._nets.under(name, outlines, lambda: net(list(lines), sheet.way, moves=sheet.poses, over=sheet.over, seen=sheet.over and _seen(them), rim=rim)), sheet
    return out


def _picture(path):
    """The use of the picture that a path is, None of another."""
    use = path.node.fill_paint
    return use if use is not None and use.unit == "user" and isinstance(use.node, ImagePaint) and isinstance(use.place, tuple) else None


def _seen(paths: list) -> Callable:
    """How much is painted at places at rest of what these paths are, 0 to 1."""
    from .light import covered

    pictures, plain = [], []
    for h in paths:
        use, b = _picture(h), h._bent
        if use is not None:
            m, x, y = np.reshape(use.place[:4], (2, 2)) @ b.M.T, *(b.M @ use.place[4:] + b.t)
            pictures.append((np.linalg.inv(m), np.array([x, y]), use.node.pixels[:, :, 3]))
        else:
            plain.append((h.node.verbs, np.asarray(h.node.terms[0][0]) @ b.M.T + b.t))
    if plain:
        p = np.concatenate([q for _, q in plain])
        low, size = p.min(0), float(np.ptp(p, axis=0).max()) or 1.0
        cell = size / 1000  # with a rim about it that is empty
        whole = covered(plain, (*(low - 12 * cell), *(low + size + 12 * cell)), (1024, 1024))
        pictures.append((np.eye(2) / (1024 * cell), low - 12 * cell, np.rint(whole * 255)))

    def seen(points: np.ndarray) -> np.ndarray:
        out = np.zeros(len(points))
        for m, at, alpha in pictures:
            h, w = alpha.shape
            q = (points - at) @ m
            on = np.flatnonzero((q > 0).all(1) & (q < 1).all(1))
            x, y = q[on, 0] * w - .5, (1 - q[on, 1]) * h - .5  # smooth between the middles of pixels
            i, j = np.floor(y).astype(int), np.floor(x).astype(int)
            u, v = x - j, y - i
            a = [alpha[(i + k).clip(0, h - 1), (j + l).clip(0, w - 1)] for k in (0, 1) for l in (0, 1)]
            out[on] = np.maximum(out[on], ((a[0] * (1 - u) + a[1] * u) * (1 - v) + (a[2] * (1 - u) + a[3] * u) * v) / 255)
        return out

    return seen


def settle(core, made: dict) -> None:
    """Has the gradients, the pictures and the grain of the edges of what a figure bends lie on it as it was drawn, as the package
    is written."""
    if not ANY[0]:
        return
    stack = [core.root]
    while stack:
        node = stack.pop()
        stack.extend(node.children)
        if node.__dict__.get("bent") is None or isinstance(node, BentSurface):  # which a solid figure bends
            continue
        if node.rest is None and node.edge is not None and node.edge.grain is not None:
            node.rest = at_rest(core, node, made)
        for part in ("fill_paint", "stroke_paint"):
            use = getattr(node, part)
            if use is None or use.unit == "rest" or not isinstance(use.node, (LinearGradient, RadialGradient, ImagePaint)):
                continue
            if node.rest is None:
                node.rest = at_rest(core, node, made)
            place = use.placed(node)
            if use.unit == "box":
                w, _, _, h, x, y = outline_box(node, (1.0, 0.0, 0.0, 1.0, 0.0, 0.0))
                w, h = w or h, h or w  # a level line's box is as high as it is long, about it
                box = 2 * w, 0.0, 0.0, 2 * h, x - w, y - h
                place = box if place is None else _through(box, place)
            setattr(node, part, PaintUse(use.node, place, "rest"))


def on_node(n: Net, values, M: np.ndarray, t: np.ndarray) -> RestMesh:
    """A net for paths whose coordinates `M`, `t` take to its own."""
    Mi = np.linalg.inv(M)
    places = (n.places - t) @ Mi.T
    if not np.array_equal(Mi, np.identity(2)):
        values = [(Mi[0, 0] * x + Mi[0, 1] * y, Mi[1, 0] * x + Mi[1, 1] * y) for x, y in values]
    return RestMesh(places, n.triangles, [(outline_columns(places), AT_REST), *moving(n.weights, values)])


def spread(points: np.ndarray, most: int = 48) -> np.ndarray:
    """Which of many points stand for them all, no two close together: each the farthest from those before it."""
    p = np.asarray(points, float)
    size, out = float(np.ptp(p, axis=0).max()), [int(np.argmin(p.sum(1)))]
    far = np.linalg.norm(p - p[out[0]], axis=1)
    while len(out) < most and far.max() > .02 * size:
        out.append(int(np.argmax(far)))
        far = np.minimum(far, np.linalg.norm(p - p[out[-1]], axis=1))
    return np.array(out)


def in_reach(marks: Marks) -> list[np.ndarray]:
    """Poses of a drawing on marks: each moved about as far as a drawing bends well."""
    return [np.eye(len(marks))[k][:, None] * (np.array(way) * marks.spread / 4) for k in range(len(marks)) for way in ((1, 0), (0, 1))]


__all__ = ["Lying", "Nets", "Sheet", "Ways", "at_rest", "bring", "changes", "cuts", "in_reach", "lying", "ride", "settle", "spread"]
