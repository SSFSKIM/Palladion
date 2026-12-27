"""The usual ways in which people hold things, and how one of them is fitted to a thing.

`usual.json` has a few dozen, each the middle one of many that were recorded of people as they used a thing, carried it, gave it or took it
(`usual.md` says whose they are and how they were chosen): how far each finger is bent and where the thumb is, which of their bones and whether the
palm meet the thing, and the part of the thing that is in the hand, by its three ways and how long it is along each. All by the hand's own
frame and the way from its wrist to its knuckles.

A thing is looked at in many places. A usual hold is one for a place where the thing is as large and as long; there the thing lies in the hand as it did in that one,
moved and turned as little as has its fingers meet it. What is usual is so found before anything is counted, and what is only possible isn't found."""

from __future__ import annotations

import functools
import json
from pathlib import Path

import numpy as np

from . import grasp
from . import turns as T

#: What a thing is held for: to use it as what it is, to carry it, to give it to somebody, as who takes it from one.
FOR = ("use", "carry", "give", "take")
#: Places of a thing that are looked at; how far round each what is there counts, by hands' lengths; and how many of all ways are looked at a first, a second and a third time.
PLACES, ROUND, FIRST, SECOND, THIRD = 56, .55, 5000, 160, 20
#: What counts of a hold: that the thing there is another than the usual one's; how seldom one holds things so; that fingers are bent otherwise; that one which should meets nothing; and what it was found by.
OTHER, SELDOM, BENT, MISSED, FITS = .25, .20, .08, .12, .20
#: And that a tool that is swung is not against the palm.
LOOSE = 2.0


def what(gives=False, takes=False, uses=False) -> tuple:
    """How much a thing is held for each of `FOR`."""
    return (.1, .1, .8, 0.0) if gives else (.3, .1, 0.0, .6) if takes else (.8, .2, 0.0, 0.0) if uses else (.35, .55, .05, .05)


@functools.lru_cache(1)
def table() -> list:
    return json.loads(Path(__file__).with_name("usual.json").read_text())


class Kind:
    """One of the usual holds as a hand has it."""

    def __init__(self, row: dict, hand):
        long, side = grasp._long(hand), np.array([1.0, _thumb_side(hand), 1.0])
        out, wide = _built(hand)
        there = lambda p: (np.minimum(p, (1.0, np.inf, np.inf)) * (1.0, wide, out) + np.maximum(p - 1.0, 0.0) * (out, 0.0, 0.0)) * side * long  # noqa: E731  where of a hand built otherwise that is
        self.of, self.share, self.palm = row["of"], np.asarray(row["share"]), row["palm"]
        self.at = there(np.asarray(row["at"]))
        ways = (np.asarray(row["ways"]) * side).T
        self.ways = ways * (1, 1, np.linalg.det(ways))
        self.size = np.asarray(row["size"]) * np.sqrt(out)
        self.shape = self.ways @ np.diag(self.size) @ self.ways.T
        self.angles, self.meets = {}, {}
        for f in hand.bones:
            if f != "thumb" and f in row["fingers"]:
                self.angles[f] = grasp.shared(row["fingers"][f], f, hand)
                self.meets[f] = _by_bones(row["meets"][f], len(hand.bones[f]))
        tips = there(np.asarray(row["tips"]))
        of = {f: k for k, f in enumerate(grasp.FINGERS[1:])}
        meeting = [f for f in self.angles if row["meets"][f][-1] == "1"] or list(self.angles)
        if "thumb" in hand.bones:
            joint, tip = there(np.asarray(row["thumb"]))
            aside = np.mean([grasp.places(hand, f, self.angles[f][None])[0, -1] - tips[of[f]] for f in meeting], 0)  # it goes to where this hand's fingers are
            self.angles["thumb"] = _thumb_to(hand, joint + .5 * aside, tip + .5 * aside)
            self.meets["thumb"] = _by_bones(row["meets"]["thumb"], len(hand.bones["thumb"]))
        self.pinch = not row["palm"] and row["meets"]["pinky"] == "000" and "thumb" in self.angles
        #: The spots of its bones, `spans` of them for each: `[(first, past the last, whether it meets the thing)]`.
        spots, thick, self.spans = [], [], []
        for f, a in self.angles.items():
            for k, s in enumerate(grasp._spots(grasp.places(hand, f, a[None]))):
                n = sum(map(len, spots))
                if f == "thumb" and hand.swings and not k:
                    continue  # that one is of the palm
                spots.append(s[0])
                thick.append(np.full(len(s[0]), hand.flesh[f][1]))
                self.spans.append((n, n + len(s[0]), self.meets[f][k]))
        self.own = np.concatenate(spots)
        self.spots, self.thick = np.concatenate([self.own, hand.inside]), np.concatenate([*thick, np.zeros(len(hand.inside))])
        #: The same with its fingers opened by some, up to straight, and which spots are each finger's: on what lies beside the thing, a table, a finger straightens, and closes under the thing as it leaves that (`grasp.cleared`).
        self.opened = [np.concatenate([*(s[0] for f, a in self.angles.items() for s in grasp._spots(grasp.places(hand, f, (a + by * (grasp.straight(hand, f, a) - a))[None]))[int(f == "thumb" and hand.swings):]), hand.inside]) for by in (.5, 1.0)]
        many = [sum(len(s[0]) for s in grasp._spots(grasp.places(hand, f, a[None]))[int(f == "thumb" and hand.swings):]) for f, a in self.angles.items()]
        self.each = np.cumsum([0, *many])


