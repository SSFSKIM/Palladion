"""compare.py WORK SUITE: our pictures of the resvg suite's gradients, clips, masks, groups and plain filters against
resvg's (run.sh makes both).

WORK/<side>/<folder>/ holds <name>.draws, ours/<name>.pam and resvg/<name>.pam. A picture passes when

  * away from edges at most 20 pixels are more than 2 codes of 255 off in a premultiplied channel, and
  * at edges, where resvg's 3x3 neighbourhood spans more than 2 codes, at most 0.1% of the picture is more than 64 off.

A file passes at both sizes. One that needs what we don't draw (a note `outside`) isn't counted.

For a list without groups, blends and filters there is a third picture, `exact`: every draw's colour at each pixel's
centre in binary64, from the same list of draws. The last columns hold both to it, away from the shapes' edges: the most that
each is off it where it is smooth over the pixel and its neighbours, and, where a hard or a sharp stop crosses a pixel
or its neighbours, the most that ours is off its mean over the pixel (resvg takes the centre's colour there).

  compare.py WORK SUITE --at CATEGORY/FOLDER/NAME SIDE X Y ...    ours, resvg's and the exact values at pixels
"""
import os
import sys
from multiprocessing import Pool
from pathlib import Path

import numpy as np

FOLDERS = {
    **{f"paint-servers/{f}": least for f, least in
       {"linearGradient": .9, "radialGradient": .9, "stop": 0, "stop-color": 0, "stop-opacity": 0}.items()},
    **{f"masking/{f}": least for f, least in {"clip": 0, "clip-rule": 0, "clipPath": .9, "mask": .9}.items()},
    **{f"painting/{f}": 0 for f in ("isolation", "mix-blend-mode", "opacity")},
    **{f"structure/{f}": 0 for f in ("a", "defs", "g", "style", "style-attribute", "svg", "switch", "symbol",
                                     "systemLanguage", "transform", "transform-origin", "use")},
    # Those that come down to draws and groups. Not feColorMatrix: resvg takes colours to linear light and back in 8 bits.
    **{f"filters/{f}": 0 for f in ("feComposite", "feFlood", "feImage", "feOffset", "filter")},
}
SIDES = ("600", "0")


def pam(path):
    data = path.read_bytes()
    head, body = data.split(b"ENDHDR\n", 1)
    words = head.split()
    w, h = (int(words[words.index(k) + 1]) for k in (b"WIDTH", b"HEIGHT"))
    return np.frombuffer(body, np.uint8).reshape(h, w, 4).astype(int)


