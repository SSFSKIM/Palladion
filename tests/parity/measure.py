"""The registered parity measurement (C3 composite, "Parity registration"; phase 1 spec A3).

How a position and a size are read from a rendered frame. The same procedure reads the
pinned Manim's frame and Palladion's, so what is compared is two readings, never a
reading and a model. numpy only.

A frame is 1920 x 1080, 8 bits a channel, sRGB-encoded, rows from the top. The scene's
frame is 8 units high: one pixel is 8/1080 units (`PIXEL`), and the unit point (x, y)
falls at pixel coordinates (960 + 135 x, 540 - 135 y), measured from the top-left corner
of the top-left pixel.

A quantity is the ink of one colour over a known background, optionally inside a window:

  coverage   A pixel that a shape of colour C covers by a fraction a, over background B,
             holds B + a (C - B) in encoded values (root I4: overlays blend in encoded
             values, as Manim does). So a pixel's coverage is its position along the
             line from B to C, and it counts only if it lies on that line within
             `RESIDUE` codes: a pixel that mixes in a third colour is not this ink. The
             composed set draws in the three primaries and white on black, where this
             is one channel's code over 255.
  plateau    the largest coverage in the window: the ink's opacity where the shape covers
             whole pixels. Coverage is divided by it, so a faded shape is located as an
             opaque one is. Below `MIN_PLATEAU` there is no reading.
  edges      The left edge lies in the first column that holds ink (normalised coverage
             above `FLOOR`), at the depth to which the ink enters it, read as the largest
             normalised coverage in that column; the other three alike. That is exact
             for a side parallel to the grid and within a tenth of a pixel where a round
             outline turns. A corner is read inside its tip, by up to half a pixel for a
             right angle and more for a sharper one, since a tip covers less of its
             pixel than it is deep. The reading is a continuous function of the picture
             and a shape moved by a pixel reads a pixel away, so two renderers that draw
             one corner read it alike: readings are compared with readings.
  box        centre and size from the four edges, in units. Ink narrower than
             `MIN_EXTENT` pixels either way has no reading.
  level      the median code, in the colour's brightest channel, over the ink's
             interior: the pixels that hold ink and whose eight neighbours all hold ink.
             What "a white shape at half opacity reads 128" is read from. The interior
             is chosen by place, never by brightness: one pixel at the right code must
             not pass a shape that is wrong. Ink too thin to have an interior has no
             level (None): its pixels are mostly edge.

Agreement (A3): two readings of the same registered frame agree when centre x, centre y,
width and height each differ by at most one pixel, `PIXEL` units (with an allowance for
rounding, a billionth of it, so that a shape moved by exactly one pixel agrees). A rate
function's value is read through the coordinate it animates, so the same bound holds on
that coordinate. A frame with an alpha channel must be opaque: the measurement is of
what is displayed.
"""
from __future__ import annotations

import struct
import zlib

import numpy as np

WIDTH, HEIGHT = 1920, 1080
FRAME_HEIGHT = 8.0
PIXEL = FRAME_HEIGHT / HEIGHT
PER_UNIT = HEIGHT / FRAME_HEIGHT
COLOURS = {"red": (255, 0, 0), "green": (0, 255, 0), "blue": (0, 0, 255), "white": (255, 255, 255)}
BLACK = (0, 0, 0)
RESIDUE = 2.5
FLOOR = 0.05
MIN_PLATEAU = 16 / 255
MIN_EXTENT = 3
TOLERANCE = PIXEL


def to_pixels(x: float, y: float) -> tuple[float, float]:
    return WIDTH / 2 + PER_UNIT * x, HEIGHT / 2 - PER_UNIT * y


def coverage(frame: np.ndarray, colour, background=BLACK) -> np.ndarray:
    """Coverage of `colour` per pixel, in [0, 1]. `frame` is (1080, 1920, 3 or 4) uint8;
    `colour` is a registered name or three codes, `background` three codes."""
    if frame.shape[:2] != (HEIGHT, WIDTH) or frame.dtype != np.uint8:
        raise ValueError(f"a parity frame is {WIDTH}x{HEIGHT} uint8, got {frame.shape} {frame.dtype}")
    if frame.shape[2] == 4 and int(frame[:, :, 3].min()) != 255:
        raise ValueError("a parity frame is opaque: its alpha channel is not 255 everywhere")
    b = np.asarray(background, dtype=np.float64)
    v = np.asarray(COLOURS.get(colour, colour) if isinstance(colour, str) else colour, dtype=np.float64) - b
    if not np.any(v):
        raise ValueError("a colour equal to the background has no ink")
    d = frame[:, :, :3].astype(np.float64) - b
    a = (d @ v) / (v @ v)
    off = np.abs(d - a[:, :, None] * v).max(axis=2)
    return np.where((off <= RESIDUE) & (a > 0), np.minimum(a, 1.0), 0.0)


