"""A field of tumbling debris whose object count, mesh count, triangles and motion are parameters.

    python3 perf/workloads/debris/scene.py SPEC [the runner's flags]          e.g.  copies:4000,moving=0.1 --sheet
    python3 perf/workloads/debris/scene.py SPEC --wire FILE                   the wire alone, and what each step of Python took

SPEC is KIND:COUNT[,NAME=VALUE...]. The kinds, which all put the same number of triangles over the same share of the
picture (README.md has the counts), so that two of them differ by one thing:

    copies     COUNT rocks of one mesh
    distinct   COUNT rocks, each a mesh of its own (meshes=M: only M different ones)
    rows       the rocks of `copies` as one object, `P.Copies` over a table: neither glass, edits nor meshes=
    mixed      COUNT rocks of one mesh around one body of `body` triangles (2,000,000), which are beside the field's

    triangles=N  over the whole field (1,280,000). COUNT x 20 x n x n must give it: the mesh is an icosahedron whose
                 faces are cut n times along each edge.
    moving=X     the share of the rocks that turn and drift, each at its own rate: 0 (the default), 0.1, 1, or `one`
    camera=still | moves | away    (still); away: turned round, so that the picture is empty
    view=whole | inside     (whole) the field in front of the camera, or a flat cloud all round it, 60 m to its rim, whose
                 rocks turn where they stand: five in six are outside the picture, and near ones hide most of the others
    drop=outside | unseen   the rocks that no frame can show, or also those that others hide, are not in the scene at all;
                 the hidden ones are listed in the file $DEBRIS_SEEN, which measure.py makes from the pictures' entity ids
    glass=X      the share of the rocks that let light through (0)
    seconds=S    (8) at 30 frames a second
    edit=K       one rock in front has the K-th of a row of colours, or with edit=move:K stands K centimetres aside
    handles=1    the rocks are `palladion.Mesh`, as an author's script writes them, and not the SDK's core nodes
"""
import json
import math
import os
import sys
import time
from dataclasses import dataclass, field
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path[:0] = [p for p in (str(ROOT / "python"), str(ROOT)) if p not in sys.path]

import numpy as np  # noqa: E402

from palladion import expr as E  # noqa: E402
from palladion.core import Camera, Light, Scene, Surface  # noqa: E402

NEAR, FAR = 14.0, 60.0
FOV = math.radians(36)
COVER = 1.15  # the rocks' summed area, in pictures
COVERED = .683  # and the share of the picture behind one of them, some being behind others and some over the edge
COLOURS = np.array([(.42, .24, .13), (.33, .33, .36), (.58, .50, .40), (.16, .25, .38), (.62, .30, .10)])


@dataclass
class Spec:
    kind: str
    count: int
    triangles: int = 1_280_000
    meshes: int = 0  # 0: as the kind has them
    moving: str = "0"
    camera: str = "still"
    view: str = "whole"
    drop: str = ""
    glass: float = 0.0
    body: int = 0
    seconds: float = 8.0
    edit: str = ""
    handles: int = 0
    cuts: int = field(init=False)

    def __post_init__(self):
        if self.kind not in ("copies", "rows", "distinct", "mixed"):
            raise SystemExit(f"debris: no kind {self.kind!r}")
        self.meshes = min(self.count, self.meshes or (self.count if self.kind == "distinct" else 1))
        if self.kind == "mixed":
            self.body = self.body or 2_000_000
        each = self.triangles / self.count / 20
        self.cuts = max(1, round(math.sqrt(each)))
        if abs(self.cuts**2 / each - 1) > .02 and self.cuts > 1:
            raise SystemExit(f"debris: {self.triangles} triangles over {self.count} rocks is not 20 n^2 each")

    def is_moving(self, i: int) -> bool:
        return i == 0 if self.moving == "one" else (i * .6180339887498949) % 1 < float(self.moving)


def spec_of(text: str) -> Spec:
    head, *rest = text.split(",")
    kind, count = head.split(":")
    given = dict(r.split("=", 1) for r in rest)
    kinds = {f: type(getattr(Spec("copies", 16_000), f)) for f in Spec.__dataclass_fields__}
    return Spec(kind, int(count), **{k: kinds[k](v) for k, v in given.items()})


