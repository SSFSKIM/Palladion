"""A line after a play. What a script does to an object there happens at that moment: it is the play of no
length that makes the same change, added to the scene as if the author had written it.

The method an author calls runs until it is about to write what the film holds (`handle._guard_edit`
stops it there), so one that only reads, or makes something new, answers as ever; else `change` gives the
animation that makes the same change, and the scene plays it. An object the film does not hold is simply
edited. What the package does to objects inside its own functions is no line of the author's.

**A class made of parts** may give them names where it makes them (`self.bars = bars; self.add(bars)`), in any order: a method that
changes something runs again on a copy, and with the new members the object takes the names the copy knows them by, and no other.
One that makes another object and changes nothing of its own is marked `plain_read = True`, and so is one that acts at the line by
itself: what adds objects the author may already hold does so `with regrouping(self)`, as the copy would add copies of them."""

from __future__ import annotations

import contextlib
import functools
import sys
import types
import weakref
from dataclasses import dataclass

from palladion.core import LINEAR, PLACING
from palladion.expr import _internal
from palladion.ir.diagnostics import DiagnosticError

from . import plain_reads
from . import stepping as _stepping
from .stepping import CALL, TRACING
from .together import noted

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())

_HELD = None  # while an author's call runs: the ids of what the film holds of its object
# What changes the members of a group, or their order.
_MEMBERS = {"add", "insert", "remove", "add_to_back", "sort", "shuffle", "invert", "sort_submobjects", "shuffle_submobjects",
            "replace_submobject", "submobjects", "add_background_rectangle", "add_key_value_pair"}
_MEMBER_ITEMS = {"__setitem__", "__delitem__"}
# What sizes an object by its own `scale`.
_SIZES = {"width", "height", "depth", "set_width", "set_height", "set_depth", "rescale_to_fit", "scale_to_fit_width",
          "scale_to_fit_height", "scale_to_fit_depth", "match_dim_size", "match_width", "match_height", "match_depth",
          "replace", "surround", "set"}
_NO_EDITS = {"copy", "split", "length_over_dim", "point_from_proportion", "proportion_from_point",  # which change nothing,
             "attach_to", "detach"}  # or something else, by a line of their own (`rig.attached`)
_READS = ("_", "get_", "has_", "is_", "throw_")
IN_PLACE = {"__iadd__", "__isub__", "__imul__", "__itruediv__", "__ifloordiv__", "__imod__", "__ipow__"}
_INSTALLED: weakref.WeakSet = weakref.WeakSet()  # the classes `install` has been through
_STANDS = {"at_distance", "lay_flat", "lay_on", "stand_on", "move_to_distance", "fix_in_frame", "unfix_from_frame"}  # before the camera
_NOTHING = {"insert", "shuffle", "invert", "shuffle_submobjects"}  # Manim's give None


class _Stop(BaseException):
    """The call under way is about to write what the film holds."""


class FilmHolds(NotImplementedError):
    """Raised by `.animate` where what the film holds of an object is one from its first frame to its last, so a line
    after a play has no other way to change it (`change`)."""


def script():
    """The script state (`timeline.script_state`) of the scene whose play came before this line, or None:
    before a play, and in the package's own work."""
    from palladion.mobject.handle import _QUIET

    state = plain_reads.HOOK[0]
    if (state is None or plain_reads._OFF or _IN_CALL and CALL.get() is not None or _QUIET[0] or TRACING.traces
            or not state.plays or state._scene() is None):
        return None
    return state


def is_shadow(handle) -> bool:
    """Whether `handle` is a copy that answers a read, which stands for one of the author's."""
    state = plain_reads.HOOK[0]
    return state is not None and hasattr(state, "_is_shadow") and state._is_shadow(handle)


def now(handle, fact: str):
    """`handle` as the plays before this line leave it, to read from there what is no value of progress: its
    `z_index`, or whether it is `visible`."""
    state = script()
    if state is None:
        return handle
    handle = state.facts.members.name(handle, state.facts)
    state.facts.known(handle, fact)
    return state.state(handle)


def regarded(handle) -> list | None:
    """What is in `handle` where the author goes through it after a play that put another object in the place of something
    in it, or a line that gave it more; None where it is what it was. What is drawn as one keeps the parts it was given, by
    whatever stands for them."""
    state = script()
    if state is None or "_real" in vars(handle) or not state.facts.members.touches(handle):
        return None
    return state.facts.holds(handle) if handle.node is None else state.facts.members.given(handle, state.facts)


def family_asked(handle) -> list | None:
    """`handle.get_family()` where the author asks for it after such a play: `regarded`, at every depth."""
    if (state := script()) is None or "_real" in vars(handle) or not state.facts.members.touches(handle) or _internal(
            sys._getframe(2).f_code.co_filename):
        return None
    from .manim_math import remove_list_redundancies

    def its(x) -> list:
        return remove_list_redundancies([x, *(m for s in x.submobjects for m in its(s))])

    return its(state.facts.members.name(handle, state.facts))


def _family(h) -> list:
    """`h.get_family()` at this line: of what stands there now."""
    state = script()
    return h.get_family() if state is None else state.facts.family(h)


def plays(handle, item) -> bool:
    """Whether the film holds `handle` at this line, where `item()` is then played in place of an edit of it."""
    state = script()
    if state is None or _HELD is not None or "_real" in vars(handle) or state.holds(handle) is None:
        return False
    if isinstance(made := item(), Regrouped):
        made.play(state._scene())
    else:
        state._scene()._at_line(made)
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


def _edited(h, name: str, args, kwargs):
    """What `h.<name>(...)` changes."""
    return (args[0] if args else kwargs.get("mob", h)) if name == "put_at_tip" else h


def _caller():
    """The frame that called the method that asks, or set the attribute: past the `__setattr__` of its object."""
    frame = sys._getframe(2)
    while frame.f_code.co_name == "__setattr__":
        frame = frame.f_back
    return frame


