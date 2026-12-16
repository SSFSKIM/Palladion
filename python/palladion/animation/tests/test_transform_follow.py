"""A follower of a morph (C3 V5 M3): the handle `morph` of a `ReplacementTransform` draws
the in-betweens, and something placed by a read of it follows them as Manim's follower
of the morphing source does (golden `v5_transform_follow`); it is read only, a scene that
never reads it builds what it built before, and an animation never played adds nothing."""

from __future__ import annotations

import re

import pytest

from . import golden

CASES = golden.load("v5_transform_follow")
FOLLOWING = [c for c in CASES if not c["name"].startswith("a follower of the source")]


def follow(dot, f):
    """What the author writes for Manim's updater on the source: follow `f.morph`."""
    from palladion import UP

    dot.always.next_to(f.morph, UP)
    return dot


@pytest.mark.parametrize("case", FOLLOWING, ids=[c["name"] for c in FOLLOWING])
def test_a_follower_of_the_morph_equals_manims_follower_of_its_source(case, pld_ir, tmp_path) -> None:
    """Frames 1 to `frames` are the play's and the one after it: there, under a rate that
    ends where it began (`there_and_back`), the morph holds the rate's final value, the
    source's shape, as Manim's source does after `finish()`. Before the play the morph
    holds the source as captured at its start, which Manim's follower of the source sees
    at the play's first frame."""
    import numpy as np

    ev, keys = golden.compare(case, pld_ir, tmp_path, extra={"follow": follow})
    dot = golden.decode(case["points"][0])
    np.testing.assert_allclose(ev.points(keys[0], 0), dot[0], rtol=0, atol=golden.TOL)


def _scene(*adds):
    from palladion.timeline import Scene

    scene = Scene(fps=30)
    scene.add(*adds)
    return scene


def _pilot():
    """The pilot's form (`pilot_transform.py`), its code compiled as a module of the
    package, as the pilot's was: its frames are the library's, so every call site the
    build records is the author's, as with the class under test."""
    import os

    from palladion import expr as X

    path = os.path.join(os.path.dirname(__file__), "pilot_transform.py")
    with open(path, encoding="utf-8") as f:
        code = compile(f.read(), os.path.join(X._PKG, "morph", "_pilot_oracle.py"), "exec")
    ns = {"__name__": "palladion.morph._pilot_oracle"}
    exec(code, ns)  # noqa: S102 (a file of this repository's tests)
    return ns["PilotReplacementTransform"]


def test_one_path_unread_builds_the_pilots_package_byte_for_byte(pld_ir, tmp_path) -> None:
    """A scene that never reads `t.morph` builds what the pilot's form built at identical
    authoring and provenance: the wire and the built package, byte for byte, on the tree's
    presence (the scene-list model decides `ReplacementTransform`'s scene and stops on the
    pilot's class, which no recorded case plays: C3 AD17 stage C)."""
    import subprocess

    from palladion.timeline.listpresence import TREE

    from palladion import Circle, ReplacementTransform, Square
    from palladion.timeline import Sequential, Wait

    def built(cls, name: str) -> tuple[bytes, bytes]:
        a, b = Square(), Circle()
        a.node.key, b.node.key = "a", "b"
        scene = _scene(a)
        scene.timeline = Sequential(Wait(1 / 30), cls(a, b, key="m", run_time=0.5), Wait(1 / 30))
        wire = scene._to_wire(TREE)
        (tmp_path / f"{name}.wire").write_bytes(wire)
        subprocess.run([pld_ir, "build", str(tmp_path / f"{name}.wire"), "-o", str(tmp_path / f"{name}.pldn")],
                       check=True, capture_output=True)
        return wire, (tmp_path / f"{name}.pldn").read_bytes()

    pilot, now = built(_pilot(), "pilot"), built(ReplacementTransform, "now")
    assert now[0] == pilot[0], "the wire differs from the pilot's"
    assert now[1] == pilot[1], "the built package differs from the pilot's"


