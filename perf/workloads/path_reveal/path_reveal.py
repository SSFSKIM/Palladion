"""C3 V7's lift 1 at the sizes real scenes have: a trim that changes from frame to frame over a
constant source. Each arm is one scene whose timeline is the reveal and nothing else; which of its
paths a frame cuts again is what `sizes` counts. The sizes and where each comes from are in README.md.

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
    an ellipse of minor-to-major ratio 0.375 standing in for that orbit seen at its 22° of
    elevation."""
    t = np.linspace(0, 2 * np.pi, samples)
    pts = np.stack([4.0 * np.cos(t), 1.5 * np.sin(t), np.zeros_like(t)], axis=1)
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
    (`palladion/timeline/tests/test_supported_bytes.versionless`'s rule)."""
    import struct

    from palladion.ir import container, schema_fb as fb

    ir_offset = struct.unpack_from("<4sIIIQQQQ", wire, 0)[4]
    pkg = fb.ScenePackage.GetRootAs(container.read(wire).ir, 0)
    at = ir_offset + pkg._tab.Pos + pkg._tab.Offset(4)
    assert struct.unpack_from("<I", wire, at)[0] == pkg.SchemaVersion()
    return wire[:at] + bytes(4) + wire[at + 4:]


def sizes(pld_ir: str, package: str) -> dict:
    """What the reveal cuts, read from the built package, frame by frame at each frame's start
    (one shutter step):
    - `frames`: the reveal's length;
    - `trimmed_resources`, `trimmed_curves`: the nodes whose constant path the trim cuts at frame 1,
      and their curves: drawn from their path resource once the reveal is over (a glyph's outline,
      the orbit), or a Path2D whose source is a SampledCurve (a plot given `samples=`) or an
      ExprPath, its curves read from that source, or a ParametricCurve whose own trim moves (a
      traced plot's reveal since the plot reveal, C3 V7), its curves the segments of the sampling
      the engine keeps, read once the reveal is over;
    - `dashed`: each dashed node's source curves and dash count;
    - `changing`: over frames 1..frames-1, the nodes whose trim or dash offset differs from the
      frame before and that are cut (not drawn whole as their source): only these are cut
      again, as a node whose values repeat takes its last cut from its cache. Per frame, the
      mean and largest count of such nodes and of their source curves, the frames with any, and
      the frames after the last change (Write's fill-only tail: each glyph's outline is drawn in
      the first half of its own progress and only filled in the second, so the last outline
      is done halfway through the last glyph's progress)."""
    import json
    import math
    import subprocess

    from palladion.ir import container, schema_fb as fb

    def run(*args: str) -> str:
        return subprocess.run([pld_ir, *args], check=True, capture_output=True, text=True).stdout

    frames = len(run("keys", package).splitlines())
    seq = [json.loads(line)["nodes"] for line in run("evaluate", package, "--frames", f"0:{frames + 1}").splitlines()]
    resources = container.read(open(package, "rb").read()).resources
    by_hash = dict(resources)

    def curves(data: bytes) -> int:
        verbs = fb.PathData.GetRootAs(data, 0).VerbsAsNumpy()
        return int(sum(1 for v in verbs if int(v) in (fb.PathVerb.LineTo, fb.PathVerb.QuadTo, fb.PathVerb.CubicTo)))

    def kind(node: dict) -> str:
        return node.get("geometry", {}).get("kind", "")

    source = {k: curves(by_hash[bytes.fromhex(n["geometry"]["resource"])]) for k, n in seq[frames].items()
              if kind(n) == "PathResource" and kind(seq[1].get(k, {})) != "PathResource"}
    def sampled_curves(data: bytes) -> int:
        # The evaluator's polyline (polyline.h): a segment from each finite sample that follows one.
        f = fb.SampledFunction.GetRootAs(data, 0)
        v, dims = f.ValuesAsNumpy(), f.Dims()
        finite = [all(math.isfinite(float(x)) for x in v[k * dims:(k + 1) * dims]) for k in range(len(v) // dims)]
        return sum(1 for a, b in zip(finite, finite[1:]) if a and b)

    def expr_curves(data: bytes) -> int:
        verbs = fb.PathVerbs.GetRootAs(data, 0).VerbsAsNumpy()
        return int(sum(1 for v in verbs if int(v) in (fb.PathVerb.LineTo, fb.PathVerb.QuadTo, fb.PathVerb.CubicTo)))

    def ops(node: dict) -> tuple:
        p = node["properties"]
        return tuple(float.fromhex(p[name][0]) for name in ("trim_start", "trim_end", "dash_offset"))

    def whole(node: dict) -> bool:
        a, b, _ = ops(node)
        return a <= 0 and b >= 1

    dashed, dashed_ids = [], set()
    for node in json.loads(run("dump", package))["composition"]["nodes"]:
        path = node["kind"]["value"] if node["kind"]["type"] == "Path2D" else {}
        kind_ = path.get("source", {}).get("type")
        k = str(node["id"])
        if kind_ == "PathResource" and path.get("dash"):
            n = curves(resources[path["source"]["value"]["data"]["index"]][1])
        elif kind_ == "SampledCurve" and (path.get("dash") or not whole(seq[1][k])):
            n = sampled_curves(resources[path["source"]["value"]["data"]["index"]][1])
        elif kind_ == "ExprPath" and (path.get("dash") or not whole(seq[1][k])):
            n = expr_curves(resources[path["source"]["value"]["verbs"]["index"]][1])
        elif kind_ == "ParametricCurve" and not whole(seq[1][k]):
            n = seq[frames][k]["geometry"]["verbs"].count("LineTo")
        else:
            continue
        source[k] = n
        if path.get("dash"):
            dashed.append((n, path["dash"].get("count")))
            dashed_ids.add(k)

    per_frame = []
    for f in range(1, frames):
        cut = [k for k in source if ops(seq[f][k]) != ops(seq[f - 1][k]) and (k in dashed_ids or not whole(seq[f][k]))]
        per_frame.append((len(cut), sum(source[k] for k in cut)))
    moving = [f for f, (n, _) in enumerate(per_frame, start=1) if n]
    trimmed = [v for k, v in source.items() if k not in dashed_ids]
    return {"frames": frames, "trimmed_resources": len(trimmed), "trimmed_curves": sum(trimmed), "dashed": dashed,
            "changing": {"frames_with_any": len(moving),
                         "mean_nodes": round(sum(n for n, _ in per_frame) / len(per_frame), 2),
                         "max_nodes": max(n for n, _ in per_frame),
                         "mean_curves": round(sum(c for _, c in per_frame) / len(per_frame), 1),
                         "max_curves": max(c for _, c in per_frame),
                         "tail_frames": frames - 1 - max(moving, default=0)}}


def main() -> None:
    """`<out> <arm>`: writes <out>/<arm>.wire. With `--package`, also builds <out>/<arm>.pldn
    through the tree's palladiond (its typeset and layout stages; $PALLADION_DAEMON) and prints
    the wire's digests and the package's sizes as JSON. The daemon is one of this process's own:
    it starts under a private runtime directory made here, whatever $PALLADION_RUNTIME_DIR says,
    and is stopped and its directory removed before this exits, so no other session's daemon is
    joined or left running."""
    import hashlib
    import json
    import os
    import shutil
    import tempfile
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
    # Short, under /tmp: the daemon's socket lives in it (macOS allows 103 bytes for its path).
    runtime = tempfile.mkdtemp(prefix="prd", dir="/tmp")
    os.environ["PALLADION_RUNTIME_DIR"] = runtime
    failed = None
    try:
        runner = Runner(out=out, stem=name, project=out)
        if not runner.build(wire, package):
            failed = f"{name}: the build failed: {runner.report['jobs'][-1]}"
        build = runner.report["jobs"][-1]
    finally:
        try:
            from palladion.client import Client

            Client().stop(wait=10)
        except Exception as e:  # noqa: BLE001  (reported, with any build failure before it)
            failed = "\n".join(filter(None, [failed, f"{name}: stopping its palladiond failed: {e!r}"]))
        shutil.rmtree(runtime, ignore_errors=True)
    if failed:
        raise SystemExit(failed)
    print(json.dumps({"arm": name, "schema_version": fb.ScenePackage.GetRootAs(container.read(wire).ir, 0).SchemaVersion(),
                      "wire_sha256": hashlib.sha256(wire).hexdigest(),
                      "versionless_sha256": hashlib.sha256(versionless(wire)).hexdigest(),
                      "package_sha256": hashlib.sha256(package.read_bytes()).hexdigest(),
                      "typeset_calls": build.get("typeset_calls"), **sizes(sys.argv[sys.argv.index("--package") + 1], str(package))}))


if __name__ == "__main__":
    main()
