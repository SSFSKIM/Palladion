"""Something in space that a shader of your own draws (C12 N6; package.fbs Density.shader): a gas, a fire, the air round a planet."""

from __future__ import annotations

import math

import numpy as np

from palladion.core import Density
from palladion.expr import Expr
from palladion.mobject import at_line
from palladion.mobject.effects import EffectsMixin
from palladion.mobject.style import StyleMixin
from palladion.shader.effects import _Shader

from .air import InTheAir, _share

_DETAILS = (1, .5, .25)


def _taken(cls, name: str) -> bool:
    """Whether an object of `cls` has a `name` of its own that a field can't have beside it. What it has as every drawn shape does,
    a colour, an edge, a stroke's width, says nothing of a thing that a shader draws, so a field of that name is what it means."""
    for c in cls.__mro__:
        if name in vars(c):
            return c not in (StyleMixin, EffectsMixin) or not isinstance(vars(c)[name], property) or name == "z_index"
    return name.startswith("_") or name in ("node", "fields")


class _SpaceShader(_Shader):
    """What a `ShaderVolume` is drawn by, which holds its fields."""

    def __init__(self, file, type_name: str, *, values=None, **fields):
        super().__init__(file, type_name, values, fields, key=None, space=True)


class ShaderVolume(InTheAir):
    """What a line of sight meets in space, by a shader of your own: `type_name`, an IAlongRay of the Slang file `file`, which
    is found from the script's directory. It says for a ray, from one distance to another, what light comes along it and how much
    of what lies behind comes through. Camera, solids in front and behind, glass, exposure, look, bloom and blur are the engine's.

    Its numerical fields follow the instant at which the ray is asked for. Textures stay at the frame's opening;
    `P.at_opening(value)` holds a number there too.

        nebula = P.ShaderVolume("nebula.slang", "Nebula", size=(4, 4, 2), density=.3, glow="#ff9a5c").move_to((0, 3, 1))
        scene.play(FadeIn(nebula))
        scene.play(nebula.animate.shift(P.RIGHT).set(density=1))

    `size` is the box that it lies in, round the origin of its own space, one number for a cube; without one it is everywhere,
    which costs the whole picture. It is moved, turned, scaled and faded as any object. `unlit=True` shows its colours as they
    are written, as a drawing's; else they are light, in cd/m2 as a lit scene's. `detail=.5` draws it at half the picture's size,
    at a third of the cost: right for whatever is smooth.

    The fields of the type's `Params` are given as a `ShaderEffect`'s, and those of numbers are numbers of the object: read as
    `nebula.density`, set and animated as its place is. What only drawn shapes have (`color`,
    `edge`, `stroke_width`) means the field of that name, as the type declares it. One whose name says something else of every object
    (`width`, `opacity`) is given in `values={"width": .1}`, read as `nebula.value("width")` and set by `nebula.animate.set(values={"width": .2})`. A copy has fields of its own."""

    def __init__(self, file, type_name: str, *, size=None, unlit: bool = False, detail: float = 1, opacity=None, values=None, key: str | None = None, **fields):
        what = type(self).__name__
        for name in fields:
            if _taken(type(self), name):
                raise ValueError(f"{what}: every object has a {name!r} of its own, so give that field in values={{{name!r}: ...}}, and read it as value({name!r})")
        box = None
        if size is not None:
            sides = (size,) * 3 if isinstance(size, (int, float)) and not isinstance(size, bool) else tuple(size)
            if len(sides) != 3 or any(isinstance(v, (Expr, bool)) or not isinstance(v, (int, float, np.integer, np.floating)) or not (math.isfinite(v) and v > 0) for v in sides):
                raise ValueError(f"{what}(size={size!r}): its three sides, or one for a cube, each a number of metres above 0; scale it to change them")
            box = tuple(-float(v) / 2 for v in sides), tuple(float(v) / 2 for v in sides)
        if detail not in _DETAILS:
            raise ValueError(f"{what}(detail={detail!r}): 1, .5 or .25 of the picture's size")
        shader = _SpaceShader(file, type_name, values={**(values or {}), **fields})
        node = Density(kind="shader", shader=shader.node, box=box, detail=detail, key=key, type_name=what)
        if opacity is not None:
            node.opacity = _share(opacity, what, "opacity")
        super().__init__(node, None, unlit=unlit)
        self.__dict__["_shader"] = shader

    def __repr__(self) -> str:
        shader = self.__dict__.get("_shader")
        return super().__repr__() if shader is None else f"{type(getattr(self, '_real', self)).__name__}({shader.node.source[0][0]!r}, {shader.node.type_of!r})"

    # Its fields, which its shader's node holds.
    def _own_field(self, name: str) -> bool:
        shader = self.__dict__.get("_shader")
        return shader is not None and name in shader.fields and not _taken(type(self.__dict__.get("_real", self)), name)

    def _taken_with(self) -> list:
        return [*super()._taken_with(), self._shader, *self._shader._taken_with()]

    def _copied(self) -> None:
        super()._copied()
        own = self._shader
        own.node._from, self.node.shader = own, own.node
        own.__dict__["_reads"] = {name: own.node.textures[name]._from for name in own._reads}  # the very same textures

    def value(self, name: str):
        """The field `name` as it is at each instant, an expression."""
        return self._shader.value(name)

    def __getattr__(self, name: str):
        if self._own_field(name):
            return self._shader.value(name)
        return super().__getattr__(name)

    def __setattr__(self, name: str, value) -> None:
        if not self._own_field(name):
            super().__setattr__(name, value)
        elif not at_line.plays(self, lambda: self.animate(run_time=0).set(**{name: value})):
            self._shader._set_field(name, value)

    def set(self, values=None, **fields):
        """Gives fields, and whatever else the object has, other values: `nebula.set(density=.5)`."""
        for name, value in (values or {}).items():
            self._shader._set_field(name, value)
        for name, value in fields.items():
            if not self._own_field(name) and not hasattr(type(self), name):
                self._shader._set_field(name, value)  # which refuses it by name
            setattr(self, name, value)
        return self

    def set_color(self, color, family: bool = True):
        if "color" not in self._shader.fields:
            raise AttributeError(f"{self!r} has no colour but what its shader gives it: {', '.join(self._shader.fields) or 'no field'}", name="color", obj=self)
        self._shader._set_field("color", color)
        return self

    def get_color(self):
        if "color" not in self._shader.fields:
            raise AttributeError(f"{self!r} has no colour but what its shader gives it: {', '.join(self._shader.fields) or 'no field'}", name="color", obj=self)
        return self._shader.value("color")

    def _has_own_points(self) -> bool:
        return self.node.box is not None

    def _points(self) -> np.ndarray:
        if self.node.box is None:
            return np.zeros((0, 3))
        low, high = self.node.box
        return np.array([(x, y, z) for x in (low[0], high[0]) for y in (low[1], high[1]) for z in (low[2], high[2])])
