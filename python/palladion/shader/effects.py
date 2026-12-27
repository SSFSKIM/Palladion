"""`ShaderEffect`, `ShaderMaterial`, `ShaderMatter`, `ShaderPaint` and `ShaderTexture` (C12 N6): objects without a place, as a `ValueTracker` is, whose values are the fields
of a Slang type's `Params`. A field that holds numbers is a tracker over a node of its own (`core/shaders.py`), one for each
row of a matrix, so whatever moves a tracker moves it. Pictures, textures and samplers hold for the whole film."""

from __future__ import annotations

import functools
import inspect
import os
import re
import sys
from pathlib import Path

import numpy as np

from palladion.core import Inside, Light, Shader, ShaderValue
from palladion.core.fields import PAST, Axis, FieldColumn, SampledField
from palladion.core.shaders import REACH_UNITS, WRAPS, Sampler
from palladion.expr import Expr, _internal, call_site, time, where
from palladion.field import Field, for_shader
from palladion.ir import schema_fb as fb
from palladion.mobject import at_line
from palladion.mobject.handle import Mobject, is_view
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold
from palladion.paint.gradients import Paint
from palladion.paint.videos import VideoPaint
from palladion.theme.colors import Color, LiveColor, color

from . import formula, source


class ShaderSampler:
    """How a shader reads a texture: `smooth`, or the nearest texel; past its edge "edge" (the edge's own colour), "repeat"
    or "mirror", a pair of them for its two directions. A Sampler field nobody gives is smooth and "edge"."""

    def __init__(self, smooth: bool = True, wrap="edge"):
        u, v = (wrap, wrap) if isinstance(wrap, str) else wrap
        for w in (u, v):
            if w not in WRAPS:
                raise ValueError(f"ShaderSampler(wrap={wrap!r}): {', '.join(map(repr, WRAPS))}, or a pair of them")
        self._core = Sampler(bool(smooth), WRAPS[u], WRAPS[v])


class _Row(ValueTracker):
    """One field, or one row of it."""

    def __init__(self, field: str, element: int, numbers: tuple):
        Mobject.__init__(self, ShaderValue(field, element, len(numbers)))
        self._set_tracked(self._components(numbers))

    def __repr__(self) -> str:
        return f"the field {self.node.field!r} of {self.node.parent.type_of}"

    @staticmethod
    def _components(value) -> tuple:
        numbers = [fold(v) for v in (value if isinstance(value, tuple) else (value,))]
        return (*numbers, *[0.0] * (4 - len(numbers)))

    def _of(self, components: tuple):
        size = self.node.size
        return components[0] if size == 1 else tuple(components[:size])


def _number(v) -> bool:
    return isinstance(v, (bool, int, float, np.integer, np.floating, np.bool_, Expr))


def _rows(value, what: str) -> tuple[str, list[tuple]]:
    """What an author gives a field of numbers, as its kind and its rows: a number or a vector one, a matrix or an array
    one for each row or entry, a colour its red, green, blue and alpha."""
    if isinstance(value, (str, Color, LiveColor)):
        c = color(value)
        return "colour", [(*c, 1.0 if isinstance(c, LiveColor) else float(c.to_rgba()[3]))]
    if _number(value):
        return "number", [(value,)]
    if isinstance(value, _Act):
        value._no_number()
    try:
        items = list(value)
    except TypeError:
        raise TypeError(f"{what}: a number, a colour, a vector, a matrix's rows, a picture's path, a ShaderTexture, a "
                        f"Field or a ShaderSampler, not {type(value).__name__}") from None
    if items and all(map(_number, items)):
        return ("vector", [tuple(items)]) if len(items) <= 4 else ("rows", [(v,) for v in items])
    rows = [tuple(r) if isinstance(r, (tuple, list, np.ndarray)) else (r,) for r in items]
    if not rows or not all(1 <= len(r) <= 4 and len(r) == len(rows[0]) and all(map(_number, r)) for r in rows):
        raise ValueError(f"{what}: a vector is 1 to 4 numbers, and a matrix or an array rows of as many each")
    return "rows", rows


def _field_names(cls: str, file, type_name: str, values, given: dict) -> set:
    """Which of `given`, keywords that are words of the engine's own, are fields of the shader's here. What the author's `Params`
    declares goes first, so that no word that the engine comes to know breaks a script written before; but where `values` has
    that field, the keyword is the engine's."""
    names = {name for name in given if not (values and name in values)}
    if not names or not isinstance(type_name, str) or not type_name.isidentifier():
        return set()
    for _, text in source.closure(source.found(file, f"{cls}'s first argument", call_site()[0])):
        text = re.sub(r"//[^\n]*|/\*.*?\*/", " ", text, flags=re.S)
        if (of := _inside(rf"\bstruct\s+{type_name}\b[^{{;]*{{", text)) and (params := _inside(r"\bstruct\s+Params\b[^{;]*{", of)):
            return {name for name in names if re.search(rf"[\w>\]]\s+(?:\w+\s*(?:\[[^\]]*\]\s*)*,\s*)*{name}\s*(?:\[[^\]]*\]\s*)*[;,=]", params)}
    return set()


def _params(made, type_name: str) -> list[str]:
    """What stands in the type's `Params`, without comments, in the file that has it."""
    for _, text in made:
        text = re.sub(r"//[^\n]*|/\*.*?\*/", " ", text, flags=re.S)
        if (of := _inside(rf"\bstruct\s+{type_name}\b[^{{;]*{{", text)) and (params := _inside(r"\bstruct\s+Params\b[^{;]*{", of)):
            return [params]
    return []


def _reads_texture(made, type_name: str, name: str) -> bool:
    """Whether `Params` declares the field as a Tex2D: of an array with two sides that is a table of one number a texel, and
    else it is the rows of an array or of a matrix."""
    return any(re.search(rf"\bTex2D\s+(?:\w+\s*,\s*)*{name}\s*[;,=]", params) for params in _params(made, type_name))


def _table(values: np.ndarray) -> FieldColumn:
    """A table as the engine takes it, exact and with no smaller copies: numbers on a grid whose places are its texels."""
    height, width = values.shape[:2]
    field = SampledField(Axis(width, 0.0, 1.0), Axis(height, 0.0, 1.0), type_name="Table")
    field.constant("numbers", values)
    return field.column("numbers")


