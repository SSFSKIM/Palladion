"""What a flat shot asks of a renderer, from its evaluated frames: paths, points, ink, and how much of it is new. Counts:
no renderer and no timing. See "A film that never holds still" in library/README.md."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from itertools import accumulate
import json
import os
from pathlib import Path
from statistics import mean, median
import subprocess
import tempfile

import numpy as np

from . import suite

STEPS = 8  # lines to a cubic, for areas


def contours(verbs, points):
    """Closed polygons of a path, its curves as STEPS lines."""
    out, line, at = [], [], 0
    for verb in verbs:
        if verb == 0:
            if len(line) > 2:
                out.append(np.array(line))
            line, at = [points[at]], at + 1
        elif verb == 1:
            line.append(points[at])
            at += 1
        elif verb in (2, 3):
            control = np.array([line[-1], *points[at:at + verb]])
            t = np.arange(1, STEPS + 1)[:, None]/STEPS
            weights = ([(1-t)**2, 2*t*(1-t), t*t] if verb == 2 else [(1-t)**3, 3*t*(1-t)**2, 3*t*t*(1-t), t**3])
            line.extend(sum(w*p for w, p in zip(weights, control)))
            at += verb
    if len(line) > 2:
        out.append(np.array(line))
    return out


def clipped_area(polygon, half_width, half_height):
    """Signed area of the part inside the frame (Sutherland and Hodgman)."""
    p = polygon
    for axis, side, limit in ((0, 1, half_width), (0, -1, half_width), (1, 1, half_height), (1, -1, half_height)):
        inside = limit - side*p[:, axis]
        if (inside >= 0).all():
            continue
        out = []
        for a, b, da, db in zip(p, np.roll(p, -1, 0), inside, np.roll(inside, -1)):
            if da >= 0:
                out.append(a)
            if (da >= 0) != (db >= 0):
                out.append(a + (b - a)*(da/(da - db)))
        if len(out) < 3:
            return 0.
        p = np.array(out)
    x, y = p[:, 0], p[:, 1]
    return float((x*np.roll(y, -1) - np.roll(x, -1)*y).sum()/2)


def drawn(package, frame):
    """The frame size, and {(entity, its how-manieth draw): (geometry, transform, paint, contours in frame units)}."""
    from palladion.ir import container, schema_fb as fb
    held = drawn.cache.setdefault(package, {h: raw for h, raw in container.read(package.read_bytes()).resources})
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp)/"snapshot"
        subprocess.run([suite.IR, "snapshot", package, "--frame", str(frame), "-o", out], check=True, capture_output=True)
        snap = fb.FrameSnapshot.GetRootAs(out.read_bytes(), 0)
    size, step = snap.View().FrameSize(), snap.Overlay().Steps(0)
    draws, seen = {}, {}
    for i in range(step.DrawsLength()):
        d = step.Draws(i)
        if d.GeometryType() == fb.Geometry2D.PathGeometry:
            geometry = fb.PathGeometry()
            geometry.Init(d.Geometry().Bytes, d.Geometry().Pos)
            name = bytes(geometry.Path().BytesAsNumpy()) if hasattr(geometry.Path(), "BytesAsNumpy") else bytes(geometry.Path().Bytes())
            data = fb.PathData.GetRootAs(held[name], 0)
            points = data.PointsAsNumpy().reshape(-1, 2)
        else:
            data = fb.InlinePath()
            data.Init(d.Geometry().Bytes, d.Geometry().Pos)
            points = np.array([(p.X(), p.Y()) for p in map(data.Points, range(data.PointsLength()))]).reshape(-1, 2)
            name = points.tobytes()
        m = [float(v) for v in d.Transform().M()]
        placed = points @ np.array([[m[0], m[1]], [m[2], m[3]]]) + m[4:6]
        color = fb.SolidPaint()
        color.Init(d.Paint().Bytes, d.Paint().Pos)
        c = color.Color()
        stroke = d.Stroke().Width() if d.Stroke() else 0.
        n = seen[d.Entity()] = seen.get(d.Entity(), -1) + 1
        draws[d.Entity(), n] = dict(geometry=name, transform=tuple(m), paint=(c.X(), c.Y(), c.Z(), c.W()*d.Opacity()), stroke=stroke,
                                    verbs=data.VerbsAsNumpy().tolist(), points=placed)
    return (size.X(), size.Y()), draws


drawn.cache = {}


def frame_load(package, frame):
    """One frame, and what of it the frame before did not hold."""
    (width, height), now = drawn(package, frame)
    before = drawn(package, frame - 1)[1] if frame else {}
    seen = {}
    for k, d in now.items():
        if not len(d["points"]) or d["paint"][3] <= 0:
            continue
        low, high = d["points"].min(0) - d["stroke"]/2, d["points"].max(0) + d["stroke"]/2
        if (low < (width/2, height/2)).all() and (high > (-width/2, -height/2)).all():
            seen[k] = d
    ink = sum(abs(sum(clipped_area(c, width/2, height/2) for c in contours(d["verbs"], d["points"])))
              for d in seen.values() if not d["stroke"])
    paths = {}  # a fill and the stroke round it are one
    for k, d in seen.items():
        paths.setdefault((k[0], d["geometry"], d["transform"]), k)
    reshaped = sum(k not in before or before[k]["geometry"] != seen[k]["geometry"] for k in paths.values())
    moved = sum(k in before and before[k]["geometry"] == seen[k]["geometry"] and before[k]["transform"] != seen[k]["transform"] for k in paths.values())
    return dict(frame=frame, paths=len(paths), points=sum(len(seen[k]["points"]) for k in paths.values()), ink=round(ink/(width*height), 2),
                strokes=sum(d["stroke"] > 0 for d in seen.values()), reshaped=reshaped, moved=moved)


def load(package, frames, step, jobs):
    with ThreadPoolExecutor(jobs) as pool:
        return list(pool.map(lambda f: frame_load(package, f), range(step//2, frames, step)))


def summary(rows):
    """Medians over the sampled frames; the shares are of the paths in view."""
    return dict(sampled=len(rows), **{k: median(r[k] for r in rows) for k in ("paths", "points", "ink")}, least_paths=min(r["paths"] for r in rows), least_points=min(r["points"] for r in rows),
                **{k: round(mean(r[k]/max(1, r["paths"]) for r in rows), 3) for k in ("reshaped", "moved")})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("shots", nargs="+", help="library shots, or packages")
    parser.add_argument("--step", type=int, default=30, help="one frame in this many")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    parser.add_argument("--rows", action="store_true", help="also every sampled frame")
    parser.add_argument("--parts", type=int, nargs="+", default=[], help="frames in each scene of one shot, for a summary of each")
    args = parser.parse_args()
    def show(name, package, frames):
        rows = load(package, frames, args.step, args.jobs)
        if args.rows:
            print(*map(json.dumps, rows), sep="\n")
        print(name, json.dumps(summary(rows)), flush=True)
        for at, n in zip(accumulate(args.parts, initial=0), args.parts):
            print(f"{name} {at}-{at + n - 1}", json.dumps(summary([r for r in rows if at <= r["frame"] < at + n])), flush=True)
    for name in args.shots:
        if name.endswith(".pldn"):
            show(Path(name).parent.name, Path(name), len(subprocess.check_output([suite.IR, "keys", name]).splitlines()))
            continue
        shot, = suite.catalog([name])["shots"]
        with suite.private_build(shot) as (root, script, env):
            suite._build(shot, script, root/"package", env)
            show(name, root/"package/scene.pldn", shot["frames"])
