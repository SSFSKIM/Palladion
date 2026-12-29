"""A rig on the SDK: its parts follow its joints, and everything that is done to it is an ordinary change of values."""

from __future__ import annotations

import ast
import importlib
import inspect
import json
import math
import subprocess
import textwrap
from fractions import Fraction
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.mobject import manim_math as mm
from palladion.rig.acting import Act, Walk
from palladion.rig.figure import Limb, Rig

D = P.DEGREES
FPS = 10


def girl(**kw) -> Rig:
    g = Rig(joints={"hips": (0, 1.9), "chest": (0, 2.8), "neck": (0, 3.25), "head": (0, 3.8), "shoulder": (.4, 3.0), "elbow": (.8, 2.4),
                    "hand": (.95, 1.7), "hip": (.2, 1.8), "knee": (.24, 1.0), "foot": (.22, .12)},
            chains={"body": "hips chest neck head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot"}, sides=("arm", "leg"), **kw)
    for side in ("left", "right"):
        g.add(Limb(width=(.34, .27, .2), color=P.BLUE, key=f"{side} trouser"), on=f"{side} leg")
        g.add(Limb(width=(.28, .23, .17), color=P.RED, key=f"{side} sleeve"), on=f"{side} arm")
        g.add(P.Dot(radius=.13, key=f"{side} palm").move_to(g[f"{side} hand"]), on=f"{side} hand")
    g.add(Limb(width=(.85, .75, .3), color=P.RED, key="coat"), on="body")
    g.add(P.Circle(.5, key="face").move_to((0, 3.9, 0)), on="head")
    return g


def values(scene, tmp, pld_ir) -> list[dict]:  # noqa: F811
    """What the engine evaluates at each frame, by the nodes' keys."""
    (tmp / "s.wire").write_bytes(scene.to_wire())
    run = lambda *a: subprocess.run([pld_ir, *a], capture_output=True, text=True, check=True).stdout  # noqa: E731
    run("build", str(tmp / "s.wire"), "-o", str(tmp / "s.pldn"))
    ids = {str(n["id"]): n.get("key") for n in json.loads(run("dump", str(tmp / "s.pldn")))["composition"]["nodes"]}
    return [{ids[k]: n for k, n in json.loads(line)["nodes"].items() if ids.get(k)}
            for line in run("evaluate", str(tmp / "s.pldn")).splitlines()]


def place(frame: dict, key: str) -> np.ndarray:
    return np.array([float.fromhex(v) for v in frame[key]["properties"]["translation"][:2]])


def watched(scene, *things, of="") -> list[str]:
    """Dots of the scene that go where `things` are, by their keys."""
    out = []
    for i, t in enumerate(things):
        d = P.Dot(key=f"{of} at {t.name} {i}").move_to(t.live)
        scene.add(d)
        out.append(d.key)
    return out


def keys(scene, tmp, pld_ir, *extra, at=None) -> list[str]:  # noqa: F811
    (tmp / "k.wire").write_bytes(scene.to_wire() if at is None else scene.to_wire(at=at))
    subprocess.run([pld_ir, "build", str(tmp / "k.wire"), "-o", str(tmp / "k.pldn")], check=True, capture_output=True)
    out = subprocess.run([pld_ir, "keys", str(tmp / "k.pldn"), *extra], check=True, capture_output=True, text=True).stdout
    return [json.loads(line)["frame_key"] for line in out.splitlines()]


@pytest.mark.parametrize("kind", (P.Rig, P.Face, P.Head, P.Drawings), ids=lambda c: c.__name__)
def test_no_private_method_of_a_figure_has_the_name_of_one_of_every_object(kind) -> None:
    """It would be called in that one's place, with what that takes."""
    plain = lambda f: f.__func__ if isinstance(f, (classmethod, staticmethod)) else f  # noqa: E731
    takes = lambda f: list(inspect.signature(f).parameters)  # noqa: E731
    first = lambda name, of: next((c for c in of.__mro__ if name in vars(c)), None)  # noqa: E731
    names = [n for n in dir(kind) if n.startswith("_") and not n.startswith("__") and n != "_original__init__"]
    pairs = [(n, a, b) for n in names if (a := first(n, kind)) is not (b := first(n, P.Mobject)) and b is not None]
    methods = [(n, a, *f) for n, a, b in pairs if all(map(inspect.isfunction, f := (plain(vars(a)[n]), plain(vars(b)[n]))))]
    assert methods and not [f"{a.__name__}.{n}" for n, a, ours, theirs in methods if takes(ours) != takes(theirs)]


