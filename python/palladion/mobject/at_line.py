"""A line after a play. What a script does to an object there happens at that moment: it is the play of no
length that makes the same change, added to the scene as if the author had written it.

The method an author calls runs until it is about to write what the film holds (`handle._guard_edit`
stops it there), so one that only reads, or makes something new, answers as ever; else `change` gives the
animation that makes the same change, and the scene plays it. An object the film does not hold is simply
edited. What the package does to objects inside its own functions is no line of the author's."""

from __future__ import annotations

import contextlib
import functools
import sys
import types
import weakref

from palladion.expr import _internal
from palladion.ir.diagnostics import DiagnosticError

from . import plain_reads
from .stepping import TRACING

_HELD = None  # while an author's call runs: the ids of what the film holds of its object
# What changes the members of a group, or their order.
_MEMBERS = {"add", "insert", "remove", "add_to_back", "sort", "shuffle", "invert", "sort_submobjects", "shuffle_submobjects",
            "replace_submobject", "submobjects", "add_background_rectangle", "add_key_value_pair"}
_MEMBER_ITEMS = {"__setitem__", "__delitem__"}
# What sizes an object by its own `scale`.
_SIZES = {"width", "height", "depth", "set_width", "set_height", "set_depth", "rescale_to_fit", "scale_to_fit_width",
          "scale_to_fit_height", "scale_to_fit_depth", "match_dim_size", "match_width", "match_height", "match_depth",
          "replace", "surround", "set"}
_READS = ("_", "get_", "has_", "is_", "throw_")
IN_PLACE = {"__iadd__", "__isub__", "__imul__", "__itruediv__", "__ifloordiv__", "__imod__", "__ipow__"}
_INSTALLED: weakref.WeakSet = weakref.WeakSet()  # the classes `install` has been through
_NOTHING = {"insert", "shuffle", "invert", "shuffle_submobjects"}  # Manim's give None


class _Stop(BaseException):
    """The call under way is about to write what the film holds."""


def script():
    """The script state (`timeline.script_state`) of the scene whose play came before this line, or None:
    before a play, and in the package's own work."""
    from .handle import _QUIET

    state = plain_reads.HOOK[0]
    if (state is None or plain_reads._OFF or plain_reads._IN_CALL or _QUIET[0] or TRACING.traces or not state.plays
            or state._scene() is None):
        return None
    return state


def now(handle):
    """`handle` as the plays before this line leave it: what is never a value of progress, its order and
    whether it is shown, is read from there."""
    state = script()
    return handle if state is None else state.state(handle)


def plays(handle, item) -> bool:
    """Whether the film holds `handle` at this line, where `item()` is then played in place of an edit of it."""
    state = script()
    if state is None or _HELD is not None or "_real" in vars(handle) or state.holds(handle) is None:
        return False
    state._scene()._at_line(item())
    return True


def stop(handle=None) -> None:
    """Asked before a write of `handle`'s base, and (without it) where the film is found to hold what is written."""
    if _HELD is not None and (handle is None or id(handle) in _HELD):
        raise _Stop


def regrouping(group):
    """Around an author's edit of `group`'s members."""
    state = script()
    if state is None or "_real" in group.__dict__:
        return contextlib.nullcontext()
    from palladion.timeline.regroup import Regrouping

    return Regrouping(state, group)


def _made_at_line(fn, name: str, *, setter: bool = False):
    @functools.wraps(fn)
    def edit(self, *args, **kwargs):
        global _HELD
        if plain_reads.HOOK[0] is None or _HELD is not None or "_real" in self.__dict__ or \
                _internal(sys._getframe(1).f_code.co_filename) or (state := script()) is None or \
                (held := state.holds(self)) is None:
            return fn(self, *args, **kwargs)
        if (name in _MEMBERS or name in ("__iadd__", "__isub__") and self.node is None) and not self._owns_members() \
                or name in _MEMBER_ITEMS:
            with regrouping(self):
                return fn(self, *args, **kwargs)
        _HELD = held
        try:
            return fn(self, *args, **kwargs)
        except _Stop:
            pass
        finally:
            _HELD = None
        made = change(self, name, args, kwargs, setter=setter)
        if isinstance(made, Regrouped):
            made.play(state._scene())
        elif made is not None:
            state._scene()._at_line(made)
        return None if setter or name in _NOTHING else self

    edit.__code__ = edit.__code__.replace(co_name=fn.__code__.co_name)  # read as the author's method
    return edit


