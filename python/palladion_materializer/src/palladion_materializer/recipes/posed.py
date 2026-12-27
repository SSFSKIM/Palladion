"""The recipe ``posed``: a mesh that a service made of a picture, brought to where our own generator would have put it, so that all that comes after
knows no difference: turned as the picture shows it, before the picture's camera, of the generator's size, and of no more triangles than ours have,
with what they lose painted into the normal map.

A service gives a thing two million triangles, a size and a front of its own, and may have turned it by any angle against the picture. Which one, the
picture says: from every side the thing's outline and colours are held against it, coarsely, and the few best then as finely as when the picture is laid
on it (``likeness``). What was bought stays as it came; this is made of it as often as one likes."""

from __future__ import annotations

from typing import Any

import numpy as np

from . import Job, NotMade, likeness, stand, thing, thin
from .colour import lab, looked_up
from .glb import Glb, Unread, shown, textures
from .rays import in_parts

LIMITS = {"triangles": 200_000, "picture": 4096}  # no difference is seen to two million, but in single tufts of fur
FRONTS = {"+z": 0.0, "+x": -90.0}  # degrees about up that bring a service's front before the camera
SMALL, PLACES = 128, 60_000  # points a side of what is compared, and places on the surface that it is drawn from
YAWS, PITCHES = range(0, 360, 15), (-10, 5, 20, 35)
STANDS_OUT = 8.0  # so far from the ground's colour (Lab) a point of the picture is the thing's
FEW = 4  # best guesses that are looked at closely


def make(job: Job) -> dict:
    front, upright = job.parameters.get("front", "+z"), job.parameters.get("upright", False)
    if front not in FRONTS:
        raise NotMade(f"front is {front!r}, and may be {', '.join(FRONTS)}")
    try:
        g = Glb.read(job.input("mesh"))
        if not any(len(d.faces) for d in g.drawn()):
            raise Unread("draws nothing")
        said = _turned(g, job.input("picture").read_bytes(), front, upright)
        said |= thing.within(g, LIMITS, thing.asked({}))
        g.compact()
    except Unread as e:
        raise NotMade(f"the mesh {e}") from None
    (job.out / "posed.glb").write_bytes(g.bytes())
    return {"main": "posed.glb", "files": [{"path": "posed.glb", "role": "model", "media_type": "model/gltf-binary"}], "tools": {**thing.tools(), **said}}


def _turned(g: Glb, picture: bytes, front: str, upright: bool) -> dict[str, str]:
    """Puts a node above it that turns it as the picture has it and brings it to the generator's cube; which way, in words."""
    drawn = [d for d in g.drawn() if len(d.faces)]
    shift = np.cumsum([0, *(len(d.points) for d in drawn)])
    points, faces = np.concatenate([d.points for d in drawn]), np.concatenate([(d.faces[:, ::-1] if d.mirrored else d.faces) + s for d, s in zip(drawn, shift)])
    low, high = points[faces.ravel()].min(0), points[faces.ravel()].max(0)
    if not (high - low).max() > 0:
        raise Unread("has no size")
    middle, own = (low + high) / 2, stand.about_up(FRONTS[front])
    points = (points - middle) / (high - low).max() @ own.T
    try:
        turn, said = _found(points, faces, _worn(g, drawn), picture, upright)
    except likeness.Unsure as e:
        turn, said = np.eye(3), f"stands as the service had it: {e}"
    ends = points[faces.ravel()] @ turn.T
    ends = ends.min(0), ends.max(0)
    scale = 1 / (ends[1] - ends[0]).max()
    back = turn @ own
    at = -scale * ((ends[0] + ends[1]) / 2) - scale / (high - low).max() * back @ middle
    g.doc["nodes"].append({"name": "posed", "children": g.roots(), "scale": [scale / float((high - low).max())] * 3, "rotation": thing._quaternion(back), "translation": [float(v) for v in at]})
    g.doc["scenes"], g.doc["scene"] = [{"nodes": [len(g.doc["nodes"]) - 1]}], 0
    return {"posed": said}


def _worn(g: Glb, drawn: list) -> tuple[np.ndarray, np.ndarray] | None:
    """The picture of its colours, and where each corner lies in it; None for a thing that wears no one picture."""
    worn = {d.primitive.get("material") for d in drawn}
    uses = dict(textures(g.doc["materials"][worn.pop()])) if len(worn) == 1 and None not in worn else {}
    use = uses.get("baseColorTexture")
    at = [d.primitive["attributes"].get(f"TEXCOORD_{use.get('texCoord', 0)}") for d in drawn] if use else [None]
    if None in at or (image := shown(g.doc["textures"][use["index"]])) is None:
        return None
    return likeness.opened(g.picture(image))[..., :3], np.concatenate([g.table(a).astype(float)[d.faces[:, ::-1] if d.mirrored else d.faces] for a, d in zip(at, drawn)])


