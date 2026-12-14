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


def ONE(t):  # a rate function that is at its end from the start, so a fade draws at once
    return 1.0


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
    a.node.opacity = 0.5
    s.timeline = Sequential(FadeIn(a), Wait(1))
    first = s.to_wire()
    # Nothing the compile wrote stays: no parent, no clip (an animated property would
    # read as Tracked), the authored base as it was.
    assert a.node.parent is None and s.root.children == []
    assert a.node.opacity == 0.5 and a.node.visible == 1.0
    assert s.to_wire() == first


def test_a_node_two_parallel_animations_introduce_is_on_screen_from_the_earlier(pld_ir) -> None:
    for first, second in ((5.0, 1.0), (1.0, 5.0)):
        s = Scene(fps=30)
        a = square("a")
        s.timeline = Parallel(FadeIn(a, run_time=0.5, rate_func=ONE).at(first),
                              FadeIn(a, run_time=0.5, rate_func=ONE).at(second))
        p = pld_ir.build(s)
        assert p.returncode == 0, p.stderr
        assert len(pld_ir.entities(29)) == 0 and len(pld_ir.entities(30)) == 1
        assert len(pld_ir.entities(149)) == 1 and len(pld_ir.entities(200)) == 1


def test_an_item_and_its_owner_introduced_in_either_order(pld_ir) -> None:
    from palladion.layout import Flex

    for item_at, row_at in ((1.0, 3.0), (3.0, 1.0)):
        child, other = square("child"), square("other")
        row = Flex(child, other, key="row")
        s = Scene(fps=30)
        s.timeline = Parallel(FadeIn(row, run_time=0.5, rate_func=ONE).at(row_at),
                              FadeIn(child, run_time=0.5, rate_func=ONE).at(item_at))
        p = pld_ir.build(s)
        assert p.returncode == 0, p.stderr
        assert len(pld_ir.entities(29)) == 0
        # The item first: the row comes on as a frame only, its other item off until the row's own introduction.
        assert len(pld_ir.entities(45)) == (1 if item_at < row_at else 2)
        assert len(pld_ir.entities(95)) == 2


def test_an_animation_of_a_node_never_on_screen_is_refused() -> None:
    """On the tree's presence (a scene the scene-list model stops on). Where the model decides
    the scene, Manim's play adds the animation's mobject at its start (C3 AD17's release fact
    L1), and so does the model: the scene builds, `b` drawn from the play's start."""
    from palladion.timeline.listpresence import TREE

    from .wiremodel import Model

    s = Scene(fps=30)
    b = square("b")
    s.timeline = Sequential(SpringTo(b, (1, 0), stiffness=100, damping=20))
    with pytest.raises(ValueError, match="never on screen"):
        s._to_wire(TREE)
    m = Model(s.to_wire())
    assert "b" in m.keys


def test_an_animation_of_a_handle_that_draws_and_holds_nothing_records_nothing() -> None:
    """Manim interpolates a mobject with no points and no members (a Table's dummy corner
    `VMobject()`), which draws nothing: a no-op. Off screen or on, it writes no clip and is
    not refused as never on screen; in a lagged group, beside a member that moves."""
    from palladion.mobject import VMobject
    from palladion.timeline import AnimationGroup

    from palladion.timeline.listpresence import TREE
    from .wiremodel import Model

    for on_screen in (False, True):
        s = Scene(fps=30)
        a, dummy = square("a"), VMobject()
        dummy.node.key = "dummy"
        s.add(a, *([dummy] if on_screen else []))
        s.timeline = Sequential(dummy.animate.set_opacity(0.5).shift((1, 0, 0)),
                                AnimationGroup(dummy.animate.set_color("#FF0000"), a.animate.shift((1, 0, 0))))
        # the tree's presence: the model's arm adds the dummy at the play's start as Manim's play
        # does (C3 AD17's release fact L1), a node with no points that draws nothing
        m = Model(s._to_wire(TREE))
        assert ("dummy" in m.keys) == on_screen
        if on_screen:
            k = m.node("dummy")
            assert not [key for key in m.tracks if key[0] == k]
        assert m.tracks  # the square's move is written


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


# -- the implicit hold before a pin (the three timing cases shipped with M1, issue #2) ------------
def spring(a, key="S"):
    return SpringTo(a, (1, 0), stiffness=100, damping=20, run_time=(1.0, None), key=key)


