"""Where the idiom table's rows raise `MANIM_IDIOM` (C3 AD3).

A `raise` row names a Manim name and where it is written (`row.py`). This module turns
each into that place:

- a name of `from palladion import *` (`top`): a class that raises when called or
  subclassed, a function that raises when called, or `config`, whose keys outside the
  frame's sizes raise when read or assigned;
- a method or attribute of every handle, of the scene, or of every timeline leaf: the
  receiver class calls `install(cls, receiver)`, which gives it a `__getattr__`. A name
  is diagnosed only after normal lookup has failed, so a class or mixin that defines it
  keeps it, and the error is an `AttributeError` too (`IdiomError`): `hasattr`,
  `getattr(m, name, default)` and `inspect` see the name as absent, while a script's
  `m.add_updater(...)` reports MANIM_IDIOM and its form at its line;
- a name the SDK does not have yet (`missing.py`), in the two ways above;
- a hook an author's subclass defines with Manim's meaning: diagnosed where the subclass
  is used, not where it is defined (`hook_in_use`), so a helper that happens to share
  a hook's name is never refused.

The diagnostic names the row's form to write, at the author's line
(`palladion.expr.call_site`). Nothing here imports the receivers, so they install at import.
"""

from __future__ import annotations

import functools
import importlib

from palladion.expr import call_site
from palladion.ir.diagnostics import DiagnosticError

from . import camera
from .missing import MISSING
from .row import Row
from .table import ROWS

_SPOKEN = {"Mobject": "mob", "Scene": "scene", "Animation": "animation", "config": "config"}


class IdiomError(DiagnosticError, AttributeError):
    """MANIM_IDIOM for a name read where Manim has it: an AttributeError as well, so a
    probe of the name sees it absent."""


@functools.cache  # the table is a constant; every animation made asks it
def _rows_at(receiver: str, check: str) -> dict[str, Row]:
    return {r.name: r for r in ROWS if r.receiver == receiver and r.check == check}


def rows_at(receiver: str, check: str = "raise") -> dict[str, Row]:
    return _rows_at(receiver, check).copy()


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
    spoken = _SPOKEN.get(r.receiver) or r.receiver.removeprefix("class:").lower()
    return f"`{spoken}.{r.name}`" if r.access != "call" else f"`{spoken}.{r.name}(...)`"


def _message(r: Row) -> str:
    form = r.form if r.form.endswith(".") else r.form + "."
    if r.section == "missing":
        spoken = "" if r.receiver == "top" else f"{_SPOKEN[r.receiver]}."
        return f"`{spoken}{r.name}` is Manim's, and Palladion has no such name here: {form}"
    return f"{_written(r)} is Manim's, with no counterpart of that shape here ({r.counterpart}): {form}"


def raise_idiom(r: Row, error: type = DiagnosticError) -> None:
    """Raises `MANIM_IDIOM` for row `r` at the author's line, naming its form."""
    file, line = call_site()
    raise error("MANIM_IDIOM", _message(r), file, line)


def idiom(receiver: str, name: str) -> None:
    raise_idiom(row(receiver, name))


def _converted(scene, r: Row, *args, **kwargs) -> None:
    form = camera.form(scene, r.name, args, kwargs)
    raise_idiom(r if form is None else r._replace(form=form), IdiomError)


# -- arguments that are gone -------------------------------------------------------------
_GONE = {  # each argument: why it is gone, and what to write
    "frame_clock": ("a scene has one timeline, and plays at its own times", "Leave frame_clock out."),
    "frozen_frame": ("a wait lets its time pass, and what follows a value goes on following it",
                     "Leave frozen_frame out; to hold a thing still, hold the value it follows."),
}


class ArgumentGone(DiagnosticError, TypeError):
    """An argument the SDK once took: a TypeError too, as for any keyword that is not there."""


