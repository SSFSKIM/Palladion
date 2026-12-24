"""Light and mist in the air of a 3D scene (C12): a halo round a lamp, a haze over everything, fog that lies low.

Light has a `strength` and adds to what is seen through it; mist has an `opacity` and covers what is seen through it, in its
own colour. Neither has a surface: solids, glass and signs stand in them, before them and behind them, and they may be moved,
sized, coloured and faded as solids are. They throw no shadow, and no mirror shows them yet."""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.core import Density
from palladion.core.nodes import DENSITY_KINDS  # noqa: F401  (what a Density may be)
from palladion.ir import schema_fb as fb
from palladion.mobject.frame import Hull, is_live
from palladion.mobject.values import as_point, fold, is_expr
from palladion.theme import constants as C
from palladion.theme.colors import WHITE

from . import shapes
from .coloring import SpaceHandle
from .solids import _refuse, _size

_LAMP = 0.08  # the radius of a halo's bright middle, of its own


def _strength(value, what: str):
    v = fold(value)
    if not is_expr(v) and not (isinstance(v, float) and math.isfinite(v) and v >= 0):
        _refuse(f"{what}(strength={value!r}): 0 for none, 1 as it is made, 2 for twice as bright, or what follows a value")
    return v


def _share(value, what: str, name: str):
    v = fold(value)
    if not is_expr(v) and not (isinstance(v, float) and 0 <= v <= 1):
        _refuse(f"{what}({name}={value!r}): from 0 to 1, or what follows a value")
    return v


class InTheAir(SpaceHandle):
    """Light or mist: what has a colour, a size and a place, and no surface."""

    def __init__(self, node: Density, color, *, unlit: bool = False):
        node.base_color = color
        if unlit:
            node.domain = fb.RadiometricDomain.DisplayReferred
        super().__init__(node)

    @property
    def strength(self):
        return self.node.base("strength")


class Halo(InTheAir):
    """Light in the air round `center`, as a lamp has in a room that is not quite clear: bright in the middle, less and less
    towards `radius`, and none there. `strength=2` is twice as bright; `lamp` is how much of the radius its bright middle takes.
    It lights nothing: put a Light there for that. In a scene that is lit its colour is a light's; `unlit=True` shows it as it
    is, as a drawing's."""

    _HULL = Hull(((0., 0., 1.),))

    def __init__(self, center=C.ORIGIN, radius=1, color=WHITE, *, strength=1, lamp=_LAMP, opacity=None, unlit: bool = False, key: str | None = None):
        what = type(self).__name__
        r = _size(radius, what, "radius")
        core = _share(lamp, what, "lamp")
        if is_expr(core) or not core:
            _refuse(f"{what}(lamp={lamp!r}): the share of its radius that its bright middle takes, a number above 0 and up to 1")
        node = Density(kind="halo", core=core, key=key, type_name=what)
        node.translation, node.scale = tuple(as_point(center, "center")), (r, r, r)
        node.strength = _strength(strength, what)
        if opacity is not None:
            node.opacity = opacity
        super().__init__(node, color, unlit=unlit)

    def _points(self) -> np.ndarray:
        return shapes.sphere(16).mesh[0].reshape(-1, 3)


class Haze(InTheAir):
    """Mist over the whole scene: what is `half_at` metres from the camera is half hidden, twice as far three quarters. With
    `height` it lies on the ground at `floor` and thins above it, to a third at that height. Unless it has a `color` it has the
    scene's background, so that things fade into the distance; it may follow a value, and `half_at` too."""

    def __init__(self, half_at=40, color=None, *, floor=None, height=None, opacity=None, unlit: bool | None = None, key: str | None = None):
        what = type(self).__name__
        half = _size(half_at, what, "half_at")
        if height is not None:
            height = fold(height)
            if is_expr(height) or not isinstance(height, float) or not math.isfinite(height) or height <= 0:
                _refuse(f"{what}(height={height!r}): how high over its floor it is a third as thick, a number of metres above 0")
        elif floor is not None:
            _refuse(f"{what}(floor={floor!r}) needs a height=, how fast it thins above that floor")
        node = Density(kind="haze", height=height, key=key, type_name=what)
        node.translation = (0., 0., 0. if floor is None else fold(floor))
        node.strength = math.log(2) / half if not is_live(half) else X.const(math.log(2)) / half
        if opacity is not None:
            node.opacity = _share(opacity, what, "opacity")
        self._of_background = color is None
        super().__init__(node, WHITE if color is None else color, unlit=color is None if unlit is None else unlit)

    def _has_own_points(self) -> bool:
        return False  # it is everywhere

    def _points(self) -> np.ndarray:
        return np.zeros((0, 3))