def test_one_path_unread_is_one_morph_node_and_read_is_a_group_over_it() -> None:
    from palladion import Circle, ReplacementTransform, Square
    from palladion.timeline import Sequential

    a, b = Square(), Circle()
    rt = ReplacementTransform(a, b, key="m")
    scene = _scene(a)
    scene.timeline = Sequential(rt)
    scene.to_wire()
    assert rt._group is None and rt._single.node.key == "m.morph" and rt._single.node.parent is None
    handle = rt.morph
    scene.to_wire()
    assert handle is rt.morph and [n.key for n in handle.node.children] == ["m.morph.0"]
    assert handle.node.key == "m.morph"


def test_an_animation_never_played_adds_nothing() -> None:
    from palladion import Circle, ReplacementTransform, Square
    from palladion.timeline import Sequential, Wait

    def built(make: bool) -> bytes:
        a = Square()
        a.node.key = "a"
        scene = _scene(a)
        if make:
            ReplacementTransform(a, Circle(), key="m").morph  # noqa: B018 (read, never played)
        scene.timeline = Sequential(Wait(1))
        return scene.to_wire()

    assert built(True) == built(False)


def test_a_copy_has_its_own_handle() -> None:
    from palladion import Circle, ReplacementTransform, Square

    rt = ReplacementTransform(Square(), Circle())
    assert rt.copy().morph is not rt.morph


def test_a_base_edit_of_the_morph_handle_is_refused_and_a_read_of_it_is_not() -> None:
    """The morph handle is the transform's to write (V3's `read_only`): a base edit is
    refused at the author's line, naming the transform; reading it is allowed."""
    from palladion import UP, Circle, ReplacementTransform, Square
    from palladion.ir.diagnostics import DiagnosticError

    rt = ReplacementTransform(Square(), Circle(), key="m")
    rt.morph.live.get_center()  # a read (of the evaluated morph)
    with pytest.raises(DiagnosticError, match="READ_ONLY_HANDLE") as e:
        rt.morph.shift(UP)
    assert "ReplacementTransform 'm'" in str(e.value) and "draws a morph" in str(e.value)
    assert e.value.file == __file__


def test_animate_of_the_morph_handle_is_refused_at_its_first_method() -> None:
    from palladion import UP, Circle, ReplacementTransform, Square
    from palladion.ir.diagnostics import DiagnosticError

    rt = ReplacementTransform(Square(), Circle())
    b = rt.morph.animate(run_time=1)  # arguments alone write nothing
    with pytest.raises(DiagnosticError, match="READ_ONLY_HANDLE") as e:
        b.shift(UP)
    assert e.value.file == __file__


def test_a_clip_of_another_animation_on_the_morph_handle_is_refused_and_one_on_its_target_builds(
        pld_ir, tmp_path) -> None:
    """A clip another animation writes on the morph handle is refused at that animation's
    line (the compile's READ_ONLY_HANDLE); the same fade of the transform's target, which
    the morph hands over to, builds."""
    from palladion import Circle, FadeOut, ReplacementTransform, Square
    from palladion.ir.diagnostics import DiagnosticError
    from palladion.timeline import Sequential

    a = Square()
    rt = ReplacementTransform(a, Circle())
    scene = _scene(a)
    fade = FadeOut(rt.morph)
    scene.timeline = Sequential(rt, fade)
    with pytest.raises(DiagnosticError, match="READ_ONLY_HANDLE") as e:
        scene.to_wire()
    assert (e.value.file, e.value.line) == fade.site
    a, b = Square(), Circle()
    b.node.key = "b"
    scene = _scene(a)
    scene.timeline = Sequential(ReplacementTransform(a, b, key="m"), FadeOut(b, key="f"))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    assert ev.visible("m.morph", 15) and ev.visible("b", 45)


def _build(pld_ir, scene, tmp_path):
    import subprocess

    wire = tmp_path / "s.wire"
    wire.write_bytes(scene.to_wire())
    return subprocess.run([pld_ir, "build", str(wire), "-o", str(tmp_path / "s.pldn")], capture_output=True,
                          text=True)


def test_the_morph_handle_as_a_morphs_endpoint_is_refused() -> None:
    from palladion import Circle, ReplacementTransform, Square, Triangle
    from palladion.timeline import Sequential

    a = Square()
    rt = ReplacementTransform(a, Circle())
    scene = _scene(a)
    scene.timeline = Sequential(rt, ReplacementTransform(rt.morph, Triangle()))
    with pytest.raises(NotImplementedError, match=r"test_transform_follow.py:\d+: .* draws a morph.*MORPH_ENDPOINT"):
        scene.to_wire()


