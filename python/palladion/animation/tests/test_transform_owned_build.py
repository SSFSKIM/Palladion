"""A fade's clean-up onto a target drawn inside an owner (an equation's part or glyph, a
laid-out item), built the way a script runs (`palladion.run(scene)` with `--build`): the
daemon's typeset stage builds the equation, and its layout stage solves the container.
What is asserted is read from the package the run wrote, evaluated at its frames. The
axes' case, which `pld-ir` builds alone, is in test_transform_fade.py. Needs the release
build's palladiond, pld-typeset-corpus and pld-ir: skips without them, unless
PALLADION_REQUIRE_PLD_IR=1."""

from __future__ import annotations

import json
import subprocess
from pathlib import Path

import numpy as np
import pytest

from palladion.mobject import using_measure_provider

from . import golden
from .test_transform_fade import _effectively_visible, _owned_play
from .test_transform_typeset_build import daemon, release  # noqa: F401 (fixtures)

FT_TMS = ["FadeTransform", "TransformMatchingShapes"]


def _run(scene, tmp: Path, pld_ir: str):
    """The package the run built from `scene`, evaluated at each frame (`golden.Evaluated`'s
    reading, of the daemon's package)."""
    from palladion import runner
    from palladion.ir import container

    out = tmp / "out"
    status = runner.run(scene, ["--build", "--out", str(out)], script=tmp / "cell.py")
    assert status == runner.EXIT_OK, json.loads((out / "report.json").read_text())
    ev = golden.Evaluated.__new__(golden.Evaluated)
    ev.package = out / "cell.pldn"
    dump = json.loads(subprocess.run([pld_ir, "dump", str(ev.package)], capture_output=True, text=True,
                                     check=True).stdout)
    ev.nodes = dump["composition"]["nodes"]
    ev.ids = {n["key"]: str(n["id"]) for n in ev.nodes if "key" in n}
    labels = [iv.get("label", "") for iv in dump["composition"]["timing"]["intervals"]]
    ev.spans = {lab: (s["start"], s["end"]) for lab, s in zip(labels, dump["baked"]["solved"], strict=True)}
    ev.resources = {h.hex(): data for h, data in container.read(ev.package.read_bytes()).resources}
    out = subprocess.run([pld_ir, "evaluate", str(ev.package)], capture_output=True, text=True, check=True)
    ev.frames = [json.loads(line)["nodes"] for line in out.stdout.splitlines()]
    return ev


def _leaves(ev, frame: int) -> list:
    """The keys of the nodes that draw at `frame`: visible, with every node holding them,
    and holding none (an owner's frame draws only its members)."""
    parents = {n["parent"] for n in ev.nodes}
    return [n.get("key") for i, n in enumerate(ev.nodes)
            if i not in parents and _effectively_visible(ev, str(n["id"]), frame)]


def _top(ev, frame: int) -> list:
    """The keys of the scene's top-level nodes at `frame` that draw something, in paint order."""
    drawing, parents = set(), {n["parent"] for n in ev.nodes}
    for i, n in enumerate(ev.nodes):
        if i not in parents and _effectively_visible(ev, str(n["id"]), frame):
            while n["parent"] > 0:
                n = ev.nodes[n["parent"]]
            drawing.add(n.get("key"))
    return [k for k in ev.drawn(frame) if k in drawing]


def _world(ev, key: str, frame: int) -> np.ndarray:
    return golden._hex(ev.node(key, frame)["world"]).reshape(4, 4).T


# -- an equation's part or glyph -----------------------------------------------------------
# The equation is on screen from the start. Its part alone, from an equation never on
# screen, is placed by V6's cure (`c3/v6-part-place`), and is not built here.
@pytest.mark.parametrize("kind", ["part", "glyph"])
def test_an_equation_part_on_screen_keeps_its_glyphs_and_places_at_the_clean_up(kind, release, pld_ir,
                                                                                 tmp_path) -> None:
    """Built, the frames around the clean-up draw every glyph of the equation and the
    triangle, the glyph y where the equation drew it before the play, and the copy the
    play faded in ends on y. Where y paints is the open item below."""
    ev = _run(_owned_play("FadeTransform", kind, on_screen=True), tmp_path, pld_ir)
    end = len(ev.frames) - 1
    assert ev.spans["f"][1] == end - 1
    for k in (0, end - 1, end):
        drawn = _leaves(ev, k)  # the unkeyed: the plus, and before the play the square
        assert sorted(x for x in drawn if x is not None) == ["o", "x", "y"], (k, drawn)
        assert drawn.count(None) == (2 if k == 0 else 1), (k, drawn)
    np.testing.assert_allclose(_world(ev, "y", end), _world(ev, "y", 0), rtol=0, atol=1e-6)
    np.testing.assert_allclose(_world(ev, "f.target.0", end - 1), _world(ev, "y", end), rtol=0, atol=1e-6)


@pytest.mark.xfail(strict=True, reason="open, V3's (who holds a target after a clean-up): the glyph stays drawn in "
                                       "the equation, below the triangle, where Manim's scene.add draws it on top")
@pytest.mark.parametrize("kind", ["part", "glyph"])
def test_an_equation_part_on_screen_comes_out_on_top_at_the_clean_up(kind, release, pld_ir, tmp_path) -> None:
    """Manim 0.20.1: the clean-up's `scene.add(eq[2])` removes the part, which
    restructures the equation (its other parts in its place), then adds the part at the
    top, above the triangle added after the equation."""
    ev = _run(_owned_play("FadeTransform", kind, on_screen=True), tmp_path, pld_ir)
    end = len(ev.frames) - 1
    order = [k for k in ev.drawn(end) if k in ("o", "y")]
    assert order == ["o", "y"], ev.drawn(end)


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
        o.node.key = "o"
        scene = Scene(fps=30)
        scene.add(a, o)
        src = VGroup(a) if cls_name == "TransformMatchingShapes" else a
        scene.timeline = Sequential(Wait(1 / 30), getattr(palladion, cls_name)(src, target, key="f"), Wait(1 / 30))
    return scene, provider


@pytest.mark.parametrize("cls_name", FT_TMS)
def test_a_laid_out_item_off_screen_comes_on_alone_where_the_build_places_it(cls_name, daemon, pld_ir,
                                                                           tmp_path) -> None:
    """The row off screen until the clean-up, its layout measured: the build places the
    circle at the solve's origin (the measurement's premise), the copy the play faded in
    ends on it, and the clean-up frame draws the triangle and then the row, of which the
    circle alone (Manim's `scene.add(circle)`)."""
    scene, provider = _laid_out_play(cls_name)
    with using_measure_provider(provider):
        ev = _run(scene, tmp_path, pld_ir)
    end = len(ev.frames) - 1
    np.testing.assert_allclose(_world(ev, "y", end)[:2, 3], BOXES[2][4:6], rtol=0, atol=1e-6)
    copy = next(k for k in ev.ids if k.startswith("f.") and k.endswith("target.0"))
    np.testing.assert_allclose(ev.points(copy, end - 1), ev.points("y", end), rtol=0, atol=1e-6)
    for k in (end - 1, end):
        assert _top(ev, k) == ["o", "own"], (k, _top(ev, k))
        assert sorted(_leaves(ev, k)) == ["o", "y"], (k, _leaves(ev, k))