def _inside(opening: str, text: str) -> str | None:
    """What stands between the brace that `opening` ends with and the one that closes it."""
    if (at := re.search(opening, text)) is None:
        return None
    depth, end = 1, at.end()
    while end < len(text) and depth:
        depth += {"{": 1, "}": -1}.get(text[end], 0)
        end += 1
    return text[at.end():end - 1]


_ACTS = ("animate", "always")  # what a shader does by a property: with its methods, what no field's name takes from it


class _Act:
    """A method of a shader that has a field of its name: called, the method; read as a number, it says how the field is read."""

    __slots__ = ("_method",)

    def __init__(self, method):
        self._method = method

    # Bound as it is called, so the line that calls is the author's to the method too (`mobject.at_line` asks its caller).
    __call__ = property(lambda self: self._method)

    def __getattr__(self, name: str):
        return getattr(self._method, name)

    def __repr__(self) -> str:
        return repr(self._method)

    def _no_number(self, *_):
        name = self._method.__name__
        raise TypeError(f"`{name}` is what every object does, so {self._method.__self__!r} gives its field of that name as "
                        f'`.value("{name}")`; set on a line, `.{name} = 2`, it is the field')

    for _op in ("add", "sub", "mul", "truediv", "floordiv", "mod", "pow", "matmul"):
        locals()[f"__{_op}__"] = locals()[f"__r{_op}__"] = _no_number
    for _op in ("neg", "pos", "abs", "float", "int", "round", "lt", "le", "gt", "ge", "iter", "getitem", "array"):
        locals()[f"__{_op}__"] = _no_number
    del _op


class _Shader(Mobject):
    """What an effect, a material and a texture share.

    **A field's name is the author's**, whatever words an object has or will have. The constructor takes every keyword but its
    own as a field, `value` and `set` answer for fields alone, and in a line of the script `grade.color` is the field of that
    name, and `grade.scale = 2` sets one: what is left to the object is to be called (`grade.copy()`, `_Act`). The engine's own
    lines, which ask any object for its `visible` or its `color`, get the object's."""

    def __init__(self, file, type_name: str, values, fields: dict, *, key, clock: bool = False, **core):
        """`clock`: a type that looks at `seconds` is given the time of what it is used for."""
        cls = type(self).__name__
        if not isinstance(type_name, str) or not type_name.isidentifier():
            raise TypeError(f"{cls}: the second argument is the name of a type of the Slang file, not {type_name!r}")
        for name in fields.keys() & (values or {}).keys():
            raise ValueError(f"{cls}: {name!r} is given twice, in values= and by its name")
        fields = dict(sorted({**(values or {}), **fields}.items()))  # so that the order in which they are written changes nothing
        site = call_site()[0]
        made = file if isinstance(file, tuple) else source.closure(source.found(file, f"{cls}'s first argument", site))  # or the texts themselves, of our own
        kinds, rows, reads, textures, samplers, formulas, moved = {}, {}, {}, {}, {}, {}, []
        for name, value in fields.items():
            what = f"{cls}({name}=...)"
            if isinstance(value, ShaderField):
                reads[name], textures[name] = value, value.column
            elif isinstance(value, ShaderTexture):
                reads[name], textures[name] = value, value.node
            elif isinstance(value, VideoPaint):
                textures[name] = value.shown() if value.playing.file.plate is None else value.pixels
            elif isinstance(value, os.PathLike) or isinstance(value, str) and Path(value).suffix.lower() in source.PICTURES:
                textures[name] = source.pixels(source.found(value, what, site), what)
            elif isinstance(value, np.ndarray) and (value.ndim == 3 or value.ndim == 2 and _reads_texture(made, type_name, name)):
                value = value if value.ndim == 3 else value[..., None]
                textures[name] = source.checked(value, what) if value.dtype == np.uint8 and value.shape[2] in (3, 4) else _table(source.table(value, what))
            elif (grid := for_shader(value, what)) is not None:
                reads[name], textures[name] = grid
            elif isinstance(value, FieldColumn):
                textures[name] = value
            elif isinstance(value, ShaderSampler):
                samplers[name] = value._core
            elif isinstance(value, _Shader):
                raise TypeError(f"{what}: {'an effect is done to a picture' if isinstance(value, ShaderEffect) else 'a paint is for a shape' if isinstance(value, ShaderPaint) else 'a matter is what a body is made of' if isinstance(value, ShaderMatter) else 'a material is what a surface is made of'}"
                                "; what a shader reads is a ShaderTexture")
            elif name == "lamps" and any(isinstance(getattr(n, "node", n), Light) or hasattr(getattr(n, "node", None), "_palladion_lamp") for n in (value if isinstance(value, (list, tuple)) else [value])):
                raise TypeError(f"{what}: {type_name} declares a field `lamps` of its own, so this is that field's value and no lamp. For the lamps "
                                "that it is told of give the field in values={'lamps': ...}: beside it lamps= is the engine's word; or rename the field")
            elif callable(value) and not isinstance(value, (type, Mobject, Expr, _Act)):
                formulas[name] = formula.traced(value, what, formula.declared(_params(made, type_name), name))
                moved += [_Row(f"{name}.given", k, (v,)).node for k, v in enumerate(formulas[name].given)]
            elif value is None and formula.declared(_params(made, type_name), name):
                formulas[name] = None  # not given: `p.way.given` is false
            else:
                kinds[name], given = _rows(value, what)
                rows[name] = tuple(_Row(name, k, r) for k, r in enumerate(given))
        given = [*(r.node for of in rows.values() for r in of), *moved]
        if clock and any(re.search(r"\bseconds\b", re.sub(r"//[^\n]*|/\*.*?\*/", " ", text, flags=re.S)) for _, text in made):
            given.append(_Row("at.seconds", 0, (time(),)).node)  # package.fbs, BakedShader.fields
        super().__init__(Shader(made, type_name, *given, textures=textures,
                                samplers=samplers, formulas={k: (f.takes, f.outputs) for k, f in formulas.items() if f is not None}, key=key, type_name=cls, label=type_name, **core))
        self.__dict__.update(_kinds=kinds, _reads=reads, _formulas=tuple(formulas), _field_names=frozenset(fields), fields=rows)
        self.node._from = self  # of a surface's node, the material an author gave it

    # The reach of an effect: the node's own value (`tracker.py`).
    _get_tracked, _set_tracked = ValueTracker._get_tracked, ValueTracker._set_tracked

    def __repr__(self) -> str:
        return f"{self.node.type_name}({self.node.source[0][0]!r}, {self.node.type_of!r})"  # of what `.animate` gives, too

    def _taken_with(self) -> list:
        return [*(r for of in self.fields.values() for r in of), *self._reads.values()]

    def _with_textures(self) -> list:
        return [self, *(h for t in self._reads.values() for h in (t._with_textures() if isinstance(t, _Shader) else [t]))]

    def value(self, name: str):
        """The field `name` as it is at each instant, an expression: a number, a colour, a vector's tuple, or a list of
        rows."""
        if name not in self.fields:
            held = "a mesh" if name in self.node.points else "a texture or a sampler" if name in self.node.textures or name in self.node.samplers else None
            raise AttributeError(f"{self!r} has no field {name!r} of numbers" + (
                ": it is a function, which your script has and may call itself" if name in self._formulas else
                f": it is {held}, which the shader alone reads" if held else
                f"; it was given {', '.join(self.fields) or 'none'}"), name=name, obj=self)
        got = [r.get_value() for r in self.fields[name]]
        kind = self._kinds[name]
        return LiveColor(got[0][:3]) if kind == "colour" else got if kind == "rows" else got[0]

    def __getattribute__(self, name: str):
        if name not in object.__getattribute__(self, "__dict__").get("_field_names", ()):
            return super().__getattribute__(name)
        frame = sys._getframe(1)
        if _is_field(type(self), name, frame):
            raise AttributeError(name)  # so `__getattr__` answers
        got = super().__getattribute__(name)
        return _Act(got) if inspect.ismethod(got) and not _internal(frame.f_code.co_filename) else got

    def __getattr__(self, name: str):
        if name in self.__dict__.get("_field_names", ()) and (not hasattr(type(self), name) or _is_field(type(self), name, sys._getframe(1))):
            return self.value(name)
        return super().__getattr__(name)

    def __setattr__(self, name: str, value) -> None:
        if not (name in self.__dict__.get("_field_names", ()) and _authors(sys._getframe(1))) and (
                "fields" not in self.__dict__ or name.startswith("_") or name in self.__dict__ or hasattr(type(self), name)):
            super().__setattr__(name, value)
        elif not at_line.plays(self, lambda: self.animate(run_time=0).set({name: value})):  # a field, or a name `set` refuses
            self.set({name: value})

    def copy(self):
        """One with fields of its own; the textures it reads are the same ones."""
        new = super().copy()
        new.__dict__["_reads"] = self._reads
        new.__dict__.pop("_shows", None)  # the paint that shows the texture (`ShaderTexture._as_paint`) reads the old one
        new.node._from = new
        return new

    def set(self, values=None, **fields):
        """Gives fields other values: `grade.set(amount=.5)`, or over a time `grade.animate.set(amount=.5)`."""
        for name, value in {**(values or {}), **fields}.items():
            self._set_field(name, value)
        return self

    def _set_field(self, name: str, value) -> None:
        what = f"set({name}=...)"
        if name not in self.fields:
            if name in self._formulas:
                raise ValueError(f"{what}: a function holds for the whole film. Let it go by what moves, a ValueTracker's `get_value()` or another "
                                 "field's value, and move that")
            if name in self.node.points:
                raise ValueError(f"{what}: a mesh holds for the whole film; it moves by its own points, and rows of another are another {type(self).__name__}")
            if name in self.node.textures or name in self.node.samplers:
                raise ValueError(f"{what}: a texture and a sampler hold for the whole film; give them where the "
                                 f"{type(self).__name__} is made, and mix two textures in the shader by a number")
            raise AttributeError(f"{self!r} has no field {name!r}; it was given {', '.join(self.fields) or 'none'}",
                                 name=name, obj=self)
        held, kind = self.fields[name], self._kinds[name]
        (got, rows), size = _rows(value, what), held[0].node.size
        if got == "colour" and kind == "vector" and size == 3:
            rows = [rows[0][:3]]
        elif kind == "colour" and got == "vector" and len(rows[0]) == 3:
            rows = [(*rows[0], 1.0)]
        if len(rows) != len(held) or len(rows[0]) != size:
            def shape(n, k):
                return f"{n} rows of {k}" if n > 1 else "a number" if k == 1 else f"{k} numbers"

            raise ValueError(f"{what}: {shape(len(rows), len(rows[0]))}, and it was made with {shape(len(held), size)}")
        for row, numbers in zip(held, rows, strict=True):
            row._set_tracked(row._components(numbers))


