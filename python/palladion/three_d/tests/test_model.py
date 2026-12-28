"""A model as an author uses it: found beside the script, its parts by name, moved, coloured, read and copied."""

import json
import os

import numpy as np
import pytest

import palladion as P
from palladion.ir.diagnostics import DiagnosticError
from palladion.three_d.model import ModelWarning

from .gltf_maker import Maker

CUBE = np.array([(x, y, z) for x in (0, 1) for y in (0, 1) for z in (0, 1)], float)
FACES = [0, 1, 2, 1, 3, 2, 4, 6, 5, 5, 6, 7, 0, 4, 1, 1, 4, 5, 2, 3, 6, 3, 7, 6, 0, 2, 4, 2, 6, 4, 1, 5, 3, 3, 5, 7]


@pytest.fixture
def robot(tmp_path, monkeypatch):
    """A body with a head and two arms, each arm with a hand; the file's front is +z, its up +y."""
    monkeypatch.setattr("palladion.files.beside", lambda site: tmp_path / "scene.py")
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "blobs"))
    m = Maker()
    steel = m.add("materials", name="steel", pbrMetallicRoughness={"baseColorFactor": [.5, .5, .5, 1]})
    red = m.add("materials", name="red", pbrMetallicRoughness={"baseColorFactor": [1, 0, 0, 1], "metallicFactor": 0})
    cube = m.triangle(CUBE, indices=m.rows(FACES, np.uint16), material=steel)
    two = m.add("meshes", primitives=[dict(m.doc["meshes"][cube]["primitives"][0], material=k) for k in (steel, red)])
    m.add("nodes", name="body", mesh=two, scale=[2, 2, 2], children=[1, 2, 3])
    m.add("nodes", name="head", mesh=cube, translation=[.25, 1, .25], scale=[.5, .25, .5])
    m.add("nodes", name="left arm", children=[4], translation=[1, .5, 0])
    m.add("nodes", name="right arm", children=[5], translation=[-1, .5, 0])
    m.add("nodes", name="hand", mesh=cube, translation=[0, 0, 1])
    m.add("nodes", name="hand", mesh=cube)
    (tmp_path / "palladion.json").write_text(json.dumps({"format": "palladion.project-1", "project": "test"}))

    def make(change=lambda m: None, **kw):
        change(m)
        (tmp_path / "robot.glb").write_bytes(m.glb())
        return P.Model("robot.glb", **kw)
    return make


def test_parts_by_name(robot):
    r = robot()
    assert r["head"].name == "head" and r["body"]["head"] is r["head"] and r["left arm/hand"] is r["left arm"]["hand"]
    assert r["red"] is r["body/red"] and r[0] is r["body"]
    assert r.parts().split("\n") == ["body", "  steel", "  red", "  head (steel)", "  left arm",
                                     "    hand (steel)", "  right arm", "    hand (steel)"]
    with pytest.raises(DiagnosticError, match="2 parts are named 'hand': 'body/left arm/hand', 'body/right arm/hand'"):
        r["hand"]
    with pytest.raises(DiagnosticError, match="no part is named 'Head'; there is 'head'"):
        r["Head"]


def test_all_that_is_made_of_one_material(robot):
    r = robot()
    r.made_of("steel").set_color(P.GREEN)
    assert r["head"].node.base_color == r["body/steel"].node.base_color == r["left arm/hand"].node.base_color
    assert r["red"].node.base_color != r["head"].node.base_color
    assert len(r["left arm"].made_of("steel")) == 1 and len(r.copy().made_of("steel")) == 4
    with pytest.raises(DiagnosticError, match="no part is made of 'Steel': there is 'steel'"):
        r.made_of("Steel")


def test_a_part_or_all_of_it_is_given_a_material_of_the_authors(robot):
    r, stone, moss = robot(), *(P.PaintedMaterial([a, b]) for a, b in (("#333333", "#eeeeee"), ("#113311", "#88aa66")))
    assert r["head"].material is None and r["head"].material_name == "steel"
    r.material = stone
    r["left arm"].material = moss
    assert r["head"].material is r["red"].material is stone and r["left arm"].material is r["left arm/hand"].material is moss and r.material is None
    assert r["head"].node.shader is stone.node and len(r.made_of("steel")) == 4


def test_it_stands_as_in_the_file_z_up_and_as_large_as_said(robot):
    r = robot()
    assert np.allclose([r["head"].get_critical_point(d) @ d for d in map(np.array, (P.OUT, P.LEFT, P.DOWN))], [2.5, -.5, 1.5])
    assert np.allclose(r["left arm"].get_center(), (3, -3, 2))  # one towards +z in the file, so at the front
    big = robot(height=5)
    assert big.height == pytest.approx(5) and robot(depth=3).depth == pytest.approx(3)
    assert np.allclose(big.get_critical_point(P.OUT)[2] - big.get_critical_point(P.IN)[2], big.get_critical_point(P.OUT)[2]) \
        and np.allclose(big.get_critical_point(P.OUT)[2], 5)
    assert np.allclose(big["head"].get_center(), np.array(r["head"].get_center()) * 5 / r.get_critical_point(P.OUT)[2])
    with pytest.raises(TypeError, match="one of width"):
        robot(height=1, width=2)