def _thumb_side(hand) -> float:
    at = (np.asarray(hand.joints["thumb"][0]) - hand.wrist) @ hand.frame if "thumb" in hand.joints else (0.0, float(hand.x), 0.0)
    return 1.0 if at[1] >= 0 else -1.0


def _built(hand) -> tuple:
    """How long a hand's fingers are and how wide it is where they begin, against those of the hands in the table."""
    four = [f for f in hand.bones if f != "thumb"]
    long = np.mean([sum(np.linalg.norm(np.subtract(b, a)) for a, b in zip(p, p[1:])) for f in four for p in [[*hand.joints[f][:-1], hand.flesh[f][0]]]])
    wide = np.linalg.norm(np.subtract(hand.joints[four[0]][0], hand.joints[four[-1]][0])) if len(four) > 1 else .72 * grasp._long(hand)
    return float(np.clip(long / grasp._long(hand) / .95, .5, 1.6)), float(np.clip(wide / grasp._long(hand) / .72, .5, 1.5))


def _by_bones(meets: str, n: int) -> list:
    """Which of `n` bones meet a thing where of three these do."""
    return [meets[min(int((k + .5) * 3 / n), 2)] == "1" for k in range(n)]


def _thumb_to(hand, joint, tip) -> np.ndarray:
    """A thumb's angles that have its end and the joint before that nearest to two places."""
    n = len(hand.bones["thumb"])
    a, step = np.zeros((1, n)), np.array([.9, .7, .7] if hand.swings else [.8] * 3)[:min(n, 3)]
    if n > 3:
        return grasp.shared((.3, .3, .3), "thumb", hand)
    low, high = np.array([-.5, -.35, -.35][:n]), np.array([1.5, 1.2, 1.3][:n])
    around = np.stack(np.meshgrid(*[(-1, -.5, 0, .5, 1)] * n, indexing="ij"), -1).reshape(-1, n)
    for _ in range(7):
        some = np.clip(a + around * step, low, high)
        p = grasp.places(hand, "thumb", some)
        cost = ((p[:, -1] - tip) ** 2).sum(1) + .3 * ((p[:, -2] - joint) ** 2).sum(1) + 1e-4 * grasp._long(hand) ** 2 * (some ** 2).sum(1)
        a, step = some[[int(cost.argmin())]], step * .5
    return a[0]


