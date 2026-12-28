"""A hand that lies on a place of its own body: over the mouth, along a cheek, at the chin, on the chest.

How it lies there is a thing of the hand and of the skin at that place alone, so it is found once for each figure, on the body as it stands at rest, and goes with the bone that the place goes with, wherever that is
turned. The palm looks into the skin, the fingers go on as a lower arm comes that has its elbow hanging, the hand comes on it until skin meets skin, and each finger closes until it lies on it too."""

from __future__ import annotations

import functools

import numpy

from . import grasp, leaning, limbs, skin
from . import turns as T
from .tape import plainly

#: Where the elbow of a hand is that comes to a place of its body, from the shoulder and by the arm's length: out, to the front, and down; and how much of how high the place is over the shoulder it goes up with it.
ELBOW, GOES_UP = (.34, .10, -.42), .35
#: Which part of a hand is on a place: how far from its knuckles, by the length of its middle finger, and how far from its middle to the thumb, 1 between that and the forefinger; and how far along that, if it points.
COVERS, CRADLES, POINTS = (.30, 0.0), (.10, .85), .72
#: Places that stand out, which a hand has between its thumb and its forefinger, and how it is turned there: how much of its fingers' way is up, for as much to the other side, and how much of the palm looks up, for as much back.
STAND_OUT, CRADLED = ("chin",), (.55, .75)
#: How far around a place its skin says where it looks, and how far around it there may be skin that its fingers close on, and that the hand comes on, by hands' lengths; how far a finger lies in it, by how thick it is, as flesh gives; and how far off it, by hands' lengths, one is that doesn't lie on it.
AROUND, NEAR, MEETS, GIVES, OFF = .45, 2.6, 1.3, .22, .45

#: How far a hand goes round about its place so that it is over neither an eye nor the mouth, in radians; how much of the lower arm counts for that, and how far from the hand's middle line one of them is wholly hidden and wholly free,
#: by hands' lengths; and how much counts, against all of that way round: an eye that is hidden, a mouth, and an elbow that is an arm's length over its shoulder.
ROUND, REACHES_BACK, CLEAR, OVER_EYE, OVER_MOUTH, RAISED = 1.9, .6, (.32, .75), 1.5, .7, .8
#: Where in a hand its place may be, along it and across it, by hands' lengths from the middle of it, and what the farthest of them costs; and what it costs to be held off its place, by something that stands out beside it: from how far on, and a hand's length of it.
SLIDES, SLIDES_FAR, STANDS_OFF = (numpy.linspace(-.24, .56, 11), numpy.linspace(-.48, .48, 13)), .5, (.1, 2.5)

#: On somebody else: how far from a joint its skin is looked for, by hands' lengths, and in how many directions; how much it counts that it looks another way than it best would; and how far a wrist bends easily, in to the palm
#: and back, in radians.
OUT, DIRECTIONS, PREFERS, BENDS_IN = 2.2, 200, .8, (.95, .8)

#: How near a wrist comes to its shoulder, by the arm's length, and what it costs to be all that nearer.
FOLDS = .5, 5.0