def test_no_field_of_a_figure_has_the_name_of_one_that_the_core_keeps_on_any_object() -> None:
    """It would be read in that one's place, without a word: what a head stands on as how it stands before the camera. The core puts its own on an object from outside,
    or by the object's `__dict__`."""
    here = Path(P.__file__).parent
    for f in (here / "rig").glob("*.py"):
        importlib.import_module(f"palladion.rig.{f.stem}")
    kinds, todo = {}, [P.Mobject]
    while todo:
        todo += todo.pop().__subclasses__()
        kinds |= {(c.__module__, c.__name__): c for k in todo for c in k.__mro__ if c.__module__.startswith("palladion.rig.") and ".tests." not in c.__module__}

    def of(node) -> str:
        return getattr(getattr(node, "value", None), "id", "")

    def targets(tree) -> list:
        return [t for n in ast.walk(tree) for t in (n.targets if isinstance(n, ast.Assign) else [n.target] if isinstance(n, ast.AnnAssign) else ())]

    def whose(node) -> bool:
        held = node if isinstance(node, ast.Attribute) and node.attr == "__dict__" else node.args[0] if isinstance(node, ast.Call) and getattr(node.func, "id", "") == "vars" and node.args else None
        return held is not None and (of(held) or getattr(held, "id", "")) not in ("c", "compiler")

    ours, core = {}, {}
    for c in kinds.values():
        for t in targets(ast.parse(textwrap.dedent(inspect.getsource(c)))):
            for x in t.elts if isinstance(t, ast.Tuple) else [t]:
                if of(x) == "self":
                    ours.setdefault(x.attr, c.__name__)
    for f in (*(here / "mobject").glob("*.py"), here / "timeline" / "shapes.py"):  # and what an object becomes keeps
        if f.name == "animate.py":  # which asks what is said in a chain, and not an object
            continue
        tree = ast.parse(f.read_text())
        found = [x.attr for t in targets(tree) for x in (t.elts if isinstance(t, ast.Tuple) else [t]) if isinstance(x, ast.Attribute) and of(x) not in ("self", "")]
        for n in ast.walk(tree):
            if isinstance(n, ast.Subscript) and whose(n.value):
                found.append(getattr(n.slice, "value", None))
            elif isinstance(n, ast.Call) and isinstance(n.func, ast.Attribute) and n.func.attr in ("get", "pop", "setdefault") and whose(n.func.value):
                found.append(getattr(n.args[0], "value", None))
            elif isinstance(n, ast.Compare) and getattr(n.left, "id", "") == "name":  # what a copy asks of each of its fields
                found += [getattr(c, "value", None) for c in n.comparators]
        core |= {n: f.name for n in found if isinstance(n, str) and n.startswith("_") and not n.startswith("__")}
    assert {"_stands", "_distance", "_was", "_copy_of", "_restood", "_edge", "_goes_with", "_shows"} <= core.keys() and "_carried_by" in ours
    assert not [f"{ours[n]}.{n}, as in {core[n]}" for n in sorted(core.keys() & ours.keys())]


def test_the_figure_stands_as_it_was_drawn() -> None:
    g = girl()
    assert np.allclose(g["left hand"].get_center(), (.95, 1.7, 0)) and np.allclose(g["right hand"].get_center(), (-.95, 1.7, 0))
    assert np.allclose(g["right arm"][0].get_center()[0], -g["left arm"][0].get_center()[0])
    assert g.get_height() == pytest.approx(4.4 - .02, abs=.02)
    assert dict(g.get_pose()) == dict(g.rest)