def test_a_part_moves_takes_a_colour_and_carries_what_it_holds(robot):
    r = robot(height=5)
    hand, arm = np.array(r["left arm/hand"].get_center()), r["left arm"]
    arm.shift((1, 2, 3))
    assert np.allclose(r["left arm/hand"].get_center(), hand + (1, 2, 3))
    r["head"].set_color(P.BLUE).move_to((0, 0, 9))
    assert np.allclose(r["head"].get_center(), (0, 0, 9))
    other = r.copy()
    other["head"].shift(P.OUT)
    assert np.allclose(r["head"].get_center(), (0, 0, 9)) and np.allclose(other["head"].get_center(), (0, 0, 10))
    assert r["head"].node.base_color != r["right arm/hand"].node.base_color
    scene = P.Scene()
    scene.add(r)
    scene.play(r["head"].animate.shift(P.OUT), P.Rotate(r["left arm"], P.PI, axis=P.RIGHT))
    scene.play(r.animate.rotate(1), P.FadeOut(r["right arm"]))
    assert scene.to_wire() and scene.to_wire(at=1.5)


def test_what_it_cannot_bring_is_said(robot):
    with pytest.warns(ModelWarning, match=r"not brought from the file: cameras \(head\)"):
        robot(lambda m: m.doc["nodes"][1].update(camera=0))

    def glass(m):
        m.doc["materials"][1]["extensions"] = {"KHR_materials_transmission": {"transmissionFactor": 1}}
    with pytest.raises(DiagnosticError, match=r"has transmission \(red\), which is not drawn yet.*without=\('transmission',\)"):
        robot(glass)
    with pytest.warns(ModelWarning):
        assert robot(without="transmission")["red"]
    with pytest.raises(ValueError, match="one of 'textures'"):
        robot(without=("glass",))


def test_a_hidden_part_is_said_takes_no_room_and_can_be_shown(robot):
    def hide(m):
        m.doc["nodes"][3]["extensions"] = {"KHR_node_visibility": {"visible": False}}
    with pytest.warns(ModelWarning, match=r"hidden parts \(right arm\), which `.set_opacity\(1\)` shows"):
        r = robot(hide, width=2)
    assert r.parts().endswith("    hand (steel, hidden)") and "left arm\n    hand (steel)\n" in r.parts()
    seen = P.Group(r["steel"], r["left arm"])
    assert np.isclose(seen.get_critical_point(P.RIGHT)[0] - seen.get_critical_point(P.LEFT)[0], 2)
    assert r["right arm/hand"].node.opacity == 0
    assert r["right arm"].set_opacity(1)["hand"].node.opacity == 1


def test_names_with_a_slash_or_a_number_are_found(robot):
    def rename(m):
        for k, name in ((2, "arm"), (3, "arm"), (1, "arm#2"), (4, "L/hand")):
            m.doc["nodes"][k]["name"] = name
    r = robot(rename)
    assert r.parts().split("\n")[3:] == ["  arm#2 (steel)", "  arm", "    L/hand (steel)", "  arm#3", "    hand (steel)"]
    assert r["L/hand"] is r["arm/L/hand"] and r["arm#3/hand"].name == "hand" and r["arm#2"].name == "arm#2"
    scene = P.Scene()
    scene.add(r)
    assert scene.to_wire()


def test_a_file_that_is_not_there_or_no_model_is_said_at_the_authors_line(robot, tmp_path):
    for name, says in (("nobody.glb", "nobody.glb"), ("palladion.json", "asset is missing"), ("/etc/hosts", "outside the project")):
        with pytest.raises(DiagnosticError, match=says) as e:
            P.Model(name)
        assert e.value.code == "MODEL_INVALID" and e.value.file == __file__


def test_what_goes_along_with_a_model_goes_along_with_what_takes_its_place(robot, tmp_path) -> None:
    from palladion.animation.tests.golden import Evaluated

    s, r, flag, ball = P.Scene(fps=10), robot(), P.Square(.1, key="flag").shift((0, 2, 0)), P.Sphere(radius=.2).shift((1, 0, 2))
    s.add(r, flag)
    flag.attach_to(r)
    s.wait(.1)
    here = np.array(r.get_center(), float)
    s.play(P.FadeTransform(r, ball), run_time=.4)
    s.wait(.1)
    ev = Evaluated(os.environ.get("PALLADION_PLD_IR") or pytest.skip("no pld-ir"), s, tmp_path)
    p = ev.points("flag", len(ev.frames) - 1)
    assert np.allclose((p.min(0) + p.max(0)) / 2, (0, 2, 0) + np.array((1, 0, 2)) - here, atol=1e-5)
