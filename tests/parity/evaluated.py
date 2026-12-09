"""A built package's frame as the quantities `measure.py` reads (C3 composite, "Parity
registration"): what a scene's registered frame holds, taken from evaluation, with no
render.

`pld-ir snapshot` gives a frame's 2D draws in paint order: each a path (a resource of
the package, or points evaluated for the frame), the transform to frame units, a fill or
a stroke, and an sRGB-encoded colour with its opacity. `quantities` turns them into the
box each registered quantity's ink occupies, by the same geometry (`measure.ink_box`) and
the same grouping the generator applies to Manim's objects
(`generators/v10_composed.py`, `boxes`), so the two sides differ only in whose objects
they are.
"""
from __future__ import annotations

import json
import struct
import subprocess
from pathlib import Path

import numpy as np

import measure
from palladion.ir import container
from palladion.ir import schema_fb as fb

MOVE, LINE, QUAD, CUBIC, CLOSE = range(5)  # PathVerb (cpp/ir/schema/common.fbs)
ARITY = {MOVE: 1, LINE: 1, QUAD: 2, CUBIC: 3, CLOSE: 0}
MITER = 0  # LineJoin.Miter
BUTT = 0  # LineCap.Butt


def f32(text: str) -> float:
    """A float as `pld-ir` prints one: `f32:` and its bits in hex."""
    return struct.unpack(">f", bytes.fromhex(text.removeprefix("f32:")))[0]


def cubics(verbs, points) -> tuple[list[np.ndarray], list[bool]]:
    """A path's subpaths as cubic control points, four per curve (a line and a quadratic
    raised to the cubic that draws the same curve), and for each whether a Close ends it:
    a stroke is joined at its start only there, however near its ends lie."""
    points = np.asarray(points, dtype=float).reshape(-1, 2)
    out, closed, curves, at, start, cursor = [], [], [], 0, None, None

    def flush(by_close=False):
        nonlocal curves
        if curves:
            out.append(np.array(curves).reshape(-1, 2))
            closed.append(by_close)
        curves = []

    for verb in verbs:
        p = points[at:at + ARITY[int(verb)]]
        at += len(p)
        if verb == MOVE:
            flush()
            start = cursor = p[0]
        elif verb == LINE:
            curves.append([cursor, cursor + (p[0] - cursor) / 3, cursor + 2 * (p[0] - cursor) / 3, p[0]])
            cursor = p[0]
        elif verb == QUAD:
            curves.append([cursor, cursor + 2 * (p[0] - cursor) / 3, p[1] + 2 * (p[0] - p[1]) / 3, p[1]])
            cursor = p[1]
        elif verb == CUBIC:
            curves.append([cursor, p[0], p[1], p[2]])
            cursor = p[2]
        elif verb == CLOSE:
            if not np.allclose(cursor, start, atol=1e-12):
                curves.append([cursor, cursor + (start - cursor) / 3, cursor + 2 * (start - cursor) / 3, start])
            flush(by_close=True)  # what follows without a MoveTo starts a new subpath at the same point
            cursor = start
        else:
            raise ValueError(f"a path verb this reader does not know: {verb}")
    flush()
    if at != len(points):
        raise ValueError("a path's verbs and points do not match")
    return out, closed


def named(rgb) -> str | None:
    """The registered colour an sRGB-encoded colour is, within two codes a channel."""
    codes = [round(255 * v) for v in rgb]
    return next((n for n, c in measure.COLOURS.items() if max(abs(a - b) for a, b in zip(codes, c)) <= 2), None)


