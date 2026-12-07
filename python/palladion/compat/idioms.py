"""Where the idiom table's rows raise `MANIM_IDIOM` (C3 AD3).

A `raise` row names a Manim name and its receiver (`row.py`). This module turns each into
the place an author writes it:

- a name of `from palladion import *` (`top`): a class that raises when called or
  subclassed, a function that raises when called, or `config`, whose keys outside the
  frame's sizes raise when read or assigned;
- a method or attribute of every handle, of the scene, or of every timeline leaf: the
  receiver module calls `install(cls, receiver)`, and reading the name on an instance
  (or assigning it) raises;
- a hook a subclass defines (`construct` on a scene, `interpolate_mobject` on an
  animation, `init_points` on a handle): the base's `__init_subclass__` calls
  `check_subclass`.

The diagnostic is raised at the author's line (`palladion.expr.call_site`) and names the
row's form to write. Nothing here imports the receivers, so they can install at import.
"""

from __future__ import annotations

import sys
from pathlib import Path

from palladion.expr import call_site
from palladion.ir.diagnostics import DiagnosticError

from .row import Row
from .table import ROWS

_SPOKEN = {"Mobject": "mob", "Scene": "scene", "Animation": "animation", "config": "config"}


def rows_at(receiver: str, check: str = "raise") -> dict[str, Row]:
    return {r.name: r for r in ROWS if r.receiver == receiver and r.check == check}


def row(receiver: str, name: str) -> Row:
    for r in ROWS:
        if r.receiver == receiver and r.name == name:
            return r
    raise KeyError(f"no idiom row for {name!r} at {receiver!r}")


def _written(r: Row) -> str:
    if r.receiver == "top":
        return f"`{r.name}`"
    if r.receiver.startswith("subclass:"):
        return f"a subclass of {r.receiver[len('subclass:'):]} defining `{r.name}`"
    spoken = _SPOKEN.get(r.receiver, r.receiver)
    return f"`{spoken}.{r.name}`" if r.access != "call" else f"`{spoken}.{r.name}(...)`"


def raise_idiom(r: Row) -> None:
    """Raises `MANIM_IDIOM` for row `r` at the author's line, naming its form."""
    file, line = call_site()
    form = r.form if r.form.endswith(".") else r.form + "."
    raise DiagnosticError("MANIM_IDIOM", f"{_written(r)} is Manim's, with no counterpart of that shape here "
                          f"({r.counterpart}): {form}", file, line)


def idiom(receiver: str, name: str) -> None:
    raise_idiom(row(receiver, name))


# -- methods and attributes of a receiver ------------------------------------------------
class _Idiom:
    """A Manim method or attribute on a receiver class: reading it on an instance, or
    assigning it, raises. On the class itself it stays quiet, for `dir` and `help`."""

    def __init__(self, r: Row):
        self.row = r
        self.__doc__ = f"Manim's `{r.name}`: raises MANIM_IDIOM. {r.form}"

    def __get__(self, obj, owner=None):
        if obj is None:
            return self
        raise_idiom(self.row)

    def __set__(self, obj, value) -> None:
        raise_idiom(self.row)


def install(cls: type, receiver: str) -> None:
    """Puts every `raise` row of `receiver` on `cls`, leaving a name the class defines
    itself (a class that answers the name has its own counterpart) as it is."""
    for name, r in rows_at(receiver).items():
        if name not in vars(cls):
            setattr(cls, name, _Idiom(r))


def check_subclass(sub: type, base: str) -> None:
    """Raises when an author's `sub` defines a hook of Manim's `base` that has no
    counterpart here. The SDK's own classes are not checked: a port of Manim's code may
    keep a hook's name for what it computes (its tests count as authors)."""
    module = sys.modules.get(sub.__module__)
    if module is not None and _in_sdk(getattr(module, "__file__", None)):
        return
    for name, r in rows_at(f"subclass:{base}").items():
        if name in vars(sub):
            raise_idiom(r)


_SDK = Path(__file__).resolve().parents[1]


def _in_sdk(file: str | None) -> bool:
    """Whether `file` is the SDK's own code (the palladion package, its tests excluded)."""
    if not file:
        return False
    path = Path(file).resolve()
    return path.is_relative_to(_SDK) and "tests" not in path.relative_to(_SDK).parts


# -- names of `from palladion import *` ---------------------------------------------------
class _IdiomClass(type):
    """The metaclass of a Manim class that is an idiom here: calling it raises, and so
    does subclassing it. `isinstance(x, Transform)` stays a question with an answer."""

    def __new__(mcs, name, bases, ns, **kwargs):
        for b in bases:
            if isinstance(b, _IdiomClass):
                raise_idiom(b._row)
        return super().__new__(mcs, name, bases, ns, **kwargs)

    def __call__(cls, *args, **kwargs):
        raise_idiom(cls._row)

    def __repr__(cls) -> str:
        return f"<Manim idiom {cls.__name__}>"


def _class(r: Row) -> type:
    return _IdiomClass(r.name, (), {"_row": r, "__module__": __name__,
                                    "__doc__": f"Manim's `{r.name}`: raises MANIM_IDIOM. {r.form}"})


def _function(r: Row):
    def idiom_function(*args, **kwargs):
        raise_idiom(r)

    idiom_function.__name__ = idiom_function.__qualname__ = r.name
    idiom_function.__doc__ = f"Manim's `{r.name}`: raises MANIM_IDIOM. {r.form}"
    return idiom_function


class _Config:
    """Manim's `config`. The frame's sizes read as the current theme's constants; every
    other key raises, naming the scene argument or theme token that replaces it, and
    nothing is assigned."""

    def _key(self, name: str):
        if name in rows_at("config", "kept"):
            from palladion.theme.default import current_theme

            th = current_theme()
            if name == "frame_size":
                return (th.pixel_width, th.pixel_height)
            if name in ("top", "bottom", "left_side", "right_side"):
                from palladion.theme import constants as C

                radius = th.frame_y_radius if name in ("top", "bottom") else th.frame_x_radius
                return radius * {"top": C.UP, "bottom": C.DOWN, "left_side": C.LEFT, "right_side": C.RIGHT}[name]
            return getattr(th, name)
        raise_idiom(rows_at("config").get(name) or row("top", "config"))

    def __getattr__(self, name: str):
        if name.startswith("__"):
            raise AttributeError(name)
        return self._key(name)

    def __getitem__(self, name: str):
        return self._key(name)

    def __setattr__(self, name: str, value) -> None:
        raise_idiom(rows_at("config").get(name) or row("top", "config"))

    __setitem__ = __setattr__

    def __repr__(self) -> str:
        return "<Manim's config: the frame's sizes read as the theme's; nothing else is here>"


def top_level() -> dict[str, object]:
    """The idiom names of `from palladion import *`, each a stand-in that raises."""
    out: dict[str, object] = {}
    for name, r in rows_at("top").items():
        if name == "config":
            out[name] = _Config()
        elif r.section in ("names",):
            out[name] = _function(r)
        else:
            out[name] = _class(r)
    return out


__all__ = ["rows_at", "row", "raise_idiom", "idiom", "install", "check_subclass", "top_level"]
