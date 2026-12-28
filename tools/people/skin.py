"""The skin of a finished figure from a sharp picture of its face: colours without light, and the relief that no mesh has.

    skin.py <figures/name> <face-anew/name-1> <figures/new-name>

`generate/face_anew.py` draws the face anew from near and takes it apart into colour and normals. Where its eyes, nose and mouth lie in that picture and in one of
our figure the same detector says; between them the picture is bent like a thin plate, so that a face drawn a little otherwise still lies right. What the
picture doesn't show (temples, ears, neck, chest, hands) takes the change of tone from what it shows next to it."""
import json
import shutil
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw
from scipy.interpolate import RBFInterpolator
from scipy.ndimage import distance_transform_edt, gaussian_filter
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import connected_components
from scipy.spatial import cKDTree

import paint
import relief
import seen as S
import wrap as W
from palladion.figures.draft import _pieces
from people import Mesh

LIPS = [61, 146, 91, 181, 84, 17, 314, 405, 321, 375, 291, 409, 270, 269, 267, 0, 37, 39, 40, 185]
SKIN = ("face", "head", "figure", "hand.L", "hand.R", "neck")
ease = lambda x: (x := np.clip(x, 0, 1)) * x * (3 - 2 * x)  # noqa: E731


def read(folder):
    f = Path(folder)
    z, L = np.load(f / f"{f.name}.skin.npz"), dict(np.load(f / f"{f.name}.look.npz"))
    out = {}
    for k in json.loads(str(z["meta"])):
        s, c = z[f"{k}/face_sizes"], z[f"{k}/corners"]
        a = np.r_[0, np.cumsum(s)[:-1]]
        F, uv = (np.stack([v[a + np.minimum(i, s - 1)] for i in range(4)], 1) for v in (c, z[f"{k}/uv"]))
        own = f"{k}/color" in L
        out[k] = Mesh(z[f"{k}/points"].astype(float), F, uv, {}, {}, dict(picture="c" if own else None, color=(.05, .03, .02)), {"c": L[f"{k}/color"]} if own else {})
    return out, L


def soft(im, sigma, on):
    """A picture without its fine part, only from where it is `on`."""
    w = np.maximum(gaussian_filter(on.astype(np.float32), sigma), 1e-4)[..., None]
    return np.stack([gaussian_filter(im[..., k].astype(np.float32) * on, sigma) for k in range(im.shape[2])], -1) / w


def linear(c):
    return np.where(c <= 10.31, c / 255 / 12.92, ((np.maximum(c, 0) / 255 + .055) / 1.055) ** 2.4)


def encoded(c):
    c = np.clip(c, 0, 1)
    return 255 * np.where(c <= .0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - .055)


def faced(folder, m):
    """The points of the face alone, and which triangles of its mesh are of the body, where both are one skin."""
    f = Path(folder)
    z = np.load(f / f"{f.name}.skin.npz")
    T = S.triangles(m)[0]
    part = z["face/part"] if "face/part" in z.files else np.zeros(len(T), int)
    return m.P[np.unique(T[part == 0])], part == 1


def about(X, v, wide, much=None):
    """The mean of numbers `v` of places `X` over what lies about each, some `wide` across; each counts as `much`."""
    much = np.ones(len(X)) if much is None else much + 1e-6
    cell, v = wide / 2, v.reshape(len(X), -1) * much[:, None]
    _, back, many = np.unique(np.floor(X / cell).astype(int), axis=0, return_inverse=True, return_counts=True)
    back = back.reshape(-1)
    x, y = (np.stack([np.bincount(back, a[:, j]) for j in range(a.shape[1])], 1) for a in (X, v))
    m = np.bincount(back, much)
    d, i = cKDTree(x / many[:, None]).query(X, min(24, len(x)), workers=8)
    g = np.exp(-(d / wide) ** 2)
    return np.squeeze(np.einsum("nk,nkj->nj", g, y[i]) / (g * m[i]).sum(1)[:, None])