def read(frame: np.ndarray, colour, window=None, background=BLACK) -> dict | None:
    """The box and level of `colour`'s ink, or None where it has none.

    `window` is (x0, y0, x1, y1) in units, any two opposite corners; only pixels whose
    centres lie inside it are read. Returns x, y (centre), width, height in units,
    plateau in [0, 1] and level in codes (None where the ink has no interior).
    """
    a = coverage(frame, colour, background)
    ox = oy = 0
    if window is not None:
        (px0, py0), (px1, py1) = to_pixels(window[0], window[1]), to_pixels(window[2], window[3])
        c0, c1 = sorted((int(np.ceil(px0 - 0.5)), int(np.ceil(px1 - 0.5))))
        r0, r1 = sorted((int(np.ceil(py0 - 0.5)), int(np.ceil(py1 - 0.5))))
        c0, c1 = (min(max(c, 0), WIDTH) for c in (c0, c1))
        r0, r1 = (min(max(r, 0), HEIGHT) for r in (r0, r1))
        a, ox, oy = a[r0:r1, c0:c1], c0, r0
    plateau = float(a.max()) if a.size else 0.0
    if plateau < MIN_PLATEAU:
        return None
    n = np.minimum(a / plateau, 1.0)
    # Crop to the ink: its first and last columns and rows are the ones the edges lie in.
    ys, xs = np.nonzero(n > FLOOR)
    n = n[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
    ox, oy = ox + int(xs.min()), oy + int(ys.min())
    h, w = n.shape
    if w < MIN_EXTENT or h < MIN_EXTENT:
        return None
    cols, rows = n.max(axis=0), n.max(axis=1)
    left, right = ox + 1.0 - cols[0], ox + w - 1.0 + cols[-1]
    top, bottom = oy + 1.0 - rows[0], oy + h - 1.0 + rows[-1]
    rgb = COLOURS.get(colour, colour) if isinstance(colour, str) else colour
    ch = int(np.argmax(np.abs(np.asarray(rgb, dtype=float) - np.asarray(background, dtype=float))))
    ink = np.pad(n > FLOOR, 1)
    inner = np.ones((h, w), dtype=bool)
    for dy in (0, 1, 2):
        for dx in (0, 1, 2):
            inner &= ink[dy:dy + h, dx:dx + w]
    codes = frame[oy:oy + h, ox:ox + w, ch][inner]
    return {
        "x": ((left + right) / 2 - WIDTH / 2) * PIXEL,
        "y": (HEIGHT / 2 - (top + bottom) / 2) * PIXEL,
        "width": (right - left) * PIXEL,
        "height": (bottom - top) * PIXEL,
        "plateau": plateau,
        "level": float(np.median(codes)) if codes.size else None,
    }


def agree(a: dict | None, b: dict | None, tolerance: float = TOLERANCE) -> bool:
    """A3's rule on two readings of one quantity at one frame."""
    if a is None or b is None:
        return a is None and b is None
    return all(abs(a[k] - b[k]) <= tolerance * (1 + 1e-9) for k in ("x", "y", "width", "height"))


def worst(a: dict, b: dict) -> float:
    """The largest of the four differences, in pixels."""
    return max(abs(a[k] - b[k]) for k in ("x", "y", "width", "height")) / PIXEL


def ink_box(subpaths, *, filled: bool, stroke_width: float = 0.0, samples: int = 96, miter_limit: float = 10.0,
            closed=None):
    """The box a path's ink occupies, from its geometry: (x0, y0, x1, y1) in units.

    What `read` returns for a frame, predicted from control points, so a reading can be
    checked against geometry that is known (Manim's own objects, or an evaluated package).
    `subpaths` are arrays of cubic control points, four per curve, in units;
    `stroke_width` is in units (Manim's w is w * 0.01). A stroke is offset half its width
    to either side, with the flat ends and mitred corners the default theme draws: a
    corner whose miter is longer than `miter_limit` half-widths is bevelled (Cairo's
    default limit, which the pinned Manim draws with, is 10). A subpath that ends where it
    starts is joined there, as the pinned Manim closes it; `closed`, one flag a subpath,
    says instead which are closed, for a renderer that closes a path only where it is told.
    """
    lo, hi = np.full(2, np.inf), np.full(2, -np.inf)

    def grow(points):
        nonlocal lo, hi
        points = np.asarray(points, dtype=float).reshape(-1, 2)
        lo, hi = np.minimum(lo, points.min(axis=0)), np.maximum(hi, points.max(axis=0))

    t = np.linspace(0.0, 1.0, samples + 1)[:, None]
    half = stroke_width / 2
    for index, sub in enumerate(subpaths):
        c = np.asarray(sub, dtype=float)[:, :2].reshape(-1, 4, 2)
        if not len(c):
            continue
        pts, tans = [], []
        for p0, p1, p2, p3 in c:
            pts.append((1 - t) ** 3 * p0 + 3 * (1 - t) ** 2 * t * p1 + 3 * (1 - t) * t ** 2 * p2 + t ** 3 * p3)
            d = 3 * (1 - t) ** 2 * (p1 - p0) + 6 * (1 - t) * t * (p2 - p1) + 3 * t ** 2 * (p3 - p2)
            # A handle that sits on its anchor leaves no derivative at that end: take the chord's.
            for i, alt in ((0, p2 - p0), (-1, p3 - p1)):
                if not np.any(np.abs(d[i]) > 1e-12):
                    d[i] = alt if np.any(np.abs(alt) > 1e-12) else p3 - p0
            tans.append(d)
        if filled or half == 0.0:
            grow(np.concatenate(pts))
        if half > 0.0:
            unit = [d / np.maximum(np.linalg.norm(d, axis=1, keepdims=True), 1e-300) for d in tans]
            for p, u in zip(pts, unit):
                normal = np.stack([-u[:, 1], u[:, 0]], axis=1) * half
                grow(p + normal)
                grow(p - normal)
            joined = bool(np.allclose(c[0, 0], c[-1, 3], atol=1e-6)) if closed is None else bool(closed[index])
            joins = [(i, i + 1) for i in range(len(c) - 1)] + ([(len(c) - 1, 0)] if joined else [])
            for i, j in joins:  # a mitred corner reaches past both offsets
                a, b = unit[i][-1], unit[j][0]
                cos = float(np.clip(a @ b, -1.0, 1.0))
                if cos > 1.0 - 1e-9 or cos < -1.0 + 1e-9:
                    continue
                # `a` and `b` are directions of travel, so the corner's inside angle is pi minus
                # the turn and the miter is 1 / sin(inside / 2) = sqrt(2 / (1 + cos)) half-widths
                # long. Past the limit the corner is bevelled.
                if np.sqrt(2.0 / (1.0 + cos)) > miter_limit:
                    continue
                turn = a[0] * b[1] - a[1] * b[0]
                na, nb = np.array([-a[1], a[0]]), np.array([-b[1], b[0]])
                out = -(na + nb) if turn > 0 else (na + nb)
                grow(c[i, 3] + out / (1.0 + cos) * half)
    return None if not np.all(np.isfinite(lo)) else (float(lo[0]), float(lo[1]), float(hi[0]), float(hi[1]))


def union(boxes):
    """The box around several (x0, y0, x1, y1), as centre and size: what `read` returns."""
    boxes = [b for b in boxes if b is not None]
    if not boxes:
        return None
    x0, y0 = min(b[0] for b in boxes), min(b[1] for b in boxes)
    x1, y1 = max(b[2] for b in boxes), max(b[3] for b in boxes)
    return {"x": (x0 + x1) / 2, "y": (y0 + y1) / 2, "width": x1 - x0, "height": y1 - y0}


def read_png(path) -> np.ndarray:
    """An 8-bit RGB or RGBA PNG, not interlaced, as (rows, columns, channels) uint8."""
    data = open(path, "rb").read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"{path}: not a PNG")
    pos, idat, head = 8, [], None
    while pos < len(data):
        length, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + length]
        pos += 12 + length
        if kind == b"IHDR":
            head = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            idat.append(body)
    w, h, depth, ctype, _, _, interlace = head
    if depth != 8 or ctype not in (2, 6) or interlace:
        raise ValueError(f"{path}: need 8-bit RGB or RGBA, not interlaced")
    n = 3 if ctype == 2 else 4
    raw = np.frombuffer(zlib.decompress(b"".join(idat)), dtype=np.uint8).reshape(h, 1 + w * n)
    out = np.zeros((h, w * n), dtype=np.uint8)
    for r in range(h):
        f, line = raw[r, 0], raw[r, 1:].astype(np.int32)
        up = out[r - 1].astype(np.int32) if r else np.zeros(w * n, dtype=np.int32)
        if f == 0:
            cur = line
        elif f == 2:
            cur = (line + up) & 255
        elif f == 1:
            cur = line.reshape(w, n).cumsum(axis=0).reshape(-1) & 255
        else:  # Average and Paeth depend on the pixel to the left: one pixel at a time
            cur = np.zeros(w * n, dtype=np.int32)
            for i in range(w * n):
                left = cur[i - n] if i >= n else 0
                if f == 3:
                    pred = (left + up[i]) >> 1
                else:
                    ul = up[i - n] if i >= n else 0
                    p = left + up[i] - ul
                    pa, pb, pc = abs(p - left), abs(p - up[i]), abs(p - ul)
                    pred = left if pa <= pb and pa <= pc else up[i] if pb <= pc else ul
                cur[i] = (line[i] + pred) & 255
        out[r] = cur
    return out.reshape(h, w, n)


def write_png(path, frame: np.ndarray) -> None:
    """Writes (rows, columns, 3 or 4) uint8 as a PNG with no filtering."""
    h, w, n = frame.shape
    raw = np.concatenate([np.zeros((h, 1), dtype=np.uint8), frame.reshape(h, w * n)], axis=1).tobytes()

    def chunk(kind: bytes, body: bytes) -> bytes:
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2 if n == 3 else 6, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))
