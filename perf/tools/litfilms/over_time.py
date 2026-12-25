"""Study 16: how much of a film's light is new, from pld-light-over-time's records.   python3 over_time.py OUT [OUT...] > counts.json

A step here is one of 255 of a matte surface that sends half of what arrives, encoded as sRGB with no look: near mid grey a
step is about 1% of the light. "Same": no channel off by a step."""
import json, sys
import numpy as np

KEPT = np.dtype([("px", "<f4", 2), ("draw", "<u2"), ("word", "<u2"), ("depth", "<f4"), ("side", "<f4"), ("metal", "<u2"), ("rough", "<u2"), ("normal", "<u4"), ("flat", "<u4")])
LIGHT = np.dtype([("lamps", "<f2", 4), ("round", "<f2", 4), ("px", "<f4", 2), ("seen", "<u4"), ("open", "<f2", 2)])
LUMA = np.array([.2126, .7152, .0722], np.float32)

def code(v):
    v = np.clip(v, 0, 1)
    return 255 * np.where(v <= .0031308, 12.92 * v, 1.055 * np.maximum(v, 1e-9) ** (1 / 2.4) - .055)

def unpack(w): return np.stack([(w >> 10 * k & 1023) / 511. - 1 for k in range(3)], -1).astype(np.float32)

def frames(path):
    with open(path + ".bin", "rb") as data:
        for line in open(path + ".json"):
            f = json.loads(line)
            if f.get("flat"): yield f, None, None; continue
            n = f["points"]
            kept = np.fromfile(data, KEPT, n)
            yield f, kept, {l["n"]: (l, np.fromfile(data, LIGHT, n)) for l in f["later"]}

