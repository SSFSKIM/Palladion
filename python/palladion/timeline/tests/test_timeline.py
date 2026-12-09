"""The timeline's compile at V3's M1 (C3 AD5, AD12), checked on what `pld-ir build` solves:
a pinned child is preceded by a hold, fixed content plays at its length, elastic
content stretches before a group holds, and presence follows introduction."""

from __future__ import annotations

import json
import struct
import subprocess
from pathlib import Path

import pytest

from palladion.animation import FadeIn, SpringTo
from palladion.core import Path as CorePath
from palladion.mobject import Mobject, RecordedBoxes, using_measure_provider
from palladion.rate import smooth
from palladion.timeline import Hold, Parallel, Scene, Sequential, Wait
from palladion_materializer.blobstore.local import BlobStore

MATERIALIZER = Path(__file__).resolve().parents[3] / "palladion_materializer"
FIXTURE = MATERIALIZER / "fixtures" / "s4-narration"
FLICKS = 705_600_000


def square(key: str) -> Mobject:
    p = CorePath([0, 1, 1, 1, 4], [(0, 0), (1, 0), (1, 1), (0, 1)], key=key)
    p.fill_opacity, p.stroke_width = 1.0, 0.0  # one draw per square
    return Mobject(p)


def by_label(spans) -> dict[str, tuple[int, int]]:
    out = {}
    for label, a, b in spans:
        out.setdefault(label, (a, b))
    return out


def test_a_pinned_child_is_preceded_by_a_hold_and_fixed_content_keeps_its_length(pld_ir) -> None:
    s = Scene(fps=30)
    s.timeline = Sequential(FadeIn(square("a"), key="A"), Wait(1, key="W"), FadeIn(square("b"), key="B").at(5.0))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    got = by_label(pld_ir.spans())
    assert got["A"] == (0, 30) and got["W"] == (30, 60)
    assert got["hold"] == (60, 150)  # the implicit hold before the pin
    assert got["B"] == (150, 180)


@pytest.mark.parametrize("hi, spring_end", [(None, 90), (2.0, 60)])
def test_elastic_content_stretches_before_the_group_holds(pld_ir, hi, spring_end) -> None:
    s = Scene(fps=30)
    a = square("a")
    s.add(a)
    s.timeline = Sequential(SpringTo(a, (1, 0), stiffness=100, damping=20, run_time=(1.0, hi), key="S"),
                            FadeIn(square("b"), key="B").at(3.0))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    got = by_label(pld_ir.spans())
    assert got["S"] == (0, spring_end)
    assert got["hold"] == (spring_end, 90) and got["B"] == (90, 120)


def test_a_pin_inside_a_nested_group_still_stretches_the_content_before_it(pld_ir) -> None:
    s = Scene(fps=30)
    a = square("a")
    s.add(a)
    s.timeline = Sequential(SpringTo(a, (1, 0), stiffness=100, damping=20, run_time=(1.0, None), key="S"),
                            Sequential(FadeIn(square("b"), key="B").at(3.0)))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    got = by_label(pld_ir.spans())
    assert got["S"] == (0, 90) and got["B"] == (90, 120)


def test_a_follower_pinned_to_an_items_end_does_not_change_that_item(pld_ir) -> None:
    s = Scene(fps=30)
    a = square("a")
    s.add(a)
    spring = SpringTo(a, (1, 0), stiffness=100, damping=20, run_time=(1.0, None), key="S")
    s.timeline = Parallel(Sequential(spring, Wait(1, key="W").at(5.0)), Wait(1, key="F").at(spring.end))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    got = by_label(pld_ir.spans())
    assert got["S"] == (0, 150) and got["W"] == (150, 180) and got["F"] == (150, 180)


def test_pins_in_a_parallel_and_to_another_items_end(pld_ir) -> None:
    s = Scene(fps=30)
    x = FadeIn(square("a"), run_time=2, key="X")
    s.timeline = Parallel(x, FadeIn(square("b"), key="B").at(1.0), FadeIn(square("c"), key="C").at(x.end))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    got = by_label(pld_ir.spans())
    assert got["X"] == (0, 60) and got["B"] == (30, 60) and got["C"] == (60, 90)


def test_an_explicit_hold_absorbs_the_wait_for_a_pin(pld_ir) -> None:
    s = Scene(fps=30)
    a = square("a")
    s.add(a)
    s.timeline = Sequential(SpringTo(a, (1, 0), stiffness=100, damping=20, run_time=(1.0, None), key="S"),
                            Hold(key="H"), FadeIn(square("b"), key="B").at(3.0))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    got = by_label(pld_ir.spans())
    assert got["S"] == (0, 30) and got["H"] == (30, 90) and got["B"] == (90, 120)