def _is_field(cls: type, name: str, frame) -> bool:
    """Whether `name`, a field's, reads the field at the line `frame` stands at: in the author's own lines, unless it is
    what a shader does."""
    return not callable(getattr(cls, name, None)) and name not in _ACTS and _authors(frame)


def _authors(frame) -> bool:
    """Whether the line `frame` stands at is the script's. An updater's reads are watched by a hook of the same name
    (`animation.updaters`), which asks for its caller."""
    while frame.f_code.co_name in ("__getattribute__", "__setattr__"):
        frame = frame.f_back
    return not _internal(frame.f_code.co_filename)


class ShaderTexture(_Shader):
    """A picture a shader makes, for other shaders to read: `type_name`, an IDataTexel (or an IDataPasses,
    which runs in several passes) of the Slang file `file`, at each of `size=(width, height)` texels.

        paper = P.ShaderTexture("look.slang", "Paper", size=(1024, 1024), cell=.02)
        grade = P.ShaderEffect("look.slang", "Grade", amount=0, ink=P.RED, paper=paper)

    `file` is found from the script's directory. Each field of the type's `Params` is given by its name (`ShaderEffect`).

    It goes where a colour goes too, `P.Rectangle(fill_color=paper, fill_opacity=1)`, and fills the shape's box as a picture does:
    its texels are then colours, a float4 of linear light multiplied by its opacity. What is to be drawn at the frame's own fineness
    is a `ShaderPaint`; a texture is for what takes several passes, or what is worked out once and shown often."""

    def _as_paint(self) -> ShaderPaint:
        """The paint that shows it, one for all shapes."""
        if (made := self.__dict__.get("_shows")) is None:
            made = self.__dict__["_shows"] = ShaderPaint(Path(__file__).with_name("texture_paint.slang"), "TextureFill", picture=self, s=ShaderSampler(),
                                                         texels=tuple(map(float, self.node.size)))
        return made

    def __init__(self, file, type_name: str, *, size, values=None, key: str | None = None, **fields):
        if _field_names("ShaderTexture", file, type_name, values, {"size": size}):
            raise ValueError(f"ShaderTexture(size=...): {type_name} declares a field `size` too. Give that one in values={{'size': ...}}, and size= is the texture's, in texels")
        if key is not None and _field_names("ShaderTexture", file, type_name, values, {"key": key}):
            fields["key"], key = key, None
        try:
            w, h = (int(n) if n == int(n) else 0 for n in size)
        except (TypeError, ValueError):
            w = h = 0
        if not (1 <= w <= source.LARGEST and 1 <= h <= source.LARGEST):
            raise ValueError(f"ShaderTexture(size={size!r}): (width, height) in texels, whole numbers from 1 to "
                             f"{source.LARGEST}")
        super().__init__(file, type_name, values, fields, key=key, size=(w, h))


