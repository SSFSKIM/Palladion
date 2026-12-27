"""A body that rests on something with any part of it: a shoulder against a door, a back against a wall, a hip against a table, a head on somebody's shoulder.

`{"left shoulder": {"against": door}}` says what touches and not where the body is for it: **the part's own skin lies on the thing's face**, wherever that goes, and the body behind the part finds the way
that costs it least. One that stands leans from its feet, which stay; its hips go aside without that, its trunk and at last its neck bend, each more dearly. Of one that sits hips and trunk do it.

**The skin** of a part is what lies furthest out of it in some two dozen ways, places that go with a bone (`skins_of`). **The face** of a thing is a few planes that lie on it round where the part comes to it, in the
thing's own ways (`face`): one of a wall, those round an edge of a table's, those about a ball. So a part slides along it, and over an edge, and meets a round as a round. Both are found once,
as an act is made; where they touch is a formula of the moment (`rests`), without memory."""

from __future__ import annotations

import functools

import numpy

from . import limbs, skin
from . import turns as T
from .tape import np, plainly

#: How readily a body does what it can to come to what it rests on: it turns about its feet, its hips, and its chest, for each radian squared; it goes aside with its hips, in legs squared.
FEET, HIPS, CHEST, ASIDE = 1.0, .12, .35, .035
#: And with what of its head: how much of what neck and head do in all, and what of the body's is left for them where that rests on something itself.
NECK, HEAD = 1.0, .5
#: Of one who comes to a table with its elbows, how much more dearly than it nods it tilts and turns: the roots of what is left of each.
TO_TABLE = 1.0, .5, .3
#: By how much of the trunk's length above them the hips stay where they are as one who stands bows to a table with its elbows: they go back over the feet.
OVER_HIPS = .35
#: From how far it would have to lean for it on, in lengths of what it leans with, it gives up more and more, and over how much more: it goes along with what goes away, and at last stands by itself again.
LEAVES = .34, .45
#: How far a part gives where it is pressed as hard as can be, in legs: of flesh and cloth, and of a head with its hair.
GIVES, HAIR = .05, .03
#: How large a part is about its joint, in lengths of the trunk: of a shoulder, of the hips and of a place of its own.
ABOUT = {"shoulder": .34, "hips": .46, "chest": .55, "elbow": .13, "place": .13}
#: The ways round the one straight out of a face in which more of its planes look: how far from it, in radians, and how many of them.
ROUND = (.35, 6), (.95, 6)
#: How many numbers tell of a face: which way it looks, one way along it, and how far out each plane is.
FACE = 6 + 1 + sum(k for _, k in ROUND)
#: How far out a plane is that there is none of.
NONE = 99.0
#: Within how much, in legs, places that touch share it.
SOFT = .006


def _out(n: int = 34) -> numpy.ndarray:
    """Ways evenly in all directions."""
    k = numpy.arange(n) + .5
    z, a = 1 - 2 * k / n, numpy.pi * (1 + 5 ** .5) * k
    r = numpy.sqrt(1 - z * z)
    return numpy.stack([r * numpy.cos(a), r * numpy.sin(a), z], 1)


def names(figure) -> tuple:
    """What of a figure can rest on something: parts of its body, its back, and the places that its card names on a bone; nothing of one whose card says of no part how it bends."""
    c = figure.card
    if not any(c.shares.get(p) for p in ("hips", "chest", "neck", "head")):
        return ()
    parts = [p for p in ("hips", "chest", "head") if p in c.body] + ["back"] * ({"hips", "chest"} <= set(c.body))
    parts += [f"{s} shoulder" for s in ("left", "right") if "arm" in c.body and "chest" in c.body]
    parts += [f"{s} elbow" for s in ("left", "right") if {"arm", "hand", "chest"} <= set(c.body) and {"forearm", "elbow"} & set(c.body)]
    return tuple(dict.fromkeys((*parts, *(n for n, (bone, *_) in c.places.items() if bone and bone not in figure._in_limbs))))


