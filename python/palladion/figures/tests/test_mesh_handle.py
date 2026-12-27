"""Author on a named part of the skin without creating another draw."""
import pytest

import palladion as P
from palladion.ir import schema_fb as fb
from palladion.shader.tests.test_materials import Worn, marble

from .test_stage import file  # noqa: F401


def test_the_material_goes_on_the_mesh_the_rig_bends(file):  # noqa: F811
    actor = P.Figure(file, alive=0)
    other = actor.copy()
    face = actor.mesh("face")
    face.material = marble(grain=actor.control("blink"))
    assert actor.mesh("face").material is face.material
    assert other.mesh("face").material is None
    scene = P.Scene()
    scene.add(actor, other)
    scene.wait(.2)
    w = Worn(scene)
    assert len(w.surfaces) == 2 and len(w.shaders) == 1
    assert all(w.table(i, fb.Surface).SourceType() == fb.SurfaceSource.SkinnedMesh for i in w.surfaces)
    assert w.made_of() == [w.shaders[0], 2**32 - 1]


def test_missing_mesh_names_the_choices(file):  # noqa: F811
    actor = P.Figure(file)
    with pytest.raises(KeyError, match="face"):
        actor.mesh("missing")


def test_a_skin_with_several_looks_needs_the_slot(file):  # noqa: F811
    from copy import deepcopy

    from palladion.figures.figure import Figure

    plain = deepcopy(Figure(file))
    plain.file.skins.meshes["face"].slot[::2] = 1
    actor = P.Figure(plain, levels=0)
    with pytest.raises(KeyError, match="face/0.*face/1"):
        actor.mesh("face")
    other = actor.copy()
    with pytest.raises(KeyError, match="face/0.*face/1"):
        other.mesh("face")
    other.mesh("face/1").material = marble()
    assert other.mesh("face/1").material is not None
    assert actor.mesh("face/1").material is None
    actor.mesh("face/1").material = marble()
    assert actor.mesh("face/0").material is None
    assert actor.mesh("face/1").material is not None


def test_a_solid_made_into_a_skin_keeps_its_own_surface():
    from .test_made import arm

    actor, _, _, tail = arm()
    name, = actor.meshes
    assert actor.mesh(name).node is tail.node
