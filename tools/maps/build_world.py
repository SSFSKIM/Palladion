"""Makes the file of borders that `P.WorldMap` reads, `python/palladion/maps/data/world.npz`, from Natural Earth.

    python3 tools/maps/build_world.py <directory of Natural Earth's geojson files> [out.npz]

Natural Earth 5.1.2 (naturalearthdata.com, public domain), from github.com/nvkelso/natural-earth-vector, tag v5.1.2,
`geojson/`: the files that `FILES` names, whose SHA-256 it checks.

What is kept, and why so:

- **Pieces, not countries.** The land is cut wherever anybody's border runs: Crimea, the Golan Heights and Dokdo are pieces of
  their own, and a table says to which country each belongs in the eyes of each of 31 countries. A country is put together
  when it is asked for.
- **Border lines, not outlines.** Each line between two pieces, or between one and the sea, is there once. So neighbours
  can't part when they are made simpler, and a border is drawn once.
- **Detail as a number at each point:** the largest error, in radii of the Earth, at which the point can't be left out
  (Douglas and Peucker). A coarser outline is the same points with fewer of them.
- The cuts that the source makes at 180 degrees and at the south pole are gone, so a map may be cut anywhere.
"""

from __future__ import annotations

import hashlib
import json
import sys
from pathlib import Path

import numpy as np

FILES = {
    "ne_10m_admin_0_scale_rank_minor_islands": "33894061cb11124bcb14b998a7b92b5b60cf4fbf4cdf215829880589d0984c1b",
    "ne_10m_admin_0_disputed_areas": "9cafef8b7dfb6b164dc58f218f981f4ace9f716f6c03795d4c62d1ac9f3d50f5",
    "ne_10m_admin_0_countries": "239eec57ac17f100a11e2536cffc56752c318b50ae765b0918ff7aab4ce8f255",
    "ne_10m_admin_0_boundary_lines_land": "74d9c16229c095fde65943a9919e337682f044bcebccb120764f38edf3b70f4a",
    "ne_50m_lakes": "d350b75978b26fe839b797c2c529b2fb8f47fb3983c03f4964e36d5df9378a52",
    "ne_50m_rivers_lake_centerlines": "f286e0ce978fde999ca2d7a78c764be08542e19b63cded52b05c12d5173ccc51",
    "ne_10m_populated_places": "9b8e3de09048ef00dfc70357dbb9fa324493f214b5e0ae4daf1aa79a8d10116b",
}
UNIT = 1e-4                  # degrees: 11 m
FINEST = 3.7e-5              # radii: what a point must matter to be kept, 240 m
STEP = 1.09                  # a point's detail is FINEST * STEP ** code
TURN = round(360 / UNIT)
WORLDS = ("AR", "BD", "BR", "CN", "DE", "EG", "ES", "FR", "GB", "GR", "ID", "IL", "IN", "IT", "JP", "KO", "MA", "NL", "NP",
          "PK", "PL", "PS", "PT", "RU", "SA", "SE", "TR", "TW", "UA", "US", "VN")
TONGUES = ("AR", "BN", "DE", "EN", "ES", "FA", "FR", "EL", "HE", "HI", "HU", "ID", "IT", "JA", "KO", "NL", "PL", "PT", "RU",
           "SV", "TR", "UK", "UR", "VI", "ZH", "ZHT")


def features(folder: Path, name: str) -> list[tuple[dict, dict]]:
    raw = (folder / f"{name}.geojson").read_bytes()
    want, got = FILES[name], hashlib.sha256(raw).hexdigest()
    if want and want != got:
        raise SystemExit(f"{name}.geojson has SHA-256 {got}, not {want}: it is not Natural Earth 5.1.2's")
    return [({k.upper(): v for k, v in f["properties"].items()}, f["geometry"]) for f in json.loads(raw)["features"]
            if f["geometry"]]


def parts(g: dict) -> list:
    """The rings of an area, or the lines of a line."""
    kind, c = g["type"], g["coordinates"]
    return {"Polygon": lambda: c, "MultiPolygon": lambda: [r for p in c for r in p], "LineString": lambda: [c],
            "MultiLineString": lambda: c}[kind]()


