"""A figure as a package has it (package.fbs Rig, SkinnedMesh): its meshes with the stages that bend them, which are the same in every scene, and
the program that is recorded from the plain form for what a scene tells it.

`skin(skins, name)` is a mesh and its stages; `Recording(figure, values, still)` the program. Both give buffers."""

from __future__ import annotations

from dataclasses import dataclass, field

import numpy

from palladion.ir import schema_fb as fb

from . import turns as T
from .skins import _around, _frames
from .tape import Tape, V, laid_out, np

_ONE = 1 << 31


def _begins(rows, n):
    """Where each row's begin in a list sorted by them, and at the end how many there are in all."""
    return numpy.concatenate([[0], numpy.cumsum(numpy.bincount(rows, minlength=n))]).astype(numpy.uint32)


def _by(rows):
    return numpy.argsort(rows, kind="stable")


# -- a mesh and what bends it ----------------------------------------------------------------
@dataclass
class Skin:
    rest: numpy.ndarray
    boxes: numpy.ndarray
    margin: float
    stages: list  # (kind, its fields)
    numbers: int  # how many its stages take beside the joints
    mesh: dict | None  # a ShapeMesh's fields where no stage divides


def _moved(X, P):
    return P if X is None else P @ X[:3, :3].T + X[:3, 3]


def skin(skins, name, levels=None, corner=(0, 0), tiles=(1, 1)) -> Skin:
    """`levels`: how often its faces are divided, else as its artist has it; 0: the faces as they are. `corner` and `tiles`: where its picture lies
    among its coordinates, and how many of their units it is wide and high."""
    m = skins.mesh(name)
    to = m.own[0] if m.own else None
    scale = 1.0 if to is None else float(abs(numpy.linalg.det(to[:3, :3])) ** (1 / 3))
    rest, stages, numbers, margin = _moved(to, m.points.astype(float)), [], 0, 0.0
    low, high = rest.copy(), rest.copy()
    if m.keys:
        at = [k[4].astype(int) for k in m.keys]
        by = [k[5].astype(float) if to is None else k[5] @ to[:3, :3].T for k in m.keys]
        stages.append(("Keys", dict(First=0, Begins=numpy.cumsum([0, *map(len, at)]).astype(numpy.uint32), Points=numpy.concatenate(at).astype(numpy.uint32), Moves=numpy.concatenate(by).astype(numpy.float32))))
        numbers = len(m.keys)
        for (_, v, lo, hi, _, _), p, d in zip(m.keys, at, by):
            low[p] += numpy.minimum(numpy.minimum(d * lo, d * hi), d * v)
            high[p] += numpy.maximum(numpy.maximum(d * lo, d * hi), d * v)
    joints, boxes = len(m.joints) + bool(m.loose.any()), None
    faces, points = None, m.n
    for s in m.meta["stages"]:
        kind = s["kind"]
        if kind == "skin":
            fields, boxes = _pulls(m, low, high, joints)
            fields["Turns"] = bool(s["volume"])
            stages.append(("Joints", fields))
            if s["volume"]:
                margin += .25 * float(numpy.linalg.norm(numpy.maximum(boxes[:, 3:] - boxes[:, :3], 0), axis=1).max())
        elif kind == "lattice":
            l = skins.lattices[s["lattice"]]
            if set(l["ways"]) != {"KEY_BSPLINE"}:
                raise ValueError(f"{name}: a lattice that goes as {l['ways']}")
            u, v, w = map(int, l["counts"])
            stages.append(("Lattice", dict(U=u, V=v, W=w, Low=l["rest"].min(0), High=l["rest"].max(0), First=numbers, Strength=float(s["strength"]))))
            numbers += 24 + 3 * u * v * w
        elif kind == "smooth":
            fields = _smooth(skins, m, s, rest)
            stages.append(("Smooth", fields))
            margin += abs(float(s["scale"])) * float(numpy.linalg.norm(fields["Kept"].reshape(-1, 3), axis=1).max(initial=0))
        elif kind == "solidify":
            if s["offset"] != -1 or s["even"] or not s["rim"] or m.hidden.any():
                raise ValueError(f"{name}: a thickness that isn't known")
            by = scale * s["thickness"] * (s["least"] + (1 - s["least"]) * m.thick)
            stages.append(("Thickness", dict(Sizes=m.face_sizes.astype(numpy.uint32), Corners=m.corners.astype(numpy.uint32), By=numpy.broadcast_to(by, (m.n,)).astype(numpy.float32))))
            margin += float(numpy.abs(by).max())
            points *= 2
        elif kind == "subdivide":
            faces = s
    if m.hidden.any():  # what clothes hide goes when all else is done with it
        there = numpy.nonzero(~m.hidden)[0]
        stages.append(("Shares", dict(Begins=numpy.arange(len(there) + 1, dtype=numpy.uint32), Of=there.astype(numpy.uint32), Share=numpy.ones(len(there), numpy.float32))))
        points = len(there)
    sizes, corners, own = skins.cage(name)
    slots = m.slot[numpy.searchsorted(numpy.cumsum(m.face_sizes), own[numpy.cumsum(sizes) - sizes], "right")]
    order = _by(slots)
    at = numpy.concatenate([numpy.arange(a, a + k) for a, k in zip((numpy.cumsum(sizes) - sizes)[order], sizes[order])])
    sizes, corners, uv = sizes[order], corners[at], ((m.uv[own[at]] - corner) / tiles).astype(numpy.float32)
    begins = _begins(numpy.unique(slots, return_inverse=True)[1], len(numpy.unique(slots)))
    mesh = None
    n = (faces["levels"] if levels is None else levels) if faces else 0
    if n:
        pairs, sharp = numpy.zeros((0, 2), int), numpy.zeros(0)
        if faces["creases"]:
            on, number = numpy.nonzero(m.crease > 0)[0], numpy.where(m.hidden, -1, numpy.cumsum(~m.hidden) - 1)
            pairs = number[m.edges[on]].reshape(-1, 2)
            there = (pairs >= 0).all(1)
            pairs, sharp = pairs[there], 10 * m.crease[on][there] ** 2
        stages.append(("Divide", dict(Levels=int(n), Sizes=sizes.astype(numpy.uint32), Corners=corners.astype(numpy.uint32), Edges=pairs.astype(numpy.uint32), Sharp=sharp.astype(numpy.float32), Uvs=uv,
                                      Slots=begins if len(begins) > 2 else numpy.zeros(0, numpy.uint32))))
    else:
        mesh = [_mesh(points, sizes[a:b], corners[sizes[:a].sum():sizes[:b].sum()], uv[sizes[:a].sum():sizes[:b].sum()]) for a, b in zip(begins[:-1], begins[1:])]
    return Skin(rest, boxes, margin, stages, numbers, mesh)


