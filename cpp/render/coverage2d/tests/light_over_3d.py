"""Light over a 3D picture, end to end: a lit surface under three gradient glows that blend by `plus`, rendered by the frame
loop from a package, against the same surface without them and the glows alone on black.

    tools/env python3 cpp/render/coverage2d/tests/light_over_3d.py OUT [BUILD [WIDTH HEIGHT]]

`plus` adds light and leaves the overlay's alpha at 0, so each pixel must be the sum of the two others in encoded values.
Where the surface's edge or a crease crosses a pixel its samples are averaged after the sum, in linear light: those
pixels are counted apart. OUT gets the three packages, their frames and with.png, without.png, alone.png, error.png.

The SDK writes no gradient yet, so the scene's package is turned into JSON, given its gradients there, and turned back.
"""

import json
import math
import os
import subprocess
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[4]
sys.path.insert(0, str(ROOT / "python"))

from palladion import Circle, Mobject, Scene, Wait  # noqa: E402
from palladion import expr as E  # noqa: E402
from palladion.core import Camera, Light, Surface  # noqa: E402
from palladion.ir import container  # noqa: E402
from palladion.ir.schema_fb import PropertyId  # noqa: E402

BACKGROUND = (0.10, 0.12, 0.2)
GLOWS = {"left": ((-2.6, 0.4), 3.1, (0.9, 0.5, 0.2)), "right": ((2.4, -0.7), 2.7, (0.2, 0.5, 0.9)),
         "small": ((0.3, 1.9), 0.9, (0.6, 0.6, 0.3))}


def facing(back, up=(0.0, 0.0, 1.0)):
    """The quaternion that turns local +Z to `back`, local +Y as near `up` as it goes."""
    b = np.asarray(back, float) / np.linalg.norm(back)
    r = np.cross(up, b)
    r /= np.linalg.norm(r)
    m = np.column_stack([r, np.cross(b, r), b])
    w = math.sqrt(max(0.0, 1 + np.trace(m))) / 2
    return ((m[2, 1] - m[1, 2]) / (4 * w), (m[0, 2] - m[2, 0]) / (4 * w), (m[1, 0] - m[0, 1]) / (4 * w), w)


def scene(surface: bool, glows: bool) -> Scene:
    """Without `surface` the background is black and the camera looks away from it: the test program wants a view."""
    s = Scene(fps=30, background=BACKGROUND if surface else (0.0, 0.0, 0.0))
    n = 40
    u, v = np.meshgrid(np.linspace(-2.2, 2.2, n), np.linspace(-2.2, 2.2, n))
    a = (np.arange(n - 1)[:, None] * n + np.arange(n - 1)).reshape(-1)
    saddle = Surface(positions=np.stack([u, v, (u * u - v * v) / 2.5], 2).reshape(-1, 3), double_sided=True, key="saddle",
                     indices=np.concatenate([np.stack([a, a + 1, a + n + 1], 1), np.stack([a, a + n + 1, a + n], 1)]))
    saddle.base_color, saddle.metalness, saddle.roughness = (0.1, 0.6, 0.45), 0.0, 0.35
    saddle.translation = (0.0, 0.0, E.time() * 0.1)  # it wants every frame to differ, too
    camera, sun = Camera(key="camera"), Light(kind="directional", key="sun", casts_shadows=False)
    camera.translation = (5.0, -6.5, 4.2)
    camera.rotation = facing((5.0, -6.5, 4.2) if surface else (-5.0, 6.5, 4.2))
    sun.rotation = facing((-0.35, -0.55, 0.76))
    sun.illuminance = 5.0
    s.add(Mobject(saddle), Mobject(camera), Mobject(sun))
    if glows:
        for name, (at, radius, _) in GLOWS.items():
            c = Circle(radius=radius, fill_color="#FFFFFF", fill_opacity=1, stroke_width=0, key=name)
            c.shift((*at, 0.0))
            s.add(c)
    s.timeline = Wait(0.5)
    return s


def with_gradients(package: dict) -> None:
    nodes = package["composition"]["nodes"]
    parent = next(i for i, n in enumerate(nodes) if n.get("parent", 0) < 0)

    def value(name, *v):
        return {"id": name, "value_type": "Constant", "value": {"values": list(v)}}

    def node(kind, parent, properties=(), **fields):
        nodes.append({"parent": parent, "type_name": kind, "kind_type": kind, "kind": fields,
                      "properties": sorted(properties, key=lambda p: getattr(PropertyId, p["id"]))})
        return len(nodes) - 1

    for name, (_, _, colour) in GLOWS.items():
        user = next(n for n in nodes if n.get("key") == name)
        stops = node("StopList", parent)
        for place, light in ((0, 1), (0.35, 0.45), (0.7, 0.12), (1, 0)):
            node("GradientStop", stops, [value("StopOffset", place), value("FillColor", *(light * c for c in colour)),
                                         value("Opacity", 1)])
        gradient = node("RadialGradient", parent, [value("GradientFrom", 0.5, 0.5, 0), value("GradientTo", 0.5, 0.5, 0.5)], stops=stops)
        user["kind"]["fill_paint"] = {"node": gradient, "unit": "Box"}
        user["blend"] = "Plus"


