"""Geometry-only mechanism from the development shot S15_Volume, not a complete port."""
import argparse
from fractions import Fraction
import json
import math
import os
from pathlib import Path
import subprocess
import tempfile

from palladion import expr as E
from palladion.core import Camera, Light, Scene, Surface, Tracker
from palladion.rate import smooth
from palladion.theme.colors import srgb_to_linear, color

# Half-open source window between the solid's fade in and the final fade out.
FIRST, STOP = 162, 1073
ROWS = ((2., 0., 0.), (1., 2., 0.), (.5, .5, 1.5))
COLUMNS = tuple(zip(*ROWS))
UNIT = ((1., 0., 0.), (0., 1., 0.), (0., 0., 1.))
TARGETS = ((430, UNIT), (474, (ROWS[0], UNIT[1], UNIT[2])),
           (510, (ROWS[0], ROWS[1], UNIT[2])), (558, ROWS), (888, COLUMNS))
# The render log's animation starts and the movie's independently decoded keyframe positions.
CUTS = (FIRST, 192, 382, 430, 438, 474, 510, 558, 582, 606, 634, 658, 774, 798, 888, 918, STOP)


def faces(rows):
    """Opposite pairs, in the author's order. All three axes map one unit to 1.4."""
    for i in range(3):
        for offset in ((0., 0., 0.), rows[(i+2) % 3]):
            def plane(u, v, a=rows[i], b=rows[(i+1) % 3], base=offset):
                return tuple(1.4*(c + u*x + v*y - shift)
                             for x, y, c, shift in zip(a, b, base, (1.2, 1.2, .6), strict=True))
            yield plane


def scene(fps=30, mode="both"):
    if mode not in ("held", "orbit", "deform", "both"):
        raise ValueError("unknown volume control")
    if fps not in (30, 60):
        raise ValueError("use the original 30 Hz timeline or its matched 60 Hz grid")
    s = Scene(fps=fps, key="volume")
    beats = {b: s.beat(Fraction(b-a, 30)) for a, b in zip(CUTS, CUTS[1:])}
    s.timeline = s.seq(*beats.values())

    rows = []
    for i, values in enumerate(ROWS):
        row = []
        for j, value in enumerate(values):
            tracker = Tracker(key=f"r{i}c{j}")
            tracker.value = (value, 0.)
            for end, target in TARGETS:
                final = target[i][j] if mode in ("both", "deform") else value
                tracker.tween("value", to=(final, 0.), during=beats[end], rate=smooth)
            s.add(tracker)
            row.append(tracker.read("value"))
        rows.append(row)
    for i, fn in enumerate(faces(rows)):
        surface = Surface(fn, resolution=(2, 2), double_sided=True, key=f"face{i}")
        surface.base_color = srgb_to_linear(color("#FFD43B"))
        surface.opacity = .18
        s.add(surface)

    # Camera turns from source frame 48 until 918. Rotate local +Z to the eye.
    phi = math.radians(68)
    elapsed = E.minimum(E.time(), (918-FIRST)/30) if mode in ("both", "orbit") else 0.
    theta = math.radians(-55) + .05*((FIRST-48)/30 + elapsed)
    half = (theta + math.pi/2)/2
    x, w = math.sin(phi/2), math.cos(phi/2)
    camera = Camera(orthographic=True, key="orbit")
    camera.ortho_height = 8.
    camera.translation = (20*math.sin(phi)*E.cos(theta), 20*math.sin(phi)*E.sin(theta), 20*math.cos(phi))
    camera.rotation = (x*E.cos(half), x*E.sin(half), w*E.sin(half), w*E.cos(half))
    light = Light(kind="environment", key="sky")
    light.illuminance = 1.
    return s.add(camera, light)


def profile(rows, frames):
    if not frames or [r["frame"] for r in rows] != list(range(frames)):
        raise ValueError("incomplete or reordered positions")
    result = {}
    for name in ("frame_key", "tier1", "view", "overlay"):
        keys = [r[name] for r in rows]
        result[name] = dict(distinct=len(set(keys)), runs=1+sum(a != b for a, b in zip(keys, keys[1:])))
    return result


def inspect(directory, tool):
    """CPU only: solve, build, verify, and evaluate real shuttered snapshots."""
    def ir(*args):
        return subprocess.check_output([tool, *args], text=True, env=dict(os.environ, PALLADION_SELF_CHECK="1"))

    tracks = {}
    records = []
    for mode in ("held", "deform", "orbit", "both"):
        for fps in (30, 60):
            wire = directory / f"{mode}-{fps}.wire"
            package = wire.with_suffix(".pldn")
            scene(fps, mode).write_wire(wire)
            timing = json.loads(ir("solve", wire))
            ends = [(f-FIRST)*(fps//30) for f in CUTS]
            expected = [[a, b] for a, b in zip(ends, ends[1:])] + [[0, ends[-1]]]
            if timing["frames"] != ends[-1] or timing["intervals"] != expected:
                raise ValueError("not the source timeline")
            built = json.loads(ir("build", wire, "-o", package))
            if json.loads(ir("verify", package)) != built:
                raise ValueError("package changed")
            for steps in ((1, 8) if fps == 30 else (1,)):
                args = ("keys", package, "--steps", str(steps))
                raw = ir(*args)
                if raw != ir(*args, "--reverse"):
                    raise ValueError("snapshot depends on access order")
                rows = list(map(json.loads, raw.splitlines()))
                fields = profile(rows, ends[-1])
                tracks[mode, fps, steps] = [r["frame_key"] for r in rows]
                records.append(dict(mode=mode, fps=fps, steps=steps, positions=len(rows),
                                    package_hash=built["package_hash"], **fields))
        if tracks[mode, 30, 1] != tracks[mode, 60, 1][::2]:
            raise ValueError("frame keys changed at matched times")
    for row in records:
        if row["mode"] == "both":
            fps, steps = row["fps"], row["steps"]
            row["different_from_orbit"] = sum(a != b for a, b in zip(
                tracks["orbit", fps, steps], tracks["both", fps, steps], strict=True))
    return dict(provenance="CPU frame keys, geometry-only S15_Volume control", rows=records)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pld-ir", type=Path, default=Path("build/release/cpp/ir/pld-ir"))
    parser.add_argument("--out", type=Path, help="keep local wires and packages in a new directory")
    args = parser.parse_args()
    if args.out:
        args.out.mkdir()
        report = inspect(args.out, args.pld_ir)
    else:
        with tempfile.TemporaryDirectory(prefix="c11-volume-") as tmp:
            report = inspect(Path(tmp), args.pld_ir)
    print(json.dumps(report, indent=2))
