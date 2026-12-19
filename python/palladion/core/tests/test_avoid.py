"""Avoidance in the core (C3 V8, package.fbs Avoid): a node states where the build may place
it and what it keeps clear of (`Node.set_avoid`, written as `Node.avoid`), and a re-choice pose
(`Scene.rechoice`, a LayoutPose with no sets) asks the build to choose again. The core emits
them; the author's `next_to(..., avoid=...)` is the SDK's, built on these."""

from __future__ import annotations

import math
import os
import subprocess
from pathlib import Path as File

import pytest

from palladion import expr as E
from palladion.core import Flex, Group, Path, Scene
from palladion.ir import container
from palladion.ir import schema_fb as fb

V = fb.PathVerb
SQUARE = ([V.MoveTo, V.LineTo, V.LineTo, V.LineTo, V.Close], [[0, 0], [1, 0], [1, 1], [0, 1]])
NONE = 0xFFFFFFFF
ROOT = File(__file__).resolve().parents[4]


def package(scene: Scene):
    return fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir, 0)


def labelled() -> tuple[Scene, Path, Path, Path]:
    """A scene: an obstacle, a label that avoids it and the obstacle's sibling, under a group; one beat."""
    s = Scene()
    obstacle, sibling, label = Path(*SQUARE), Path(*SQUARE), Path(*SQUARE)
    s.add(Group(obstacle, sibling), label)
    label.set_avoid([(0, 0), (1.5, -2)], [obstacle, sibling], clearance=0.25)
    s.timeline = s.beat(1)
    return s, obstacle, sibling, label


def test_an_avoid_is_written_with_its_candidates_obstacles_and_clearance() -> None:
    s, obstacle, sibling, label = labelled()
    comp = package(s).Composition()
    assert comp.NodesLength() == 5  # root, group, obstacle, sibling, label (preorder)
    a = comp.Nodes(4).Avoid()
    assert a is not None
    assert [(a.Candidates(i).X(), a.Candidates(i).Y()) for i in range(a.CandidatesLength())] == [(0.0, 0.0),
                                                                                               (1.5, -2.0)]
    assert a.ObstaclesAsNumpy().tolist() == [2, 3]
    assert a.Clearance() == 0.25
    assert all(comp.Nodes(i).Avoid() is None for i in range(4))
    # Cleared again, the node writes none.
    label.set_avoid(None)
    assert package(s).Composition().Nodes(4).Avoid() is None


def test_a_rechoice_is_a_pose_with_no_sets_on_the_node_that_avoids() -> None:
    s, _, _, label = labelled()
    a, b = s.beat(1), s.beat(0)
    s.timeline = s.seq(s._intervals[0], a, b)
    pose = s.rechoice(label, during=a, rate=lambda p: p * p, site=("author.py", 12))
    assert pose.container is label and pose.during is a and pose.sets == ()
    s.rechoice(label, during=b)  # a step, linear
    comp = package(s).Composition()
    assert comp.LayoutPosesLength() == 2
    p, q = comp.LayoutPoses(0), comp.LayoutPoses(1)
    assert (p.Node(), p.Interval(), p.SetsLength(), p.Provenance().Line()) == (4, 1, 0, 12)
    assert p.Provenance().File().decode() == "author.py"
    assert p.Rate() != NONE and comp.Expr().Nodes(p.Rate()).Op() == fb.ExprOp.Mul
    assert (q.Node(), q.Interval(), q.SetsLength(), q.Rate()) == (4, 2, 0, NONE)