def _found(points: np.ndarray, faces: np.ndarray, worn: tuple | None, picture: bytes, upright: bool) -> tuple[np.ndarray, str]:
    """The turn that shows it as the picture does. ``upright``: it was drawn from its own height and stands straight, so that it is turned about up alone."""
    if worn is None:
        raise likeness.Unsure("its colours aren't one picture, by which it could be compared")
    seen = lab(likeness._seen(picture) / 255.0)
    rough = Rough(points, faces, worn, seen)
    ways = [(float(y), float(p), 0.0) for y in YAWS for p in ((0,) if upright else PITCHES)]
    marks = in_parts(lambda k: rough(ways[k.start]), len(ways), 1)
    best = [ways[i] for i in np.argsort(marks)[::-1][:6]]
    best = sorted(in_parts(lambda k: rough.nearer(best[k.start], upright), len(best), 1), reverse=True)
    apart: list[tuple] = []
    for _, way in best:
        if all(np.arccos(np.clip((np.trace(turned(way) @ turned(w).T) - 1) / 2, -1, 1)) > np.radians(12) for w in apart):
            apart.append(way)
    solid = likeness.Solid(points, faces, worn[1])
    close = [(likeness.placed(likeness.View(solid._replace(points=_cubed(points @ turned(w).T)), worn[0]), seen)[1], w) for w in apart[:FEW]]
    alike, way = max(close)
    if alike < likeness.ALIKE:
        raise likeness.Unsure(f"from no side it looks as the picture does (alike to {alike:.2f} of 1)")
    y = (way[0] + 180) % 360 - 180
    return turned(way), f"turned by {y:.0f} degrees, tipped by {way[1]:.0f} and {way[2]:.0f}, as the picture has it (alike to {alike:.2f} of 1)"


def _cubed(p: np.ndarray) -> np.ndarray:
    low, high = p.min(0), p.max(0)
    return (p - (low + high) / 2) / (high - low).max()


def turned(way: tuple[float, float, float]) -> np.ndarray:
    """About up, then towards the camera, then about the way it looks."""
    a, b = np.radians(way[1:])
    x = np.array([[1, 0, 0], [0, np.cos(a), -np.sin(a)], [0, np.sin(a), np.cos(a)]])
    z = np.array([[np.cos(b), -np.sin(b), 0], [np.sin(b), np.cos(b), 0], [0, 0, 1]])
    return z @ x @ stand.about_up(way[0])


class Rough:
    """The thing and its picture at the size of a stamp: how alike they are from a side, in no time."""

    def __init__(self, points: np.ndarray, faces: np.ndarray, worn: tuple[np.ndarray, np.ndarray], seen: np.ndarray):
        from scipy.ndimage import binary_fill_holes, binary_opening, label

        f, share = stand.spread_at(points, faces, PLACES)
        self.points = (points[faces[f]] * share[..., None]).sum(1)
        self.colours = lab(looked_up(worn[0], (worn[1][f] * share[..., None]).sum(1)) / 255)
        by = SMALL / max(seen.shape[:2])
        small = likeness._sized(seen, *(round(n * by) for n in seen.shape[:2]))
        h, w = small.shape[:2]
        rim = np.zeros((h, w), bool)
        rim[4:-4, 4:-4] = True
        out = np.linalg.norm(small - _ground(small, rim), axis=2) > STANDS_OUT
        parts, many = label(binary_opening(binary_fill_holes(out)))
        if not many:
            raise likeness.Unsure("nothing stands out of the picture's ground")
        self.on, self.seen = parts == np.bincount(parts.ravel())[1:].argmax() + 1, small
        j, i = np.nonzero(self.on)
        self.low, self.high = np.array([i.min(), j.min()]), np.array([i.max(), j.max()]) + 1.0

    def __call__(self, way: tuple[float, float, float]) -> float:
        p = self.points @ turned(way).T
        deep = likeness.FAR - p[:, 2]
        at = p[:, :2] * (likeness.FAR / deep)[:, None] * (1, -1)
        low, high = at.min(0), at.max(0)
        at = (at - (low + high) / 2) * (self.high - self.low).max() / (high - low).max() + (self.low + self.high) / 2
        i, j = np.floor(at).astype(int).T
        h, w = self.on.shape
        ok = np.flatnonzero((i >= 0) & (i < w) & (j >= 0) & (j < h))
        ok = ok[np.argsort(-deep[ok])]  # the nearest last, so that it is what stays
        who = np.full((h, w), -1)
        who[j[ok], i[ok]] = ok
        both = (who >= 0) & self.on
        same = both.sum() / max(((who >= 0) | self.on).sum(), 1)
        if both.sum() < 50:
            return float(same)
        a, b = self.seen[both], self.colours[who[both]]
        a, b = a - a.mean(0), b - b.mean(0)
        return float(same + .5 * max((a * b).sum() / (np.linalg.norm(a) * np.linalg.norm(b) + 1e-6), 0))

    def nearer(self, way: tuple[float, float, float], upright: bool) -> tuple[float, tuple]:
        """The best way round about, by steps that grow smaller."""
        best, step = self(way), 8.0
        while step > .4:
            tries = [tuple(v + step * s * (k == n) for k, v in enumerate(way)) for n in range(1 if upright else 3) for s in (1, -1)]
            marks = [self(t) for t in tries]
            if max(marks) > best + 1e-4:
                best, way = max(marks), tries[int(np.argmax(marks))]
            else:
                step /= 2
        return best, way


def _ground(small: np.ndarray, inside: np.ndarray) -> Any:
    return np.median(small[~inside], 0)