class ShaderField(ShaderTexture):
    """Numbers over a stretch of a line or a plane that a shader works out for each frame: `type_name`, an IDataTexel (or an
    IDataPasses) of the Slang file `file`, whose texel (i, j) is the value at place (i, j) of a grid. A surface may be moved by
    it, a material and any other shader read it, and none of the three needs to know of the others.

        ripples = P.ShaderField("pond.slang", "Ripples", x=(-4, 4), y=(-4, 4), cells=(512, 512), range=(-.2, .2), t=P.expr.time())
        water = P.ParametricSurface(lambda u, v: (u, v, ripples(u, v)), u_range=(-4, 4), v_range=(-4, 4),
                          material=P.ShaderMaterial("pond.slang", "Water", ripples=ripples))

    `x` and `y`: the first place and the last, in units of your own, and with a third word what lies past them: "edge" (the
    last value goes on, as when it is left out), "repeat" (it starts again, so the last place given is the first of the next
    stretch, and no cell stands on it) or "mirror". `cells`: how many places along each; with `x` alone one number. `range`:
    what the values lie between, a number or a tuple of one for each component; the engine holds them to it, and knows by it
    where a surface that is moved by them can be. In Slang a field that takes it is a `Field1<T>` or a `Field2<T>`.

    `ripples(x, y)` is the value in a formula, mixed between the places and smooth to the light; one of several components is
    `swing(x, y)[1]`. `ripples(x, y, width=.3)` is the mean over a width about the place, for a surface whose points stand further
    apart than the cells do. Only the frame's own shaders and surfaces know the values: no script can ask one."""

    def __init__(self, file, type_name: str, *, x, y=None, cells, range, values=None, key: str | None = None, **fields):
        many = tuple(np.atleast_1d(np.asarray(cells, dtype=object)))
        given = [v for v in (x, y) if v is not None]
        if len(many) != len(given) or not all(isinstance(n, (int, np.integer)) and n >= 1 for n in many):
            raise ValueError(f"ShaderField(cells={cells!r}): whole numbers, one for each of the {len(given)} ax{'es' if len(given) > 1 else 'is'} given")
        axes = []
        for name, extent, n in zip("xy", given, map(int, many)):
            try:
                first, last, *more = extent
                past = more[0] if more else "edge"
                step = (float(last) - float(first)) / (n if past == "repeat" else max(n - 1, 1))
                if len(more) > 1 or past not in PAST or not step or not np.isfinite(step):
                    raise ValueError
            except (TypeError, ValueError):
                raise ValueError(f"ShaderField({name}={extent!r}): the first place, the last, which is another, and where wanted one of {', '.join(PAST)}") from None
            axes.append(Axis(n, float(first), step, past))
        super().__init__(file, type_name, size=(axes[0].count, axes[1].count if len(axes) > 1 else 1), values=values, key=key, **fields)
        try:
            low, high = range
        except (TypeError, ValueError):
            raise ValueError(f"ShaderField(range={range!r}): (the least, the greatest), each a number or a tuple of one for each component") from None
        grid = SampledField(*axes, type_name="ShaderField", label=type_name)
        grid.made("value", self.node, low, high)
        self.__dict__["column"] = grid.column("value")  # as a shader's field takes it

    def __call__(self, *place, width=None):
        """The value at a place for a formula, or its mean over `width` about it: a number, or a tuple of one for each component."""
        c = self.column
        got = tuple(c.at(*place, component=k) if width is None else c.mean(*place, width=width, component=k) for k in range(c.width))
        return got if len(got) > 1 else got[0]

    def copy(self):
        new = super().copy()
        old = self.column.field
        grid = SampledField(*old.axes, type_name="ShaderField", label=old.label)
        c = old.columns[0]
        grid.made("value", new.node, c.least, c.greatest)
        new.__dict__["column"] = grid.column("value")
        return new


class ShaderEffect(_Shader):
    """What a shader of your own does to a finished picture: `type_name`, an IFrameEffect, an IFrameFilter or an
    IFramePasses of the Slang file `file`, which is found from the script's directory.

        grade = P.ShaderEffect("look.slang", "Grade", amount=0, ink=P.RED, photo="wall.png")
        scene.camera.add_effects(grade)
        scene.play(grade.animate.set(amount=.8))

    Each field of the type's `Params` is given by its name, also where that is a word of the engine's own, such as `reach`: the field goes
    first, and the engine's word is meant only where the field is given in `values={"reach": 2}`. A field takes a number, a colour, a vector
    (up to 4 numbers), an array of numbers (a list), a matrix or an array of vectors (a list of its rows), a function
    (`way=lambda x, y, t: ...`, which the shader asks as a Formula3), a picture (its path, or a height x
    width x 4 array of uint8), a table of numbers (an array of floats, height x width x 1 to 4), a `ShaderTexture`, a `ShaderSampler`, or a
    `Field` or one column of it, `gas["heat"]`, for a `Field2<float>` or the like.
    `grade.amount` reads one as it changes, for another object's expression, and so does `grade.value("amount")`; one that holds numbers can
    move, a picture can't.

    An IFrameFilter reads the pixels round its own, as far as its `reach`: in the frame's units, or with
    `reach_unit="pixels"` in pixels of whatever size is drawn. Leave an effect that does nothing for a while out of the
    picture (`scene.camera.remove_effects`): each one costs time on every frame it is on."""

    def __init__(self, file, type_name: str, *, reach=None, reach_unit: str = "frame", values=None, key: str | None = None,
                 **fields):
        said = {"reach": reach, "reach_unit": None if reach_unit == "frame" else reach_unit, "key": key}
        for name in _field_names("ShaderEffect", file, type_name, values, {k: v for k, v in said.items() if v is not None}):
            fields[name] = said[name]
        reach, reach_unit, key = (None if "reach" in fields else reach), ("frame" if "reach_unit" in fields else reach_unit), (None if "key" in fields else key)
        if reach_unit not in REACH_UNITS:
            raise ValueError(f"ShaderEffect(reach_unit={reach_unit!r}): {' or '.join(map(repr, REACH_UNITS))}")
        super().__init__(file, type_name, values, fields, key=key, reach_unit=REACH_UNITS[reach_unit])
        self.__dict__["_reaches"] = reach is not None
        if reach is not None:
            self._set_reach(reach)

    def _set_reach(self, value) -> None:
        if not _number(value) or not isinstance(value, Expr) and not value >= 0:
            raise ValueError(f"an effect's reach is a distance, 0 or more, not {value!r}")
        self._set_tracked((fold(value),))

    def _set_field(self, name: str, value) -> None:
        if name != "reach" or name in self.fields:
            super()._set_field(name, value)
        elif not self._reaches:
            raise ValueError(f"set(reach=...): {self!r} was made without a reach; an IFrameFilter is made with one")
        else:
            self._set_reach(value)

    @property
    def reach(self):
        """How far from a pixel it reads, as it is at each instant; None for one made without a reach."""
        return self._get_tracked()[0] if self._reaches else None

    @reach.setter
    def reach(self, value) -> None:
        self.set(reach=value)

    def copy(self):
        """An effect with fields of its own, on no camera; the textures it reads are the same ones."""
        new = super().copy()
        new.visible = self.visible  # its own, without this one's comings and goings
        return new


