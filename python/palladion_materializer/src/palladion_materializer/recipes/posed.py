"""The recipe ``posed``: a mesh that a service made of a picture, brought to where our own generator would have put it, so that all that comes after
knows no difference: turned as the picture shows it, before the picture's camera, of the generator's size, and of no more triangles than ours have,
with what they lose painted into the normal map.

A service gives a thing two million triangles, a size and a front of its own, and may have turned it by any angle against the picture. Which one, the
picture says: from every side the thing's outline and colours are held against it, coarsely, and the few best then as finely as when the picture is laid
on it (``likeness``). What was bought stays as it came; this is made of it as often as one likes."""

from __future__ import annotations

import numpy as np

from . import Job, NotMade, likeness, stand, thing, thin
from .colour import lab, looked_up
from .glb import Glb, Unread, shown, textures
from .rays import in_parts

LIMITS = {"triangles": 200_000, "picture": 4096}  # no difference is seen to two million, but in single tufts of fur
FRONTS = {"+z": 0.0, "+x": -90.0}  # degrees about up that bring a service's front before the camera
SMALL, PLACES = 96, 40_000  # points a side of what is compared, and places on the surface that it is drawn from
WIDE = tuple(.3 * 1.13 ** k for k in range(10))  # how much of the picture's longer side a thing may take
YAWS, PITCHES = range(0, 360, 15), (-10, 5, 20, 35)
FAINT = 2.5  # so near the ground's colour (Lab) a point of the picture is of the ground
SURER = .03  # so much liker a thing must be from behind its service's front: of one colour all over, a head looks from there as it does from in front
STARTS, FEW = 8, 5  # guesses that are followed, from sides that lie apart, and the best of them, which are looked at closely


def make(job: Job) -> dict:
    front, upright = job.parameters.get("front", "+z"), job.parameters.get("upright", False)
    if front not in FRONTS:
        raise NotMade(f"front is {front!r}, and may be {', '.join(FRONTS)}")
    try:
        g = Glb.read(job.input("mesh"))
        if not any(len(d.faces) for d in g.drawn()):
            raise Unread("draws nothing")
        said = thing.within(g, LIMITS, thing.asked({}))  # first: a speck that hangs loose, far off, would be of its size and its middle
        said |= _turned(g, job.input("picture").read_bytes(), front, upright)
        g.compact(job.signs)
    except Unread as e:
        raise NotMade(f"the mesh {e}") from None
    (job.out / "posed.glb").write_bytes(g.bytes())
    return {"main": "posed.glb", "files": [{"path": "posed.glb", "role": "model", "media_type": "model/gltf-binary"}], "tools": {**thing.tools(), **said}}


def _turned(g: Glb, picture: bytes, front: str, upright: bool) -> dict[str, str]:
    """Puts a node above it that turns it as the picture has it and brings it to the generator's cube; which way, in words."""
    drawn = [d for d in g.drawn() if len(d.faces)]
    shift = np.cumsum([0, *(len(d.points) for d in drawn)])
    points, faces = np.concatenate([d.points for d in drawn]), np.concatenate([(d.faces[:, ::-1] if d.mirrored else d.faces) + s for d, s in zip(drawn, shift)])
    used, faces = np.unique(faces, return_inverse=True)  # a point that no triangle has is nowhere to be seen
    points, faces = points[used], faces.reshape(-1, 3)
    low, high = points.min(0), points.max(0)
    if not (high - low).max() > 0:
        raise Unread("has no size")
    middle, own = (low + high) / 2, stand.about_up(FRONTS[front])
    points = (points - middle) / (high - low).max() @ own.T
    try:
        turn, said = _found(points, faces, _worn(g, drawn), picture, upright)
    except likeness.Unsure as e:
        turn, said = np.eye(3), f"stands as the service had it: {e}"
    ends = points @ turn.T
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
    at = [thin._uv(g, d, use) for d in drawn] if use else [None]
    if any(a is None for a in at) or (image := shown(g.doc["textures"][use["index"]])) is None:
        return None
    corners = np.concatenate([a[d.faces[:, ::-1] if d.mirrored else d.faces] for a, d in zip(at, drawn)])
    return likeness.opened(g.picture(image))[..., :3], corners - np.floor(corners.mean(1, keepdims=True))  # one that was moved off the picture is on its next tile