def test_the_script_reads_the_pose_where_it_is(pld_ir, tmp_path) -> None:  # noqa: F811
    """Before the film, after a play, after a line: the engine has the joints where the script reads them."""
    g, s = girl(), P.Scene(fps=FPS)
    up = g.pose({"right shoulder": 115 * D, "right elbow": 50 * D, "body": -5 * D})
    g.set_pose({"left elbow": 30 * D}).shift(P.LEFT)
    s.add(g)
    hand, other = watched(s, g["right hand"], g["left hand"])
    reads = [(g["right hand"].get_center(), g["left hand"].get_center(), g["right arm"][0].get_center())]
    s.play(Act(g, {.5: up}, push=0))
    s.wait(.5)
    reads.append((g["right hand"].get_center(), g["left hand"].get_center(), g["right arm"][0].get_center()))
    assert g.get_pose()["right elbow", "turn"] == pytest.approx(50 * D) and g["right hand"].get_angle() == pytest.approx(-(115 + 50 + 5 / 3) * D)
    s.play(g.animate.shift(2 * P.RIGHT))
    s.wait(.5)
    g["right elbow"].rotate(-20 * D)
    reads.append((g["right hand"].get_center(), g["left hand"].get_center(), g["right arm"][0].get_center()))
    s.wait(.5)
    f = values(s, tmp_path, pld_ir)
    for frame, (right, left, _) in zip((f[0], f[9], f[-1]), reads):
        assert np.allclose(place(frame, hand), right[:2], atol=1e-6) and np.allclose(place(frame, other), left[:2], atol=1e-6)
    assert np.linalg.norm(reads[1][0] - reads[0][0]) > 1.5 and np.linalg.norm(reads[1][2] - reads[0][2]) > .5


def test_an_act_goes_round_and_round() -> None:
    """A wing or a fish: nothing stops between one round and the next, and the end of a limb trails."""
    g, s = girl(), P.Scene(fps=FPS * 4)
    s.add(g)
    a = Act(g, {.25: {"left arm": 60 * D}, .5: {"left arm": -60 * D}}, times=4, overlap=.05, push=0)
    assert a.seconds == 2
    s.play(a)
    t = np.linspace(0, 2.0, 81)
    elbow, hand = (a._ways[f"left {j}", "swing"](t) for j in ("elbow", "hand"))
    assert np.allclose(elbow[20:41], elbow[40:61], atol=1e-9) and np.ptp(elbow[20:41]) == pytest.approx(40 * D * 1.5, rel=.4)
    later = [np.argmax(np.correlate(w[20:61] - w[20:61].mean(), elbow[20:61] - elbow[20:61].mean(), "full")) - 40 for w in (elbow, hand)]
    assert later[0] == 0 and later[1] >= 2
    with pytest.raises(ValueError, match="times"):
        Act(g, {.25: g.rest}, times=0)


def test_joints_that_wait_for_one_another_are_named_as_the_figure_names_them(pld_ir, tmp_path) -> None:  # noqa: F811
    g, s = girl(), P.Scene(fps=FPS)
    rope = P.Dot().move_to(g["left hand"].live.get_center())
    s.add(g, rope)
    g["left shoulder"].set_angle(.1 * rope.live.get_center()[0])
    s.wait(1)
    (tmp_path / "s.wire").write_bytes(s.to_wire())
    said = subprocess.run([pld_ir, "build", str(tmp_path / "s.wire"), "-o", str(tmp_path / "s.pldn")], capture_output=True, text=True).stderr
    assert "EXPR_READ_CYCLE" in said and "test_figure.py" in said
    for joint in ("left shoulder", "left hand"):
        assert f'Joint \\"{joint}\\"' in said


def test_the_right_hand_stays_on_the_left_when_nobody_moves_it(pld_ir, tmp_path) -> None:  # noqa: F811
    """A pose names what it moves: two acts at once move an arm each, and one begins where the other left the figure."""
    g, s = girl(), P.Scene(fps=FPS)
    s.add(g)
    right, left = watched(s, g["right hand"], g["left hand"])
    s.play(Act(g, {.4: {"right shoulder": 90 * D}}, push=0), Act(g, {.8: {"left shoulder": 45 * D}}, push=0))
    s.play(Act(g, {.5: g.rest}))
    s.wait(.6)
    f = values(s, tmp_path, pld_ir)
    up = np.array([place(x, right) for x in f]), np.array([place(x, left) for x in f])
    assert up[0][5, 1] > 2.7 and up[1][8, 1] > 2.1
    assert np.allclose(up[0][-1], (-.95, 1.7), atol=1e-6) and np.allclose(up[1][-1], (.95, 1.7), atol=1e-6)
    assert np.abs(np.diff(up[0], axis=0)).max() < 1.1  # it never jumps


