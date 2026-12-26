"""The animations of a model's file: read as the file says, and played on the timeline."""

import numpy as np
import pytest

import palladion as P
from palladion.ir.diagnostics import DiagnosticError
from palladion.three_d import gltf

from .gltf_maker import Maker
from .test_gltf import read
from .test_model import robot  # noqa: F401  (a fixture)


def value(curve, u: float) -> np.ndarray:
    at = np.interp(u, curve.knots, np.arange(len(curve.knots))) * (len(curve.samples) - 1) / (len(curve.knots) - 1)
    k = min(int(at + 1e-9), len(curve.samples) - 1 if curve.steps else len(curve.samples) - 2)
    return curve.samples[k] if curve.steps else curve.samples[k] + (curve.samples[k + 1] - curve.samples[k]) * (at - k)


def moving(m, node: int, path: str, times, values, kind="LINEAR", name="go") -> None:
    """Another channel of the file's animation of that name."""
    found = next((a for a in m.doc.get("animations", []) if a["name"] == name), None)
    if found is None:
        m.add("animations", name=name, channels=[], samplers=[])
    a = found or m.doc["animations"][-1]
    a["samplers"].append({"input": m.rows(times), "output": m.rows(values), "interpolation": kind})
    a["channels"].append({"sampler": len(a["samplers"]) - 1, "target": {"node": node, "path": path}})


def one(path, times, values, kind="LINEAR") -> gltf.Motion:
    m = Maker()
    m.add("nodes", mesh=m.triangle(), name="part")
    moving(m, 0, path, times, values, kind)
    found = read(m)
    assert found.motions == ("go",) and "animations" not in found.left
    return found.motion(0)


def test_places_between_keys_on_and_off_a_grid_run_straight():
    for times in ([1, 2, 4], [1, 1.337, 4]):
        got = one("translation", times, [(0, 0, 0), (3, 1, 2), (3, 7, 2)])
        assert got.seconds == 3 and len(got.curves[0].samples) <= 4  # from its first key to its last
        first = (times[1] - 1) / 3
        assert np.allclose(value(got.curves[0], first / 2), (1.5, -1, .5), atol=1e-6)  # y up is z up, z is -y
        assert np.allclose(value(got.curves[0], first), (3, -2, 1), atol=1e-6)
        assert np.allclose(value(got.curves[0], (first + 1) / 2), (3, -2, 4), atol=1e-6)


def test_a_step_holds_until_the_next_key():
    got = one("scale", [0, .25, 1], [(1, 1, 1), (2, 3, 4), (5, 5, 5)], "STEP").curves[0]
    assert [tuple(value(got, u)) for u in (0, .24, .26, .99, 1)] == [(1, 1, 1), (1, 1, 1), (2, 4, 3), (2, 4, 3), (5, 5, 5)]


def test_turns_go_round_evenly_the_short_way():
    half = np.sqrt(.5)
    got = one("rotation", [0, 1], [(0, 0, 0, 1), (0, -half, 0, -half)]).curves[0]  # the other sign of 90 degrees about y
    for u in np.linspace(0, 1, 23):
        q = value(got, u)
        q = q / np.linalg.norm(q)
        assert np.allclose(2 * np.arctan2(q[2], q[3]), u * np.pi / 2, atol=1e-4) and np.allclose(q[:2], 0)


def test_a_smooth_curve_is_the_files_cubic():
    keys = [(0, 0, 0), (0, 0, 0), (4, 0, 0), (-2, 0, 0), (3, 0, 0), (0, 0, 0)]  # slope in, value, slope out
    got = one("translation", [0, 2], keys, "CUBICSPLINE").curves[0]
    for u in np.linspace(0, 1, 31):
        want = (u**3 - 2 * u**2 + u) * 2 * 4 + (3 * u**2 - 2 * u**3) * 3 + (u**3 - u**2) * 2 * -2
        assert abs(value(got, u)[0] - want) < 3.1e-4