def install(cls) -> None:
    """Has the methods of `cls`, a class of objects, act at their line: those the package defines, in it and in
    what it is made from."""
    for base in cls.__mro__:
        if base in _INSTALLED:
            continue
        _INSTALLED.add(base)
        for name, fn in list(base.__dict__.items()):
            if isinstance(fn, property):
                if fn.fset is not None and not name.startswith("_") and _internal(fn.fset.__code__.co_filename):
                    setattr(base, name, property(fn.fget, _made_at_line(fn.fset, name, setter=True), fn.fdel, fn.__doc__))
            elif isinstance(fn, types.FunctionType) and (name in IN_PLACE | _MEMBER_ITEMS or not name.startswith(_READS)) and \
                    not getattr(fn, "plain_read", False) and _internal(fn.__code__.co_filename):
                setattr(base, name, _made_at_line(fn, name))


def change(handle, name: str, args=(), kwargs=None, *, setter: bool = False):
    """The item of no length that makes the change `handle.<name>(*args, **kwargs)` (`setter`:
    `handle.<name> = args[0]`) makes, or None where it changes nothing."""
    from .animate import POINTWISE_FORMS, scales_plainly

    kwargs = kwargs or {}
    if (made := _NAMED.get(name)) is not None and (item := made(handle, *args, **kwargs)) is not None:
        return item
    refused = None
    if name not in _SIZES or scales_plainly(handle):  # an arrow sized keeps its tips
        chain = handle.animate(run_time=0)
        try:
            chain = chain.set(**{name: args[0]}) if setter else getattr(chain, name)(*args, **kwargs)
            if not _leans(chain):
                return chain
        except (NotImplementedError, TypeError, DiagnosticError) as e:
            refused = e
    if name in _MEMBERS and handle._owns_members():
        from palladion.timeline.regroup import refuse_owner

        refuse_owner(handle, handle)
    try:
        return _worked_out(handle, name, args, kwargs, setter)
    except _Unheld:
        if name in POINTWISE_FORMS:  # a text's letters, which its outlines' warp bends
            from palladion import animation

            return getattr(animation, POINTWISE_FORMS[name])(args[0], handle, run_time=0, **kwargs)
        raise refused or NotImplementedError(
            f"{name}(...) of {handle!r} after a play changes what no animation does: do it before the first play") from None


# -- a change no chain records ------------------------------------------------------------------
_PAINT = frozenset(("fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width"))
_IDENTITY = frozenset(("parent", "children", "key", "site", "_props", "_clips"))


class _Unheld(Exception):
    """No play holds the change."""


def _turned(real) -> bool:
    """Whether a play has turned `real`."""
    node = script().state(real).node
    return any(node.base(p) != real.node.base(p) for p in ("angle", "rotation"))