@functools.lru_cache(None)
def _skin(figure) -> tuple:
    """All of its skin as it stands, `(places, the bone that each goes with most)`."""
    with plainly():
        S = figure.rig(figure.said({}, 1, looks=False), 1)
        P, of = [], []
        for name, m in figure.file.skins.meshes.items():
            if name in figure.card.hidden:
                continue
            p = figure.file.skins.points(name, S, "smooth")[0]
            groups, most, which = numpy.array(m.meta["groups"], object), numpy.zeros(m.n), numpy.full(m.n, -1)
            for g in (g for g in numpy.unique(m.weight_group) if figure.rig.bones.get(groups[g], {}).get("deform")):
                mine = m.weight_group == g
                much = numpy.bincount(m.weight_point[mine], m.weight[mine], m.n)
                which = numpy.where(much > most, g, which)
                most = numpy.maximum(most, much)
            which = which if len(p) % m.n == 0 else which[~m.hidden]
            which = numpy.tile(which, len(p) // len(which))  # of cloth that has a thickness both sides
            some = which >= 0
            P.append((p if m.own is None else p @ m.own[0][:3, :3].T + m.own[0][:3, 3])[some])
            of.append(groups[which[some]])
        return S, numpy.concatenate(P) if P else numpy.zeros((0, 3)), numpy.concatenate(of) if of else numpy.zeros(0, object)


@functools.lru_cache(None)
def skins_of(figure, name: str) -> tuple:
    """What of a part touches: for each stretch of it that does, the part of the body that it goes along with, its places, each with its bone and as that is at rest, and how far they give,
    `[("chest", [(bone, place)], how far)]`."""
    if name == "back":
        return *(_of(figure, p, "back") for p in ("hips", "chest")),
    return _of(figure, name, None),


@functools.lru_cache(None)
def _of_arms(figure) -> set:
    """The bones of its arms, those too that a rig has hanging from none of its controls but lying along the arm at rest."""
    c, B, out = figure.card, figure.rig.bones, set()
    for s in ("left", "right") if {"arm", "hand"} <= set(c.body) else ():
        top, tip = (numpy.asarray(B[c.side(c.body[k], s)]["rest"], float)[:3, 3] for k in ("arm", "hand"))
        for b in B:
            t = (numpy.asarray(B[b]["rest"], float)[:3, 3] - top) @ (tip - top) / ((tip - top) @ (tip - top))
            off = numpy.linalg.norm(numpy.asarray(B[b]["rest"], float)[:3, 3] - top - t * (tip - top)) / numpy.linalg.norm(tip - top)
            if c.side(c.body["arm"], s) in (b, *limbs.above(b, B)) or .12 < t < 1.5 and off < (.12 if t < .95 else .25):
                out.add(b)
    return out


def _of(figure, name, side) -> tuple:
    c, B = figure.card, figure.rig.bones
    S, P, of = _skin(figure)
    what, long = name.rpartition(" ")[2], figure._trunk_long
    middle = None
    if what == "elbow" and "forearm" not in c.body:  # which its rig bends by itself
        bone, middle = c.side(c.body["arm"], name.split(" ")[0]), figure.elbow_at(S, name.split(" ")[0])
    elif what == "shoulder":
        bone = c.side(c.body["arm"], name.split(" ")[0])
        at = B[bone]["rest"][:3, 3]
    else:
        bone, at = figure.goes_with(name)
    if name == "chest":  # all of it, from between the shoulders
        at = at + (numpy.mean([B[c.side(c.body["arm"], s)]["rest"][:3, 3] for s in ("left", "right")], 0) - at) * .7 if "arm" in c.body else at
    heads = {b for b, _ in c.body.get("head", ())}
    on_head = bool(heads & {bone, *limbs.above(bone, B)})
    of_head = {b: bool(heads & {b, *limbs.above(b, B)}) for b in dict.fromkeys(of)}
    middle = numpy.asarray(figure._goes(S, bone, at))[0] if middle is None else middle
    mine = numpy.array([of_head[b] == on_head for b in of], bool)
    arms = _of_arms(figure)
    if name != "head":
        mine &= numpy.linalg.norm(P - middle, axis=1) < ABOUT.get(what, ABOUT["place"]) * long
    if what != "shoulder" and not on_head:  # no arm that hangs before it
        mine &= numpy.isin(of, list(arms), invert=what != "elbow")
    p, ways, its = P[mine], _out(), of[mine]
    if len(p) < 8:  # hardly anything is drawn there: a ball about the joint, half as large as a part is
        p = middle + .4 * ABOUT.get(what, ABOUT["place"]) * long * ways
        its = numpy.array([bone] * len(p), object)
    if side == "back":  # up from the hips to the chest, or along from there of one on four legs, and what of that looks away from its front
        a, b = (B[c.body[k]]["rest"][:3, 3] for k in ("hips", "chest"))
        along = (b - a) / max(numpy.linalg.norm(b - a), 1e-9)
        out = numpy.array([0.0, abs(along[2]), abs(along[1])])
        out = out - (out @ along) * along
        ways = ways[ways @ out > .45 * numpy.linalg.norm(out)]
    rows = []
    for k in numpy.unique((p @ ways.T).argmax(0)):
        M = numpy.asarray(S.matrix(b := its[k]))[0] @ B[b]["back"]
        rows.append((b, numpy.linalg.solve(M[:3, :3], p[k] - M[:3, 3])))
    part = "elbow" if what == "elbow" else "head" if on_head and name != "neck" else "hips" if name == "hips" or what != "shoulder" and name != "chest" and "hips" in c.body and "chest" in c.body and not {bone, *limbs.above(bone, B)} & {b for b, _ in c.shares["chest"]} else "chest"
    return part, rows, (HAIR if on_head else GIVES) * figure._leg


# -- the face of a thing -------------------------------------------------------------------------
def _ways(n, u) -> numpy.ndarray:
    """The ways that the planes of a face look, that of itself first."""
    v = np.cross(n, u)
    return [n] + [np.cos(a) * n + np.sin(a) * (np.cos(b) * u + np.sin(b) * v) for a, k in ROUND for b in 2 * numpy.pi * numpy.arange(k) / k]


def face(tris, near, size: float, at=None) -> tuple | None:
    """The face of what has this skin where something about `near` comes to it, that is about so large: a place on it and `FACE` numbers from there, `n`, `u` and how far out each plane is;
    `at`: where else on it. None where there is no skin."""
    tris = numpy.asarray(tris, float)
    if not len(tris):
        return None
    q = skin.nearest(tris, near if at is None else at)
    far = numpy.linalg.norm(q - (near if at is None else at), axis=1)
    k = numpy.nonzero(far <= far.min() + 1e-6 * size)[0]
    place, out = q[k[0]], numpy.asarray(near, float) - q[k[0]]
    sides = numpy.cross(tris[k, 1] - tris[k, 0], tris[k, 2] - tris[k, 0])
    sides = sides / numpy.maximum(numpy.linalg.norm(sides, axis=1, keepdims=True), 1e-18)
    n = out / numpy.linalg.norm(out) if numpy.linalg.norm(out) > .02 * size and at is None else sides[numpy.abs(sides @ out).argmax()] * (1.0 if (sides @ out)[numpy.abs(sides @ out).argmax()] >= 0 else -1.0)
    field = skin.Field(tris, place, 1.2 * size)
    if hasattr(field, "values") and float(field(numpy.asarray(near, float)[None])[0]) < 0 and at is None:  # it is in it: out by the way that it came in
        n = -n
    mine = skin._cut(tris[(numpy.linalg.norm(skin.nearest(tris, place) - place, axis=1) < size)], place, size, size / 6).reshape(-1, 3)
    mine = mine[numpy.linalg.norm(mine - place, axis=1) < size]
    u = numpy.cross(n, numpy.eye(3)[numpy.abs(n).argmin()])
    u = u / numpy.linalg.norm(u)
    rows, inner = [], numpy.linalg.norm(mine - place, axis=1) < .75 * size
    for w in _ways(n, u):
        d = (mine - place) @ w
        furthest = float(d.max(initial=0.0))
        rows.append(furthest if not rows or (inner & (d > furthest - .01 * size)).any() else NONE)  # where the furthest lies at the rim of what was looked at, it goes on there
    return place, n, u, rows


# -- the body for it -------------------------------------------------------------------------------
def top_of(tris, near, size: float) -> tuple | None:
    """Where an elbow about `near` comes down on something: a little in from the edge of what of it looks up there, as `face` has it; None where nothing of it does."""
    up = []
    for t, closed in skin._bodies(numpy.asarray(tris, float)):  # its top, and not its underside
        n = numpy.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])
        n = n[:, 2] / numpy.maximum(numpy.linalg.norm(n, axis=1), 1e-18)
        up.append(t[(n if closed else numpy.abs(n)) > .8])
    tris = numpy.concatenate(up) if up else numpy.zeros((0, 3, 3))
    if not len(tris):
        return None
    q = skin.nearest(tris, near)
    k = numpy.linalg.norm((q - near) * (1, 1, .3), axis=1).argmin()
    place, mine = q[k], numpy.abs(q[:, 2] - q[k][2]) < .05 * size
    flat = skin._cut(tris[mine & (numpy.linalg.norm(q - place, axis=1) < size)], place, size, size / 8).mean(1)
    flat = flat[numpy.linalg.norm(flat - place, axis=1) < size]
    way = flat.mean(0) - place if len(flat) else numpy.zeros(3)
    place = place + way * min(1.0, .35 * size / max(float(numpy.linalg.norm(way)), 1e-9)) * (numpy.linalg.norm(way) > .1 * size) * (1, 1, 0)
    return place, numpy.array([0.0, 0.0, 1.0]), numpy.array([1.0, 0.0, 0.0]), [0.0] + [NONE] * (FACE - 7)