def _found(points: np.ndarray, faces: np.ndarray, worn: tuple | None, picture: bytes, upright: bool) -> tuple[np.ndarray, str]:
    """The turn that shows it as the picture does. ``upright``: it was drawn from its own height and stands straight, so that it is turned about up alone."""
    if worn is None:
        raise likeness.Unsure("its colours aren't one picture, by which it could be compared")
    seen = lab(likeness._seen(picture) / 255.0)
    rough = Rough(points, faces, worn, seen)
    ways = [(float(y), float(p), 0.0) for y in YAWS for p in ((0,) if upright else PITCHES)]
    marks = in_parts(lambda k: rough(ways[k.start])[0], len(ways), 1)
    first = _apart([ways[i] for i in np.argsort(marks)[::-1]], 40)[:STARTS]  # a grid's best places lie side by side, and may all be of one wrong side
    best = sorted(in_parts(lambda k: rough.nearer(first[k.start], upright), len(first), 1), reverse=True)
    apart = _apart([way for _, way in best], 12)
    solid = likeness.Solid(points, faces, worn[1])
    close = [(likeness.placed(likeness.View(solid._replace(points=_cubed(points @ turned(w).T)), worn[0]), seen)[1], w) for w in apart[:FEW]]
    alike, way = max(close)
    ahead = max((c for c in close if turned(c[1])[2, 2] > 0), default=None)
    if ahead is not None and alike < ahead[0] + SURER:
        alike, way = ahead
    if alike < likeness.ALIKE:
        raise likeness.Unsure(f"from no side it looks as the picture does (alike to {alike:.2f} of 1)")
    y = (way[0] + 180) % 360 - 180
    return turned(way), f"turned by {y:.0f} degrees, tipped by {way[1]:.0f} and {way[2]:.0f}, as the picture has it (alike to {alike:.2f} of 1)"


def _apart(ways: list[tuple], degrees: float) -> list[tuple]:
    """Those that lie so far from every better one before them."""
    out: list[tuple] = []
    for way in ways:
        if all(np.arccos(np.clip((np.trace(turned(way) @ turned(w).T) - 1) / 2, -1, 1)) > np.radians(degrees) for w in out):
            out.append(way)
    return out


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
    """The thing and its picture at the size of a stamp: how alike they are from a side, whatever the place and the size, in no time."""

    def __init__(self, points: np.ndarray, faces: np.ndarray, worn: tuple[np.ndarray, np.ndarray], seen: np.ndarray):
        from scipy.fft import next_fast_len, rfft2

        f, share = stand.spread_at(points, faces, PLACES)
        self.points = (points[faces[f]] * share[..., None]).sum(1)
        by = SMALL / max(seen.shape[:2])
        self.shape = h, w = tuple(round(n * by) for n in seen.shape[:2])
        small, inside = likeness._sized(seen, h, w), np.zeros((h, w), bool)
        inside[5:-5, 5:-5] = True
        flat = likeness.Ground(small, inside)  # and no one colour, or all of a ground that darkens to a side would be the thing
        out = small - flat.at(np.stack(np.mgrid[:h, :w][::-1], -1) + .5)
        out[np.linalg.norm(out, axis=2) < FAINT] = 0
        if not (much := np.linalg.norm(out)) > 0:
            raise likeness.Unsure("nothing stands out of the picture's ground")
        self.size = next_fast_len(2 * max(h, w), True)
        self.seen = rfft2(out, (self.size,) * 2, (0, 1)) / much
        self.colours = lab(looked_up(worn[0], (worn[1][f] * share[..., None]).sum(1)) / 255) - np.median(small[~inside], 0)

    def __call__(self, way: tuple[float, float, float], wide: tuple = WIDE) -> tuple[float, float]:
        """1 at most, and how much of the picture's longer side it takes then."""
        from scipy.fft import irfft2, rfft2

        p = self.points @ turned(way).T
        deep = likeness.FAR - p[:, 2]
        order = np.argsort(-deep)  # the nearest last, so that it is what stays
        at = (p[:, :2] * (likeness.FAR / deep)[:, None] * (1, -1))[order]
        at = (at - at.min(0)) / (at.max(0) - at.min(0)).max()
        best = (0.0, wide[0])
        for share in wide:
            i, j = (at * (share * SMALL - 1)).astype(int).T
            mine = np.zeros((self.size, self.size, 3))
            mine[j, i] = self.colours[order]
            alike = irfft2(self.seen * np.conj(rfft2(mine, axes=(0, 1))), (self.size,) * 2, (0, 1)).sum(2).max() / (np.linalg.norm(mine) + 1e-9)
            best = max(best, (float(alike), share))
        return best

    def nearer(self, way: tuple[float, float, float], upright: bool) -> tuple[float, tuple]:
        """The best way round about, by steps that grow smaller."""
        (best, share), step = self(way), 8.0
        while step > .9:  # the look from near says it as finely as a stamp can
            tries = [tuple(v + step * s * (k == n) for k, v in enumerate(way)) for n in range(1 if upright else 3) for s in (1, -1)]
            marks = [self(t, (share * .96, share, share * 1.04)) for t in tries]
            if max(marks)[0] > best + 1e-4:
                (best, share), way = max(marks), tries[max(range(len(tries)), key=lambda i: marks[i])]
            else:
                step /= 2
        return best, way