def _pulls(m, low, high, joints):
    """What pulls each point, and the box of what each joint pulls. What nothing pulls hangs on a joint of its own, which never moves."""
    curved = m.pieces > 0
    bends, of = numpy.unique(numpy.concatenate([m.first[:, None], m.pieces[:, None], m.along], 1)[curved], axis=0, return_inverse=True)
    name = m.first.astype(numpy.int64).copy()
    name[curved] = of.reshape(-1) | _ONE
    loose = numpy.nonzero(m.loose)[0]
    on = ~m.loose[m.p]
    p, name, w = numpy.concatenate([m.p[on], loose]), numpy.concatenate([name[on], numpy.full(len(loose), joints - 1)]), numpy.concatenate([m.w[on], numpy.ones(len(loose))])
    boxes = numpy.concatenate([numpy.full((joints, 3), numpy.inf), numpy.full((joints, 3), -numpy.inf)], 1)
    first, pieces = numpy.concatenate([m.first[on], numpy.full(len(loose), joints - 1)]), numpy.concatenate([m.pieces[on], numpy.zeros(len(loose), int)])
    for j in range(int(pieces.max(initial=0)) + 1):  # any piece of a bone may pull any of its points: where it lies goes by its keys
        there = pieces >= j
        numpy.minimum.at(boxes[:, :3], first[there] + j, low[p[there]])
        numpy.maximum.at(boxes[:, 3:], first[there] + j, high[p[there]])
    none = boxes[:, 0] > boxes[:, 3]
    boxes[none] = 1, 1, 1, 0, 0, 0
    order = _by(p)
    pulls = numpy.zeros(len(p), [("of", "<u4"), ("share", "<f4")])
    pulls["of"], pulls["share"] = name[order], w[order]
    bend = numpy.zeros(len(bends), [("first", "<u4"), ("pieces", "<u4"), ("along", "<f4", 4)])
    if len(bends):
        bend["first"], bend["pieces"], bend["along"] = bends[:, 0], bends[:, 1], bends[:, 2:]
    return dict(Begins=_begins(p, m.n), Pulls=pulls, Bends=bend), boxes