def test_a_frame_alone_is_the_films(pld_ir, tmp_path) -> None:  # noqa: F811
    g, s = girl(), P.Scene(fps=FPS)
    s.add(g)
    up = g.pose({"right shoulder": 115 * D, "right elbow": 50 * D, "body": -5 * D})
    s.play(Act(g, {.5: up, .8: up | {"right elbow": 15 * D}, 1.5: g.rest}), P.Rotate(g[-1], 10 * D))
    s.play(g["left elbow"].animate.rotate(40 * D), g.animate.scale(.5))
    whole = keys(s, tmp_path, pld_ir)
    for f in range(0, len(whole), 4):
        assert keys(s, tmp_path, pld_ir, "--frames", f"{f}:{f + 1}", at=Fraction(f, FPS)) == [whole[f]]


def test_a_copy_has_its_own_pose(pld_ir, tmp_path) -> None:  # noqa: F811
    g, s = girl(), P.Scene(fps=FPS)
    g.set_pose({"right shoulder": 30 * D})
    twin = g.copy().shift(3 * P.RIGHT)
    assert np.allclose(twin["right hand"].get_center() - g["right hand"].get_center(), 3 * P.RIGHT)
    s.add(g, twin)
    a, b = watched(s, g["right hand"], twin["right hand"])
    s.play(twin.animate.set_pose({"right shoulder": 90 * D}))
    s.wait(.2)
    there = twin["right hand"].get_center()[:2]
    f = values(s, tmp_path, pld_ir)
    assert np.allclose(place(f[0], a), place(f[-1], a), atol=1e-9) and np.linalg.norm(place(f[-1], b) - place(f[0], b)) > 1
    assert np.allclose(place(f[-1], b), there, atol=1e-6)


def test_a_forearm_out_of_a_sleeve(pld_ir, tmp_path) -> None:  # noqa: F811
    """A limb on a part of an arm has its own round ends and goes with the bones there; the figure walks and breathes as without."""
    s, how = P.Scene(fps=FPS), dict(joints={"shoulder": (0, 0), "elbow": (0, -1), "hand": (0, -2)})
    for part in ("fore", "hand"):  # its own spring goes over the arm's
        r = Rig(chains={"arm": "shoulder elbow hand", "fore": "elbow hand"}, loose={part: P.Spring(2, .3), "arm": P.Spring(1, .3)}, **how)
        assert {j: spring.frequency for j, (_, spring) in r._loose.items()} == {"elbow": 1, "hand": 2}
    r = Rig(chains={"fore": "elbow hand", "arm": "shoulder elbow hand"}, **how)
    sleeve, bare = Limb(.4), Limb(.3, color=P.RED)
    r.add(sleeve, on="arm").add(bare, on="fore")
    assert bare.get_height() == pytest.approx(1.3) and bare.get_center()[1] == pytest.approx(-1.5) and r["fore"][0] is bare
    r.set_pose({"arm": 60 * D, "fore": 90 * D})
    a, b = r["elbow"].get_center(), r["hand"].get_center()
    assert np.allclose(bare.get_center(), (a + b) / 2, atol=1e-6) and np.allclose(b - a, (math.sin(120 * D), -math.cos(120 * D), 0), atol=1e-6)
    s.add(r)
    hand, = watched(s, r["hand"])
    s.play(Act(r, {.5: {"fore": 0}}, push=0), P.Wait(.7))
    assert np.allclose(place(values(s, tmp_path, pld_ir)[-1], hand), 2 * np.array([math.sin(30 * D), -math.cos(30 * D)]), atol=1e-6)
    joints, chains = ({"hips": (0, 1.9), "chest": (0, 2.8), "head": (0, 3.8), "shoulder": (.4, 3.0), "elbow": (.8, 2.4), "hand": (.95, 1.7), "hip": (.2, 1.8),
                       "knee": (.24, 1.0), "foot": (.22, .12)}, {"body": "hips chest head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot"})
    plain = Rig(joints=joints, chains=chains, sides=("arm", "leg"), alive=1)
    more = Rig(joints=joints, chains={"waist": "hips chest", "fore": "elbow hand", **chains}, sides=("fore", "arm", "leg"), alive=1)
    assert more.limbs.back == "body" and more.limbs.arm_chains == plain.limbs.arm_chains and more.limbs.legs == plain.limbs.legs
    assert P.Walk(more, by=1).seconds == P.Walk(plain, by=1).seconds


