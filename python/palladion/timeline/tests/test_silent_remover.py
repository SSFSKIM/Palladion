"""A remover of some length whose subject nothing ever puts on screen (C3's ruling on V3's
census, 2026-12-12, cut to its plain shape after two reads): Manim's play adds its subject
at its start and draws it going out, where the package would draw nothing. The compile
refuses it (`never_on_screen`) where the whole handle is never shown and every play acting
on it up to the remover is a child of the root `Sequential` with no anchor, naming one
remedy: an `Add` of it just before the first of those plays, which builds and draws the
release's frames. Everywhere else it is silent by design (logged, for the lift that adds
the subject at its play's start), and the scene builds as before: a handle partly shown, a
play inside a group or wrapper, an anchored play, plays the tree leaves unordered."""

from __future__ import annotations

import re

import pytest

import palladion as P
from palladion import timeline as TL
from palladion.animation.add import Add

SILENT = re.compile(r"takes (\w+) \(made at [^)]*:\d+\) off screen, and nothing puts it on screen before it "
                    r"\(scene.add, an introduction\), so here it draws nothing where Manim's play adds it: put an Add "
                    r"of it just before (\w+) at [^ ]*:\d+, the root Sequential's item (\d+)$")


def _scene(*items, add=()):
    s = TL.Scene(fps=30)
    s.add(P.Circle().shift(3 * P.RIGHT), *add)
    s.timeline = TL.Sequential(*items)
    return s


def _refused(s) -> tuple[str, str, int]:
    with pytest.raises(ValueError) as e:
        s.to_wire()
    m = SILENT.search(str(e.value))
    assert m, str(e.value)
    return m.group(1), m.group(2), int(m.group(3))


@pytest.mark.parametrize("make", [lambda a: P.FadeOut(a), lambda a: P.Uncreate(a),
                                  lambda a: P.FadeTransform(a, P.Triangle())],
                         ids=["FadeOut", "Uncreate", "FadeTransform"])
def test_a_remover_of_what_was_never_shown_is_refused_and_an_add_before_it_builds(make, pld_ir) -> None:
    """Refused, naming the handle and the remover as the root's second item; with the remedy
    as worded it builds, and mid-play it draws what the scene with the subject on screen
    from the start draws there (Manim's picture from the play's start)."""
    item = make(P.Square())
    assert _refused(_scene(TL.Wait(1), item)) == ("Square", type(item).__name__, 2)
    a = P.Square()
    assert pld_ir.build(_scene(TL.Wait(1), make(a), add=[a]), "shown").returncode == 0
    want = len(pld_ir.entities(45, "shown"))
    a = P.Square()
    assert pld_ir.build(_scene(TL.Wait(1), Add(a), make(a))).returncode == 0
    assert len(pld_ir.entities(45)) == want > 1


def _frames(pld_ir, s, frames) -> list:
    """Each frame's drawn keyed leaves in paint order, each with its stroke's opacity (its
    paint's alpha times the draw's opacity), from the built package."""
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
        row = []
        for d in (d for st in snap["overlay"]["steps"] for d in st.get("draws", [])):
            k = nodes[ents[d["entity"]]["node"]].get("key")
            if k is not None and d.get("stroke"):
                row.append([k, round(f32(d["paint"]["value"]["color"]["w"]) * f32(d.get("opacity", "f32:3f800000")),
                                     4)])
        out.append(row)
    return out


def _shape(shape: str):
    """`shape`'s scene as authored (refused) and with the remedy as worded, what the refusal
    names (the handle's class, the play's class, its place among the root's children), and
    the frames compared."""
    def scene(remedy: bool):
        a = P.Square(key="a").shift(0.3 * P.RIGHT)
        p, q = P.Square(key="p").shift(P.LEFT), P.Triangle(key="q").shift(0.5 * P.RIGHT)
        g = P.VGroup(p, q)
        add = (lambda h: [Add(h)]) if remedy else (lambda h: [])
        timeline = {
            "first": lambda: [TL.Wait(1), *add(a), P.FadeOut(a)],
            "earlier": lambda: [*add(a), P.Indicate(a), P.FadeOut(a)],
            "whole": lambda: [*add(g), P.FadeOut(g)],
            "alone": lambda: [*add(q), P.FadeOut(q)],
        }[shape]()
        s = TL.Scene(fps=30)
        s.add(P.Circle(key="bys"))
        s.timeline = TL.Sequential(*timeline)
        return s

    names = {"first": ("Square", "FadeOut", 2), "earlier": ("Square", "Indicate", 1),
             "whole": ("VGroup", "FadeOut", 1), "alone": ("Triangle", "FadeOut", 1)}[shape]
    frames = {"first": range(30, 60), "earlier": range(60), "whole": range(30), "alone": range(30)}[shape]
    return scene, names, frames