def ball(cuts: int) -> tuple[np.ndarray, np.ndarray]:
    """An icosahedron with each edge cut into `cuts`, on the unit ball: 10 n^2 + 2 points and 20 n^2 triangles."""
    g = (1 + math.sqrt(5)) / 2
    corners = np.array([(-1, g, 0), (1, g, 0), (-1, -g, 0), (1, -g, 0), (0, -1, g), (0, 1, g),
                        (0, -1, -g), (0, 1, -g), (g, 0, -1), (g, 0, 1), (-g, 0, -1), (-g, 0, 1)], float)
    faces = [(0, 11, 5), (0, 5, 1), (0, 1, 7), (0, 7, 10), (0, 10, 11), (1, 5, 9), (5, 11, 4), (11, 10, 2), (10, 7, 6),
             (7, 1, 8), (3, 9, 4), (3, 4, 2), (3, 2, 6), (3, 6, 8), (3, 8, 9), (4, 9, 5), (2, 4, 11), (6, 2, 10), (8, 6, 7),
             (9, 8, 1)]
    n = cuts
    ij = np.array([(i, j) for i in range(n + 1) for j in range(n + 1 - i)])
    at = np.full((n + 2, n + 2), -1)
    at[ij[:, 0], ij[:, 1]] = np.arange(len(ij))
    i, j = ij[ij.sum(1) < n].T
    up = np.stack((at[i, j], at[i + 1, j], at[i, j + 1]), 1)
    i, j = ij[ij.sum(1) < n - 1].T
    down = np.stack((at[i + 1, j], at[i + 1, j + 1], at[i, j + 1]), 1)
    face = np.concatenate((up, down))
    points, triangles = [], []
    for k, (a, b, c) in enumerate(faces):
        a, b, c = corners[[a, b, c]]
        points.append(a + ij[:, :1] / n * (b - a) + ij[:, 1:] / n * (c - a))
        triangles.append(face + k * len(ij))
    points, triangles = np.concatenate(points), np.concatenate(triangles)
    points /= np.linalg.norm(points, axis=1, keepdims=True)
    _, first, same = np.unique(np.round(points, 7), axis=0, return_index=True, return_inverse=True)
    return points[first], same.reshape(-1)[triangles]


def rock(points: np.ndarray, seed: int, rough: int = 4) -> np.ndarray:
    """The ball's points pushed in and out by a few waves, and squashed: the `seed`-th rock."""
    r = np.random.default_rng([7, seed])
    out = np.zeros(len(points))
    for k in range(rough):
        way = r.normal(size=(3, 3)) * (1.5 * 1.7**k)
        out += .24 * .6**k * np.sin(points @ way.T + r.uniform(0, 2 * math.pi, 3)).sum(1) / 1.7
    points = points * (1 + out)[:, None] * r.uniform(.7, 1.15, 3)
    return points / math.sqrt(np.mean((points**2).sum(1)))


def scatter(count: int) -> dict:
    """Where the rocks are and how large: one mixture and one summed area for any count, and, as far as balls of their
    size tell, one share of the picture behind them. A few rocks need not cover what many do, so a small field is the
    first of its seeds that does."""
    for seed in range(1000):
        r = np.random.default_rng([11, seed])
        even = lambda: (r.permutation(count) + r.uniform(0, 1, count)) / count  # noqa: E731  (no gaps, no pattern)
        x, y, z = even(), even(), even()
        depth = (NEAR**3 + z * (FAR**3 - NEAR**3)) ** (1 / 3)
        half = math.tan(FOV / 2)
        size = np.minimum((1 - even() * .995) ** -.33, 3.)  # many small ones and a few large
        # Of a picture at its depth, 16/9 x 1 with height 2 half depth, a rock covers about pi r^2.
        seen = COVER * 16 / 9 / count * size**2 / np.mean(size**2)  # with the picture's height as the unit
        radius = depth * 2 * half * np.sqrt(seen / math.pi)
        if count > 1000 or abs(covered(x * 16 / 9, y, np.sqrt(seen / math.pi)) - COVERED) < .005:
            break
    place = np.stack(((2 * x - 1) * depth * half * 16 / 9, depth, (2 * y - 1) * depth * half), 1)
    axis = r.normal(size=(count, 3))
    axis /= np.linalg.norm(axis, axis=1, keepdims=True)
    return dict(place=place, radius=radius, axis=axis, phase=r.uniform(0, 2 * math.pi, count), rate=r.uniform(.4, 2.2, count),
                way=r.normal(size=(count, 3)) * (.5, .2, .5), shade=r.uniform(.6, 1.3, count), tint=r.integers(0, len(COLOURS), count))


