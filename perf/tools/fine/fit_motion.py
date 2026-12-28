"""Symmetric, non-recursive gather. Applies no information from the references.
Evaluate the five stored images as a short shot, with fewer donors at its ends.
"""

import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
from time import perf_counter

import numpy as np
from fit import rebuild, warp
from fit_batch import records, truth
from fit_io import Record
from fit_split import code, combine, guard, guides, predict, score
from PIL import Image


def camera(t):
    f = np.fromfile(t.camera, dtype="<f4")
    steps = int(f.view("<u4")[8])
    assert 1 <= steps <= 8
    return f[16:].reshape(8, 48)[:steps, :16].reshape(steps, 4, 4).astype("d")


def project(world, c, step):
    # Each camera basis solves displacement = d*ahead + u*across + v*down.
    origins = c[:, 0, :3]
    inv = np.linalg.inv(c[:, 1:, :3])
    coords = np.einsum("...i,...ij->...j", world - origins[step], inv[step])
    d = coords[..., 0]
    uv = coords[..., 1:] / np.where(c[:, 0, 3][step] > 0, d.clip(1e-7), 1)[..., None]
    return uv, d


def reproject(t, d):
    key = lambda a, b: a.astype("uint64") * 2**32 + b

    def rows(frame):
        return key(frame.placed["id"], frame.placed["instance"])

    keys = rows(t)

    def matrix(x):
        m = np.broadcast_to(np.eye(4), (len(x), 4, 4)).copy()
        m[:, :3] = x
        return m

    # Unmatched draw/instance/moment, singular pose or outside the view:
    # no contribution. Extent of the shutter belongs to the central picture.
    src = matrix(t.placed["m"])
    dst = matrix(d.placed["m"])
    i = np.searchsorted(rows(d), keys).clip(0, len(dst) - 1)
    keep = (rows(d)[i] == keys) & (abs(np.linalg.det(src)) > 1e-12)
    src[~keep] = np.eye(4)
    shift = (dst[i] @ np.linalg.inv(src))[:, :3]
    ix = key(t.ids[2], t.ids[3])
    k = np.searchsorted(keys, ix).clip(0, len(keys) - 1)
    valid = (keys[k] == ix) & keep[k]
    step = t.ids[2] >> 28
    x = t.geo[5:8].transpose(1, 2, 0)
    here, _ = project(x, camera(t), step)
    coeff = shift[k]
    y = np.einsum("...ij,...j->...i", coeff[..., :3], x) + coeff[..., 3]
    there, depth = project(y, camera(d), step)
    dv = there - here
    yy, xx = np.indices(valid.shape, dtype="f")
    # Displacement, not the first sample's jittered position.
    dest = (yy + dv[..., 1], xx + dv[..., 0])
    valid &= (depth > 0) & (dest[0] >= 0) & (dest[0] <= t.h - 1) & (dest[1] >= 0) & (dest[1] <= t.w - 1)
    valid &= (t.ids[2] & 0xFFFFFFF) == warp(d.ids[2] & 0xFFFFFFF, dest, True)
    valid &= t.ids[3] == warp(d.ids[3], dest, True)
    jitter = abs(here - np.stack([xx, yy], axis=-1))
    return dest, valid, np.quantile(jitter[valid], 0.99) if valid.any() else -1


def weights(t, d, yx, valid):
    a, b = t.p, d.p

    def dist(x, y):
        return ((x - warp(y, yx)) ** 2).sum(-1)

    # Geometric/material rejection helps even inside one draw. Reject
    # moving boundaries and changes of lamp, then compare actual shadows.
    normal = dist(a.normal, b.normal)
    diffuse = dist(a.albedo, b.albedo)
    specular = dist(a.metal, b.metal)
    lamp = dist(np.sqrt(a.base("quiet")), np.sqrt(b.base("quiet")))
    visibility = dist(np.sqrt(a.base("shaded")), np.sqrt(b.base("shaded")))
    place = valid * np.exp(-12 * normal - 20 * (diffuse + specular) - 3 * lamp)
    return np.stack([place * np.exp(-35 * visibility), place, place * np.exp(-30 * normal - 6 * lamp)], -1).astype("f")