def test_a_node_is_on_screen_from_its_introduction(pld_ir) -> None:
    s = Scene(fps=30)
    a, b = square("a"), square("b")
    s.add(a)
    s.timeline = Sequential(Wait(1), FadeIn(b, run_time=1, rate_func=lambda t: 1.0),
                            SpringTo(b, (2, 0), stiffness=100, damping=20, run_time=1), FadeIn(b))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    assert len(pld_ir.entities(0)) == 1 and len(pld_ir.entities(29)) == 1
    assert len(pld_ir.entities(30)) == 2 and len(pld_ir.entities(75)) == 2


def _opacity(pld_ir, frame: int) -> float:
    out = subprocess.run([pld_ir.exe, "snapshot", str(pld_ir.tmp / "scene.pldn"), "--frame", str(frame)],
                         capture_output=True, text=True, check=True)
    (draw,) = json.loads(out.stdout)["overlay"]["steps"][0]["draws"]
    return struct.unpack(">f", bytes.fromhex(draw["opacity"].removeprefix("f32:")))[0]


def test_fade_in_runs_its_rate_function(pld_ir) -> None:
    s = Scene(fps=30)
    s.timeline = Sequential(FadeIn(square("a"), run_time=1))
    assert pld_ir.build(s).returncode == 0
    for k in (6, 15, 24):
        assert _opacity(pld_ir, k) == pytest.approx(smooth(k / 30), abs=1e-6)
    assert _opacity(pld_ir, 40) == 1.0


def test_the_wire_is_the_same_each_time_and_the_scene_is_left_as_it_was() -> None:
    s = Scene(fps=30)
    a = square("a")
    s.timeline = Sequential(FadeIn(a), Wait(1))
    props, children, clips = dict(a.node._props), s.root.children, a.node._clips
    first = s.to_wire()
    assert a.node.parent is None and not clips and a.node._props == props and children == []
    assert s.to_wire() == first


def test_which_animation_introduces_a_node_first_is_known_before_the_solve() -> None:
    s = Scene(fps=30)
    a = square("a")
    s.timeline = Parallel(FadeIn(a).at(5.0), FadeIn(a).at(1.0))
    with pytest.raises(ValueError, match="either of two parallel animations"):
        s.to_wire()
    s.add(a)  # on screen from frame 0, so neither introduces it
    s.to_wire()
    from palladion.layout import Flex

    child = square("child")
    row = Flex(child)
    for order in ((FadeIn(row).at(3.0), FadeIn(child).at(1.0)), (FadeIn(child).at(1.0), FadeIn(row).at(3.0))):
        s1 = Scene(fps=30)
        s1.timeline = Parallel(*order)
        with pytest.raises(ValueError, match="either of two parallel animations"):
            s1.to_wire()
    s2 = Scene(fps=30)
    b = square("b")
    s2.timeline = Sequential(SpringTo(b, (1, 0), stiffness=100, damping=20))
    with pytest.raises(ValueError, match="never on screen"):
        s2.to_wire()