def kinds(hand) -> list:
    if getattr(hand, "_usual", None) is None:
        hand._usual = [Kind(row, hand) for row in table()] if "thumb" in hand.bones and sum(f in grasp.FINGERS for f in hand.bones) > 2 else []
    return hand._usual


def _parts(field, long: float, reach: float) -> tuple:
    """Places in a thing, in the middle of how thick it is there; and of what is round each, its three ways, how long it is along them, and its middle."""
    near = np.linalg.norm(field.near, axis=1) < reach
    P, much = field.near[near], field.much[near]
    if len(P) < 4:
        return np.zeros((0, 3)), np.zeros((0, 3, 3)), np.zeros((0, 3))
    rng = np.random.default_rng(0)
    P = P[rng.choice(len(P), 3000, p=much / much.sum())]
    some = P[:400]
    into = -field.out(some, .03 * long)
    t = np.linspace(.04, 1.2, 30) * long
    d = field(some[:, None] + t[None, :, None] * into[:, None])
    inside = d < 0
    first = np.where((~inside[:, 1:]).any(1), (~inside[:, 1:]).argmax(1) + 1, len(t) - 1)
    last = np.where(inside.any(1), len(t) - 1 - inside[:, ::-1].argmax(1), 0)
    some = np.concatenate([some + .5 * np.where(inside[:, 0] | inside[:, 1], t[first], 0.0)[:, None] * into, (some + .5 * t[last][:, None] * into)[last > first + 1]])  # of a cup its wall, and the cup
    kept = [int(np.linalg.norm(some, axis=1).argmin())]  # places that lie apart
    far = np.linalg.norm(some - some[kept[0]], axis=1)
    while len(kept) < PLACES and far.max() > .06 * long:
        kept.append(int(far.argmax()))
        far = np.minimum(far, np.linalg.norm(some - some[kept[-1]], axis=1))
    some = some[kept]
    d = np.linalg.norm(some[:, None] - P[None], axis=-1)
    ways, sizes = [], []
    for row in d:
        q = P[row < max(ROUND * long, np.partition(row, 40)[40])]
        q = q - q.mean(0)
        _, V = np.linalg.eigh(q.T @ q)
        V = V[:, ::-1]
        ways.append(V * (1, 1, np.linalg.det(V)))
        sizes.append(np.ptp(np.quantile(q @ V, (.04, .96), axis=0), axis=0) / long)
    return some, np.array(ways), np.array(sizes)


#: The four ways round of a body that has three ways, and those between them of one that is as long along two of these.
_FLIPS = np.array([(1, 1, 1), (1, -1, -1), (-1, 1, -1), (-1, -1, 1)], float)
_SPINS = {k: T.from_axis(np.tile(np.eye(3)[k], (3, 1)), np.array([.25, .5, .75]) * np.pi) for k in range(3)}


def _laid(part, way, size, kind) -> np.ndarray:
    """The turns of a hand by which a part of a thing lies in it as the usual one does."""
    out = [np.eye(3)[None]]
    alike = lambda s, a, b: abs(s[a] - s[b]) < .22 * max(s[a], s[b])  # noqa: E731
    for k, (a, b) in enumerate(((1, 2), (0, 2), (0, 1))):
        if alike(size, a, b) or alike(kind.size, a, b):
            out.append(_SPINS[k])
    R = np.concatenate(out)
    return np.einsum("ij,fj,njk,lk->fnil", way, _FLIPS, R, kind.ways).reshape(-1, 3, 3)


def _off(task, rows, kind, hand, more=()) -> tuple:
    """How far off each bone that should meet the thing is from it, and how deep the hand is in it and in what lies beside, by hands' lengths; and of which spots that is."""
    long = grasp._long(hand)
    P = np.broadcast_to(kind.spots, (len(rows), *kind.spots.shape))
    d = rows.far(task.field, P) - kind.thick
    which = np.stack([a + d[:, a:b].argmin(1) for a, b, meets in kind.spans if meets], 1) if any(m for *_, m in kind.spans) else np.zeros((len(rows), 0), int)
    if kind.palm:
        n = len(kind.own)
        which = np.concatenate([which, n + d[:, n:].argmin(1)[:, None]], 1)
    return d / long, which