class Draw:
    """One draw of a list, drawn without antialiasing at any points."""

    def __init__(self):
        self.stroke, self.paint = None, None

    def parse(self, line):
        what, *words = line.split()
        if what == "path":
            self.lines, words = [], iter(words[1:])
            point = lambda: np.array([float(next(words)), float(next(words))])
            for verb in words:
                if verb == "M":
                    self.lines.append([point()])
                elif verb == "Z":
                    self.lines[-1].append(self.lines[-1][0])
                    self.lines.append([self.lines[-1][0]])
                else:
                    p = [self.lines[-1][-1]] + [point() for _ in range("LQC".index(verb) + 1)]
                    n = 1 if verb == "L" else 200
                    for t in np.arange(1, n + 1) / n:
                        q = p
                        while len(q) > 1:
                            q = [a + (b - a) * t for a, b in zip(q, q[1:])]
                        self.lines[-1].append(q[0])
        elif what in ("to", "stroke"):
            setattr(self, what, float(words[0]) if what == "stroke" else affine(words))
        elif what in ("rule", "opacity"):
            setattr(self, what, words[0] if what == "rule" else float(words[0]))
        else:
            self.paint = [what] + words

    def covers(self, x, y):
        winding, near = np.zeros(x.shape, int), np.full(x.shape, np.inf)
        for line in self.lines:
            if len(line) < 2:
                continue
            p = np.array(line) @ self.to[0].T + self.to[1]
            ends = list(zip(p, p[1:]))
            if self.stroke is not None:
                # Butt ends, and mitres that are right for the right angles which the suite has; a curve's joints are round.
                half, last = self.stroke / 2, len(ends) - 1
                long = [np.hypot(*(b - a)) for a, b in ends]
                way = [(b - a) / max(l, 1e-30) for (a, b), l in zip(ends, long)]
                shut = np.allclose(p[0], p[-1])
                sharp = lambda k: way[k - 1] @ way[k % len(ends)] < .7
                for k, (a, b) in enumerate(ends):
                    along, across = (x - a[0]) * way[k][0] + (y - a[1]) * way[k][1], (y - a[1]) * way[k][0] - (x - a[0]) * way[k][1]
                    away = np.abs(across)
                    for beyond, free, turn in ((-along, not shut and k == 0, k), (along - long[k], not shut and k == last, k + 1)):
                        if free or sharp(turn):
                            away = np.where(beyond > (0 if free else half), np.inf, away)
                        else:
                            away = np.where(beyond > 0, np.hypot(beyond, across), away)
                    near = np.minimum(near, away)
                continue
            for a, b in ends + [(p[-1], p[0])]:
                if a[1] == b[1]:
                    continue
                at = a[0] + (y - a[1]) * (b[0] - a[0]) / (b[1] - a[1])
                up = b[1] > a[1]
                inside = (y >= min(a[1], b[1])) & (y < max(a[1], b[1])) & (x > at)
                winding += np.where(inside, 1 if up else -1, 0)
        if self.stroke is not None:
            return near < self.stroke / 2
        return winding % 2 != 0 if self.rule == "evenodd" else winding != 0

    def color(self, x, y):
        """Premultiplied, 0 to 1."""
        kind, *words = self.paint
        if kind == "color":
            c = np.broadcast_to([*map(float, words), 1.], x.shape + (4,))
        else:
            spread, space, *v = words
            v = list(map(float, v))
            m = affine(v[:6])
            back = np.linalg.inv(self.to[0] @ m[0])
            q = np.stack([x, y], -1) - (self.to[0] @ m[1] + self.to[1])
            qx, qy = (back[0, 0] * q[..., 0] + back[0, 1] * q[..., 1]), (back[1, 0] * q[..., 0] + back[1, 1] * q[..., 1])
            x0, y0, r0, x1, y1, r1 = v[6:12]
            dx, dy, dr = x1 - x0, y1 - y0, r1 - r0
            px, py = qx - x0, qy - y0
            shown = np.ones(x.shape, bool)
            if kind == "linear":
                t = (px * dx + py * dy) / (dx * dx + dy * dy)
            else:  # the larger t of the circles through the point whose radius isn't negative
                a, b, c = dx * dx + dy * dy - dr * dr, px * dx + py * dy + r0 * dr, px * px + py * py - r0 * r0
                with np.errstate(all="ignore"):
                    if abs(a) < 1e-12 * (dx * dx + dy * dy + dr * dr):
                        t = c / (2 * b)
                        shown = r0 + t * dr >= 0
                    else:
                        root = np.sqrt(b * b - a * c)
                        hi, lo = np.maximum((b + root) / a, (b - root) / a), np.minimum((b + root) / a, (b - root) / a)
                        t = np.where(r0 + hi * dr >= 0, hi, lo)
                        shown = (b * b - a * c >= 0) & (r0 + t * dr >= 0)
                t = np.where(shown, t, 0)
            if spread == "repeat":
                t = t - np.floor(t)
            elif spread == "reflect":
                t = 1 - np.abs(t - 2 * np.floor(t / 2) - 1)
            stops = np.array(v[13:]).reshape(-1, 5)
            if space == "linear":
                stops[:, 1:4] = np.where(stops[:, 1:4] <= .04045, stops[:, 1:4] / 12.92, ((stops[:, 1:4] + .055) / 1.055) ** 2.4)
            i = np.searchsorted(stops[:, 0], t, "right")
            a, b = stops[np.maximum(i - 1, 0)], stops[np.minimum(i, len(stops) - 1)]
            wide = b[..., 0] - a[..., 0]
            f = np.where(wide > 0, (t - a[..., 0]) / np.where(wide > 0, wide, 1), 0)[..., None]
            c = a[..., 1:] + (b[..., 1:] - a[..., 1:]) * f
            if space == "linear":
                c[..., :3] = np.where(c[..., :3] <= .0031308, c[..., :3] * 12.92, 1.055 * np.maximum(c[..., :3], 1e-9) ** (1 / 2.4) - .055)
            c = c * shown[..., None]
        c = c * np.array([1, 1, 1, self.opacity])
        return np.concatenate([c[..., :3] * c[..., 3:], c[..., 3:]], -1)


