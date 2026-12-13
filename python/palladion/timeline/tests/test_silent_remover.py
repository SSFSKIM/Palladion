"""A remover of some length whose subject nothing ever puts on screen (C3's ruling on V3's
census, 2026-12-12): Manim's play adds its subject at its start and draws it going out,
where the package would draw nothing, so the compile refuses it (`never_on_screen`), naming
the first play that acts on it; the remedy, an `Add` of it just before that play, builds
and draws the subject there. What draws as Manim's does is not refused: a
`TransformMatchingShapes` whose source parts are all matched (its replacement draws them),
an item of no length (`Remove`, Manim's `Scene.remove` of what is absent), and a remover of
a node that is shown earlier."""

from __future__ import annotations

import re

import pytest

import palladion as P
from palladion import timeline as TL
from palladion.animation.add import Add

SILENT = re.compile(r"takes (\w+)(?: '\w+')?(?: \(made at [^)]*:\d+\))? off screen, and nothing puts it on screen before it \(scene.add, an "
                    r"introduction\), so here it draws nothing where Manim's play adds it: put an Add of it just "
                    r"before (\w+) at ")


def _scene(*items, add=()):
    s = TL.Scene(fps=30)
    s.add(P.Circle().shift(3 * P.RIGHT), *add)
    s.timeline = TL.Sequential(*items)
    return s


def _refused(s) -> tuple[str, str]:
    with pytest.raises(ValueError) as e:
        s.to_wire()
    m = SILENT.search(str(e.value))
    assert m, str(e.value)
    return m.group(1), m.group(2)


def _pair():
    return P.VGroup(P.Square(), P.Circle().shift(P.LEFT))


@pytest.mark.parametrize("subject,make,leaf", [
    (P.Square, lambda a: P.FadeOut(a), "Square"),
    (P.Square, lambda a: P.Uncreate(a), "Square"),
    (P.Square, lambda a: P.FadeTransform(a, P.Triangle()), "Square"),
    (_pair, lambda a: P.TransformMatchingShapes(a, P.VGroup(P.Square().shift(P.DOWN), P.Star())), "Circle"),
], ids=["FadeOut", "Uncreate", "FadeTransform", "TransformMatchingShapes-unmatched"])
def test_a_remover_of_what_was_never_shown_is_refused_and_an_add_before_it_builds(subject, make, leaf,
                                                                                   pld_ir) -> None:
    """Refused, naming the leaf (of a TransformMatchingShapes' source, the part it does not
    match); with the remedy as worded it builds, and mid-play it draws what the scene with
    the subject on screen from the start draws there (Manim's picture from the play's start)."""
    item = make(subject())
    assert _refused(_scene(TL.Wait(1), item)) == (leaf, type(item).__name__)
    a = subject()
    assert pld_ir.build(_scene(TL.Wait(1), make(a), add=[a]), "shown").returncode == 0
    want = len(pld_ir.entities(45, "shown"))
    a = subject()
    assert pld_ir.build(_scene(TL.Wait(1), Add(a), make(a))).returncode == 0
    assert len(pld_ir.entities(45)) == want > 1


def test_the_refusal_names_the_first_play_that_acts_on_it() -> None:
    """`Indicate(q)` then `FadeOut(q)`: Manim adds q at the Indicate's play, so the Add goes
    before it; with it there, the scene builds."""
    q = P.Dot()
    assert _refused(_scene(P.Indicate(q), P.FadeOut(q))) == ("Dot", "Indicate")
    q = P.Dot()
    _scene(Add(q), P.Indicate(q), P.FadeOut(q)).to_wire()


def test_what_draws_as_manims_does_is_not_refused(remove_class) -> None:
    a = P.Square()  # shown earlier, by an introduction
    _scene(P.FadeIn(a), P.FadeOut(a)).to_wire()
    a = P.Square()  # on the scene before the timeline
    _scene(P.FadeOut(a), add=[a]).to_wire()
    a = P.Square()  # Manim's Scene.remove of what is absent: a no-op there too
    _scene(TL.Wait(1), remove_class(a)).to_wire()
    _scene(P.TransformMatchingShapes(_pair(),  # every source part matched: the replacement draws them
                                     P.VGroup(P.Square().shift(P.DOWN), P.Circle().shift(P.UP)))).to_wire()


def _frames(pld_ir, s, frames) -> list:
    """Each frame's drawn keys in paint order and `a`'s stroke opacity (its paint's alpha
    times the draw's opacity), from the built package."""
    import json
    import struct
    import subprocess

    def f32(x: str) -> float:
        return struct.unpack(">f", bytes.fromhex(x[4:]))[0]

    assert pld_ir.build(s).returncode == 0
    pkg = str(pld_ir.tmp / "scene.pldn")
    dump = json.loads(subprocess.run([pld_ir.exe, "dump", pkg], capture_output=True, text=True, check=True).stdout)
    nodes, ents = dump["composition"]["nodes"], dump["entities"]
    out = []
    for f in frames:
        snap = json.loads(subprocess.run([pld_ir.exe, "snapshot", pkg, "--frame", str(f)], capture_output=True,
                                         text=True, check=True).stdout)
        order, alpha = [], None
        for d in (d for st in snap["overlay"]["steps"] for d in st.get("draws", [])):
            k = nodes[ents[d["entity"]]["node"]].get("key")
            order += [k] if k not in order else []
            if k == "a" and d.get("stroke"):
                alpha = round(f32(d["paint"]["value"]["color"]["w"]) * f32(d.get("opacity", "f32:3f800000")), 4)
        out.append([order, alpha])
    return out


@pytest.mark.parametrize("shape", ["first", "earlier"])
def test_the_remedy_as_worded_draws_the_releases_frames(shape, pld_ir) -> None:
    """The remedy where the remover is the first play that acts on `a` (after a wait), and
    where an earlier play does (an Indicate): at every frame of the plays, the drawn order
    beside an overlapping bystander and `a`'s opacity are the pinned Manim's
    (`silent_remover_manim.json`, written by `silent_remover_manim.py`)."""
    import json
    from pathlib import Path

    want = json.loads((Path(__file__).parent / "silent_remover_manim.json").read_text())[shape]
    s = TL.Scene(fps=30)
    a, b = P.Square(key="a").shift(0.3 * P.RIGHT), P.Circle(key="b")
    s.add(b)
    if shape == "first":
        s.timeline, frames = TL.Sequential(TL.Wait(1), Add(a), P.FadeOut(a)), range(30, 60)
    else:
        s.timeline, frames = TL.Sequential(Add(a), P.Indicate(a), P.FadeOut(a)), range(0, 60)
    assert _frames(pld_ir, s, frames) == want


def test_a_play_acting_on_a_node_no_item_shows_or_removes_meets_the_older_refusal_alone() -> None:
    """One cause, one remedy: an `Indicate` of a node no item introduces or removes is the
    older "never on screen" refusal's, and its remedy as worded (scene.add) builds with no
    second refusal; once a remover takes the node off, the node is the scene's and only this
    refusal fires, naming the Indicate."""
    q = P.Dot()
    with pytest.raises(ValueError, match=r"Indicate acts on Dot, which is never on screen: add it with scene.add"):
        _scene(P.Indicate(q)).to_wire()
    q = P.Dot()
    _scene(P.Indicate(q), add=[q]).to_wire()
    q = P.Dot()
    assert _refused(_scene(P.Indicate(q), P.FadeOut(q))) == ("Dot", "Indicate")