@pytest.mark.parametrize("shape", ["first", "earlier", "whole", "alone"])
def test_the_remedy_as_worded_draws_the_releases_frames(shape, pld_ir) -> None:
    """The remover first (after a wait); an earlier Indicate first; a group removed whole; a
    member of a group never shown, removed alone: each refused as named, and with the Add
    the text words, at every frame of the plays the drawn leaves beside a bystander, in
    paint order, and their opacity are the pinned Manim's (`silent_remover_manim.json`,
    written by `silent_remover_manim.py`)."""
    import json
    from pathlib import Path

    scene, names, frames = _shape(shape)
    assert _refused(scene(False)) == names
    want = json.loads((Path(__file__).parent / "silent_remover_manim.json").read_text())[shape]
    assert _frames(pld_ir, scene(True), frames) == want


def test_the_play_is_named_by_its_place_where_several_share_a_line() -> None:
    a = P.Square()
    s = TL.Scene(fps=30)
    s.timeline = TL.Sequential(TL.Wait(1), P.Indicate(P.Circle()), TL.Wait(1), P.Indicate(a), P.FadeOut(a))
    assert _refused(s) == ("Square", "Indicate", 4)


def _silent_shapes(remove_class):
    """Scenes the guard leaves silent by design, each building as before it."""
    from palladion.animation import ChangeSpeed

    class Hide(TL.Animation):
        def removes(self):
            return list(self.mobjects)

    a, b, p, q = P.Square(), P.Circle(), P.Square(), P.Triangle()
    g = P.VGroup(p, q)
    owner, part = P.Square(), P.Triangle()
    owner.add(part)
    src = P.VGroup(P.Square(), P.Circle().shift(P.LEFT))
    late = P.FadeOut(P.Dot())
    late.at(1)
    return {
        "partly shown": [P.FadeIn(p), P.FadeOut(g)],
        "a parent whose child is shown": [P.FadeIn(part), P.FadeOut(owner)],
        "in a group": [P.AnimationGroup(P.FadeIn(b), P.FadeOut(a))],
        "acted on inside a Succession": [P.Succession(P.Indicate(a), run_time=2), P.FadeOut(a)],
        "in a Parallel": [TL.Parallel(TL.Wait(2), P.FadeOut(P.Star()))],
        "anchored": [TL.Wait(2), late],
        "in a wrapper": [ChangeSpeed(P.FadeOut(P.Triangle()), speedinfo={0: 1})],
        "matched in part": [P.TransformMatchingShapes(src, P.VGroup(P.Square().shift(P.DOWN), P.Star()))],
        "a tracker": [P.FadeOut(P.ValueTracker(1))],
        "an author's remover of a tracker": [Hide(P.ValueTracker(1))],
        "of no length": [TL.Wait(1), remove_class(P.Square())],
        "an empty layout container": [P.FadeIn(c := P.Square()), P.FadeOut(P.Flex(c, P.Flex()))],
    }


def test_what_the_guard_leaves_alone_builds_as_before(remove_class) -> None:
    """Silent by design: each builds, as before the guard (the removers among them draw
    nothing where Manim draws the subject going out: logged, for the lift)."""
    for name, timeline in _silent_shapes(remove_class).items():
        try:
            _scene(*timeline).to_wire()
        except Exception as e:  # noqa: BLE001
            raise AssertionError(f"{name}: {e!r}") from e


def test_what_draws_as_manims_does_is_not_refused() -> None:
    a = P.Square()  # shown earlier, by an introduction
    _scene(P.FadeIn(a), P.FadeOut(a)).to_wire()
    a = P.Square()  # on the scene before the timeline
    _scene(P.FadeOut(a), add=[a]).to_wire()
    _scene(P.TransformMatchingShapes(_pair(),  # every source part matched: the replacement draws them
                                     P.VGroup(P.Square().shift(P.DOWN), P.Circle().shift(P.UP)))).to_wire()


def _pair():
    return P.VGroup(P.Square(), P.Circle().shift(P.LEFT))


def test_a_member_of_an_owner_never_shown_meets_this_refusal_first() -> None:
    """`FadeOut(axes.x_axis)` with the axes never shown: this refusal, not the older "never
    on screen" one (whose scene.add of an owned member does not build); its Add builds."""
    axes = P.Axes()
    assert _refused(_scene(P.FadeOut(axes.x_axis))) == ("NumberLine", "FadeOut", 1)
    axes = P.Axes()
    _scene(Add(axes.x_axis), P.FadeOut(axes.x_axis)).to_wire()


def test_where_it_does_not_fire_the_older_refusal_keeps_its_nodes() -> None:
    """One cause, one refusal: an `Indicate` of a node no item introduces or removes is the
    older "never on screen" refusal's, and its remedy as worded (scene.add) builds; once a
    remover takes the node off, this refusal names the Indicate."""
    q = P.Dot()
    with pytest.raises(ValueError, match=r"Indicate acts on Dot, which is never on screen: add it with scene.add"):
        _scene(P.Indicate(q)).to_wire()
    q = P.Dot()
    _scene(P.Indicate(q), add=[q]).to_wire()
    q = P.Dot()
    assert _refused(_scene(P.Indicate(q), P.FadeOut(q))) == ("Dot", "Indicate", 1)
