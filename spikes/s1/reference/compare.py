#!/usr/bin/env python3
"""compare <a.f32> <b.f32> <w> <h> [--mask <F-abut.pdl.json> --pdl <F-abut.pdl> --frame f --scale s
                                   | --interior-from cov.f32] [--erode n] [--fill r,g,b]
                                  [--heatmap out.png] [--json out.json]

a = reference, b = candidate; both raw float32 RGBA (premultiplied, sRGB-encoded), row-major w*h*4.

Metrics
  psnr_db             10 log10(255^2 / MSE) on the 8-bit rounded images, over all 4 channels
  max_abs_code        max |a8 - b8| in code values;  max_abs_float  max |a - b| in float
  px_diff_ge1/ge3     count and fraction of pixels with any channel differing by >= 1 / >= 3 codes
  bleed (with a mask) over pixels lying entirely inside the union of the abutting shapes:
                      per channel max(fill - b8) in code values, where fill = --fill r,g,b (alpha 255)
                      or, by default, the reference's own 8-bit value at that pixel. "Zero conflation
                      bleed" = 0 in every channel. Also reports max |a8 - b8| over the same pixels.
Interior pixels: exact area coverage of the union >= 1 - 1e-6, from either
  --interior-from cov.f32  an exact_coverage output (float32 w*h; on F-abut-* the sum over the
                           abutting draws = their exact union coverage). Preferred: the sidecar's
                           union outlines do not follow every rendered curve closely. Or
  --mask sidecar.json      the F-abut sidecar's quadrants[*].union_outline paths (path-local, group 1):
                           written as a PDL with the fixture's group table and run through
                           build/exact_coverage at --frame/--scale (needs --pdl for the groups).
  --erode n (default 1)    also drop pixels within n pixels (8-neighbourhood) of a non-interior
                           pixel, so a candidate's coarser flattening of the union's outer curves
                           is not counted as bleed. Bleed is reported on the eroded interior
                           ("bleed_code") and on the full interior ("bleed_code_uneroded").
Heatmap: per-pixel max channel |a8 - b8|, black = 0, colour ramp saturating at 8 codes, pixels with
diff >= 1 never black.
"""
import argparse
import os
import subprocess
import tempfile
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


def union_coverage(sidecar, pdl_path, frame, scale, w, h):
    here = os.path.dirname(os.path.abspath(__file__))
    sys.path.insert(0, os.path.join(here, '..', 'common'))
    import pdl
    src = pdl.read(pdl_path)
    d = json.load(open(sidecar))
    out = pdl.DisplayList(src.width, src.height, src.fps, src.frame_count, src.background, [], [pdl.Paint(rgba=(255, 255, 255, 255))],
                          [], src.n_groups, src.groups)
    group = 1 if src.n_groups > 1 else 0
    for q in d['quadrants']:
        u = q['union_outline']
        pts = list(zip(u['points'][0::2], u['points'][1::2]))
        out.paths.append(pdl.Path(list(u['verbs']), pts))
        out.nodes.append(pdl.Node(pdl.DRAW, path=len(out.paths) - 1, paint=0, group=group))
    with tempfile.TemporaryDirectory() as td:
        f = os.path.join(td, 'union.pdl')
        pdl.write(out, f)
        subprocess.run([os.path.join(here, 'build', 'exact_coverage'), f, str(frame), str(scale), os.path.join(td, 'u')], check=True,
                       stderr=subprocess.DEVNULL)
        return load(os.path.join(td, 'u.f32'), w, h, 1)


def erode(m, n):
    for _ in range(n):
        p = np.pad(m, 1, constant_values=False)
        r = p[1:-1, 1:-1].copy()
        for dy in (0, 1, 2):
            for dx in (0, 1, 2):
                r &= p[dy:dy + m.shape[0], dx:dx + m.shape[1]]
        m = r
    return m


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('a'); ap.add_argument('b'); ap.add_argument('w', type=int); ap.add_argument('h', type=int)
    ap.add_argument('--mask'); ap.add_argument('--pdl'); ap.add_argument('--frame', type=int, default=0)
    ap.add_argument('--scale', type=float, default=1.0); ap.add_argument('--erode', type=int, default=1)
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
    full = None
    if o.interior_from:
        full = load(o.interior_from, o.w, o.h, 1) >= 1 - 1e-6
        r['interior_source'] = o.interior_from
    elif o.mask:
        if not o.pdl:
            sys.exit('--mask needs --pdl (for the group table)')
        full = union_coverage(o.mask, o.pdl, o.frame, o.scale, o.w, o.h) >= 1 - 1e-6
        r['interior_source'] = f'{o.mask} union_outline, frame {o.frame}, scale {o.scale}'
    if full is not None:
        fillv = None if not o.fill else np.array([int(v) for v in o.fill.split(',')])[None, :]
        r['bleed_fill'] = o.fill or 'reference'
        for key, m in (('', erode(full, o.erode)), ('_uneroded', full)):
            r['interior_pixels' + key] = int(m.sum())
            if not m.any():
                continue
            fill = A8[m][:, :3] if fillv is None else fillv
            short = fill - B8[m][:, :3]
            r['bleed_code' + key] = [max(0, int(v)) for v in short.max(axis=0)]
            r['interior_max_abs_code' + key] = int(d8[m].max())
            r['interior_px_diff_ge1' + key] = int((pmax[m] >= 1).sum())
        r['erode_px'] = o.erode
        r['zero_bleed'] = all(v == 0 for v in r.get('bleed_code', [1]))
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