def _made_at_line(fn, name: str, *, setter: bool = False):
    @functools.wraps(fn)
    def edit(self, *args, **kwargs):
        global _HELD
        if plain_reads.HOOK[0] is None or _HELD is not None or "_real" in self.__dict__ or \
                _internal(_caller().f_code.co_filename) or (state := script()) is None or \
                (held := state.holds(_edited(self, name, args, kwargs))) is None:
            return fn(self, *args, **kwargs)
        if (name in _MEMBERS or name in ("__iadd__", "__isub__") and self.node is None) and not self._owns_members() \
                or name in _MEMBER_ITEMS:
            with regrouping(self):
                if name == "remove":  # what stands there for one that a play replaced
                    args = tuple(m if any(m is x for x in self._submobjects) else
                                 state.facts.members.name(m, state.facts) for m in args)
                return fn(self, *args, **kwargs)
        _HELD, unread, names = held, None, _names(self)
        try:
            return fn(self, *args, **kwargs)
        except _Stop:
            pass
        except DiagnosticError as e:  # it reads what only the film knows, as the play does when it starts
            if e.code != "PLAY_READ_UNKNOWN" or name in _NO_EDITS:
                raise
            unread = e
        finally:
            _HELD = None
        for k in _names(self).keys() - names.keys():  # what the method said of itself up to there
            del vars(self)[k]
        vars(self).update(names)
        try:
            made = change(means := state.facts.members.name(self, state.facts), name, args, kwargs, setter=setter)
        except (NotImplementedError, TypeError, DiagnosticError) as e:
            if unread is None:
                _say_as_written(e, name)
                raise
            raise unread from None
        if unread is not None and _only_read(made):
            raise unread
        if isinstance(made, Regrouped):
            made.play(state._scene())
        elif made is not None:
            state._scene()._at_line(made, name)
        state.facts.edited(self, means, name)
        return None if setter or name in _NOTHING else self

    edit.__code__ = edit.__code__.replace(  # read as the author's method
        co_name=fn.__code__.co_name, co_qualname=fn.__code__.co_qualname)
    edit._at_line = name
    return edit


def _names(h) -> dict:
    """What `h` says of itself: its public names."""
    return {k: v for k, v in vars(h).items() if not k.startswith("_")}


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
            elif isinstance(fn, types.FunctionType) and name not in _NO_EDITS and \
                    (name in IN_PLACE | _MEMBER_ITEMS or not name.startswith(_READS)) and not getattr(fn, "plain_read", False) and _internal(fn.__code__.co_filename):
                setattr(base, name, _made_at_line(fn, name))


def _say_as_written(e: Exception, name: str) -> None:
    """Has a refusal of `.animate`, by which a line after a play makes its change, speak of that line."""
    if e.args and isinstance(e.args[0], str) and "`.animate" in e.args[0]:
        text = e.args[0].replace("`.animate.", "`.").replace(" under `.animate`", " after a play")
        e.args = (text.replace("`.animate`", f"`{name}(...)` after a play"), *e.args[1:])


def _only_read(made) -> bool:
    """Whether a call that made `made` (`change`) asked something and changed nothing: `axes.i2gc(x, graph)`."""
    if "_views" not in getattr(made, "__dict__", ()):
        return made is None
    return not made._layout_calls and not any(
        v._ops or v._paint or v._values or v.__dict__.get("_says") or v.__dict__.get("_cast_ends")
        or v.__dict__.get("_casts_become")
        for v in made._views.views.values())


def item_of(fn, args, kwargs):
    """The item that makes, at its place in a play, the change the call `fn(*args, **kwargs)` makes at a line
    (`animation.Do`); None where `fn` is no such method of an object, the scene or its camera's frame."""
    from palladion.animation.add import _Say
    from palladion.plot.camera import CameraFrame
    from palladion.timeline.scene import Scene

    from .handle import Mobject

    if (always := getattr(fn, "_always", None)) is not None:
        h, name = always
        made = always_item(h, name, args, kwargs)
    else:
        h, name = getattr(fn, "__self__", None), getattr(fn, "__name__", "")
        if isinstance(h, Scene) and name in Scene._LISTS:
            made = h._list_item(name, args)
        elif isinstance(h, CameraFrame) and callable(getattr(type(cut := h.animate(run_time=0)), name, None)):
            made = getattr(cut, name)(*args, **kwargs)
        elif isinstance(h, Mobject) and name in ("attach_to", "detach"):
            raise NotImplementedError(f"Do({name}) would have {h!r} go along with something, or not, inside a play, which begins only between plays: write "
                                      f"`x.{name}(...)` on a line of its own, and what is to go on after it in the next play")
        elif isinstance(h, Mobject) and name == "cut_by":
            from .cuts import line

            made = line(h, args, within=True, **(kwargs or {}))
        elif isinstance(h, Mobject) and hasattr(getattr(type(h), name, None), "_at_line"):
            made = change(h, name, args, kwargs) if name not in _MEMBERS or getattr(h, "LAYS_OUT", False) else Regrouped
        else:
            return None
    if made is Regrouped or isinstance(made, Regrouped):
        raise NotImplementedError(
            f"Do({name}) would change the members of {h!r} inside a play, which happens only between plays: write "
            f"`x.{name}(...)` on a line of its own, after the play it is to follow")
    if made is None:
        made = _Say(h)
    made.__dict__.update(_line=True, _written_as=f"Do({name})")
    return made


def change(handle, name: str, args=(), kwargs=None, *, setter: bool = False):
    """The item of no length that makes the change `handle.<name>(*args, **kwargs)` (`setter`:
    `handle.<name> = args[0]`) makes, or None where it changes nothing."""
    from .animate import POINTWISE_FORMS, scales_plainly

    kwargs = kwargs or {}
    if (own := getattr(handle, "_line_item", None)) is not None and (item := own(name, args, kwargs)) is not None:
        return item
    if name in getattr(handle, "_LIVE_WORDS", ()):  # an object given to it is followed, as before the first play
        args, kwargs = tuple(map(_live, args)), {k: _live(v) for k, v in kwargs.items()}
    if name not in _NOT_FOLLOWED and _follow_something((*args, *kwargs.values())):
        if (taken := _as_it_is(handle, (args, kwargs))) is None:
            return _followed(handle, name, args, kwargs, setter)
        args, kwargs = taken
    if (made := _NAMED.get(name)) is not None and (item := made(handle, *args, **kwargs)) is not None:
        return item
    if name in _MEMBERS and handle._owns_members() and not getattr(handle, "LAYS_OUT", False):
        return _grows(handle, name, args, kwargs)
    refused = None
    if name not in _SIZES or scales_plainly(handle):  # an arrow keeps its tips
        chain = handle.animate(run_time=0)
        try:
            chain = chain.set(**{name: args[0]}) if setter else getattr(chain, name)(*args, **kwargs)
            if _paints_what_follows(chain):
                return _followed(handle, name, args, kwargs, setter)
            if not (chain._ends_nodes and script() is not None and id(handle) in script().redrawn):  # its ends are not as made
                return chain
        except FilmHolds:
            raise
        except (NotImplementedError, TypeError, DiagnosticError) as e:
            refused = e
    try:
        return _worked_out(handle, name, args, kwargs, setter)
    except _Unheld:
        if name in POINTWISE_FORMS:  # a text's letters, which its outlines' warp bends
            from palladion import animation

            return getattr(animation, POINTWISE_FORMS[name])(args[0], handle, run_time=0, **kwargs)
        raise refused or NotImplementedError(
            f"{name}(...) of {handle!r} after a play changes what no animation does: do it before the first play") from None


