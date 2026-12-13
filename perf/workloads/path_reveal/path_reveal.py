"""C3 V7's lift 1 at the sizes real scenes have: a trim or a dash that changes every frame over a
constant source. Each arm is one scene whose timeline is the reveal and nothing else, so every
frame after frame 0 cuts its paths anew. The sizes and where each comes from are in README.md.

    python3 path_reveal.py <out> <arm> [--package <pld-ir>]

Run with the tree's own SDK on PYTHONPATH: each tree writes its own wire. A typeset arm is measured
through `pld-measure` ($PALLADION_TYPESET_TOOL, else the tree's release build), whose answers are
the daemon's `measure` job's.
"""

from __future__ import annotations

import sys

import numpy as np

from palladion import (BLUE, GREY_B, YELLOW, Axes, Circle, Create, DashedVMobject, MathTex, RoundedRectangle, Scene,
                       Text, VMobject, Write)
from palladion.rate import linear

FPS = 60

# (a) Write of a typeset block. Strings from the owner's Manim scripts (README: the census).
MATHTEX_P50 = r"0\,\mathbf{v}_1 + 1\cdot\mathbf{0} = \mathbf{0}"
MATHTEX_P90 = r"v_{x,\mathrm{avg}} = \dfrac{\Delta x}{\Delta t} =\dfrac{+12\ \mathrm{m}}{4\ \mathrm{s}}=+3\ \mathrm{m/s}"
TEXT_P90 = "Einstein's theory: crushed to infinite density"


def orbit(samples: int = 241) -> VMobject:
    """A closed smooth curve through `samples` points (240 cubics at 241): the size of the
    to-scale orbit S04_FixedAxis creates (`set_points_smoothly` over `linspace(0, TAU, 241)`),
    an ellipse of that scene's proportions standing in for its projected orbit."""
    t = np.linspace(0, 2 * np.pi, samples)
    pts = np.stack([4.0 * np.cos(t), 2.2 * np.sin(t), np.zeros_like(t)], axis=1)
    return VMobject(stroke_color=GREY_B, stroke_width=3).set_points_smoothly(pts)


def foundation_axes() -> Axes:
    """examples/foundation_seams' axes, where its two plots are drawn."""
    axes = Axes(x_range=(0, 2.25, 0.5), y_range=(0, 4.5, 1), x_length=5.6, y_length=5.0)
    return axes.shift((-3.6, -0.55, 0.0))


def arm(name: str) -> Scene:
    s = Scene(fps=FPS)
    if name == "write_mathtex_p50":
        block = MathTex(MATHTEX_P50, key="block")
        s.timeline = Write(block, key="reveal")
    elif name == "write_mathtex_p90":
        block = MathTex(MATHTEX_P90, key="block")
        s.timeline = Write(block, key="reveal")
    elif name == "write_text_p90":
        block = Text(TEXT_P90, key="block")
        s.timeline = Write(block, key="reveal")
    elif name == "create_orbit":
        s.timeline = Create(orbit(), run_time=4.2, rate_func=linear, key="reveal")  # S04_FixedAxis' own
    elif name in ("create_plot_traced", "create_plot_sampled"):
        axes = foundation_axes()
        if name == "create_plot_traced":  # foundation_seams' curve: traced, the engine samples it
            plot = axes.plot(lambda x: x * x, x_range=(0, 2), color=YELLOW, key="plot")
        else:  # foundation_seams' stairs: math.ceil cannot be traced; 801 samples at build
            import math
            plot = axes.plot(lambda x: (math.ceil(2 * x) / 2) ** 2, x_range=(0, 2), samples=801, color=BLUE,
                             key="plot")
        s.add(axes)
        s.timeline = Create(plot, key="reveal")
    elif name in ("create_dashed_circle", "create_dashed_rounded_rectangle"):
        # Create of a dashed shape: the trim moves every frame over a constant dashed source. The
        # census's commonest dashed sources and counts: `DashedVMobject(Circle(...), num_dashes=60)`
        # (a dashed orbit) and `DashedVMobject(RoundedRectangle(...), num_dashes=40)`.
        if name == "create_dashed_circle":
            dashed = DashedVMobject(Circle(radius=2.2, color=GREY_B, stroke_width=2), num_dashes=60, key="dashed")
        else:
            dashed = DashedVMobject(RoundedRectangle(corner_radius=0.15, width=5.0, height=2.0, color=GREY_B,
                                                     stroke_width=2.5), num_dashes=40, key="dashed")
        s.timeline = Create(dashed, key="reveal")
    else:
        raise SystemExit(f"no arm {name!r}: {', '.join(ARMS)}")
    return s


ARMS = ("write_mathtex_p50", "write_mathtex_p90", "write_text_p90", "create_orbit", "create_plot_traced",
        "create_plot_sampled", "create_dashed_circle", "create_dashed_rounded_rectangle")


