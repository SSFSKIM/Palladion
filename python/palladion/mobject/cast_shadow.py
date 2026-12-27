"""A shadow that an object throws on what stands behind it, or on the ground (C2).

It is the object's own picture in one colour, blurred, on two paths that hold nothing else: a wide one, and
a crisp one over it. The engine carries the picture from where the object is and what fades it (package.fbs SoftPicture), so
whatever the object does the shadow does. What turns the object into its shadow is an affine map of the scene, `M`: larger
about the lamp, or flat along the ground. The picture's own turn, size and shift, in the coordinates of a path that is
itself turned, make any such map: the path's turn `U` gives `U R S U^-1 = M`. `U` is the path's turn in the scene, so
whatever a group of all of it does to the shadow's layer, the path itself undoes. On a card in the world the card is the
scene: each thing counts by its place on the card that it lies on, and how the card stands does not (`_on_its_card`)."""

from __future__ import annotations

from dataclasses import replace

import numpy as np

from palladion import expr as X
from palladion.core import SoftPicture
from palladion.core.properties import LINEAR
from palladion.ir import schema_fb as fb

from . import effects
from .embed import _card_above
from .frame import standing
from .handle import Mobject
from .layer import Layer
from .svg import SVGShape
from .tracker import ValueTracker
from .values import fold

# The wide picture and the crisp one over it: how dark each is, and how wide its blur is as a share of the wide one's (after
# the owner's shot of the scholar at his shelves). Under the crisp one the shadow is as dark as it gets.
_TWO = ((.45, 1.0), (1.0, .3))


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


def _on_its_card(e):
    """A read of where a node lies in the scene, as one of where it lies on its card in the world, as the engine places what is
    on two sheets for one another (package.fbs SoftPicture); None for any other expression."""
    if e.op != fb.ExprOp.Read or e.owner.channel not in ("world", "anchor_box", "points_box") or e.owner.frame is not None:
        return None
    card = _card_above(e.owner.node)
    return None if card is None else X.read(replace(e.owner, frame=card))