def place_for(hand, tris, weight, down, heavy: float) -> np.ndarray | None:
    """Where on a thing one would have a hand to use it, if it could be had from anywhere: the middle of what is in the hand then, from the thing's `weight`; None where no usual hold fits it."""
    from . import skin

    task = grasp.Task(skin.Field(tris - weight, (0.0, 0.0, 0.0), 3.2 * grasp._long(hand)), hand.grip("palm", None), np.zeros(3), np.asarray(down, float), None, None, heavy)
    got = [(cost + grasp._dear(task, one, hand, angles, idle=False), at) for cost, one, angles, at in fitted(task, hand, grasp.WAYS, lambda rows, rough=False: np.zeros(len(rows)), what(uses=True), True)[:grasp.RECKONED]]
    return min(got, key=lambda g: g[0])[1] if got else None


def fitted(task, hand, ways, turned_cost, what=None, where: bool = False) -> list:
    """The usual holds that fit a thing best, `[(a cost, a row, {finger: angles})]`: `turned_cost(rows, rough)` is what it costs besides that the thing is there in the hand and turned so; `what`: how much it is held for each of `FOR`. `where`: with each,
    where on the thing that is."""
    long, every = grasp._long(hand), [k for k in kinds(hand) if "palm" in ways and not k.pinch or "pinch" in ways and k.pinch or len(ways) > 1]
    if not every or not hasattr(task.field, "values"):
        return []
    what = np.full(4, .25) if what is None else np.asarray(what, float)
    spots, axes, sizes = _parts(task.field, long, (1.3 if task.told else 3.0) * long)
    if not len(spots):
        return []
    share = np.array([k.share @ what for k in every])
    seldom = SELDOM * np.log(share.max() / share)
    if task.tips is not None:
        seldom = seldom + LOOSE * grasp.swings(task) * np.array([not k.palm for k in every])
    # Every hold at every place, in every way round that is as usual.
    cost, of, at, L = [], [], [], []
    far, swung = np.linalg.norm(spots, axis=1) / long, grasp.swings(task)  # of a tool that is swung the weight is to be far from the hand
    for n, kind in enumerate(every):
        for p, V, size, away in zip(spots, axes, sizes, far):
            other = float(((size - kind.size) ** 2).sum()) / .35 ** 2
            if other > 6.0:
                continue
            Ls = _laid(p, V, size, kind)
            S = np.einsum("nji,j,njk->nik", (W := np.einsum("ij,nik->njk", V, Ls)), size, W)
            other = ((S - kind.shape) ** 2).sum((1, 2)) / .35 ** 2
            cost.append(OTHER * other + seldom[n] + task.away * (1.0 - swung) * away)
            of.append(np.full(len(Ls), n))
            at.append(kind.at - p @ Ls)
            L.append(Ls)
    if not cost:
        return []
    cost, of, rows = np.concatenate(cost), np.concatenate(of), grasp.Rows(np.concatenate(at), np.concatenate(L))
    first = np.argsort(cost, kind="stable")[:FIRST]
    cost, of, rows = cost[first], of[first], rows[first]
    turned = turned_cost(rows, True)
    # As they are, how well they lie there.
    fit = np.zeros(len(cost))
    for n in np.unique(of):
        mine = np.nonzero(of == n)[0]
        d, which = _off(task, rows[mine], every[n], hand)
        fit[mine] = _worth(d, which, every[n]) + _in_way(task, rows[mine], every[n], hand)
    total = cost + turned + FITS * np.log1p(fit)
    kept, each = [], {}
    for i in np.argsort(total, kind="stable"):
        if each.get(of[i], 0) < 10 and all(of[j] != of[i] or np.linalg.norm(rows.at[i] - rows.at[j]) > .12 * long or np.trace(rows.L[i].T @ rows.L[j]) < 2.6 for j in kept):
            kept.append(i)
            each[of[i]] = each.get(of[i], 0) + 1
            if len(kept) == SECOND:
                break
    of, rows = of[kept], rows[kept]
    base = cost[kept]
    # Moved and turned a little, so that what should meet the thing does.
    out = []
    for n in np.unique(of):
        mine, kind = np.nonzero(of == n)[0], every[n]
        now_ = rows[mine]
        for _ in range(8):
            now_ = _nearer(task, now_, kind, hand)
        d, which = _off(task, now_, kind, hand)
        c = base[mine] + turned_cost(now_) + FITS * np.log1p(_worth(d, which, kind) + _in_way(task, now_, kind, hand))
        out += [(float(c[i]), n, now_[[i]]) for i in range(len(mine))]
    out.sort(key=lambda g: g[0])
    out = out[:THIRD]
    # And its fingers closed on it.
    got = []
    for n in dict.fromkeys(n for _, n, _ in out):
        mine, kind = [(c, r) for c, m, r in out if m == n], every[n]
        now_ = grasp.Rows(np.concatenate([r.at for _, r in mine]), np.concatenate([r.L for _, r in mine]))
        d, which = _off(task, now_, kind, hand)
        way = _in_way(task, now_, kind, hand)
        was = FITS * (np.log1p(_worth(d, which, kind) + way) - way)
        angles, more = _closed(task, now_, kind, hand)
        got += [(float(c - was[i] + more[i]), r, {f: a[i] for f, a in angles.items()}, *([(kind.at - r.at[0]) @ r.L[0].T] if where else [])) for i, (c, r) in enumerate(mine)]
    return sorted(got, key=lambda g: g[0])