def test_what_goes_with_a_hand_goes_with_it(pld_ir, tmp_path) -> None:  # noqa: F811
    """`always`, `.live` and `.animate.move_to` take a joint as they take any object."""
    g, s = girl(), P.Scene(fps=FPS)
    cup, fly = P.Dot(key="cup"), P.Dot(key="fly")
    cup.always.move_to(g["right hand"])
    s.add(g, cup, fly)
    s.play(Act(g, {.4: {"right shoulder": 90 * D}}))
    s.play(fly.animate.move_to(g["right hand"]))
    s.wait(.1)
    there = g["right hand"].get_center()[:2]
    f = values(s, tmp_path, pld_ir)
    assert np.allclose(place(f[-1], "cup"), there, atol=1e-6)
    assert np.allclose(place(f[-1], "fly"), place(f[-1], "cup"), atol=1e-6)


def test_parts_join_a_figure_that_goes_by_a_value(pld_ir, tmp_path) -> None:  # noqa: F811
    """A part stays where it is seen at that line, one that is placed by a joint lies on that, and a limb lies on its bones, whether the
    figure has gone somewhere before or goes by itself."""
    one = lambda: Rig(joints={"shoulder": (0, 0), "elbow": (0, -1), "hand": (0, -2)}, chains={"arm": "shoulder elbow hand"})  # noqa: E731
    for way in (lambda v: 2 * P.RIGHT, lambda v: P.RIGHT * (2 + X.time()), lambda v: v.value * P.RIGHT):
        v = P.ValueTracker(2)
        s, r = P.Scene(fps=FPS), one().set_pose({"elbow": 90 * D}).shift(way(v))
        r.add(Limb(.2), on="arm")
        by_joint, plain, own = P.Dot(r["hand"].get_center()), P.Dot((3, -1, 0)), P.Dot((3, -1 + .1 * P.ValueTracker(1).value, 0))
        r.add(by_joint, plain, own, on="hand")
        cuff = P.Square(.1, fill_opacity=1).move_to(r["shoulder"].get_center() + .5 * P.DOWN)
        r.add(cuff, on="arm")
        s.add(r)
        at = watched(s, r["hand"], r["shoulder"])
        s.add(*(P.Dot(m.live.get_center(), key=k) for k, m in zip("abcde", (by_joint, plain, own, cuff, r["arm"][0]))))
        s.play(Act(r, {.5: {"elbow": 0}}, push=0), v.animate(run_time=.5).set_value(3))
        s.wait(.2)
        for k, f in enumerate(rows := values(s, tmp_path, pld_ir)):
            hand, top = (place(f, n) for n in at)
            assert all(np.allclose(place(f, n), hand, atol=1e-6) for n in "ab") and np.allclose(np.linalg.norm(place(f, "c") - hand), .1, atol=1e-6), k
            assert np.allclose(place(f, "d"), top + (0, -.5), atol=1e-3)
        assert np.allclose(place(rows[-1], "e") - top, (0, -1), atol=1e-6)
        whole = keys(s, tmp_path, pld_ir)
        assert keys(s, tmp_path, pld_ir, "--frames", "3:4", at=Fraction(3, FPS)) == [whole[3]]
    big = one().scale(2, about_point=P.ORIGIN).add(P.VGroup(limb := Limb(.2)), on="arm")
    assert np.allclose((limb.get_width(), limb.get_height()), (.4, 4.4), atol=1e-6) and big["hand"].get_center()[1] == pytest.approx(-4)
    goes = one().shift(X.time() * P.RIGHT)
    with pytest.raises(ValueError, match="goes by the same value as <Rig>, but another way.*`figure.add"):
        goes.add(P.Dot((X.sin(X.time()), 0, 0)), on="hand")
    with pytest.raises(TypeError, match="its points go by values. Draw it from plain places"):
        goes.add(P.Polygon(*(goes[n].get_center() for n in ("shoulder", "elbow", "hand"))), on="arm")
    with pytest.raises(TypeError, match="goes by a value of its own"):
        one().add(P.Square(.1).shift(X.time() * P.UP), on="arm")


