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
from scipy import ndimage as ndi
from scipy.ndimage import distance_transform_edt, gaussian_filter
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import connected_components
from scipy.spatial import cKDTree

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
        if "parts" in (told := json.loads(str(z["meta"]))[k]) and f"{k}/part" in z:
            if k == "head":
                out[k].hair = z[f"{k}/part"] == told["parts"].index("hair")
            out[k].bare = z[f"{k}/part"] == told["parts"].index("skin") if "skin" in told["parts"] else np.zeros(len(F), bool)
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
    F = meshes["face"]
    lo, hi = F.P.min(0), F.P.max(0)
    size, mid = 1400, (lo + hi) / 2
    v = S.View([m for k, m in meshes.items() if not k.startswith("cornea")], mid, 1.25 * max(np.ptp(F.P[:, 0]), np.ptp(F.P[:, 2])), size=size)
    pic = {k: np.asarray(Image.open(f"{anew}{k}.png").convert("RGB")).astype(np.float32) for k in ("", "-albedo", "-normal")}
    a, b = S.found(v.picture, "face"), S.found(pic[""].astype(np.uint8), "face")
    to, off = bent(a, b, size)
    print(f"the picture's face is bent onto ours, {off:.1f} of {np.ptp(b[W.OVAL, 1]):.0f} pixels off after it", flush=True)
    h, w = pic[""].shape[:2]
    look = lambda im, xy: S.looked_up(im, np.stack([xy[..., 0] / w, xy[..., 1] / h], -1))  # noqa: E731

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
    bad = eyes < .02 * wide
    bad |= (off > 1.0) & (eyes < .22 * wide) & (np.arange(h)[:, None] > b[[159, 386], 1].mean() - .07 * wide)  # lashes and shadow painted round them
    bad |= ~drawn(W.OVAL, 1.22) | (off > 1.5) & (brows | ~inside)
    bad = distance_transform_edt(~bad) < .008 * wide
    share = ease(distance_transform_edt(~bad) / (.03 * wide))
    keep = share > 0

    # Its tone is that of the picture where most light falls: what is taken out as light differs from picture to picture.
    on = core & keep
    was, bare = linear(pic[""][on]), linear(pic["-albedo"][on])
    lit = np.clip(np.percentile(was @ grey, 55) / max(np.median(bare @ grey), 1e-4), .5, 1.8)
    hue = (np.median(was, 0) / np.median(was @ grey)) / (np.median(bare, 0) / np.median(bare @ grey))
    tone = lit * np.clip(hue, .3, 3) ** .6  # a lamp of one colour from one side: not all of it is the skin's
    # Lips keep the hue that the picture has: brown skin made rosier would make them pink.
    lips, full, bare = gaussian_filter(drawn(LIPS, 1.06).astype(np.float32), .012 * wide)[..., None], linear(pic[""]), linear(pic["-albedo"])
    albedo = encoded(bare * tone * (1 - lips) + full * np.clip(lit * (bare @ grey) / np.maximum(full @ grey, 1e-3), .4, 2.5)[..., None] * lips).astype(np.float32)
    print(f"tone {np.round(tone, 2)}", flush=True)
    # Where it says nothing, what it says round that.
    full, k = albedo * share[..., None], share[..., None].astype(np.float32)
    for sigma in (.02, .05, .12, .3):
        w_ = gaussian_filter(share.astype(np.float32), sigma * wide)[..., None]
        more = soft(albedo, sigma * wide, share)
        take = (1 - k) * ease(w_ / .15)
        full, k = full + more * take, k + take
    albedo = full + np.median(albedo[on], 0) * (1 - k)

    def texels(m, h, w):
        T, uv = S.triangles(m)
        V = np.concatenate([uv % 1.0001 * (w, h), np.ones((*uv.shape[:2], 1))], 2).reshape(-1, 3)
        t, at, sh = _pieces(V, np.arange(len(V)).reshape(-1, 3), w, h)
        one = np.unique(at, return_index=True)[1]
        t, at, sh = t[one], at[one], sh[one]
        return T, uv, t, at, sh, (m.P[T[t]] * sh[..., None]).sum(1)

    # The relief finer than what the mesh has: the picture's normals against a soft copy of themselves turn ours. Its axes are found by comparing.
    N0 = pic["-normal"] / 127.5 - 1
    N0 /= np.maximum(np.linalg.norm(N0, axis=-1, keepdims=True), 1e-6)
    side = len(L["face/color"])
    T, uv, t, at, sh, X = texels(F, side, side)
    px = v.pixels(X)
    n, along, over = relief._frame(F.P, T, uv, t, sh, S.normals(F.P, T))
    lean = S.looked_up(L["face/normal"], (uv[t] * sh[..., None]).sum(1)) / 127.5 - 1 if "face/normal" in L else np.tile([0, 0, 1.0], (len(t), 1))
    n0 = relief.unit(along * lean[:, :1] + over * lean[:, 1:2] + n * lean[:, 2:])
    grid = np.clip(px[:, :2].astype(int), 0, size - 1)
    shown = (px[:, 2] < v.depth[grid[:, 1] * size + grid[:, 0]] + .004) & (px[:, :2] > 0).all(1) & (px[:, :2] < size).all(1)
    q = to(px[:, :2])
    seen = np.where(shown, ease((-n[:, 1] - .15) / .35), 0)
    k = seen * look(np.repeat(share[..., None], 3, 2), q)[:, 0]
    sure = k > .9
    got = relief.unit(look(N0, q))
    U, _, Vt = np.linalg.svd(got[sure].T @ n0[sure])
    turn = U @ Vt
    agree = np.degrees(np.arccos(np.clip(((got[sure] @ turn) * n0[sure]).sum(1), -1, 1)))
    print(f"the picture's normals lie {np.median(agree):.0f} degrees off ours", flush=True)
    fine = N0 - soft(N0, .022 * wide, keep)
    n1 = relief.unit(n0 + (look(fine, q) @ turn) * k[:, None])
    out, there = np.tile(np.array([128, 128, 255], np.uint8), (side * side, 1)), np.zeros(side * side, bool)
    there[at] = True
    out[at] = np.clip(relief.unit(np.stack([(n1 * along).sum(1), (n1 * over).sum(1), np.maximum((n1 * n).sum(1), .12)], 1)) * 127.5 + 128, 0, 255).astype(np.uint8)
    L["face/normal"] = relief.filled(out.reshape(side, side, 3), there.reshape(side, side))

    # Colours: on the face the picture's. Elsewhere skin takes the tone of the face and keeps its own fine part, without the shadows painted into it.
    im = L["face/color"][..., :3].reshape(-1, 3).astype(float)
    mine, theirs = im[at].copy(), look(albedo, q)
    # Its tone: where it is neither beard nor brow nor rouge, which are darker and redder than the rest.
    plain = sure & (look(np.repeat((off < .9)[..., None] * 1.0, 3, 2), q)[:, 0] > .9)
    red = W._lab(theirs[plain] / 255)[:, 1]
    plain[np.nonzero(plain)[0][red > np.percentile(red, 60)]] = False
    flesh, target = np.median(W._lab(mine[plain] / 255), 0), np.median(linear(theirs[plain]), 0)

    def toned(c, X, near=False, sure_=0.0):
        lab, lin, wide_of = W._lab(c / 255), linear(c), (45, 13, 28) if near else (45, 16, 16)
        like = np.maximum(1 - ease((np.linalg.norm((lab - flesh) / wide_of, axis=1) - .7) / .5), sure_)
        if near:  # skin in a bluish shadow is still redder than hair, a helmet or a shirt
            like = like * ease((lab[:, 1] / max(flesh[1], 5) - .35) / .3)
        # How bright it is against what lies about it, by points of a coarse net.
        cell = .012 * tall
        _, first, back, many = np.unique(np.floor(X / cell).astype(int), axis=0, return_index=True, return_inverse=True, return_counts=True)
        back = back.reshape(-1)
        y, m = np.bincount(back, (lin @ grey) * like, len(many)), np.bincount(back, like, len(many))
        d, i = cKDTree(X[first]).query(X[first], min(24, len(first)))
        g = np.exp(-(d / cell) ** 2 / 6)
        mean = (y[i] * g).sum(1) / np.maximum((m[i] * g).sum(1), 1e-6)
        round_ = (m[i] * g).sum(1) / (many[i] * g).sum(1)  # a few such specks on a helmet aren't skin
        like = like * (ease((round_[back] - .3) / .25) if near else 1)
        rel = np.clip((lin @ grey) / np.maximum(mean[back], 1e-4), .5, 1.7) ** .7
        return encoded(lin * (1 - like[:, None]) + aim(X) * rel[:, None] * like[:, None])

    def aim(X):
        """The tone that skin there has: next to the face that of the face's nearest skin, further off its middle one."""
        if beside is None:
            return target
        d, i = beside[0].query(X, workers=8)
        k = ease(1 - d / (.45 * wide_))[:, None]
        return target * (1 - k) + beside[1][i] * k
    beside = None
    tall = max(m.P[:, 2].max() for m in meshes.values()) - min(m.P[:, 2].min() for m in meshes.values())
    wide_ = np.ptp(F.P[:, 0])
    seen_at = v.pixels(F.P)[:, :2]
    ears = [F.P[np.linalg.norm(seen_at - a[i, :2], axis=1).argmin()] * (1.08, 1, 1) + (0, .12 * wide_, 0) for i in (234, 454)]
    im[at] = toned(mine, X) * (1 - seen[:, None]) + theirs * seen[:, None]
    L["face/color"] = relief.filled(np.clip(im + .5, 0, 255).astype(np.uint8).reshape(side, side, 3), there.reshape(side, side))
    c = linear(S.looked_up(L["face/color"][..., :3], uv.reshape(-1, 2)))[np.unique(T, return_index=True)[1]]
    X = F.P[np.unique(T)]
    lab = W._lab(encoded(c) / 255)
    ok = np.linalg.norm((lab - np.median(W._lab(theirs[plain] / 255), 0)) / (24, 9, 12), axis=1) < 1
    d, i = cKDTree(X[ok]).query(X[ok], 60)
    g = np.exp(-(d / (.05 * wide_)) ** 2)[..., None]
    beside = cKDTree(X[ok]), (c[ok][i] * g).sum(1) / g.sum(1)
    for name in SKIN[1:]:
        if (was := L.get(f"{name}/color")) is None:
            continue
        s, z = was.shape[:2]
        im = was[..., :3].reshape(-1, 3).astype(float)
        if s < 64:
            L[f"{name}/color"] = np.tile(np.clip(encoded(target) + .5, 0, 255).astype(np.uint8), (s, z, 1))
            continue
        _, _, t, at, _, X = texels(meshes[name], s, z)
        sure_ = 0.0
        if name == "head" and hasattr(meshes[name], "hair"):  # the ears are skin, however red
            ear = np.minimum(*(np.linalg.norm(X - q, axis=1) for q in ears))
            F_ = meshes[name].F
            hair = meshes[name].hair[np.r_[np.arange(len(F_)), np.nonzero(F_[:, 2] != F_[:, 3])[0]][t]]
            sure_ = ease((.26 * wide_ - ear) / (.05 * wide_)) * ~hair * ease((W._lab(im[at] / 255)[:, 1] / max(flesh[1], 5) - .4) / .3)
        c = toned(im[at], X, name == "head", sure_)
        if name != "head" and hasattr(meshes[name], "bare"):  # what is worn keeps its colour, and what was taken for skin but is paler: a white shirt
            F_, bare = meshes[name].F, meshes[name].bare
            t = np.r_[np.arange(len(F_)), np.nonzero(F_[:, 2] != F_[:, 3])[0]][t]
            k = bare[t].astype(float)
            if k.any():
                a = W._lab(im[at] / 255)
                body = np.median(a[bare[t]], 0)
                off_ = np.minimum(*(np.linalg.norm((a - q)[:, 1:], axis=1) / max(np.linalg.norm(q[1:]), 8) for q in (body, flesh)))
                k = k * (1 - ease((off_ - .35) / .2))
                # A brown shade painted on a white shirt is a small island: skin goes on to the head or a hand, or is a whole limb.
                T, uv = S.triangles(meshes[name])
                size_, sum_ = np.bincount(t, minlength=len(T)), np.bincount(t, k, len(T))
                on = np.nonzero(sum_ > .5 * np.maximum(size_, 1))[0]
                ends = cKDTree(np.concatenate([meshes[q].P[::5] for q in ("head", "hand.L", "hand.R") if q in meshes]))
                E = T[on]
                _, of = connected_components(coo_matrix((np.ones(2 * len(E)), (E[:, [0, 1]].ravel(), E[:, [1, 2]].ravel())), (len(meshes[name].P),) * 2), directed=False)
                of = of[E[:, 0]]
                span = np.array([ndi.maximum(X_, of, np.arange(of.max() + 1)) - ndi.minimum(X_, of, np.arange(of.max() + 1)) for X_ in meshes[name].P[E].mean(1).T])
                near = ndi.minimum(ends.query(meshes[name].P[E].mean(1))[0], of, np.arange(of.max() + 1))
                off_ = np.ones(len(T), bool)
                off_[on[((near < .015 * tall) | (span.max(0) > .15 * tall))[of]]] = False
                island = np.zeros(len(T), bool)
                island[on] = off_[on]
                k[off_[t]] = 0
                cloth = np.nonzero((sum_ < .1 * size_) & (size_ > 0) & ~island)[0]
                if island.any() and len(cloth):  # and has the colour of what lies about it
                    at_, mids = island[t], meshes[name].P[T].mean(1)
                    tones = linear(np.stack([np.bincount(t, im[at][:, j], len(T)) for j in range(3)], 1) / np.maximum(size_, 1)[:, None])
                    _, i = cKDTree(mids[cloth]).query(mids[t[at_]], 24)
                    im[at[at_]] = encoded(np.median(tones[cloth][i], 1) * np.clip((linear(im[at[at_]]) @ grey) / np.maximum(tones[t[at_]] @ grey, 1e-4), .8, 1.2)[:, None])
            c = im[at] * (1 - k[:, None]) + c * k[:, None]
        im[at] = c
        on = np.zeros(s * z, bool)
        on[at] = True
        L[f"{name}/color"] = relief.filled(np.clip(im + .5, 0, 255).astype(np.uint8).reshape(s, z, 3), on.reshape(s, z))
    if new != old:
        shutil.rmtree(new, ignore_errors=True)
        shutil.copytree(old, new)
        for f in new.iterdir():
            f.rename(new / f.name.replace(old.name, new.name))
    np.savez_compressed(new / f"{new.name}.look.npz", **L)
    print("written", new, flush=True)


if __name__ == "__main__":
    main()