def test_the_fixture_scene_builds_with_its_cues_as_constants(pld_ir) -> None:
    from palladion.layout import Flex, Grid
    from palladion.mobject import InWorld
    from palladion.plot import Axes
    from palladion.tex import MathTex
    from palladion.text import Text
    from palladion.three_d import ParametricSurface
    from palladion import expr as X
    import math

    req = json.loads((FIXTURE / "riemann.requests.json").read_text())["requests"][0]
    s = Scene(fps=30)
    s.lock_dir, s.blob_store = FIXTURE / "riemann.lock", BlobStore(pld_ir.tmp / "blobs")
    entry = json.loads((FIXTURE / "riemann.lock" / "assets" / "narr" / "seg1.json").read_text())
    blob = s.blob_store.path(entry["blob"])
    blob.parent.mkdir(parents=True)
    with open(blob, "wb") as f:  # the audio's size where the binding check reads it; its bytes are the gate's
        f.truncate(entry["size"])
    spec = {k: v for k, v in req["spec"].items() if k != "text"}
    narr = s.narrate(req["id"], req["spec"]["text"], **spec)
    assert narr.bound
    eq = MathTex(r"q_{7} = \tfrac{3}{11} \beta_{2}", key="eq")
    label = Text("area", key="label")
    ax = Axes(x_range=(0, 2, 0.5), y_range=(0, 4, 1), x_length=6, y_length=4, key="axes")
    traced = ax.plot(lambda x: x * x, key="traced")
    sampled = ax.plot(lambda x: math.sqrt(x), key="sampled")
    surface = ParametricSurface(lambda u, v: (u, v, X.sin(u) * X.cos(v)), key="surface")
    card = InWorld(Text("in the world", key="card_text"), key="card")
    grid = Grid(Flex(Text("a"), Text("b"), gap=0.25, key="row"), columns=2, key="grid")
    s.add(ax, traced, sampled, surface, card, grid)
    curve, strips = narr.cue("curve", occurrence=2), narr.cue("strips")
    s.timeline = Parallel(
        narr,
        Sequential(FadeIn(eq, key="eq_in"), Wait(0.5), FadeIn(label, key="label_in").at(curve), Hold(),
                   SpringTo(eq, (3, 2), stiffness=120, damping=18, key="spring").at(strips)))
    # Until K9 wires the daemon's measure, typeset sizes come from recorded boxes (em).
    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 3.0, 0.75))):
        p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    got = by_label(pld_ir.spans())
    words = json.loads((FIXTURE / "riemann.lock" / "assets" / "narr" / "seg1.json").read_text())["speech"]["words"]

    frame = FLICKS // 30

    def frame_of(word: str, occurrence: int = 1) -> int:  # nearest frame, ties to the later
        t0 = [w["t0"] for w in words if w["w"].strip(",.").lower() == word][occurrence - 1]
        return (2 * t0 + frame) // (2 * frame)

    assert got["eq_in"] == (0, 30)
    assert got["label_in"][0] == frame_of("curve", 2)
    assert got["spring"][0] == frame_of("strips")
    n0, n1 = got[req["id"]]
    assert n0 == 0 and n1 == -(-entry["media"]["duration_flicks"] // frame)  # the audio's length, rounded up
    dump = json.loads(subprocess.run([pld_ir.exe, "dump", str(pld_ir.tmp / "scene.pldn")], capture_output=True,
                                     text=True, check=True).stdout)
    assert [(bytes(b["digest"]["bytes"]).hex(), b["size"], b["role"]) for b in dump["blobs"]] == [
        (entry["blob"].removeprefix("sha256:"), entry["size"], "narration")]
    (clip,) = dump["composition"]["narrations"]
    assert clip["duration"] == entry["media"]["duration_flicks"]
    assert not dump["composition"].get("cues")  # no word reaches the package as a cue


def test_a_word_half_a_frame_past_a_frame_pins_to_the_later_frame(pld_ir, tmp_path) -> None:
    import shutil

    lock = tmp_path / "riemann.lock"
    shutil.copytree(FIXTURE / "riemann.lock", lock)
    path = lock / "assets" / "narr" / "seg1.json"
    entry = json.loads(path.read_text())
    frame = FLICKS // 30
    entry["speech"]["words"][1]["t0"] = 7 * frame + frame // 2  # "is", exactly between frames 7 and 8
    path.write_text(json.dumps(entry))
    req = json.loads((FIXTURE / "riemann.requests.json").read_text())["requests"][0]
    s = Scene(fps=30)
    s.lock_dir, s.blob_store = lock, BlobStore(tmp_path / "blobs")
    blob = s.blob_store.path(entry["blob"])
    blob.parent.mkdir(parents=True)
    with open(blob, "wb") as f:
        f.truncate(entry["size"])
    narr = s.narrate(req["id"], req["spec"]["text"], **{k: v for k, v in req["spec"].items() if k != "text"})
    s.timeline = Parallel(Sequential(Wait(1), narr), FadeIn(square("a"), key="A").at(narr.cue("is")))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    got = by_label(pld_ir.spans())
    assert got[req["id"]][0] == 30 and got["A"][0] == 30 + 8


def test_a_copy_of_an_item_is_a_new_item_on_the_same_mobjects() -> None:
    """Manim's `Animation.copy`: the same values with an identity of its own, so a copy
    is placed on the timeline as a second leaf; it animates the same handles."""
    a = square("a")
    fade = FadeIn(a, run_time=2).at(1.0)
    twin = fade.copy()
    assert twin is not fade and twin.mobjects == fade.mobjects and twin.mobjects[0] is a
    assert (twin.length, twin._at) == (fade.length, fade._at)
    seq = Sequential(fade, Wait(1))
    other = seq.copy()
    assert other.items[0] is not fade and other.items[0].mobjects[0] is a and len(other.items) == 2
    seq.add(Wait(2))
    assert len(other.items) == 2


def test_a_copied_groups_anchors_point_inside_the_copy_and_outside_stay() -> None:
    outside = Wait(3)
    a = Wait(1)
    g = Sequential(a, Wait(2).at(a.end), Wait(1).at(outside.start))
    c = g.copy()
    assert c.items[1]._at.item is c.items[0] and c.items[1]._at.which == "end"
    assert c.items[2]._at.item is outside
    s = Scene()
    s.timeline = Sequential(outside, c)
    s.to_wire()


def test_fade_in_of_a_parent_and_its_selected_child_fades_the_subtree_once() -> None:
    from palladion.mobject import InWorld, VMobject

    p = VMobject().set_points_as_corners([(0, 0, 0), (1, 0, 0)])
    w = InWorld(p)
    tweened = []

    class Recorder:
        def tween(self, node, prop, **kw):
            tweened.append((node, prop))

    FadeIn(w, p).emit(Recorder(), None)
    assert tweened == [(w.node, "opacity")]  # the child's opacity is its parent's times its own