def test_many_keys_of_no_grid_stay_within_bounds():
    rng = np.random.default_rng(3)
    times = np.sort(rng.random(200)) * 9
    got = one("translation", times, np.cumsum(rng.normal(size=(200, 3)), 0)).curves[0]
    assert len(got.samples) <= gltf._MANY + 1 and len(got.knots) == 2


@pytest.mark.parametrize("says, change", [
    ("do not rise", lambda a: a["samplers"][0].update(input=a["samplers"][1]["input"])),
    ("has 2 times and", lambda a: a["samplers"][0].update(interpolation="CUBICSPLINE")),
    ("interpolation is 'x'", lambda a: a["samplers"][0].update(interpolation="x")),
    ("is not one of the 2", lambda a: a["channels"][0].update(sampler=9)),
    ("path is 'colour'", lambda a: a["channels"][0]["target"].update(path="colour")),
    (r"path is \"\['scale'\]\"", lambda a: a["channels"][0]["target"].update(path=["scale"])),
    ("twice", lambda a: a["channels"].append(a["channels"][0])),
])
def test_a_broken_animation_is_named(says, change):
    m = Maker()
    m.add("nodes", mesh=m.triangle(), name="part")
    moving(m, 0, "translation", [0, 1], [(0, 0, 0), (1, 0, 0)])
    moving(m, 0, "scale", [1, 0], [(0, 0, 0), (1, 0, 0)])
    m.doc["animations"][0]["channels"].pop()
    change(m.doc["animations"][0])
    with pytest.raises(gltf.GltfError, match=says):
        read(m).motion(0)


def wave(m):
    """The left arm turns a quarter about the file's up and back; the head rises by one, then stands."""
    moving(m, 2, "rotation", [0, 1, 2], [(0, 0, 0, 1), (0, np.sqrt(.5), 0, np.sqrt(.5)), (0, 0, 0, 1)], name="wave")
    moving(m, 1, "translation", [0, 1], [(.25, 1, .25), (.25, 2, .25)], name="wave")


def test_it_plays_beside_the_authors_own_moves(robot):  # noqa: F811
    r = robot(wave)
    assert r.motions() == "wave (2 s)"
    arm, head, hand = (np.array(r[n].get_center()) for n in ("left arm", "head", "left arm/hand"))
    scene = P.Scene()
    scene.add(r)
    walk = r.motion()
    assert walk.run_time == 2
    scene.play(walk, r.animate(run_time=2).shift((5, 0, 0)))
    assert np.allclose(r["head"].get_center(), head + (5, 0, 2))
    assert np.allclose(r["left arm"].get_center(), arm + (5, 0, 0), atol=1e-6)
    scene.play(r.motion("wave", run_time=1, rate_func=lambda t: t / 2))
    # a quarter about up carries the hand, in front of its shoulder at (3, -1, ...), to the right of it
    assert not np.allclose(r["left arm/hand"].get_center(), hand + (5, 0, 0), atol=.1)
    scene.play(r.motion("wave", times=3))
    assert np.allclose(r["left arm/hand"].get_center(), hand + (5, 0, 0), atol=1e-6)
    assert scene.to_wire() and scene.to_wire(at=1.5)


def test_a_copy_plays_it_with_its_own_parts(robot):  # noqa: F811
    r = robot(wave)
    other = r.copy()
    before = np.array(r["head"].get_center())
    scene = P.Scene()
    scene.add(r, other)
    scene.play(other.motion("wave"))
    assert np.allclose(r["head"].get_center(), before) and np.allclose(other["head"].get_center(), before + (0, 0, 2))


