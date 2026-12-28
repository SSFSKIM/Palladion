"""A figure that a script builds of bones, solids and skins."""
import importlib.util
import tomllib
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion.core import Light
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.figures import made, vrm
from palladion.figures.figure import Figure as Plain
from palladion.rig.tests.test_figure import values

FPS = 20


def arm(**more):
    """A post, an arm of two, a tail of three that is one tube, and no body, eyes or legs."""
    boom, stick = P.Line3D((0, 0, .5), (0, -.45, .95), .05), P.Box(.08, .5, .08).shift((0, -.7, .8))
    tail = P.Cylinder(.03, .6, direction=(0, 1, 0)).move_to((0, .3, .5))
    f = P.Figure.made("arm", {"hook": ("stick", (0, -.95, .6)), "post": (0, 0, 0), "boom": ("post", (0, 0, .5)), "stick": ("boom", (0, -.45, .95)),
                              "tail 1": ("post", (0, 0, .5)), "tail 2": ("tail 1", (0, .2, .5)), "tail 3": ("tail 2", (0, .4, .5))},
                      parts={"post": P.Box(.2, .2, .5).shift((0, 0, .25)), "boom": boom, "stick": [stick]}, skins=P.Skin(tail, along=("tail 1", "tail 2", "tail 3"), to=(0, .6, .5), shapes={"fat": lambda p: p * (2, 1, 1)}),
                      limbs={"hook": {"bones": ("boom", "stick", "hook")}}, own={"swing": ["post turn.z 1"], "wag": ["tail 2 turn.z 1", "tail 3 turn.z 1"], "fat": ["key:fat 1"]}, **more)
    return f, boom, stick, tail


def test_its_parts_go_with_its_bones_as_in_its_plain_form(pld_ir, tmp_path):  # noqa: F811
    s = P.Scene(fps=FPS)
    f, boom, stick, tail = arm()
    s.add(f)
    f.rotate(.7).shift((1, 2, 0))
    poses = {(.1, .6): {"swing": .8, "hook": {"at": (.6, 1.4, 1.0)}}, 1.0: {"wag": .5, "fat": 1}}
    play = P.Act(f, poses)
    s.play(play, stick.animate.set_color(P.RED))
    s.wait(.1)
    rows, act = values(s, tmp_path, pld_ir), f.act(poses, alive=0)
    t = np.minimum(np.arange(len(rows)) / round(play.seconds * FPS), 1) * play.seconds
    S = act.state(t)
    for bone in ("boom", "stick"):  # their places at rest are the figure's own
        M = S.matrix(bone) @ f.plain.rig.bones[bone]["back"]
        assert np.abs(np.array([[float.fromhex(v) for v in r[f"at {bone}, as built"]["properties"]["translation"]] for r in rows]) - M[:, :3, 3]).max() < 2e-6
    assert np.ptp(M[:, :3, 3], 0).max() > .15
    # What it reaches for is where the hook is, in the scene.
    A, b = f._stands_at()
    at = A @ S.matrix("hook")[-1, :3, 3] + b
    assert np.allclose(at, (.6, 1.4, 1.0), atol=1e-3)  # round the turn of the post it is on, which is a word's


def test_what_hangs_lies_as_it_was_made_where_a_card_has_the_body_reach_too_far():
    """A ball that it is to stay out of may be drawn around it: that keeps it from going in further, and doesn't lift it off where it is."""
    spots = [(0, 0, 1.0), (0, .05, .8), (0, .08, .6)]
    ways = {}
    for r in (.01, .30):
        f = P.Figure.made("post", {"post": (0, 0, 0), "a": ("post", spots[0]), "b": ("a", spots[1])}, parts={"post": P.Box(.05, .05, 1).shift((0, 0, .5))}, own={"nods": ["post turn.x 1"]},
                          hangs={"tail": {"bones": ["a", "b"], "to": spots[2], "gives": [.5, .5], "falls": 0, "before": [["post", 0, 0, .7, r]]}})
        for nods in (0.0, .5):
            S = f.act({0: {"nods": nods}}, alive=0).state([1.0])
            ways[r, nods] = np.stack([S.matrix(b)[0, :3, :3] for b in ("a", "b")])
    assert np.abs(ways[.30, 0.0] - ways[.01, 0.0]).max() < .06
    assert np.abs(ways[.01, .5] - ways[.01, 0.0]).max() > .1


