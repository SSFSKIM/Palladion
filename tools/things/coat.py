"""A coat of hair, wool or down for a painted thing: which hairs stand where, which way, how long and in what colours.

    python3 coat.py made/rabbit [--many 300000] [--long .06] [--short .02]      by a Python with numpy, numba, scipy, PIL

Lengths are shares of the thing's height. Nothing is said of the subject: the way of the hair comes from the lines in its photographs (which know no
forwards) and from the way over the skin away from its nose (which does); it is shorter where the body is thin, an ear or a leg, and near the
nose; there is none on the parts that `repaint.py` found bare; its colours come from the painted skin that each part of a strand lies over, so
that the coat keeps the pattern.
Writes made/<name>/coat.npz: place, turn, size, root and tip colours (linear), skin (the normal it stands on), and strands.npz, the same as the engine's body of strands takes it.
"""
import argparse
import json
from pathlib import Path

import numpy as np

import onto
from glbs import normals_of

LONG, SHORT = .06, .02
BARE = "eye", " ear", "long feathers", "beak", "claw", "hoof", "hoove", "horn", "bare"  # parts whose words say so carry no hair


def melted(p, faces, much, wide):
    """The form without what is finer than `wide`, as far as `much` says at each point."""
    e = np.concatenate([faces[:, [0, 1]], faces[:, [1, 2]], faces[:, [2, 0]]])
    e = np.unique(np.sort(e, 1), axis=0)
    n = np.bincount(e.ravel(), minlength=len(p)).clip(1)[:, None]
    step = np.median(np.linalg.norm(p[e[:, 0]] - p[e[:, 1]], axis=1))
    mean = lambda x: np.stack([np.bincount(e[:, 0], x[e[:, 1], c], len(x)) + np.bincount(e[:, 1], x[e[:, 0], c], len(x)) for c in range(x.shape[1])], 1) / n  # noqa: E731
    much = np.repeat(much[:, None], 2, 1)
    for _ in range(20):
        much = .5 * much + .5 * mean(much)
    for _ in range(int(4 * (wide / step) ** 2)):
        p = p + .5 * much[:, :1] * (mean(p) - p)
    return p


