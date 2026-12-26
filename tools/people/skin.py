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
from scipy.spatial import cKDTree

import relief
import seen as S
import wrap as W
from people import Mesh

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


def bent(a, b, size):
    """The place in one picture for each pixel of another, from landmarks `a` there and `b` here: a thin plate that lets go of the points that are off."""
    keep = np.arange(468)
    for _ in range(2):
        f = RBFInterpolator(a[keep, :2], b[keep, :2], smoothing=20.0, kernel="thin_plate_spline")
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

    # How much of the picture counts where: inside the face's outline, not in the eyes, not where hair hangs over the forehead.
    def drawn(ids):
        m = Image.new("L", (w, h))
        ImageDraw.Draw(m).polygon([tuple(map(float, p)) for p in b[ids, :2]], fill=255)
        return np.asarray(m) > 0
    inside, wide = drawn(W.OVAL), np.ptp(b[W.OVAL, 0])
    share = ease(distance_transform_edt(inside) / (.09 * wide))
    for s in "LR":
        share = share * ease((distance_transform_edt(~drawn(W.LIDS[s])) - .012 * wide) / (.03 * wide))
    lab = W._lab(pic["-albedo"] / 255)
    cheek = np.median(lab[share > .9], 0)
    hairy = ease((np.linalg.norm((soft(lab, 4, np.ones((h, w), bool)) - cheek) / 22, axis=-1) - 1.6) / 1.2)
    share = share * (1 - hairy * (np.arange(h)[:, None] < b[[66, 296], 1].mean() - .06 * wide))

    # Its tone is that of the picture where most light falls: what is taken out as light differs from picture to picture.
    on, grey = share > .9, np.array([.2126, .7152, .0722])
    was, bare = linear(pic[""][on]), linear(pic["-albedo"][on])
    lit = np.percentile(was @ grey, 70) / max(np.median(bare @ grey), 1e-4)
    hue = (np.median(was, 0) / np.median(was @ grey)) / (np.median(bare, 0) / np.median(bare @ grey))
    tone = np.clip(lit, .5, 1.6) * np.clip(hue, .5, 1.6)
    albedo = encoded(linear(pic["-albedo"]) * tone).astype(np.float32)
    print(f"tone {np.round(tone, 2)}", flush=True)

    def texels(m, n):
        T, uv = S.triangles(m)
        t, at, sh = relief._drawn(T, uv, n)
        return T, uv, t, at, sh, (m.P[T[t]] * sh[..., None]).sum(1)

    # The relief finer than what the mesh has: the picture's normals against a soft copy of themselves turn ours. Its axes are found by comparing.
    N0 = pic["-normal"] / 127.5 - 1
    N0 /= np.maximum(np.linalg.norm(N0, axis=-1, keepdims=True), 1e-6)
    side = len(L["face/color"])
    T, uv, t, at, sh, X = texels(F, side)
    px = v.pixels(X)
    n, along, over = relief._frame(F.P, T, uv, t, sh, S.normals(F.P, T))
    lean = S.looked_up(L["face/normal"], (uv[t] * sh[..., None]).sum(1)) / 127.5 - 1 if "face/normal" in L else np.tile([0, 0, 1.0], (len(t), 1))
    n0 = relief.unit(along * lean[:, :1] + over * lean[:, 1:2] + n * lean[:, 2:])
    grid = np.clip(px[:, :2].astype(int), 0, size - 1)
    shown = (px[:, 2] < v.depth[grid[:, 1] * size + grid[:, 0]] + .004) & (px[:, :2] > 0).all(1) & (px[:, :2] < size).all(1)
    q = to(px[:, :2])
    k = np.where(shown, look(np.repeat(share[..., None], 3, 2), q)[:, 0] * ease((-n[:, 1] - .30) / .35), 0)
    sure = k > .9
    got = relief.unit(look(N0, q))
    U, _, Vt = np.linalg.svd(got[sure].T @ n0[sure])
    turn = U @ Vt
    agree = np.degrees(np.arccos(np.clip(((got[sure] @ turn) * n0[sure]).sum(1), -1, 1)))
    print(f"the picture's normals lie {np.median(agree):.0f} degrees off ours", flush=True)
    fine = N0 - soft(N0, .022 * wide, inside)
    n1 = relief.unit(n0 + (look(fine, q) @ turn) * k[:, None])
    out, there = np.tile(np.array([128, 128, 255], np.uint8), (side * side, 1)), np.zeros(side * side, bool)
    there[at] = True
    out[at] = np.clip(relief.unit(np.stack([(n1 * along).sum(1), (n1 * over).sum(1), np.maximum((n1 * n).sum(1), .12)], 1)) * 127.5 + 128, 0, 255).astype(np.uint8)
    L["face/normal"] = relief.filled(out.reshape(side, side, 3), there.reshape(side, side))

    # Colours: what is seen is the picture's; the rest is changed as what is seen near it is.
    im = L["face/color"][..., :3].reshape(-1, 3).astype(float)
    mine, theirs = im[at].copy(), look(albedo, q)
    pts = np.random.default_rng(0).choice(np.nonzero(sure)[0], 6000)
    ratio = np.log(np.maximum(linear(theirs[pts]), .002) / np.maximum(linear(mine[pts]), .002))
    near, flesh = cKDTree(X[pts]), np.median(W._lab(mine[sure] / 255), 0)

    def toned(c, X):
        """Colours of skin that the picture doesn't show, by points of a coarse net, for it changes slowly."""
        _, first, back = np.unique(np.round(X / .006).astype(int), axis=0, return_index=True, return_inverse=True)
        d, i = near.query(X[first], 200)
        g = 1 / (d + .02 * np.ptp(F.P[:, 0])) ** 2
        r = ((ratio[i] * g[..., None]).sum(1) / g.sum(1)[:, None])[back.reshape(-1)]
        like = 1 - ease((np.linalg.norm((W._lab(c / 255) - flesh) / (45, 16, 16), axis=1) - .7) / .7)
        return encoded(linear(c) * np.exp(r * like[:, None]))
    im[at] = toned(mine, X) * (1 - k[:, None]) + theirs * k[:, None]
    L["face/color"] = relief.filled(np.clip(im + .5, 0, 255).astype(np.uint8).reshape(side, side, 3), there.reshape(side, side))
    for name in SKIN[1:]:
        if (was := L.get(f"{name}/color")) is None:
            continue
        s = len(was)
        im = was[..., :3].reshape(-1, 3).astype(float)
        if s < 64:
            im = toned(im, np.repeat(meshes[name].P.mean(0)[None], len(im), 0))
            L[f"{name}/color"] = np.clip(im + .5, 0, 255).astype(np.uint8).reshape(*was.shape[:2], 3)
            continue
        _, _, _, at, _, X = texels(meshes[name], s)
        im[at] = toned(im[at], X)
        on = np.zeros(s * s, bool)
        on[at] = True
        L[f"{name}/color"] = relief.filled(np.clip(im + .5, 0, 255).astype(np.uint8).reshape(s, s, 3), on.reshape(s, s))
    if new != old:
        shutil.rmtree(new, ignore_errors=True)
        shutil.copytree(old, new)
        for f in new.iterdir():
            f.rename(new / f.name.replace(old.name, new.name))
    np.savez(new / f"{new.name}.look.npz", **L)
    print("written", new, flush=True)


if __name__ == "__main__":
    main()