def test_a_script_says_a_lamp_as_a_modellers_file_does(tmp_path):
    spec = importlib.util.spec_from_file_location("lamp", Path(__file__).parents[4] / "tools/figures/lamp.py")
    lamp = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(lamp)
    (tmp_path / "lamp.glb").write_bytes(lamp.glb(shape := lamp.lamp()))
    folder = vrm.Source(tmp_path / "lamp.glb").write(tmp_path / "lamp")
    (folder / "lamp.card.toml").write_text(lamp.CARD)
    parts = {}
    for (bone, _), (ps, ts) in shape.parts.items():
        parts.setdefault(bone, []).append(P.Mesh(np.concatenate(ps), np.concatenate(ts), normals="smooth"))
    of_file, built = Plain(str(folder)), P.Figure.made("lamp", {n: tuple(at) if up is None else (up, at) for n, (up, at) in lamp.BONES.items()}, parts=parts, **tomllib.loads(lamp.CARD)).plain
    poses = {.5: {"gaze": (.8, -1, .1)}, 1.2: {"hips": {"turn": .5}, "chest": {"nod": .4}}, 1.6: {"gaze": (-.3, -1, .6), "head": {"tilt": .3}}}
    t = np.linspace(0, 2, 9)
    A, B = (f.act(poses).state(t) for f in (of_file, built))
    for bone in lamp.BONES:
        assert np.abs(A.matrix(bone)[:, :3] @ of_file.rig.bones[bone]["back"] - B.matrix(bone)[:, :3] @ built.rig.bones[bone]["back"]).max() < 1e-6, bone  # the file's numbers are of 32 bits
    size = lambda f: np.concatenate([m.points for m in f.file.skins.meshes.values()])  # noqa: E731
    assert np.allclose(size(of_file).min(0), size(built).min(0), atol=1e-6) and np.allclose(size(of_file).max(0), size(built).max(0), atol=1e-6)


def test_a_skin_bends_where_its_joints_are(tmp_path):
    f, _, _, tail = arm()
    F = f.plain
    name, = f.meshes
    m = F.file.skins.meshes[name]
    assert len(m.points) > 300 and np.allclose(np.bincount(m.p, m.w, m.n), 1)  # the cylinder had points at its ends alone
    long = m.points[:, 1]
    of = {n: np.bincount(m.weight_point[m.weight_group == g], m.weight[m.weight_group == g], m.n) for g, n in enumerate(m.meta["groups"])}
    assert (of["tail 1"][long < .1] == 1).all() and (of["tail 3"][long > .55] == 1).all() and np.allclose(of["tail 2"][abs(long - .2) < .02], .5, atol=.1)
    points = F.file.skins.points(name, F.rig(F.said({c: v for c, v in F.pose({"wag": 1.0}).items()}, 1), 1), "end")[0]
    assert points[:, 0].min() < -.25 and abs(points[long < .05][:, 0]).max() < .031
    fat = F.file.skins.points(name, F.rig(F.said({c: v for c, v in F.pose({"fat": 1.0}).items()}, 1), 1), "end")[0]
    assert np.allclose(fat, m.points * (2, 1, 1), atol=1e-6)
    assert tail.node.type_name == "Cylinder" and tail.set_color(P.RED) is tail and "wag" in f.words()


def test_a_skin_over_a_whole_body_goes_with_the_chain_that_is_near():
    ball = P.Sphere(radius=.3).stretch(2, 1).move_to((0, 0, .5))
    legs = {f"{s} {k}": (up and f"{s} {up}" or "spine", (x * .15, y, z)) for s, x in (("left", 1), ("right", -1)) for k, up, y, z in (("hip", None, 0, .4), ("foot", "hip", 0, 0))}
    f = P.Figure.made("blob", {"spine": (0, .5, .5), "neck": ("spine", (0, -.3, .5)), **legs}, skins=[P.Skin(ball, along=[("spine", "neck"), ("left hip", "left foot"), ("right hip", "right foot")])])
    m, = f.plain.file.skins.meshes.values()
    of = {n: np.bincount(m.weight_point[m.weight_group == g], m.weight[m.weight_group == g], m.n) for g, n in enumerate(m.meta["groups"])}
    low = m.points[:, 2] < .25
    assert of["left hip"][low & (m.points[:, 0] > .05)].min() > .35 > .2 > of["left hip"][low & (m.points[:, 0] < -.05)].max()
    assert of["neck"][m.points[:, 1] < -.5].min() > .8