def _solve(K, e):
    """`K x = e` for a few numbers of each moment, `K` rows of arrays, as good as symmetric and with something on its diagonal."""
    K, e, m = [list(r) for r in K], list(e), len(e)
    for i in range(m):
        for j in range(i + 1, m):
            f = K[j][i] / K[i][i]
            K[j] = [a - f * b for a, b in zip(K[j], K[i])]
            e[j] = e[j] - f * e[i]
    for i in reversed(range(m)):
        e[i] = (e[i] - sum(K[i][j] * e[j] for j in range(i + 1, m))) / K[i][i]
    return e


def _least(rows):
    return functools.reduce(np.minimum, rows)


def _goals(values, n):
    """What rests on what: `[(part, goal, how much of it does, how hard)]`."""
    out = []
    for (name, w), v in values.items():
        if isinstance(w, tuple) and w[0] == "against" and (name, ("along", w[1])) in values:
            out.append((name, w[1], np.clip(np.asarray(v, float) * np.ones(n), 0.0, 1.0), np.asarray(values.get((name, ("press",)), 0.0), float) * np.ones(n)))
    return out


def _face_now(figure, name, g, S, values, n) -> tuple:
    """The face that a part rests on, at each moment and in the figure's own ways: a place on it, which way each of its planes looks and how far out it is."""
    from .figure import _frame

    full = lambda c, usual=0.0: np.broadcast_to(np.asarray(values.get(c, usual), float), (n,))  # noqa: E731
    x, z = (np.stack([full(("place", (g, 3 + k + i)), float(i == j)) for i in range(3)], 1) for j, k in ((0, 0), (2, 3)))
    W, its = _frame(x, z), [full((name, ("face", g, i))) for i in range(3 + FACE)]
    vec = lambda k: np.stack(its[k:k + 3], 1)  # noqa: E731
    out = T.unit(vec(3) + 1e-6 * np.array([0.0, 0.0, 1.0]))
    u = vec(6)
    u = T.unit(u - out * (u * out).sum(-1)[:, None] + 1e-6 * np.array([1.0, .3, 0.0]))
    turn = lambda v: np.einsum("nij,nj->ni", W, v)  # noqa: E731
    return figure.where(g, S, values) + turn(vec(0)), [turn(w) for w in _ways(out, u)], its[9:]