def unstained(c, X, flesh, tall):
    """Colours of cloth without what a generator lets run into them from the skin. Told by hue alone, so that a fold's shade is none: what lies between the
    hue that most of the cloth about it has and that of `flesh`. A button, a buckle or a stripe is another hue wholly and stays."""
    lin = linear(c) + 1e-4
    hue = lambda q: np.stack([np.log(q[..., 0] / q[..., 1]), np.log(q[..., 2] / q[..., 1])], -1)  # noqa: E731
    q, to = hue(lin), hue(flesh + 1e-4)
    _, back, many = np.unique(np.floor(X / (.010 * tall)).astype(int), axis=0, return_inverse=True, return_counts=True)
    back = back.reshape(-1)
    mean = lambda x: np.bincount(back, x) / many  # noqa: E731
    x, u, light = np.stack([mean(X[:, r]) for r in range(3)], 1), np.stack([mean(q[:, r]) for r in range(2)], 1), mean(lin.mean(1))
    d, i = cKDTree(x).query(x, min(260, len(x)))
    ok = (d < .11 * tall) & (light[i] > .012)
    # The hue that most have there: the cell about which the others lie closest, tried from a few.
    some = i[:, np.linspace(0, i.shape[1] - 1, 13).astype(int)]
    near = np.linalg.norm(u[i][:, None] - u[some][:, :, None], axis=3) < .12
    votes = (near & ok[:, None]).sum(2)
    best = votes.argmax(1)
    at = np.arange(len(x))
    inn = near[at, best] & ok
    usual = np.einsum("nk,nkj->nj", inn, u[i]) / np.maximum(inn.sum(1), 1)[:, None]
    most = inn.sum(1) / np.maximum(ok.sum(1), 1)
    usual, most, bright = usual[back], most[back], (np.einsum("nk,nk->n", inn, light[i]) / np.maximum(inn.sum(1), 1))[back]
    way = to - usual
    far = np.maximum((way ** 2).sum(1), 1e-6)
    t = ((q - usual) * way).sum(1) / far
    off = np.linalg.norm(q - usual - t[:, None] * way, axis=1) / np.sqrt(far)
    k = ease((t - .06) / .08) * ease((.85 - t) / .15) * ease((.6 - off) / .25) * ease((most - .45) / .15) * ease((np.sqrt(far) - .12) / .08) * (light[back] > .012)
    new = q - (t * k)[:, None] * way
    y = lin @ np.array([.2126, .7152, .0722])
    dark = np.minimum(lin.mean(1) / np.maximum(bright, 1e-4), 1)  # what was mostly skin's is as light as the cloth about it too, or a brown fleck stays as a dark one
    y = y * (1 + ease((t * k - .12) / .3) * (1 / np.maximum(dark, .25) - 1))
    out = np.stack([np.exp(new[:, 0]), np.ones(len(new)), np.exp(new[:, 1])], 1)
    return encoded(np.where(k[:, None] > 0, out * (y / (out @ np.array([.2126, .7152, .0722])))[:, None], lin))


def bent(a, b, size):
    """The place in one picture for each pixel of another, from landmarks `a` there and `b` here: a thin plate that lets go of the points that are off."""
    keep = np.arange(468)
    for _ in range(2):
        f = RBFInterpolator(a[keep, :2], b[keep, :2], smoothing=2000.0, kernel="thin_plate_spline")
        off = np.linalg.norm(f(a[keep, :2]) - b[keep, :2], axis=1)
        keep = keep[off < max(3 * np.median(off), 2)]
    n = size // 8 + 1
    g = np.stack(np.meshgrid(np.arange(n), np.arange(n)), -1).reshape(-1, 2) * 8.0
    G = f(g).reshape(n, n, 2)
    G = np.concatenate([G, G[..., :1]], -1)
    return lambda xy: S.looked_up(G, (np.clip(xy, 0, size - 1) / 8 + .5) / n)[..., :2], float(np.median(off))


