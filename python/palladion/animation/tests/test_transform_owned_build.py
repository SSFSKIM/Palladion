"""A fade's clean-up onto a target drawn inside an owner (an equation's part or glyph, a
laid-out item), built the way a script runs (`palladion.run(scene)` with `--build`): the
daemon's typeset stage builds the equation, and its layout stage solves the container.
What is asserted is read from the package the run wrote, evaluated at its frames. The
axes' case, which `pld-ir` builds alone, is in test_transform_fade.py. Needs the release
build's palladiond, pld-measure and pld-ir: skips without them, unless
PALLADION_REQUIRE_PLD_IR=1."""

from __future__ import annotations

import json
import subprocess
from pathlib import Path

import numpy as np
import pytest

from palladion.mobject import using_measure_provider

from . import golden
from .test_transform_fade import _owned_play, _painted, built
from .test_transform_typeset_build import daemon, release  # noqa: F401 (fixtures)

FT_TMS = ["FadeTransform", "TransformMatchingShapes"]


def _run(scene, tmp: Path, pld_ir: str, *, script=None, frames=None):
    """The package the run built from `scene`, evaluated at selected or all frames (`golden.Evaluated`'s
    reading, of the daemon's package)."""
    from palladion import runner
    from palladion.ir import container

    out = tmp / "out"
    script = script or tmp / "cell.py"
    with golden.indexing() as index:
        status = runner.run(scene, ["--build", "--out", str(out)], script=script)
    assert status == runner.EXIT_OK, json.loads((out / "report.json").read_text())
    ev = golden.Evaluated.__new__(golden.Evaluated)
    ev.package = out / script.with_suffix(".pldn").name
    dump = json.loads(subprocess.run([pld_ir, "dump", str(ev.package)], capture_output=True, text=True,
                                     check=True).stdout)
    ev.nodes, ev.index = dump["composition"]["nodes"], index
    ev.ids = {n["key"]: str(n["id"]) for n in ev.nodes if "key" in n}
    labels = [iv.get("label", "") for iv in dump["composition"]["timing"]["intervals"]]
    ev.spans = {lab: (s["start"], s["end"]) for lab, s in zip(labels, dump["baked"]["solved"], strict=True)}
    ev.resources = {h.hex(): data for h, data in container.read(ev.package.read_bytes()).resources}
    evaluate = [pld_ir, "evaluate", str(ev.package)]
    if frames is None:
        ev.frames = [json.loads(line)["nodes"] for line in subprocess.check_output(evaluate).splitlines()]
    else:
        ev.frames = {f: json.loads(subprocess.check_output([*evaluate, "--frames", f"{f}:{f+1}"]))["nodes"]
                     for f in frames}
    return ev


def _world(ev, key: str, frame: int) -> np.ndarray:
    return golden._hex(ev.node(key, frame)["world"]).reshape(4, 4).T


# -- an equation's part or glyph -----------------------------------------------------------
# The equation is on screen from the start. Its part alone, from an equation never on
# screen, is placed by the kernel's owner hand-over (V3's #186); its place is compared on
# the wire with the equation's on screen in `test_transform_fade.py`.
@pytest.mark.parametrize("kind", ["part", "glyph"])
def test_an_equation_part_on_screen_keeps_its_glyphs_and_places_at_the_clean_up(kind, release, pld_ir,
                                                                                 tmp_path) -> None:
    """Built, the frames around the clean-up draw every glyph of the equation and the
    triangle (the square and the copy gone), the glyph y where the equation drew it before
    the play, and the copy the play faded in ends on y. Where y paints is the open item
    below."""
    ev = _run(_owned_play("FadeTransform", kind, on_screen=True), tmp_path, pld_ir)
    end = len(ev.frames) - 1
    assert ev.spans["f"][1] == end - 1
    assert _painted(ev, 0) == ["a", "x", "p", "y", "o"]  # Manim's draw before the play
    for k in (end - 1, end):
        assert _painted(ev, k) == ["x", "p", "y", "o"], k
    np.testing.assert_allclose(_world(ev, "y", end), _world(ev, "y", 0), rtol=0, atol=1e-6)
    np.testing.assert_allclose(_world(ev, "f.target.0", end - 1), _world(ev, "y", end), rtol=0, atol=1e-6)