def versionless(wire: bytes) -> bytes:
    """`wire` with `schema_version`'s four bytes zeroed, located by the running SDK
    (`palladion/timeline/tests/base_outcomes.versionless`'s rule)."""
    import struct

    from palladion.ir import container, schema_fb as fb

    ir_offset = struct.unpack_from("<4sIIIQQQQ", wire, 0)[4]
    pkg = fb.ScenePackage.GetRootAs(container.read(wire).ir, 0)
    at = ir_offset + pkg._tab.Pos + pkg._tab.Offset(4)
    assert struct.unpack_from("<I", wire, at)[0] == pkg.SchemaVersion()
    return wire[:at] + bytes(4) + wire[at + 4:]


def sizes(pld_ir: str, package: str) -> dict:
    """What the reveal cuts, read from the built package: the frames; the nodes drawn from their
    path resource once the reveal is over and cut from it at frame 1 (the trimmed resources: a
    glyph's outline, the orbit), and those cut in the reveal's middle frame (under Write's lag,
    the glyphs being drawn then); each dashed node's resource and dash count; curves counted."""
    import json
    import subprocess

    from palladion.ir import container, schema_fb as fb

    def run(*args: str) -> str:
        return subprocess.run([pld_ir, *args], check=True, capture_output=True, text=True).stdout

    def evaluate(frame: int) -> dict:
        return json.loads(run("evaluate", package, "--frames", f"{frame}:{frame + 1}").splitlines()[-1])["nodes"]

    frames = len(run("keys", package).splitlines())
    resources = container.read(open(package, "rb").read()).resources
    by_hash = dict(resources)

    def curves(data: bytes) -> int:
        verbs = fb.PathData.GetRootAs(data, 0).VerbsAsNumpy()
        return int(sum(1 for v in verbs if int(v) in (fb.PathVerb.LineTo, fb.PathVerb.QuadTo, fb.PathVerb.CubicTo)))

    first, middle, end = evaluate(1), evaluate(frames // 2), evaluate(frames)

    def cut(at: dict) -> list[int]:  # drawn from its resource at the end, cut from it at `at`
        return [curves(by_hash[bytes.fromhex(n["geometry"]["resource"])]) for k, n in end.items()
                if n.get("geometry", {}).get("kind") == "PathResource"
                and at.get(k, {}).get("geometry", {}).get("kind") != "PathResource"]

    trimmed, midway = cut(first), cut(middle)
    dashed = []
    for node in json.loads(run("dump", package))["composition"]["nodes"]:
        path = node["kind"]["value"] if node["kind"]["type"] == "Path2D" else {}
        if path.get("dash") and path["source"]["type"] == "PathResource":
            dashed.append((curves(resources[path["source"]["value"]["data"]["index"]][1]), path["dash"].get("count")))
    return {"frames": frames, "trimmed_resources": len(trimmed), "trimmed_curves": sum(trimmed),
            "largest_trimmed_curves": max(trimmed, default=0), "cut_at_middle": len(midway),
            "cut_curves_at_middle": sum(midway), "dashed": dashed}


def main() -> None:
    """`<out> <arm>`: writes <out>/<arm>.wire. With `--package`, also builds <out>/<arm>.pldn
    through the tree's palladiond (its typeset and layout stages; $PALLADION_DAEMON, under
    $PALLADION_RUNTIME_DIR) and prints the wire's digests and the package's sizes as JSON."""
    import hashlib
    import json
    from pathlib import Path

    out, name = Path(sys.argv[1]), sys.argv[2]
    from palladion.glyphs.structure import TypesetToolProvider
    from palladion.mobject import using_measure_provider

    with using_measure_provider(TypesetToolProvider()):
        wire = arm(name).to_wire()
    (out / f"{name}.wire").write_bytes(wire)
    if "--package" not in sys.argv[3:]:
        return
    from palladion.ir import container, schema_fb as fb
    from palladion.runner import Runner

    package = out / f"{name}.pldn"
    runner = Runner(out=out, stem=name, project=out)
    if not runner.build(wire, package):
        raise SystemExit(f"{name}: the build failed: {runner.report['jobs'][-1]}")
    build = runner.report["jobs"][-1]
    print(json.dumps({"arm": name, "schema_version": fb.ScenePackage.GetRootAs(container.read(wire).ir, 0).SchemaVersion(),
                      "wire_sha256": hashlib.sha256(wire).hexdigest(),
                      "versionless_sha256": hashlib.sha256(versionless(wire)).hexdigest(),
                      "package_sha256": hashlib.sha256(package.read_bytes()).hexdigest(),
                      "typeset_calls": build.get("typeset_calls"), **sizes(sys.argv[sys.argv.index("--package") + 1], str(package))}))


if __name__ == "__main__":
    main()