class ShaderMaterial(_Shader):
    """What a 3D surface is made of, by a shader of your own: `type_name`, an ISurfaceMaterial of the Slang file `file`, which
    is found from the script's directory. It gives each point its colour, how much of it is metal, how rough it is, the light
    it sends out and the way it faces; the engine lights it, shadows it and blurs it as it does its own.

        marble = P.ShaderMaterial("look.slang", "Marble", grain=.4, vein="#6b7a8f")
        scene.add(P.Sphere(material=marble), P.Torus(material=marble))
        scene.play(marble.animate.set(grain=.8))

    Any solid, `Mesh`, `ParametricSurface` or part of a `Model` takes one, as `material=` or later as `surface.material`, and
    many may share it: a field that moves then moves on all of them, and one that should go its own way takes a `copy()`. The
    fields are given and animated as a `ShaderEffect`'s.

    A numerical field follows each instant at which the surface is shaded, including during a blurred frame, one that a
    copy reads from its row as well. Texture contents hold for the frame, and so do the colour, roughness, metalness,
    opacity and emission that a copy's surface has by its row. For a choice tied to a texture,
    use `P.at_opening(value)`; for a moving mark, prefer the receiver's own coordinates where possible.
    A shortcut which shades one or two views cannot show a continuous streak of paint sliding on a still surface.

    It is the whole look: a surface that wears one takes no `color_by=`, no image, no `roughness=`. The light that it throws onto
    its neighbours is asked of it as the package is built. A `color=` beside it is that light's one colour where it has no answer
    (over a clip's pictures); left out, that is the mean of the material's colours.
    The surface keeps its shape. It is opaque unless the material says otherwise (`.withOpacity(share)`) or the surface has an
    `opacity` below 1. One whose material can let light through throws no shadow.

    An IPaintedSurface in its place answers the light itself: it is told how much arrives at each point, and says what the
    picture shows there. `lamps=` names those that it is told of apart, one `P.Lamp` far away or a panel, or a core `Light` that is
    a sun, a rectangle or a ball, or a list of up to four:

        sun = P.Lamp(direction=(-.8, -.5, .6))
        wall = P.ShaderMaterial("bay.slang", "Wall", lamps=sun, shade="#463e73")

    A copy of a thing and its lamp together is told of the copied lamp. `P.PaintedMaterial` is one ready made."""

    def __init__(self, file, type_name: str, *, lamps=(), values=None, key: str | None = None, **fields):
        cls = type(self).__name__
        said = {} if isinstance(lamps, (tuple, list)) and not len(lamps) else {"lamps": lamps}
        for name in _field_names(cls, file, type_name, values, said | ({} if key is None else {"key": key})):
            fields[name] = lamps if name == "lamps" else key
        lamps, key = (() if "lamps" in fields else lamps), (None if "key" in fields else key)
        lamps = [_followed(cls, n) for n in ([lamps] if isinstance(lamps, (Light, Mobject)) else lamps)]
        if len(lamps) > 4 or len({id(lamp) for lamp in lamps}) != len(lamps):
            raise ValueError(f"{cls}(lamps=...): up to four lamps, each once")
        super().__init__(file, type_name, values, fields, key=key, material=True, lamps=lamps)
        # Whether it reads the surface's own `color=` (MaterialPoint.base), which then stays the surface's to say.
        self.__dict__.setdefault("_own", reads_of_its_point(self, "base"))

    @property
    def _bounces(self) -> list[tuple]:
        """The colours, sRGB, whose mean the light that it throws back has; none: the surface's own."""
        given = [self.fields[name][0].node.base("value")[:3] for name, kind in self._kinds.items() if kind == "colour"]
        return [c for c in given if not any(isinstance(v, Expr) for v in c)]