def affine(words):
    a, b, c, d, e, f = map(float, words)
    return np.array([[a, c], [b, d]]), np.array([e, f])


class List:
    def __init__(self, path):
        self.notes, self.draws, self.grouped = [], [], False
        for line in path.read_text().splitlines():
            word, _, rest = line.strip().partition(" ")
            if word == "size":
                self.size = tuple(map(int, rest.split()))
            elif word == "note":
                self.notes.append(rest)
            elif word == "draw":
                self.draws.append(Draw())
            elif word in ("group", "mask", "close", "blend"):
                self.grouped = True
            elif word != "end":
                self.draws[-1].parse(line)

    def exact(self, x, y):
        """The picture at points, in codes of 255, and which draws cover each."""
        out, by = np.zeros(x.shape + (4,)), np.zeros(x.shape, np.uint64)
        for i, d in enumerate(self.draws):
            covers = d.covers(x, y)
            by |= covers.astype(np.uint64) << np.uint64(i)
            c = d.color(x, y) * covers[..., None]
            out = out * (1 - c[..., 3:]) + c
        return 255 * out, by

    def mean(self, x, y, n=32):
        """Over the pixels at x, y (their corners)."""
        at = (np.arange(n) + .5) / n
        dx, dy = np.meshgrid(at, at)
        return self.exact(x[:, None] + dx.ravel(), y[:, None] + dy.ravel())[0].mean(1)

    def at(self, x, y, ours, theirs):
        if self.grouped:
            return f"    ({x}, {y})  ours {ours[y, x]}  resvg {theirs[y, x]}"
        centre = self.exact(np.array([x + .5]), np.array([y + .5]))[0][0]
        mean = self.mean(np.array([x]), np.array([y]))[0]
        return (f"    ({x}, {y})  ours {ours[y, x]}  resvg {theirs[y, x]}  "
                f"exact {np.round(centre, 1)}  over the pixel {np.round(mean, 1)}")


def around(a, least):
    """The least (or largest) of each pixel's 3x3 neighbourhood."""
    p = np.pad(a, ((1, 1), (1, 1), (0, 0)), "edge")
    h, w = a.shape[:2]
    all_ = np.stack([p[i:i + h, j:j + w] for i in range(3) for j in range(3)])
    return all_.min(0) if least else all_.max(0)


def judge(ours, theirs, draws):
    h, w = ours.shape[:2]
    off = np.abs(ours - theirs).max(-1)
    edge = (around(theirs, False) - around(theirs, True)).max(-1) > 2
    result = {"inside": int(((off > 2) & ~edge).sum()), "edges": int(((off > 64) & edge).sum()), "pixels": w * h,
              "edge share": edge.mean(), "off": off, "edge": edge}
    if draws.grouped:
        return result
    y, x = np.mgrid[0:h, 0:w] + .5
    middle, by = draws.exact(x, y)
    # At the corners, and at those one pixel further.
    corner = [draws.exact(x + k * i, y + k * j) for k in (1, .5) for i, j in ((-1, -1), (1, 1), (-1, 1), (1, -1))]
    inner = np.all([b == by for _, b in corner], 0)  # one set of draws all about
    smooth = inner.copy()
    for k in range(0, 8, 2):
        smooth &= np.abs((corner[k][0] + corner[k + 1][0]) / 2 - middle).max(-1) <= .25
    for c, _ in corner:
        smooth &= np.abs(c - middle).max(-1) <= 12
    sy, sx = np.nonzero(inner & ~smooth)
    sharp, where = 0., None
    for k in range(0, len(sx), 4096):
        mean = draws.mean(sx[k:k + 4096], sy[k:k + 4096])
        off_mean = np.abs(ours[sy[k:k + 4096], sx[k:k + 4096]] - mean).max(-1)
        if off_mean.max() > sharp:
            sharp, where = off_mean.max(), (sx[k + off_mean.argmax()], sy[k + off_mean.argmax()])
    far = lambda a: np.where(smooth, np.abs(a - middle).max(-1), 0)
    return result | {"smooth": smooth.mean(), "ours": far(ours).max(), "resvg": far(theirs).max(), "sharp": sharp, "where": where}


