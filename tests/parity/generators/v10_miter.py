"""Golden: a stroked corner of 20 degrees, which the pinned Manim draws mitred (C3 V10;
composite `AD` on stroke join, cap and miter limit: Cairo's defaults as Manim leaves them,
a miter up to 10 half-widths long).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v10_miter.py

One case: a red triangle of Manim's default stroke width, no fill, whose right corner is
20 degrees, so its miter is 1 / sin(10 degrees) = 5.76 half-widths long: under Cairo's
limit of 10, over a limit of 4. `geometry` is the box of its ink as `measure.ink_box`
gives it at Cairo's limit, (x, y, width, height) in units; `points` its three corners.
The generator renders the frame with the release and reads it with `measure.read`, and
refuses to write unless that reading lies with the mitred box and well away from the
bevelled one, so the golden says what Manim draws and not what this file assumes.
"""

from __future__ import annotations

import math
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent)]

import manim  # noqa: E402
import numpy as np  # noqa: E402
from manim import tempconfig  # noqa: E402

import measure  # noqa: E402
from _golden import f64, write  # noqa: E402

POINTS = [[-3.0, 0.5, 0.0], [-3.0, -0.5, 0.0], [-3.0 + 0.5 / math.tan(math.radians(10)), 0.0, 0.0]]


def main() -> None:
    with tempfile.TemporaryDirectory() as media, tempconfig({
            "pixel_width": measure.WIDTH, "pixel_height": measure.HEIGHT, "frame_rate": 30, "dry_run": True,
            "disable_caching": True, "media_dir": media, "verbosity": "ERROR", "progress_bar": "none",
            "background_color": manim.BLACK}):
        triangle = manim.Polygon(*POINTS, color=manim.PURE_RED)
        scene = manim.Scene()
        scene.add(triangle)
        scene.renderer.update_frame(scene)
        frame = np.array(scene.renderer.get_frame())
        width = triangle.get_stroke_width() * 0.01
        assert width == 0.04 and triangle.get_fill_opacity() == 0, (width, triangle.get_fill_opacity())
        mitred = measure.union([measure.ink_box(triangle.get_subpaths(), filled=False, stroke_width=width)])
        bevelled = measure.union([measure.ink_box(triangle.get_subpaths(), filled=False, stroke_width=width,
                                                  miter_limit=4.0)])
    read = measure.read(frame[:, :, :3], measure.COLOURS["red"])
    right = lambda b: b["x"] + b["width"] / 2  # noqa: E731
    tip = (right(mitred) - right(bevelled)) / measure.PIXEL
    off = (right(mitred) - right(read)) / measure.PIXEL
    print(f"the miter reaches {tip:.1f} px past the bevel; Manim's frame reads {off:.2f} px inside the miter's tip")
    # A tip this sharp is read inside itself (its last pixels hold little ink), and still far past the bevel.
    assert 0 <= off < 0.4 * tip, (off, tip)
    case = {"scene": "SharpStrokedCorner", "colour": "red", "stroke_width": width, "points": f64(POINTS),
            "geometry": f64([mitred[k] for k in ("x", "y", "width", "height")]),
            "miter_past_bevel_px": tip, "manim_reads_inside_tip_px": off}
    print(write("v10_miter", [case], __file__))


if __name__ == "__main__":
    main()