@pytest.mark.xfail(strict=True, raises=AssertionError,
                   reason="open, V3's (who holds a target after a clean-up): the glyph stays drawn in the equation, "
                          "below the triangle, where Manim's scene.add draws it on top")
@pytest.mark.parametrize("kind", ["part", "glyph"])
def test_an_equation_part_on_screen_comes_out_on_top_at_the_clean_up(kind, release, pld_ir, tmp_path) -> None:
    """Manim 0.20.1: the clean-up's `scene.add(eq[2])` removes the part, which
    restructures the equation (its other parts in its place), then adds the part at the
    top: after the play Manim draws x, the plus, the triangle, then y (pinned venv)."""
    ev = built(lambda: _run(_owned_play("FadeTransform", kind, on_screen=True), tmp_path, pld_ir))
    assert _painted(ev, len(ev.frames) - 1) == ["x", "p", "o", "y"]


# -- a laid-out item -----------------------------------------------------------------------
# The build's solve of `Flex(Square(0.5), Circle(0.3), gap=0.25)` (the daemon's layout
# stage, read off its package): the root's box, then the square's and the circle's, each
# with where its origin goes (`LayoutBox`). A measurement answers the read with these, as
# the daemon's will once K9 wires the layout request.
BOXES = [(-0.675, -0.3, 0.675, 0.3, 0.0, 0.0, -0.3), (-0.675, -0.2, -0.175, 0.3, -0.425, 0.05, -0.2),
         (0.075, -0.3, 0.675, 0.3, 0.375, 0.0, -0.3)]


def _laid_out_play(cls_name: str):
    """`cls_name` from a square onto the circle `y` of a row `own` (a Flex, with a square
    `s`), its layout measured as the build solves it; the row off screen until the
    clean-up, a triangle `o` on screen."""
    import palladion
    from palladion import Circle, Square, Triangle, VGroup
    from palladion.layout import Flex
    from palladion.layout.measure import RecordedLayout, layout_request
    from palladion.timeline import Scene, Sequential, Wait

    target, s = Circle(radius=0.3), Square(0.5)
    target.node.key, s.node.key = "y", "s"
    owner = Flex(s, target, gap=0.25, key="own")
    provider = RecordedLayout({layout_request(owner): BOXES})
    with using_measure_provider(provider):
        a, o = Square().shift([-3.0, 0.0, 0.0]), Triangle()
        a.node.key, o.node.key = "a", "o"
        scene = Scene(fps=30)
        scene.add(a, o)
        src = VGroup(a) if cls_name == "TransformMatchingShapes" else a
        scene.timeline = Sequential(Wait(1 / 30), getattr(palladion, cls_name)(src, target, key="f"), Wait(1 / 30))
    return scene, provider


@pytest.mark.parametrize("cls_name", FT_TMS)
def test_a_laid_out_item_off_screen_comes_on_alone_where_the_build_places_it(cls_name, daemon, pld_ir,
                                                                           tmp_path) -> None:
    """The row off screen until the clean-up, its layout measured: the build places the
    circle at the solve's origin (the measurement's premise), what the play faded in (a copy of the
    circle, or the circle itself) ends there, and from the play's last frame the draw is the circle alone, in the
    square's place under the triangle, the source and a copy gone."""
    scene, provider = _laid_out_play(cls_name)
    with using_measure_provider(provider):
        ev = _run(scene, tmp_path, pld_ir)
    end = len(ev.frames) - 1
    np.testing.assert_allclose(_world(ev, "y", end)[:2, 3], BOXES[2][4:6], rtol=0, atol=1e-6)
    comes = next((k for k in ev.ids if k.startswith("f.") and k.endswith("target.0")), "y")
    assert (comes == "y") == (cls_name == "TransformMatchingShapes")
    np.testing.assert_allclose(ev.points(comes, end - 1), ev.points("y", end), rtol=0, atol=1e-6)
    assert ev.style(comes, 1)[7] == 0.0 < ev.style(comes, 16)[7] < 1.0 == ev.style("y", end)[7]
    assert _painted(ev, 0) == ["a", "o"]
    for k in (end - 1, end):
        assert _painted(ev, k) == ["y", "o"], k