def _leans(chain) -> bool:
    """Whether the chain stretches along the scene's axes what stands turned, which no turn and size hold."""
    import numpy as np

    from palladion.expr import Expr

    from .frame import quaternion_matrix
    from .lowering import _composed

    state = script()
    for v in chain._views.views.values() if state is not None else ():
        if v._real.node is None or not any(op[0] == "affine" for op in v._ops):
            continue
        node = state.state(v._real).node
        A, angle = _composed(v)[0], node.base("angle")
        held = np.array([angle, *node.base("rotation"), *node.base("scale")], dtype=object)
        if A.dtype == object or any(isinstance(x, Expr) for x in held):
            continue
        angle, held = float(angle), held.astype(float)
        c, s = np.cos(angle), np.sin(angle)
        turned = quaternion_matrix(held[1:5]) @ [[c, -s, 0.], [s, c, 0.], [0., 0., 1.]]
        square, held_so = A.T @ A, (A @ turned @ np.diag(held[5:]))
        if np.abs(square - square[0, 0] * np.eye(3)).max() < 1e-9:
            continue  # it turns and sizes evenly
        square = held_so.T @ held_so
        if _turned(v._real) or np.abs(square - np.diag(np.diag(square))).max() > 1e-9 * max(1., np.abs(square).max()):
            return True
    return False


def _worked_out(h, name: str, args, kwargs, setter: bool):
    """The change as it comes out on a copy of `h` as it stands at this line: new paint, or a new shape in
    `h`'s place, and what joins its members. `_Unheld` where neither can hold it."""
    import numpy as np

    from palladion.morph.transform import Transform
    from palladion.timeline.animation import Parallel

    was, now = h.copy(), h.copy()
    families = [x.get_family() for x in (h, was, now)]
    if setter:
        setattr(now, name, args[0])
    else:
        getattr(now, name)(*args, **kwargs)
    ours = {id(b): real for real, b in zip(families[0], families[2], strict=True)}
    painted, shaped, joins = [], False, None
    for real, a, b in zip(*families):
        members = [ours.get(id(m), m) for m in b._submobjects]
        if [id(m) for m in members] != [id(m) for m in real._submobjects]:
            if real is not h or h._owns_members():
                from palladion.timeline.regroup import refuse_owner

                refuse_owner(real, real)
            joins = members
        if a.node is None:
            continue
        differs = _differs(a.node, b.node)
        if "shape" in differs and np.abs(np.asarray(b.node.base("rotation")[:2], dtype=float)).max() > 1e-9:
            raise NotImplementedError(
                f"{name}(...) gives {real!r} another shape while it stands turned out of its plane, after a play: do it "
                "before the first play, or turn it (`rotate`) after the change")
        if b.__dict__.get("_base_warp") is not a.__dict__.get("_base_warp"):  # a text, whose glyphs a warp bends
            raise _Unheld
        if differs - _PAINT - {"shape"}:
            raise _Unheld
        shaped = shaped or "shape" in differs
        if differs & _PAINT:
            painted.append(_repaint(real, b, differs))
    if shaped:
        now._submobjects = [m for m in now._submobjects if id(m) in ours]
        item = Transform(h, now, run_time=0)
        item._comes_out_as = [(real, b) for real, b in zip(families[0], families[2])]
    else:
        item = Parallel(*painted) if len(painted) > 1 else painted[0] if painted else None
    if joins is None:
        return item
    return Regrouped(item, h, joins, {k: v for k, v in vars(now).items() if k not in vars(was)})


class Regrouped:
    """What a line does where the change brings `h` new members (a line's tip): `item`, then the members, and
    the names `h` knows them by."""

    def __init__(self, item, h, members: list, names: dict):
        self.item, self.h, self.members, self.names = item, h, members, names

    def play(self, scene) -> None:
        if self.item is not None:
            scene._at_line(self.item)
        with regrouping(self.h):
            self.h.submobjects = self.members
        for name, v in self.names.items():
            if v is None or any(v is m for m in self.members):
                setattr(self.h, name, v)


def _differs(a, b) -> set:
    """What `b`, a copy of `a`'s node, no longer shares with it: its paint by name, "shape" for its points and
    its place, and any other attribute by name."""
    import numpy as np

    def same(x, y) -> bool:
        if isinstance(x, np.ndarray) or isinstance(y, np.ndarray):
            return np.shape(x) == np.shape(y) and bool(np.all(np.asarray(x) == np.asarray(y)))
        return x is y or type(x) is type(y) and bool(x == y)

    one, other = a.stated_properties(), b.stated_properties()
    out = {p if p in _PAINT else "shape" if p in ("translation", "rotation", "angle", "scale") else p
           for p in one.keys() | other.keys() if not same(one.get(p), other.get(p))}
    attrs = (vars(a).keys() | vars(b).keys()) - _IDENTITY
    out |= {"shape" if k in ("points", "verbs") else k for k in attrs
            if not k.startswith("_palladion") and not same(vars(a).get(k), vars(b).get(k))}
    return out if type(a) is type(b) else {"kind"}