def test_a_spring_reading_the_morph_handle_is_refused_by_the_build_and_one_beside_it_builds(pld_ir, tmp_path) -> None:
    """The build bakes a spring before a morph, so a spring that reads the morph handle is
    refused at the author's line; a spring beside the morph that reads nothing of it
    builds."""
    import sys

    from palladion import RIGHT, Circle, Dot, ReplacementTransform, Square, SpringTo
    from palladion.timeline import Parallel, Sequential

    a, dot = Square(), Dot()
    rt = ReplacementTransform(a, Circle())
    spring = SpringTo(dot, rt.morph.live.get_center(), stiffness=100.0, damping=10.0)
    line = sys._getframe().f_lineno - 1
    scene = _scene(a, dot)
    scene.timeline = Sequential(Parallel(rt, spring))
    built = _build(pld_ir, scene, tmp_path)
    assert built.returncode != 0 and "BAKE_INPUT_UNAVAILABLE" in built.stderr, built.stderr
    sites = re.findall(r'"file":"([^"]*)","line":(\d+)', built.stderr)  # a path relative to the checkout
    assert any(__file__.endswith("/" + f) and n == str(line) for f, n in sites), (line, sites)  # the spring's call
    a, dot = Square(), Dot()
    dot.node.key = "dot"
    scene = _scene(a, dot)
    scene.timeline = Sequential(Parallel(ReplacementTransform(a, Circle(), key="m"),
                                         SpringTo(dot, RIGHT, stiffness=100.0, damping=10.0)))
    ev = golden.Evaluated(pld_ir, scene, tmp_path, name="beside")
    assert ev.visible("m.morph", 15) and ev.visible("dot", 15)


def test_both_named_differences_in_one_case(pld_ir, tmp_path) -> None:
    """The target is sampled at the morph's end, and a follower of the source reads the
    source. Manim copies its target when the play begins and morphs its source in place:
    with the target moved beside the morph, its in-betweens head for where the target
    stood, and a dot next to the source rides on them. Here the morph heads for where the
    target ends (each in-between Manim's plus alpha times the move), and the dot next to
    the source stays where the source stood (a follower of the morph writes `t.morph`)."""
    import numpy as np

    from palladion import RIGHT, UP, ReplacementTransform
    from palladion.rate import smooth
    from palladion.timeline import Parallel, Scene, Sequential, Wait

    case = next(c for c in CASES if c["name"].startswith("a follower of the source"))
    objs = golden.PROGRAMS.run(case["steps"][:-2], golden.Namespace(), golden.Color, lambda step, v: None)
    a, b, dot = objs["a"], objs["b"], objs["dot"]
    for h, k in ((a, "a"), (b, "b"), (dot, "dot")):
        h.node.key = k
    dot.always.next_to(a, UP)
    scene = Scene(fps=30)
    scene.add(a, dot)
    # nothing after the morph: a frame after its clean-up would show the follower reading the
    # source, which Manim draws in the target's shape there (refused: `REPLACED_SOURCE_REUSED`)
    scene.timeline = Sequential(Wait(1 / 30), Parallel(ReplacementTransform(a, b, run_time=0.5, key="m"),
                                                       b.animate(run_time=0.5).shift(RIGHT)))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    manim_a, manim_dot = (golden.decode(p) for p in case["points"])
    still = ev.points("dot", 0)
    for k in range(case["frames"]):
        alpha = float(smooth(k / case["frames"]))
        np.testing.assert_allclose(ev.points("m.morph", 1 + k) - manim_a[k],
                                   np.tile(alpha * RIGHT, (len(manim_a[k]), 1)), rtol=0, atol=golden.TOL)
        np.testing.assert_allclose(ev.points("dot", 1 + k), still, rtol=0, atol=golden.TOL)
    np.testing.assert_allclose(manim_dot[0], still, rtol=0, atol=golden.TOL)  # the two agree at the start
    assert np.abs(manim_dot[case["frames"] - 1] - still).max() > 0.5  # and part as Manim's dot rides the morph