def _worth(d, which, kind) -> np.ndarray:
    """What it costs that bones which should meet the thing are off it or in it, and that others are in it."""
    meets = np.take_along_axis(d, which, 1)
    return 3.0 * np.abs(meets).mean(1) + 2.5 * np.maximum(-d - .02, 0.0).sum(1) if which.shape[1] else 2.5 * np.maximum(-d - .02, 0.0).sum(1)


def _in_way(task, rows, kind, hand) -> np.ndarray:
    """What it costs that the hand and the lower arm are in what lies beside the thing, or the lower arm in that."""
    long, arm = grasp._long(hand), task.arm(rows.L)
    out = sum(grasp._deep(f, rows, arm, grasp.THICK * long) for f in (task.field, task.beside)) + np.zeros(len(rows))
    if task.beside is not None:
        deep = _beside(task, rows, kind)
        out = out + deep[0][:, kind.each[-1]:].sum(1) + np.min([np.add.reduceat(d[:, :kind.each[-1]], kind.each[:-1], 1) for d in deep], 0).sum(1)
    return 2.5 * out / long


def _beside(task, rows, kind) -> list:
    """How deep each spot of the hand is in what lies beside the thing, with its fingers as they are and opened by some."""
    return [np.maximum(.6 * kind.thick - rows.far(task.beside, np.broadcast_to(p, (len(rows), *p.shape))), 0.0) for p in (kind.spots, *kind.opened)]


