"""What stands before a lamp of drawings, a window's panes or leaves, and gives its light a shape (C2,
docs/doperpowers/specs/2026-12-26-c2-light-through.md): `P.Lamp(through=)`, `P.Lamp(behind=)`.

It is an object as any other, which the lamp owns and nobody sees: a picture of it takes the lamp's light from all that the lamp
lights, by where the way from there to the lamp goes through it."""

from __future__ import annotations

import warnings

import numpy as np

from palladion.core import FormCaster, Path, SoftPicture
from palladion.core.scene import SceneInvalid
from palladion.expr import Expr, call_site
from palladion.ir import schema_fb as fb
from palladion.mobject.effects import _number
from palladion.mobject.handle import Mobject
from palladion.mobject.layer import Layer
from palladion.mobject.values import is_expr
from palladion.paint import node as _paint
from palladion.rig.points import Place

from . import form as F

#: How wide the edge of its light is, in how thick its shapes are.
SOFT = .12


def screens(through, behind, away, soft, high) -> tuple[_Screen, ...]:
    """What a lamp shines through and past, `high` the third number of the direction of one far away."""
    out = tuple(_Screen(what, word, away, soft) for word, what in (("through", through), ("behind", behind)) if what is not None)
    if not out and (away is not None or soft is not None):
        raise ValueError("away= and soft= are said of what a lamp shines `through=` or `behind=`")
    if out and high is not None and not is_expr(high) and high <= 0:
        raise ValueError("what a lamp shines through stands before the picture: say a direction from there, its third number above 0")
    if through is not None:
        _asked(through)
    return out


def _asked(through) -> None:
    """Says at the author's line what they may have meant and don't get: light by the panes' colours, and through outlines without a fill."""
    from . import _colour_of, _empty, _shapes

    shapes = _shapes(through)
    if shapes and all(_empty(m.node) for m in shapes):
        warnings.warn_explicit("through=: nothing here has a fill, so light comes through its lines alone: `P.Square(fill_opacity=1)` is a pane", UserWarning, *call_site())
    colours = {tuple(round(v, 2) for v in c) for m in shapes if not _empty(m.node) and (c := _colour_of(m.node.base("fill_color")))}
    if len(colours) > 1:
        warnings.warn_explicit("through=: how much this covers counts, and not yet its colours: the light keeps the lamp's own", UserWarning, *call_site())


class _Screen(Layer):
    """What stands before a lamp: drawn for its picture alone, which takes that lamp from all that it lights."""

    def __init__(self, what, word: str, away, soft):
        if not isinstance(what, Mobject):
            raise TypeError(f"a lamp shines {word} something drawn, not {what!r}")
        if what.node is not None and what.node.parent is not None or isinstance(what, Place):
            raise ValueError(f"{word}={what!r}: it belongs to the lamp and is not seen, and this is on the scene or in a group already: "
                             f"give the lamp a copy, `{word}=shape.copy()`")
        super().__init__(what)
        self.node.group_part, self.node.type_name = fb.Part.Source, "Screen"
        self.word = word
        self.away = None if away is None else _number("how far away it stands", away)
        if is_expr(self.away):
            raise NotImplementedError("how far away it stands doesn't change: the lamp moves, or what is given does")
        self.soft = SOFT if soft is None else _number("how soft its edge is", soft)


def stood(root, lamp, screen: _Screen) -> FormCaster:
    """What takes the light of a lamp for a screen of it, whose picture is put where it throws on the page, as the film begins, just what is drawn."""
    from palladion.rig.reads import as_it_begins

    points = screen.get_all_points()[:, :2]
    points = np.array([[as_it_begins(v) if isinstance(v, Expr) else float(v) for v in p] for p in points])
    wide = np.ptp(points, 0) if len(points) else np.ones(2)
    x, y, z = (as_it_begins(v) if isinstance(v, Expr) else float(v) for v in lamp._lamp.base("translation"))
    if not lamp.far:
        a, b, c, d, e, f = _paint._scene_from_local(lamp.node)
        x, y = a * x + c * y + e, b * x + d * y + f
    if z <= 0:
        raise SceneInvalid("what a lamp shines through stands between it and the picture, and as the film begins this one isn't before the picture", lamp.node.site)
    root.add(picture := SoftPicture(screen.node, tinted=True))
    if lamp.far:
        away = float(max(wide)) if screen.away is None else screen.away
        picture.translation = (x / z * away, y / z * away, 0.0)
    else:
        away = z / 2 if screen.away is None else screen.away
        if away >= z:
            raise SceneInvalid(f"what a lamp shines through stands between it and the picture: away={away:g} is not less than the lamp's front={z:g}", lamp.node.site)
        small = 1 - away / z
        picture.translation, picture.scale = (x * (1 - small), y * (1 - small), 0.0), (small, small, 1.0)
    soft = screen.soft * _thick(points, screen)
    picture.blur_sigma = (soft / 2, soft / 2)
    return FormCaster(screen.node, picture=picture, height=away, lamp=lamp._lamp, inverse=screen.word == "through")


def _thick(points: np.ndarray, screen: _Screen) -> float:
    """How thick the shapes of a screen are, the most of them: twice their area by how long they are round."""
    sizes = []
    for m in screen.get_family():
        node = m.node
        if isinstance(node, Path) and not isinstance(node.points, tuple):
            for p in F.flattened(node.verbs, node.points):
                q = np.vstack([p, p[:1]]) @ np.reshape(_paint._scene_from_local(node, placed=False)[:4], (2, 2))
                x, y = q[:, 0], q[:, 1]
                round_ = np.hypot(*np.diff(q, axis=0).T).sum()
                sizes.append((abs(float(x[:-1] @ y[1:] - x[1:] @ y[:-1])) / 2, 4 * abs(float(x[:-1] @ y[1:] - x[1:] @ y[:-1])) / 2 / max(round_, 1e-9)))
    if not sizes:
        return float(min(np.ptp(points, 0))) / 4 if len(points) else 0.0
    area, thick = np.array(sizes).T
    order = np.argsort(thick)
    return float(thick[order][np.searchsorted(np.cumsum(area[order]), area.sum() / 2)])
