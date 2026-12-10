"""The authoring grid's cells on the SDK's side (C3 composite, V10): each animation class of
`CLASSES` applied to each kind of subject of `recipe.KINDS`, as the minimal scene an author
writes. The cells themselves are `recipe.py`'s, which the pinned release's side plays too.

`scene_for(name, kind)` builds the scene: what `recipe.added` says is added first, and the play
is `Sequential(animation, Wait(0.5))` at 30 fps. `control_for(name, kind)` is the same scene
with the animation left out: the same subjects added (an introduced one too) and held; with
`subject=False`, without the subject's roots."""
from __future__ import annotations

import sys
from pathlib import Path

from palladion import *  # noqa: F401,F403
import palladion

sys.path[:0] = [str(Path(__file__).resolve().parent)]
import recipe  # noqa: E402
from recipe import BOTH_SHOWN, INTRODUCES, KINDS, PRESENCE_ONLY, TWO_SUBJECTS, WRAPPERS  # noqa: E402,F401


def _classes() -> tuple[str, ...]:
    """Every animation class of Manim CE 0.20.1 that is one animation of a subject: the coverage
    table's animations, which it generates from the pinned release's public names, less the
    wrappers."""
    from palladion.compat.table import ROWS

    return tuple(sorted({r.name for r in ROWS if r.section == "animations" and r.receiver == "top"} - WRAPPERS))


CLASSES = _classes()


def _camera() -> list:
    """What shows 3D content: a camera node above the plane z = 0, looking down its local -Z."""
    from palladion.core import Camera

    camera = Camera()
    camera.translation = (0.0, 0.0, 5.0)
    return [Mobject(camera)]


def _surface():
    return ParametricSurface(lambda u, v: (u, v, 0.0), u_range=(-1, 1), v_range=(-1, 1), resolution=(4, 4)), _camera()


def namespace() -> dict:
    """`palladion`'s names and the recipe's adapters."""
    ns = {k: getattr(palladion, k) for k in dir(palladion) if not k.startswith("_")}
    ns.update(_flex=lambda a, b: Flex(a, b, gap=0.5), _grid=lambda a, b: Grid(a, b, columns=2, column_gap=0.5),
              _world=lambda a, b: (InWorld(a, b), _camera()), _surface=_surface)
    return ns


class NotExported(AttributeError):
    """The class is not among `palladion`'s names (told apart from an AttributeError the class
    itself raises on its subject)."""


def _animation(ns, name, s, s2):
    if name not in ns:
        raise NotExported(f"module 'palladion' has no attribute '{name}'")
    return recipe.animation(ns, name, s, s2)


def scene_for(name: str, kind: str) -> Scene:
    ns = namespace()
    s, roots, shown, s2, roots2 = recipe.subjects_of(ns, name, kind)
    a = _animation(ns, name, s, s2)
    scene = Scene(fps=30)
    first = recipe.added(name, roots, shown, roots2)
    if first:
        scene.add(*first)
    scene.timeline = Sequential(a, Wait(0.5))
    return scene


def control_for(name: str, kind: str, subject: bool = True) -> Scene:
    ns = namespace()
    _, roots, shown, _, roots2 = recipe.subjects_of(ns, name, kind)
    scene = Scene(fps=30)
    first = recipe.added(name, roots, shown, roots2, animated=False, subject=subject)
    if first:
        scene.add(*first)
    scene.timeline = Sequential(Wait(1), Wait(0.5))
    return scene


def selection_still(kind: str) -> Scene:
    """A still scene showing a selection alone (a part of an equation, a letter of a text): its
    whole added, with every glyph outside the selection hidden, so the layout is the whole's."""
    ns = namespace()
    s, roots, shown = recipe.subjects(ns, kind)
    chosen = {id(m) for m in s.family_members_with_points()}
    for root in roots:
        for glyph in root.declare_glyphs():
            if id(glyph) not in chosen:
                glyph.visible = False
    scene = Scene(fps=30)
    scene.add(*shown, *roots)
    scene.timeline = Sequential(Wait(1), Wait(0.5))
    return scene
