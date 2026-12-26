"""Time of its own for a node (`Node.shown_frame`, `Node.own_time`), as the frames show it through `pld-ir`."""

from __future__ import annotations

import json
import os
import struct
import subprocess
from pathlib import Path as File

import pytest

from palladion.core import Path, Scene
from palladion.core import nodes as N
from palladion.core import scene as core_scene
from palladion.expr import floor, param, time
from palladion.ir import container
from palladion.ir import schema_fb as fb

ROOT = File(__file__).resolve().parents[4]
PLD_IR = File(os.environ.get("PALLADION_PLD_IR") or ROOT / "build/release/cpp/ir/pld-ir")
built = pytest.mark.skipif(not PLD_IR.exists(), reason="no pld-ir built")


def square(key: str) -> Path:
    n = Path([0, 1, 1, 1, 4], [[0, 0], [1, 0], [1, 1], [0, 1]], key=key)
    n.fill_opacity, n.stroke_opacity = 1, 0
    return n


def moving(scene: Scene, n: N.Node) -> N.Node:
    """`n`, going right by one a frame through the first second."""
    n.tween("translation", start=(0, 0, 0), to=(10, 0, 0), during=scene.timeline.children[0])
    return n


@pytest.fixture
def scene() -> Scene:
    s = Scene(fps=10)
    s.timeline = s.seq(s.beat(1.0), s.beat(1.0))
    return s


@pytest.fixture
def film(tmp_path):
    """Builds a scene and answers where each draw is at a frame, as {key: x}, or its refusal."""

    def build(s: Scene):
        (tmp_path / "s.wire").write_bytes(s.to_wire())
        p = subprocess.run([PLD_IR, "build", tmp_path / "s.wire", "-o", tmp_path / "s.pldn"], capture_output=True, text=True)
        if p.returncode:
            return p.stdout + p.stderr
        dump = json.loads(subprocess.run([PLD_IR, "dump", tmp_path / "s.pldn"], capture_output=True, text=True, check=True).stdout)
        names = {i + 1: n.get("key") for i, n in enumerate(dump["composition"]["nodes"])}

        def draws(frame: int) -> dict[str, float]:
            out = subprocess.run([PLD_IR, "snapshot", tmp_path / "s.pldn", "--frame", str(frame)], capture_output=True, text=True,
                                 check=True).stdout
            [step] = json.loads(out)["overlay"]["steps"]
            return {names[d["entity"]]: round(_number(d["transform"]["m"][4]), 4) for d in step.get("draws", ())}

        return draws

    return build


def _number(x) -> float:
    return struct.unpack(">f", bytes.fromhex(x[4:]))[0] if isinstance(x, str) else float(x)


# -- what it takes ---------------------------------------------------------------------------------

def test_it_takes_a_number_an_expression_or_a_function_and_none_ends_it() -> None:
    n = N.Group()
    assert n.own_time is None and n.shown_frame is None and not n.keeps_time()
    n.own_time = lambda t: t - .4
    assert n.own_time is time() - .4 and n.keeps_time()
    n.own_time = 2
    assert float(n.own_time) == 2.0
    n.shown_frame = lambda k: 2 * floor(k / 2)
    assert n.shown_frame is 2 * floor(param(0) / 2)
    n.own_time = n.shown_frame = None
    assert not n.keeps_time() and vars(n).keys() == vars(N.Group()).keys()


@pytest.mark.parametrize("value, error, says", [
    ("2", TypeError, "a number, an expression, or a function"), (True, TypeError, "bool"), (lambda t: (t, t), TypeError, "tuple"),
    (lambda t: t > 1, TypeError, "not a condition"), (float("nan"), ValueError, "finite"),
    (N.Tracker().read("value", captured=True), ValueError, "taken once")])
def test_it_refuses_what_is_no_time(value, error, says) -> None:
    n = N.Group()
    for name in ("own_time", "shown_frame"):
        with pytest.raises(error, match=says):
            setattr(n, name, value)
        assert getattr(n, name) is None


def test_a_copy_keeps_its_time_and_a_block_that_fails_puts_it_back(scene) -> None:
    clock = N.Tracker()
    scene.add(clock, n := N.Group(square("a")))
    n.own_time = lambda t: clock.read("value")
    assert n.copy().own_time is n.own_time
    before = scene.to_wire()
    with pytest.raises(RuntimeError), scene.compiling():
        n.own_time, n.shown_frame = None, 3
        raise RuntimeError
    assert n.shown_frame is None and scene.to_wire() == before


def test_a_scene_without_one_writes_none(scene) -> None:
    scene.add(n := square("a"))
    before = scene.to_wire()
    n.own_time = lambda t: t - 1
    assert scene.to_wire() != before
    n.own_time = None
    assert scene.to_wire() == before


# -- what it shows ---------------------------------------------------------------------------------