def test_a_bent_limb_reads_as_it_is_bent_once_it_is_off_the_figure() -> None:
    r = Rig(joints={"shoulder": (0, 0), "elbow": (0, -1), "hand": (0, -2)}, chains={"arm": "shoulder elbow hand"})
    r.add(limb := Limb(.3), on="arm")
    r.set_pose({"elbow": 90 * D})
    r.remove(limb)
    there = limb._bent.posed(limb)
    assert not np.allclose(there, limb._pts)
    assert np.allclose(limb.get_start(), there[0]) and np.allclose(limb.get_right()[0], there[mm.anchor_rows(len(there)), 0].max())


def test_it_says_what_there_is_when_a_name_is_wrong() -> None:
    g = girl()
    with pytest.raises(KeyError, match="did you mean.*right hand"):
        g["right hnd"]
    with pytest.raises(KeyError, match="did you mean.*left shoulder"):
        g.pose({"left sholder": 1})
    with pytest.raises(KeyError, match="set_pose.*'left elbow'"):
        g.set(left_elbow=1)
    with pytest.raises(ValueError, match="on="):
        g.add(P.Dot())
    with pytest.raises(ValueError, match="bends along a chain.*'left arm'"):
        g.add(Limb(.2), on="left hand")
    with pytest.raises(TypeError, match="reach"):
        g["left hand"].shift(P.UP)
    with pytest.raises(ValueError, match="another figure's"):
        g.set_pose(girl().rest)
    with pytest.raises(TypeError, match="which have poses"):
        Act(P.Dot(), {})


def test_a_hand_goes_to_a_handle_and_stays_on_it(pld_ir, tmp_path) -> None:  # noqa: F811
    """While the handle moves, while she does; out of reach it goes nearly straight; let go, the arm is the pose's again."""
    g, s = girl().scale(.5, about_point=P.ORIGIN).shift(P.RIGHT), P.Scene(fps=FPS)
    handle = P.Dot(key="handle")
    handle.always.move_to((lambda t: (1.75 + .2 * t.value, 1.3, 0))(t := P.ValueTracker(0)))
    s.add(g, handle)
    hand, other = watched(s, g["left hand"], g["right hand"])
    rest = g["left hand"].get_center()
    s.play(g["left hand"].animate.reach(handle.live.get_center()))
    assert np.allclose(g["left hand"].get_center(), (1.75, 1.3, 0), atol=1e-6)
    s.play(t.animate.set_value(-1), g.animate.shift(.2 * P.UP))
    s.play(g["left hand"].animate.reach((1.6, 2.1, 0)))
    there = g["left hand"].get_center()
    s.play(g["left hand"].animate.release())
    f = values(s, tmp_path, pld_ir)
    went = np.array([place(x, hand) for x in f])
    on = np.array([place(x, "handle") for x in f]) + (1.75, 1.3)  # its points are where it was made to follow
    assert np.allclose(went[0], rest[:2]) and np.allclose(went[10:21], on[10:21], atol=1e-6)
    assert np.allclose(there[:2], (1.6, 2.1), atol=1e-6) and np.allclose(went[30], there[:2], atol=1e-6)
    assert np.allclose(went[-1], rest[:2] + [0, .2], atol=2e-2) and np.linalg.norm(np.diff(went, axis=0), axis=1).max() < .35
    far = girl()
    far["left hand"].reach((9, 3, 0))
    assert 1.4 < np.linalg.norm(far["left hand"].get_center() - far["left shoulder"].get_center()) < 1.44


