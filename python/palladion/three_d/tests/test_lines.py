"""Thin lines on a formula's surface: which has them unasked, how many, and what becomes of them as `Create` uncovers it."""

import math

import pytest

import palladion as P
from palladion import expr as X
from palladion.core import SurfaceLines
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError


def counts(**given):
    lines = P.ParametricSurface(lambda u, v: (u, v, u * v), resolution=(8, 8), **given).node.lines
    return lines and (lines.u, lines.v)


def test_a_surface_coloured_by_value_has_lines_and_one_of_a_stated_colour_has_none():
    assert counts() == counts(color_by="x") == counts(lines=True) == counts(lines=True, color=P.BLUE)
    assert counts(color=P.BLUE) is counts(lines=False) is None
    assert counts(lines=(10, 36)) == (11, 37)  # cells, with a line at each end
    assert counts(lines=6) == (7, 7)
    assert counts(lines=(0, 4)) == (0, 5)
    own = SurfaceLines(3, 4, (1, 0, 0), .5, .02)
    assert P.ParametricSurface(lambda u, v: (u, v, 0), lines=own).node.lines is own


@pytest.mark.parametrize("size", [.01, 1, 1000])
def test_the_cells_are_about_as_long_as_wide_whatever_the_size(size):
    wide = P.ParametricSurface(lambda u, v: (u, v, 0), u_range=(0, 4 * size), v_range=(0, size)).node.lines
    assert wide.u - 1 == pytest.approx(4 * (wide.v - 1), rel=.35)
    ring = P.ParametricSurface(lambda u, v: (size * u * X.cos(v), size * u * X.sin(v), 0), u_range=(0, 1), v_range=(0, math.tau)).node.lines
    assert ring.v > ring.u


@pytest.mark.parametrize("lines", [(0, 0), (1, 2, 3), 2.5, (-1, 4), "many"])
def test_what_says_no_number_of_cells_is_refused(lines):
    with pytest.raises(DiagnosticError, match="how many cells"):
        P.ParametricSurface(lambda u, v: (u, v, 0), lines=lines)


def test_the_lines_stay_in_place_as_create_uncovers_the_surface():
    scene = P.Scene()
    made, bare = (P.ParametricSurface(lambda u, v: (u, v, 0), resolution=(4, 4), lines=lines) for lines in ((4, 4), False))
    scene.play(P.Create(made), P.Create(bare))
    package = fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir)
    stated = [{package.Composition().Nodes(i).Properties(k).Id() for k in range(package.Composition().Nodes(i).PropertiesLength())}
              & {fb.PropertyId.TrimStart, fb.PropertyId.TrimEnd}
              for i in range(package.Composition().NodesLength()) if package.Composition().Nodes(i).KindType() == fb.NodeKind.Surface]
    assert stated == [{fb.PropertyId.TrimStart, fb.PropertyId.TrimEnd}, set()]