def whole(ring) -> np.ndarray:
    """Its points in units, none twice in a row."""
    a = np.round(np.asarray(ring, dtype=float)[:, :2] / UNIT).astype(np.int64)
    return a[np.r_[True, np.any(a[1:] != a[:-1], axis=1)]]


def met(rings: list[np.ndarray]) -> list[np.ndarray]:
    """Rings whose points on the source's cut at 180 degrees have the same latitudes on both sides: it has them up to 160 m
    apart."""
    half = TURN // 2
    y = np.unique(np.concatenate([r[np.abs(r[:, 0]) == half, 1] for r in rings]))
    first = np.maximum.accumulate(np.where(np.r_[True, np.diff(y) > 20], np.arange(len(y)), 0))
    out = []
    for r in rings:
        r = r.copy()
        on = np.abs(r[:, 0]) == half
        r[on, 1] = y[first[np.searchsorted(y, r[on, 1])]]
        out.append(r[np.r_[True, np.any(r[1:] != r[:-1], axis=1)]])
    return out


def key(p) -> tuple[int, int]:
    """A place, the same on both sides of 180 degrees."""
    return (int(p[0]) % TURN, int(p[1]))


def denser(a: np.ndarray) -> np.ndarray:
    """No two neighbours farther apart than what bends by less than FINEST on the ball: a border along a parallel is a
    curve there, and its two ends alone don't say so."""
    d = np.diff(a, axis=0)
    n = np.maximum(1, np.ceil(np.hypot(*d.T) * (UNIT * np.pi / 180) / np.sqrt(8 * FINEST))).astype(int)
    if n.max(initial=1) == 1:
        return a
    at = np.repeat(np.arange(len(n)), n)
    share = np.concatenate([np.arange(k) / k for k in n])
    return np.concatenate([np.round(a[at] + d[at] * share[:, None]).astype(a.dtype), a[-1:]])


def detail(a: np.ndarray) -> np.ndarray:
    """For each point of a line, the largest error at which it is still needed, how far it lies from the straight way
    between its neighbours in the coarser line, in space: the ball's own bend counts as any other. Infinite at the ends."""
    out = np.zeros(len(a))
    out[[0, -1]] = np.inf
    x, y = (a * (UNIT * np.pi / 180)).T
    p = np.stack([np.cos(y) * np.cos(x), np.cos(y) * np.sin(x), np.sin(y)], axis=1)
    stack = [(0, len(a) - 1, np.inf)]
    while stack:
        i, j, limit = stack.pop()
        if j - i < 2:
            continue
        q, r, s = p[i + 1:j], p[i], p[j] - p[i]
        n = float(s @ s)
        t = np.clip((q - r) @ s / n, 0, 1) if n > 0 else np.zeros(len(q))
        e = np.linalg.norm(q - r - t[:, None] * s, axis=1)
        k = int(e.argmax())
        out[i + 1 + k] = m = min(float(e[k]), limit)
        stack += [(i, i + 1 + k, m), (i + 1 + k, j, m)]
    return out


def lines_of(pieces: list[tuple[int, np.ndarray]]):
    """The lines between pieces: (left piece, right piece or -1, points), each once, cut where three meet."""
    edge: dict[tuple, int] = {}
    for who, r in pieces:
        k = [key(p) for p in r]
        for a, b in zip(k, k[1:]):
            edge[a, b] = who
    south = round(-90 / UNIT) + 2
    half = TURN // 2

    def sides(a, b):
        if a[1] <= south and b[1] <= south:
            return None                              # the pole's own line
        if a[0] == b[0] == half and (abs(a[1]) < round(75 / UNIT) or a[1] < 0):
            return None                              # the source's cut at 180 degrees
        left, right = edge.get((a, b), -1), edge.get((b, a), -1)
        return None if left == right else (left, right)

    ways: dict[tuple, set] = {}
    inner = set()                                    # where a line begins that an area is cut by in the source alone
    for (a, b) in edge:
        if not (s := sides(a, b)):
            inner |= {a, b}
        else:
            mark = frozenset(s)
            ways.setdefault(a, set()).add((b, mark))
            ways.setdefault(b, set()).add((a, mark))
    ends = {p for p, w in ways.items() if len(w) != 2 or len({m for _, m in w}) != 1} | inner

    out, done = [], set()
    for who, r in pieces:
        k = [key(p) for p in r[:-1]]
        n = len(k)
        if n < 3:
            continue
        use = [sides(k[i], k[(i + 1) % n]) for i in range(n)]
        cut = [i for i in range(n) if k[i] in ends or use[i] is None or use[i - 1] is None]
        start = cut[0] if cut else min(range(n), key=lambda i: k[i])
        i = 0
        while i < n:
            at = (start + i) % n
            if use[at] is None:
                i += 1
                continue
            j = i + 1
            while j < n and not (k[(start + j) % n] in ends or use[(start + j) % n] is None):
                j += 1
            line = [k[(start + q) % n] for q in range(i, j + 1)]
            i = j
            name = min((line[0], line[1], line[-1]), (line[-1], line[-2], line[0]))
            if name in done:
                continue
            done.add(name)
            left, right = use[at]
            p = np.array(line, dtype=np.int64)
            step = np.diff(p[:, 0])
            p[1:, 0] = p[0, 0] + np.cumsum((step + half) % TURN - half)
            out.append((left, right, p))
    return joined(out)


