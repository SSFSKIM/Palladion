"""A shadow that an object throws on what stands behind it, or on the ground (C2).

It is the object's own picture in one colour, blurred, on a path that holds nothing else. The engine carries the picture from
where the object is and what fades it (package.fbs SoftPicture), so whatever the object does the shadow does. What turns the
object into its shadow is an affine map of the scene, `M`: larger about the lamp, or flat along the ground. The picture's own
turn, size and shift, in the coordinates of a path that is itself turned, make any such map: the path's turn `U` gives
`U R S U^-1 = M`. `U` is the path's turn in the scene, so whatever a group of all of it does to the shadow's layer, the path
itself undoes. On a card in the world the card is the scene: each thing counts by its place on the card that it lies on, and how the
card stands does not (`on_its_card`).

How wide its edge is follows from how far each place of it has come and how large the lamp looks: the same for all of him before
a wall, and on the ground more with every bit that what throws it is higher over that (`_soften`; package.fbs BlurGrowth).
There it is wider along the light's way than across, and as flat as the ground is drawn: the lamp's disc through the place that
throws it, laid on the ground. That is an ellipse in what throws it too, and a blur lies along the axes of its picture: it is as
wide along each as the ellipse is there."""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.core import SoftPicture
from palladion.core.properties import LINEAR
from palladion.ground import Surface
from palladion.ir import schema_fb as fb

from . import effects
from .embed import on_its_card
from .frame import standing
from .handle import Mobject
from .layer import Layer
from .svg import SVGShape
from .tracker import ValueTracker
from .values import fold

#: How much wider the edge of a shadow is for each unit that it has come, a Gaussian's width: a lamp's by itself (`light.lamp.SPREADS`).
_SOFT = .04
#: How far before who throws it the lamp is taken to be, which no picture of a wall says.
_AWAY = 5.0
#: How deep a ground is drawn of which nobody said how it is seen: for each unit that it goes away from us, so much up the picture.
_SEEN = .3
#: A Gaussian's width for each unit of `blur=`, which says within how much the edge goes from light to dark, from a tenth of the
#: way to nine tenths. As a shadow of that number looked while it was two pictures.
_EDGE = .4
#: How high over the ground that is whose shadow is as wide at its edge as `blur=` says: a figure, about.
_HIGH = 4.0


def _point(what: str, v) -> tuple:
    if isinstance(v, Mobject):
        v = v.live.get_center()
    try:
        if isinstance(v, str):
            raise TypeError
        x, y = (fold(c) for c in tuple(v)[:2])
    except (TypeError, ValueError):
        raise TypeError(f"{what} is an object or a point, not {v!r}") from None
    return x, y


def _lies(ground) -> tuple:
    """Where a ground is: at which height of the picture; how much longer than drawn is what stands on it; how much of its depth is
    drawn; and how high over it the eye is, None for one infinitely far."""
    if not isinstance(ground, Surface):
        return _point("the ground", ground)[1] if isinstance(ground, Mobject) else effects._number("the ground", ground, None), 1.0, _SEEN, None
    (_, up, front), r, eye = map(float, (plane := ground.plane).n), plane.r, ground.ground.eye
    if not ground.is_level or up < 1e-6:
        raise ValueError("a shadow lies on a ground whose depth is seen, or on what is level over it, `ground.level(1.1)`. On a wall behind him it is "
                         "`P.CastShadow(man, lamp)`")
    g = -r / up
    return (g, 1.0, eye.k * (eye.y - g), eye.y - g) if eye.k else (g, 1 / up, front, None)


