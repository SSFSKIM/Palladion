"""Two landings' pictures of one frame: what changed, whether it can be seen, and which is nearer to the exact picture.

Pictures are (height, width, 3) arrays of sRGB codes, 0 to 255; the exact one isn't rounded.

What can be seen is read from both pictures as light, averaged over a pixel and its neighbours (weights 1 2 1 each way,
which is about what an eye does with a 1080p picture that fills a third of its view), as the colour difference CIEDE2000.
At `NEAR`, 2, a side-by-side look finds it: 5 to 6 codes of a grey surface, 10 along a line one pixel wide, 25 in a single
pixel. Over squares of 32 pixels half a unit is enough (`BROAD`): a surface that is 1.5 codes lighter than before.

What this misses: a change below both in every place, however much of the picture has it; how a picture's faults move from
one frame to the next, since each frame is read alone; and all of a frame whose exact picture isn't drawn.
"""
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "cpp/media/tests"))
from output_check import ciede2000, lab, srgb_light, to_xyz  # noqa: E402

NEAR, BROAD, SQUARE = 2.0, 0.5, 32
LUMA = np.array([.2126, .7152, .0722])
XYZ = to_xyz("bt709").T


def light(codes: np.ndarray) -> np.ndarray:
    return srgb_light(np.clip(codes / 255, 0, 1))


def pooled(v: np.ndarray) -> np.ndarray:
    """Each pixel's mean with its neighbours, weighted 1 2 1 each way."""
    for axis in (0, 1):
        p = np.pad(v, [(1, 1) if a == axis else (0, 0) for a in range(3)], mode="edge")
        n = v.shape[axis]
        cut = [np.take(p, range(k, k + n), axis) for k in range(3)]
        v = (cut[0] + 2 * cut[1] + cut[2]) / 4
    return v