def _smooth(skins, m, s, rest):
    skins._smooth(m, s, m.points[None].astype(float))  # finds its neighbours
    a, b, by = m.way
    count = numpy.maximum(numpy.bincount(a, minlength=m.n), 1)
    soft = skins._rounds(m, s, rest[None])
    A, _ = _frames(m, soft)
    kept = numpy.einsum("cij,ci->cj", A[0], (rest - soft[0])[m.corners])
    before, after = m.fan
    near, corner = _by(a), _by(m.corners)
    return dict(Rounds=int(s["rounds"]), Begins=_begins(a, m.n), Near=b[near].astype(numpy.uint32), Factor=numpy.broadcast_to(by * count, (m.n,)).astype(numpy.float32), Corners=_begins(m.corners, m.n),
                Fan=numpy.stack([before[corner], after[corner]], 1).astype(numpy.uint32), Kept=kept[corner].astype(numpy.float32), Scale=float(s["scale"]))


def _mesh(points, sizes, corners, uv):
    """Triangles over points, a vertex for each pair of coordinates that a point has."""
    start = numpy.cumsum(sizes) - sizes
    fan = numpy.concatenate([numpy.stack([start[sizes > k + 1], start[sizes > k + 1] + k, start[sizes > k + 1] + k + 1], 1) for k in range(1, int(sizes.max()) - 1)])
    key = numpy.empty(len(corners), [("p", "<u4"), ("uv", "<u8")])
    key["p"], key["uv"] = corners, uv.copy().view("<u8").reshape(-1)
    _, seen, name = numpy.unique(key, return_index=True, return_inverse=True)
    vertices = corners[seen]
    _, one, share = numpy.unique(vertices, return_index=True, return_inverse=True)
    return dict(Points=int(points), Indices=name.reshape(-1)[fan].astype(numpy.uint32), Vertices=vertices.astype(numpy.uint32), Shares=one[share.reshape(-1)].astype(numpy.uint32), Uvs=uv[seen])


# -- the program -----------------------------------------------------------------------------
def _numbers(x):
    """The numbers of an array, each known or the place of one that is worked out."""
    return list((x.a if isinstance(x, V) else numpy.asarray(x, float)).ravel())


def _flat(M):
    """A matrix' twelve numbers, column after column."""
    return _numbers(M[:, :3].swapaxes(1, 2) if not isinstance(M, V) else V(M.a[:, :3].swapaxes(1, 2)))


def _upright(M):
    """A map as a node has it (package.fbs Skew): a turn, the size along each axis, the third below 0 where it is mirrored, and how far that leans."""
    x, y, z = M[:, :, 0], M[:, :, 1], M[:, :, 2]
    a = T.unit(x)
    lean = (a * y).sum(1, keepdims=True)
    b = T.unit(y - a * lean)
    c = np.cross(a, b)
    size = np.concatenate([(a * x).sum(1, keepdims=True), (b * y).sum(1, keepdims=True), (c * z).sum(1, keepdims=True)], 1)
    skew = np.concatenate([lean / size[:, 1:2], (a * z).sum(1, keepdims=True) / size[:, 2:3], (b * z).sum(1, keepdims=True) / size[:, 2:3]], 1)
    return np.stack([a, b, c], -1), size, skew


def of_part(M):
    """The thirteen numbers that a frame is read as: its place, its turn (w first), its size and how far it leans."""
    R, size, skew = _upright(M[:, :3, :3])
    return np.concatenate([M[:, :3, 3], T.to_quat(R), size, skew], 1)