def joined(lines):
    """Lines between the same two areas that go on in each other, where no other line meets them, made one."""
    at: dict[tuple, set] = {}
    lines = dict(enumerate(lines))
    for i, (_, _, p) in lines.items():
        for q in (p[0], p[-1]):
            at.setdefault(key(q), set()).add(i)
    closed = {i for i, (_, _, p) in lines.items() if key(p[0]) == key(p[-1])}
    for here, who in at.items():
        if len(who) != 2 or who & closed:
            continue
        i, j = who
        (a, b, p), (c, d, q) = lines[i], lines[j]
        if {a, b} != {c, d}:
            continue
        if key(p[-1]) != here:
            a, b, p = b, a, p[::-1]
        if key(q[0]) != here:
            c, d, q = d, c, q[::-1]
        if (a, b) != (c, d):
            continue
        p = np.concatenate([p, q[1:] + [round((p[-1, 0] - q[0, 0]) / TURN) * TURN, 0]])
        lines[i] = a, b, p
        del lines[j]
        end = key(p[-1])
        at[end] = {i if k == j else k for k in at[end]}
        if key(p[0]) == end:
            closed.add(i)
    return list(lines.values())


def pack(lines: list[np.ndarray], closed_too: bool = True) -> dict[str, np.ndarray]:
    """Points one line after another: the first of each as it is, the others by their step from the one before; how many
    each line has; and each point's detail."""
    steps, codes, counts, firsts = [], [], [], []
    for p in map(denser, lines):
        d = detail(p)
        keep = d >= FINEST
        p, d = p[keep], d[keep]
        firsts.append(p[0])
        steps.append(np.diff(p, axis=0))
        with np.errstate(divide="ignore"):
            codes.append(np.clip(np.floor(np.log(d / FINEST) / np.log(STEP)), 0, 255).astype(np.uint8))
        counts.append(len(p))
    s = np.concatenate(steps)
    big = np.abs(s).max() >= 2**15
    return dict(first=np.array(firsts, np.int32), x=s[:, 0].astype(np.int32 if big else np.int16),
                y=s[:, 1].astype(np.int32 if big else np.int16), detail=np.concatenate(codes), count=np.array(counts, np.int32))


def names(p: dict) -> list[str]:
    return [(p.get(f"NAME_{t}") or "").strip() for t in TONGUES]