def refuse_arguments(name: str, given: dict) -> None:
    """Refuses `name(**given)`: keywords `name` does not take, and what to write for one that is gone."""
    for k in given:
        if k not in _GONE:
            raise TypeError(f"{name}() got an unexpected keyword argument {k!r}")
        why, fix = _GONE[k]
        raise ArgumentGone("MANIM_IDIOM", f"`{name}({k}=...)` is gone: {why}.", *call_site(), fix=fix)


# -- methods and attributes of a receiver ------------------------------------------------
def install(cls: type, receiver: str) -> None:
    """Gives `cls` a `__getattr__` that diagnoses `receiver`'s rows once normal lookup has
    failed (a name the class or its bases define is theirs); any other missing name is
    the AttributeError Python gives."""
    rows = {**MISSING.get(receiver, {}), **rows_at(receiver)}
    inherited = next((b.__dict__["__getattr__"] for b in cls.__mro__ if "__getattr__" in b.__dict__), None)

    def __getattr__(self, name: str):
        r = rows.get(name)
        if r is not None and receiver == "Scene" and name in camera.CONVERTED:
            return functools.partial(_converted, self, r)
        if r is not None:
            raise_idiom(r, IdiomError)
        if inherited is not None:
            return inherited(self, name)
        own = getattr(type(self), name, None)
        if isinstance(own, property):  # there, and its getter raised an AttributeError: its words are what is said
            return own.__get__(self)
        raise AttributeError(f"{type(self).__name__!r} object has no attribute {name!r}", name=name, obj=self)

    cls.__getattr__ = __getattr__


def hook_in_use(obj, receiver: str, *, unless=None) -> None:
    """Raises when `obj`'s class, an author's subclass of `receiver`, has a hook that is
    Manim's way in and nothing of the SDK's: `unless(cls)` says the class has its own
    (an animation that writes its clips, a scene with a timeline)."""
    if unless is not None and unless(type(obj)):
        return
    for name, r in _rows_at(f"subclass:{receiver}", "hook").items():
        if hasattr(type(obj), name):
            raise_idiom(r)


# -- names of `from palladion import *` ---------------------------------------------------
class _IdiomClass(type):
    """The metaclass of a Manim class that is an idiom here: calling it raises, and so
    does subclassing it. `isinstance` and `issubclass` answer for the SDK's class of the
    same meaning, where there is one (`owners.DECOYS`), and are False otherwise."""

    def __new__(mcs, name, bases, ns, **kwargs):
        for b in bases:
            if isinstance(b, _IdiomClass):
                raise_idiom(b._row)
        return super().__new__(mcs, name, bases, ns, **kwargs)

    def __call__(cls, *args, **kwargs):
        if cls._row.name == "Restore" and args:  # a subject with its own text (V7's CameraFrame: SAVE_STATE_FRAME)
            text = getattr(type(args[0]), "_idiom_restore", None)
            if isinstance(text, str):
                file, line = call_site()
                raise DiagnosticError("MANIM_IDIOM", text, file, line)
        raise_idiom(cls._row)

    def _delegate(cls):
        if not cls._decoy:
            return None
        module, _, name = cls._decoy.partition(":")
        return getattr(importlib.import_module(module), name)

    def __instancecheck__(cls, obj) -> bool:
        real = cls._delegate()
        return real is not None and isinstance(obj, real)

    def __subclasscheck__(cls, sub) -> bool:
        real = cls._delegate()
        return real is not None and issubclass(sub, real)

    def __repr__(cls) -> str:
        return f"<Manim idiom {cls.__name__}>"


def _class(r: Row) -> type:
    from .owners import DECOYS

    return _IdiomClass(r.name, (), {"_row": r, "_decoy": DECOYS.get(r.name), "__module__": __name__,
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
        raise_idiom(rows_at("config").get(name) or row("top", "config"), IdiomError)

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
    for name, r in {**MISSING["top"], **rows_at("top")}.items():
        if name == "config":
            out[name] = _Config()
        elif r.section == "names":
            out[name] = _function(r)
        else:
            out[name] = _class(r)
    return out


__all__ = ["IdiomError", "rows_at", "row", "raise_idiom", "idiom", "install", "hook_in_use", "top_level"]