def test_she_walks_and_her_feet_stay_where_they_are_put(pld_ir, tmp_path) -> None:  # noqa: F811
    """To a place in the scene, in half the size; then farther, tired, waving; a pose has her legs again once she stands."""
    g, s = girl().scale(.5), P.Scene(fps=24)
    s.add(g)
    feet = watched(s, g["left foot"], g["right foot"])
    s.play(Walk(g, to=(2, 0, 0), run_time=2))
    assert g["hips"].get_center()[0] == pytest.approx(2, abs=1e-6)
    s.play(Walk(g, by=-3, mood="tired"), Act(g, {.5: {"right shoulder": 120 * D}, 1.5: g.rest.only("right arm")}))
    assert g["hips"].get_center()[0] == pytest.approx(-1, abs=1e-6)  # three units of the scene, whatever her size
    assert np.allclose(g["left foot"].get_center() - g["hips"].get_center(), (.11, -.89, 0), atol=1e-6)
    ground = g["left foot"].get_center()[1]
    s.play(g.animate.set_pose({"left knee": 40 * D}))
    s.wait(.1)
    knee = g["left foot"].get_center()
    f = values(s, tmp_path, pld_ir)
    low = place(f[0], feet[0])[1] + 1e-3
    for k in feet:
        at = np.array([place(x, k) for x in f[:-30]])
        down = (at[1:, 1] < low) & (at[:-1, 1] < low)
        assert down.sum() > 20
        # A foot that stands turns about its heel and its ball, and goes nowhere.
        assert np.abs(np.diff(at, axis=0)[down, 0]).max() < .04
    assert np.allclose(place(f[-1], feet[0]), knee[:2], atol=1e-6) and knee[1] > ground + .05


def test_a_run_closes_the_hands_that_have_a_fist(pld_ir, tmp_path) -> None:  # noqa: F811
    """Where nobody has said another drawing; a copy has hands of its own."""
    def scene(g):
        s = P.Scene(fps=12)
        s.add(g)
        at = []
        for mood in ("usual", "run"):
            s.play(Walk(g, by=3, mood=mood, run_time=2))
            at.append(len(at) * 24 + 12)
        g.set_pose({"right hand": {"drawing": "open"}})
        s.play(Walk(g, by=3, mood="run", run_time=2))
        return values(s, tmp_path, pld_ir), at

    def wide(node):
        return np.ptp(np.array([float.fromhex(v) for v in node["geometry"]["points"]]).reshape(-1, 2)[:, 0])

    g = girl()
    sizes = {"relaxed": .2, "fist": .15, "open": .3}
    g.add(P.Drawings({n: P.Square(size, key=f"left {n}") for n, size in sizes.items()}).move_to(g["left hand"]), on="left hand")  # they blend
    g.add(P.Drawings({n: P.VGroup(P.Square(size, key=f"right {n}"), *(P.Dot() for _ in range(i))) for i, (n, size) in enumerate(sizes.items())}).move_to(g["right hand"]),
          on="right hand")  # and these change places
    twin = g.copy()
    for figure in (twin, g):
        figure._sets["right hand"]._shown.node.key = "which"
        next(m for m in figure._sets["left hand"].get_family() if isinstance(m, P.Square)).node.key = "left"
        f, (walks, runs) = scene(figure)
        at = (0, walks, runs, runs + 24)
        assert [float.fromhex(f[k]["which"]["properties"]["value"][0]) for k in at] == [0, 0, 1, 2]
        assert [wide(f[k]["left"]) for k in at] == pytest.approx([.2, .2, .15, .15], abs=1e-3)


def test_a_walk_says_what_it_can_not_do() -> None:
    g = girl()
    with pytest.raises(ValueError, match="did you mean 'sneaky'"):
        Walk(g, by=1, mood="sneeky")
    with pytest.raises(TypeError, match="a walk takes.*'bounce'"):
        Walk(g, by=1, bouncy=2)
    with pytest.raises(ValueError, match="say one"):
        Walk(g)
    with pytest.raises(ValueError, match="two bones"):
        g["chest"].reach((0, 0, 0))
    with pytest.raises(ValueError, match="no elbow"):
        g["left hand"].bend = 1