def draws(pld_ir: str, package: Path, frame: int) -> list[dict]:
    """The overlay's draws at `frame`: for each, its colour's name (None when it is not a
    registered colour), its opacity, and the box of its ink in frame units. The frame must
    be the registered one, 16:9 and 8 units high over black: boxes in units and a level
    read from an opacity mean what they do only there."""
    resources = {h: data for h, data in container.read(Path(package).read_bytes()).resources}
    out = subprocess.run([pld_ir, "snapshot", str(package), "--frame", str(frame)], capture_output=True, text=True,
                         check=True)
    snapshot = json.loads(out.stdout)
    view = snapshot["view"]
    size = (f32(view["frame_size"]["x"]), f32(view["frame_size"]["y"]))
    ground = tuple(f32(view["background"][k]) for k in "xyz")
    registered = (measure.FRAME_HEIGHT * measure.WIDTH / measure.HEIGHT, measure.FRAME_HEIGHT)
    if not np.allclose(size, registered, rtol=1e-6) or ground != (0.0, 0.0, 0.0):
        raise ValueError(f"the frame is {size} over {ground}, not the registered {registered} over black")
    (step,) = snapshot["overlay"]["steps"]  # one shutter step: no motion blur is asked for
    found = []
    for d in step.get("draws", []):
        geometry = d["geometry"]["value"]
        if d["geometry"]["type"] == "PathGeometry":
            data = fb.PathData.GetRootAs(resources[bytes(geometry["path"]["bytes"])], 0)
            verbs, points = data.VerbsAsNumpy(), data.PointsAsNumpy()
        else:
            verbs = geometry["verbs"]
            points = [[f32(p["x"]), f32(p["y"])] for p in geometry["points"]]
        a, b, c, e, tx, ty = (f32(v) for v in d["transform"]["m"])  # x' = a x + c y + tx, y' = b x + e y + ty
        local, closed = cubics(verbs, points)
        subpaths = [s @ np.array([[a, b], [c, e]]) + [tx, ty] for s in local]
        stroke = d.get("stroke")
        if stroke is not None and (stroke.get("join", MITER) != MITER or stroke.get("cap", BUTT) != BUTT):
            raise ValueError("a stroke with a join or cap `measure.ink_box` does not draw")
        box = measure.ink_box(subpaths, filled=stroke is None,
                              stroke_width=f32(stroke["width"]) if stroke else 0.0,
                              miter_limit=f32(stroke["miter_limit"]) if stroke and "miter_limit" in stroke else 4.0,
                              closed=closed)
        colour = d["paint"]["value"]["color"]
        found.append({"colour": named([f32(colour[k]) for k in "xyz"]),
                      "opacity": f32(colour["w"]) * f32(d["opacity"]), "box": box})
    return found


def quantities(found: list[dict], registered: list[dict]) -> list[dict | None]:
    """Each registered quantity's box over the draws of a frame, None where nothing wears
    it: the union of the draws of its colour, inside its window when it has one, with how
    many draws that is. A visible draw of a colour the scene does not register is refused,
    as the generator refuses one in Manim's scene: it could cover what is measured."""
    worn = {q["colour"] for q in registered}
    if any(d["colour"] not in worn and d["opacity"] > 0 and d["box"] is not None for d in found):
        raise ValueError("a visible draw wears a colour the scene does not register")
    out = []
    for q in registered:
        members = []
        for d in found:
            if d["colour"] != q["colour"] or d["box"] is None or d["opacity"] <= 0:
                continue
            box = d["box"]
            if "window" in q:
                x0, x1 = sorted((q["window"][0], q["window"][2]))
                y0, y1 = sorted((q["window"][1], q["window"][3]))
                if not (x0 <= box[0] and box[2] <= x1 and y0 <= box[1] and box[3] <= y1):
                    if box[2] > x0 and box[0] < x1 and box[3] > y0 and box[1] < y1:
                        raise ValueError(f"a {q['colour']} draw straddles a window")
                    continue
            members.append(d)
        got = measure.union([d["box"] for d in members])
        if got is not None:
            got["opacity"] = max(d["opacity"] for d in members)
            got["draws"] = len(members)
            if got["opacity"] < measure.MIN_PLATEAU:
                got = None
        out.append(got)
    return out
