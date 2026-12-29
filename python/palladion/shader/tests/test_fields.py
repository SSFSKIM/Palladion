"""A field that a shader makes: what the package holds of it, what reads it, and what is refused at the line."""

from __future__ import annotations

from pathlib import Path

import pytest

import palladion as pl
from palladion.ir import schema_fb as fb

POND = Path(__file__).parent / "look" / "pond.slang"


def rings(**more):
    return pl.ShaderField(POND, "Rings", **dict(x=(-3, 3), y=(-3, 3), cells=(64, 48), range=(-.2, .2), seconds=pl.expr.time(), half_side=3) | more)


def scene_of(*things) -> list:
    from palladion.ir import container

    s = pl.Scene()
    s.add(*things)
    s.wait(1)
    comp = fb.ScenePackage.GetRootAs(container.read(s.to_wire()).ir).Composition()
    return [comp.Nodes(i).KindType() for i in range(comp.NodesLength())]


def test_a_surface_and_its_material_read_one_field_that_is_made_once():
    z = rings()
    look = pl.ShaderMaterial(POND, "Tinted", rings=z, low=pl.BLUE, high=pl.WHITE)
    got = scene_of(pl.ParametricSurface(lambda u, v: (u, v, z(u, v)), u_range=(-3, 3), v_range=(-3, 3), material=look))
    assert got.count(fb.NodeKind.SampledField) == 1 and got.count(fb.NodeKind.Shader) == 2


def test_a_field_that_only_rows_read_brings_its_shader():
    z = rings()
    rows = pl.Rows(x=[1., 2.], place=lambda r: (r.x, 0, z(r.x, 0)), size=lambda r: 1 + z(r.x, 1, width=.5))
    got = scene_of(pl.Copies(pl.Cube(), rows))
    assert got.count(fb.NodeKind.SampledField) == got.count(fb.NodeKind.Shader) == 1
    with pytest.raises(ValueError, match="made by a shader"):
        float(rows[1].place[2])
    stored = pl.Field([0., .25, .125], x=(0, 2))
    rows = pl.Rows(x=[.5, 1.5], place=lambda r: (r.x, 0, stored(r.x)))
    assert float(rows[1].place[2]) == .1875


def test_places_and_cells():
    f = rings().column.field
    assert (f.axes[0].first, f.axes[0].step, f.axes[0].count) == (-3, 6 / 63, 64)
    f = rings(x=(0, 8, "repeat"), cells=(64, 48)).column.field
    assert (f.axes[0].step, f.axes[0].past) == (8 / 64, "repeat")


def test_a_copy_is_made_by_itself():
    a = rings()
    b = a.copy()
    b.set(half_side=2)
    assert b.column.field is not a.column.field and b.column.field.columns[0].maker is b.node


@pytest.mark.parametrize("more, says", [
    (dict(cells=64), "whole numbers"), (dict(cells=(64, 0)), "whole numbers"), (dict(x=(1, 1)), "the first place"),
    (dict(x=(0, 1, "again")), "the first place"), (dict(range=3), "the least"), (dict(range=(1, 0)), "least"),
])
def test_what_is_refused(more, says):
    with pytest.raises(ValueError, match=says):
        rings(**more)


def test_no_label_reads_what_only_the_frame_knows():
    with pytest.raises(ValueError, match="made by a shader"):
        float(rings(seconds=1.0)(0, 0))


def test_a_field_that_only_a_formula_reads_and_that_stands_still_is_on_the_scene_with_its_shader():
    z = rings(seconds=1.0)
    got = scene_of(pl.ParametricSurface(lambda u, v: (u, v, z(u, v)), u_range=(-3, 3), v_range=(-3, 3), color=pl.RED))
    assert got.count(fb.NodeKind.SampledField) == 1 and got.count(fb.NodeKind.Shader) == 1