# -- the parts of an object drawn as one ---------------------------------------------------------
def _grows(h, name: str, args, kwargs):
    """What gives `h`, an object drawn as one, more parts, or takes some of them out; None where it has them already, or
    has none of them."""
    from palladion.animation.add import Joins
    from palladion.animation.remove import Remove
    from palladion.timeline.regroup import above, refuse_owner

    from .membership import owner_of

    state = script()
    if state is None or name not in ("add", "insert", "add_to_back", "remove"):
        refuse_owner(h, h)
    facts, parts = state.facts, state.facts.members.given(h, state.facts)
    if name == "insert":
        index, new = (*args, *kwargs.values())
        args = (new,)
    its = [m for m in dict.fromkeys(args) if not getattr(m, "_VALUE", False)]
    had = lambda m: any(m is x for x in (*parts, *facts.members.members(h, facts)))
    if name == "remove":
        its = [m for m in its if had(m)]
        return Remove(*(now := [facts.members.name(m, facts) for m in its]), out_of=(h, *its, *now)) if its else None
    h._assert_valid_submobjects(its)
    if not (its := [m for m in its if not had(m)]):
        return None
    before = {"add": lambda: None, "add_to_back": lambda: next(iter(parts), None),
              "insert": lambda: next(iter(parts[index:]), None)}[name]()
    for m in its:
        owner = owner_of(m) if m.node is not None else facts.members.within.get(id(m))
        if owner is not None or not facts.seen.isdisjoint(map(id, m.get_family())):
            where = f"is or was a part of {owner!r}" if owner is not None else "was in the film before this line, by itself"
            raise DiagnosticError(
                "SCENE_EDIT_AFTER_PLAY", f"{h!r}.{name}: {m!r} {where}, and what draws an object holds it for the whole film. "
                f"Give it a copy, and take this one off: `y = x.copy()`, `{name}(y)`, `scene.remove(x)`", *_line())
    item = Joins(h, *its, before=before, shown=facts.on_stage(h))
    if item.introducer:  # what joins comes on in it, not by itself
        item._subjects_given = (next(g for g in reversed(above(h, facts.members)) if facts.on_stage(g)),)
    return item


def _line() -> tuple:
    from palladion.expr import call_site

    return call_site()


# -- a change no chain records ------------------------------------------------------------------
_PAINT = frozenset(("fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width"))
# What says which node it is, and beside which: each copy's is its own.
_IDENTITY = frozenset(("parent", "children", "key", "site", "piece", "_props", "_clips", "_goes_with"))


class _Unheld(Exception):
    """No play holds the change."""


def _worked_out(h, name: str, args, kwargs, setter: bool):
    """The change as it comes out on a copy of `h` as it stands at this line: new paint, or a new shape in
    `h`'s place, and what joins its members. `_Unheld` where neither can hold it."""
    import numpy as np

    from palladion.morph.transform import Transform
    from palladion.timeline.animation import Parallel, Sequential

    from .handle import _STROKE_FORM
    from .style import _FORMS, STROKE_FORMS

    was, now = (h.copy() if script() is None else script().copy_for(h, name) for _ in range(2))
    families, names = [_family(h), was.get_family(), now.get_family()], _names(now)
    if setter:
        setattr(now, name, args[0])
    else:
        getattr(now, name)(*args, **kwargs)
    ours = {id(b): real for real, b in zip(families[0], families[2], strict=True)}
    changes, of, inside, joins, painted = {}, dict(zip(map(id, families[0]), families[2])), {}, _joined(h, families, ours), []
    for real, a, b in zip(*families):
        one = inside.get(id(real), None if real.node is None and not real._owns_members() else real)
        inside.update((id(m), one) for m in real._submobjects if one is not None)  # drawn as one with its members
        if a.node is None:  # a group, whose paint is what it answers a read with
            if props := {k for k in _PAINT if not _same(a._style[k], b._style[k])}:
                painted.append((real, b, props))
            continue
        differs = _differs(a.node, b.node)
        if "shape" in differs and np.abs(np.asarray(b.node.base("rotation")[:2], dtype=float)).max() > 1e-9:
            raise NotImplementedError(
                f"{name}(...) gives {real!r} another shape while it stands turned out of its plane, after a play: do it "
                "before the first play, or turn it (`rotate`) after the change")
        if b.__dict__.get("_base_warp") is not a.__dict__.get("_base_warp"):  # a text, whose glyphs a warp bends
            raise _Unheld
        if form := next((n for n in STROKE_FORMS if _FORMS[n][0] in differs), None):
            raise NotImplementedError(f"{name}(...) gives {real!r} another {form} after a play: {_STROKE_FORM.format(form)}")
        if "kind" in differs:  # an arrow sized while its turn follows a value: its points go by it
            raise _no_binding(real, name)
        if differs - _PAINT - {"shape"}:
            raise _Unheld
        if differs:
            changes.setdefault(id(one), (one, []))[1].append((real, b, differs))
    items = []
    for one, its in changes.values():
        if not any("shape" in differs for *_, differs in its):
            painted += its
            continue
        new = of[id(one)]
        new._submobjects = [m for m in new._submobjects if id(m) in ours]
        items.append(item := Transform(one, new, run_time=0))
        item._comes_out_as = [(real, of[id(real)]) for real in _family(one)]
    item = Parallel(*items) if len(items) > 1 else items[0] if items else None
    if painted:  # by one item, which paints the whole of `h`
        painted = h.animate(run_time=0)._paint_each([real for real, *_ in painted], [_look(*x) for x in painted])
        item = painted if item is None else Sequential(item, painted)
    _found(item, h, name, args, kwargs, of=("look", "place") if items else ("look",))
    if joins is None:
        return item
    return Regrouped(item, h, joins, _named(now, names, ours, joins))


