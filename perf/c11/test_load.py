"""What `load` counts, on paths whose areas are known."""
import math
import subprocess

import numpy as np
import pytest

from palladion.core import Group, Path, Scene
from perf.c11 import load, suite


def test_area_inside_the_frame():
    square = np.array([(0., 0.), (4, 0), (4, 4), (0, 4)])
    assert load.clipped_area(square, 10, 10) == 16
    assert load.clipped_area(square, 2, 3) == 6
    assert load.clipped_area(square[::-1], 2, 3) == -6
    assert load.clipped_area(square + 20, 2, 3) == 0


def test_curves_and_holes_count_by_their_winding():
    k = .5523
    circle = np.array([(1, 0), (1, k), (k, 1), (0, 1), (-k, 1), (-1, k), (-1, 0), (-1, -k), (-k, -1), (0, -1), (k, -1), (1, -k), (1, 0)], float)
    verbs = [0, 3, 3, 3, 3, 4]
    ring = load.contours([*verbs, *verbs], np.concatenate([2*circle, circle[::-1]]))
    assert len(ring) == 2
    assert sum(load.clipped_area(c, 9, 9) for c in ring) == pytest.approx(3*math.pi, rel=.01)


@pytest.mark.skipif(not suite.IR.is_file(), reason="needs pld-ir")
def test_what_is_in_view_moved_and_new(tmp_path):
    def square(size, x, **kw):
        p = Path([0, 1, 1, 1, 4], [(0, 0), (size, 0), (size, size), (0, size)], **kw)
        p.stroke_width, p.fill_opacity, p.translation = 0, 1, (x, 0, 0)
        return p

    scene = Scene(fps=10, frame_height=10, aspect=1)
    beat = scene.beat(1)
    still, away, slides, clear = square(2, -4), square(2, 40), Group(square(2, 0)), square(2, 2)
    slides.tween("translation", to=(1, 0, 0), during=beat)
    clear.opacity, still.stroke_width = 0, .5
    scene.add(still, away, slides, clear)
    scene.timeline = beat
    wire, out = tmp_path/"s.wire", tmp_path/"s.pldn"
    scene.write_wire(wire)
    subprocess.run([suite.IR, "build", wire, "-o", out], check=True, capture_output=True)
    row = load.frame_load(out, 5)
    assert row == dict(frame=5, paths=2, points=8, ink=.08, strokes=1, reshaped=0, moved=1)  # an outline adds no path
    assert load.frame_load(out, 0)["reshaped"] == 2  # nothing before it
