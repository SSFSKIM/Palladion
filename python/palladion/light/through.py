"""What stands before a lamp of drawings, a window's panes or leaves, and gives its light a shape (C2,
docs/doperpowers/specs/2026-12-26-c2-light-through.md): `P.Lamp(through=)`, `P.Lamp(behind=)`.

It is an object as any other, which the lamp owns and nobody sees: a picture of it takes the lamp's light from all that the lamp
lights, by where the way from there to the lamp goes through it."""

from __future__ import annotations

import warnings

import numpy as np

from palladion.core import FormCaster, Group, Path, SoftPicture
from palladion.core.scene import SceneInvalid
from palladion.expr import Expr, call_site
from palladion.ground import Surface
from palladion.ir import schema_fb as fb
from palladion.mobject.effects import _number
from palladion.mobject.handle import Mobject
from palladion.mobject.layer import Layer
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import is_expr
from palladion.paint import node as _paint
from palladion.rig.points import Place

from . import form as F

#: How wide the edge of its light is, in how thick its shapes are.
SOFT = .12


def screens(through, behind, away, soft) -> tuple[tuple[_Screen, ...], ValueTracker | None]:
    """What a lamp shines through and past, and how soft the edge of its light is, or of the shadows of one that has neither."""
    out = tuple(_Screen(what, word, away) for word, what in (("through", through), ("behind", behind)) if what is not None)
    if not out and away is not None:
        raise ValueError("away= is said of what a lamp shines `through=` or `behind=`")
    if through is not None:
        _asked(through)
    return out, ValueTracker(SOFT if soft is None else _number("how soft its edge is", soft)) if out or soft is not None else None


def _asked(through) -> None:
    """Says at the author's line what they may have meant and don't get: light through outlines without a fill."""
    from . import _empty, _shapes

    shapes = _shapes(through)
    if shapes and all(_empty(m.node) for m in shapes):
        warnings.warn_explicit("through=: nothing here has a fill, so light comes through its lines alone: `P.Square(fill_opacity=1)` is a pane", UserWarning, *call_site())


def _plain(screen: _Screen) -> bool:
    """Whether a lamp that shines through it keeps its own colour: all that is drawn is one grey throughout, as white panes are, and black ones."""
    from . import _colour_of, _empty

    greys = set()
    for m in screen.get_family():
        if (node := m.node) is None or not hasattr(node, "fill_paint"):
            if node is not None and not isinstance(node, Group):
                return False  # an image, a film: what has colours of its own
            continue
        for part, shows in (("fill", not _empty(node)), ("stroke", _drawn(node, "stroke_width") and _drawn(node, "stroke_opacity"))):
            if not shows:
                continue
            base = node.base(f"{part}_color")
            c = _colour_of(base)
            if getattr(node, f"{part}_paint") is not None or node.clips(f"{part}_color") or c is None or is_expr(base) or any(is_expr(v) for v in tuple(base)) or max(c) - min(c) > .02:
                return False
            greys.add(round(c[0], 2))
    return len(greys) < 2


def _drawn(node, prop: str) -> bool:
    v = node.base(prop)
    return is_expr(v) or float(v) != 0 or bool(node.clips(prop))


class _Screen(Layer):
    """What stands before a lamp: drawn for its picture alone, which takes that lamp from all that it lights."""

    def __init__(self, what, word: str, away):
        if not isinstance(what, Mobject):
            raise TypeError(f"a lamp shines {word} something drawn, not {what!r}")
        if what.node is not None and what.node.parent is not None or isinstance(what, Place):
            raise ValueError(f"{word}={what!r}: it belongs to the lamp and is not seen, and this is on the scene or in a group already: "
                             f"give the lamp a copy, `{word}=shape.copy()`")
        super().__init__(what)
        self.node.group_part, self.node.type_name = fb.Part.Source, "Screen"
        self.word = word
        if isinstance(away, Surface):
            away.ground.space()  # which one in the world refuses
        elif away is not None:
            away = _number("how far away it stands, if not in a `ground.wall(...)`,", away)
        self.away = away
        if is_expr(self.away):
            raise NotImplementedError("how far away it stands doesn't change: the lamp moves, or what is given does")


class Stood:
    """A screen where it stands before a lamp: put where it throws on the page, as the film begins, just what is drawn."""

    def __init__(self, root, lamp, screen: _Screen):
        from palladion.rig.reads import as_it_begins

        points = screen.get_all_points()[:, :2]
        points = np.array([[as_it_begins(v) if isinstance(v, Expr) else float(v) for v in p] for p in points])
        x, y, z = (as_it_begins(v) if isinstance(v, Expr) else float(v) for v in lamp._lamp.base("translation"))
        a, b, c, d, e, f = _paint._scene_from_local(lamp.node)  # as the engine has a lamp stand in what holds it
        x, y, z = a * x + c * y, b * x + d * y, z * abs(a * d - b * c) ** .5
        if not lamp.far:
            x, y = x + e, y + f
        if z <= 0:
            raise SceneInvalid("what a lamp shines through stands between it and the picture, and as the film begins this one isn't before the picture; in a room seen towards a horizon, `form=P.Ground(...)`, light may come from behind", lamp.node.site)
        if lamp.far:
            self.away = screen.away if screen.away is not None else float(np.ptp(points, 0).max()) if len(points) else 1.0
            self.at, self.size = (x / z * self.away, y / z * self.away), 1.0
        else:
            self.away = z / 2 if screen.away is None else screen.away
            if self.away >= z:
                raise SceneInvalid(f"what a lamp shines through stands between it and the picture: away={self.away:g} is not less than the lamp's front={z:g}", lamp.node.site)
            self.size = 1 - self.away / z
            self.at = x * (1 - self.size), y * (1 - self.size)
        self.root, self.lamp, self.screen, self.made = root, lamp, screen, {}
        self.plain = screen.word == "behind" or _plain(screen)  # else each colour of it lets that of the light by
        self.soft = lamp.soft.value * _thick(points, screen) / 2  # a Gaussian's width

    def takes(self, high: float) -> FormCaster:
        """What takes the light from something `high` over the page: the farther that is from the screen, the softer the light's edge is on it."""
        far = round(max(1 - high / self.away, .1), 2) if self.away > 0 else 1.0
        if far not in self.made:
            self.root.add(picture := SoftPicture(self.screen.node, tinted=self.plain, mix="srgb" if self.plain else "linear"))
            picture.translation, picture.scale = (*self.at, 0.0), (self.size, self.size, 1.0)
            picture.blur_sigma = (self.soft * far,) * 2
            self.made[far] = FormCaster(self.screen.node, picture=picture, height=self.away, lamp=self.lamp._lamp, inverse=self.screen.word == "through")
        return self.made[far]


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