class ShaderMatter(_Shader):
    """What a body is made of inside, by a shader of your own: `type_name`, an IMatter of the Slang file `file`, which is found from
    the script's directory. It is told a place in the body, in metres from its middle, how wide what is asked for there is, how deep
    it lies below the skin and the time, and says the colour there; and where you like how far light goes in it (`way`) and the
    light that it sends itself.

        rust = P.ShaderMatter("rust.slang", "Rust", deep=.03, iron="#8d9299", rust="#8a4a26")
        scene.play(rust.animate.set(deep=.2))

    Its numerical fields follow the shading instant, with the same exceptions as a `ShaderMaterial`'s.
    It belongs to the body and not to its skin: rock keeps its layers when it is moved, turned or bent. The fields are given and
    animated as a `ShaderEffect`'s, and what many bodies share is one thing.

    As a solid's `inside=` it shows where the solid is cut open. As its `material=` the solid is carved out of it: its skin, too, has the
    colour that the matter has there, at a depth of 0. How it shines, `roughness=` and `metalness=`, belongs to the skin in both. What is
    drawn is opaque yet: one that says a `way` is refused by name.

    `finest` is for one that light goes through: the shortest way, in metres, on which what it says changes. Nothing thinner is sure to be
    met; left out, it is a 64th of the body's longest side."""

    def __init__(self, file, type_name: str, *, finest: float | None = None, values=None, key: str | None = None, **fields):
        cls = type(self).__name__
        said = {k: v for k, v in {"finest": finest, "key": key}.items() if v is not None}
        for name in _field_names(cls, file, type_name, values, said):
            fields[name] = said[name]
        finest, key = (None if "finest" in fields else finest), (None if "key" in fields else key)
        if finest is not None and (isinstance(finest, (bool, Expr)) or not isinstance(finest, (int, float, np.integer, np.floating)) or not 0 < finest < float("inf")):
            raise ValueError(f"{cls}(finest={finest!r}): a length in metres above 0, which holds for the whole film")
        super().__init__(file, type_name, values, fields, key=key, matter=True, clock=True)
        # Whether the colour can be the body's own (ShaderMaterial): not where each Matter of the source is made with one.
        self.__dict__.update(_finest=None if finest is None else float(finest), _own=_leaves_color([text for _, text in self.node.source], type_name))

    _bounces = ShaderMaterial._bounces

    @property
    def finest(self):
        """The shortest way on which it changes, in metres, or None; of a type that has a field of that name the field."""
        return self.value("finest") if "finest" in self.fields else self._finest

    def _inside(self):
        """The node by which bodies name it as what they are made of inside, one for all of them."""
        if (node := self.__dict__.get("_named_inside")) is None or node._from is not self:
            node = self.__dict__["_named_inside"] = Inside(self.node, self._finest or 0.0, type_name="Inside")
            node._from = self
        return node

    def copy(self):
        new = super().copy()
        new.__dict__.pop("_named_inside", None)  # it names this one
        return new


_MATTER = Path(__file__).with_name("matter.slang")


def matter_by(color=None, way=None, light=None, *, finest: float | None = None, key: str | None = None) -> ShaderMatter:
    """What a body is made of by functions of a place in it, `(x, y, z)` in metres from its middle at rest, or `(x, y, z, depth)` with how
    deep it lies below the skin: its colour, how far light goes in it, one number or one for each channel, and the light that it sends.
    What isn't given is as the body states it."""
    def of_place(fn, name: str):
        if fn is None:
            return None
        what = f"{name}=..."
        if not callable(fn):
            raise TypeError(f"{what}: a function of x, y, z, in metres of the body, not {type(fn).__name__}; what holds for the whole body is stated of the body")
        takes = formula.arguments(fn, what, None)
        if takes not in (3, 4):
            raise TypeError(f"{what}: a function of x, y, z, or of x, y, z and depth, not of {takes} argument{'s' * (takes != 1)}")
        return fn if takes == 4 else lambda x, y, z, depth: fn(x, y, z)

    if color is way is light is None:
        raise ValueError("a matter by formula has a function for its color, its way or its light")
    of = ShaderMatter(_MATTER, "ByFormula", finest=finest, key=key, values={k: of_place(f, k) for k, f in {"color": color, "way": way, "light": light}.items()})
    of.__dict__["_own"] = color is None
    return of


@functools.lru_cache(maxsize=64)  # a scene's materials are mostly of a few files
def _said_by(text: str, type_name: str, interfaces: str) -> str:
    """The code of a Slang text without what its other types of `interfaces` say, which `type_name` does not call."""
    text = re.sub(r"//[^\n]*|/\*.*?\*/", " ", text, flags=re.S)
    for other in reversed(list(re.finditer(rf"\bstruct\s+(\w+)\s*:\s*(?:{interfaces})\b[^{{]*", text))):
        if other[1] != type_name:
            depth = 0
            for brace in re.compile("[{}]").finditer(text, other.end()):
                depth += 1 if brace[0] == "{" else -1
                if depth == 0:
                    break
            text = text[:other.start()] + (text[brace.end():] if depth == 0 and other.end() < len(text) else "")
    return text


def _gives_color(code: str, name: str) -> bool:
    """Whether the statements of a Slang block, up to its end, give `name` its colour on every way through them before one returns."""
    at, left = 0, False

    def skip() -> None:
        nonlocal at
        while at < len(code) and code[at].isspace():
            at += 1

    def closed() -> None:  # past the parentheses that open next
        nonlocal at
        depth, at = 0, code.find("(", at)
        while 0 <= at < len(code):
            depth += {"(": 1, ")": -1}.get(code[at], 0)
            at += 1
            if depth == 0:
                return
        at = len(code)

    def block(given: bool) -> bool:
        nonlocal at
        skip()
        while at < len(code) and code[at] != "}":
            given = statement(given)
            skip()
        at += 1
        return given

    def statement(given: bool) -> bool:
        nonlocal at, left
        skip()
        if code[at:at + 1] == "{":
            at += 1
            return block(given)
        word = re.compile(r"\[?\w*").match(code, at)[0]
        if word == "if":
            closed()
            one = statement(given)
            skip()
            if not re.compile(r"else\b").match(code, at):
                return given
            at += 4
            return statement(given) and one
        if word in ("for", "while", "switch"):
            closed()
            statement(given)
            return given
        end = code.find(";", at) + 1 or len(code)
        said, at = code[at:end], end
        left = left or word == "return" and not given
        return given or re.match(rf"{name}\s*\.\s*color\s*=[^=]", said) is not None

    return block(False) and not left


def _leaves_color(texts, type_name: str) -> bool:
    """Whether the matter `type_name` of these Slang files makes a Matter that may be left without a colour: `Matter m;`, `Matter()`. The build
    finds that out from the code (eval/shaders.h, kUsesBase), and later than the script needs it."""
    for t in (_said_by(t, type_name, "IMatter") for t in texts):
        if re.search(r"\bMatter\s*\(\s*\)|\(\s*Matter\s*\)", t):
            return True
        for m in re.finditer(r"\bMatter\s+(\w+)\s*(?:[;,\[]|=\s*\{\s*\})", t):
            if m[0].endswith((",", "[")) or not _gives_color(t[m.end():].lstrip("; \n\t"), m[1]):
                return True
    return False