def test_weights_of_ones_own_and_a_mesh_shaded_flat():
    X, F = np.array([(0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0)], float), [(0, 1, 2), (0, 2, 3)]
    W = np.array([(1, 0), (1, 0), (0, 1), (.25, .75)])
    f = P.Figure.made("sheet", {"a": (0, 0, 0), "b": ("a", (0, 1, 0))}, skins=P.Skin(P.Mesh(X, F), along=("a", "b"), weights=W))
    m, = f.plain.file.skins.meshes.values()
    assert m.n == 4 and sorted(np.bincount(m.weight_point, m.weight * m.weight_group, 4)) == [0, 0, .75, 1]


def test_a_lamp_a_line_and_words_on_a_part(pld_ir, tmp_path):  # noqa: F811
    s, light = P.Scene(fps=FPS), Light(kind="rectangle", size=(.05, .05))
    light.aim((0, -1, 0), illuminance=20)
    f = P.Figure.made("sign", {"foot": (0, 0, 0), "top": ("foot", (0, 0, 1))}, parts={"top": [P.Mobject(light).move_to((0, -.1, 1)), P.Circle(.1).rotate(P.PI / 2, P.RIGHT).move_to((0, -.05, 1.1))]}, own={"nods": ["top turn.x 1"]})
    s.add(f)
    s.play(P.Act(f, {.4: {"nods": .5}}))
    rows = values(s, tmp_path, pld_ir)
    P.Figure.made("sign", {"foot": (0, 0, 0)}, parts={"foot": P.Text("open")})  # whose size nobody knows here
    assert len(rows) >= 8 and any("line" in n for n in f.plain.file.skins.meshes) and f.meshes == []


def test_six_legs_walk_and_stand(tmp_path):
    limbs, bones = {}, {"body": (0, 0, .4)}
    for k, y in enumerate((-.3, 0, .3)):
        for s, x in (("left", 1), ("right", -1)):
            n = f"{s} {k}"
            bones |= {f"{n} hip": ("body", (.1 * x, y, .4)), f"{n} knee": (f"{n} hip", (.3 * x, y, .5)), f"{n} foot": (f"{n} knee", (.4 * x, y, 0))}
            limbs[f"{n} leg"] = {"bones": (f"{n} hip", f"{n} knee", f"{n} foot"), "stands": True}
    f = P.Figure.made("ant", bones, parts={"body": P.Box(.2, .8, .15).move_to((0, 0, .4))}, limbs=limbs, body={"hips": "body"})
    assert len(f.plain.legs) == 6
    s = P.Scene(fps=FPS)
    s.add(f)
    s.play(P.Walk(f, by=1.0))
    assert np.allclose(np.asarray(f["body"].get_center(), float), (0, -1.0, .4), atol=.02)


def test_what_it_refuses():
    bones = {"a": (0, 0, 0), "b": ("a", (0, 0, 1))}
    for more, error, says in ((dict(parts={"c": P.Box()}), KeyError, "no bone 'c'"), (dict(parts={}, colour={}), TypeError, "colour"), (dict(skins=P.Skin(P.Box(), along=("a", "z"))), KeyError, "'z'"),
                              (dict(skins=P.Skin(P.Text("x"), along=("a", "b"))), TypeError, "no faces")):
        with pytest.raises(error, match=says):
            P.Figure.made("one", bones, **more)
    with pytest.raises(ValueError, match="each other"):
        P.Figure.made("one", {"a": ("b", (0, 0, 0)), "b": ("a", (0, 0, 1))})
    with pytest.raises(KeyError, match="hangs from 'z'"):
        P.Figure.made("one", {"a": ("z", (0, 0, 0))})
    with pytest.raises(TypeError, match="names of bones"):
        P.Skin(P.Box(), along=(1, 2))