def _above(q, place, planes, outs) -> tuple:
    """How far a place is over a face, less than 0 behind it, and how far over each of its planes."""
    high = [((q - place) * w).sum(-1) - o for w, o in zip(planes, outs)]
    return functools.reduce(np.maximum, high), high


def _out_of(top, high, planes, soft):
    """The way straight out of a face there."""
    return T.unit(sum(np.exp((h - top) / soft)[:, None] * w for h, w in zip(high, planes)))


def keeps_off(figure, values, S, n) -> list:
    """What it rests on, for what hangs from it: for each the way that a place goes to be before that, by where it is and how thick what hangs there is."""
    def off(name, g, v):
        place, planes, outs = _face_now(figure, name, g, S, values, n)

        def by(q, thick):
            top, high = _above(q, place, planes, outs)
            deep = thick - top
            deep = .5 * (deep + np.sqrt(deep * deep + 1e-6))
            return (v * deep)[:, None] * _out_of(top, high, planes, SOFT * figure._leg)
        return by
    return [off(name, g, v) for name, g, v, _ in _goals(values, n)]


def short(figure, name: str, goal, S, values, tris=None) -> float:
    """How far a part is from what it rests on, of a rig that stands so with all that is said, for one moment: over its face, and of an elbow beside it too, as `tris` lie."""
    place, planes, outs = _face_now(figure, name, goal, S, values, 1)
    q = [figure._goes(S, b, p) for _, P, _ in skins_of(figure, name) for b, p in P]
    off = abs(float(min(numpy.asarray(_above(p, place, planes, outs)[0])[0] for p in q)))
    if tris is not None and name.endswith(" elbow"):
        middle = numpy.mean([numpy.asarray(p)[0] for p in q], 0)
        off = max(off, float(numpy.linalg.norm(((skin.nearest(tris, middle) - middle) * (1, 1, 0)), axis=1).min()))
    return off