def test_wrong_avoids_and_rechoices_are_refused() -> None:
    s, obstacle, _, label = labelled()
    with pytest.raises(TypeError, match="a Flex or a Grid cannot avoid"):
        Flex().set_avoid([(0, 0)], [obstacle], clearance=0.1)
    for candidates, why in (([], "at least one candidate"), ([(0, math.nan)], "finite"),
                            ([(math.inf, 0)], "finite"), ([(0, 0, 0)], r"an \(x, y\) pair"),
                            ([(E.time(), 0)], "a number"), ([(True, 0)], "a number")):
        with pytest.raises((TypeError, ValueError), match=why):
            label.set_avoid(candidates, [obstacle], clearance=0.1)
    with pytest.raises(ValueError, match="the node itself"):
        label.set_avoid([(0, 0)], [label], clearance=0.1)
    with pytest.raises(TypeError, match="an obstacle is a Node"):
        label.set_avoid([(0, 0)], ["obstacle"], clearance=0.1)
    for clearance in (0, -1, math.nan, math.inf, "1"):
        with pytest.raises((TypeError, ValueError), match="clearance"):
            label.set_avoid([(0, 0)], [obstacle], clearance=clearance)
    assert label.avoid.clearance == 0.25  # a refused call changed nothing
    # A re-choice: of a node that states avoid, during an interval of this scene.
    with pytest.raises(ValueError, match="states no avoid"):
        s.rechoice(obstacle, during=s._intervals[0])
    with pytest.raises(ValueError, match="an interval of this scene"):
        s.rechoice(label, during=Scene().beat(1))
    with pytest.raises(ValueError, match="a re-choice's rate returns one value"):
        s.rechoice(label, during=s._intervals[0], rate=lambda p: (p, p))
    assert s._layout_poses == []
    # What changed after it was declared is refused when the package is written.
    s.rechoice(label, during=s._intervals[0], site=("author.py", 9))
    label.set_avoid(None)
    with pytest.raises(ValueError, match="the layout pose at author.py:9: Path states no avoid"):
        s.to_wire()
    label.set_avoid([(0, 0)], [Path(*SQUARE)], clearance=0.1)
    with pytest.raises(ValueError, match=r"an obstacle Path avoids is Path, which is not on this scene: add it, "
                                         r"`scene\.add\(node\)`"):
        s.to_wire()


def test_a_copy_avoids_the_same_obstacles() -> None:
    _, obstacle, _, label = labelled()
    twin = label.copy()
    assert twin.avoid is label.avoid and twin.avoid.obstacles[0] is obstacle


def test_a_failed_compile_takes_its_avoid_and_rechoices_back() -> None:
    s, obstacle, _, label = labelled()
    before = label.avoid
    with pytest.raises(RuntimeError):
        with s.compiling():
            label.set_avoid([(9, 9)], [obstacle], clearance=1)
            s.rechoice(label, during=s._intervals[0])
            raise RuntimeError("the author's error")
    assert label.avoid is before and s._layout_poses == []


# -- the engine's validation of the bytes ----------------------------------------------

@pytest.fixture(scope="module")
def pld_ir() -> str:
    exe = os.environ.get("PALLADION_PLD_IR") or str(ROOT / "build" / "release" / "cpp" / "ir" / "pld-ir")
    if not os.path.exists(exe):
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no pld-ir: build it or set PALLADION_PLD_IR")
        pytest.skip("no pld-ir built")
    return exe


def built(pld_ir: str, s: Scene, tmp: File) -> subprocess.CompletedProcess:
    (tmp / "scene.wire").write_bytes(s.to_wire())
    return subprocess.run([pld_ir, "build", str(tmp / "scene.wire"), "-o", str(tmp / "scene.pldn")],
                          capture_output=True, text=True)


def test_the_engine_reads_what_the_core_writes(pld_ir, tmp_path) -> None:
    # pld-ir builds without the layout stage, which places a node that avoids: the package passes
    # validation and is refused at its close, naming the node, since no stage laid the scene out.
    s, obstacle, _, label = labelled()
    a = s.beat(1)
    s.timeline = s.seq(s._intervals[0], a)
    s.rechoice(label, during=a, rate=lambda p: p * p)
    p = built(pld_ir, s, tmp_path)
    assert p.returncode != 0, p.stdout
    assert "PACKAGE_INVALID" in p.stderr and ("node 4 is placed by the layout stage (it states avoid): no stage of "
                                              "this build laid the scene out") in p.stderr, p.stderr
    # What only the validator refuses: an obstacle that holds the node, and a runtime input in what the
    # choice reads.
    s2, obstacle2, _, label2 = labelled()
    holder = Group()
    s2.add(holder)
    s2.root.children.remove(label2)
    label2.parent = None
    holder.add(label2)
    label2.set_avoid([(0, 0)], [holder], clearance=0.1)
    p = built(pld_ir, s2, tmp_path)
    assert p.returncode != 0 and "PACKAGE_INVALID" in p.stderr and "its ancestor or its descendant" in p.stderr, \
        p.stderr
    s3, obstacle3, _, _ = labelled()
    obstacle3.translation = (s3.runtime_input("slider"), 0, 0)
    p = built(pld_ir, s3, tmp_path)
    assert p.returncode != 0 and "RUNTIME_INPUT_IN_BAKED_SINK" in p.stderr and "Node.avoid" in p.stderr, p.stderr