def _repaint(real, now, props):
    """A chain that gives `real` the paint `props` of `now`. A text whose letters are not apart is painted whole."""
    from .lag import is_typeset

    whole = is_typeset(real) and real.__dict__.get("_glyphs") is None
    chain = real.animate(run_time=0)
    if fill := {k: getattr(now, f"get_fill_{k}")() for k in ("color", "opacity") if f"fill_{k}" in props}:
        chain = chain.set_fill(**fill, family=whole)
    if stroke := {k: getattr(now, f"get_stroke_{k}")() for k in ("color", "width", "opacity") if f"stroke_{k}" in props}:
        chain = chain.set_stroke(**stroke, family=whole)
    return chain


# -- the changes that are items of their own -------------------------------------------------------
def _set_value(h, value):
    from palladion.tex.numbers import DecimalNumber

    if isinstance(h, DecimalNumber):
        from palladion.tex.changing import ChangeDecimalToValue

        return ChangeDecimalToValue(h, value, run_time=0)


def _increment_value(h, delta_t=1):
    from palladion.tex.numbers import DecimalNumber, Integer

    if isinstance(h, DecimalNumber):
        shown = None if h.__dict__.get("_follow") is None else script().shown(h)
        shown = h.number if shown is None else shown
        return _set_value(h, (h._rounded(shown) if isinstance(h, Integer) else shown) + delta_t)


def _rotate(h, angle, axis=None, *, about_point=None, about_edge=None):
    """Out of the plane, which a chain does not turn."""
    import numpy as np

    if axis is None or np.abs(np.asarray(axis, dtype=float)[:2]).max() <= 1e-9:
        return None
    from palladion.animation import Rotate, Rotating

    if about_edge is None or about_point is not None:
        return Rotate(h, angle, axis, about_point, run_time=0)
    return Rotating(h, angle, axis, about_edge=about_edge, run_time=0)


def _rotate_about_origin(h, angle, axis=None):
    return _rotate(h, angle, axis, about_point=(0., 0., 0.))


def _become(h, mobject, match_height=False, match_width=False, match_depth=False, match_center=False, stretch=False):
    from palladion.morph.transform import Transform

    now = mobject.copy()
    for dim, (name, match) in enumerate((("width", match_width), ("height", match_height), ("depth", match_depth))):
        if match or stretch and getattr(now, name):
            now.rescale_to_fit(getattr(h, name), dim, stretch=stretch)
    if match_center:
        now.move_to(h.get_center())
    item = Transform(h, now, run_time=0)
    if h.node is not None and len(h.get_family()) == len(now.get_family()) == 1:
        item._comes_out_as = [(h, now)]
    return item


def _updaters(name: str):
    def item(h, *args, **kwargs):
        from palladion.animation import updaters

        made = getattr(updaters, name)(h, *args, **kwargs)
        if getattr(made, "call_updater", False) and updaters._takes_dt(made.update_function):
            made.call_updater = False  # the call at the line is a step of no time
        return made

    return item


_NAMED = {"become": _become, "set_value": _set_value, "increment_value": _increment_value, "rotate": _rotate,
          "rotate_about_origin": _rotate_about_origin, "add_updater": _updaters("AddUpdater"), "remove_updater": _updaters("RemoveUpdater"),
          "clear_updaters": _updaters("ClearUpdaters"), "suspend_updating": _updaters("SuspendUpdating"),
          "resume_updating": _updaters("ResumeUpdating")}