def _followed(cls: str, lamp):
    """The node of a lamp that a material is told of: a `P.Lamp`'s own, for which its light on solids then stands (`light/lamp.py`)."""
    from palladion.light.lamp import FAR, PANEL, Lamp, told_of

    these = f"of the lamps that light solids: one far away, {FAR}, a panel, {PANEL}, or a ball, `Light(kind=\"ball\")`"
    node = lamp.node if isinstance(lamp, Mobject) else lamp
    if isinstance(lamp, Lamp):
        if lamp._kind == "near":
            raise TypeError(f"{cls}: this lamp lights drawings alone. A material is told {these}")
    elif not isinstance(node, Light) or node.light_kind not in (fb.LightKind.Directional, fb.LightKind.Rectangle, fb.LightKind.Ball):
        raise TypeError(f"{cls}: a material is told {these}; not of " + (
            "a light from all round" if isinstance(node, Light) else type(lamp).__name__))
    told_of()
    return node


class ShaderPaint(_Shader, Paint):
    """What a shape is painted with, by a shader of your own: `type_name`, an IPaint of the Slang file `file`, which is found
    from the script's directory. It gives each pixel its colour; the shape's edge, its opacity, its blend and its groups are the
    engine's as they are with any colour.

        hatch = P.ShaderPaint("look.slang", "Hatch", ink=P.WHITE, gap=.08)
        sea = P.Circle(fill_color=hatch, fill_opacity=1)
        scene.play(hatch.animate.set(gap=.2))

    It goes wherever a colour does that a gradient may take the place of: `fill_color=`, `stroke_color=`, `color=`. It is told
    where each point lies in the shape's own coordinates and in its box, so it moves, turns and grows with the shape. Shapes may
    share one, and a field that moves then moves on all of them; one that should go its own way takes a `copy()`. The fields
    are given and animated as a `ShaderEffect`'s. A shape does not turn from a colour into one or back while the scene plays:
    fade in a copy over it."""

    def __init__(self, file, type_name: str, *, values=None, key: str | None = None, **fields):
        super().__init__(file, type_name, values, fields, key=key, paint=True)

    def _middle(self) -> Color | None:
        """The first of its colours that is numbers: the shape's, for what draws it in one."""
        for name, kind in self._kinds.items():
            if kind == "colour":
                c = self.fields[name][0].node.base("value")[:3]
                if not any(isinstance(v, Expr) for v in c):
                    return Color([float(v) for v in c])
        return None


def reads_of_its_point(material, name: str) -> bool:
    """Whether a material reads `name`, a pattern, of its point (`MaterialPoint`), by itself or by a function that its files hold."""
    for _, text in material.node.source:
        text = _said_by(text, material.node.type_of, "ISurfaceMaterial|IPaintedSurface")
        points = set(re.findall(r"\bMaterialPoint\s+(\w+)", text))
        if points and re.search(rf"\b(?:{'|'.join(points)})\s*\.\s*(?:{name})\b", text):
            return True
    return False


_PAINTED = Path(__file__).with_name("painted.slang")
_COLOURS = 8


class PaintedMaterial(ShaderMaterial):
    """A 3D surface as a painter has it: colours that you choose for its shade and its light, each going over into the next at
    an edge.

        sun = P.Lamp(direction=(-.8, -.5, .6))
        wall.set(material=P.PaintedMaterial("#c79db4", lamp=sun))
        wall.set(material=P.PaintedMaterial("#c79db4", lamp=sun, shade="#463e73"))
        wall.set(material=P.PaintedMaterial(["#6a5c90", "#8f7cab", "#c79db4", "#ffd9a6", "#ffeec4"], edges=[.10, .36, .62, .93], lamp=sun))

    From one colour the others follow: its shade, which goes towards `shade` ("#463e73" unsaid), the seam where light turns, light and hot light,
    as in a drawing under a lamp (`set_light`). Without a colour it is the surface's own `color=`. A list of two to eight is all
    of them, the deepest shade first.

    `lamp`: the `P.Lamp`, far away or a panel, whose light and shadow it follows; unsaid, that of all lamps together. How light a place
    is goes from 0 to 1: `fill` where no lamp reaches it, less where things close it in, and 1 where a lamp falls on it
    straight. `edges` says at which lightness each colour goes over into the next (unsaid, evenly spread), `softness` over how
    much of it, and `grain` how far a little unevenness, fixed to the thing, moves the edges.

    The colours are shown as they are written, whatever the scene's look and its camera's exposure, as those of a surface that
    is `unlit`. Each of them and each number is an attribute, and is set and animated as a `ShaderEffect`'s fields are:
    `wall.material.animate.set(fill=.4)`."""

    def __init__(self, color=None, *, lamp=None, shade=None, edges=None, softness: float = .07, fill: float = .2, grain: float = 0.0,
                 key: str | None = None):
        many = isinstance(color, (list, tuple)) and not (len(color) in (3, 4) and all(map(_number, color)))
        colors = list(color) if many else [] if color is None else [color]
        if many and not 2 <= len(colors) <= _COLOURS:
            raise ValueError(f"PaintedMaterial({len(colors)} colours): one colour, or a list of 2 to {_COLOURS}")
        if many and shade is not None:
            raise ValueError("PaintedMaterial(shade=...): several colours are all that it has: the shade's is the first")
        self.__dict__.update(_many=len(colors) if many else 0, _own=not colors)  # how many are its own; the surface's `color=`
        if edges is None:
            edges = [k / len(colors) for k in range(1, len(colors))] if many else [.22, .36, .84]
        super().__init__(_PAINTED, "Painted" if lamp is None else "PaintedByLamp", lamps=() if lamp is None else lamp, key=key, values={
            "colors": self._padded("colors", colors), "count": len(colors), "edges": self._padded("edges", edges), "shade": color_of("#463e73" if shade is None else shade),
            "softness": softness, "fill": fill, "grain": grain})

    def _padded(self, name: str, given) -> list:
        n = self._many
        given = list(given)
        if name == "colors":
            rows = [color_of(c) for c in given]
            return rows + [rows[-1] if rows else (0.0, 0.0, 0.0)] * (_COLOURS - len(rows))
        if len(given) != (n - 1 if n else 3):
            raise ValueError(f"PaintedMaterial(edges={len(given)} numbers): " + (
                f"{n} colours have {n - 1} edges between them" if n else "three, where shade, seam, light and hot light meet"))
        return given + [1.0] * (_COLOURS - len(given))

    def _set_field(self, name: str, value) -> None:
        if name == "color" and not self._many and not self._own:
            name, value = "colors", [value]
        elif name == "colors" and len(value) != (self._many or len(value)):
            raise ValueError(f"set(colors={len(value)} of them): it was made with {self._many}")
        elif name in ("color", "count", "colors") and not (name == "colors" and self._many):
            raise ValueError(f"set({name}=...): a material made of " + ("several colours has `colors`" if self._many else "the surface's own colour has none"))
        elif name == "shade" and self._many:
            raise ValueError("set(shade=...): a material made of several colours has its shade's as the first of `colors`")
        super()._set_field(name, self._padded(name, value) if name in ("colors", "edges") else color_of(value) if name == "shade" else value)

    def value(self, name: str):
        """The field `name` as it is at each instant, an expression; `colors` and `edges` a list of them."""
        got = super().value(name)
        if name == "colors":
            return [LiveColor(c) for c in got[:self._many or 1]]
        return got[:(self._many or 4) - 1] if name == "edges" else got

    @property
    def color(self):
        """The one colour that it is made of."""
        if self._many or self._own:
            raise AttributeError(f"{self!r} is made of " + ("several colours: `colors`" if self._many else "the surface's own colour"))
        return self.value("colors")[0]

    @color.setter
    def color(self, value) -> None:
        self.set(color=value)

    @property
    def _bounces(self) -> list[tuple]:
        rows = [r.node.base("value")[:3] for r in self.fields["colors"][:0 if self._own else self._many or 1]]
        return [c for c in rows if not any(isinstance(v, Expr) for v in c)]


