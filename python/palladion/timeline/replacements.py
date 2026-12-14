"""Each timeline item's replacements (`Animation.replaces`), resolved once per compile.

Presence (`presence.py`, `listpresence.py`) and the proof of the live reads of points
(`mobject.constant_points`) read one answer per item: `Replacements.of`, keyed by the
item's identity, a frozen tuple of `(handle, source)` pairs taken at the first ask and
answered again after, whatever the item's state then. Nothing is installed on an item, so
no copy of one carries a compile's answer into another.

A replacement is trusted only where it is the SDK's own code, matched by identity
(`TRUSTED`): the base `Animation.replaces` (none), a group's (its members', which this
resolves member by member, each judged), and a morph's, on the SDK's own class with none
of its methods set on the instance (an author's subclass can override what the morph's
`replaces` calls). Any other (an override, an attribute set on the instance, a property,
a member swapped in later) is recorded in `untrusted`, in words, and still answered once,
from the item's own `replaces()`: the scene compiles as written, and a proof that needs
its replacements read (`constant_points`) refuses.
"""

from __future__ import annotations

import contextvars
import inspect
import types

# The SDK's own `replaces`, matched by identity ("module:Class.attr" under `palladion.`).
TRUSTED = {
    "none": ("timeline.animation:Animation.replaces",),
    "group": ("timeline.composition:AnimationGroup.replaces", "timeline.composition:Succession.replaces"),
    "morph": ("morph.morphing:Morphing.replaces", "morph.matching:TransformMatchingShapes.replaces"),
}

_ABSENT = object()
_RESOLVED: dict = {}

# The compile running now's table (`compile.wire`), for a reader that is handed no compiler.
_ACTIVE: contextvars.ContextVar = contextvars.ContextVar("replacements", default=None)


def _trusted() -> dict:
    """`function -> its kind`, imported at first use (the SDK's modules import the timeline)."""
    if not _RESOLVED:
        import importlib

        for kind, names in TRUSTED.items():
            for name in names:
                module, attr = name.split(":")
                owner, _, fn = attr.partition(".")
                _RESOLVED[inspect.getattr_static(getattr(importlib.import_module(f"palladion.{module}"), owner), fn)] = kind
    return _RESOLVED


def _sdk_class(cls) -> bool:
    module = getattr(cls, "__module__", "") or ""
    return module.startswith("palladion.") and ".tests." not in f"{module}." and not module.startswith("palladion.tests")


def _at(item) -> str:
    site = getattr(item, "site", None)
    return f" at {site[0]}:{site[1]}" if isinstance(site, tuple) and len(site) > 1 and site[1] else ""


def judge(item) -> tuple[str | None, str | None]:
    """`(kind, fact)`: the kind of SDK code `item`'s `replaces` is (`TRUSTED`'s key, or None
    for an item with no `replaces`), and None; or None and, in words, why it is not."""
    name = f"{type(item).__name__}{_at(item)}"
    own = getattr(item, "__dict__", {})
    if "replaces" in own:
        return None, f"{name} carries a `replaces` set on the instance"
    fn = inspect.getattr_static(item, "replaces", _ABSENT)
    if fn is _ABSENT:
        return None, None
    kind = _trusted().get(fn)
    if kind is None:
        what = "a property" if isinstance(fn, property) else "its own"
        return None, f"{name} declares {what} `replaces`"
    if kind == "morph":
        if not _sdk_class(type(item)):
            return None, (f"{name} is a class of its own on the SDK's `{fn.__qualname__}`, whose methods it can "
                          "override")
        shadowed = sorted(k for k in own if _method(type(item), k))
        if shadowed:
            return None, f"{name} carries {', '.join(f'`{k}`' for k in shadowed)} set on the instance"
    return kind, None


def _method(cls, name: str) -> bool:
    """Whether `cls` defines `name` as a method (not a plain function held as a value)."""
    got = inspect.getattr_static(cls, name, None)
    if isinstance(got, (staticmethod, classmethod, property)):
        return True
    return isinstance(got, types.FunctionType) and "." in got.__qualname__


class Replacements:
    """One compile's replacements (the module's docstring)."""

    def __init__(self):
        self._of: dict[int, tuple] = {}  # item id -> (item, its pairs)
        self._judged: dict[int, tuple] = {}  # item id -> (item, its kind)
        self.untrusted: list[str] = []  # why each item judged is not the SDK's own, in words

    def admit(self, items) -> None:
        """Judges each item (`judge`): the timeline's, at indexing."""
        for it in items:
            self._judge(it)

    def _judge(self, item):
        got = self._judged.get(id(item))
        if got is not None and got[0] is item:
            return got[1]
        kind, fact = judge(item)
        self._judged[id(item)] = (item, kind)
        if fact is not None:
            self.untrusted.append(fact)
        return kind

    def of(self, item) -> tuple:
        """`item`'s `(handle, source)` pairs, resolved at the first ask and frozen. An error
        raised resolving them is raised again at the next ask (nothing is kept)."""
        got = self._of.get(id(item))
        if got is not None and got[0] is item:
            return got[1]
        kind = self._judge(item)
        if kind == "none":
            pairs = ()
        elif kind == "group":
            pairs = tuple(p for a in list(item.animations) for p in self.of(a))
        elif kind == "morph":
            fn = inspect.getattr_static(type(item), "replaces")
            pairs = tuple(tuple(p) for p in fn(item))
        else:
            declared = getattr(item, "replaces", None)
            pairs = () if declared is None else tuple(tuple(p) for p in declared())
        self._of[id(item)] = (item, pairs)
        return pairs


def active():
    """The table of the compile running now (`compile.wire`), or None outside one."""
    return _ACTIVE.get()


def of(item) -> tuple:
    """`item`'s pairs from the compile running now (`Replacements.of`); outside one, its own
    `replaces()` read now."""
    table = _ACTIVE.get()
    if table is not None:
        return table.of(item)
    return tuple(tuple(p) for p in item.replaces())


__all__ = ["TRUSTED", "Replacements", "active", "judge", "of"]