class CastShadow(Layer):
    """The shadow `mobject` throws, for you to add between it and what the shadow falls on.

    `P.CastShadow(man, lamp)` falls on a wall behind him: his outline, `size` times as large, seen from `lamp`, an object or a
    point. `P.CastShadow(girl, ground=-2.5)` lies on the ground from that height on: `lean` to the right for each unit she is
    high, and `length` units up the picture for each, or down where that is negative.

    Its edge is as sharp as she is where she touches the ground, and the softer the farther it has come. `soft` is how large the
    lamp looks, `P.Lamp`'s word: how much wider the edge gets for each unit of the way. .04 is a lamp in a room, .005 the sun, .1
    a large lamp near by; a `P.Lamp` named as the lamp has its own. On a wall all of him has come as far, and farther the larger `size` is. `blur=.2` says instead within
    how much it goes from light to dark, on the wall, or on the ground for what is four units over that. `ground=P.Ground(-2.5, horizon=1)` is one whose depth
    is seen: the edge gets narrower toward the horizon too.

    Both follow the object, the lamp and the ground at every instant, and where those are is where it lies: a shift or a
    turn said of the shadow itself does nothing, but `offset=` pushes it. `size`, `lean`, `length`, `soft` and `blur` are trackers:
    `shadow.size.animate.set_value(1.6)`. `clip=` holds it to a shape, as a layer's does."""

    def __init__(self, mobject, lamp=None, *, ground=None, size=1.36, lean=.6, length=.35, soft=None, blur=None, offset=(0, 0),
                 color="#000000", opacity=.5, clip=None, blend: str = "normal", z_index: float = 0, key: str | None = None):
        if not isinstance(mobject, Mobject):
            raise TypeError(f"a shadow is of an object, not {mobject!r}")
        if (lamp is None) == (ground is None):
            raise ValueError("a cast shadow falls away from a lamp, `P.CastShadow(man, lamp)`, or along the ground, "
                             "`P.CastShadow(man, ground=y)`: say one of the two")
        effects._refuse(mobject, "shadow")
        node = effects._node(SoftPicture(mobject.node, tinted=True), fb.BlendMode.Normal)
        node.add(node.fill_paint.node)
        part = SVGShape(node, np.zeros((0, 3)), ())
        super().__init__(part, opacity=opacity, clip=clip, blend=blend, z_index=z_index, key=key)
        part.set_fill(effects._one_color("a shadow", color))
        effects._SHADOWS.add(self)
        x0, y0 = (fold(v) for v in tuple(offset)[:2])
        # The two add up, and what nobody said is none.
        if soft is None:
            soft = 0.0 if blur is not None else getattr(lamp, "spreads", _SOFT)  # a `P.Lamp`'s own
        self.soft = ValueTracker(effects._number("how soft a shadow gets", soft))
        self.blur = ValueTracker(effects._number("a shadow's blur", 0.0 if blur is None else blur))
        if lamp is not None:
            x, y = _point("a lamp", lamp)
            self.size = ValueTracker(effects._number("a shadow's size", size))
            k = self.size.value
            self._wide, self._over = (_EDGE * self.blur.value + self.soft.value * _AWAY * abs(k - 1)) / X.maximum(abs(k), .1), None
            self._disc = 1.0, 0.0, 1.0
            self._lay(node, 0.0, 0.0, (k, k), (k, 0.0, 0.0, k), (x * (1 - k) + x0, y * (1 - k) + y0))
            return
        g, up, seen, eye = _lies(ground)
        self.lean = ValueTracker(effects._number("a shadow's lean", lean, None))
        self.length = ValueTracker(effects._number("a shadow's length", length, None))
        a, h = self.lean.value, self.length.value
        self._wide = _EDGE * self.blur.value + self.soft.value * _HIGH * X.sqrt(up * up + a * a + h * h / (seen * seen))
        self._over = g, None if eye is None else h / eye
        # The disc on the ground as drawn is 1 along x and `seen` across, and longer by the light's way, (a, h) / up; `M` back, it is
        # ((1, 0), (0, 1 / up^2)) + many (-a, 1) (-a, 1)^T. The inverse of that is `_disc`: xx, xy, yy.
        many, rise = X.minimum(seen * seen / X.maximum(h * h, 1e-9), 100.0), up * up
        by = many / (1 + many * (a * a + rise))
        self._disc = 1 - by * a * a, by * a * rise, rise - by * rise * rise
        # M = [[1, a], [0, h]] = R(q) diag(s, t) R(p).
        q0, r0 = X.sqrt((1 + h) * (1 + h) + a * a) / 2, X.sqrt((1 - h) * (1 - h) + a * a) / 2
        one, two = X.arctan2(a, 1 - h), X.arctan2(-a, 1 + h)
        p = (two - one) / 2
        self._lay(node, -p, two, (q0 + r0, q0 - r0), (1.0, 0.0, a, h), (x0 - a * g, g * (1 - h) + y0))

    @property
    def source(self):
        """The node whose picture it is."""
        return self[0].node.fill_paint.node.source

    def _copied(self) -> None:
        super()._copied()
        effects._SHADOWS.add(self)

    def _soften(self, paint) -> None:
        """Writes how wide the blur of a picture of it is, by where in the scene its source is: `_wide` times the `_disc` before `M`
        makes it a shadow, on a wall everywhere, on the ground `_HIGH` over it, and there in proportion to the height."""
        paint.__dict__["by_the_scene"] = True  # (`effects._upright`)
        w = [paint.source.read_world(k) for k in (0, 1, 2, 4, 5, 6, 13)]
        xx, xy, yy = self._disc
        paint.blur_sigma = tuple(self._wide / X.maximum(X.sqrt(xx * x * x + 2 * xy * x * y + yy * y * y + z * z), effects._LEAST)
                                 for x, y, z in (w[:3], w[3:6]))
        if self._over is None:
            return
        g, nears = self._over
        here, rises = w[6] - g, (w[1], w[4])
        by = 1.0
        if nears is not None:  # the ground is seen the smaller the farther away it is
            by = X.maximum(1 + nears * here, 1e-2)
            paint.blur_horizon = tuple(nears * v / by for v in rises)
        paint.blur_growth = tuple(v / (_HIGH * by) for v in (here, *rises))

    def _settle(self, *of) -> None:
        """As the package is written: there is a picture of each of the nodes `of`, the object's own and then what is drawn where the
        object is not, and each is as soft as where that lies says. Only now is it known what lies on a card."""
        from palladion.timeline.view import replace_reads

        for part in list(self):
            first = part.node
            old, nodes = first.fill_paint.node, [first]
            for other in of[1:]:
                new = SoftPicture(other, tinted=True)
                node = effects._node(new, fb.BlendMode.Normal)
                node.add(new)
                node.site, node.fill_opacity = first.site, first.base("fill_opacity")
                for prop in LINEAR:
                    setattr(node, prop, first.base(prop))
                node.fill_color = tuple(first.read("fill_color", k) for k in range(3))
                new.angle, new.scale, new.translation = old.base("angle"), old.base("scale"), old.base("translation")
                self._soften(new)
                self.node.add(node)
                nodes.append(node)
            self._soften(old)
            for n in nodes:
                replace_reads(n, on_its_card)

    def _lay(self, node, turn, own, size, m, t) -> None:
        """Writes the map `m` (in columns) and `t` of the scene into the node: as its two turns and the sizes between them."""
        a, b, c, d, dx, dy = (self.node.read_world(k) for k in (0, 1, 4, 5, 12, 13))
        cos, sin, det = X.cos(turn), X.sin(turn), a * d - b * c
        det = X.where(abs(det) < 1e-12, 1.0, det)
        x, y = m[0] * dx + m[2] * dy + t[0] - dx, m[1] * dx + m[3] * dy + t[1] - dy
        node.rotation, node.angle, node.skew, node.scale = standing(np.array([
            [(d * cos - c * sin) / det, (-d * sin - c * cos) / det, 0.0], [(a * sin - b * cos) / det, (a * cos + b * sin) / det, 0.0],
            [0.0, 0.0, 1.0]], dtype=object))
        paint = node.fill_paint.node
        paint.angle, paint.scale, paint.translation = own, (*size, 1.0), (cos * x + sin * y, cos * y - sin * x, 0.0)
        paint.blur_sigma = self._wide, self._wide  # until `_settle`