class Outside(Exception):
    """The file needs what we don't draw."""


def pictures(work, side, name):
    folder, name = name.rsplit("/", 1)
    base = work / side / folder
    files = [base / f"{name}.draws", base / "ours" / f"{name}.pam", base / "resvg" / f"{name}.pam"]
    if files[0].exists():
        outside = [n for n in List(files[0]).notes if n.startswith("outside")]
        if outside:
            raise Outside("; ".join(outside))
    elif not files[2].exists():
        raise Outside("outside: neither reads the file")
    missing = [str(f) for f in files if not f.exists()]
    if missing:
        raise ValueError(f"missing {missing}")
    return List(files[0]), pam(files[1]), pam(files[2])


def one(work, side, name):
    """Whether a file's picture passes (None: it isn't counted), its lines, and the most that it is off."""
    try:
        draws, ours, theirs = pictures(work, side, name)
        if ours.shape != theirs.shape:
            raise ValueError(f"size {ours.shape} against {theirs.shape}")
    except Outside as e:
        return None, f"{name}\t{side}\t{e}", [0., 0., 0.]
    except ValueError as e:
        return False, f"{name}\t{side}\tFAILED: {e}", [0., 0., 0.]
    draws.grouped |= name.startswith("filters/")
    r = judge(ours, theirs, draws)
    ok = r["inside"] <= 20 and r["edges"] <= .001 * r["pixels"]
    exact = [f"{r[k]:.{n}f}" if k in r else "-" for k, n in (("smooth", 3), ("ours", 2), ("resvg", 2), ("sharp", 2))]
    text = "\t".join([name, side, str(r["inside"]), str(r["edges"]), f"{r['edge share']:.3f}", *exact,
                      "; ".join(draws.notes) + ("" if ok else "  FAILED")])
    if not ok:
        bad = np.argwhere((r["off"] > 2) & ~r["edge"] | (r["off"] > 64) & r["edge"])
        text += "".join("\n" + draws.at(x, y, ours, theirs) for y, x in bad[:: max(1, len(bad) // 4)][:5])
    if r.get("sharp", 0) > 3:
        text += "\n    furthest off the mean:" + draws.at(*r["where"], ours, theirs)
    return ok, text, [r.get(k, 0.) for k in ("ours", "resvg", "sharp")]


def main():
    work, suite, *rest = sys.argv[1:]
    work = Path(work)
    if rest:
        _, name, side, *at = rest
        draws, ours, theirs = pictures(work, side, name)
        for x, y in zip(map(int, at[::2]), map(int, at[1::2])):
            print(draws.at(x, y, ours, theirs))
        return 0
    names = [f"{f}/{p.stem}" for f in FOLDERS for p in sorted((Path(suite) / f).glob("*.svg"))]
    with Pool(min(8, os.cpu_count())) as pool:
        results = pool.starmap(one, [(work, side, name) for name in names for side in SIDES], chunksize=1)
    print("file\tside\tpixels off inside\tpixels off at edges\tedge share\tsmooth share\tours off exact\tresvg off exact\tours off mean\tnotes")
    print("\n".join(text for _, text, _ in results))
    passes = {name: all(r[0] for r in results[2 * i:2 * i + 2]) for i, name in enumerate(names) if results[2 * i][0] is not None}
    enough = sum(passes.values()) >= .95 * len(passes)
    for folder, least in FOLDERS.items():
        mine = [ok for name, ok in passes.items() if name.startswith(folder + "/")]
        enough &= sum(mine) >= least * len(mine)
        print(f"{sum(mine):4} of {len(mine):4}  {folder}")
    print(f"{sum(passes.values()):4} of {len(passes):4}  in all; {len(names) - len(passes)} need what we don't draw")
    ours, resvg, sharp = (max(r[2][k] for r in results) for k in range(3))
    print(f"off at most, in codes of 255: at smooth pixels ours {ours:.2f}, resvg {resvg:.2f}; ours off the mean at sharp ones {sharp:.2f}")
    return int(not enough)


if __name__ == "__main__":
    sys.exit(main())