@pytest.mark.memory
def test_an_act_keeps_to_the_words(pld_ir, tmp_path) -> None:  # noqa: F811
    """The hand is up on its word and down on another, wherever the words are; between them the act goes on by itself."""
    from palladion.narration.tests.test_narration import FIXTURE, REQUEST, SPEC, fake_store, t0

    g, s = girl(), P.Scene(fps=30)
    s.lock_dir, s.blob_store = FIXTURE / "riemann.lock", fake_store(tmp_path / "blobs")
    s.add(g)
    voice = s.narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)
    hand, = watched(s, g["right hand"])
    up = g.pose({"right shoulder": 115 * D, "right elbow": 50 * D})
    act = P.Act(g, {voice.cue("curve", 1): up, voice.cue("curve", 2) + .3: g.rest}, push=0, overlap=0)
    s.play(P.Parallel(voice, act))
    assert np.allclose(g["right hand"].get_center(), (-.95, 1.7, 0))
    f = values(s, tmp_path, pld_ir)
    y = np.array([place(x, hand)[1] for x in f])
    one, two = (t0("curve", k) / 705_600_000 * 30 for k in (1, 2))
    assert abs(np.argmax(y) - one) <= 1.5 and y.max() > 3
    down = np.flatnonzero(np.abs(y - 1.7) < 1e-6)
    assert abs(down[down > one][0] - (two + 9)) <= 1.5
    with pytest.raises(ValueError, match="said from one too"):
        P.Act(g, {voice.cue("curve", 1): up, 3.0: g.rest})


def test_a_mark_moved_by_a_value_goes_along_with_the_figure() -> None:
    from palladion.rig import Rig

    r = Rig(joints={"hips": (0, .5), "hip": (0, .5), "knee": (.1, .2), "foot": (0, 0)}, chains={"leg": "hips hip knee foot"})
    r.mark({"hem": (.2, .3)}, on="hips")
    r.scale(2)
    at = r["hem"].get_center()
    ahead = r["knee"].live.get_center()[0] - r["hips"].live.get_center()[0]
    r["hem"].shift(ahead * P.RIGHT)
    assert np.allclose(r["hem"].get_center(), at + (.2, 0, 0))
    r.shift(3 * P.RIGHT)
    assert np.allclose(r["hem"].get_center(), at + (3.2, 0, 0))


def test_a_walk_begins_as_the_figure_stands() -> None:
    """However it stands in the end, no hand and no hip of it jumps as it sets off."""
    g = girl()
    w = Walk(g, by=2, stand="easy")
    off = {n: (abs(v[0] - w._was[n]), np.abs(np.diff(v[:4])).max()) for n, v in w._rows.items() if n != "held" and not n.endswith("knee")}
    assert max(a for a, _ in off.values()) < 2e-3 and max(b for _, b in off.values()) < .05, off


@pytest.mark.parametrize("wide", [6, 0])
def test_a_figure_of_lines_bends_alike_in_every_limb(wide) -> None:
    """An outline without a fill is as thick as its stroke is drawn; without a stroke either it has no thickness, whatever rounding leaves of it."""
    j = {"hips": (0, 0), "chest": (0, .9), "neck": (0, 1.2), "shoulder": (.03, 1.1), "elbow": (.49, .67), "hand": (.95, .24), "hip": (.03, 0),
         "knee": (.18, -.71), "foot": (.33, -1.42)}
    f = Rig(joints=j, chains={"body": "hips chest neck", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot"}, sides=("arm", "leg"))
    lines = {}
    for side in ("left", "right"):
        for limb, names in (("arm", "shoulder elbow hand"), ("leg", "hip knee foot")):
            at = [(*f[f"{side} {n}"].get_center()[:2], 0) for n in names.split()]
            lines[side, limb] = P.VMobject(stroke_color=P.WHITE, stroke_width=wide).set_points_as_corners(at)
            f.add(lines[side, limb], on=f"{side} {limb}")
    f.scale(2)  # as it was drawn for the figure
    late = P.VMobject(stroke_color=P.WHITE, stroke_width=2 * wide).set_points_as_corners([f[f"left {n}"].get_center() for n in ("shoulder", "elbow", "hand")])
    f.add(late, on="left arm")
    ways = [f._columns[h._bent.how][0] for h in (*lines.values(), late)]
    assert all(bool(w.hinges) == bool(wide) for w in ways)
    if wide:
        half = .5 * wide * .01  # in units of the scene
        assert all(max(w.across[j - 1] for j in w.hinges) == pytest.approx(half, rel=.02) for w in ways)