@pytest.mark.parametrize("stretched", [None, "at a line", "by a play"])
def test_a_part_turned_before_takes_the_files_place(robot, stretched):  # noqa: F811
    r = robot(wave)
    plain = robot()
    r["left arm"].rotate(1.0)
    if stretched == "at a line":
        r["left arm"].stretch(2, 0)
    scene = P.Scene()
    scene.add(r)
    scene.play(P.Rotate(r["left arm"], P.PI / 2, axis=P.RIGHT))
    if stretched == "by a play":
        scene.play(r["left arm"].animate.stretch(2, 0))
    scene.play(r.motion("wave"))
    for side in P.LEFT, P.RIGHT, P.UP, P.OUT:
        assert np.allclose(r["left arm/hand"].get_edge_center(side), plain["left arm/hand"].get_edge_center(side), atol=1e-6)
    assert scene.to_wire()


def test_a_model_hung_on_another_keeps_its_own(robot):  # noqa: F811
    r = robot(wave)
    sword = r.copy()
    r["left arm"].add(sword)
    mine, its = np.array(r["body/head"].get_center()), np.array(sword["head"].get_center())
    scene = P.Scene()
    scene.add(r)
    scene.play(r.motion("wave"))
    assert np.allclose(r["body/head"].get_center(), mine + (0, 0, 2)) and np.allclose(sword["head"].get_center(), its, atol=1e-6)
    scene.play(sword.motion("wave"))
    assert np.allclose(sword["head"].get_center(), its + (0, 0, 4), atol=1e-6)  # below a part twice as large


def test_what_is_left_out_keeps_its_time(robot):  # noqa: F811
    def late(m):
        moving(m, 1, "translation", [1, 1.5], [(0, 0, 0), (0, 4, 0)], name="blink")
        times = m.rows([.5, 4.5])
        a = m.doc["animations"][-1]
        a["samplers"].append({"input": times, "output": m.rows([0, 1])})
        a["channels"].append({"sampler": 1, "target": {"node": 0, "path": "weights"}})
    r = robot(late)
    assert r.motions() == "blink (4 s, from 0.5 s on in the file): moves morph targets (body), not drawn moving yet"
    blink = r.motion(without="morph targets")
    got = r._motions.read(0, ()).curves[0]
    assert blink.run_time == 4 and np.allclose(value(got, .25), (0, 0, 4)) and np.allclose(value(got, .125), 0)


def test_what_cannot_be_played_is_said(robot):  # noqa: F811
    with pytest.raises(DiagnosticError, match="has no animations"):
        robot().motion("wave")
    r = robot(wave)
    with pytest.raises(DiagnosticError, match="no animation is named 'Wave'; there is 'wave'"):
        r.motion("Wave")
    r = robot(lambda m: moving(m, 1, "rotation", [0, 1], [(0, 0, 0, 1)] * 2, name="nod"))
    with pytest.raises(DiagnosticError, match="has 2 animations; there is 'wave', 'nod'"):
        r.motion()


def test_one_that_bends_a_skin_is_refused_and_its_rest_plays():
    m = Maker()
    points = [(0, 0, 0), (1, 0, 0), (0, 1, 0)]
    mesh = m.add("meshes", primitives=[{"attributes": {"POSITION": m.rows(points), "JOINTS_0": m.rows([(0, 1, 0, 0)] * 3, np.uint8),
                                                       "WEIGHTS_0": m.rows([(.5, .5, 0, 0)] * 3)}}])
    m.add("nodes", name="root", children=[1, 2])
    m.add("nodes", name="skin", mesh=mesh, skin=0)
    m.add("nodes", name="hip", children=[3])
    m.add("nodes", name="knee")
    m.add("skins", joints=[2, 3])
    m.add("scenes", nodes=[0])
    moving(m, 0, "translation", [0, 1], [(0, 0, 0), (1, 0, 0)])  # carries mesh and joints alike
    found = read(m)
    assert not found.motion(0).lacks and len(found.motion(0).curves) == 1
    moving(m, 3, "translation", [0, 1], [(0, 0, 0), (1, 0, 0)])
    found = read(m)
    assert found.motion(0).lacks == {"skeletons": ["knee"]} and len(found.motion(0, ("skeletons",)).curves) == 1