def squares(v: np.ndarray) -> np.ndarray:
    """The means of whole squares; what is left over at the right and below goes with the last ones."""
    h, w = (max(1, n // SQUARE) for n in v.shape[:2])
    rows = np.add.reduceat(v, np.arange(h) * SQUARE, axis=0)
    sums = np.add.reduceat(rows, np.arange(w) * SQUARE, axis=1)
    many = np.multiply.outer(np.diff([*np.arange(h) * SQUARE, v.shape[0]]), np.diff([*np.arange(w) * SQUARE, v.shape[1]]))
    return sums / many[..., None]


def apart(a: np.ndarray, b: np.ndarray) -> np.ndarray:
    """The colour difference of two pictures of light."""
    shape = a.shape[:2]
    return ciede2000(*(lab(x.reshape(-1, 3) @ XYZ) for x in (a, b))).reshape(shape)


def changed_box(before: np.ndarray, after: np.ndarray) -> tuple[int, int, int, int] | None:
    """x0, y0, x1, y1 around every changed pixel."""
    ys, xs = np.nonzero((before != after).any(-1))
    return (int(xs.min()), int(ys.min()), int(xs.max()) + 1, int(ys.max()) + 1) if len(ys) else None


def around(box, shape, more: int = 1) -> tuple[slice, slice]:
    """A box grown to whole squares and by `more` of them, within the picture."""
    x0, y0, x1, y1 = box
    grow = more * SQUARE
    y0, x0 = (max(0, v // SQUARE * SQUARE - grow) for v in (y0, x0))
    y1, x1 = (min(n, -(-v // SQUARE) * SQUARE + grow) for v, n in ((y1, shape[0]), (x1, shape[1])))
    return slice(y0, y1), slice(x0, x1)


def change(before: np.ndarray, after: np.ndarray) -> dict:
    """What differs between two landings' frames: how many pixels, by how many codes, whether it shows, and where most.
    `brighter`: how far the mean brightness of the whole frame moved, in codes."""
    d = after.astype(np.int16) - before
    most = np.abs(d).max(-1)
    box = changed_box(before, after)
    if box is None:
        return {"pixels": 0}
    at = around(box, before.shape)
    a, b = light(before[at]), light(after[at])
    shows = apart(pooled(a), pooled(b))
    y, x = np.unravel_index(int(pooled(most[at][..., None].astype(float))[..., 0].argmax()), shows.shape)
    return {"pixels": int((most > 0).sum()), "largest": int(most.max()), "mean": round(float(most[most > 0].mean()), 2),
            "signed": [round(float(v), 3) for v in d[most > 0].mean(0)],
            "brighter": round(float(d.reshape(-1, 3).mean(0) @ LUMA), 3), "box": list(box),
            "at": [int(x) + at[1].start, int(y) + at[0].start], "shown": int((shows > NEAR).sum()),
            "shows_most": round(float(shows.max()), 2)}


def judge(before: np.ndarray, after: np.ndarray, exact: np.ndarray) -> dict:
    """Which of two pictures is nearer to the exact one. `worse` and `better` count the pixels (and the squares) where one is
    visibly off and the other is not, or is by half as much less; the RMS is over the whole picture, in codes."""
    ok = np.isfinite(exact).all(-1)
    rms = [float(np.sqrt(np.mean((p[ok] - exact[ok]) ** 2))) for p in (before.astype(float), after.astype(float))]
    out = {"rms": [round(v, 3) for v in rms], "worse": 0, "better": 0, "worse_squares": 0, "better_squares": 0}
    box = changed_box(before, after)
    if box is None:
        return out
    at = around(box, before.shape)
    e = np.where(ok[at][..., None], exact[at], after[at])
    a, b, e = light(before[at]), light(after[at]), light(e)
    for how, limit, word in ((pooled, NEAR, ""), (squares, BROAD, "_squares")):
        was, now = apart(how(a), how(e)), apart(how(b), how(e))
        worse = (now > limit) & (now > was + limit / 2)
        better = (was > limit) & (was > now + limit / 2)
        out["worse" + word], out["better" + word] = int(worse.sum()), int(better.sum())
        if not word:
            y, x = np.unravel_index(int((now - was).argmax()), now.shape)
            out["worst"] = {"at": [int(x) + at[1].start, int(y) + at[0].start], "was": round(float(was[y, x]), 2),
                            "is": round(float(now[y, x]), 2)}
    return out


def off(picture: np.ndarray, exact: np.ndarray) -> dict:
    """How far one picture is from the exact one: the RMS in codes, and in how many pixels it can be seen."""
    ok = np.isfinite(exact).all(-1)
    e = np.where(ok[..., None], exact, picture)
    return {"rms": round(float(np.sqrt(np.mean((picture[ok] - exact[ok]) ** 2))), 3),
            "pixels": int((apart(pooled(light(picture.astype(float))), pooled(light(e))) > NEAR).sum())}


def word(j: dict) -> str:
    """One verdict in words: `clearly further` alone fails a landing."""
    if j["worse"] >= FEW or j["worse_squares"]:
        return "clearly further"
    was, now = j["rms"]
    if abs(now - was) < .005:
        return "as near"
    return "nearer" if now < was else "a little further"


FEW = 4  # pixels: fewer places than this are the corners where several edges meet in one pixel


def close(before: np.ndarray, after: np.ndarray, exact: np.ndarray | None, at, wide: int = 160, high: int = 90, zoom: int = 3) -> np.ndarray:
    """The place `at` enlarged: before, after, their difference about mid grey (16 grey steps a code), and the exact picture."""
    h, w = before.shape[:2]
    x, y = min(max(0, at[0] - wide // 2), max(0, w - wide)), min(max(0, at[1] - high // 2), max(0, h - high))
    part = (slice(y, y + high), slice(x, x + wide))
    shown = [before[part], after[part], difference(before[part], after[part])]
    if exact is not None:
        shown.append(np.floor(np.clip(np.nan_to_num(exact[part]), 0, 255) + .5).astype(np.uint8))
    gap = np.full((shown[0].shape[0] * zoom, 6, 3), 255, np.uint8)
    row = []
    for p in shown:
        row += [np.repeat(np.repeat(p, zoom, 0), zoom, 1), gap]
    return np.concatenate(row[:-1], axis=1)


def difference(before: np.ndarray, after: np.ndarray) -> np.ndarray:
    return np.clip(128 + 16 * (after.astype(np.int16) - before), 0, 255).astype(np.uint8)


def sheet(rows: list[tuple[str, np.ndarray, np.ndarray]]) -> np.ndarray:
    """Frames under one another, each before, after and the difference, 640 wide, below a line of words."""
    out = []
    for said, before, after in rows:
        cells = [small(p) for p in (before, after, difference(before, after))]
        gap = np.full((cells[0].shape[0], 6, 3), 255, np.uint8)
        row = np.concatenate([cells[0], gap, cells[1], gap, cells[2]], axis=1)
        out += [np.repeat(caption(said, row.shape[1])[..., None], 3, 2), row]
    wide = max(p.shape[1] for p in out)
    return np.concatenate([np.pad(p, ((0, 0), (0, wide - p.shape[1]), (0, 0)), constant_values=255) for p in out])


def small(p: np.ndarray) -> np.ndarray:
    by = max(1, p.shape[1] // 640)
    h, w = p.shape[0] // by, p.shape[1] // by
    return (p[:h * by, :w * by].reshape(h, by, w, by, 3).mean((1, 3)) + .5).astype(np.uint8)


def caption(text: str, wide: int) -> np.ndarray:
    """A line of capitals, black on white, 14 pixels high: these machines' Python has nothing that draws letters."""
    columns = [c for ch in text.upper() for c in (*bytes.fromhex(LETTERS.get(ch, "0000000000")), 0)]
    line = np.array([[c >> y & 1 for c in columns] for y in range(7)], bool).repeat(2, 0).repeat(2, 1)[:, :wide - 8]
    out = np.full((26, wide), 255, np.uint8)
    out[6:20, 4:4 + line.shape[1]][line] = 0
    return out


# Each letter's five columns, the lowest bit at the top.
LETTERS = dict(zip("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789+-.,:_/", """
7e1111117e 7f49494936 3e41414122 7f4141221c 7f49494941 7f09090901 3e4149497a 7f0808087f 00417f4100 2040413f01 7f08142241
7f40404040 7f020c027f 7f0408107f 3e4141413e 7f09090906 3e4151215e 7f09192946 4649494931 01017f0101 3f4040403f 1f2040201f
3f4038403f 6314081463 0708700807 6151494543 3e5149453e 00427f4000 4261514946 2141454b31 1814127f10 2745454539 3c4a494930
0171090503 3649494936 064949291e 08083e0808 0808080808 0060600000 0050300000 0036360000 4040404040 2010080402""".split()))