def beside(figure, values, S, q, thick: float, n):
    """The way that a place goes to be out of the body that leans, as far as that does."""
    much, by = functools.reduce(np.maximum, [v for *_, v, _ in _goals(values, n)]), np.zeros((n, 3))
    for bone, p, r in figure.trunk[:-2]:
        d = (q + by - figure._goes(S, bone, np.asarray(p, float))) * np.array([1.0, 1.0, .25])
        far = np.sqrt((d * d).sum(-1) + 1e-9)
        deep = r + thick - far
        by = by + (much * .5 * (deep + np.sqrt(deep * deep + 1e-5)) / far)[:, None] * d * np.array([1.0, 1.0, 0.0])
    return by


def is_late(figure, name: str) -> bool:
    """Whether a part goes with the head or is an elbow, whose hand may be there: where that is is known once the head is."""
    return skins_of(figure, name)[0][0] in ("head", "elbow")


def rests(figure, out, values, n, sits, steps, late: bool) -> tuple:
    """Has the parts of a body that rest on something do so, or, `late`, its head and its elbows: `out` is told what the body does for it. By what it is turned, a vector as long as its radians in the figure's own
    ways or None, and the steps with that its feet stay."""
    from .figure import _rolled

    F, B, c = figure, figure.rig.bones, figure.card
    all_ = _goals(values, n)
    goals = [g for g in all_ if is_late(F, g[0]) == late]
    if not goals:
        return None, steps
    turn = lambda R, v: np.einsum("nij,nj->ni", R, v)  # noqa: E731
    back = lambda R, v: np.einsum("nji,nj->ni", R, v)  # noqa: E731
    dot = lambda a, b: (a * b).sum(-1)  # noqa: E731
    parts = {bone: part for part in ("head", "neck", "chest", "hips") for bone, _ in c.shares.get(part, ())}
    rows = [(bone, HIPS if parts[bone] == "hips" else CHEST if parts[bone] == "chest" else NECK if parts[bone] == "neck" else HEAD, share) for bone, _, _ in F._bows for share in [dict(c.shares[parts[bone]]).get(bone, 1.0)]]
    hips = c.body.get("hips")
    on_feet = bool(F.legs) and rows and rows[0][0] == hips
    stands = (1.0 - steps.get(("held", ""), 0.0)) * (1.0 - (np.clip(sits, 0.0, 1.0) if sits is not None else 0.0)) * np.ones(n) if on_feet else np.zeros(n)
    body = 1.0
    if late and len(all_) > len(goals):  # its body stays on what that rests on
        body = 1.0 - functools.reduce(np.maximum, [v for name, _, v, _ in all_ if not is_late(F, name)])
    elbows = [v for name, _, v, _ in goals if name.endswith(" elbow")]
    by_arms = functools.reduce(np.maximum, elbows) if elbows else np.zeros(n)
    up, level = np.array([0.0, 0.0, 1.0]), np.array([1.0, 1.0, 0.0])
    ground = np.zeros((n, 3))
    if on_feet:
        for x in F.legs:
            ground = ground + (np.asarray(x.end, float) * np.array([1.0, 1.0, 0.0]) + np.stack([steps.get((x.name, k), 0.0) + np.zeros(n) for k in ("x", "y")] + [np.zeros(n)], 1)) / len(F.legs)
    legs = [(c.side(c.body["leg"], x.name.split(" ")[0]), np.asarray(x.end, float) + np.stack([steps.get((x.name, k), 0.0) + np.zeros(n) for k in "xyz"], 1), float(numpy.linalg.norm(numpy.asarray(x.top, float) - numpy.asarray(x.end, float))))
            for x in F.legs if x.name in F._controls.feet and "leg" in c.body] if on_feet else []
    whole, yields, pulls = 0.0, [], []
    for again in range(2):  # what the rig does with its bones is not all told by where they begin
        S = F._so_far(out, n)
        at = [S.matrix(bone)[:, :3, 3] for bone, *_ in rows]
        E, touching = S, []
        if elbows:  # where its hands have the elbows: from there they go along with the chest
            told = dict(out)
            F._as_turns(told)
            F._limbs(told, values, n, sits, steps)
            E = F._so_far(told, n)
        for name, g, v, press in goals:
            place, planes, outs = _face_now(F, name, g, S, values, n)
            for part, P, gives in skins_of(F, name):
                up_to = {"hips": ("hips",), "head": ("hips", "chest", "neck", "head")}.get(part, ("hips", "chest"))
                last = max((j for j, (b, *_) in enumerate(rows) if parts[b] in up_to), default=-1)
                if last < 0:
                    continue
                touching.append((last, [F._goes(E, b, p) for b, p in P], place, planes, outs, v, -gives * press, part))
        lean, turns, moved = np.zeros((n, 3)), [np.zeros((n, 3)) for _ in rows], np.zeros((n, 3))
        stays = (OVER_HIPS * F._trunk_long * stands * by_arms)[:, None] * up
        rounds, axes = 2 if again else 4, 1.0 - by_arms[:, None] * (1.0 - np.array(TO_TABLE))
        for k in range(rounds + 1):
            G = _rolled(lean)
            p = (ground + turn(G, at[0] - ground) if on_feet else at[0]) + moved
            ways, joints, after = [], [], []
            for j in range(len(rows)):
                if j:
                    p = p + turn(G, at[j] - at[j - 1])
                if not j and elbows:
                    p = p + (stays - turn(_rolled(turns[0]), stays)) * level
                ways.append(G)
                joints.append(p)
                G = G @ _rolled(turns[j])
                after.append(G)
            if k == rounds:
                break
            meets = []
            for i, (last, P, place, planes, outs, v, deep, part) in enumerate(touching):
                now_ = [joints[last] + turn(after[last], q - at[last]) for q in P]
                off = [_above(q, place, planes, outs)[0] for q in now_]
                gap = _least(off)
                much = [np.exp(-(d - gap) / (SOFT * F._leg)) for d in off]
                spot = sum(m[:, None] * q for m, q in zip(much, now_)) / sum(much)[:, None]
                n_ = _out_of(*_above(spot, place, planes, outs), planes, SOFT * F._leg)
                if len(yields) <= i:
                    over = np.clip((np.maximum(gap - deep, 0.0) / (F._trunk_long + stands * F._leg) - LEAVES[0]) / LEAVES[1], 0.0, 1.0)
                    v = v * (1.0 - over * over * (3 - 2 * over))
                    pulls.append(np.zeros(n))
                goes = [(None, FEET * stands * body * (1.0 - n_[:, 2] * n_[:, 2]), np.cross(spot - ground, n_) * level)] if on_feet else []
                goes += [(j, w * share * (body if parts[bone] in ("hips", "chest") else 1.0) * np.ones(n), np.cross(spot - joints[j] - (0.0 if j else stays), n_) * axes) for j, (bone, w, share) in enumerate(rows[:last + 1])]
                if part == "head":  # what the body does for its head is little, for the neck is there
                    goes = [(j, w * (1.0 if j is not None and parts[rows[j][0]] in ("neck", "head") else .15), r) for j, w, r in goes]
                goes = {j: (w, r) for j, w, r in goes}
                if len(yields) <= i:  # how much it gives way to all else: what rests by a share only goes that share of its way, and of none it is as if nothing were said
                    yields.append((sum(w * dot(r, r) for w, r in goes.values()) + 1e-3 * F._leg ** 2) * (1.0 - v) / np.maximum(v, 1e-5))
                meets.append((deep - gap - yields[i] * pulls[i], n_, goes))
            aside = ASIDE * F._leg ** 2 * stands * body * (1.0 if any(t[-1] != "head" for t in touching) else .15)
            K = [[sum(a[2][j][0] * dot(a[2][j][1], b[2][j][1]) for j in a[2].keys() & b[2].keys()) + aside * dot(a[1] * level, b[1] * level) + (1e-4 * F._leg ** 2 + yields[i] if a is b else 0.0) for b in meets] for i, a in enumerate(meets)]
            pull = _solve(K, [m[0] for m in meets])
            pulls = [a + b for a, b in zip(pulls, pull)]
            for (_, n_, goes), f in zip(meets, pull):
                for j, (w, r) in goes.items():
                    by = (w * f)[:, None] * r
                    if j is None:
                        lean = lean + by
                    else:
                        turns[j] = turns[j] + back(ways[j], by * axes)
                moved = moved + (aside * f)[:, None] * n_ * level
            if legs:  # and down as far as neither leg is too short for it
                first = _rolled(lean)
                p, G = ground + turn(first, at[0] - ground) + moved * level, first @ _rolled(turns[0])
                low = 0.0
                for top, foot, long_ in legs:
                    d = p + turn(G, S.matrix(top)[:, :3, 3] - at[0]) - foot
                    high = np.sqrt(np.maximum(long_ * long_ - d[:, 0] * d[:, 0] - d[:, 1] * d[:, 1], 0.0) + 1e-9)
                    more = d[:, 2] - high
                    low = np.maximum(low, .5 * (more + np.sqrt(more * more + 1e-7)))
                moved = moved * level - (stands * low)[:, None] * up
        first = _rolled(lean)
        for j, (bone, *_) in enumerate(rows):
            R = _rolled(turns[j])
            if not j:
                R = first @ R
            above = B[bone]["parent"]
            A = S.matrix(above)[:, :3, :3] @ B[above]["rest"][:3, :3].T if above else np.repeat(np.eye(3)[None], n, 0)
            F._turn(out, bone, np.swapaxes(A, 1, 2) @ R @ A)
        if hips is not None and rows[0][0] == hips:
            F._shift(out, hips, joints[0] - at[0])
        whole = whole + lean + sum(turns)
    return whole, {**{(foot, "x"): 0.0 * np.ones(n) for foot in F._controls.feet}, **steps}
