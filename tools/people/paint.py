"""The pictures of a generated mesh made right: its colours brought back to the picture it came from, one mesh's colours led into another's, bare
skin between locks of hair painted as hair."""
from __future__ import annotations

import numpy as np
from PIL import Image
from scipy.cluster.vq import kmeans2
from scipy.ndimage import distance_transform_edt, map_coordinates
from scipy.sparse.csgraph import connected_components
from scipy.spatial import cKDTree

from palladion.figures.draft import _pieces

import body as B
import seen as S
import wrap as W
from body import OURS
from people import Mesh


def rgb(lab):
    y = (lab[..., 0] + 16) / 116
    f = np.stack([y + lab[..., 1] / 500, y, y - lab[..., 2] / 200], -1)
    x = np.where(f > 6 / 29, np.maximum(f, 0) ** 3, (f - 4 / 29) * 3 * (6 / 29) ** 2) * (.9505, 1, 1.089)
    l = np.clip(x @ np.linalg.inv(np.array([[.4124, .3576, .1805], [.2126, .7152, .0722], [.0193, .1192, .9505]])).T, 0, 1)
    return np.where(l <= .0031308, 12.92 * l, 1.055 * l ** (1 / 2.4) - .055)


def moved(m, mine, theirs, much=(1, 1, 1)):
    """The colours of a mesh moved as these of it (Lab) go to those: stuff by stuff, and what is like them along with them. How far, and how many were so."""
    pick = np.random.default_rng(0).choice(len(mine), min(30000, len(mine)), replace=False)
    mids, _ = kmeans2(mine[pick], 24, minit="++", seed=1)
    of = cKDTree(mids).query(mine)[1]
    n = np.bincount(of, minlength=len(mids))
    keep = n > .002 * len(mine)
    off = np.array([np.median(theirs[of == i] - mine[of == i], 0) if keep[i] else np.zeros(3) for i in range(len(mids))]) * much
    mids, off, n = mids[keep], off[keep], n[keep]
    g = np.stack(np.meshgrid(*[np.linspace(0, 1, 33)] * 3, indexing="ij"), -1).reshape(-1, 3)
    lab = W._lab(g)
    q = np.exp(-((lab[:, None] - mids) ** 2).sum(2) / (2 * 11.0 ** 2)) * np.sqrt(n / n.max())
    lab = lab + (q[..., None] * off).sum(1) / (q.sum(1, keepdims=True) + 1e-4)
    table = rgb(lab).reshape(33, 33, 33, 3)
    tex = m.pictures[m.look["picture"]]
    flat, out = tex.reshape(-1, 3), np.empty((tex.shape[0] * tex.shape[1], 3), np.uint8)
    for i in range(0, len(flat), 2_000_000):
        c = flat[i:i + 2_000_000].T * (32 / 255.0)
        for k in range(3):
            out[i:i + 2_000_000, k] = np.clip(map_coordinates(table[..., k], c, order=1) * 255 + .5, 0, 255)
    m.pictures = {**m.pictures, m.look["picture"]: out.reshape(tex.shape)}
    return off, n