def color_of(value) -> tuple:
    """A colour's red, green and blue, sRGB."""
    return tuple(value) if isinstance(value, (tuple, list)) and len(value) == 3 and all(map(_number, value)) else tuple(color(value))[:3]


class _On:
    """An effect of a scene's picture: whether it is on at the script's line, and once it has come or gone at a moment,
    the tracker that says so."""

    def __init__(self, effect):
        self.effect, self.on, self.switch = effect, True, None


def turn(scene, effects, on: bool) -> None:
    """`scene.camera.add_effects` and `remove_effects`."""
    what = "camera.add_effects" if on else "camera.remove_effects"
    held = scene.__dict__.setdefault("_effects", {})
    root = scene.core.root
    for e in effects:
        if not isinstance(e, ShaderEffect) or is_view(e):
            raise TypeError(f"{what} takes ShaderEffects, not {type(e).__name__}" + (
                ": give it to the effect that reads it, as the field that is a Tex2D" if isinstance(e, ShaderTexture) else
                ": give it to a surface, as its material=" if isinstance(e, (ShaderMaterial, ShaderMatter)) else
                ": give it to a shape, as its fill_color=" if isinstance(e, ShaderPaint) else ""))
        if not on and not (id(e) in held and held[id(e)].on):
            raise ValueError(f"{what}: {e!r} is not on this scene's camera here")
        for n in _makers(e.node):
            if n.parent not in (None, root):
                raise ValueError(f"{what}: {n.type_of!r} belongs to another scene: " + (
                    "give this one a copy of its own, `effect.copy()`" if n is e.node else
                    "make the effect for this one with `field.copy()`, which shares its numbers" if isinstance(n, SampledField) else
                    "make the texture again for this one, and the effect that reads it"))
    if len({id(e) for e in effects}) != len(effects):
        raise ValueError(f"{what}: an effect is given twice; to do it twice to the picture, add a copy (`effect.copy()`)")
    later, items = bool(scene._plays), []
    for e in effects:
        at = held.get(id(e))
        if at is None:
            for n in _makers(e.node):
                if n.parent is None:
                    root.add(n)
            scene.core.effects.append(e.node)
            at = held[id(e)] = _On(e)
            at.on = not later
        if at.on == on:
            continue
        at.on = on
        if not later:  # gone before the film starts
            scene.core.effects.remove(e.node)
            del held[id(e)]
            continue
        if at.switch is None:
            at.switch = ValueTracker(0.0 if on else 1.0)
            at.switch.node.label = f"whether {e.node.type_of} is on"
            e.node.visible = where(at.switch.node.read("value") > 0.5, e.node.base("visible"), 0.0)
        items.append(at.switch.animate(run_time=0).set_value(1.0 if on else 0.0))
    if items:
        scene.play(*items)


def refuse_as_object(what: str, mobjects) -> None:
    """Refuses a shader where a scene takes what it draws."""
    for m in mobjects:
        if isinstance(m, ShaderEffect):
            raise TypeError(f"{what}({m!r}): an effect is done to the picture: `scene.camera.add_effects(effect)`, "
                            "`scene.camera.remove_effects(effect)`")
        if isinstance(m, ShaderTexture):
            raise TypeError(f"{what}({m!r}): a texture draws nothing: give it to the shader that reads it")
        if isinstance(m, Field) or isinstance(m, _Shader) and m.node.data_row:
            raise TypeError(f"{what}({m!r}): {m._draws_nothing}")
        if isinstance(m, (ShaderMaterial, ShaderMatter)):
            raise TypeError(f"{what}({m!r}): a material draws nothing of its own: give it to a surface, "
                            "`P.Sphere(material=...)`, and add that")
        if isinstance(m, ShaderPaint):
            raise TypeError(f"{what}({m!r}): a paint draws nothing of its own: give it to a shape, "
                            "`P.Circle(fill_color=...)`, and add that")


def refuse_as_colour(value, what: str = "colour") -> None:
    """Refuses a shader where a colour is wanted, or a picture (`what`): the one place to lift it for a kind that can be one."""
    if isinstance(value, ShaderTexture):
        raise TypeError(f"{value!r} is no {what}: another shader reads it, as a field that is a Tex2D. Give it to one that changes the "
                        "picture, `P.ShaderEffect(file, type, paper=texture)`, or that a surface is made of, "
                        "`P.Sphere(material=P.ShaderMaterial(file, type, paper=texture))`")
    if isinstance(value, ShaderMaterial):
        raise TypeError(f"{value!r} is no {what}: a surface is made of it, `P.Sphere(material=material)`")
    if isinstance(value, ShaderEffect):
        raise TypeError(f"{value!r} is no {what}: it is done to the picture, `scene.camera.add_effects(effect)`")


def _makers(node) -> list:
    """`node` and every shader whose texture it reads, itself or through others."""
    out, stack = [], [node]
    while stack:
        n = stack.pop()
        if not any(n is x for x in out):
            out.append(n)
            stack.extend(n.makers())
    return out