def test_a_pin_to_an_item_pinned_at_a_time_stretches_the_content_before_it(pld_ir) -> None:
    # (a): `.at(x.start)` where x is pinned at 3 s behaves as `.at(3.0)`: the spring stretches.
    for chained in (False, True):
        s = Scene(fps=30)
        a = square("a")
        s.add(a)
        x = Wait(1, key="X").at(3.0)
        y = Wait(1, key="Y").at(x.end)
        follower = Wait(1, key="F").at(y.end if chained else x.start)
        s.timeline = Parallel(Sequential(spring(a), follower), x, y)
        p = pld_ir.build(s)
        assert p.returncode == 0, p.stderr
        got = by_label(pld_ir.spans())
        assert got["S"] == ((0, 150) if chained else (0, 90))
        assert got["F"][0] == got["S"][1]


def test_a_pin_never_changes_the_item_it_follows(pld_ir) -> None:
    # A chain placed by an anchor that can move holds rather than stretch, so the anchor keeps its length.
    s = Scene(fps=30)
    a = square("a")
    s.add(a)
    s2 = spring(a, key="S2")
    s.timeline = Parallel(s2, Sequential(spring(a), Wait(1, key="F").at(3.0)).at(s2.end))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    got = by_label(pld_ir.spans())
    assert got["S2"] == (0, 30) and got["S"] == (30, 60) and got["F"] == (90, 120)


def test_a_follower_that_outlasts_its_branch_leaves_the_source_stretched_to_its_pin(pld_ir) -> None:
    # (b): the spring should stretch to the pin at 5 s (150 frames); the solve gives 135.
    s = Scene(fps=30)
    a = square("a")
    s.add(a)
    sp = spring(a)
    s.timeline = Parallel(Sequential(sp, Wait(1, key="W").at(5.0)), Wait(1.5, key="F").at(sp.end))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    assert by_label(pld_ir.spans())["S"] == (0, 150)


def narrated(tmp_path):
    req = json.loads((FIXTURE / "riemann.requests.json").read_text())["requests"][0]
    s = Scene(fps=30)
    s.lock_dir, s.blob_store = FIXTURE / "riemann.lock", BlobStore(tmp_path / "blobs")
    entry = json.loads((FIXTURE / "riemann.lock" / "assets" / "narr" / "seg1.json").read_text())
    blob = s.blob_store.path(entry["blob"])
    blob.parent.mkdir(parents=True, exist_ok=True)
    with open(blob, "wb") as f:  # the audio's size where the binding check reads it
        f.truncate(entry["size"])
    n = s.narrate(req["id"], req["spec"]["text"], **{k: v for k, v in req["spec"].items() if k != "text"}, key="N")
    return s, n, entry


def test_a_cue_of_a_narration_placed_elastically_moves_nothing(pld_ir, tmp_path) -> None:
    # (c): a follower at a word of a narration whose place is elastic leaves the narration where
    # `.at(n.start)` leaves it, and starts the word's offset after it.
    got = {}
    for variant in ("cue", "start"):
        s, n, entry = narrated(tmp_path)
        a = square("a")
        s.add(a)
        pin = n.cue("curve") if variant == "cue" else n.start
        s.timeline = Parallel(Sequential(Wait((1, None), key="E"), n, Wait(1, key="W").at(65.0)),
                              Sequential(spring(a), Wait(1, key="F").at(pin)))
        p = pld_ir.build(s, variant)
        assert p.returncode == 0, p.stderr
        got[variant] = by_label(pld_ir.spans(variant))
    assert got["cue"]["N"] == got["start"]["N"] and got["cue"]["E"] == got["start"]["E"]
    assert got["cue"]["W"] == (1950, 1980)  # the narration ends where the pin at 65 s needs it
    word = next(w["t0"] for w in entry["speech"]["words"] if w["w"].strip(",.").lower() == "curve")
    frame = FLICKS // 30
    assert got["cue"]["F"][0] == got["cue"]["N"][0] + (2 * word + frame) // (2 * frame)


def test_a_node_is_drawn_where_it_is_present_and_its_authored_visible_holds(pld_ir) -> None:
    from palladion.mobject import ValueTracker
    from palladion.rate import linear

    t = ValueTracker(0)
    a = square("a")
    a.node.visible = t.get_value() > 0.5  # authored: shown once the tracker passes 0.5
    s = Scene(fps=30)
    s.timeline = Sequential(Wait(1), FadeIn(a, run_time=1, rate_func=ONE),
                            t.animate(run_time=2, rate_func=linear).set_value(1))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    # absent before the fade; present from it, but hidden until the tracker passes 0.5 at frame 90
    assert [len(pld_ir.entities(k)) for k in (10, 40, 70, 89)] == [0, 0, 0, 0]
    assert [len(pld_ir.entities(k)) for k in (91, 110, 130)] == [1, 1, 1]