def main():
    old, anew, new = Path(sys.argv[1]), sys.argv[2], Path(sys.argv[3])
    meshes, L = read(old)
    F, shown_ = meshes["face"], [m for k, m in meshes.items() if not k.startswith("cornea")]
    front, body = faced(old, F)
    lo, hi = front.min(0), front.max(0)
    low, high = min(m.P[:, 2].min() for m in shown_), max(m.P[:, 2].max() for m in shown_)
    tall, wide_, size, mid = high - low, hi[0] - lo[0], 1900, (lo + hi) / 2
    v = S.View(shown_, mid, 1.7 * max(hi[0] - lo[0], hi[2] - lo[2]), size=size)
    pic = {k: np.asarray(Image.open(f"{anew}{k}.png").convert("RGB")).astype(np.float32) for k in ("", "-albedo", "-normal")}
    a, b = S.found(v.picture, "face"), S.found(pic[""].astype(np.uint8), "face")
    to, off = bent(a, b, size)
    print(f"the picture's face is bent onto ours, {off:.1f} of {np.ptp(b[W.OVAL, 1]):.0f} pixels off after it", flush=True)
    h, w = pic[""].shape[:2]
    look = lambda im, xy: S.looked_up(im if im.ndim == 3 else np.repeat(im[..., None], 3, 2), np.stack([xy[..., 0] / w, xy[..., 1] / h], -1))  # noqa: E731
    one = lambda im, xy: look(im, xy)[:, 0]  # noqa: E731

    # What each place is, of the picture and of the figure: a colour stops where a thing does.
    of_pic = S.parts(pic[""].astype(np.uint8))
    near = [((0, mid[1], mid[2] + .04 * wide_), 2.5 * wide_, t, 3) for t in (0, 45, -45, 90, -90, 135, -135, 180)]
    of_all = S.Parted(shown_, near + [((0, 0, (low + high) / 2), 1.08 * tall, t, 1) for t in (0, 50, -50, 130, -130, 180)])

    # What of the picture is skin: in and a little round the face's outline, of a colour like the cheeks'; not the eyes, not hair, not painted lashes.
    def drawn(ids, grow=1.0):
        m, p = Image.new("L", (w, h)), b[ids, :2]
        ImageDraw.Draw(m).polygon([tuple(map(float, q)) for q in p.mean(0) + (p - p.mean(0)) * grow], fill=255)
        return np.asarray(m) > 0
    grey, wide = np.array([.2126, .7152, .0722]), np.ptp(b[W.OVAL, 0])
    inside = drawn(W.OVAL)
    lab = W._lab(pic["-albedo"].reshape(-1, 3) / 255).reshape(h, w, 3)
    core = distance_transform_edt(inside) > .16 * wide
    cheek = np.median(lab[core], 0)
    off = np.linalg.norm((lab - cheek) / (20, 24, 18), axis=-1)
    eyes = np.minimum(*(distance_transform_edt(~drawn(W.LIDS[s])) for s in "LR"))
    brows = np.arange(h)[:, None] < b[[66, 296], 1].mean() - .05 * wide
    of_eyes = eyes < .02 * wide
    of_eyes |= (off > 1.0) & (eyes < .22 * wide) & (np.arange(h)[:, None] > b[[159, 386], 1].mean() - .07 * wide)  # lashes and shadow painted round them
    soft_ = lambda bad: ease(distance_transform_edt(distance_transform_edt(~bad) >= .008 * wide) / (.03 * wide))  # noqa: E731
    share = soft_(of_eyes | ~drawn(W.OVAL, 1.22) | (off > 1.5) & (brows | ~inside) | (of_pic[..., 2] < .5) & (brows | ~inside))
    keep = share > 0

    # Its tone is that of the picture where most light falls: what is taken out as light differs from picture to picture. Hair, whose own colour is told
    # well, gets no more than its brightness from that, and lips keep the hue that the picture has: brown skin made rosier would make them pink.
    on = core & keep
    full, bare = linear(pic[""]), linear(pic["-albedo"])
    lit = np.clip(np.percentile(full[on] @ grey, 55) / max(np.median(bare[on] @ grey), 1e-4), .5, 1.8)
    hue = (np.median(full[on], 0) / np.median(full[on] @ grey)) / (np.median(bare[on], 0) / np.median(bare[on] @ grey))
    tone = lit * np.clip(hue, .3, 3) ** .6  # a lamp of one colour from one side: not all of it is the skin's
    lips = gaussian_filter(drawn(LIPS, 1.06).astype(np.float32), .012 * wide)[..., None]
    flesh_ = np.where(off < 1.2, 1, 1 - ease((off - 1.2) / .6))
    flesh_ = gaussian_filter((flesh_ * (of_pic[..., 2] > .5)).astype(np.float32), .004 * wide)[..., None]
    # What shines on them is no colour of theirs, and beside each other they have nearly one: a lamp's glint left in would be painted there for good.
    on_ = lips[..., 0] > .6
    y = full @ grey
    y = np.minimum(y, np.percentile(y[on_], 70))[..., None] ** .8 * np.median(y[on_]) ** .2
    own = full / np.maximum(full @ grey, 1e-4)[..., None]
    own = own * .45 + np.median(own[on_], 0) * .55
    of_lips = y * own * np.clip(lit * np.median(bare[on_] @ grey) / max(np.median(y[on_]), 1e-4), .4, 2.5)
    raw = bare * (tone * flesh_ + lit * (1 - flesh_)) * (1 - lips) + of_lips * lips
    raw = encoded(raw).astype(np.float32)
    print(f"tone {np.round(tone, 2)}", flush=True)
    # Where it says nothing, what it says round that.
    albedo, k = raw * share[..., None], share[..., None].astype(np.float32)
    for sigma in (.02, .05, .12, .3):
        w_ = gaussian_filter(share.astype(np.float32), sigma * wide)[..., None]
        take = (1 - k) * ease(w_ / .15)
        albedo, k = albedo + soft(raw, sigma * wide, share) * take, k + take
    albedo = albedo + np.median(raw[on], 0) * (1 - k)

    def texels(m, h, w):
        T, uv = S.triangles(m)
        V = np.concatenate([uv % 1.0001 * (w, h), np.ones((*uv.shape[:2], 1))], 2).reshape(-1, 3)
        t, at, sh = _pieces(V, np.arange(len(V)).reshape(-1, 3), w, h)
        one = np.unique(at, return_index=True)[1]
        t, at, sh = t[one], at[one], sh[one]
        n = relief.unit((S.normals(m.P, T)[T[t]] * sh[..., None]).sum(1))
        return T, uv, t, at, sh, (m.P[T[t]] * sh[..., None]).sum(1), n

    def seen_of(X, n):
        """Where the picture shows these places, and how well."""
        px = v.pixels(X)
        grid = np.clip(px[:, :2].astype(int), 0, size - 1)
        ok = px[:, 2] < v.depth[grid[:, 1] * size + grid[:, 0]] + .004
        inside_ = ease(np.minimum(px[:, :2], size - px[:, :2]).min(1) / (.05 * size))  # where the view ends there is no line
        return to(px[:, :2]), np.where(ok, ease((-n[:, 1] - .15) / .35), 0) * inside_

    # The relief finer than what the mesh has: the picture's normals against a soft copy of themselves turn ours. Its axes are found by comparing.
    N0 = pic["-normal"] / 127.5 - 1
    N0 /= np.maximum(np.linalg.norm(N0, axis=-1, keepdims=True), 1e-6)
    fine, turn = N0 - soft(N0, .022 * wide, np.ones((h, w), np.float32)), None

    def finer(name, T, uv, t, at, sh, X, q, k):
        nonlocal turn
        m = meshes[name]
        n, along, over = relief._frame(m.P, T, uv, t, sh, S.normals(m.P, T))
        lean = S.looked_up(L[f"{name}/normal"], (uv[t] * sh[..., None]).sum(1)) / 127.5 - 1
        n0 = relief.unit(along * lean[:, :1] + over * lean[:, 1:2] + n * lean[:, 2:])
        if turn is None:
            sure = k > .9
            got = relief.unit(look(N0, q[sure]))
            U, _, Vt = np.linalg.svd(got.T @ n0[sure])
            turn = U @ Vt
            print(f"the picture's normals lie {np.median(np.degrees(np.arccos(np.clip(((got @ turn) * n0[sure]).sum(1), -1, 1)))):.0f} degrees off ours", flush=True)
        # Its fine part takes the place of ours, which has the generator's dents.
        n1 = relief.unit(n0 + (about(X, n0, .03 * wide_) - n0 + look(fine, q) @ turn) * k[:, None])
        write(f"{name}/normal", at, relief.unit(np.stack([(n1 * along).sum(1), (n1 * over).sum(1), np.maximum((n1 * n).sum(1), .12)], 1)) * 127.5 + 127.5)

    def write(name, at, c):
        s, z = L[name].shape[:2]
        im, on = np.zeros((s * z, 3), np.uint8), np.zeros(s * z, bool)
        im[at], on[at] = np.clip(c + .5, 0, 255).astype(np.uint8), True
        L[name] = relief.filled(im.reshape(s, z, 3), on.reshape(s, z))

    if np.shape(L.get("face/normal", ()))[:2] != L["face/color"].shape[:2]:
        L["face/normal"] = np.tile(np.array([128, 128, 255], np.uint8), (*L["face/color"].shape[:2], 1))
    T, uv, t, at, sh, X, n = texels(F, *L["face/color"].shape[:2])
    q, seen = seen_of(X, n)
    k = seen * one(share, q)
    finer("face", T, uv, t, at, sh, X, q, k)

    # Colours: on the face the picture's. Elsewhere skin takes the tone of the face and keeps its own fine part, without the shadows painted into it.
    mine, theirs = L["face/color"][..., :3].reshape(-1, 3)[at].astype(float), look(albedo, q)
    plain = (k > .9) & (one((off < .9) * 1.0, q) > .9)  # neither beard nor brow nor rouge, which are darker and redder than the rest
    red = W._lab(theirs[plain] / 255)[:, 1]
    plain[np.nonzero(plain)[0][red > np.percentile(red, 60)]] = False
    flesh, target, beside = np.median(W._lab(mine[plain] / 255), 0), np.median(linear(theirs[plain]), 0), None
    like = lambda lab: np.linalg.norm((lab - flesh) / (45, 16, 16), axis=1)  # noqa: E731

    # Copper hair behind an ear and a white beard are called skin at times; what is more like this one's hair than like the skin isn't.
    H = texels(meshes["head"], *L["head/color"].shape[:2])
    some = np.random.default_rng(1).choice(len(H[3]), min(60000, len(H[3])), replace=False)
    lab_ = W._lab(L["head/color"][..., :3].reshape(-1, 3)[H[3][some]] / 255)
    hair = of_all(H[5][some], H[6][some])[:, 1] > .7
    hairs = np.median(lab_[hair], 0) if hair.mean() > .03 else None
    no_hair = lambda lab: 1.0 if hairs is None else ease(.5 + (np.linalg.norm((lab - hairs) / (38, 13, 16), axis=1) - np.linalg.norm((lab - flesh) / (38, 13, 16), axis=1)) / .4)  # noqa: E731

    def toned(c, X, much, least=.5):
        """Colours of skin with the tone that skin there has: next to the face that of the face's nearest skin, further off its middle one."""
        lin = linear(c)
        # How bright it is against what lies about it, by points of a coarse net.
        cell = .012 * tall
        _, first, back = np.unique(np.floor(X / cell).astype(int), axis=0, return_index=True, return_inverse=True)
        back = back.reshape(-1)
        y, m = np.bincount(back, (lin @ grey) * much), np.bincount(back, much)
        x = np.stack([np.bincount(back, X[:, j]) for j in range(3)], 1) / np.bincount(back)[:, None]
        d, i = cKDTree(x).query(X, min(16, len(x)), workers=8)
        g = np.exp(-(d / cell) ** 2)
        rel = np.clip((lin @ grey) * (m[i] * g).sum(1) / np.maximum((y[i] * g).sum(1), 1e-7), least, 1.7) ** .7
        aim = target[None]
        if beside is not None:
            d, i = beside[0].query(X, workers=8)
            z = ease(1 - d / (.45 * wide_))[:, None]
            aim = target * (1 - z) + beside[1][i] * z
        return encoded(lin * (1 - much[:, None]) + aim * rel[:, None] * much[:, None])

    # A lower lid without the crumbs of painted lashes; the upper one keeps its line.
    px = v.pixels(X)
    lid = np.minimum(*(np.linalg.norm(px[:, :2] - a[i, :2].mean(0), axis=1) for i in (W.LIDS["L"], W.LIDS["R"]))) / (wide_ * v.k)
    line = np.mean([a[W.LIDS[s], 1].mean() for s in "LR"])
    lower = ease((.17 - lid) / .04) * ease((px[:, 1] - line) / (.02 * wide_ * v.k))
    is_, lab_ = of_all(X, n), W._lab(mine / 255)
    skin = ease((is_[:, 2] - .5) / .3) * ease((lab_[:, 0] / flesh[0] - .6) / .2) * (lab_[:, 1] > .3 * flesh[1]) * no_hair(lab_)  # in a blue shadow too, but no brow, no beard
    c = toned(mine, X, np.maximum(np.maximum(1 - ease((like(lab_) - .7) / .5), skin), lower), .75)
    c = c * (1 - seen[:, None]) + theirs * seen[:, None]
    rest = body[t]
    write("face/color", at, c)
    of, first = np.unique(T[~body], return_index=True)
    c0, x = c, F.P[of]
    c = linear(S.looked_up(L["face/color"][..., :3], uv[~body].reshape(-1, 2)))[first]
    ok = np.linalg.norm((W._lab(encoded(c) / 255) - np.median(W._lab(theirs[plain] / 255), 0)) / (24, 9, 12), axis=1) < 1
    d, i = cKDTree(x[ok]).query(x[ok], 60)
    g = np.exp(-(d / (.05 * wide_)) ** 2)[..., None]
    beside = cKDTree(x[ok]), (c[ok][i] * g).sum(1) / g.sum(1)
    if rest.any():  # all of this is skin, but for the scalp, which is dark under dark hair
        lab_, scalp = W._lab(mine[rest] / 255), (X[rest, 2] > lo[2]) & (is_[rest, 1] > .3)
        c0[rest] = toned(mine[rest], X[rest], np.where(scalp, (lab_[:, 0] > .75 * flesh[0]) * no_hair(lab_), 1.0), .7)
        d = cKDTree(front[::3]).query(X[rest], workers=8)[0]  # next to the face the picture lies on it as on the face itself, or a line shows
        by = np.zeros(len(X))
        by[rest] = np.maximum(k[rest], seen[rest] * ease(1 - d / (.16 * wide_)))
        by = by[:, None]
        c0 = np.where(rest[:, None], c0 * (1 - by) + theirs * by, c0)
        write("face/color", at, c0)
    # A mouth is red inside and dark further back, whatever lamp stands before it.
    teeth = np.concatenate([m.P for k_, m in meshes.items() if k_.startswith(("teeth", "tongue"))] or [np.zeros((0, 3))])
    if len(teeth):
        i, G = np.unique(T[~body], return_inverse=True)
        balls = [(m.P, S.triangles(m)[0]) for k_, m in meshes.items() if k_.startswith("eye.")]
        inner = np.zeros(len(F.P))
        G, ok = G.reshape(-1, 3), ~S.outside(F.P[i], G.reshape(-1, 3), balls)
        G = G[ok[G].all(1)]
        of = connected_components(coo_matrix((np.ones(2 * len(G)), (G[:, [0, 1]].ravel(), G[:, [1, 2]].ravel())), (len(i),) * 2), directed=False)[1]
        inner[i] = ok & (of == np.bincount(of[ok & (cKDTree(teeth).query(F.P[i])[0] < .06 * wide_)]).argmax())
        # Behind the lips it begins, where a look between them still falls on it.
        px, close_ = v.pixels(X), cKDTree(teeth).query(X, workers=8)[0] < .08 * wide_
        grid = np.clip(px[:, :2].astype(int), 0, size - 1)
        behind = ease((px[:, 2] - v.depth[grid[:, 1] * size + grid[:, 0]] - .0012) / .0015) * close_ * (px[:, 1] > a[[2, 0], 1].mean())  # and below the nostrils
        inner = np.maximum((inner[T[t]] * sh).sum(1), behind)[:, None]
        x = ease((X[:, 1] - teeth[:, 1].min()) / (.25 * wide_))[:, None]
        write("face/color", at, c0 * (1 - inner) + inner * ((.2 * c0 + .8 * np.array([158, 74, 70])) * (1 - x) + np.array([92, 28, 27]) * x))

    for name in SKIN[1:]:
        if (was := L.get(f"{name}/color")) is None:
            continue
        s, z = was.shape[:2]
        if s < 64:
            L[f"{name}/color"] = np.tile(np.clip(encoded(target) + .5, 0, 255).astype(np.uint8), (s, z, 1))
            continue
        T, uv, t, at, sh, X, n = texels(meshes[name], s, z)
        c = was[..., :3].reshape(-1, 3)[at].astype(float)
        lab_ = W._lab(c / 255)
        if name not in ("head", "figure"):  # our own hands, bare or gloved
            write(f"{name}/color", at, toned(c, X, 1 - ease((like(lab_) - .7) / .5)))
            continue
        is_ = of_all(X, n)
        skin = ease((is_[:, 2] - .35) / .3)
        far = np.linalg.norm((lab_ - flesh) / ((45, 16, 20) if name == "head" else (45, 12, 15)), axis=1)  # red cloth and copper hair next to skin
        lock = no_hair(lab_) * np.ones(len(X))
        if name == "figure":  # in the middle of an arm all is skin, the darkest shade too, unless it is of a stronger colour than a shade can have
            as_lit = lab_ * np.c_[np.ones(len(X)), np.tile((flesh[0] + 16) / (lab_[:, :1] + 16), 2)]
            far = np.minimum(far, np.linalg.norm((as_lit - flesh) / (60, 22, 26), axis=1) + 1 - ease((about(X, skin, .014 * tall) - .75) / .15))
            far += 2 * ease((.4 - np.maximum(as_lit, lab_)[:, 1:] @ flesh[1:] / (flesh[1:] @ flesh[1:])) / .2)  # grey is no skin
        elif hairs is not None:  # and what glows pink in a white beard isn't
            lock *= ease((about(X, lock, .014 * tall, skin) - .35) / .3)
        much = skin * ease(((1.5 if name == "head" else 1.3) - far) / .4) * ease((.5 - is_[:, 1]) / .3) * lock
        if name == "head":  # along the hair the word of the parts is coarse: there the colour says it
            much = np.maximum(much, ease((.9 - far) / .3) * lock * (is_[:, 3:].sum(1) < .3) * ease((is_[:, 2] - .05) / .1))
        # A chip of skin on a helmet's rim isn't any, and a fleck of something else in the middle of a cheek is.
        amid = about(X, much, .005 * tall)
        much = np.maximum(much * ease((amid - .3) / .2), ease((amid - .75) / .15) * (is_[:, 3:].sum(1) < .3) * (is_[:, 1] < .3))
        if name == "head" and hairs is not None:  # between locks nothing glows red
            amid = ease((about(X, is_[:, 1], .014 * tall) - .55) / .25) * (1 - np.clip(much / .5, 0, 1)) * (is_[:, 3:].sum(1) < .3)
            amid = amid * ease((np.hypot(*(lab_[:, 1:] - hairs[1:]).T) - 9) / 8)
            as_hair = np.c_[np.minimum(lab_[:, 0], hairs[0] + 8), np.tile(hairs[1:], (len(X), 1))]
            c = c * (1 - amid[:, None]) + 255 * paint.rgb(as_hair) * amid[:, None]
        # A shade of skin painted on cloth goes: a share of skin's hue where all about it has one other hue.
        cloth = np.nonzero((is_[:, 3:].sum(1) > .5) & (skin < .15) & (much < .1))[0]
        if len(cloth) > 1000:
            c[cloth] = unstained(c[cloth], X[cloth], target, tall)
        c = toned(c, X, much)
        if name == "head":
            q, seen = seen_of(X, n)
            # Hair takes the change of colour that it shows where the picture shows it too; near the face the picture itself lies on it.
            hair = is_[:, 1] > .6
            by = (seen > .8) & hair & (one(of_pic[..., 1], q) > .8)
            if by.sum() > 400:
                go = np.clip(np.median(W._lab(look(raw, q[by]) / 255) - lab_[by], 0), (-22, -10, -12), (22, 10, 12))
                alike = 1 - ease((np.linalg.norm((lab_ - np.median(lab_[hair], 0)) / (30, 11, 11), axis=1) - .9) / .6)
                k = ((1 - skin) * alike * (is_[:, 3] < .5))[:, None]
                c = c * (1 - k) + 255 * paint.rgb(W._lab(c / 255) + go) * k
                print(f"hair goes by {np.round(go)}", flush=True)
            # Skin goes on as on the face, so that no line shows where that ends. Hair keeps its own tone and takes the picture's fine part, where both
            # are hair; on what is worn the picture stops.
            round_ = ease(distance_transform_edt(drawn(W.OVAL, 1.3)) / (.05 * wide)) * (eyes > .1 * wide)
            by_skin = seen * one(share, q) * one(round_, q) * ease((much - .3) / .4)
            c = c * (1 - by_skin[:, None]) + look(albedo, q) * by_skin[:, None]
            locks = of_pic[..., 1] > .5
            fine_ = (raw - soft(raw, .03 * wide, locks)) * np.minimum(distance_transform_edt(locks) / (.03 * wide), 1)[..., None]
            by_hair = seen * one(round_, q) * ease((is_[:, 1] - .5) / .3) * (1 - by_skin) * ease((.5 - is_[:, 3]) / .3)
            own = about(X, c, .012 * tall, by_hair)
            c = c + (own + look(fine_, q) - c) * by_hair[:, None] * ease((one(locks * 1.0, q) - .5) / .4)[:, None]
            k = np.maximum(by_skin, by_hair * one(locks * 1.0, q))
            finer("head", T, uv, t, at, sh, X, q, k)
        write(f"{name}/color", at, c)
    if new != old:
        shutil.rmtree(new, ignore_errors=True)
        shutil.copytree(old, new)
        for f in new.iterdir():
            f.rename(new / f.name.replace(old.name, new.name))
    np.savez_compressed(new / f"{new.name}.look.npz", **L)
    print("written", new, flush=True)


if __name__ == "__main__":
    main()