def cells(ok, e, normal, depth, draw, size):
    """By pixel: whether its cell of `size` x `size` pixels is of one flat thing whose light lies in a plane, to a step."""
    def cut(a): return a.reshape(-1, 8 // size, size, 8 // size, size, *a.shape[1:]).swapaxes(2, 3).reshape(-1, size * size, *a.shape[1:])
    c, n, z, d, good = cut(code(.5 * e)), cut(normal), cut(depth), cut(draw), cut(ok)
    one = good.all(1) & (d == d[:, :1]).all(1) & ((n * n[:, :1]).sum(-1) > .95).all(1)
    x, y = np.meshgrid(np.arange(size) - (size - 1) / 2, np.arange(size) - (size - 1) / 2)
    a = np.stack([np.ones(size * size), x.ravel(), y.ravel()], 1)
    fit = a @ np.linalg.pinv(a)
    zi = 1 / np.maximum(z, 1e-6)
    level = np.abs(zi - zi @ fit.T).max(1) < 2e-3 * zi.max(1)
    even = np.abs(c - np.einsum("ij,njk->nik", fit, c)).max((1, 2)) < 1
    return np.repeat(one & level, size * size).mean(), np.repeat(one & level & even, size * size).mean()

def film(path):
    rows, weights = [], []
    for f, k, later in frames(path):
        if k is None: rows.append({"lit": 0.}); continue
        r = {}
        lit = (k["draw"] != 65535) & ((k["word"] & 256) != 0)
        r["shows something"] = (k["draw"] != 65535).mean()
        r["lit"] = lit.mean()
        r["author's material"] = (lit & ((k["word"] & 512) != 0)).mean()
        r["author's paint"] = (lit & ((k["word"] & 1024) != 0)).mean()
        r["images"] = (lit & ((k["word"] & 2048) != 0)).mean()
        r["copies"] = (lit & (k["draw"] == 65534)).mean()
        now_line, now = later[0]
        e = (now["lamps"][:, :3] + now["round"][:, :3]).astype(np.float32)
        c0 = code(.5 * e)
        got = {}
        for n, (line, l) in later.items():
            if line.get("none"): continue
            en = (l["lamps"][:, :3] + l["round"][:, :3]).astype(np.float32)
            still = np.ones(65536, bool)
            still[line["moved"]] = False; still[line["shaped"]] = False; still[line["gone"]] = False
            if f["copies_go"]: still[65534] = False
            lamps = np.allclose(np.array([q[2:] for q in line["lamps"]] or [0]), np.array([q[2:] for q in now_line["lamps"]] or [0]), rtol=1e-3, atol=1e-5) if len(line["lamps"]) == len(now_line["lamps"]) else False
            sky = np.allclose(line["round"], now_line["round"], rtol=1e-3, atol=1e-6)
            got[n] = dict(c=code(.5 * en), e=en, seen=l["seen"] != 0, rest=still[k["draw"]], lamps=lamps, sky=sky, shaped=np.isin(k["draw"], line["shaped"]) | (f["copies_go"] & (k["draw"] == 65534)))
        for n in sorted({abs(n) for n in got} - {0}):
            both = [got[s] for s in (-n, n) if s in got]
            if len(both) < 2: continue
            a, b = both
            rest = a["rest"] & b["rest"]
            r[f"±{n} at rest"] = (lit & rest).mean()
            r[f"±{n} at rest, lamps too"] = (lit & rest).mean() if a["lamps"] and b["lamps"] else 0.
            r[f"±{n} at rest, all light too"] = (lit & rest).mean() if a["lamps"] and b["lamps"] and a["sky"] and b["sky"] else 0.
            same = np.maximum(np.abs(a["c"] - c0).max(1), np.abs(b["c"] - c0).max(1)) < 1
            r[f"±{n} same light"] = (lit & same).mean()
            r[f"±{n} same light, of what rests"] = (lit & same & rest).mean()
            r[f"±{n} same light, of what moves"] = (lit & same & ~rest).mean()
            sa, sb = a["seen"], b["seen"]
            r[f"±{n} seen in neither"] = (lit & ~sa & ~sb).mean()
            r[f"±{n} seen in one"] = (lit & (sa ^ sb)).mean()
            mix = np.where((sa & sb)[:, None], (a["e"] + b["e"]) / 2, np.where(sa[:, None], a["e"], b["e"]))
            off = np.abs(code(.5 * mix) - c0).max(1)
            r[f"±{n} read right"] = (lit & (sa | sb) & (off < 1)).mean()
            # What a reader can tell: that the two agree. One that a single view shows is taken as it is.
            agree = np.where(sa & sb, np.abs(a["c"] - b["c"]).max(1) < 2, sa | sb)
            r[f"±{n} read, the two agree"] = (lit & agree & (sa | sb)).mean()
            r[f"±{n} read, the two agree, yet a step off"] = (lit & agree & (sa | sb) & (off >= 1)).mean()
            r[f"±{n} read, the two agree, yet 3 steps off"] = (lit & agree & (sa | sb) & (off >= 3)).mean()
            r[f"±{n} read, the two agree, of what moves"] = (lit & agree & (sa | sb) & ~rest).mean()
            r[f"±{n} changes its shape"] = (lit & (a["shaped"] | b["shaped"])).mean()
        # Lamps' part and the sky's, each by itself.
        normal, depth = unpack(k["normal"]), k["depth"]
        for size in (2, 4):
            one, even = cells(lit, e, normal, depth, k["draw"], size)
            r[f"{size}x{size} on one flat thing"], r[f"{size}x{size} even"] = one, even
            r[f"{size}x{size} even, lamps"] = cells(lit, now["lamps"][:, :3].astype(np.float32), normal, depth, k["draw"], size)[1]
            r[f"{size}x{size} even, sky"] = cells(lit, now["round"][:, :3].astype(np.float32), normal, depth, k["draw"], size)[1]
        r["edges (more than one surface)"] = (lit & ((k["word"] & 15) > 1)).mean()
        full = (now["open"][:, 0] > 0) & (np.abs(now["lamps"][:, :3] @ LUMA - now["open"][:, 0]) < .01 * now["open"][:, 0] + 1e-4)
        none = now["lamps"][:, :3] @ LUMA < .004 * np.maximum(now["open"][:, 0], 1e-6)
        r["lamps arrive whole"] = (lit & (now["open"][:, 0] > 0) & full).mean()
        r["lamps don't arrive"] = (lit & (now["open"][:, 0] > 0) & none & ~full).mean()
        r["faces no lamp"] = (lit & ~(now["open"][:, 0] > 0)).mean()
        r["lamps in part"] = (lit & (now["open"][:, 0] > 0) & ~none & ~full).mean()
        shine, mirror = now["lamps"][:, 3], now["round"][:, 3]
        lum = e @ LUMA
        gloss = np.abs(code(.5 * lum + shine) - code(.5 * lum)) >= 1
        r["highlight shows"] = (lit & gloss).mean()
        r["mirrors over a tenth"] = (lit & (mirror > .1)).mean()
        r["polished (rough under .35, or metal)"] = (lit & ((k["rough"] < .35 * 65535) | (k["metal"] > 32768))).mean()
        if 1 in later and not later[1][0].get("none"):
            go = np.linalg.norm(later[1][1]["px"] - k["px"], axis=1) / 2
            for px in (1, 2, 4, 8): r[f"goes over {px} px in the shutter"] = (lit & (go > px)).mean()
        rows.append(r)
    names = list(dict.fromkeys(n for r in rows for n in r))
    return {n: float(np.mean([r.get(n, 0.) for r in rows if n in r or r["lit"] == 0.])) for n in names} | {"frames": len(rows)}

if __name__ == "__main__":
    films = {p.split("/")[-1].removeprefix("lot-"): film(p) for p in sys.argv[1:]}
    json.dump(films, sys.stdout, indent=1)
    names = list(dict.fromkeys(n for f in films.values() for n in f))
    print("| % of the picture | " + " | ".join(films) + " |\n|---|" + "---:|" * len(films), file=sys.stderr)
    for n in names: print(f"| {n} | " + " | ".join(f"{100 * f.get(n, 0):.1f}" if n != "frames" else f"{f[n]}" for f in films.values()) + " |", file=sys.stderr)