def run(*args) -> str:
    p = subprocess.run([str(a) for a in args], capture_output=True, text=True, cwd=ROOT,
                       env={**os.environ, "PLD_OVERLAY": os.environ.get("PLD_OVERLAY", "coverage2d")})
    if p.returncode:
        sys.exit(f"{args[0]}: exit {p.returncode}\n{p.stdout[-3000:]}{p.stderr[-3000:]}")
    return p.stdout


def main() -> None:
    out = Path(sys.argv[1]).resolve()
    build = Path(sys.argv[2] if len(sys.argv) > 2 else ROOT / "build/release").resolve()
    width, height = map(int, sys.argv[3:5]) if len(sys.argv) > 4 else (1920, 1080)
    out.mkdir(parents=True)
    tool = {name: next(p for p in build.rglob(name) if p.is_file() and os.access(p, os.X_OK)) for name in ("pld-ir", "pld-first-3d")}
    # Of the dependencies' own, beside the libraries that the build found.
    flatc = next((Path.home() / ".local/share/palladion-deps").glob("*/pkgs/flatbuffers-*/bin/flatc"))
    schema = ROOT / "cpp/ir/schema/palladion.fbs"  # it names the root and the identifier
    pictures = {}
    for name, surface, glows in (("without", True, False), ("with", True, True), ("alone", False, True)):
        wire = out / f"{name}.wire"
        scene(surface, glows).write_wire(wire)
        if glows:
            made = container.read(wire.read_bytes())
            (out / f"{name}.bin").write_bytes(made.ir)
            root = ("-o", out)
            run(flatc, "-t", "--raw-binary", "--strict-json", *root, schema, "--", out / f"{name}.bin")
            package = json.loads((out / f"{name}.json").read_text())
            with_gradients(package)
            (out / f"{name}.json").write_text(json.dumps(package))
            run(flatc, "-b", *root, schema, out / f"{name}.json")
            wire.write_bytes(container.write_wire((out / f"{name}.bin").read_bytes(), [r[1] for r in made.resources]))
        run(tool["pld-ir"], "build", wire, "-o", out / f"{name}.pldn")
        (out / name).mkdir()
        run(tool["pld-first-3d"], out / f"{name}.pldn", out / name, 0, 3, width, height, 1, "hardware")
        with open(out / name / "window-1/graph.rgba", "rb") as f:
            pictures[name] = np.frombuffer(f.read(4 * width * height), np.uint8).reshape(height, width, 4)[..., :3].astype(int)
    lit, dark, light = pictures["with"], pictures["without"], pictures["alone"]
    error = np.abs(lit - np.minimum(dark + light, 255)).max(axis=2)
    # A pixel beside a step in the 3D picture may hold several samples.
    step = np.zeros((height, width), bool)
    across, down = np.abs(np.diff(dark, axis=1)).max(axis=2) > 3, np.abs(np.diff(dark, axis=0)).max(axis=2) > 3
    step[:, 1:] |= across
    step[:, :-1] |= across
    step[1:] |= down
    step[:-1] |= down
    border = np.zeros_like(step)
    border[:, ::16] = border[:, 15::16] = border[::16] = border[15::16] = True
    inside = ~step & (light.max(axis=2) > 0)
    result = {"pixels": int(inside.sum()), "largest_error": int(error[inside].max()), "over_one": int((error[inside] > 1).sum()),
              "largest_error_at_tile_borders": int(error[inside & border].max()),
              "pixels_on_3d_steps": int((step & ~inside).sum()), "largest_error_there": int(error[step].max()),
              "brightest_light": int(light.max())}
    print(json.dumps(result))
    try:
        from PIL import Image
        for name, picture in (*pictures.items(), ("error", np.repeat(error[..., None] * 40, 3, 2).clip(0, 255))):
            Image.fromarray(picture.astype(np.uint8)).save(out / f"{name}.png")
    except ImportError:
        pass
    # One code from each of the three pictures' rounding.
    sys.exit(0 if inside.sum() > width * height // 10 and light.max() > 100 and error[inside].max() <= 2 else 1)


if __name__ == "__main__":
    main()
