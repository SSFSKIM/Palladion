"""K6.g: reads the probe's card-fragment records (the probe build's PLD_PROBE_OUT files: one per
frame, a header then per step the records) and rebuilds each sample's list as the resolve orders it
(tier1_list.slang's inFront: depth, then key, then colour words).

    python3 perf/tools/cardtie/probe_read.py FILE.bin [--entity FRAME.entity --width 640]
        [--pixels x,y;x,y...] [--json OUT]

A record (24 words): pixel, flags (sample id | coverage << 8 | build mask << 16 | kept << 24; the
Vulkan build has no sample id and writes 0xFF), glyph record, key (card draw << 16 | sub-element),
clip xyzw, ndc z where evaluated, the depth's slopes (per pixel, x and y), the evaluated-at position
(x, y) and SV_Position.z, the centre depth, the four sample depths, colour (rg, ba halves), a tag
(1 Vulkan build, 2 Metal gated build, 3 Metal tile), path-local xy.
"""

from __future__ import annotations

import argparse
import json
import struct
import sys
from collections import defaultdict

import numpy as np


def half(u):
    return float(np.frombuffer(struct.pack("<H", u & 0xFFFF), dtype=np.float16)[0])


def f32(u):
    return struct.unpack("<f", struct.pack("<I", u))[0]


def read(path):
    raw = np.fromfile(path, dtype="<u4")
    magic, steps, tile, metal = raw[:4]
    assert magic == 0x4B364721, hex(magic)
    off, out = 4, []
    for _ in range(steps):
        asked, n = raw[off], raw[off + 1]
        off += 2
        recs = raw[off:off + n * 24].reshape(n, 24)
        off += n * 24
        out.append((int(asked), recs))
    return {"tile": bool(tile), "metal": bool(metal), "steps": out}


def frags(recs):
    """(x, y) -> list of fragment dicts."""
    by = defaultdict(list)
    for r in recs:
        x, y = int(r[0] & 0xFFFF), int(r[0] >> 16)
        fl = int(r[1])
        d = {"sid": fl & 0xFF, "cov": (fl >> 8) & 0xFF, "mask": (fl >> 16) & 0xFF, "kept": (fl >> 24) & 1,
             "glyph": int(r[2]), "key": int(r[3]), "sub": int(r[3]) & 0xFFFF,
             "clip": [f32(int(v)) for v in r[4:8]], "nz": f32(int(r[8])), "slope": [f32(int(r[9])), f32(int(r[10]))],
             "at": [f32(int(r[11])), f32(int(r[12]))], "posz": f32(int(r[13])), "zc": f32(int(r[14])),
             "zs": [f32(int(v)) for v in r[15:19]], "zs_bits": [int(v) for v in r[15:19]], "zc_bits": int(r[14]),
             "rg": int(r[19]), "ba": int(r[20]), "alpha": half(int(r[20]) >> 16), "tag": int(r[21]),
             "local": [f32(int(r[22])), f32(int(r[23]))]}
        by[(x, y)].append(d)
    return by


def sample_lists(fl):
    """Per sample s: the kept fragments there as (z bits as float, key, ba, rg, alpha, sub), front first."""
    lists = []
    for s in range(4):
        L = []
        for f in fl:
            if not f["kept"]:
                continue
            if f["tag"] == 3:
                if f["sid"] != s:
                    continue
            elif not (f["mask"] >> s) & 1:
                continue
            L.append((f["zs"][s], f["key"], f["ba"], f["rg"], f["alpha"], f["sub"]))
        L.sort(key=lambda t: (t[0], t[1], t[2], t[3]), reverse=True)
        ded = []
        for t in L:
            if ded and ded[-1][0] == t[0] and ded[-1][1] == t[1]:
                continue
            ded.append(t)
        lists.append(ded)
    return lists


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("file")
    ap.add_argument("--pixels", default="")
    ap.add_argument("--entity")
    ap.add_argument("--width", type=int, default=640)
    ap.add_argument("--height", type=int, default=360)
    ap.add_argument("--json")
    a = ap.parse_args()
    d = read(a.file)
    asked, recs = d["steps"][0]
    print(f"{a.file}: tile={d['tile']} metal={d['metal']} steps={len(d['steps'])} records {len(recs)} of {asked}")
    by = frags(recs)
    # Inversions: at a sample, a kept fragment of a later sub-element (in front by draw order) sorted
    # behind an earlier one of the same card draw.
    inv_px, inv_full, inked, flips = 0, 0, 0, []
    front0 = {}
    for xy, fl in by.items():
        lists = sample_lists(fl)
        bad = False
        full = all(any(t[4] > 0 and t[5] != 0 for t in L) for L in lists)
        for L in lists:
            for i in range(len(L)):
                for j in range(i + 1, len(L)):
                    if L[i][1] >> 16 == L[j][1] >> 16 and L[i][5] < L[j][5] and L[j][4] > 0:
                        bad = True
        f0 = next((t[1] for t in lists[0] if t[4] > 0), None)
        front0[xy] = f0
        if full:
            inked += 1
        if bad:
            inv_px += 1
            if full:
                inv_full += 1
    print(f"pixels with a card fragment {len(by)}; pixels where a later layer sorts behind an earlier one of its card "
          f"at some sample: {inv_px}; of those, pixels a glyph covers at every sample: {inv_full} (of {inked})")
    ent_check = None
    if a.entity:
        e = np.fromfile(a.entity, dtype="<u4").reshape(a.height, a.width)
        pairs = defaultdict(lambda: defaultdict(int))
        for xy, k in front0.items():
            if k is not None:
                pairs[k & 0xFFFF][int(e[xy[1], xy[0]])] += 1
        ent_check = {str(k): dict(v) for k, v in pairs.items()}
        print("front sub-element at sample 0 -> entity ids in the frame:", ent_check)
    sel = []
    if a.pixels:
        for p in a.pixels.split(";"):
            x, y = (int(v) for v in p.split(","))
            sel.append((x, y))
    detail = {}
    for xy in sel:
        fl = sorted(by.get(xy, []), key=lambda f: (f["sub"], f["sid"]))
        print(f"\n== pixel {xy}")
        for f in fl:
            print(f"  sub {f['sub']:2d} glyph {f['glyph']:3d} sid {f['sid']:3d} kept {f['kept']} mask {f['mask']:04b} "
                  f"alpha {f['alpha']:.4f} clip ({f['clip'][0]:.7g}, {f['clip'][1]:.7g}, {f['clip'][2]:.9g}, {f['clip'][3]:.9g}) "
                  f"at ({f['at'][0]:.6f}, {f['at'][1]:.6f}) nz {f['nz']:.9g} slope ({f['slope'][0]:.6e}, {f['slope'][1]:.6e}) "
                  f"zc {f['zc']:.9g} [{f['zc_bits']:08x}] zs {[f'{v:08x}' for v in f['zs_bits']]}")
        for s, L in enumerate(sample_lists(fl)):
            print(f"  sample {s}: front->back " + ", ".join(f"sub {t[5]} z {struct.unpack('<I', struct.pack('<f', t[0]))[0]:08x} a {t[4]:.3f}" for t in L))
        detail[f"{xy[0]},{xy[1]}"] = fl
    if a.json:
        with open(a.json, "w") as fh:
            json.dump({"records": int(len(recs)), "inverted_pixels": inv_px, "inverted_full": inv_full, "inked": inked,
                       "entity": ent_check, "detail": detail}, fh, indent=1)
    return 0


if __name__ == "__main__":
    sys.exit(main())