class Recording:
    """The program of a figure for some scene. `inputs`: names and values at rest of what a scene tells; `make(told)` gives the rig's state for
    them; `meshes`: which are drawn; `bones`: those whose places something reads, by name, or `{name: (bone, a 4 x 4, as which of `still` it is, or False)}` for a frame that goes with one.
    `more`: what else is read, numbers by a name of their own, there once the state is made."""

    def __init__(self, figure, inputs, make, meshes, bones=(), still=None, more=None):
        K = figure.file.skins
        for hand in figure._controls.hands:  # looked at in the skin, which is no part of the program
            figure.hand(hand.split(" ")[0])
            figure._thigh(hand.split(" ")[0])
        for limb in figure.wrists:
            figure.hand(limb)
        figure._room  # noqa: B018
        with Tape() as tape:
            told = {k: tape.input(repr(k), v) for k, v in inputs.items()}
            S = make(told)
            for name in meshes:
                m = K.mesh(name)
                P = K.palette(m, S)
                for j in range(len(m.joints)):
                    tape.lay((name, "joint", j), _flat(P[:, j]))
                if m.loose.any():
                    tape.lay((name, "joint", len(m.joints)), [1., 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0])
                numbers = [x for v in K.key_values(m, S) for x in _numbers(v)]
                for s in m.meta["stages"]:
                    if s["kind"] == "lattice":
                        l = K.lattices[s["lattice"]]
                        moved = K._hooked(l, S)
                        if moved is None:
                            numbers += [1., 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0] * 2 + [0.] * (3 * len(l["rest"]))
                        else:
                            L, back, D = moved
                            numbers += _flat(back) + _flat(L) + _numbers(D)
                o = numpy.empty((1, len(numbers)), object)
                o[0] = [x if type(x) is int else float(x) for x in numbers]
                tape.output((name, "numbers"), V(o))
            others = {w: still[w](told) for w in dict.fromkeys(b[2] for b in bones.values()) if w} if isinstance(bones, dict) else {}
            for b in bones:
                of, at, apart = bones[b] if isinstance(bones, dict) else (b, None, False)
                M = (others[apart] if apart else S).matrix(of)
                tape.output(("bone", b), of_part(M if at is None else M @ at))
            for k, v in (more or {}).items():
                tape.output(("bone", k), v)
        self.program, self.meshes, self.bones = tape.program(), list(meshes), [*bones, *(more or ())]
        #: Which of the bones lean and which change their size, for any of some sets of what may be told; what never does is a plain place and turn.
        self.leans, self.grows = self._leaning(list(bones))
        self.joints = {n: len(K.mesh(n).joints) + bool(K.mesh(n).loose.any()) for n in meshes}

    def _leaning(self, bones) -> tuple[list, list]:
        if not bones:
            return [], []
        rng, n = numpy.random.default_rng(3), 12
        out = self.program.run({k: rng.uniform(-.2, 1, n) for k in self.program.inputs}, n)
        return tuple([b for b in bones if numpy.abs(out["bone", b][:, of] - usual).max() > 1e-7] for of, usual in ((slice(10, 13), 0.0), (slice(7, 10), 1.0)))

    def _places(self, name):
        """Where an output's numbers lie; those that are known get a place of their own."""
        out = []
        for x in self.program.outputs[name].ravel():
            if type(x) is not int:
                x = self.extra.setdefault(float(x), len(self.extra))
                x = ("extra", x)
            out.append(x)
        return out

    def fields(self):
        """The program as it is written, and the readings: `(name, count, the inputs that reach it)`."""
        self.extra = {}
        p = self.program
        parts = [([int(p.outputs[n, "joint", j].ravel()[0]) for j in range(self.joints[n])], self._places((n, "numbers"))) for n in self.meshes]
        outputs, readings = [], []
        for b in self.bones:
            at = self._places(("bone", b))
            outputs += at
            readings.append((b, len(at), p.reach([x for x in at if type(x) is int])))
        # Known numbers that no step reads stand after the others of their kind, and all that follows makes room.
        first, more = len(p.numbers) - len(p.inputs), len(self.extra)
        L = laid_out(p)
        move = lambda a: numpy.asarray([first + x[1] if type(x) is tuple else x + more * (x >= first) for x in a], numpy.uint32)  # noqa: E731
        args = L["args"] & ~numpy.uint32(_ONE)
        args = (args + more * (args >= first)).astype(numpy.uint32) | (L["args"] & numpy.uint32(_ONE))
        numbers = numpy.concatenate([L["numbers"][:first], list(self.extra), L["numbers"][first:]]).astype(float)
        steps = numpy.zeros(len(L["steps"]), [("op", "<u2"), ("how", "<u2"), ("count", "<u4")])
        steps["op"], steps["how"], steps["count"] = L["steps"].T
        return dict(numbers=numbers, inputs=list(p.inputs), steps=steps, args=args, curves=L["curves"], outputs=move(outputs), parts=[(move(j), move(n)) for j, n in parts]), readings