def test_the_key_is_what_it_is_made_of():
    of = lambda x: made.Made("one", {"a": (0, 0, 0), "b": ("a", (0, 0, 1))}, parts={"a": P.Box(x, 1, 1)}).key  # noqa: E731
    assert of(1) == of(1) != of(1.01)


def test_a_copy_goes_by_itself(pld_ir, tmp_path):  # noqa: F811
    s = P.Scene(fps=FPS)
    f, *_ = arm()
    g = f.copy().shift((2, 0, 0))
    s.add(f, g)
    s.play(P.Act(g, {.4: {"swing": 1.0}}))
    assert abs(float(f["hook"].get_center()[0])) < 1e-6 and float(g["hook"].get_center()[0]) > 2.5


def test_a_hose_is_fast_at_both_ends():
    f = P.Figure.made("arm", {"post": (0, 0, 0), "h 1": ("post", (.1, 0, .4)), "h 2": ("h 1", (.1, -.2, .3)), "boom": ("post", (0, 0, .5)), "stick": ("boom", (0, -.45, .95)), "hook": ("stick", (0, -.95, .6))},
                      limbs={"hose": {"bones": ("h 1", "h 2"), "to": (.05, -.45, .7)}, "hook": {"bones": ("boom", "stick", "hook")}}, places={"elbow": ("stick", .05, -.45, .7)}, stands={"hose": {"at": "elbow"}}, own={"swing": ["post turn.z 1"]})
    F = f.plain
    S = F.rig(F.said(dict(F.pose({"swing": .7, "hook": {"at": (-.3, -.6, .5)}}).items()), 1), 1)
    B, end = F.rig.bones, np.array((.05, -.45, .7, 1))
    assert np.allclose(*((S.matrix(b) @ B[b]["back"] @ end)[0, :3] for b in ("h 2", "stick")), atol=1e-6)


def test_a_hook_that_is_level_stays_so():
    for level in (True, False):
        f = P.Figure.made("arm", {"post": (0, 0, 0), "boom": ("post", (0, 0, .5)), "stick": ("boom", (0, -.45, .95)), "hook": ("stick", (0, -.95, .6))}, limbs={"hook": {"bones": ("boom", "stick", "hook"), "level": level}}, own={"swing": ["post turn.z 1"]})
        F = f.plain
        S = F.rig(F.said(dict(F.pose({"swing": .7, "hook": {"at": (.3, -.6, .5)}}).items()), 1), 1)
        assert (S.matrix("hook")[0, 2, 2] > 1 - 1e-6) == level and np.allclose(S.matrix("hook")[0, :3, 3], (.3, -.6, .5), atol=1e-3)


def test_pieces_that_lie_edge_to_edge_come_apart():
    X, F = np.array([(0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0), (0, 1, 0), (1, 1, 0), (1, 2, 0), (0, 2, 0)], float), [(0, 1, 2), (0, 2, 3), (4, 5, 6), (4, 6, 7)]
    f = P.Figure.made("lid", {"a": (0, 0, 0), "b": ("a", (0, 1, 0))}, skins=P.Skin(P.Mesh(X, F), along=("a", "b"), weights=[(1, 0)] * 4 + [(0, 1)] * 4))
    m, = f.plain.file.skins.meshes.values()
    assert m.n == 8
    of = np.bincount(m.weight_point, m.weight * m.weight_group, 8)
    assert sorted(zip(m.points[:, 1], of)) == [(0, 0), (0, 0), (1, 0), (1, 0), (1, 1), (1, 1), (2, 1), (2, 1)]


def crane(level=True, **more):
    return P.Figure.made("crane", {"post": (0, 0, 0), "boom": ("post", (0, 0, .5)), "stick": ("boom", (0, -.45, .95)), "hook": ("stick", (0, -.95, .6))}, parts={"hook": P.Box(.1, .1, .1).move_to((0, -.95, .6))},
                         limbs={"hook": {"bones": ("boom", "stick", "hook"), "level": level}}, own={"swing": ["post turn.z 1"], "tips": ["post turn.x 1"], "leans": ["post turn.y 1"], "lifts": ["stick turn.x 1"], "spins": ["hook turn.z 1"]}, **more)


