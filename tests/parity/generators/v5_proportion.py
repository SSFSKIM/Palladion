"""Golden: Manim CE 0.20.1's `VMobject.point_from_proportion` over a sweep of proportions
in [0, 1] (C3 V5, M1): both ends, the curve boundaries of the length table (the
proportion at each cumulative length, and the floats either side of it), on paths
built with the path family's methods (`tests/parity/programs.py`'s steps). The
expression form of the kernel (`palladion/mobject/proportion.py`) is checked against
it at each recorded proportion.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_proportion.py

Each case: `steps` (a program that builds the path named `path`), `alphas` and
`points` (Manim's point at each, scene coordinates), both f64.
"""

from __future__ import annotations

import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import numpy as np  # noqa: E402

import manim  # noqa: E402
from _golden import f64, write  # noqa: E402
from programs import run as run_program  # noqa: E402

RING = [[math.cos(t) * 1.3 + 0.2, math.sin(t) * 0.8 - 0.1, 0.0] for t in np.linspace(0, 2 * math.pi, 9)]
RING[-1] = RING[0]

PATHS = {
    "square of equal sides": [
        ["new", "path", "VMobject"],
        ["do", "path", "set_points_as_corners", [[[-1.0, -1.0, 0.0], [1.0, -1.0, 0.0], [1.0, 1.0, 0.0],
                                                  [-1.0, 1.0, 0.0], [-1.0, -1.0, 0.0]]]]],
    "smooth ring": [["new", "path", "VMobject"], ["do", "path", "set_points_smoothly", [RING]]],
    "bowed cubic, handles outside the anchors": [
        ["new", "path", "VMobject"], ["do", "path", "start_new_path", [[0.0, 0.0, 0.0]]],
        ["do", "path", "add_cubic_bezier_curve_to", [[0.4, 2.2, 0.0], [1.7, -1.6, 0.0], [2.0, 0.3, 0.0]]]],
    "corners of unequal sides, one of no length": [
        ["new", "path", "VMobject"],
        ["do", "path", "set_points_as_corners", [[[0.0, 0.0, 0.0], [3.0, 0.0, 0.0], [3.0, 0.0, 0.0],
                                                  [3.0, 0.5, 0.0], [1.0, 2.0, 0.0]]]]],
    "two subpaths apart": [
        ["new", "path", "VMobject"], ["do", "path", "start_new_path", [[-2.0, 0.0, 0.0]]],
        ["do", "path", "add_line_to", [[-1.0, 0.0, 0.0]]], ["do", "path", "start_new_path", [[1.0, 1.0, 0.0]]],
        ["do", "path", "add_line_to", [[2.0, -0.5, 0.0]]], ["do", "path", "add_line_to", [[2.5, 0.5, 0.0]]]],
    "a curve, then a new path's start (a trailing anchor)": [
        ["new", "path", "VMobject"], ["do", "path", "start_new_path", [[0.0, 0.0, 0.0]]],
        ["do", "path", "add_cubic_bezier_curve_to", [[0.5, 1.0, 0.0], [1.5, 1.0, 0.0], [2.0, 0.0, 0.0]]],
        ["do", "path", "add_line_to", [[2.0, -1.0, 0.0]]], ["do", "path", "start_new_path", [[3.0, 2.0, 0.0]]]],
    "a line, shifted and turned": [
        ["new", "path", "VMobject"], ["do", "path", "set_points_as_corners", [[[-1.0, 0.0, 0.0], [2.0, 0.0, 0.0]]]],
        ["do", "path", "rotate", [0.7]], ["do", "path", "shift", [[0.5, -1.0, 0.0]]]],
}


def proportions(path) -> np.ndarray:
    """0 and 1, an even sweep, and each curve boundary of the table with its neighbours."""
    lengths = [length for _, length in path.get_curve_functions_with_lengths()]
    total = sum(lengths)
    alphas = set(np.linspace(0.0, 1.0, 41).tolist())
    current = 0
    for length in lengths[:-1]:
        current += length
        a = current / total
        alphas.update(x for x in (a, np.nextafter(a, 0.0), np.nextafter(a, 1.0)) if 0.0 <= x <= 1.0)
    return np.array(sorted(alphas))


def case(name: str, steps: list) -> dict:
    path = run_program(steps, manim, manim.ManimColor, lambda step, v: None)["path"]
    alphas = proportions(path)
    points = np.array([path.point_from_proportion(float(a)) for a in alphas], dtype=float)
    return {"name": name, "steps": steps, "alphas": f64(alphas), "points": f64(points)}


if __name__ == "__main__":
    out = write("v5_proportion", [case(n, s) for n, s in PATHS.items()], __file__)
    print(f"{out.name}: {len(PATHS)} cases, {out.stat().st_size} bytes")