@built
def test_a_drawing_on_twos_in_a_world_on_ones(scene, film) -> None:
    """It stands where it was at the frame it shows, in a group that goes on; what follows it follows what is drawn."""
    scene.add(world := N.Group(held := moving(scene, square("held"))), follows := square("follows"))
    world.tween("translation", start=(0, 0, 0), to=(100, 0, 0), during=scene.timeline.children[0])
    held.shown_frame = lambda k: 2 * floor(k / 2)
    follows.translation = (held.read("translation", 0), 5, 0)
    draws = film(scene)
    assert [draws(k) for k in range(5)] == [{"held": 10 * k + 2 * (k // 2), "follows": 2 * (k // 2)} for k in range(5)]


@built
def test_a_thing_that_is_late_comes_late_and_goes_late(scene, film) -> None:
    scene.add(late := N.Group(dot := moving(scene, square("dot"))))
    late.own_time = lambda t: t - .4
    dot.visible = (time() >= 0.) & (time() < .8)
    draws = film(scene)
    assert [draws(k).get("dot") for k in range(14)] == [None] * 4 + list(range(8)) + [None] * 2


@built
def test_it_goes_round_and_back_and_past_both_ends(scene, film) -> None:
    for key, own in (("round", lambda t: t % .3), ("back", lambda t: .5 - t), ("ahead", lambda t: 5 * t), ("still", .7)):
        scene.add(n := moving(scene, square(key)))
        n.own_time = own
    draws = film(scene)
    for k in (0, 2, 3, 7, 19):
        assert draws(k) == {"round": k % 3, "back": max(5 - k, 0), "ahead": min(5 * k, 10), "still": 7}


@built
def test_a_face_on_ones_in_a_body_on_fours(scene, film) -> None:
    scene.add(body := N.Group(moving(scene, square("body")), face := N.Group(moving(scene, square("face")))))
    body.shown_frame = lambda k: 4 * floor(k / 4)
    face.shown_frame = lambda k: k
    draws = film(scene)
    assert [draws(k) for k in range(6)] == [{"body": 4 * (k // 4), "face": k} for k in range(6)]


@built
def test_a_time_that_depends_on_itself_is_refused_where_it_was_made(scene, film) -> None:
    scene.add(n := N.Group(dot := moving(scene, square("dot")), key="walker"))
    n.own_time = lambda t: dot.read("translation", 0) / 10
    refusal = film(scene)
    assert "EXPR_READ_CYCLE" in refusal and "walker" in refusal and f'{File(__file__).name}","line":{n.site[1]}' in refusal


@built
def test_a_time_that_is_no_number_is_refused(scene, film) -> None:
    scene.add(n := N.Group(square("dot"), key="walker"))
    n.own_time = lambda t: 1 / (t - t)
    refusal = film(scene)
    assert "OWN_TIME_INVALID" in refusal and "walker" in refusal


# -- trackers worked out at the opening of a frame, written in one group that says so for them ------------------------------
def counting(scene: Scene, key: str) -> list[N.Node]:
    """A square that stands at how far a clock is, in frames, and the tracker that it reads, which is worked out at a frame's opening."""
    clock, shown, n = N.Tracker(), N.Tracker(), square(key)
    clock.tween("value", start=(0, 0), to=(40, 0), during=scene.timeline.children[0])
    shown.value = (clock.read("value"), 0.)
    shown.at_opening = True
    n.translation = (shown.read("value"), 0, 0)
    return [clock, shown, n]


@built
def test_only_trackers_go_by_the_opening_of_a_frame(film, scene) -> None:
    clock, shown, n = counting(scene, "dot")
    around = N.Group(clock, shown, n, key="number")
    around.at_opening = True
    scene.add(around)
    refusal = film(scene)
    assert "PACKAGE_INVALID" in refusal and "number" in refusal and "dot" in refusal and "at_opening" in refusal


def written(scene: Scene) -> list:
    """Of the nodes of its wire: the type name, its parent's place, and whether it opens a time."""
    comp = fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir, 0).Composition()
    nodes = [comp.Nodes(i) for i in range(comp.NodesLength())]
    return [(n.TypeName().decode(), n.Parent(), n.ShownFrame() is not None or n.OwnTime() is not None or n.AtOpening()) for n in nodes]


def test_trackers_of_a_frames_opening_are_written_in_one_group(scene) -> None:
    layer, late = N.Group(*counting(scene, "c"), N.Group(*counting(scene, "d"))), N.Group(*counting(scene, "e"))
    layer.shown_frame, late.own_time = (lambda k: 2 * floor(k / 2)), (lambda t: t - .2)
    row = N.Flex(*counting(scene, "f"))
    row.own_time = lambda t: t / 2
    scene.add(*counting(scene, "a"), N.Group(*counting(scene, "b")), layer, late, row)
    before = [n for top in scene.root.children for n in (top, *top.children)]
    nodes = written(scene)
    assert [n for top in scene.root.children for n in (top, *top.children)] == before  # the scene has no group more
    groups = {i: parent for i, (name, parent, _) in enumerate(nodes) if name == "Numbers"}
    held = [parent for name, parent, _ in nodes if name == "Tracker" and parent in groups]
    # One in the scene's time for two of them, one on twos for two, one that is late; what is laid out in a row is left there.
    assert [held.count(i) for i in groups] == [2, 2, 1] and groups[held[0]] == 0
    assert [nodes[i][2] for i in groups.values()] == [False, True, True]
    assert sum(own for *_, own in nodes) == 3 + len(groups) + 1
    assert all(parent < i for i, (_, parent, _) in enumerate(nodes))


@built
def test_together_they_show_what_each_shows(scene, film, monkeypatch) -> None:
    layer, late = N.Group(*counting(scene, "c")), N.Group(*counting(scene, "e"))
    layer.shown_frame, late.own_time = (lambda k: 2 * floor(k / 2)), (lambda t: t - .2)
    scene.add(*counting(scene, "a"), N.Group(*counting(scene, "b")), layer, late)
    want = [{"a": 4 * k, "b": 4 * k, "c": 4 * (k // 2 * 2), "e": 4 * max(k - 2, 0)} for k in range(6)]
    draws = film(scene)
    assert [draws(k) for k in range(6)] == want
    assert "Numbers" in {name for name, *_ in written(scene)}
    monkeypatch.setattr(core_scene._Emitter, "gathers", False)
    draws = film(scene)
    assert [draws(k) for k in range(6)] == want