@pytest.mark.parametrize("goal", [{}, {"hook": {"at": (.3, -.6, .5)}}])
def test_a_hook_stays_level_whatever_it_hangs_from(goal, pld_ir, tmp_path):  # noqa: F811
    pose = {"swing": .7, "tips": .3, "leans": -.2, "lifts": .3, **goal}
    M = []
    for level in (True, False):
        F = crane(level).plain
        M.append(F.rig(F.said(dict(F.pose(pose).items()), 1), 1).matrix("hook")[0])
        assert (M[-1][2, 2] > 1 - 1e-6) == level
    assert np.allclose(M[0][:3, 3], M[1][:3, 3], atol=1e-6)
    s, f = P.Scene(fps=FPS), crane(loose=False)
    s.add(f)
    s.play(P.Act(f, {.4: {**pose, "spins": .5}}))
    s.wait(.1)
    q = [float.fromhex(v) for v in values(s, tmp_path, pld_ir)[-1]["at hook, as built"]["properties"]["rotation"]]
    F = f.plain
    S = F.rig(F.said(dict(F.pose({**pose, "spins": .5}).items()), 1), 1)
    x, y, z, w = q  # as its plain form has it
    assert abs(x) + abs(y) < 1e-6 and np.allclose(S.matrix("hook")[0, :2, 0], (1 - 2 * z * z, 2 * z * w), atol=1e-6)
    if not goal:  # and goes on being turned by a word
        assert abs(2 * np.arctan2(z, w)) > .9


def test_a_level_end_goes_on_being_turned_by_its_word_before_and_after_it_is_put_somewhere(pld_ir, tmp_path):  # noqa: F811
    s, f = P.Scene(fps=FPS), crane(loose=False)
    s.add(f)
    s.play(P.Act(f, {.4: {"swing": .5, "spins": .5}}))
    s.play(P.Act(f, {.4: {"hook": {"at": (.3, -.6, .5)}}, 1.0: {"hook": None}}))
    s.wait(.1)
    rows, F = values(s, tmp_path, pld_ir), f.plain
    own = F.rig(F.said(dict(F.pose({"swing": .5, "spins": .5}).items()), 1), 1).matrix("hook")[0]
    for row in (rows[int(.4 * FPS)], rows[-1]):
        z, w = (float.fromhex(v) for v in row["at hook, as built"]["properties"]["rotation"][2:])
        assert np.allclose(own[:2, 0], (1 - 2 * z * z, 2 * z * w), atol=1e-4)


def test_a_limb_waits_for_the_one_that_it_hangs_from():
    f = P.Figure.made("two", {"post": (0, 0, 0), "a 1": ("post", (0, 0, .5)), "a 2": ("a 1", (0, -.4, .7)), "a 3": ("a 2", (0, -.8, .5)), "b 1": ("a 3", (0, -.9, .5)), "b 2": ("b 1", (0, -1.0, .8)), "b 3": ("b 2", (0, -1.3, .6)),
                              "far": ("post", (.5, 0, .2)), "far 2": ("far", (.5, 0, .3)), "far 3": ("far 2", (.5, 0, .4)), "far 4": ("far 3", (.5, 0, .45)), "c 1": ("far 4", (.5, 0, .5)), "c 2": ("c 1", (.5, -.3, .8)), "c 3": ("c 2", (.5, -.6, .5))},
                      limbs={k: {"bones": tuple(f"{k} {i}" for i in (1, 2, 3))} for k in "abc"}, places={"on c": ("c 3", .5, -.6, .5)})
    F = f.plain
    S = F.rig(F.said(dict(F.pose({"a": {"at": "on c"}, "b": {"at": (.4, -.9, .9)}, "c": {"at": (.3, -.4, .6)}}).items()), 1), 1)
    assert np.allclose(S.matrix("a 3")[0, :3, 3], (.3, -.4, .6), atol=1e-3) and np.allclose(S.matrix("b 3")[0, :3, 3], (.4, -.9, .9), atol=1e-3)