def thickness(points, at, n, most, some=20000):
    """How thick the body is under each place: the radius of the largest ball that touches the skin there from inside; asked at some, read by all."""
    from scipy.spatial import cKDTree
    tree, few = cKDTree(points), np.arange(0, len(at), max(1, len(at) // some))
    p, m, r = at[few], n[few], np.full(len(few), float(most))
    for _ in range(12):
        d, i = tree.query(p - m * r[:, None], workers=4)
        to = p - points[i]
        r = np.where(d < r * .995, np.clip((to * to).sum(1) / np.maximum(2 * (to * m).sum(1), 1e-9), 1e-3, r), r)
    near = cKDTree(p)
    r = np.median(r[near.query(p, 24, workers=4)[1]], 1)
    d, k = near.query(at, 4, workers=4)
    w = 1 / np.maximum(d, 1e-6)
    return (r[k] * w).sum(1) / w.sum(1)


def ways(luma, sigma=3.0):
    """Which way lines run at each pixel of a picture, as an angle without a sign, and how surely: its structure tensor."""
    from scipy.ndimage import gaussian_filter as g
    gx, gy = g(luma, 1.0, order=(0, 1)), g(luma, 1.0, order=(1, 0))
    xx, yy, xy = g(gx * gx, sigma), g(gy * gy, sigma), g(gx * gy, sigma)
    angle = .5 * np.arctan2(2 * xy, xx - yy) + np.pi / 2
    return angle, np.hypot(xx - yy, 2 * xy) / (xx + yy + 1e-9)


def flat(v, n):
    v = v - (v * n).sum(1, keepdims=True) * n
    return v / np.maximum(np.linalg.norm(v, axis=1, keepdims=True), 1e-9)


def outwards(points, faces, front):
    """At each point the way over the skin that leads away from `front` fastest, and how far it has come."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import dijkstra
    _, first, back = np.unique(np.round(points * 1e5).astype(np.int64), axis=0, return_index=True, return_inverse=True)
    back = back.reshape(-1)
    p, F = points[first], back[faces]
    e = np.concatenate([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]])
    e = np.unique(np.sort(e, 1), axis=0)
    e = e[e[:, 0] != e[:, 1]]
    graph = coo_matrix((np.linalg.norm(p[e[:, 0]] - p[e[:, 1]], axis=1), (e[:, 0], e[:, 1])), (len(p), len(p))).tocsr()
    start = np.flatnonzero(np.linalg.norm(p - front, axis=1) < .02 + np.linalg.norm(p - front, axis=1).min())
    d = dijkstra(graph, directed=False, indices=start, min_only=True)
    lost = ~np.isfinite(d)  # what hangs together with nothing else goes by the straight way
    d[lost] = np.linalg.norm(p[lost] - front, axis=1)
    a, b, c = (p[F[:, k]] for k in range(3))
    n = np.cross(b - a, c - a)
    two = np.maximum((n * n).sum(1, keepdims=True), 1e-24)
    slope = (d[F[:, [0]]] * np.cross(n, c - b) + d[F[:, [1]]] * np.cross(n, a - c) + d[F[:, [2]]] * np.cross(n, b - a)) / two
    slope *= two ** .5
    out = np.stack([np.bincount(F.ravel(), np.repeat(slope[:, k], 3), len(p)) for k in range(3)], 1)
    for _ in range(12):  # the edges' own zigzag goes
        s = np.stack([np.bincount(e[:, 0], out[e[:, 1], k], len(p)) + np.bincount(e[:, 1], out[e[:, 0], k], len(p)) for k in range(3)], 1)
        out = .5 * out / np.maximum(np.linalg.norm(out, axis=1, keepdims=True), 1e-12) + .5 * s / np.maximum(np.linalg.norm(s, axis=1, keepdims=True), 1e-12)
    return out[back], d[back]


def whiskers(points, faces, normals, uv, nose, rng, many=44, long=.24):
    """A few long stiff hairs beside the nose, outwards and a little back: place, way, length."""
    a, b, c = (faces[:, k] for k in range(3))
    mid, n = (points[a] + points[b] + points[c]) / 3, (normals[a] + normals[b] + normals[c]) / 3
    area = np.linalg.norm(np.cross(points[b] - points[a], points[c] - points[a]), axis=1)
    head = points[np.linalg.norm(points - nose, axis=1) < .3].mean(0)
    ahead = (nose - head) / np.linalg.norm(nose - head)
    side = np.cross(ahead, (0, 0, 1.0))
    side /= np.linalg.norm(side)
    d, out = np.linalg.norm(mid - nose, axis=1), (mid - nose) @ side
    good = (d < .1) & (d > .03) & (np.abs(n @ side) > .45) & (np.abs(out) > .02) & (np.sign(out) == np.sign(n @ side))
    if good.sum() < 10:
        return None
    f = rng.choice(np.flatnonzero(good), many, p=area[good] / area[good].sum())
    way = np.sign(out[f])[:, None] * side + rng.normal(0, .22, (many, 3)) + ahead * rng.uniform(-.45, .15, (many, 1)) + np.array([0, 0, -.12])
    return mid[f], way / np.linalg.norm(way, axis=1, keepdims=True), long * rng.uniform(.35, 1, many), n[f] / np.linalg.norm(n[f], axis=1, keepdims=True), uv[faces[f]].mean(1)


def linear(c):
    return np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)


def turned(x, z):
    """The turn, x y z w, that brings the axes x and z there."""
    y = np.cross(z, x)
    R = np.stack([x, y, z], -1)
    from scipy.spatial.transform import Rotation
    return Rotation.from_matrix(R).as_quat()


def strands(out, bend=.55, steps=7, fine=5e-5):
    """The coat as the engine's body of strands takes it: points (n, k, 3) root first, radius (n, k), the colours of root and tip as sRGB, the way out of the skin."""
    from scipy.spatial.transform import Rotation
    t, turn = np.linspace(0, 1, steps), Rotation.from_quat(out["turn"]).as_matrix()
    line = turn[:, None, :, 0] * (bend * t ** 2)[None, :, None] + turn[:, None, :, 2] * (t * (1 - .18 * bend * t))[None, :, None]
    srgb = lambda c: np.where(c <= .0031308, 12.92 * c, 1.055 * np.maximum(c, 1e-9) ** (1 / 2.4) - .055)  # noqa: E731
    wide = np.where(out["size"] > .08, 6 * fine, fine)[:, None] * np.maximum(1 - t ** 3, .15)
    return dict(points=out["place"][:, None] + line * out["size"][:, None, None], radius=wide, color=srgb(out["root"]), tip_color=srgb(out["tip"]), ground=out["skin"])


def coat(folder, many=300000, long=LONG, short=SHORT, seed=1, tuft=.2, calm=.045, beard=False, leaf=False):
    from PIL import Image
    from scipy.spatial import cKDTree
    folder, rng = Path(folder), np.random.default_rng(seed)
    d = np.load(folder / "thing.npz")
    points, faces, normals, uv = (d[k] for k in ("points", "faces", "normals", "uv"))
    pic = lambda n, mode="RGB": np.asarray(Image.open(folder / n).convert(mode), np.float32) / 255  # noqa: E731
    texture = pic("texture.png")
    parts = json.loads((folder / "parts.json").read_text())
    bare = np.max([pic(f"part-{k}.png", "L") for k, w in enumerate(parts) if any(b in w for b in BARE) and (folder / f"part-{k}.png").exists()] or [np.zeros((4, 4), np.float32)], 0)
    front = next((np.asarray(p) for w, p in parts.items() if p and "nose" in w), points[points[:, 1].argmin()])
    # Under a coat the generator's own relief, tufts and flaps of clay, melts away where the body is thick; eyes, nose, ears and paws keep their form.
    _, first, back = np.unique(np.round(points * 1e5).astype(np.int64), axis=0, return_index=True, return_inverse=True)
    back = back.reshape(-1)
    whole = back[faces]
    whole = whole[(whole[:, 0] != whole[:, 1]) & (whole[:, 1] != whole[:, 2]) & (whole[:, 2] != whole[:, 0])]
    scale, one = np.ptp(points, axis=0).max(), points[first]
    # How thick the body is, told from a form without tufts, since between two of them it would be thin; at an ear it stays so.
    ball = melted(one, whole, np.ones(len(one)), .03 * scale)
    body = thickness(ball, ball, normals_of(ball, whole), .3 * scale) / scale
    if not leaf and many >= 20000:
        kept = np.clip(1.5 - 3 * onto.sampled(bare, *uv[first].T)[:, 0], 0, 1)
        for p in parts.values():
            if p:  # the parts named are few, and small: the eyes, the nose
                kept *= np.clip(np.linalg.norm(one - p, axis=1) / (.2 * scale) - .35, 0, 1)
        eyes = onto.sampled(pic("part-0.png", "L"), *uv[first].T)[:, 0] > .5 if (folder / "part-0.png").exists() else np.zeros(len(one), bool)
        if eyes.any():
            kept *= np.clip(cKDTree(one[eyes]).query(one, workers=4)[0] / (.05 * scale) - .3, 0, 1)
        melt = np.clip((body - .022) / .04, 0, 1) * kept
        # What is thin and small is a wisp of clay, no ear and no paw: it goes, wherever it stands but beside an eye or the nose.
        from scipy.sparse import coo_matrix
        from scipy.sparse.csgraph import connected_components
        thin, e = body < .022, np.concatenate([whole[:, [0, 1]], whole[:, [1, 2]]])
        e = e[thin[e].all(1)]
        which = connected_components(coo_matrix((np.ones(len(e)), e.T), (len(one), len(one))), directed=False)[1]
        most = np.full((which.max() + 1, 3), -np.inf)
        least = -most
        np.maximum.at(most, which, one), np.minimum.at(least, which, one)
        wisp = thin & ((most - least).max(1)[which] < .13 * scale)
        # A bear's ear is as thin and as short; it has more skin than any wisp: .011 to .023 of the length squared on three bears, a wisp .003 and less (from the comparison of mesh makers).
        size = np.linalg.norm(np.cross(one[whole[:, 1]] - one[whole[:, 0]], one[whole[:, 2]] - one[whole[:, 0]]), axis=1) / 2
        own, slim = np.bincount(whole.ravel(), np.repeat(size / 3, 3), len(one)) / scale ** 2, body < .034
        e = np.concatenate([whole[:, [0, 1]], whole[:, [1, 2]]])
        e = e[slim[e].all(1)]
        which = connected_components(coo_matrix((np.ones(len(e)), e.T), (len(one), len(one))), directed=False)[1]
        limb = slim & (np.bincount(which, own)[which] > .0105)
        melt, wisp = np.where(limb, 0, melt), wisp & ~limb
        one = melted(one, whole, np.where(wisp, kept, melt), calm * scale)
    points, n = one[back], normals_of(one, whole)[back]
    normals = np.where(np.linalg.norm(n, axis=1, keepdims=True) > .5, n, normals)
    a, b, c = (faces[:, k] for k in range(3))
    area = np.linalg.norm(np.cross(points[b] - points[a], points[c] - points[a]), axis=1)
    share = area * np.clip(1.5 - 3 * onto.sampled(bare, *uv[faces].mean(1).T)[:, 0], 0, 1)
    tries = 3 * many
    f = rng.choice(len(faces), tries, p=share / share.sum())
    u, v = rng.random(tries), rng.random(tries)
    u, v = np.where(u + v > 1, 1 - u, u), np.where(u + v > 1, 1 - v, v)
    w = np.stack([1 - u - v, u, v], 1)
    on = lambda x: np.einsum("ij,ijk->ik", w, x[faces[f]])  # noqa: E731
    away, far = outwards(points, faces, front)
    body = np.clip(on(body[back][:, None])[:, 0] / .15, 0, 1) ** .6
    size = (short + (long - short) * np.clip(on(far[:, None])[:, 0] / .5, 0, 1)) * np.clip(1.25 * body, .3, 1)
    keep = rng.choice(tries, many, replace=False, p=(1 / size) / (1 / size).sum())  # as thick as others where it is short: so there are more of them
    f, w, size = f[keep], w[keep], size[keep] * rng.uniform(.6, 1.25, many)
    place, n, at, away = on(points), on(normals), on(uv), on(away)
    n /= np.linalg.norm(n, axis=1, keepdims=True)
    away = flat(away, n)

    # The lines of all photographs that see a place, as one tensor without a sign.
    T = np.zeros((many, 3, 3))
    for p in json.loads((folder / "pictures.json").read_text()):
        *axes, half = p["camera"]
        cam = (*map(np.array, axes), half)
        luma = pic(p["file"], "L")
        angle, sure = ways(luma)
        high = len(luma)
        s = onto.seen(points, *cam)
        z = onto.depths(s[:, :2] * high, s[:, 2], faces, high)
        q = onto.seen(place, *cam)
        x, y = (np.clip((q[:, m] * high).astype(int), 0, high - 1) for m in (0, 1))
        eye = cam[0] - place
        face = ((eye / np.linalg.norm(eye, axis=1, keepdims=True)) * n).sum(1)
        much = np.where(q[:, 2] < z[y, x] + .006 * scale, np.clip((face - .15) / .85, 0, 1) ** 2, 0) * sure[y, x]
        line = flat(np.cos(angle[y, x])[:, None] * cam[1] - np.sin(angle[y, x])[:, None] * cam[2], n)
        T += (much[:, None] * line)[:, :, None] * line[:, None, :]
    tree = cKDTree(place)
    few = min(many, 40000)
    crowd = cKDTree(place[:few])
    nearest, beside = crowd.query(place, 4, workers=8)[1], crowd.query(place[:few], 12, workers=8)[1]

    def shared(x, times):  # as neighbours share it, over about a fiftieth of the height
        x = x.reshape(many, -1)
        x = np.stack([np.bincount(nearest[:, 0], c, few) for c in x.T], 1) / np.bincount(nearest[:, 0], minlength=few)[:, None]
        for _ in range(times):
            x = x[beside].mean(1)
        return x[nearest].mean(1)

    if not leaf:  # the photographs' locks each have a way of their own; the coat has the way that neighbours share
        T = .1 * T + .9 * shared(T, 4).reshape(T.shape)
    value, vector = np.linalg.eigh(T)
    line, known = vector[:, :, 2], (value[:, 2] - value[:, 1]) / np.maximum(value[:, 2] + value[:, 1], 1e-9) * np.clip(value[:, 2] / .1, 0, 1)
    line *= np.sign((line * away).sum(1, keepdims=True) + 1e-9)

    comb = flat(away * .6 + line * known[:, None] + .22 * rng.normal(size=(many, 3)), n)
    if leaf:  # feathers and scales lie close, one way
        comb, tuft = flat(away + 1.2 * line * known[:, None] + .1 * rng.normal(size=(many, 3)), n), 0
    lift = rng.uniform(.3, .75, (many, 1)) if not leaf else rng.uniform(.16, .30, (many, 1))
    way = n * lift + comb * (1 - .4 * lift)
    way /= np.linalg.norm(way, axis=1, keepdims=True)

    # Hair stands in tufts: the tips of neighbours lean together, those of one in sixty.
    lead = rng.choice(many, max(many // 60, 1), replace=False)
    _, mine = cKDTree(place[lead]).query(place)
    mine = lead[mine]
    tip = place + way * size[:, None]
    near = np.linalg.norm(place[mine] - place, axis=1) < size * .8
    pull = np.where(near, tuft * rng.uniform(.4, 1.3, many), 0)[:, None]
    tip = tip * (1 - pull) + (place[mine] + way[mine] * size[:, None]) * pull
    way = tip - place
    way /= np.linalg.norm(way, axis=1, keepdims=True)
    x = comb - n * .6
    x -= (x * way).sum(1, keepdims=True) * way
    x /= np.linalg.norm(x, axis=1, keepdims=True)

    # Each part of a strand wears the colour of the skin it lies over. Between the photographs' locks is shade, which is no colour of the coat: most of it goes.
    colour = onto.sampled(texture, *at.T)
    if not leaf:
        round_about = shared(colour, 3)
        light = np.maximum(colour - round_about, 0)
        round_about += .6 * shared(light, 3)
        off = colour - round_about
        colour = round_about + np.where(off.mean(1, keepdims=True) < 0, .4, .8) * off
    _, under = tree.query(place + way * size[:, None] * .45)
    _, over = tree.query(place + way * size[:, None] * .95)
    own = rng.uniform(.82, 1.14, (many, 1))
    root, end = linear((colour[under] * own).clip(0, 1)), linear((colour[over] * own * np.where(rng.random((many, 1)) < .25, 1.3, 1.03)).clip(0, 1))
    out = dict(place=place - .001 * n, turn=turned(x, way), size=size, root=root, tip=end, skin=n)
    if beard and (few := whiskers(points, faces, normals, uv, front, rng)):
        p, way, length, m, _ = few
        x = flat(np.array([0, 0, -1.0]) + 0 * way, way)
        grey = np.repeat(rng.choice([.55, .3, .04], len(p), p=[.6, .2, .2])[:, None], 3, 1)
        out = {k: np.concatenate([v, out[k]]) for k, v in dict(place=p, turn=turned(x, way), size=length, root=grey, tip=grey, skin=m).items()}  # first, so that they stay when there are fewer
    if leaf:  # each wears the piece of the skin's picture that it lies on: how the picture runs along it and across it
        T, B, U, V = points[b] - points[a], points[c] - points[a], uv[b] - uv[a], uv[c] - uv[a]
        m = np.cross(T, B)
        m /= np.maximum((m * m).sum(1, keepdims=True), 1e-20)
        r1, r2 = np.cross(B, m)[f], np.cross(m, T)[f]  # the shares of T and B in a way over the triangle
        runs = lambda d: (r1 * d).sum(1)[:, None] * U[f] + (r2 * d).sum(1)[:, None] * V[f]  # noqa: E731
        along, across = flat(way, n), np.cross(n, flat(way, n))
        along, across = runs(along) * size[:, None], runs(across) * size[:, None]
        tree, uv_of, whole_leaf = cKDTree(place), at, np.ones(many, bool)
        for u, v in ((.5, 0), (.95, 0), (.5, .4), (.5, -.4)):  # where the picture is torn under it, it wears the one colour of its root
            there = uv_of[tree.query(place + (flat(way, n) * u - np.cross(n, flat(way, n)) * v) * size[:, None], workers=4)[1]]
            off = np.linalg.norm(at + along * u - across * v - there, axis=1)
            whole_leaf &= off < .35 * np.linalg.norm(along, axis=1) + .004
        out |= dict(uv=at, along=along * whole_leaf[:, None], across=across * whole_leaf[:, None])
    if not leaf:
        np.savez(folder / "strands.npz", **{k: v.astype(np.float32) for k, v in strands(out).items()})
    out |= dict(points=points, normals=normals)
    np.savez(folder / "coat.npz", **{k: v.astype(np.float32) for k, v in out.items()})
    print(f"{folder.name}: {many} strands, {size.min():.4f} to {size.max():.4f} of its height, lines known for {(known > .3).mean() * 100:.0f}%")


if __name__ == "__main__":
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("folders", nargs="+"), a.add_argument("--many", type=int, default=300000), a.add_argument("--long", type=float, default=LONG), a.add_argument("--short", type=float, default=SHORT)
    a.add_argument("--whiskers", action="store_true"), a.add_argument("--leaf", action="store_true", help="feathers or scales in place of hairs")
    a = a.parse_args()
    for folder in a.folders:
        coat(folder, a.many, a.long, a.short, beard=a.whiskers, leaf=a.leaf)