def around(count: int) -> dict:
    """A flat cloud with the camera in its middle: any count hides as much, so its rocks are the smaller the more there are."""
    r = np.random.default_rng([11, 1])
    even = lambda: (r.permutation(count) + r.uniform(0, 1, count)) / count  # noqa: E731
    way, far = 2 * math.pi * even(), np.sqrt(3.5**2 + even() * (60.**2 - 3.5**2))
    size = np.minimum((1 - even() * .995) ** -.33, 3.)
    radius = .30 * math.sqrt(16000 / count) * size / math.sqrt(np.mean(size**2))
    place = np.stack((far * np.sin(way), far * np.cos(way), (even() - .5) * 6), 1)
    axis = r.normal(size=(count, 3))
    axis /= np.linalg.norm(axis, axis=1, keepdims=True)
    return dict(place=place, radius=radius, axis=axis, phase=r.uniform(0, 2 * math.pi, count), rate=r.uniform(.4, 2.2, count),
                way=np.zeros((count, 3)), shade=r.uniform(.6, 1.3, count), tint=r.integers(0, len(COLOURS), count))


def outside(place: np.ndarray, reach: np.ndarray) -> np.ndarray:
    """Which balls no part of the still camera's picture can show: it stands at the origin and looks along +Y."""
    down = math.tan(FOV / 2)
    out = place[:, 1] < -reach
    for a, t in ((0, down * 16 / 9), (2, down)):
        out |= np.abs(place[:, a]) - place[:, 1] * t > reach * math.sqrt(1 + t * t)
    return out