def _joined(h, families, ours: dict) -> list | None:
    """The members `h` has after an edit of its copy (`families`: its own, what it was and what it is), or None where they are
    those it had. `ours`: the author's objects by the ids of their copies."""
    joins = None
    for real, _, b in zip(*families):
        members, had = [ours.get(id(m), m) for m in b._submobjects], regarded(real)
        if [id(m) for m in members] != [id(m) for m in (real._submobjects if had is None else had)]:
            if real is not h or h._owns_members():
                from palladion.timeline.regroup import refuse_owner

                refuse_owner(real, real)
            joins = members
    return joins


def _named(now, had: dict, ours: dict, joins: list) -> dict:
    """The names an edit of the copy `now` gave to members of it, or took from them (`had`: its names before)."""
    from .handle import Mobject

    inside = {id(m) for j in joins for m in j.get_family()}

    def member(v):
        """`v`, what a copy says is a member, as the object itself may say it; `_Unheld` where it isn't one."""
        v = ours.get(id(v), v)
        if not isinstance(v, Mobject) or id(v) not in inside:
            raise _Unheld
        return v

    out = {}
    for k, v in _names(now).items():
        if k in had and v is had[k]:
            continue
        try:
            out[k] = _each(v, member)
        except _Unheld:
            pass
    return out


def _each(v, f):
    """`v`, a name's value, with `f` of each object in it."""
    if type(v) in (list, tuple) and v:
        return type(v)(_each(x, f) for x in v)
    if type(v) is dict and v:
        return {k: _each(x, f) for k, x in v.items()}
    return v if v is None else f(v)


# -- a value from here on --------------------------------------------------------------------------
_NOT_FOLLOWED = {"visible", "z_index", "set_z_index", "add_updater", "remove_updater", "become", "set_order", "cut_by", "attach_to",
                 "detach"} | _MEMBERS | _STANDS
_CASTS = {"set_shadow", "set_glow", "set_blur"}


def _follow_something(args) -> bool:
    """Whether an argument is a value that changes with the film, or holds one, or is an object as it stands at every
    moment (`dot.live`)."""
    from palladion.expr.containers import expressions
    from palladion.timeline.composition import _reads_live

    from .animate import _LiveView

    return any(isinstance(a, _LiveView) for a in args) or _reads_live(expressions(list(args), []))


def _live(v):
    from .handle import Mobject

    return v.live if isinstance(v, Mobject) and not v._VALUE else v


def _as_it_is(h, given):
    """`given`, a call's arguments, where one is worked out from `h` itself (`t.set_value(t.get_value() + 1)`), which
    is then changed from what it is at this line and follows nothing; else None."""
    from dataclasses import replace

    from palladion import expr as X
    from palladion.core.nodes import ReadTarget
    from palladion.expr.containers import expressions, mapped

    from palladion.paint.node import parts_below

    mine = {id(n) for m in h.get_family() if m.node is not None for n in (m.node, *parts_below(m.node))}
    exprs = expressions(given, [])
    if not any(e.op == X.Op.Read and id(getattr(e.owner, "node", None)) in mine for x in exprs for e in X.leaves(x)):
        return None

    def at_the_line(e):
        if e.op == X.Op.Read and isinstance(e.owner, ReadTarget) and not e.owner.captured:
            return X.read(replace(e.owner, captured=True))

    return mapped(given, {id(x): y for x, y in zip(exprs, X.replace_leaves(tuple(exprs), at_the_line))})


def _paints_what_follows(chain) -> bool:
    """Whether the chain gives a paint to what has one that follows a value now."""
    from palladion.paint.node import Part
    from palladion.timeline.compile import _follows

    state = script()
    for v in chain._views.views.values():
        if v._real.node is None:
            continue
        node = (v._real if state is None else state.state(v._real)).node
        if node is None:  # a play made a group of it
            continue
        kept = v._kept_in()
        if any(_follows(node, kept.get(p, p)) for p in v._paint if p in _PAINT) or kept and any(_follows(node, p) for p in v._values):
            return True
        below = [n for n, *_ in v.__dict__.get("_cast_ends", {}).values() if isinstance(n, Part)]
        if any(_follows(n if state is None else state.inner(v._real, n), "value") for n in below):
            return True
    return False


def _placed_by(values) -> list:
    """The nodes whose places `values` read: of objects, and in expressions."""
    import numpy as np

    from palladion import expr as X

    from .handle import Mobject
    from .inside import place_read

    out, stack = [], list(values)
    while stack:
        v = stack.pop()
        if isinstance(v, (list, tuple, np.ndarray)):
            stack.extend(v)
        elif isinstance(v, Mobject):
            out += [m.node for m in v.get_family() if m.node is not None]
        elif isinstance(v, X.Expr):
            out += [r.node for e in X.leaves(v) if (r := place_read(e)) is not None]
    return out


def _turned_holders(h, state, by) -> list:
    """The outermost layers that hold what draws `h`, where one stands elsewhere than in the scene's own place or holds what
    the values `by` go by too."""
    import numpy as np

    from .inside import _within
    from .membership import owner_of, scene_affine
    from .owner import LayoutOwner

    out, family = {}, _family(h)
    ours, reads = {id(m) for m in family}, _placed_by(by)
    for m in family:
        above = [m] if m.node is not None and id(owner_of(m)) not in ours else []  # else it goes with what holds it in `h`
        while above and (o := owner_of(above[-1])) is not None:
            above.append(o)
        if len(above) < 2 or id(above[-1]) in out or any(isinstance(o, LayoutOwner) for o in above):
            continue
        A, b = scene_affine(m)
        still = A.dtype != object and np.asarray(b).dtype != object and np.allclose(A, np.eye(3)) and np.allclose(b, 0.)
        if not still or any(_within(n, above[-1].node) for n in reads) or state is not None and any(
                id(o) in state.memo for o in above[1:]):  # as made, or by a play since
            out[id(above[-1])] = above[-1]
    return list(out.values())


def always_item(handle, name: str, args, kwargs):
    """What `handle.always.<name>(...)` does at a line after a play."""
    from palladion.mobject.handle import Mobject

    values = (*args, *kwargs.values())
    follows = _follow_something(values) or any(isinstance(m, Mobject) for v in values for m in (
        v if isinstance(v, (list, tuple)) else (v,)))
    return _followed(handle, name, args, kwargs, False, always=True) if follows else change(handle, name, args, kwargs)