def main(folder: Path, out: Path) -> None:
    ids: dict[str, int] = {}
    pieces, owner = [], []
    for p, g in features(folder, "ne_10m_admin_0_scale_rank_minor_islands"):
        name = p["SR_BRK_A3"]
        if name not in ids:
            ids[name] = len(ids)
            owner.append(p["SR_ADM0_A3"])
        pieces += [(ids[name], whole(r)) for r in parts(g)]
    pieces = [(w, r) for w, r in zip([w for w, _ in pieces], met([r for _, r in pieces])) if len(r) > 3]
    views = {w: list(owner) for w in WORLDS}
    about = {}
    for p, _ in features(folder, "ne_10m_admin_0_disputed_areas"):
        k = p["BRK_A3"]
        if k in ids:
            about[k] = dict(name=p["BRK_NAME"].strip("﻿"), type=p["TYPE"], names=names(p))
            for w in WORLDS:
                views[w][ids[k]] = p[f"ADM0_A3_{w}"]
        else:
            print("no piece for", k, p["BRK_NAME"])

    lines = lines_of(pieces)
    kinds = {}
    for p, g in features(folder, "ne_10m_admin_0_boundary_lines_land"):
        for r in parts(g):
            for a in whole(r):
                kinds.setdefault(key(a), set()).add(p["FEATURECLA"])
    word = {"Disputed (please verify)": 1, "Line of control (please verify)": 2, "Indefinite (please verify)": 1,
            "Indeterminant frontier": 1, "Unrecognized": 1}

    def kind(p) -> int:
        votes = [k for a in p[1:-1] or p for k in kinds.get(key(a), ())]
        return max((word.get(v, 0) for v in {max(set(votes), key=votes.count)}), default=0) if votes else 0

    table = {f"land_{k}": v for k, v in pack([p for _, _, p in lines]).items()}
    table["land_left"] = np.array([a for a, _, _ in lines], np.int16)
    table["land_right"] = np.array([b for _, b, _ in lines], np.int16)
    table["land_kind"] = np.array([kind(list(p)) if b >= 0 and a >= 0 else 0 for a, b, p in lines], np.uint8)

    lakes = [(p, whole(r)) for p, g in features(folder, "ne_50m_lakes") for r in parts(g)]
    table |= {f"lake_{k}": v for k, v in pack([r for _, r in lakes]).items()}
    rivers = [(p, whole(r)) for p, g in features(folder, "ne_50m_rivers_lake_centerlines") for r in parts(g)]
    rivers = [(p, r) for p, r in rivers if len(r) > 1]
    table |= {f"river_{k}": v for k, v in pack([r for _, r in rivers]).items()}
    table["river_rank"] = np.array([p["SCALERANK"] for p, _ in rivers], np.uint8)

    countries = {}
    for p, _ in features(folder, "ne_10m_admin_0_countries"):
        countries[p["ADM0_A3"]] = dict(
            name=p["NAME_EN"] or p["NAME"], short=p["NAME"], long=p["NAME_LONG"], names=names(p),
            iso=[x for x in (p["ISO_A2_EH"], p["ISO_A3_EH"]) if x and x != "-99"], continent=p["CONTINENT"],
            region=p["SUBREGION"], type=p["TYPE"], sovereign=p["SOV_A3"], people=int(p["POP_EST"] or 0),
            label=[round(p["LABEL_X"], 2), round(p["LABEL_Y"], 2)], rank=p["LABELRANK"], tint=p["MAPCOLOR9"])
    places = []
    for p, g in features(folder, "ne_10m_populated_places"):
        x, y = g["coordinates"][:2]
        own = names(p)
        places.append([p["NAME"], p["ADM0_A3"], round(x, 4), round(y, 4), int(p["POP_MAX"] or 0), p["SCALERANK"],
                       1 if "capital" in p["FEATURECLA"] and "Admin-0" in p["FEATURECLA"] else 0,
                       [("" if t == p["NAME"] else t) for t in own]])
    text = dict(source="Natural Earth 5.1.2, public domain", tongues=TONGUES, pieces=list(ids), owner=owner, views=views, about=about,
                countries=countries, places=places)
    table["text"] = np.frombuffer(json.dumps(text, ensure_ascii=False, separators=(",", ":")).encode(), np.uint8)
    out.parent.mkdir(parents=True, exist_ok=True)
    np.savez_compressed(out, **table)
    print(f"{len(ids)} pieces, {len(lines)} lines, {sum(table['land_count'])} points of land; {out.stat().st_size / 1e6:.2f} MB")
    import zipfile
    for i in zipfile.ZipFile(out).infolist():
        if i.compress_size > 20000: print(f"  {i.filename} {i.compress_size / 1e3:.0f} kB")


if __name__ == "__main__":
    main(Path(sys.argv[1]), Path(sys.argv[2]) if len(sys.argv) > 2 else
         Path(__file__).resolve().parents[2] / "python/palladion/maps/data/world.npz")
