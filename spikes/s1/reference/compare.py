#!/usr/bin/env python3
"""compare <a.f32> <b.f32> <w> <h> [--mask union.json --scale s | --interior-from cov.f32]
                                  [--fill r,g,b] [--heatmap out.png] [--json out.json]

a = reference, b = candidate; both raw float32 RGBA (premultiplied, sRGB-encoded), row-major w*h*4.

Metrics
  psnr_db             10 log10(255^2 / MSE) on the 8-bit rounded images, over all 4 channels
  max_abs_code        max |a8 - b8| in code values;  max_abs_float  max |a - b| in float
  px_diff_ge1/ge3     count and fraction of pixels with any channel differing by >= 1 / >= 3 codes
  bleed (with a mask) over pixels lying entirely inside the union of the abutting shapes:
                      per channel max(fill - b8) in code values, where fill = --fill r,g,b (alpha 255)
                      or, by default, the reference's own 8-bit value at that pixel. "Zero conflation
                      bleed" = 0 in every channel. Also reports max |a8 - b8| over the same pixels.
Interior pixels come from either
  --interior-from cov.f32  exact_coverage output (float32 w*h): coverage >= 1 - 1e-6, or
  --mask union.json        polygons in canvas units (key "union" or "abut_outlines": a list of
                           [[x, y], ...]) scaled by --scale; a pixel is interior when its four
                           corners are inside the union and no polygon edge crosses it.
Heatmap: per-pixel max channel |a8 - b8|, black = 0, colour ramp saturating at 8 codes, pixels with
diff >= 1 never black.
"""
import argparse
import json
import sys
import zlib
import struct

import numpy as np


def load(path, w, h, ch=4):
    a = np.fromfile(path, dtype='<f4')
    if a.size != w * h * ch:
        sys.exit(f'{path}: {a.size} floats, expected {w}*{h}*{ch}')
    return a.reshape(h, w, ch) if ch > 1 else a.reshape(h, w)


def q8(x):
    return np.floor(np.clip(x.astype(np.float64), 0, 1) * 255 + 0.5).astype(np.int32)


def write_png(path, rgb):
    h, w, _ = rgb.shape
    raw = b''.join(b'\0' + rgb[y].astype(np.uint8).tobytes() for y in range(h))
    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
                + chunk(b'IDAT', zlib.compress(raw, 6)) + chunk(b'IEND', b''))


def polys_from_json(path):
    d = json.load(open(path))
    for k in ('union', 'abut_outlines', 'outlines'):
        if k in d:
            return d[k]
    sys.exit(f'{path}: no "union"/"abut_outlines"/"outlines" key')


def interior_from_polys(polys, s, w, h):
    """Pixels whose 4 corners are inside the union (nonzero) and that no polygon edge crosses."""
    ys, xs = np.mgrid[0:h + 1, 0:w + 1].astype(np.float64)
    wind = np.zeros((h + 1, w + 1), np.int32)
    crossed = np.zeros((h, w), bool)
    for poly in polys:
        P = np.asarray(poly, np.float64) * s
        for (x0, y0), (x1, y1) in zip(P, np.roll(P, -1, axis=0)):
            if y0 != y1:  # winding at grid corners: crossings of the ray to +x
                up = (y0 <= ys) & (ys < y1)
                dn = (y1 <= ys) & (ys < y0)
                xc = x0 + (ys - y0) * (x1 - x0) / (y1 - y0)
                wind += np.where(up & (xc > xs), 1, 0) - np.where(dn & (xc > xs), 1, 0)
            # pixels the edge passes through (conservative: dense sampling along the edge)
            n = int(np.ceil(4 * max(abs(x1 - x0), abs(y1 - y0)))) + 2
            t = np.linspace(0, 1, n)
            ex, ey = x0 + t * (x1 - x0), y0 + t * (y1 - y0)
            for dx in (-1e-9, 1e-9):
                for dy in (-1e-9, 1e-9):
                    i = np.floor(ex + dx).astype(int); j = np.floor(ey + dy).astype(int)
                    ok = (i >= 0) & (i < w) & (j >= 0) & (j < h)
                    crossed[j[ok], i[ok]] = True
    inside = wind != 0
    corners = inside[:-1, :-1] & inside[:-1, 1:] & inside[1:, :-1] & inside[1:, 1:]
    return corners & ~crossed


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('a'); ap.add_argument('b'); ap.add_argument('w', type=int); ap.add_argument('h', type=int)
    ap.add_argument('--mask'); ap.add_argument('--scale', type=float, default=1.0)
    ap.add_argument('--interior-from'); ap.add_argument('--fill')
    ap.add_argument('--heatmap'); ap.add_argument('--json')
    o = ap.parse_args()
    A, Bf = load(o.a, o.w, o.h), load(o.b, o.w, o.h)
    A8, B8 = q8(A), q8(Bf)
    d8 = np.abs(A8 - B8)
    mse = float(np.mean((A8 - B8).astype(np.float64) ** 2))
    pmax = d8.max(axis=2)
    npx = o.w * o.h
    r = {
        'a': o.a, 'b': o.b, 'size': [o.w, o.h],
        'psnr_db': float('inf') if mse == 0 else 10 * np.log10(255.0 ** 2 / mse),
        'mse_code2': mse,
        'max_abs_code': int(d8.max()),
        'max_abs_float': float(np.abs(A.astype(np.float64) - Bf).max()),
        'px_diff_ge1': int((pmax >= 1).sum()), 'px_diff_ge1_frac': float((pmax >= 1).sum() / npx),
        'px_diff_ge3': int((pmax >= 3).sum()), 'px_diff_ge3_frac': float((pmax >= 3).sum() / npx),
    }
    interior = None
    if o.interior_from:
        interior = load(o.interior_from, o.w, o.h, 1) >= 1 - 1e-6
        r['interior_source'] = o.interior_from
    elif o.mask:
        interior = interior_from_polys(polys_from_json(o.mask), o.scale, o.w, o.h)
        r['interior_source'] = o.mask
    if interior is not None:
        r['interior_pixels'] = int(interior.sum())
        if interior.any():
            fill = A8[interior][:, :3] if not o.fill else np.array([int(v) for v in o.fill.split(',')])[None, :]
            short = fill - B8[interior][:, :3]
            r['bleed_code'] = [max(0, int(v)) for v in short.max(axis=0)]
            r['bleed_fill'] = o.fill or 'reference'
            r['interior_max_abs_code'] = int(d8[interior].max())
            r['interior_px_diff_ge1'] = int((pmax[interior] >= 1).sum())
            r['zero_bleed'] = all(v == 0 for v in r['bleed_code'])
    if o.heatmap:
        t = np.clip(pmax / 8.0, 0, 1)
        rgb = np.stack([255 * np.clip(2 * t, 0, 1), 255 * np.clip(2 * t - 1, 0, 1), 255 * (1 - t) * (pmax > 0)], axis=2)
        rgb[(pmax >= 1) & (rgb.sum(axis=2) < 60)] = [96, 0, 160]
        write_png(o.heatmap, np.round(rgb))
        r['heatmap'] = o.heatmap
    s = json.dumps(r, indent=1)
    print(s)
    if o.json:
        open(o.json, 'w').write(s + '\n')


if __name__ == '__main__':
    main()