def _followed(h, name: str, args, kwargs, setter: bool, always: bool = False):
    """The edit made on a copy of `h` as it stands at this line, as before the first play: what the copy goes by
    after it, `h` goes by from here on."""
    from dataclasses import replace

    from palladion import expr as X
    from palladion.animation.follows import Follows, From
    from palladion.core.nodes import ReadTarget
    from palladion.core.properties import PLACING
    from palladion.mobject import membership
    from palladion.paint.node import Part, alike, parts_below
    from palladion.tex.changing import ChangeDecimalToValue
    from palladion.tex.numbers import DecimalNumber
    from palladion.timeline.mapped import _apart, _numbers, _Some
    from palladion.timeline.presence import _subtree
    from palladion.timeline.view import replace_reads

    from .animate import NODE_ONLY
    from .inside import placed, reading
    from .spin import lie_flat

    if name == "set_value" and isinstance(h, DecimalNumber):  # it goes by its tracker
        h = h.value_tracker or ChangeDecimalToValue(h, h.number, run_time=0).tracker
    for x in _family(h):
        lie_flat(x, False)
    state = script()
    if {name, *kwargs} & {"emission", "emission_strength"}:
        from palladion.three_d.emission import apart, surfaces

        for s in surfaces(h):
            apart(s.node, type(s).__name__)
    if name == "pointwise_become_partial" and h.node is not None:
        from palladion.three_d.lines import divide

        divide(h.node)
    if state is not None:
        for m in h.get_family():
            if m.node is not None and parts_below(m.node):  # the copies below have these values too
                alike(state.touch(m).node, m.node)
    if name in _CASTS:  # what it casts lies beside it, and a chain makes that
        chain = getattr(h.animate(run_time=0), name)(*args, **kwargs)
        ends = [x for v in chain._views.views.values() for x in v.__dict__.get("_cast_ends", {}).values()]
        now = h.copy() if state is None else state.copy_for(h, name)
        getattr(now, name)(*args, **kwargs)
        item = Follows(h, [(h, n, prop, value, n.base(prop)) for n, prop, value in ends], now,
                       list(zip(_family(h), now.get_family())), name)
        item._read_at_line = name
        return item

    def copies(of):
        return [of.copy() if state is None else state.copy_for(of, name, placing=True) for _ in range(3)]

    was, now, moved = copies(h)
    holders = _turned_holders(h, state, (*args, *kwargs.values()))
    # the axes on which it is not known here where it stands, and those of them on which it goes by that
    unknown, kept = tuple(state.unplaced(h)) if state is not None and h.node is not None else (), ()
    if unknown:
        moved.node.translation = tuple(v + float(i in unknown) for i, v in enumerate(was.node.base("translation")))
    edited = [now, moved][:1 + bool(unknown)]
    families, names = [_family(h), was.get_family(), now.get_family()], _names(now)
    if len({len(f) for f in families}) > 1:  # it took a shape of other parts than its own
        raise NotImplementedError(
            f"{name}(...) gives {h!r} a value to go by from this line on, and an earlier play left it drawn as a shape "
            "of other parts: write ReplacementTransform(x, y) for that play, and give y the value")
    inside, held, beside = families, [], []
    if holders:  # what it goes by is said in what holds it: of copies in copies of that, where `now` lies in the scene alone
        from .collection import Group

        aside = Group(*holders, h)  # the holders first: a member is then copied in its place there
        framed = copies(aside)
        for m in (h, *holders):
            m._parents.pop(id(aside), None)
        if unknown:
            was, _, moved = (x._submobjects[-1] for x in framed)
            moved.node.translation = tuple(v + float(i in unknown) for i, v in enumerate(was.node.base("translation")))
            edited.append(moved)
        edited.append(framed[1]._submobjects[-1])
        inside = [families[0], *(x._submobjects[-1].get_family() for x in framed[:2])]
        beside = [xs for its in zip(holders, *(x._submobjects[:-1] for x in framed), strict=True)
                  for xs in zip(*(x.get_family() for x in its), strict=True)]
        held = [zip(*(_subtree(x.node) for x in its), strict=True)
                for its in zip(holders, *(x._submobjects[:-1] for x in framed), strict=True)]
    for x in edited:
        if setter:
            setattr(x, name, args[0])
        else:
            getattr(x.always if always else x, name)(*args, **kwargs)
    # What a figure draws goes by values of its own, which each copy has again: placed as a whole, it is its own node that goes by the value.
    figures = [x for x in families[0] if getattr(x, "_SAYS_ITS_SHAPE", False)] if name in NODE_ONLY else []
    drawn = {id(m) for x in figures for m in x.get_family()} - {*map(id, figures)}
    for a, b in zip(*families[1:], strict=True) if holders else ():
        if a.node is not None:
            _hold_points(a, b, h, name)
    pairs, seen = [], set()
    for real, a, b in zip(*inside, strict=True):
        if real.node is None or id(real) in drawn:
            continue
        if any(real is x for x in figures):
            pairs.append((real, real.node, a.node, b.node))
            continue
        trees = [_subtree(x.node) for x in (real, a, b)]
        if len({len(t) for t in trees}) > 1:
            raise _no_binding(h, name)
        _hold_points(a, b, h, name)
        pairs += [(real, *ns) for ns in zip(*trees, strict=True) if id(ns[0]) not in seen]
        seen.update(map(id, trees[0]))
    of = {id(b): real for real, b in zip(families[0], families[2])}
    joins = _joined(h, families, of)
    ours = {id(n): r for r, *its in (*(p[1:] for p in pairs), *(p for tree in held for p in tree)) for n in its}
    if joins is not None and (bound := next((m for j in joins if id(j) not in {id(real) for real in families[0]}
                                             for m in j.get_family() if _goes_by(m.node, ours)), None)) is not None:
        raise NotImplementedError(f"{name}(...) gives {h!r} a new member that follows it, {bound!r}, after a play: do it before the "
                                  "first play")
    if unknown:
        _hold_points(was, moved, h, name)
        ours[id(moved.node)] = h.node

    maps: dict = {}
    whom = {id(b): real for real, *its in (*zip(*families, strict=True), *zip(*inside, strict=True), *beside) for b in its}

    def own(e):  # what the copy reads of itself, `h` reads of itself
        if e.op == X.Op.Read and isinstance(e.owner, ReadTarget) and (
                id(e.owner.node) in ours or id(e.owner.frame) in ours):
            r = e.owner
            whose = {k: whom.get(id(v), v) for k in ("role", "holds") if (v := getattr(r, k, None)) is not None}
            return X.read(replace(r, node=ours.get(id(r.node), r.node), frame=ours.get(id(r.frame), r.frame), **whose))

    def goes_by(node, prop) -> tuple:
        v = node.base(prop)
        v = tuple(v) if isinstance(v, tuple) else (v,)
        if holders and prop in PLACING and any(isinstance(x, X.Expr) for x in v):  # of another part of what holds it, in that
            v = X.replace_leaves(v, reading(node, maps, lambda n: ours.get(id(n), n)))
        return X.replace_leaves(v, own) if any(isinstance(x, X.Expr) for x in v) else v

    def as_said(x, y) -> bool:
        return _same(x, y) or isinstance(x, tuple) and isinstance(y, tuple) and len(x) == len(y) and _says_same(*(
            X.replace_leaves(v, own) if any(isinstance(e, X.Expr) for e in v) else v for v in (x, y)))

    sets = []
    for owner, real, a, b in pairs:
        if type(a) is not type(b) or any(not as_said(vars(a).get(k), vars(b).get(k))
                                         for k in (vars(a).keys() | vars(b).keys()) - _IDENTITY if not k.startswith("_palladion")):
            raise _no_binding(h, name)
        its = [(owner, real, prop, other) for prop in a.stated_properties().keys() | b.stated_properties().keys()
               if not _same(was := goes_by(a, prop), other := goes_by(b, prop)) and not (prop in LINEAR and _rounded(was, other))
               and not (real is not h.node and _says_same(was, other))]
        had = {prop: goes_by(a, prop) for prop in PLACING} if its and hasattr(type(a), "translation") else {}
        sets += [(*x, had) for x in its]
    if unknown:
        some, place = _Some(0), was.node.base("translation")
        at, other = (_numbers(goes_by(x.node, "translation"), some.leaf) for x in (now, moved))
        kept = [i for i in unknown if _apart(at, other)[i]]
        sets = [(owner, real, prop, tuple(From(v - place[i]) if real is h.node and prop == "translation" and i in kept
                                          else v for i, v in enumerate(value)), had) for owner, real, prop, value, had in sets]
    name = f"{'always.' if always else ''}{name}"
    item = Follows(h, sets, now, list(zip(families[0], families[2])), name)
    item._unknown, item._unplaced, item._figures = unknown, kept, figures
    if membership.HELD[0]:
        item._held = {id(m.node): so for m in families[0] if m.node is not None and (so := membership.lies_in_hand(m)) is not None}
    if holders:
        in_it = {id(m): reading(n, maps, lambda n: ours.get(id(n), n)) for now_, there in zip(families[2], inside[2], strict=True)
                 if now_.node is not None for m, n in zip(_subtree(now_.node), _subtree(there.node), strict=True)}
        for m in families[2]:  # what is read from here on goes with the layer too
            if m.node is not None:
                replace_reads(m.node, of_node=lambda n: in_it[id(n)], among=placed)
        item._over_others = frozenset(id(real.node) for real, a, _ in zip(*inside, strict=True)
                                      if real.node is not None and not _same_points(real, a))
    for real, a, b in zip(*families, strict=True):
        if notes := vars(b).get("_follows", ())[len(vars(a).get("_follows", ())):]:
            if real.node is None:
                vars(real)["_follows"] = (*vars(real).get("_follows", ()), *notes)
            else:
                item._notes[id(real.node)] = notes
                noted(real.node, notes)
    item = _found(item, h, name, (), {}, of=("look" if prop in _PAINT or isinstance(n, Part) else "place" for _, n, prop, *_ in sets))
    return item if joins is None else Regrouped(item if sets else None, h, joins, _named(now, names, of, joins))