def srgb(x):
    x = x.clip(0, 1)
    return (255 * np.where(x < 0.0031308, x * 12.92, 1.055 * x ** (1 / 2.4) - 0.055)).round().astype("uint8")


def trial(args):
    root, name, k, n, seed, save = args
    stack = []
    for j in range(k - 2, k + 3):
        frame = f"{name}-{j}"
        folder = records(root, frame)
        t = Record(folder / f"{frame}-{seed}-{n}.told")
        before = perf_counter()
        spatial = np.stack(predict(t.p, guides(t.p)), axis=2)
        print(frame, "spatial", round(perf_counter() - before, 2), flush=True)
        stack.append((t, spatial))
    for i, (t, spatial) in enumerate(stack):
        if not save and i != 2:
            continue
        frame = f"{name}-{k + i - 2}"
        ref = Record(next(records(root, frame).glob(f"{frame}-ref-*.told")))
        answer, noise = truth(root, frame, ref)
        del ref
        raw = t.look(t.p.full)

        def show(label, img):
            values = score(img, answer, noise, n)
            print(frame, seed, n, label, *[round(float(v), 3) for v in values], flush=True)

        show("raw", raw)
        still = t.look(rebuild(t.p, "quiet", spatial.sum(2)))
        show("spatial", still)
        accum = spatial.copy()
        guarded = spatial.copy()
        denom = np.ones_like(spatial[..., 0])
        variance = np.stack([t.p.direct_var, t.v_matte, t.v_mirror], axis=-1)
        norm = np.ones_like(spatial[..., 0])
        whole = raw.copy()
        fast = spatial.copy()
        count = np.ones_like(norm[..., 0])
        for j in sorted(range(len(stack)), key=lambda j: abs(j - i)):
            if j == i:
                continue
            d, other = stack[j]
            clock = perf_counter()
            yx, valid, jitter = reproject(t, d)
            w = weights(t, d, yx, valid)
            donor = warp(other.reshape(t.h, t.w, -1), yx).reshape(other.shape)
            safe = guard(spatial, donor, w, variance, 0.4)
            guarded += safe[..., None] * donor
            denom += safe
            accum += w[..., None] * donor
            norm += w
            fast += valid[..., None, None] * donor
            count += valid
            print(
                frame,
                j,
                "gather",
                round(perf_counter() - clock, 2),
                "jitter",
                round(jitter, 3),
                "valid",
                round(valid.mean(), 3),
                "weight",
                np.round(w.mean((0, 1)), 3),
                flush=True,
            )
            if i == 2:
                whole += valid[..., None] * warp(d.look(d.p.full), yx)
                if j == 3:
                    show("three", t.look(rebuild(t.p, "quiet", (accum / norm[..., None]).sum(2))))
        if i == 2:
            show("whole", whole / count[..., None])
            show("loose", t.look(rebuild(t.p, "quiet", fast.sum(2) / count[..., None])))
        image = t.look(rebuild(t.p, "quiet", (accum / norm[..., None]).sum(2)))
        show("motion", image)
        v = guarded / denom[..., None]
        image = t.look(rebuild(t.p, "quiet", v.sum(2)))
        show("guard", image)
        show("quarters", t.look(combine(t.p, np.moveaxis(v, 2, 0), 0.25)))
        if save:

            def panel(x):
                return srgb(x)

            err = np.clip(128 + 6 * (code(image) - code(answer)), 0, 255).astype("uint8")
            canvas = np.vstack(
                [np.hstack([panel(answer), panel(raw)]), np.hstack([panel(image), np.repeat(err[..., None], 3, -1)])]
            )
            Image.fromarray(canvas).save(f"{frame}-{n}-guard.jpg", quality=95, subsampling=0)


if __name__ == "__main__":
    root, seed, ns, save = sys.argv[1:]
    with ProcessPoolExecutor(2) as pool:
        list(
            pool.map(
                trial,
                [
                    (Path(root), name, k, int(n), seed, int(save))
                    for n in ns.split(",")
                    for name, k in [("music_ne", 157), ("drawn_and_strange_ne", 200)]
                ],
            )
        )
