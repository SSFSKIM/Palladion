"""Existing live attachments follow the displayed drawing, not the hidden endpoints."""

import numpy as np
import pytest

import palladion as P
from palladion.morph import Transform
from palladion.rate import linear

from .test_transform_owned_build import _run
from .test_transform_typeset_build import daemon, release  # noqa: F401 (fixtures)


@pytest.mark.parametrize("second", [False, True])
def test_live_cell_tracks_each_glyph_through_a_row_move(second, release, pld_ir, tmp_path):
    matrix = P.Matrix([[1, 4], [2, 5]], key="grid")
    cell = matrix.get_entries()[0]
    marker = P.Dot(key="marker").move_to(cell.live.get_center())
    target = P.MathTex("12").move_to(2 * P.RIGHT)
    row = matrix.get_rows()[0]
    s = P.Scene(fps=10)
    s.add(matrix, marker)
    steps = [Transform(cell, target, rate_func=linear, key="expand"),
             row.animate(rate_func=linear).shift(P.UP)]
    if second:
        steps += [Transform(cell, P.MathTex("3").move_to(2 * P.LEFT), rate_func=linear, key="shrink"),
                  row.animate(rate_func=linear).shift(P.DOWN)]
    s.timeline = P.Sequential(*steps, P.Wait(.2))
    ev = _run(s, tmp_path, pld_ir)

    def midpoint(pts):
        return (pts.min(0) + pts.max(0)) / 2

    def dot(f):
        return midpoint(ev.points("marker", f))

    for f in range(10 * len(steps) + 1):
        prefix = "expand" if f < 20 or not second else "shrink"
        drawn = [ev.points(k, f) for k in ev.ids if k.startswith(prefix + ".morph.")
                 and ev.visible(k, f) and float.fromhex(ev.node(k, f)["opacity"]) > 0]
        assert drawn
        points = np.vstack(drawn).reshape(-1, 4, 3)[:, [0, 3], :].reshape(-1, 3)
        np.testing.assert_allclose(dot(f), midpoint(points), atol=2e-6, err_msg=f"frame {f}")
    np.testing.assert_allclose(dot(20) - dot(10), P.UP, atol=1e-6)
    if second:
        np.testing.assert_allclose(dot(40) - dot(30), P.DOWN, atol=1e-6)


def test_alignment_glyphs_do_not_become_permanent_members(release, pld_ir, tmp_path):
    cell = P.MathTex("12")
    follower = P.Dot(key="marker").move_to(cell.live.get_center())
    s = P.Scene(fps=10)
    s.add(cell, follower)
    s.timeline = P.Sequential(
        Transform(cell, P.MathTex("3").shift(P.UP), key="shrink"),
        Transform(cell, P.MathTex("4").shift(P.DOWN), key="next"),
        P.Wait(.1))
    ev = _run(s, tmp_path, pld_ir)
    # At the next cut one glyph should morph to one. Retaining the
    # transparent extra pair causes the held family to grow forever.
    assert [n["key"] for n in ev.nodes if n.get("key", "").startswith("next.morph")
            and n["kind"]["type"] == "Path2D"] == ["next.morph"]
    assert ev.visible("next.morph", 15)
    np.testing.assert_allclose(ev.prop("next.morph", "opacity", 15), [1.], atol=1e-7)