# -- buffers ---------------------------------------------------------------------------------
def _vector(b, table, name, v):
    """A vector of numbers or of structs, given as an array of their fields."""
    v = numpy.ascontiguousarray(v)
    if v.dtype.fields is None:
        return b.CreateNumpyVector(v.reshape(-1))
    raw = v.tobytes()  # structs of numbers of four bytes or fewer, as they lie
    b.StartVector(v.dtype.itemsize, len(v), 4)
    b.head = b.head - len(raw)
    b.Bytes[b.head:b.head + len(raw)] = raw
    return b.EndVector()


def _table(b, kind, fields):
    """A table of the schema by its fields' names."""
    made = {}
    for k, v in fields.items():
        if isinstance(v, numpy.ndarray) and v.size and k not in ("Low", "High"):
            made[k] = _vector(b, kind, k, v)
        elif not isinstance(v, numpy.ndarray) or k in ("Low", "High"):
            made[k] = v
    getattr(fb, kind + "Start")(b)
    for k, v in made.items():
        getattr(fb, f"{kind}Add{k}")(b, fb.CreateVec3(b, *map(float, v)) if k in ("Low", "High") else v)
    return getattr(fb, kind + "End")(b)


def _tables(b, start, offsets):
    start(b, len(offsets))
    for o in reversed(offsets):
        b.PrependUOffsetTRelative(o)
    return b.EndVector()


def _buffer(size):
    from flatbuffers import Builder

    b = Builder(1024 + size)  # the compiled one has no vector of structs from an array
    b.ForceDefaults(True)
    return b


def skin_bytes(s: Skin) -> bytes:
    b = _buffer(64 * len(s.rest))
    stages = []
    for kind, fields in s.stages:
        one = _table(b, "Skin" + kind, fields)
        fb.SkinStageStart(b)
        getattr(fb, "SkinStageAdd" + kind)(b, one)
        stages.append(fb.SkinStageEnd(b))
    v = _tables(b, fb.SkinDataStartStagesVector, stages)
    b.Finish(_table(b, "SkinData", dict(Rest=s.rest.astype(numpy.float32), Stages=v, Boxes=s.boxes.astype(numpy.float32), Margin=float(s.margin))))
    return bytes(b.Output())


def mesh_bytes(m: dict) -> bytes:
    b = _buffer(64 * m["Points"])
    b.Finish(_table(b, "ShapeMesh", m))
    return bytes(b.Output())


def program_bytes(f: dict) -> bytes:
    b = _buffer(f["numbers"].nbytes + f["args"].nbytes + f["steps"].nbytes + 4096)
    curves = []
    for row in f["curves"]:
        n = int(row[0])
        x, y, ways = row[3:3 + n], row[3 + n:3 + 2 * n], row[3 + 2 * n:].reshape(-1, 9)
        curves.append(_table(b, "RigCurve", dict(X=x, Y=y, Ways=ways[:, 0].astype(numpy.uint8), Cubics=ways[:, 1:].copy(), Before=float(row[1]), After=float(row[2]))))
    parts = [_table(b, "RigPart", dict(Joints=j, Numbers=n)) for j, n in f["parts"]]
    names = [b.CreateString(n) for n in f["inputs"]]
    fields = dict(Inputs=_tables(b, fb.RigProgramStartInputsVector, names), Curves=_tables(b, fb.RigProgramStartCurvesVector, curves), Parts=_tables(b, fb.RigProgramStartPartsVector, parts))
    b.Finish(_table(b, "RigProgram", dict(Numbers=f["numbers"], Steps=f["steps"], Args=f["args"], Outputs=f["outputs"], **fields)))
    return bytes(b.Output())