def test_one_of_lamps_alone_has_a_middle_and_is_gone_to():
    f = P.Figure.made("glow", {"a": (0, 0, 0), "b": ("a", (0, 0, 1))}, parts={"b": P.Mobject(Light(kind="rectangle", size=(.1, .1)))}).shift((0, -2, 0))
    assert np.allclose(np.asarray(f.get_center(), float), (0, -2, .5))
    cart = P.Figure.made("cart", {"a": (0, 0, .2)}, parts={"a": P.Sphere((0, 0, .2), .2)}, goes={"rolls": ["a"]})
    assert P.Walk(cart, to=f)._way.far[0][1] < -.5
    bones = {"hub": (0, 0, .6)} | {f"{s} {k}": (up and f"{s} {up}" or "hub", (x * .2, y, z)) for s, x in (("left", 1), ("right", -1)) for k, up, y, z in (("hip", None, 0, .6), ("knee", "hip", -.05, .3), ("foot", "knee", 0, 0))}
    legs = P.Figure.made("legs", bones, limbs={f"{s} leg": {"bones": (f"{s} hip", f"{s} knee", f"{s} foot"), "stands": True} for s in ("left", "right")}, body={"hips": "hub"})
    assert P.Walk(legs, by=1.0)._way.far[0][1] == pytest.approx(-1.0)


def test_a_bone_may_be_called_keys():
    f = P.Figure.made("piano", {"case": (0, 0, 0), "keys": ("case", (0, -.3, .5)), "keys 2": ("keys", (0, -.4, .5))}, parts={"case": P.Box()}, own={"tips": ["keys turn.x 1"], "fat": ["key:fat 1"]},
                      skins=P.Skin(P.Box(1, .2, .1).move_to((0, -.4, .5)), along=("keys",), shapes={"fat": lambda p: p * (2, 1, 1)}))
    F = f.plain
    assert F.rig.bones["keys"]["parent"] == "case"
    S = F.rig(F.said(dict(F.pose({"tips": .5, "fat": 1.0}).items()), 1), 1)
    P0 = F.file.skins.points(f.meshes[0], S, "end")[0]
    assert np.ptp(P0[:, 0]) == pytest.approx(2.0) and np.allclose(S.matrix("keys")[0, :3, 3], (0, -.3, .5)) and S.matrix("keys")[0, 2, 2] < .95


def test_a_shape_goes_round_by_its_middle():
    f = P.Figure.made("lid", {"head": (0, 0, 0)}, parts={"head": P.Box()}, own={"shut": ["key:shut 1"], "aside": ["key:shut.mid 1"]},
                      skins=P.Skin(P.Box(1, .2, .1), along=("head",), shapes={"shut": (lambda p: p + (0, 0, -1), lambda p: p + (0, -.2, 0)), "shut.mid": lambda p: p + (.3, 0, 0)}))
    F = f.plain
    at = lambda **much: F.file.skins.points(f.meshes[0], F.rig(F.said(dict(F.pose(much).items()), 1), 1), "end")[0].mean(0)  # noqa: E731
    assert np.allclose([at(), at(shut=.5), at(shut=1.0)], [(0, 0, 0), (0, -.2, -.5), (0, 0, -1)], atol=1e-6)
    assert np.allclose(at(aside=1.0), (.3, 0, 0), atol=1e-6)  # one that is only called so goes by itself


def test_two_look_at_each_other_who_are_told_each_other_whole(pld_ir, tmp_path):  # noqa: F811
    s = P.Scene(fps=FPS)

    def bot(name):
        return P.Figure.made(name, {"post": (0, 0, 0), "top": ("post", (0, 0, 1))}, parts={"top": P.Box(.3, .3, .3).move_to((0, 0, 1.1))}, body={"head": [("top", 1.0)]}, eyes={"left": ("top", .05, -.15, 1.1), "right": ("top", -.05, -.15, 1.1), "reach": (1, 1, 1)})
    a, b = bot("a"), bot("b").shift((1, -1, .4))
    s.add(a, b)
    s.play(P.Act(a, {.6: {"gaze": b}}), P.Act(b, {.6: {"gaze": a}}))
    values(s, tmp_path, pld_ir)
    x = a.plain
    assert ("gaze", "at") not in a.get_pose() and x.sees
