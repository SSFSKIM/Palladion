"""Study 16: how much of a film can be read from pictures that stand on a grid of its frames, from pld-light-over-time's records with
the keys on a grid.   python3 kept.py OUT [OUT...] > kept.json

Of a frame f and an interval L the keys are the multiples of L on either side. A place is taken from them where both show it and agree
to THR steps of 255 (then their mean by time), or where one alone shows it. "Off": the mean beside the frame's own, in steps.
A step is one of 255 of the sRGB code, with no look. Three things are asked: the whole colour, the colour without what is mirrored, and
the light alone (many rays, at the same point of the thing, a matte surface of a half)."""
import json, sys
import numpy as np

KEPT = np.dtype([("px", "<f4", 2), ("draw", "<u2"), ("word", "<u2"), ("depth", "<f4"), ("side", "<f4"), ("metal", "<u2"), ("rough", "<u2"), ("normal", "<u4"), ("flat", "<u4"), ("colour", "<f2", 4), ("gloss", "<f2", 4)])
LIGHT = np.dtype([("lamps", "<f2", 4), ("round", "<f2", 4), ("px", "<f4", 2), ("seen", "<u4"), ("open", "<f2", 2), ("colour", "<f2", 4), ("gloss", "<f2", 4), ("sharp", "<f2", 4), ("pad", "<u4", 2)])
LEVELS, THR = (32, 16, 8, 4, 2), 2

def code(v):
    v = np.clip(np.nan_to_num(v.astype(np.float32)), 0, 1)
    return 255 * np.where(v <= .0031308, 12.92 * v, 1.055 * np.maximum(v, 1e-9) ** (1 / 2.4) - .055)

def frames(path):
    with open(path + ".bin", "rb") as data:
        for line in open(path + ".json"):
            f = json.loads(line)
            if f.get("flat"): yield f, None, None; continue
            n = f["points"]
            kept = np.fromfile(data, KEPT, n)
            yield f, kept, {l["n"]: (l, np.fromfile(data, LIGHT, n)) for l in f["later"]}

def parts(record, which):
    if which == "light": return .5 * (record["lamps"][:, :3].astype(np.float32) + record["round"][:, :3])
    c = record["sharp" if which == "whole, sharp" else "colour"][:, :3].astype(np.float32)
    return c - record["gloss"][:, :3] if which == "matte" else c

def film(path):
    rows = []
    for f, k, later in frames(path):
        if k is None: continue
        r, shows = {}, k["draw"] != 65535
        r["frames"] = 1
        edge = shows & ((k["word"] & 15) > 1)
        r["more than one surface"] = edge.mean()
        r["mirrored over a step"] = (shows & (np.abs(code(k["colour"][:, :3]) - code(k["colour"][:, :3].astype(np.float32) - k["gloss"][:, :3])).max(1) >= 1)).mean()
        for which in ("whole", "matte", "light", "whole, sharp"):
            own = parts(later[0][1] if which == "light" else k, "whole" if which == "whole, sharp" else which)
            c0 = code(own)
            level, off = np.zeros(len(k), int), np.zeros(len(k), np.float32)
            tile_level = np.zeros(len(k) // 64, int)
            for L in LEVELS:
                n0 = f["f"] // L * L - f["f"]; n1 = n0 + L
                if n0 not in later or n1 not in later or later[n1][0].get("none") or later[n0][0].get("none"): continue
                a, b = later[n0][1], later[n1][1]
                if which == "light": va, vb = a["seen"] != 0, b["seen"] != 0
                else: va, vb = a["colour"][:, 3] > .25, b["colour"][:, 3] > .25
                if n0 == 0: va, vb = np.ones(len(k), bool), np.zeros(len(k), bool)
                ea, eb, t = parts(a, which), parts(b, which), -n0 / L
                if n0 == 0: ea = own
                ok = shows & np.where(va & vb, np.abs(code(ea) - code(eb)).max(1) < THR, va | vb)
                mix = np.where((va & vb)[:, None], ea * (1 - t) + eb * t, np.where(va[:, None], ea, eb))
                o = np.abs(code(mix) - c0).max(1)
                r[f"{which}: taken at {L}"] = ok.mean()
                r[f"{which}: seen in neither at {L}"] = (shows & ~va & ~vb).mean()
                r[f"{which}: they don't agree at {L}"] = (shows & va & vb & ~ok).mean()
                r[f"{which}: taken at {L}, off by 1"] = (ok & ~edge & (o >= 1)).mean()
                r[f"{which}: taken at {L}, off by 2"] = (ok & ~edge & (o >= 2)).mean()
                r[f"{which}: taken at {L}, off by 4"] = (ok & ~edge & (o >= 4)).mean()
                new = ok & (level == 0)
                level[new], off[new] = L, o[new]
                whole = (ok | ~shows).reshape(-1, 64).all(1)
                tile_level[whole & (tile_level == 0)] = L
            for L in LEVELS: r[f"{which}: by itself, at {L}"] = (level == L).mean(); r[f"{which}: tiles, at {L}"] = (tile_level == L).mean()
            r[f"{which}: by itself, fresh"] = (shows & (level == 0)).mean()
            r[f"{which}: tiles, some fresh"] = (tile_level == 0).mean()
            r[f"{which}: by itself, off by 2"] = ((level > 0) & ~edge & (off >= 2)).mean()
            r[f"{which}: by itself, off by 4"] = ((level > 0) & ~edge & (off >= 4)).mean()
        rows.append(r)
    names = list(dict.fromkeys(n for r in rows for n in r))
    return {n: float(sum(r.get(n, 0.) for r in rows) if n == "frames" else np.mean([r[n] for r in rows if n in r])) for n in names}

if __name__ == "__main__":
    films = {p.split("/")[-1].removeprefix("kept-"): film(p) for p in sys.argv[1:]}
    json.dump(films, sys.stdout, indent=1)
