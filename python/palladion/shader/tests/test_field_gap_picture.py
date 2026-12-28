"""A boolean shown= on a numerical paint must not turn a curved mask into a row of blocks."""
import os
import subprocess

import numpy as np
import pytest

import palladion as P
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401


@needs_daemon
@pytest.mark.skipif(not os.environ.get("PALLADION_REQUIRE_GPU"), reason="picture test: needs a rendering device")
def test_a_boolean_gap_has_the_same_soft_outline_as_a_numerical_one(tmp_path, runtime):  # noqa: F811
    # Two equal squares three units either side of centre. A hidden corner has a curved boundary
    # between its neighbours, not just the upper or lower quarter of the square.
    scene = P.Scene()
    for x, kind in ((-3, bool), (3, float)):
        grid = P.Field(dict(heat=np.ones((2, 2)), there=np.array([[1, 0], [1, 1]], dtype=kind)), y=(0, 1), x=(0, 1))
        paint = P.FieldPaint(grid["heat"], shown=grid["there"], palette=["#ffffff", "#ffffff"], color_range=(0, 2), missing="#000000")
        scene.add(P.Square(side_length=4, stroke_width=0, fill_color=paint, fill_opacity=1).move_to((x, 0, 0)))
    out = tmp_path / "out"
    assert P.run(scene, ["--at", "0", "--size", "512x288", "--out", str(out)], script=tmp_path / "gap.py") in (None, 0)
    raw = subprocess.check_output(["ffmpeg", "-nostdin", "-v", "error", "-i", str(out / "gap.frame.png"),
                                   "-f", "rawvideo", "-pix_fmt", "rgb24", "-"])
    image = np.frombuffer(raw, np.uint8).reshape(288, 512, 3)
    left, right = (image[76:212, x - 68:x + 68, 0] for x in (148, 364))
    assert left.min() < 5 and left.max() > 250
    assert np.count_nonzero((left > 10) & (left < 245)) > 20
    np.testing.assert_allclose(left, right, atol=2)