def _goes_by(node, others: dict) -> bool:
    """Whether what `node` is or draws reads one of `others`, by the ids of the nodes."""
    from palladion import expr as X
    from palladion.timeline.presence import _read_targets, _stated_exprs

    if node is None:
        return False
    exprs = [e for e in _stated_exprs(node) if isinstance(e, X.Expr)]
    return any(id(r.node) in others for r in _read_targets(exprs))


def _hold_points(a, b, h, name: str) -> None:
    """Has `b`, an edited copy of `a`, stand where it does by its node, over `a`'s own points: an edit moves the
    points by whatever in it follows nothing, and stands them about their middle to turn by a value. Nothing where
    they are no image of `a`'s that a node's transform holds."""
    import numpy as np

    from palladion.paint.node import lie, lies
    from palladion.timeline.mapped import _numbers, _Some

    from .frame import add, affine_vector, carried, even, leans, linear_of, matmul3, matrix_quaternion, mul, multiplied, numbers

    P, Q = a.__dict__.get("_pts"), b.__dict__.get("_pts")
    if P is None or Q is None or P.shape != Q.shape or not len(P) or _same(P, Q) or not numbers(a.node):
        return
    found = []
    for seed in (1, 2) if object in (P.dtype, Q.dtype) else (1,):  # points of values: what holds whatever they are
        some = _Some(seed)
        drawn, new = (_numbers(list(X.reshape(-1)), some.leaf).reshape(-1, 3) if X.dtype == object else X for X in (P, Q))
        found.append(_alike_under(drawn @ linear_of(a.node).T, new, 1e-9 * max(1.0, float(np.abs(new).max()))))
    if None in found or any(np.abs(np.subtract(x, y)).max() > 1e-9 for x, y in zip(found[0], found[-1])):
        return
    k, turn, by = found[0]
    node, was = b.node, a.node  # `b` draws `Q`, that is `k turn (was's own turn and size) P + by`, under its node
    (*first, s), angle = was.base("rotation"), was.base("angle")
    (*q, w), own = node.base("rotation"), node.base("angle")
    flat = not np.any(first) and abs(turn[2, 2] - 1.0) < 1e-12
    spin = float(np.arctan2(turn[1, 0], turn[0, 0])) + angle if flat else 0.0
    L = linear_of(node)
    place = tuple(add(x, y) for x, y in zip(node.base("translation"), affine_vector(L, by, (0.0, 0.0, 0.0))))
    b._pts, node.verbs, node.points = P, was.verbs, was.points
    lie(node, lies(was))
    if leans(was.base("skew")) or not (flat and spin == 0) and not even(node):
        node.translation = place
        node.rotation, node.angle, node.skew, node.scale = carried(
            *(was.base(prop) for prop in LINEAR), matmul3(L, k * turn), turn=add(own, spin - angle))
        return
    node.translation, node.scale = place, tuple(mul(k * x, y) for x, y in zip(was.base("scale"), node.base("scale")))
    if flat:
        node.angle = add(own, spin)
    else:
        from palladion.expr import cos, sin

        half = mul(0.5, own)
        node.rotation = tuple(multiplied(multiplied((*q, w), (0.0, 0.0, sin(half), cos(half))),
                                         multiplied(matrix_quaternion(turn), (*first, s))))
        node.angle = angle


