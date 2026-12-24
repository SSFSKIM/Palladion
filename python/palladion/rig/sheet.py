"""What a figure's drawings are lit and painted by: how each lay as it was drawn, which of them are one body, and the net under
those that bend (`net`), by which a paint, a brush mark or a form goes with the drawing.

**What goes together is one body**: all that lies on one joint, all that bends along one chain, a whole face. Light takes a body
for one rounded thing, so an arm is a limb before the chest and not a swelling of it."""

from __future__ import annotations

from dataclasses import dataclass, replace
from typing import Callable, Hashable, NamedTuple, Sequence

import numpy as np

from palladion.core import RestMesh
from palladion.core.linear import AT_REST, outline_columns

from .bend import Marks
from .net import Net, net


class Sheet(NamedTuple):
    """One way in which a figure bends what is drawn on it: `way`, which has the `weights` of any place (`bend.Marks`), the `values`
    these are multiplied by, an (x, y) each, some `poses` of them in numbers, for which the net is made, and `over`, which says
    what lies over what where it folds."""

    way: object
    values: Sequence[tuple]
    poses: Sequence[np.ndarray]
    over: Callable | None = None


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


@dataclass
class Lying:
    """A path of a figure as that was drawn: `M`, `t` take its coordinates to the figure's, and `verbs`, `points` are its outline in
    the latter, None where it has no plain one. What has the same `body` is one body; `one` names the drawing it belongs to, of
    several that are seen in turn; `sheet` the way it is bent (`Posed._sheet`), None for what a joint carries whole; `bed` the net
    under it (`on_figures`)."""

    path: object
    by: object
    body: Hashable
    one: tuple
    sheet: Hashable
    M: np.ndarray
    t: np.ndarray
    verbs: np.ndarray | None
    points: np.ndarray | None
    bed: Bed | None = None

    def under(self, memo: dict) -> Lying:
        """It on a copy that `memo` made, whose figure bends it where that was copied with it."""
        return replace(self, path=memo.get(id(self.path), self.path), by=memo.get(id(self.by), self.by))


def lying(path) -> Lying | None:
    """How a path lies on the figure that moves it; None for one that is on none."""
    from palladion.mobject.membership import owner_of

    from .drawn import One
    from .parts import Carried, map_of
    from .posed import Posed

    ones, held, by, bent, top = [], None, None, path._bent, path
    while (top := owner_of(top)) is not None:
        if isinstance(top, One):
            ones.append(id(top))
        elif bent is None and isinstance(top, Carried):
            held = top
        elif isinstance(top, Posed):
            by = top
            if held is not None or bent is not None and bent.by() is top:
                break
    if by is None:
        return None
    node, plain = path.node, not isinstance(path.node.points, tuple)
    if bent is not None:
        body, sheet = by._lies(bent.how)
        points, M, t = np.asarray(node.terms[0][0], float), bent.M, bent.t
        return Lying(path, by, (id(by), body), tuple(ones), sheet, M, t, node.verbs, points @ M.T + t)
    M, t = map_of(path, held or by)
    if held is not None:  # where the joint stood as the figure was drawn
        turn = np.linalg.inv(held._Mi)
        M, t = turn @ M, turn @ t + np.array(by._rest(held._joint.name))
    points = np.asarray(node.points, float).reshape(-1, 2) @ M.T + t if plain else None
    return Lying(path, by, (id(by), held and held._joint.name), tuple(ones), None, M, t, node.verbs if plain else None, points)


class Bed:
    """The net under all that one figure bends in one way, in numbers, made when it is first asked for. The copies of the figure
    share it."""

    def __init__(self):
        self.outlines: list = []
        self.net = self.way = None

    def now(self, sheet: Sheet) -> Net:
        if self.net is None:
            self.net, self.way = net(self.outlines, sheet.way, moves=sheet.poses, over=sheet.over), sheet.way
        if sheet.way is self.way:
            return self.net
        return replace(self.net, weights=sheet.way.weights(self.net.places))  # by marks that something moves only since then


def on_figures(them: Sequence[Lying]) -> list[Lying]:
    """The same, each that bends with the net it is to lie on, one for all that its figure bends in that way."""
    beds, out = {}, []
    for m in them:
        if m.sheet is not None:
            m = replace(m, bed=beds.setdefault((id(m.by), m.sheet), Bed()))
            m.bed.outlines.append((m.verbs, m.points))
        out.append(m)
    return out


def rest_mesh(core, on: Lying, made: dict) -> RestMesh:
    """The net at rest under a path that bends, put on the scene that is being written; `made` keeps those it has. Paths whose
    coordinates are the same share one."""
    key = id(on.by), on.sheet, id(on.bed), on.M.tobytes(), on.t.tobytes()
    if key not in made:
        on.by._settle()
        sheet = on.by._sheet(on.sheet)
        core.root.add(node := on_node(on.bed.now(sheet), sheet.values, on.M, on.t))  # its place counts nowhere
        made[key] = node
    return made[key]


def on_node(n: Net, values, M: np.ndarray, t: np.ndarray) -> RestMesh:
    """A net for paths whose coordinates `M`, `t` take to its own."""
    Mi = np.linalg.inv(M)
    places = (n.places - t) @ Mi.T
    if not np.array_equal(Mi, np.identity(2)):
        values = [(Mi[0, 0] * x + Mi[0, 1] * y, Mi[1, 0] * x + Mi[1, 1] * y) for x, y in values]
    return RestMesh(places, n.triangles, [(outline_columns(places), AT_REST), (n.weights.astype(np.float32), list(values))])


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


__all__ = ["Lying", "Sheet", "Ways", "in_reach", "lying", "on_figures", "rest_mesh", "spread"]