class CastShadow(Layer):
    """The shadow `mobject` throws, for you to add between it and what the shadow falls on.

    `P.CastShadow(man, lamp)` falls on a wall behind him: his outline, `size` times as large, seen from `lamp`, an object or a
    point. `P.CastShadow(girl, ground=-2.5)` lies on the ground from that height on: `lean` to the right for each unit she is
    high, and `length` units up the picture for each, or down where that is negative.

    Both follow the object, the lamp and the ground at every instant, and where those are is where it lies: a shift or a
    turn said of the shadow itself does nothing, but `offset=` pushes it. `size`, `lean`, `length` and `blur` are trackers:
    `shadow.size.animate.set_value(1.6)`. `clip=` holds it to a shape, as a layer's does."""

    def __init__(self, mobject, lamp=None, *, ground=None, size=1.36, lean=.6, length=.35, blur=.16, offset=(0, 0),
                 color="#000000", opacity=.5, clip=None, blend: str = "normal", z_index: float = 0, key: str | None = None):
        if not isinstance(mobject, Mobject):
            raise TypeError(f"a shadow is of an object, not {mobject!r}")
        if (lamp is None) == (ground is None):
            raise ValueError("a cast shadow falls away from a lamp, `P.CastShadow(man, lamp)`, or along the ground, "
                             "`P.CastShadow(man, ground=y)`: say one of the two")
        effects._refuse(mobject, "shadow")
        source = mobject.node
        nodes = [effects._node(SoftPicture(source, tinted=True), fb.BlendMode.Normal) for _ in _TWO]
        parts = []
        for node, (share, _) in zip(nodes, _TWO, strict=True):
            node.add(node.fill_paint.node)
            node.fill_opacity = share
            parts.append(SVGShape(node, np.zeros((0, 3)), ()))
        super().__init__(*parts, opacity=opacity, clip=clip, blend=blend, z_index=z_index, key=key)
        color = effects._one_color("a shadow", color)
        for p in parts:
            p.set_fill(color)
        effects.throws(mobject, self)
        x0, y0 = (fold(v) for v in tuple(offset)[:2])
        self.blur = ValueTracker(effects._number("a shadow's blur", blur))
        if lamp is not None:
            x, y = _point("a lamp", lamp)
            self.size = ValueTracker(effects._number("a shadow's size", size))
            k = self.size.value
            self._lay(nodes, 0.0, 0.0, (k, k), (k, 0.0, 0.0, k), (x * (1 - k) + x0, y * (1 - k) + y0), (abs(k), abs(k)))
            return
        g = _point("the ground", ground)[1] if isinstance(ground, Mobject) else effects._number("the ground", ground, None)
        self.lean = ValueTracker(effects._number("a shadow's lean", lean, None))
        self.length = ValueTracker(effects._number("a shadow's length", length, None))
        a, h = self.lean.value, self.length.value
        # M = [[1, a], [0, h]] = R(q) diag(s, t) R(p).
        q0, r0 = X.sqrt((1 + h) * (1 + h) + a * a) / 2, X.sqrt((1 - h) * (1 - h) + a * a) / 2
        one, two = X.arctan2(a, 1 - h), X.arctan2(-a, 1 + h)
        p = (two - one) / 2
        self._lay(nodes, -p, two, (q0 + r0, q0 - r0), (1.0, 0.0, a, h), (x0 - a * g, g * (1 - h) + y0),
                  (1.0, X.sqrt(a * a + h * h)))

    def _settle(self, *of) -> None:
        """As the package is written: the pictures are of all of the nodes `of`, the object's own and then what is drawn where
        the object is not, and each blur is in the measure of what it blurs. Only now is it known what lies on a card."""
        from palladion.timeline.view import replace_reads

        for part in list(self):
            first = part.node
            replace_reads(first, _on_its_card)
            old = first.fill_paint.node
            blur = old.base("blur_sigma")
            for other in of[1:]:
                new = SoftPicture(other, tinted=True)
                node = effects._node(new, fb.BlendMode.Normal)
                node.add(new)
                node.site, node.fill_opacity = first.site, first.base("fill_opacity")
                for prop in LINEAR:
                    setattr(node, prop, first.base(prop))
                node.fill_color = tuple(first.read("fill_color", k) for k in range(3))
                new.angle, new.scale, new.translation = old.base("angle"), old.base("scale"), old.base("translation")
                new.blur_sigma = tuple(b / effects.measure(other, k) for k, b in enumerate(blur))
                self.node.add(node)
            old.blur_sigma = tuple(b / effects.measure(of[0], k) for k, b in enumerate(blur))

    def _lay(self, nodes, turn, own, size, m, t, grown) -> None:
        """Writes the map `m` (in columns) and `t` of the scene into the nodes: as its two turns and the sizes between them."""
        a, b, c, d, dx, dy = (self.node.read_world(k) for k in (0, 1, 4, 5, 12, 13))
        cos, sin, det = X.cos(turn), X.sin(turn), a * d - b * c
        det = X.where(abs(det) < 1e-12, 1.0, det)
        x, y = m[0] * dx + m[2] * dy + t[0] - dx, m[1] * dx + m[3] * dy + t[1] - dy
        stands = standing(np.array([[(d * cos - c * sin) / det, (-d * sin - c * cos) / det, 0.0],
                                    [(a * sin - b * cos) / det, (a * cos + b * sin) / det, 0.0], [0.0, 0.0, 1.0]], dtype=object))
        wide = [self.blur.value / X.maximum(grown[k], .1) for k in (0, 1)]  # for an object of its own size (`_settle`)
        for node, (_, share) in zip(nodes, _TWO, strict=True):
            paint = node.fill_paint.node
            node.rotation, node.angle, node.skew, node.scale = stands
            paint.angle, paint.scale, paint.translation = own, (*size, 1.0), (cos * x + sin * y, cos * y - sin * x, 0.0)
            paint.blur_sigma = tuple(share * w for w in wide)