def _alike_under(X, Y, near: float):
    """`(k, turn, by)` with `Y = k turn X + by`, the turn one about OUT where that will do; None where there is none."""
    import numpy as np

    x, y = X - X.mean(axis=0), Y - Y.mean(axis=0)

    def given(k, turn):
        by = Y - k * X @ turn.T
        return (k, turn, by.mean(axis=0)) if np.ptp(by, axis=0).max() <= near else None

    if (moved := given(1.0, np.identity(3))) is not None:
        return moved
    flat = [m[:, :2] @ [1.0, 1j] for m in (x, y)]
    z = np.vdot(flat[0], flat[1]) / (np.vdot(flat[0], flat[0]).real or 1.0)
    if abs(z) > 0:
        c, s = z.real / abs(z), z.imag / abs(z)
        if (turned := given(float(abs(z)), np.array([[c, -s, 0.0], [s, c, 0.0], [0.0, 0.0, 1.0]]))) is not None:
            return turned
    u, sizes, v = np.linalg.svd(y.T @ x)
    turn = u @ np.diag([1.0, 1.0, np.sign(np.linalg.det(u @ v))]) @ v
    return given(float(np.sum(y * (x @ turn.T)) / (np.sum(x * x) or 1.0)), turn)


def _no_binding(h, name: str):
    from palladion.shader.effects import _Shader

    if isinstance(h, _Shader):
        return NotImplementedError(
            f"{name}(...) on a line after a play gives a field of {h!r} a number, and here it is given a value that goes on "
            "changing. To go by so much from where it is, `x.animate(run_time=0).set(amount=x.amount + .1)`. To follow a value, "
            "give it that where it is made, `amount=v.value` with a `v = P.ValueTracker(...)`, and here change `v`")
    return NotImplementedError(
        f"{name}(...) gives the shape of {h!r} a value to follow after a play, and only a shape made so follows one: "
        "make it so before the first play, and show it here (`x.visible = False` there, `x.visible = True` here)")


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
        state = scene._script
        vars(self.h).update(self.names)
        if state.shadowed(self.h):
            there = state.state(self.h)
            vars(there).update((name, _each(v, state.touch)) for name, v in self.names.items())


def _same(x, y) -> bool:
    """Whether two values are one: of what follows something, the same expression."""
    import numpy as np

    from palladion.core import PaintUse
    from palladion.expr import Expr
    from palladion.paint.node import whole

    if isinstance(x, np.ndarray) or isinstance(y, np.ndarray):
        x, y = np.asarray(x), np.asarray(y)
        return x.shape == y.shape and (all(map(_same, x.flat, y.flat)) if object in (x.dtype, y.dtype) else np.array_equal(x, y))
    if isinstance(x, tuple) and isinstance(y, tuple):
        return len(x) == len(y) and all(map(_same, x, y))
    if isinstance(x, PaintUse) and isinstance(y, PaintUse):  # gradients, each with nodes of its own
        ours, theirs = whole(x.node) or [x.node], whole(y.node) or [y.node]
        return x.unit == y.unit and _same_place(x.place, y.place) and len(ours) == len(theirs) and not any(
            map(_differs, ours, theirs))
    return x is y or type(x) is type(y) and not isinstance(x, Expr) and bool(x == y)


def _says_same(x: tuple, y: tuple) -> bool:
    """Whether two values are written alike, of the same reads: what copies of a layer go by in it is written for each anew."""
    from palladion.core.nodes import ReadTarget
    from palladion.expr import Expr

    seen, stack = set(), [*zip(x, y, strict=True)]
    while stack:
        a, b = stack.pop()
        if a is b or (id(a), id(b)) in seen:
            continue
        seen.add((id(a), id(b)))
        if not isinstance(a, Expr) or not isinstance(b, Expr):
            if isinstance(a, Expr) or isinstance(b, Expr) or not _same(a, b):
                return False
            continue
        if (a.op, a.value, a.index, len(a.args)) != (b.op, b.value, b.index, len(b.args)):
            return False
        one, other = (e.owner._key() if isinstance(e.owner, ReadTarget) else e.owner for e in (a, b))
        if one is not other and one != other:
            return False
        stack.extend(zip(a.args, b.args))
    return True


def _same_points(x, y) -> bool:
    import numpy as np

    P, Q = x.__dict__.get("_pts"), y.__dict__.get("_pts")
    if P is None or Q is None:
        return P is Q
    return P is Q or P.shape == Q.shape and (all(map(_same, P.flat, Q.flat)) if object in (P.dtype, Q.dtype) else np.allclose(
        P, Q, rtol=0., atol=1e-12))


def _rounded(x, y) -> bool:
    """Whether two values of numbers are apart by rounding alone: a leaning thing's turn and lean are worked out anew."""
    return all(isinstance(v, float) for v in (*x, *y)) and all(abs(a - b) <= 1e-12 * max(1., abs(a)) for a, b in zip(x, y))


def _same_place(x, y) -> bool:
    from palladion.paint.node import InScene, OnShape

    if isinstance(x, OnShape | None) and isinstance(y, OnShape | None):  # each went with its shape
        return True
    if isinstance(x, InScene) and isinstance(y, InScene):
        return x.across is y.across and x.moved == y.moved
    return x == y


def _differs(a, b) -> set:
    """What `b`, a copy of `a`'s node, no longer shares with it: its paint by name, "shape" for its points and
    its place, and any other attribute by name."""
    one, other = a.stated_properties(), b.stated_properties()
    out = {p if p in _PAINT else "shape" if p in PLACING else p
           for p in one.keys() | other.keys() if not _same(one.get(p), other.get(p))}
    attrs = (vars(a).keys() | vars(b).keys()) - _IDENTITY
    out |= {"shape" if k in ("points", "verbs") else k for k in attrs
            if not k.startswith("_palladion") and not _same(vars(a).get(k), vars(b).get(k))}
    return out if type(a) is type(b) else {"kind"}


