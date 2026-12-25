"""Something in space that a shader of your own draws (C12 N6; package.fbs Density.shader): a gas, a fire, the air round a planet."""

from __future__ import annotations

import math

import numpy as np

from palladion.core import Density
from palladion.expr import Expr
from palladion.shader.effects import _Shader

from .air import InTheAir, _share

_DETAILS = (1, .5, .25)


class SpaceShader(_Shader):
    """The shader of a `ShaderVolume`: its fields, `volume.shader.animate.set(density=1)`."""

    def __init__(self, file, type_name: str, *, values=None, key: str | None = None, **fields):
        super().__init__(file, type_name, values, fields, key=key, space=True)


class ShaderVolume(InTheAir):
    """What a line of sight meets in space, by a shader of your own: `type_name`, an IAlongRay of the Slang file `file`, which
    is found from the script's directory. It says for a ray, from one distance to another, what light comes along it and how much
    of what lies behind comes through. Camera, solids in front and behind, glass, exposure, look, bloom and blur are the engine's.

        nebula = P.ShaderVolume("nebula.slang", "Nebula", size=(4, 4, 2), density=.3, glow="#ff9a5c")
        nebula.move_to((0, 3, 1))
        scene.play(nebula.shader.animate.set(density=1), FadeIn(nebula))

    `size` is the box that it lies in, round the origin of its own space, one number for a cube; without one it is everywhere,
    which costs the whole picture. It is moved, turned, scaled and faded as any object. `unlit=True` shows its colours as they
    are written, as a drawing's; else they are light, in cd/m2 as a lit scene's. `detail=.5` draws it at half the picture's size,
    at a third of the cost: right for whatever is smooth. The fields are given and animated as a `ShaderEffect`'s."""

    def __init__(self, file, type_name: str, *, size=None, unlit: bool = False, detail: float = 1, opacity=None, values=None, key: str | None = None, **fields):
        what = type(self).__name__
        box = None
        if size is not None:
            sides = (size,) * 3 if isinstance(size, (int, float)) and not isinstance(size, bool) else tuple(size)
            if len(sides) != 3 or any(isinstance(v, (Expr, bool)) or not isinstance(v, (int, float, np.integer, np.floating)) or not (math.isfinite(v) and v > 0) for v in sides):
                raise ValueError(f"{what}(size={size!r}): its three sides, or one for a cube, each a number of metres above 0; scale it to change them")
            box = tuple(-float(v) / 2 for v in sides), tuple(float(v) / 2 for v in sides)
        if detail not in _DETAILS:
            raise ValueError(f"{what}(detail={detail!r}): 1, .5 or .25 of the picture's size")
        shader = SpaceShader(file, type_name, values=values, **fields)
        node = Density(kind="shader", shader=shader.node, box=box, detail=detail, key=key, type_name=what)
        if opacity is not None:
            node.opacity = _share(opacity, what, "opacity")
        super().__init__(node, None, unlit=unlit)

    @property
    def shader(self) -> SpaceShader:
        """What it is drawn by, whose fields are set and animated: `volume.shader.animate.set(density=1)`."""
        return self.node.shader._from

    def _has_own_points(self) -> bool:
        return self.node.box is not None

    def _points(self) -> np.ndarray:
        if self.node.box is None:
            return np.zeros((0, 3))
        low, high = self.node.box
        return np.array([(x, y, z) for x in (low[0], high[0]) for y in (low[1], high[1]) for z in (low[2], high[2])])