def test_an_authored_visible_of_zero_keeps_an_introduced_node_hidden(pld_ir) -> None:
    a = square("a")
    a.node.visible = 0.0
    s = Scene(fps=30)
    s.timeline = Sequential(FadeIn(a, run_time=1, rate_func=ONE), Wait(1))
    assert pld_ir.build(s).returncode == 0
    assert len(pld_ir.entities(45)) == 0


def _branching(t):
    return 2 * t if t < 0.5 else 1.0


def test_a_rate_func_that_branches_is_refused_naming_where() -> None:
    s = Scene(fps=30)
    s.timeline = Sequential(FadeIn(square("a"), rate_func=_branching))
    with pytest.raises(TypeError, match=r"_branching does not trace.*where\(condition, a, b\).*K1\.h"):
        s.to_wire()


@pytest.mark.xfail(strict=True, reason="a rate function that does not trace is sampled at build once K1.h's Sampled "
                                       "lands (C3 AD13), and never refused")
def test_a_rate_func_that_branches_compiles() -> None:
    s = Scene(fps=30)
    s.timeline = Sequential(FadeIn(square("a"), rate_func=_branching))
    s.to_wire()


def test_a_rate_func_of_plain_arithmetic_traces(pld_ir) -> None:
    s = Scene(fps=30)
    s.timeline = Sequential(FadeIn(square("a"), run_time=1, rate_func=lambda t: t * t * (3 - 2 * t)))
    assert pld_ir.build(s).returncode == 0
    assert _opacity(pld_ir, 15) == pytest.approx(0.5, abs=1e-6)
    assert _opacity(pld_ir, 6) == pytest.approx(0.2 * 0.2 * 2.6, abs=1e-6)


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
    fade = FadeIn(w, p)
    fade._prepare()  # the hand-over's set-up, which a V5 animation's changes are written from
    changed = [(c.node, c.prop) for c in fade.changes()]
    assert changed == [(w.node, "opacity")]  # the child's opacity is its parent's times its own


def test_a_copy_remaps_its_until_anchors_and_copies_an_animation_groups_members() -> None:
    from palladion.timeline import AnimationGroup

    x, y = Wait(1), Wait(2)
    c = Sequential(x.until(y.start), y).copy()
    assert c.items[0]._until.item is c.items[1] and c.items[0]._until.which == "start"
    a = square("a")
    g = AnimationGroup(FadeIn(a))
    twin = g.copy()
    assert twin.animations[0] is not g.animations[0] and twin.animations[0].mobjects[0] is a
    inner = Wait(1)
    h = AnimationGroup(Wait(2), Wait(1))
    seq = Sequential(inner, Sequential(h).copy())
    assert seq.items[1].items[0].animations[1] is not h.animations[1]
    s = Scene(fps=30)
    s.timeline = Sequential(g, twin)
    s.to_wire()


def test_manims_animation_settings_keep_their_names() -> None:
    from palladion.rate import linear

    a = square("a")
    fade = FadeIn(a).set_rate_func(linear)
    assert fade.rate_func is linear and fade.mobject is a and Wait(1).mobject is None
    FadeIn.set_default(run_time=3)
    try:
        assert FadeIn(a).run_time == 3 and FadeIn(a, run_time=1).run_time == 1
    finally:
        FadeIn.set_default()
    assert FadeIn(a).run_time == 1


def test_a_mobject_class_default_is_set_and_restored() -> None:
    from palladion.mobject import VMobject

    VMobject.set_default(stroke_width=9)
    try:
        assert VMobject().get_stroke_width() == 9
    finally:
        VMobject.set_default()
    assert VMobject().get_stroke_width() != 9


def test_an_elastic_run_times_upper_bound_given_as_an_expression_is_refused_by_name() -> None:
    """The unbounded sentinel (None, inf) is tested on numbers only, so an expression bound
    reaches the named refusal and is never compared (a traced `==` would branch on it)."""
    from palladion import expr as X
    from palladion.animation import FadeOut
    from palladion.geometry import Square

    with pytest.raises(TypeError, match=r"FadeOut\.run_time: seconds, not Expr"):
        FadeOut(Square(), run_time=(1, X.time()))


@pytest.mark.parametrize("inf", ["float16", "float32", "float64", "longdouble"])
def test_an_elastic_run_times_upper_bound_may_be_a_numpy_infinity(inf) -> None:
    import numpy as np

    from palladion.animation import FadeOut
    from palladion.geometry import Square

    assert FadeOut(Square(), run_time=(1, getattr(np, inf)("inf"))).length == ("elastic", 1, None)
