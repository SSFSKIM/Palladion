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
from palladion.expr import floor, param, time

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