def skin_there(figure, bone: str, at, reach: float) -> numpy.ndarray | None:
    """The skin of the body at rest about a place, without that of its arms and of what hangs from it: triangles."""
    c, B, out = figure.card, figure.rig.bones, []
    arms = leaning._of_arms(figure)
    hangs = {b for b in B if any(h in (b, *limbs.above(b, B)) for h in _hanging(figure))}
    for name, m in figure.file.skins.meshes.items():
        if name in c.hidden:
            continue
        with plainly():
            P, (sizes, corners, _) = figure.file.skins.points(name, figure._at_rest, "cage")[0], figure.file.skins.cage(name)
        P = P if m.own is None else P @ m.own[0][:3, :3].T + m.own[0][:3, 3]
        first = numpy.repeat(numpy.cumsum(sizes) - sizes, sizes)
        k = numpy.arange(len(corners))
        k = k[(k - first > 0) & (k - first < numpy.repeat(sizes, sizes) - 1)]
        these = numpy.stack([corners[first[k]], corners[k], corners[k + 1]], 1)
        off = numpy.isin(m.weight_group, [i for i, g in enumerate(m.meta["groups"]) if g in arms or g in hangs])
        much = numpy.bincount(m.weight_point[off], m.weight[off], m.n) / numpy.maximum(numpy.bincount(m.weight_point, m.weight, m.n), 1e-9)
        much = much if len(P) % m.n == 0 else much[~m.hidden]
        much = numpy.tile(much, len(P) // len(much))  # of cloth that has a thickness both sides
        these = these[much[these].max(1) < .5]
        tris = P[these]
        out.append(tris[numpy.linalg.norm(tris - at, axis=2).min(1) < reach])
    out = numpy.concatenate(out) if out else numpy.zeros((0, 3, 3))
    return out if len(out) else None


def _hanging(figure) -> set:
    """The first bones of what hangs from it."""
    return {b for chain in figure.card.hangs.values() for b in (chain.get("bones", ())[:1] if isinstance(chain, dict) else ())} & set(figure.rig.bones)


@functools.lru_cache(None)
def lies(figure, side: str, place: str, drawing: str = "relaxed") -> tuple | None:
    """How a hand lies on a place of its own body: its own frame, from its wrist to the place in that, and the joints of its fingers, None of one that is held as a `drawing` says. All as the body is at rest."""
    from .stage import _kept

    def found():
        with plainly():  # numbers, though a program may be being made
            return _found(figure, side, place, drawing)

    return _kept("laid", (figure.file.key, repr(sorted(figure.card.data.get("places", {}).items())), side, place, drawing), found, ("laid", "leaning", "grasp", "skin", "skins", "figure", "bones", "limbs", "card", "files", "turns"))


def _found(figure, side, place, drawing):
    hand, c, B = figure.hand(side), figure.card, figure.rig.bones
    bone, *p = c.places.get(place, (None,))
    if hand is None or not bone or hand.wraps or not {"arm", "hand"} <= set(c.body) or bone in leaning._of_arms(figure):
        return None
    p, x, long = numpy.array(p, float), 1.0 if side == "left" else -1.0, grasp._long(hand)
    tris = skin_there(figure, bone, p, NEAR * long)
    if tris is None or not (near := numpy.linalg.norm(tris - p, axis=2).min(1) < MEETS * long).any():  # nothing is drawn there
        return None
    inside = numpy.asarray(B[bone]["rest"], float)[:3, 3]
    n = _looks(tris, p, AROUND * long, inside)
    shoulder, wrist = (numpy.asarray(B[c.side(c.body[k], side)]["rest"], float)[:3, 3] for k in ("arm", "hand"))
    arm = float(numpy.linalg.norm(wrist - shoulder))
    elbow = shoulder + arm * numpy.array([ELBOW[0] * x, -ELBOW[1], ELBOW[2] + GOES_UP * max(p[2] - shoulder[2], 0.0) / arm])
    if place in STAND_OUT:
        palm, way, (far, aside) = numpy.array([0.0, 1.0, CRADLED[1]]), numpy.array([-x, 0.0, CRADLED[0]]), CRADLES
    else:
        palm, way, (far, aside) = -n, p - elbow, COVERS
    palm = palm / numpy.linalg.norm(palm)
    way = way - (way @ palm) * palm
    way = way / numpy.linalg.norm(way)
    if drawing == "point" and "index" in hand.bones:  # that finger alone is on it, upright: at the lips
        palm, way = -n, numpy.array([.12 * -x, 0.0, 1.0])
        way = way - (way @ palm) * palm
        way = way / numpy.linalg.norm(way)
    return _laid_so(hand, tris, p, palm, way, (far, aside), _face(figure, place), shoulder, arm, inside, drawing, place not in STAND_OUT)


def _laid_so(hand, tris, p, palm, way, covers, face, shoulder, arm: float, inside, drawing: str, slides: bool) -> tuple:
    """A hand on a place of a skin, its palm and its fingers about so: what of it `covers` that, and that it `slides` and goes round to where it lies best."""
    long, near, (far, aside) = grasp._long(hand), numpy.linalg.norm(tris - p, axis=2).min(1) < MEETS * grasp._long(hand), covers
    of = lambda q: (numpy.asarray(q, float) - hand.wrist) @ hand.frame  # noqa: E731
    fingers = [f for f in hand.bones if f != "thumb"]
    middle, first = fingers[len(fingers) // 2 - (len(fingers) > 3)], fingers[0]
    at = of(hand.knuckles) + far * (of(hand.flesh[middle][0]) - of(hand.joints[middle][0]))
    if "thumb" in hand.bones:
        at[1] += aside * ((of(hand.joints[first][0]) + of(hand.flesh["thumb"][0])) / 2 - at)[1]
    if drawing == "point" and "index" in hand.bones:  # that finger alone is on it, upright: at the lips
        at = of(hand.joints["index"][0]) + POINTS * (of(hand.flesh["index"][0]) - of(hand.joints["index"][0]))
    at[2] = 0.0
    if slides and drawing != "point":
        flat = [hand.inside, *(numpy.concatenate([q[0] for q in grasp._spots(grasp.places(hand, f, grasp.row("flat", f, hand)[None]))]) + [0.0, 0.0, (1.0 - GIVES) * hand.flesh[f][1]] for f in fingers)]
        middle_of = at
        way, at = _lies_best(face, tris - p, palm, way, at, numpy.concatenate(flat), float(of(hand.flesh[middle][0])[0]), long, (p[2] - shoulder[2]) / arm, shoulder - p, arm, p)
        c = p + (middle_of - at)[0] * way + (middle_of - at)[1] * numpy.cross(palm, way)  # the palm looks as the skin does at the place and under the middle of it
        palm = palm - _looks(tris, c + _under(tris - c, palm, .04 * long) * palm, AROUND * long, inside)
        palm = palm / numpy.linalg.norm(palm)
        way = way - (way @ palm) * palm
        way = way / numpy.linalg.norm(way)
    F = numpy.stack([way, numpy.cross(palm, way), palm], 1)
    task = grasp.Task(_field((tris - p) @ F, NEAR * long, .04 * long), at, at, numpy.array([0.0, 0.0, -1.0]) @ F)
    held = {f: grasp.row("flat" if drawing == "relaxed" and f != "thumb" else drawing, f, hand) for f in hand.bones}
    spots, thick = [hand.inside], [numpy.zeros(len(hand.inside))]
    for f in fingers:
        joints = grasp._spots(grasp.places(hand, f, held[f][None]))
        joints = joints[:1] if drawing == "relaxed" else joints
        spots.append(q := numpy.concatenate([s[0] for s in joints]))
        thick.append(numpy.full(len(q), (1.0 - GIVES) * hand.flesh[f][1]))
    spots, thick = numpy.concatenate(spots), numpy.concatenate(thick)
    at[2] = _comes_on(tris[near] @ F - p @ F, spots - at, thick, .04 * long)
    task.at = at
    joints = None
    if drawing == "relaxed":
        joints = {f: numpy.concatenate([numpy.asarray(a, float), numpy.zeros(3)])[:3] for f, a in _rests(task, hand).items()}
    return F, at, joints


def on_somebody(hand, tris, place, inside: bool, prefers, shoulder, elbow, arm: float) -> tuple | None:
    """How a hand lies on somebody else, as `lies` has it on its own body: its frame, where in it the place is, and its fingers' joints. `tris`: the skin about there, `place`: a place on it, or `inside` it, a joint: then it lies
    where on the skin round that it comes easily and, as far as may be, where the skin looks as `prefers` says. All in the space of the one whose hand it is, whose `shoulder` and `elbow` are there, `arm` apart from its wrist."""
    long, p = grasp._long(hand), numpy.asarray(place, float)
    if tris is None or not len(tris):
        return None
    if inside:
        q = _round_about(tris, p, OUT * long)
        if not len(q):
            return None
        n = numpy.stack([_looks(tris, one, AROUND * long, p) for one in q])
        bends = numpy.arcsin(numpy.clip((T.unit(q - elbow) * n).sum(1), -1.0, 1.0))  # how far the wrist does, in to the palm
        cost = PREFERS * (1.0 - n @ prefers) + 3 * numpy.maximum(bends - BENDS_IN[0], 0.0) ** 2 + 3 * numpy.maximum(-bends - BENDS_IN[1], 0.0) ** 2 + 6 * numpy.maximum(numpy.linalg.norm(q - shoulder, axis=1) / arm - 1.0, 0.0)
        best = int(cost.argmin())
        q, n = q[best], n[best]
    else:
        q, n = p, _looks(tris, p, AROUND * long, p + .5 * (p - shoulder))
        n = n if n @ (shoulder - p) > -.3 * numpy.linalg.norm(shoulder - p) else -n
    if not (numpy.linalg.norm(tris - q, axis=2).min(1) < MEETS * long).any():  # told to be somewhere beside it
        return None
    way = q - elbow
    way = way - (way @ n) * n
    if not numpy.linalg.norm(way) > 1e-6:
        return None
    F, at, joints = _laid_so(hand, tris, q, -n, way / numpy.linalg.norm(way), COVERS, [], shoulder, arm, q - 2 * long * n, "relaxed", True)
    return F, at + (p - q) @ F, joints


def _round_about(tris, p, reach: float) -> numpy.ndarray:
    """The places at which one that looks from a place in a body in every direction leaves its skin for good."""
    k = numpy.arange(DIRECTIONS) + .5
    up, by = 1 - 2 * k / DIRECTIONS, numpy.pi * (1 + 5 ** .5) * k
    d = numpy.stack([numpy.sqrt(1 - up * up) * numpy.cos(by), numpy.sqrt(1 - up * up) * numpy.sin(by), up], 1)
    a, e, f = tris[:, 0] - p, tris[:, 1] - tris[:, 0], tris[:, 2] - tris[:, 0]
    n = numpy.cross(e, f)
    far = (a * n).sum(1) / numpy.where(numpy.abs(across := d @ n.T) > 1e-12, across, numpy.inf)
    at = far[..., None] * d[:, None] - a
    size = (n * n).sum(1)
    u, v = (numpy.cross(at, f) * n).sum(-1) / size, (numpy.cross(e, at) * n).sum(-1) / size
    far = numpy.where((u >= -1e-9) & (v >= -1e-9) & (u + v <= 1 + 1e-9) & (far > 0) & (far < reach), far, -numpy.inf).max(1)
    there = far > 0
    return p + far[there, None] * d[there]


def _face(figure, place) -> list:
    """What of a face a hand at a place leaves free, where that is at rest, and how much it counts: the eyes, and the mouth if that isn't what it is on."""
    out = [(numpy.asarray(figure.eye(figure._at_rest, s), float)[0], OVER_EYE) for s in ("left", "right")] if figure.sees else []
    mouth = figure.card.places.get("mouth")
    return out + ([(numpy.asarray(figure.own_places["mouth"](figure._at_rest), float)[0], OVER_MOUTH)] if mouth and place != "mouth" else [])


def _heights(tris, palm, way, fine: float):
    """How far behind a palm at a place its skin is, by where across it: a function of places across it, and infinite where there is none. `tris`: about the place."""
    F = numpy.stack([way, numpy.cross(palm, way), palm], 1)
    at, z = _seen(tris @ F, fine)
    cell = numpy.round(at / fine).astype(int)
    low = cell.min(0) - 1
    grid = numpy.full(tuple(cell.max(0) - low + 2), numpy.inf)
    grid[tuple((cell - low).T)] = z
    top = numpy.array(grid.shape) - 1
    return lambda q: grid[tuple(numpy.moveaxis(numpy.clip(numpy.round(q / fine).astype(int) - low, 0, top), -1, 0))]


def _under(tris, palm, fine: float) -> float:
    """How far before a palm the skin is, right under the middle of it."""
    side = numpy.eye(3)[numpy.argmin(numpy.abs(palm))]
    side = side - (side @ palm) * palm
    z = _heights(tris, palm, side / numpy.linalg.norm(side), fine)(numpy.stack(numpy.meshgrid(*2 * [numpy.arange(-1, 2) * fine]), -1)).min()
    return float(z) if numpy.isfinite(z) else 0.0


def _lies_best(face, tris, palm, way, at, spots, tip: float, long: float, high: float, shoulder, arm: float, p) -> tuple:
    """Which way the fingers go and what of the hand is on the place, so that it is over as little of a face as may be and nothing that stands out, a nose, a collar, holds it off: about as it comes by itself, for which it goes
    round about the place and slides on it. `tris`: the skin about the place, `at`: where that is in the hand by itself, `spots`: of the inside of a flat hand, `tip`: how far its longest finger goes, `high`: how far over the
    shoulder the place `p` is, by the arm's length, `shoulder`: where that is from the place. A wrist isn't nearer to its shoulder than an arm folds, `FOLDS`."""
    by, u, v = (a.ravel() for a in numpy.meshgrid(numpy.linspace(-ROUND, ROUND, 41), *SLIDES, indexing="ij"))
    side = numpy.cross(palm, way)
    f = numpy.cos(by)[:, None] * way + numpy.sin(by)[:, None] * side
    a = numpy.cross(palm, f)
    x, y = at[0] + u * long, at[1] + v * long
    cost = (by / ROUND) ** 2 + SLIDES_FAR * ((u / SLIDES[0][-1]) ** 2 + (v / SLIDES[1][-1]) ** 2)
    cost += RAISED * numpy.maximum(high - .5 * f[:, 2], 0.0) + FOLDS[1] * numpy.maximum(FOLDS[0] - numpy.linalg.norm(x[:, None] * f + y[:, None] * a + shoulder, axis=1) / arm, 0.0)
    for e, much in face:
        ex, ey = (f @ (e - p)) + x, (a @ (e - p)) + y
        off = numpy.hypot(ex - numpy.clip(ex, -REACHES_BACK * long, tip), ey) / long  # from a line along the hand and what is next to it of the arm
        cost += much * numpy.clip((CLEAR[1] - off) / (CLEAR[1] - CLEAR[0]), 0.0, 1.0)
    sx, sy = spots[None, :, 0] - x[:, None], spots[None, :, 1] - y[:, None]
    c, s = numpy.cos(by)[:, None], numpy.sin(by)[:, None]
    before = spots[:, 2] - _heights(tris, palm, way, .04 * long)(numpy.stack([c * sx - s * sy, s * sx + c * sy], -1))
    cost += STANDS_OFF[1] * numpy.maximum(before.max(1) / long - STANDS_OFF[0], 0.0)
    best = int(numpy.argmin(cost))
    return f[best], numpy.array([x[best], y[best], 0.0])


def _rests(task, hand) -> dict:
    """The joints of the fingers, closed on the skin; one that something keeps off it, hair that hangs over a neck, is as in a loose hand."""
    angles = grasp.round_it(task, hand)
    one = grasp.Rows(task.at[None], numpy.eye(3)[None])
    off = {f: float(one.far(task.field, numpy.concatenate(grasp._spots(grasp.places(hand, f, a[None])), 1)).min()) for f, a in angles.items()}
    return {f: a if off[f] < OFF * grasp._long(hand) else grasp.row("relaxed", f, hand) for f, a in angles.items()}


def _seen(tris, fine: float) -> tuple:
    """What a hand sees of triangles from before them, along its palm: `(where across it, how far)` of the first skin in each cell that has some."""
    much = numpy.linalg.norm(tris - numpy.roll(tris, 1, 1), axis=2).max(1)
    many = numpy.clip(numpy.ceil(much / fine), 1, 24).astype(int)
    points = [tris.reshape(-1, 3)]
    for k in numpy.unique(many):
        i, j = (v.ravel() for v in numpy.meshgrid(numpy.arange(k + 1), numpy.arange(k + 1)))
        w = numpy.stack([i, j, k - i - j], 1)[i + j <= k] / k
        points.append(numpy.einsum("ma,tai->tmi", w, tris[many == k]).reshape(-1, 3))
    q = numpy.concatenate(points)
    cell = numpy.round(q[:, :2] / fine).astype(int)
    low = cell.min(0)
    wide = cell.max(0) - low + 1
    first = numpy.full(int(wide.prod()), numpy.inf)
    numpy.minimum.at(first, (cell - low) @ numpy.array([wide[1], 1]), q[:, 2])
    here = numpy.nonzero(numpy.isfinite(first))[0]
    return (numpy.stack([here // wide[1], here % wide[1]], 1) + low) * fine, first[here]


def _comes_on(tris, spots, thick, fine: float) -> float:
    """How far before a hand the place is, about which these triangles are, as it comes on them along its palm until the first of its spots meets the skin. By what is seen of them from there alone, so skins that are not
    closed, that lie in each other or have an inner side do as well."""
    at, z = _seen(tris, fine)
    out = -numpy.inf
    for s, r in zip(spots, thick):
        d = ((at - s[:2]) ** 2).sum(1)
        near = d <= max(r, fine) ** 2
        if near.any():
            out = max(out, float((s[2] + numpy.sqrt(numpy.maximum(r * r - d[near], 0.0)) - z[near]).max()))
    return out if numpy.isfinite(out) else 0.0


def _field(tris, reach: float, fine: float) -> skin.Field:
    """How far places are from the skin about a place, less than 0 behind what a hand sees of it from before it, whatever the skin's own sides say."""
    from scipy.spatial import cKDTree

    field = skin.Field(tris, numpy.zeros(3), reach)
    field.round = []
    at, z = _seen(tris, fine)
    grid = numpy.stack(numpy.meshgrid(*(numpy.linspace(a, b, skin.CELLS) for a, b in zip(field.low, field.high)), indexing="ij"), -1).reshape(-1, 3) @ field.ways.T + field.middle
    d, i = cKDTree(at).query(grid[:, :2])
    behind = (d < fine) & (grid[:, 2] > z[i])
    field.values = numpy.where(behind.reshape(field.values.shape), -1.0, 1.0) * numpy.abs(field.values)
    return field


def _looks(tris, p, around: float, inside) -> numpy.ndarray:
    """Which way out the skin looks about a place: the mean of what lies around it, the nearer the more."""
    a, b, c = tris[:, 0], tris[:, 1], tris[:, 2]
    n = numpy.cross(b - a, c - a)
    d = numpy.linalg.norm(tris.mean(1) - p, axis=1)
    out = (p - inside) / max(float(numpy.linalg.norm(p - inside)), 1e-9)
    near = d < 2 * around
    n = n[near] * numpy.where(n[near] @ out < 0, -1.0, 1.0)[:, None] * numpy.exp(-(d[near] / around) ** 2)[:, None]
    n = n.sum(0) if near.any() else out
    size = float(numpy.linalg.norm(n))
    return n / size if size > 1e-12 else out