def _nearer(task, rows, kind, hand) -> "grasp.Rows":
    """The rows, the thing in each moved and turned a little toward where the bones that should meet it do."""
    long = grasp._long(hand)
    d, which = _off(task, rows, kind, hand)
    n, m, k = len(rows), len(kind.spots), which.shape[1]
    P = np.broadcast_to(kind.spots, (n, m, 3))
    deep = np.maximum(-d - .01, 0.0)
    g = rows.out(task.field, P, .02 * long)
    r = np.concatenate([np.take_along_axis(d, which, 1), -1.5 * deep], 1)
    G = np.concatenate([np.take_along_axis(g, which[..., None], 1), 1.5 * g * (deep > 0)[..., None]], 1)
    Q = np.concatenate([np.take_along_axis(P, which[..., None], 1), P], 1)
    if task.beside is not None:
        deep, n_, i = _beside(task, rows, kind), kind.each[-1], np.arange(n)[:, None]
        best = np.repeat(np.argmin([np.add.reduceat(d[:, :n_], kind.each[:-1], 1) for d in deep], 0), np.diff(kind.each), 1)  # each finger opened as is best
        best = np.concatenate([best, np.zeros((n, m - n_), int)], 1)
        e, P = 1.5 * np.stack(deep)[best, i, np.arange(m)] / long, np.stack([kind.spots, *kind.opened])[best, np.arange(m)]
        r, G, Q = np.concatenate([r, -e], 1), np.concatenate([G, 1.5 * rows.out(task.beside, P, .02 * long) * (e > 0)[..., None]], 1), np.concatenate([Q, P], 1)
    J = np.concatenate([-G, -np.cross((Q - kind.at) / long, G)], 2)
    x = np.linalg.solve(np.einsum("nmi,nmj->nij", J, J) + np.diag([.06, .06, .06, .25, .25, .25]), -np.einsum("nmi,nm->ni", J, r)[..., None])[..., 0]
    move, turn = np.clip(x[:, :3], -.12, .12) * long, x[:, 3:]
    a = np.linalg.norm(turn, axis=1)
    R = T.from_axis(turn / np.maximum(a, 1e-12)[:, None] + (a < 1e-12)[:, None] * (1.0, 0, 0), np.minimum(a, .25)).transpose(0, 2, 1)
    return grasp.Rows(kind.at + np.einsum("ni,nij->nj", rows.at - kind.at, R) + move, rows.L @ R)


def _closed(task, rows, kind, hand) -> tuple:
    """The fingers closed on the thing about as the usual hold has them, and what that costs: that they are bent otherwise, and that one meets nothing where it should."""
    n, angles, cost = len(rows), {}, np.zeros(len(rows))
    fingers = [f for f in kind.angles if f != "thumb"] + ["thumb"] * ("thumb" in kind.angles)
    for f in fingers:
        a, meets, thumb = kind.angles[f], any(kind.meets[f]), f == "thumb"
        swing = np.r_[1.0, np.zeros(len(a) - 1)] if thumb and hand.swings else np.zeros(len(a))  # it doesn't swing further over the palm
        begin = np.tile(np.where(swing > 0, a, .6 * a - .12), (n, 1))
        end = np.where(swing > 0, a, np.minimum(1.25 * a + .3, grasp.PAST * grasp.row("fist", f, hand) + .1) if meets else a)
        for _ in range(4):  # it opens until it is out of the thing
            deep = rows.far(task.field, np.concatenate(grasp._spots(grasp.places(hand, f, begin))[int(thumb and hand.swings):], 1)).min(1) < .9 * hand.flesh[f][1]
            if not deep.any():
                break
            begin[deep] -= np.where(swing > 0, .12, np.where(np.cumsum(swing == 0) == 1, .16, .06))
        over = [(grasp.places(hand, g, angles[g]), hand.flesh[g][1]) for g in ("index", "middle") if g in angles] if thumb else ()
        now_, d, went = grasp.closes(task, rows, hand, f, begin, np.maximum(end, begin), over=over)
        touches = d[:, -1] < .25 * hand.flesh[f][1] if kind.meets[f][-1] else (d < .25 * hand.flesh[f][1]).any(1)
        if meets:
            now_[~touches] = np.minimum(np.maximum(begin[~touches], a), now_[~touches])
            cost += MISSED * ~touches * (2.0 if thumb else 1.0)
        cost += BENT * (np.abs(now_ - a).sum(1) / 1.2) ** 2 / len(fingers) * (1.0 if meets else .5)
        spots = np.concatenate(grasp._spots(grasp.places(hand, f, now_))[int(thumb and hand.swings):], 1)
        cost += 2.5 * FITS * np.maximum(.85 * hand.flesh[f][1] - rows.far(task.field, spots), 0.0).sum(1) / grasp._long(hand)
        angles[f] = now_
    return angles, cost
