#!/usr/bin/env python3
"""CPU check of the per-sample Screen composite (root I4) over S1's resolve output.

Recomputes the final 8-bit frame of a one-step `s3 render --s1-overlay X.s1cap --keep-float --dump-raw` run from the
dumped 3D resolve (.ow, .s), the unresolved-pixel index (.edge), the unresolved-sample store (.edgesamples), and S1's
published expected colour and per-sample alpha (X.expected.rgba8, X.expected-b4.rgba8), and compares it with the frame
the GPU produced (.rgba8). The overlay colour the GPU used is S1's half-float output; the check uses its 8-bit rounding,
so agreement is expected within one code, two where the overlay is nearly opaque over a bright scene.

Usage: check_composite.py <dump prefix> <s1 data prefix> <w3d.bin> <frame> [width height]
"""
import struct, sys
import numpy as np

def exposure_of(path, frame, step):
    d = open(path, 'rb').read()
    magic, ver, nsec, fps, frames, steps, draws, overlays = struct.unpack_from('<8I', d, 0)
    at = 64
    for _ in range(nsec):
        tag, _pad, n = struct.unpack_from('<IIQ', d, at)
        at += 16
        if tag == int.from_bytes(b'FRAM', 'little'):
            stride = 96 + draws * 64 + overlays * 64
            return struct.unpack_from('<f', d, at + (frame * steps + step) * stride + 92)[0], steps
        at += n + (8 - n % 8) % 8
    raise SystemExit('no FRAM section')

def main():
    prefix, s1, w3d, frame = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4])
    W, H = (int(sys.argv[5]), int(sys.argv[6])) if len(sys.argv) > 6 else (1920, 1080)
    exposure, list_steps = exposure_of(w3d, frame, 0)
    exposure, _ = exposure_of(w3d, frame, list_steps // 2)      # one rendered step = the middle list step
    print(f'COMPOSITE CHECK {prefix} (exposure {exposure:g})')
    f32 = lambda ext: np.fromfile(prefix + ext, dtype=np.float32).reshape(H, W, 4).astype(np.float64)
    ow, S3 = f32('.ow'), f32('.s')[:, :, :3]
    edge = np.fromfile(prefix + '.edge', dtype=np.uint32).reshape(H, W)
    store = np.fromfile(prefix + '.edgesamples', dtype=np.uint16).astype(np.uint16)
    halves = np.frombuffer(store.tobytes(), dtype=np.float16).astype(np.float64).reshape(-1, 4, 8)   # pixel, sample, (o.rgba, L.rgb, pad)
    got = np.fromfile(prefix + '.rgba8', dtype=np.uint8).reshape(H, W, 4)[:, :, :3].astype(int)
    # The overlay as the composite read it: S1's resolve output, per pixel two words of four halves (premultiplied
    # sRGB-encoded colour, alpha) and one word of four unorm8 (alpha at the four 3D sample positions). It must agree
    # with S1's published expected images within one 8-bit code.
    raw = np.fromfile(prefix + '.s1out', dtype=np.uint32).reshape(H, W, 3)
    ov = np.frombuffer(raw[:, :, :2].tobytes(), dtype=np.float16).astype(np.float64).reshape(H, W, 4)
    b = np.frombuffer(raw[:, :, 2].tobytes(), dtype=np.uint8).astype(np.float64).reshape(H, W, 4) / 255.0
    exp = np.fromfile(s1 + '.expected.rgba8', dtype=np.uint8).reshape(H, W, 4).astype(int)
    expb = np.fromfile(s1 + '.expected-b4.rgba8', dtype=np.uint8).reshape(H, W, 4).astype(int)
    dc = np.abs(np.rint(np.clip(ov, 0, 1) * 255).astype(int) - exp).max()
    db = np.abs(np.rint(b * 255).astype(int) - expb).max()
    print(f'  S1 output against its published expectation: colour max diff {dc} code, b4 max diff {db}')
    a = ov[:, :, 3:4]
    dec = lambda c: np.where(c > 0.04045, ((c + 0.055) / 1.055) ** 2.4, c / 12.92)
    with np.errstate(divide='ignore', invalid='ignore'):
        o = np.where(a > 0, a * dec(np.clip(ov[:, :, :3] / np.where(a > 0, a, 1), 0, 1)), 0.0)
    O, Wt, S = ow[:, :, :3].copy(), ow[:, :, 3:4].copy(), S3.copy()
    ys, xs = np.nonzero(edge)
    idx = edge[ys, xs] - 1
    keep = idx < halves.shape[0]
    ys, xs, idx = ys[keep], xs[keep], idx[keep]
    smp = halves[idx]                                   # n, 4 samples, 8
    q = 1.0 - b[ys, xs]                                 # n, 4
    qs = q.sum(axis=1, keepdims=True)
    q = np.where(qs > 0, q / np.where(qs > 0, qs, 1), 0.25)
    os_, as_, Ls = smp[:, :, 0:3], smp[:, :, 3:4], smp[:, :, 4:7]
    O[ys, xs] = (q[:, :, None] * os_).sum(axis=1)
    Wt[ys, xs] = (q[:, :, None] * (1 - as_)).sum(axis=1)
    S[ys, xs] = (q[:, :, None] * (1 - as_) * Ls).sum(axis=1)
    O = o + (1 - a) * O
    Wt = (1 - a) * Wt
    S = (1 - a) * S
    tm = lambda x: np.clip(x * (1 + x / 16) / (1 + x), 0, 1)
    with np.errstate(divide='ignore', invalid='ignore'):
        lunc = np.where(Wt > 0, S / np.where(Wt > 0, Wt, 1), 0.0)
    lin = np.clip(O + Wt * tm(lunc * exposure), 0, 1)
    enc = np.where(lin > 0.0031308, 1.055 * lin ** (1 / 2.4) - 0.055, lin * 12.92)
    want = np.rint(enc * 255).astype(int)
    d = np.abs(want - got).max(axis=2)
    covered = a[:, :, 0] > 0
    partial = np.zeros((H, W), bool)
    partial[ys, xs] = (b[ys, xs].min(axis=1) != b[ys, xs].max(axis=1))
    unresolved = edge > 0
    def line(name, m):
        n = int(m.sum())
        print(f'  {name:58s} pixels={n:8d} differing={int((d[m] > 0).sum()):7d} over1={int((d[m] > 1).sum()):5d} over2={int((d[m] > 2).sum()):4d} max={int(d[m].max()) if n else 0}')
    line('all pixels', np.ones((H, W), bool))
    line('overlay covers (a > 0)', covered)
    line('unresolved 3D pixels', unresolved)
    line('unresolved and overlay covers', unresolved & covered)
    line('unresolved and overlay alpha differs across the 4 samples', partial)
    ok = int((d > 1).sum()) == 0 and dc <= 1 and db == 0
    print('  ' + ('PASS' if ok else 'FAIL'))
    return 0 if ok else 1

sys.exit(main())