def as_in_picture(m, path, kind, log=print):
    """The colours of a generated mesh brought back to those of the picture that it was made from: a generator shifts them, a head and its body each
    their own way. What both show is matched by the landmarks of a face or a body; the colours are moved, not painted over, so what the picture
    doesn't show goes along."""
    im = np.asarray(Image.open(path).convert("RGB"))
    low, high = m.P.min(0), m.P.max(0)
    wide = max(high[0] - low[0], high[2] - low[2]) * 1.08
    v, lit = (S.View([m], (low + high) / 2, wide, size=900, light=x) for x in (0, .45))
    a, b = S.found(lit.picture, kind), S.found(im, kind)
    if a is None or b is None:
        log("the picture's colours aren't taken: nobody is found in it")
        return m
    A, w = np.c_[a[:, :2], np.ones(len(a))], np.ones(len(a))
    for _ in range(8):
        to = np.linalg.lstsq(A * w[:, None], b[:, :2] * w[:, None], rcond=None)[0]
        w = 1 / np.maximum(np.linalg.norm(A @ to - b[:, :2], axis=1), 2.0) ** .5
    on = np.nonzero(v.tri >= 0)[0]
    px = np.c_[on % v.size + .5, on // v.size + .5, np.ones(len(on))] @ to
    inside = (px[:, 0] > 2) & (px[:, 1] > 2) & (px[:, 0] < im.shape[1] - 3) & (px[:, 1] < im.shape[0] - 3)
    on, px = on[inside], px[inside]
    mine = W._lab(v.picture.reshape(-1, 3)[on] / 255.0)
    theirs = W._lab(im[px[:, 1].astype(int), px[:, 0].astype(int)] / 255.0)
    near = np.linalg.norm(mine - theirs, axis=1) < 48
    near &= (theirs[:, 0] > 20) | (theirs[:, 0] > .6 * mine[:, 0])  # what is nearly black in a picture (velvet) has lost its colour there, not in the mesh
    mine, theirs = mine[near], theirs[near]
    off, n = moved(m, mine, theirs, (.55, 1, 1))
    log(f"its colours were {np.average(np.linalg.norm(off, axis=1), weights=n):.0f} away from the picture's in the mean, {np.linalg.norm(off, axis=1).max():.0f} at most (black to white is 100)")
    return m


def _texels(m, on):
    """The pixels of a mesh's picture that these of its triangles lie on: which triangle of all, which pixel, the shares of its corners."""
    T, uv = S.triangles(m)
    h, w = m.pictures[m.look["picture"]].shape[:2]
    i = np.nonzero(on)[0]
    V = np.concatenate([uv[i] * (w, h), np.ones((len(i), 3, 1))], 2).reshape(-1, 3)
    t, at, sh = _pieces(V, np.arange(len(V)).reshape(-1, 3), w, h)
    return T, i[t], at, sh


def led_into(m, share, other, TO):
    """The picture of a mesh turned into another mesh's colours by so much of `share` at each point, so that a seam between them doesn't show."""
    T, _ = S.triangles(m)
    T, t, at, sh = _texels(m, share[T].max(1) > .02)
    im = m.pictures[m.look["picture"]].copy()
    h, w = im.shape[:2]
    X, k = (m.P[T[t]] * sh[..., None]).sum(1), (share[T[t]] * sh).sum(1)[:, None]
    _, uo = S.triangles(other)
    c = [W.nearest_of(other.P, TO, X[i:i + 200000]) for i in range(0, len(X), 200000)]
    tri, so = np.concatenate([x[0] for x in c]), np.concatenate([x[1] for x in c])
    theirs = S.looked_up(other.pictures[other.look["picture"]], (uo[tri] * so[..., None]).sum(1))
    flat = im.reshape(-1, 3)
    flat[at] = np.clip(flat[at] * (1 - k) + theirs * k + .5, 0, 255).astype(np.uint8)
    # Past the edges of what was painted too: a picture is looked up between its pixels.
    done, taken = np.zeros(h * w, bool), np.zeros(h * w, bool)
    done[at] = True
    taken[_texels(m, np.ones(len(T), bool))[2]] = True
    d, (i, j) = distance_transform_edt(~done.reshape(h, w), return_indices=True)
    pad = (d > 0) & (d < 4) & ~taken.reshape(h, w)
    im[pad] = im[i[pad], j[pad]]
    m.pictures = {**m.pictures, m.look["picture"]: im}


def hair(m, P, face, log=print):
    """What of a mesh is hair, 0 to 1 by point, if most of the scalp is hair, else None. Skin that shows between its locks is painted as the hair, and
    the black between them no darker than a shadow in hair is."""
    A, skin = OURS(B.base()[0]), np.unique(W.skin_faces())
    c, s = W.our_landmarks()
    L = (A[c] * s[..., None]).sum(1)
    ear, brow = L[[234, 454]].mean(0), L[10]
    names, _, _, D = B.rig_of(B.base()[0])
    top = np.zeros(len(A), bool)
    top[skin] = True
    top &= (D[:, names.index("head")] > .9) & ((A[:, 1] > ear[1] + .035) & (A[:, 2] > ear[2] - .035) | (A[:, 2] > brow[2] + .02))
    for q, i in B.parts_of_face(B.base()[0]).items():
        if q.startswith("ears"):
            top[np.unique(np.concatenate(cKDTree(A).query_ball_point(A[i], .012))).astype(int)] = False
    d, i = cKDTree(P[skin]).query(m.P)
    on = top[skin[i]] & (d < .5 * face.wide)
    bare = face.skin
    share = float((bare[on] > .5).mean()) if on.any() else 1.0
    lab = W._lab(face.colours)
    if share > .5:
        return None
    # A forehead is no gap between locks: what is bare as widely as it, and hangs together with it, stays skin; a parting or a thin place doesn't.
    open_ = bare > .5
    deep = np.zeros(len(m.P))
    if (~open_).any():
        deep = cKDTree(m.P[~open_]).query(m.P)[0]
    core = np.nonzero(open_ & (deep > .055 * face.wide))[0]
    A = S.joined(m)
    _, of = connected_components(A[core][:, core], directed=False)
    if len(core):
        brow_ = core[of == of[np.linalg.norm(m.P[core] - face.at[151], axis=1).argmin()]]
        bare = bare * np.clip(cKDTree(m.P[brow_]).query(m.P)[0] / (.02 * face.wide) - 3.4, 0, 1)
    mids, n = kmeans2(lab[on & (bare < .1)], 4, minit="++", seed=1)
    of = np.bincount(n)
    tone = mids[of.argmax()]
    like = np.clip(1.8 - np.linalg.norm((lab - tone) / (30, 14, 14), axis=1), 0, 1)
    if share > .004:
        paint(m, on * np.clip(bare * 2.5, 0, 1), rgb(tone) * .85)
    dark = np.clip((.62 * tone[0] - lab[:, 0]) / (.2 * tone[0]), 0, 1) * (np.hypot(lab[:, 1], lab[:, 2]) < 1.2 * np.hypot(*tone[1:]))
    near = np.linalg.norm(m.P - face.at[10], axis=1) < 1.4 * face.wide
    paint(m, dark * near * on, rgb(tone * (.62, 1, 1)), flat=True)
    log(f"hair of colour {(rgb(tone) * 255).round()}; {share * 100:.0f} % of the scalp was bare between its locks")
    return like


def paint(m, share, colour, flat=False):
    """The picture of a mesh towards one colour by `share` at each point; its light and dark stay, or not where `flat`."""
    T, _ = S.triangles(m)
    if share.max() < .02:
        return
    T, t, at, sh = _texels(m, share[T].max(1) > .02)
    im = m.pictures[m.look["picture"]].copy()
    k, px = (share[T[t]] * sh).sum(1)[:, None], im.reshape(-1, 3)
    light = 1.0 if flat else np.clip(px[at].mean(1, keepdims=True) / max(px[at].mean(), 1.0), .5, 1.6)
    px[at] = np.clip(px[at] * (1 - k) + np.asarray(colour) * 255 * light * k + .5, 0, 255).astype(np.uint8)
    m.pictures = {**m.pictures, m.look["picture"]: im}


def rough(m, value, size=1024, name="rough"):
    """How rough a mesh is, told at each point, as a picture beside its colours."""
    T, uv = S.triangles(m)
    V = np.concatenate([uv * size, np.ones((*uv.shape[:2], 1))], 2).reshape(-1, 3)
    t, at, sh = _pieces(V, np.arange(len(V)).reshape(-1, 3), size, size)
    k = np.bincount(at, minlength=size * size)
    out = np.bincount(at, (value[T[t]] * sh).sum(1), size * size) / np.maximum(k, 1)
    i, j = distance_transform_edt((k == 0).reshape(size, size), return_distances=False, return_indices=True)
    m.pictures = {**m.pictures, name: np.clip(out.reshape(size, size)[i, j] * 255 + .5, 1 if name == "rough" else 0, 255).astype(np.uint8)}


def told(m, name):
    """What a picture beside a mesh's colours says at each of its points, 0 to 1; None without one."""
    if name not in m.pictures:
        return None
    T, uv = S.triangles(m)
    X = S.looked_up(np.repeat(m.pictures[name][..., None], 3, 2), uv.reshape(-1, 2))[:, 0] / 255
    return np.bincount(T.ravel(), X, len(m.P)) / np.maximum(np.bincount(T.ravel(), minlength=len(m.P)), 1)


#: How rough the generator calls a stuff, and how rough it is drawn: it knows leather, silk and wool apart, but gives cotton the gloss of skin.
CLOTH = (0, .30, .44, .52, .70, 1), (.22, .30, .44, .66, .78, .96)


def stuffs(m, skin, hair, gloss=None):
    """Hair shines softly, skin a little more, cloth as the generator's `gloss` at each point has it: by how much of either each point is; and which of it is skin,
    for the light that goes into that."""
    h, s = np.clip(hair, 0, 1), np.clip(skin, 0, 1) * (1 - np.clip(hair, 0, 1))
    rough(m, .64 * h + .50 * s + (.74 if gloss is None else np.interp(gloss, *CLOTH)) * (1 - h - s))
    rough(m, s, name="flesh")  # where light goes into it, not cloth or hair


def skin_of_face(m, face):
    """The lips moister than the cheeks, brow and nose a little oily."""
    from headed import LIPS_IN, from_line

    L, wide = face.at, face.wide
    lips = np.exp(-(from_line(m.P, L[LIPS_IN + LIPS_IN[:1]]) / (.035 * wide)) ** 2)
    oily = sum(np.exp(-(np.linalg.norm(m.P - L[i], axis=1) / (r * wide)) ** 2) for i, r in ((4, .10), (9, .16), (152, .10)))
    rough(m, .53 - .06 * np.clip(oily, 0, 1) - .17 * lips)


def deepened(m, front, far, dark=.10, shadow=(74, 20, 18)):
    """What lies in the mouth darker the further back it lies: from `front` on, all of it `far` behind that."""
    im = m.pictures[m.look["picture"]]
    if im.shape[0] < 256:
        im = np.repeat(np.repeat(im, 256 // im.shape[0], 0), 256 // im.shape[1], 1)
    h, w = im.shape[:2]
    T, t, at, sh = _texels(Mesh(m.P, m.F, m.uv, {}, {}, m.look, {m.look["picture"]: im}), np.ones(len(S.triangles(m)[0]), bool))
    x = np.clip(((m.P[T[t]] * sh[..., None]).sum(1)[:, 1] - front) / far, 0, 1)
    shade = np.ones(h * w)
    shade[at] = 1 - (1 - dark) * x * x * (3 - 2 * x)
    d, (i, j) = distance_transform_edt(np.bincount(at, minlength=h * w).reshape(h, w) == 0, return_indices=True)
    k = shade.reshape(h, w)[i, j][..., None]
    m.pictures = {**m.pictures, m.look["picture"]: np.clip(im[..., :3] * k + (1 - k) * np.array(shadow, float), 0, 255).astype(np.uint8)}