def covered(x, y, radius) -> float:
    high = 180
    v, u = np.mgrid[:high, :high * 16 // 9] / high
    seen = np.zeros(u.shape, bool)
    for a, b, c in zip(x, y, radius):
        seen |= (u - a) ** 2 + (v - b) ** 2 < c * c
    return seen.mean()


def of_rows(spec: Spec, at: dict, shape: dict, kept: np.ndarray):
    """The rocks as one object: what `debris` makes each of, as the columns of a table."""
    from palladion import Copies, Mesh, Rows, turn as turned
    from palladion.theme.colors import linear_to_srgb

    at = {k: v[kept] for k, v in at.items()}
    moves = np.array([spec.is_moving(i) for i in kept.tolist()])
    place, turn = at["place"], turned(at["phase"], at["axis"])
    if moves.any():
        now, still = E.time(), ~moves
        at["rate"][still], at["way"][still] = 0, 0
        place = lambda r: tuple(p + w * now for p, w in zip(r.start, r.way))  # noqa: E731
        turn = lambda r: turned(r.phase + r.rate * now, r.axis)  # noqa: E731
    given = dict(start=at["place"], way=at["way"], rate=at["rate"], phase=at["phase"], axis=at["axis"]) if moves.any() else {}
    tint = [linear_to_srgb(c) for c in at["shade"][:, None] * COLOURS[at["tint"]]]
    rows = Rows(place=place, turn=turn, size=at["radius"], tint=tint, **given)
    return rows.table, Copies(lambda r: Mesh(shape["positions"], shape["indices"], color=r.tint, roughness=.72), rows, key="rocks").node


def debris(spec: Spec, said: dict | None = None):
    """The scene. `said` gets the seconds of its parts: making the meshes (numpy, this script's own) and the nodes (the SDK)."""
    t0 = time.perf_counter()
    s = Scene(fps=30, key="debris", background=(.012, .016, .030))
    s.timeline = s.beat(spec.seconds)
    points, triangles = ball(spec.cuts)
    shapes = [dict(positions=rock(points, m), indices=triangles) for m in range(spec.meshes)]
    field_ = (around if spec.view == "inside" else scatter)(spec.count)
    gone = np.zeros(spec.count, bool)
    if spec.drop:
        if spec.view != "inside" or spec.camera != "still" or spec.drop not in ("outside", "unseen"):
            raise SystemExit("debris: drop=outside or unseen, of view=inside and a camera that stands still")
        gone = outside(field_["place"], field_["radius"] * max(float(np.linalg.norm(x["positions"], axis=1).max()) for x in shapes))
        if spec.drop == "unseen":
            gone[json.loads(Path(os.environ["DEBRIS_SEEN"]).read_text())["unseen"]] = True
    at = {k: v.tolist() for k, v in field_.items()}
    front = min(range(spec.count), key=lambda i: math.dist(at["place"][i], (0, NEAR, 0)))
    body = None
    if spec.body:
        ball_points, ball_triangles = ball(round(math.sqrt(spec.body / 20)))
        body = dict(positions=rock(ball_points, 10**6, rough=9), indices=ball_triangles)
    t1 = time.perf_counter()
    if spec.handles:
        from palladion import Mesh
    now = E.time()
    add = []
    if spec.kind == "rows":
        if spec.glass or spec.edit or spec.meshes > 1:
            raise SystemExit("debris: rows have neither glass, edits nor meshes=")
        add += of_rows(spec, field_, shapes[0], np.flatnonzero(~gone))
    for i in np.flatnonzero(~gone).tolist() if spec.kind != "rows" else ():
        shape = shapes[i % spec.meshes]
        if spec.handles:
            node = Mesh(shape["positions"], shape["indices"], key=f"rock-{i}").node
        else:
            node = Surface(**shape, key=f"rock-{i}")
        x, y, z = at["place"][i]
        a, b, c = at["axis"][i]
        if spec.is_moving(i):
            turn = at["phase"][i] / 2 + at["rate"][i] / 2 * now
            node.rotation = (a * E.sin(turn), b * E.sin(turn), c * E.sin(turn), E.cos(turn))
            u, v, w = at["way"][i]
            node.translation = (x + u * now, y + v * now, z + w * now)
        else:
            h = at["phase"][i] / 2
            node.rotation = (a * math.sin(h), b * math.sin(h), c * math.sin(h), math.cos(h))
            node.translation = (x, y, z)
        node.scale = (at["radius"][i],) * 3
        shade = at["shade"][i]
        node.base_color = tuple(shade * v for v in COLOURS[at["tint"][i]].tolist())
        node.roughness = .72
        if i == front and spec.edit:
            if spec.edit.startswith("move:"):
                node.translation = (x + .01 * float(spec.edit[5:]), y, z)
            else:
                node.base_color = (.9, .02 + .001 * int(spec.edit), .02)
        if spec.glass and (i * .7548776662466927) % 1 < spec.glass:
            node.opacity, node.roughness = .42, .2
        add.append(node)
    if body:
        moon = Surface(**body, key="body")
        moon.translation, moon.scale = (3.5, 34., -1.), (6.5, 6.5, 6.5)
        moon.base_color, moon.roughness = (.30, .27, .25), .85
        add.append(moon)
    s.add(*add)

    sun = Light(key="sun", casts_shadows=False)
    sun.rotation = (.30, .42, 0., math.sqrt(1 - .30**2 - .42**2))
    sun.illuminance, sun.color = 4.2, (1., .93, .82)
    sky = Light(kind="environment", key="sky")
    sky.illuminance, sky.color = .30, (.55, .70, 1.)
    eye = Camera(key="eye")
    eye.vertical_fov = FOV
    if spec.camera == "moves":
        yaw = -.06 + .03 * now
        eye.translation = (-1.2 + .6 * now, .5 * now, .3)
        half = yaw / 2  # Rz(yaw) Rx(90 degrees)
        k = math.sqrt(.5)
        eye.rotation = (k * E.cos(half), k * E.sin(half), k * E.sin(half), k * E.cos(half))
    elif spec.camera == "away":
        eye.rotation = (0., math.sqrt(.5), math.sqrt(.5), 0.)
    else:
        eye.rotation = (math.sqrt(.5), 0., 0., math.sqrt(.5))
    s.add(sun, sky, eye)
    if said is not None:
        said.update(objects=len(add), meshes=t1 - t0, nodes=time.perf_counter() - t1)
    return s


def main() -> None:
    spec, rest = spec_of(sys.argv[1]), sys.argv[2:]
    if rest[:1] == ["--wire"]:
        import resource

        def held() -> int:  # MB, the process's most so far
            return round(resource.getrusage(resource.RUSAGE_SELF).ru_maxrss / (1024 if sys.platform == "linux" else 1 << 20))
        said = {"imports_mb": held()}
        scene = debris(spec, said)
        said["scene_mb"] = held()
        t = time.perf_counter()
        scene.write_wire(Path(rest[1]))
        said["wire"] = time.perf_counter() - t
        said["wire_mb"], said["wire_bytes"] = held(), Path(rest[1]).stat().st_size
        print(json.dumps(said))
        return
    import palladion
    palladion.run(debris(spec), argv=rest)


if __name__ == "__main__":
    main()