def _look(real, now, props) -> tuple:
    """The keywords of `set_fill` and `set_stroke` that give `real` the paint `props` of `now`. A text whose letters
    are not apart is painted whole."""
    from .lag import is_typeset

    whole = is_typeset(real) and real.__dict__.get("_glyphs") is None
    return tuple(its and {**its, "family": whole} for its in (
        {k: getattr(now, f"get_{part}_{k}")() for k in keys if f"{part}_{k}" in props}
        for part, keys in (("fill", ("color", "opacity")), ("stroke", ("color", "width", "opacity")))))


@dataclass(frozen=True)
class _Found:
    """What a change was worked out from as it was written: after how many plays, from which objects (`of`: from
    their "look", their "place" or both) and by what functions (`timeline.stale`)."""

    plays: int
    objects: tuple
    functions: tuple
    of: frozenset


def _found(item, h, name: str, args, kwargs, *, of=("look", "place")):
    """`item`, which gives `h` what `name(...)` was worked out to give it from what is so at this line. What it
    follows from there on is not among the arguments."""
    from palladion.timeline.script_state import _operands_of

    from .handle import Mobject

    given, state = (*args, *kwargs.values()), script()
    found = _Found(0 if state is None else state.plays, (*([h] if isinstance(h, Mobject) else h), *_operands_of(given)),
                   tuple(v for v in given if callable(v) and not isinstance(v, Mobject)), frozenset(of))
    stack = [item]
    while stack:
        if (it := stack.pop()) is not None:
            it._read_at_line, it._from = name, found
            stack.extend(vars(it).get("items", ()))
    return item


# -- the changes that are items of their own -------------------------------------------------------
def _set_value(h, value):
    from palladion.tex.numbers import DecimalNumber

    if isinstance(h, DecimalNumber):
        from palladion.tex.changing import ChangeDecimalToValue
        from palladion.timeline.compile import _follows

        if (tracker := h.value_tracker) is not None and _follows(
                (tracker if (state := script()) is None else state.state(tracker)).node, "value"):
            return _followed(h, "set_value", (value,), {}, False)
        return ChangeDecimalToValue(h, value, run_time=0)


def _increment_value(h, delta_t=1):
    from palladion.tex.numbers import DecimalNumber, Integer

    if isinstance(h, DecimalNumber):
        shown = None if h.__dict__.get("_follow") is None or script() is None else script().shown(h)
        shown = h.number if shown is None else shown
        return _found(_set_value(h, (h._rounded(shown) if isinstance(h, Integer) else shown) + delta_t), h, "increment_value", (), {})


def _rotate(h, angle, axis=None, *, about_point=None, about_edge=None):
    """Out of the plane, which a chain does not turn."""
    import numpy as np

    if axis is None or np.abs(np.asarray(axis, dtype=float)[:2]).max() <= 1e-9:
        return None
    if "_stands" in h.__dict__ or "_restood" in h.__dict__:
        from . import planes

        if planes.is_card(h):
            tracker, by = planes.turned(h, angle, axis, about_point, about_edge)
            return change(tracker, "increment_value", (by,))
    from palladion.animation import Rotate, Rotating

    if about_edge is None or about_point is not None:
        return Rotate(h, angle, axis, about_point, run_time=0)
    return Rotating(h, angle, axis, about_edge=about_edge, run_time=0)


def _rotate_about_origin(h, angle, axis=None):
    return _rotate(h, angle, axis, about_point=(0., 0., 0.))


def becoming(h, mobject, match_height=False, match_width=False, match_depth=False, match_center=False, stretch=False, **timing):
    """`h` turning into `mobject`, as large as `h` where that is to match: Manim's `become`, as a change of shape."""
    from palladion.morph.transform import Transform

    now = mobject.copy()
    for dim, (name, match) in enumerate((("width", match_width), ("height", match_height), ("depth", match_depth))):
        if match or stretch and getattr(now, name):
            now.rescale_to_fit(getattr(h, name), dim, stretch=stretch)
    if match_center:
        now.move_to(h.get_center())
    return Transform(h, now, **timing), now


def _become(h, mobject, match_height=False, match_width=False, match_depth=False, match_center=False, stretch=False):
    item, now = becoming(h, mobject, match_height, match_width, match_depth, match_center, stretch, run_time=0)
    if h.node is not None and len(h.get_family()) == len(now.get_family()) == 1:
        item._comes_out_as, item._becomes = [(h, now)], True
    sized = match_height or match_width or match_depth or match_center or stretch
    return _found(item, [h] if sized else [], "become", (mobject,), {})


def _put_at_tip(brace, mob, use_next_to=True, **kwargs):
    """Moves the label, not the brace."""
    there = mob.copy()
    brace.copy().put_at_tip(there, use_next_to, **kwargs)
    return change(mob, "move_to", (there.get_center(),))


def _updaters(name: str):
    def item(h, *args, **kwargs):
        from palladion.animation import updaters

        made = getattr(updaters, name)(h, *args, **kwargs)
        if getattr(made, "call_updater", False) and updaters._takes_dt(made.update_function):
            made.call_updater = False  # the call at the line is a step of no time
        return made

    return item


def _attached(h, other=None):
    from palladion.animation.attach import attached
    from palladion.rig.attached import by_hands

    if by_hands(h, other):
        raise NotImplementedError("attach_to and detach of what hands have to do with, or of a part of a figure, hold from a line of the script on: write `x.attach_to(...)` on a line of its own")
    return attached(h, other)


def _stands(name: str):
    def item(h, *args, **kwargs):
        from .world import LINES

        return LINES[name](h, *args, **kwargs)

    return item


def _leaving(says: bool):
    """`flow.stop()` and `flow.start()`: an animation's `start` is a moment of it, so a chain says them by what they set."""
    return lambda h: h.animate(run_time=0).set(leaving=says) if hasattr(type(h), "leaving") else None


def _cut_by(h, *cutter, **said):
    from .cuts import line

    return line(h, cutter, **said)


_NAMED = {"start": _leaving(True), "stop": _leaving(False), "become": _become, "cut_by": _cut_by, "set_value": _set_value, "increment_value": _increment_value, "rotate": _rotate,
          "rotate_about_origin": _rotate_about_origin, "put_at_tip": _put_at_tip, "add_updater": _updaters("AddUpdater"), "remove_updater": _updaters("RemoveUpdater"),
          "clear_updaters": _updaters("ClearUpdaters"), "suspend_updating": _updaters("SuspendUpdating"),
          "resume_updating": _updaters("ResumeUpdating"), "attach_to": _attached, "detach": _attached,
          **{name: _stands(name) for name in _STANDS}}
