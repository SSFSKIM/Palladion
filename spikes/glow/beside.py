"""Pictures of the engine beside the exact one: beside.py EXACT PICTURE... [--out sheet.png] [--crop x,y,w,h] [--times n]
OKLab x 100 over 9 pixels, as compare.py has it: mean, 99 %, worst and where; and the sheet with the differences, eight times."""
import argparse

import numpy as np
from PIL import Image, ImageDraw


def oklab(srgb):
    c = np.where(srgb <= .04045, srgb / 12.92, ((srgb + .055) / 1.055) ** 2.4)
    m = np.array([[.4122214708, .5363325363, .0514459929], [.2119034982, .6806995451, .1073969566], [.0883024619, .2817188376, .6299787005]])
    n = np.array([[.2104542553, .7936177850, -.0040720468], [1.9779984951, -2.4285922050, .4505937099], [.0259040371, .7827717662, -.8086757660]])
    return np.cbrt(np.maximum(c @ m.T, 0)) @ n.T * 100


def mean(a, wide):
    for axis in (0, 1):
        p = np.concatenate([np.repeat(np.take(a, [0], axis), wide // 2 + 1, axis), a, np.repeat(np.take(a, [-1], axis), wide // 2, axis)], axis).cumsum(axis)
        a = (np.take(p, range(wide, p.shape[axis]), axis) - np.take(p, range(0, p.shape[axis] - wide), axis)) / wide
    return a


def error(a, b, wide=9):
    return np.linalg.norm(mean(oklab(a) - oklab(b), wide), axis=-1)


if __name__ == "__main__":
    a = argparse.ArgumentParser()
    a.add_argument("exact"), a.add_argument("pictures", nargs="+"), a.add_argument("--out"), a.add_argument("--crop"), a.add_argument("--times", type=int, default=1)
    o = a.parse_args()
    read = lambda p: np.asarray(Image.open(p).convert("RGB")) / 255.
    x = read(o.exact)
    c = [int(v) for v in o.crop.split(",")] if o.crop else [0, 0, x.shape[1], x.shape[0]]
    cut = lambda p: np.repeat(np.repeat(p[c[1]:c[1] + c[3], c[0]:c[0] + c[2]], o.times, 0), o.times, 1)
    row = [("exact", cut(x))]
    for p in o.pictures:
        y = read(p)
        d, fine = error(y, x), error(y, x, 1)
        at = np.unravel_index(d.argmax(), d.shape)
        name = p.split("/")[-1].rsplit(".", 1)[0]
        told = f"{d.mean():.2f}, 99 % {np.percentile(d, 99):.2f}, worst {d.max():.1f} at {at[1]},{at[0]}; by pixel {fine.mean():.2f}"
        print(name, told)
        row += [(f"{name}: {told}", cut(y)), ("difference x 8", cut(np.clip(.5 + (y - x) * 8, 0, 1)))]
    if o.out:
        h, w = row[0][1].shape[:2]
        columns = 2 if w > 700 else 3
        lines = (len(row) + columns - 1) // columns
        s = Image.new("RGB", (w * columns, (h + 18) * lines), (20, 20, 20))
        for k, (t, p) in enumerate(row):
            at = (w * (k % columns), (h + 18) * (k // columns))
            s.paste(Image.fromarray(np.uint8(np.round(p * 255))), (at[0], at[1] + 18))
            ImageDraw.Draw(s).text((at[0] + 4, at[1] + 3), t, fill=(230, 230, 230))
        s.save(o.out)
