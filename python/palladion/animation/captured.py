"""What a copy's functions hold. A figure written as a class names `self`, its values and its other parts in the functions
that move it, `self.arm.add_updater(lambda m: m.rotate(self.wave.get_value()))`, and in a copy each of them has to name the
copy's own. `Rebound` gives, for a function that holds something copied, the same function holding the copy: in what it closes
over, its defaults and bound arguments, the object a method is bound to, the names of its module that it uses, and through
tuples, lists, dicts, sets, `SimpleNamespace`s and other functions. One that holds nothing copied stays the function it is.

Any other object of the author's own class is copied with a figure that has it as an attribute (`copying._copy_value`), and
never for a function's sake: it may be the whole scene. `beyond` finds a value that a function still reads through one."""

from __future__ import annotations

import builtins
import copy
import enum
import functools
import inspect
import types
import weakref
from dataclasses import replace

import numpy as np

from palladion import expr as X
from palladion.core import Node
from palladion.expr import Expr
from palladion.mobject.animate import Always, _Views
from palladion.mobject.copying import read_in_copy
from palladion.mobject.handle import Mobject, is_view
from palladion.mobject.plain_reads import Base
from palladion.theme.colors import Color
from palladion.timeline.animation import Item

from .updaters import _GONE, _LOG, _MADE, _MUTABLE, _PENDING, UpdaterRefused, _attached_now, _author, _author_object, _contents, _copyable
from .updaters import _events, _global_names

FUNCTIONS = types.FunctionType, types.MethodType, functools.partial
_LINKS = frozenset(("_parents", "_submobjects", "_members_view", _LOG, _MADE, _PENDING))
_DONE = (str, int, float, type(None), Mobject, Node, Expr, np.ndarray)  # what `copying.rebind_reads` and the copy itself saw to
_ATOMS = (str, bytes, int, float, complex, type(None), Color, type, types.ModuleType, np.generic, range, slice)
_EMPTY = frozenset((dict, list, tuple, set, frozenset))
_ORIGIN: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()  # a copy's function -> the one it was made of


def _holds(v) -> list | None:
    """What `v` holds of which it can be given the copy's; None for an object that is no holder of these kinds."""
    if isinstance(v, functools.partial):
        return [v.func, *v.args, *v.keywords.values()]
    if isinstance(v, types.MethodType):
        return [v.__func__, v.__self__]
    if isinstance(v, types.FunctionType):
        named = [v.__globals__[n] for n in _global_names(v.__code__) if n in v.__globals__] if _author(v) else []
        return [*(_contents(c) for c in v.__closure__ or ()), *(v.__defaults__ or ()), *(v.__kwdefaults__ or {}).values(),
                *vars(v).values(), *named]
    if isinstance(v, types.BuiltinMethodType):
        return [v.__self__]
    if type(v) is types.SimpleNamespace:
        return list(vars(v).values())
    if isinstance(v, (tuple, frozenset)):
        return list(v)
    if isinstance(v, _MUTABLE) and _copyable(v):
        return list(v.values() if hasattr(v, "values") else v)
    if isinstance(v, np.ndarray):
        return list(v.flat) if v.dtype == object else []
    if _helper(type(v)):
        return list(vars(v).values())
    if is_view(v):
        return [vars(v)["_real"]]
    if type(v) in (Base, Always):
        return [object.__getattribute__(v, "_handle")]
    return None


@functools.lru_cache(maxsize=None)
def _helper(cls) -> bool:
    """Whether `cls` is of the objects that the SDK's own handles keep what they are made of in: a graph's function, an area's
    edges. Not one that says of itself what it is in a copy (`copying.plans_in_copy`), nor a node, which was copied with them."""
    return cls.__module__.startswith("palladion.") and not cls.__module__.startswith(
        ("palladion.timeline", "palladion.core", "palladion.expr", "palladion.runner", "palladion.client")) and \
        cls.__dictoffset__ != 0 and not hasattr(cls, "in_copy") and not issubclass(
            cls, (Mobject, Node, Item, np.ndarray, tuple, list, dict, set, frozenset, enum.Enum, Base, Always, _Views))


class _Names(dict):
    """The names of a module as a copy's function sees them: one that means something copied means the copy, and every other
    is the module's, as it stands when it is used."""

    def __init__(self, module: dict):
        super().__init__(__builtins__=module.get("__builtins__", builtins))
        self.module = module

    def __getitem__(self, name):
        own = dict.get(self, name, _GONE)
        return self.module[name] if own is _GONE else own

    def __contains__(self, name) -> bool:
        return dict.__contains__(self, name) or name in self.module

    def get(self, name, default=None):
        return self[name] if name in self else default

    def __iter__(self):
        return iter({**self.module, **dict(dict.items(self))})

    def __len__(self) -> int:
        return len(self.keys())

    def keys(self):
        return dict.fromkeys(self).keys()

    def items(self):
        return {k: self[k] for k in self}.items()

    def values(self):
        return {k: self[k] for k in self}.values()


class Rebound:
    """`Rebound(memo)(v)`: what stands in a copy for `v`, `memo` being what was copied, as `copy.deepcopy` has it."""

    def __init__(self, memo: dict):
        self.memo, self.leaf = memo, read_in_copy(memo)
        self.made: dict = {}  # id -> (the original, kept alive; what stands for it)
        self.still: dict = {}  # id -> what is known to hold nothing copied
        self.cells: dict = {}

    def __call__(self, v):
        got = self._given(v)
        return got if got is not _GONE else self._make(v) if self._reaches(v) else v

    def _given(self, v):
        """What the copy has for `v`, or an earlier call made for it."""
        if isinstance(v, _ATOMS):
            return _GONE
        got = self.made.get(id(v))
        if got is not None:
            return got[1]
        got = self.memo.get(id(v), _GONE) if isinstance(v, (Mobject, Node, types.SimpleNamespace, *_MUTABLE)) or \
            _author_object(v) else _GONE
        return _GONE if got is v else got

    def _reaches(self, v) -> bool:
        stack, seen = [v], {}
        while stack:
            x = stack.pop()
            if isinstance(x, _ATOMS) or id(x) in seen or id(x) in self.still:
                continue
            seen[id(x)] = x
            if self._given(x) is not _GONE or isinstance(x, Expr) and X.replace_leaves([x], self.leaf)[0] is not x:
                return True
            stack += _holds(x) or ()
        self.still.update(seen)
        return False

    def _make(self, v):
        if isinstance(v, types.FunctionType):
            return self._function(v)
        if isinstance(v, _MUTABLE) or type(v) is types.SimpleNamespace or _helper(type(v)):  # there before what it holds,
            new = copy.copy(v)                                                               # which may hold it
            self.made[id(v)] = v, new
            if not isinstance(v, _MUTABLE):
                vars(new).update({k: self(x) for k, x in vars(v).items()})
            elif hasattr(v, "values"):
                for k, x in v.items():
                    new[k] = self(x)
            else:
                items = [self(x) for x in v]
                new.clear()
                getattr(new, "update" if hasattr(new, "add") else "extend")(items)
            return new
        if isinstance(v, Expr):
            new = X.replace_leaves([v], self.leaf)[0]
        elif isinstance(v, functools.partial):
            new = functools.partial(self(v.func), *map(self, v.args), **{k: self(x) for k, x in v.keywords.items()})
            vars(new).update(vars(v))
            _ORIGIN[new] = v
        elif isinstance(v, types.MethodType):
            new = types.MethodType(self(v.__func__), self(v.__self__))
        elif isinstance(v, types.BuiltinMethodType):
            new = getattr(self(v.__self__), v.__name__)
        elif isinstance(v, np.ndarray):
            new = np.empty_like(v)
            for i, x in enumerate(v.flat):
                new.flat[i] = self(x)
        elif is_view(v):
            views = _Views(captured=v._vs.captured)
            views.attachment, new = v._vs.attachment, views.view(self(vars(v)["_real"]))
        elif type(v) in (Base, Always):
            new = type(v)(self(object.__getattribute__(v, "_handle")))
        else:
            new = [self(x) for x in v]
            new = type(v)(*new) if hasattr(v, "_fields") else type(v)(new)
        self.made[id(v)] = v, new
        return new

    def _function(self, fn):
        module, cells, fresh = fn.__globals__, [], []
        moved = [n for n in _global_names(fn.__code__) if n in module and self._reaches(module[n])] if _author(fn) else []
        for c in fn.__closure__ or ():
            if id(c) not in self.cells and (held := _contents(c)) is not _GONE and self._reaches(held):
                self.cells[id(c)] = c, types.CellType()
                fresh.append((held, self.cells[id(c)][1]))
            cells.append(self.cells[id(c)][1] if id(c) in self.cells else c)
        names = _Names(module) if moved else module
        new = types.FunctionType(fn.__code__, names, fn.__name__, None, tuple(cells))
        self.made[id(fn)] = fn, new  # before what it holds, which may name it
        _ORIGIN[new] = fn
        for held, cell in fresh:
            cell.cell_contents = self(held)
        for n in moved:
            dict.__setitem__(names, n, self(module[n]))
        new.__defaults__ = fn.__defaults__ and tuple(map(self, fn.__defaults__))
        new.__kwdefaults__ = fn.__kwdefaults__ and {k: self(x) for k, x in fn.__kwdefaults__.items()}
        new.__qualname__, new.__module__, new.__doc__ = fn.__qualname__, fn.__module__, fn.__doc__
        new.__annotations__ = fn.__annotations__
        vars(new).update({k: self(x) for k, x in vars(fn).items()})
        return new


def attached_as(handle, fn):
    """The function attached to `handle` that the script knows as `fn`: itself, or in a copy the one that was made of it."""
    fns = [e.fn for e in _events(handle) if e.kind == "add"]
    return next((f for f in fns if f == fn), None) or next((f for f in fns if any(o == fn for o in _origins(f))), fn)


def _origins(fn):
    while (fn := _ORIGIN.get(fn) if isinstance(fn, (types.FunctionType, functools.partial)) else None) is not None:
        yield fn


def rebind_functions(memo: dict, values: list) -> None:
    """After a copy an author makes: the functions of all that was copied name the copy. Refused where one goes on reading one
    of `values`, which belong to what was copied, through an object that was not."""
    rebound = Rebound(memo)
    for h in {id(h): h for k, h in memo.items() if isinstance(h, Mobject) and k != id(h)}.values():
        d = vars(h)
        d.update({k: new for k, v in d.items() if not isinstance(v, _DONE) and k not in _LINKS and not (type(v) in _EMPTY and not v)
                  and (new := rebound(v)) is not v})
        if _LOG not in d:
            continue
        d[_LOG] = [(replace(e, fn=rebound(e.fn), top=rebound(e.top)), None) for e in _events(h)]
        if _MADE in d:
            d[_MADE] = [(n, rebound(fn)) for n, fn in d[_MADE]]
        if _PENDING in d:
            d[_PENDING] = [replace(p, fn=rebound(p.fn)) for p in d[_PENDING]]
        on = _attached_now(h) if values else ()
        for e in _events(h):
            if e.kind == "add" and any(e.fn == f for f in on) and (left := beyond(e.fn, values)) is not None:
                _refuse(h, e, *left)


def _refuse(handle, event, value, through) -> None:
    from palladion.timeline.authored import receiver

    mob = receiver(event.site, "add_updater") or repr(handle)
    raise UpdaterRefused(
        f"{event.site[0]}:{event.site[1]}: the updater of {mob} reads {value!r}, a value that belongs to what is copied, through "
        f"{through!r}, which is not copied with it. The copy has a value of its own, and the function would go on reading the "
        f"first. Copy the whole, `copy.deepcopy(...)` of the {type(through).__name__}, or make its class one of `P.VGroup` or "
        f"`P.Group` and copy that; or write what follows the value as a value, `{mob}.shift(tracker.value * RIGHT)`; or leave the "
        "value out of the group, and both follow it")


def beyond(fn, values: list) -> tuple | None:
    """The one of `values` that `fn` reads and the object it has it through, if any: an object's attribute counts where a
    function on the way uses its name."""
    names: set = set()
    size = -1
    while size != len(names):  # a function met later may use a name of an object met before
        size, seen, stack = len(names), {}, [(fn, None)]
        while stack:
            v, through = stack.pop()
            if isinstance(v, _ATOMS) or id(v) in seen:
                continue
            seen[id(v)] = v
            if any(v is t for t in values):
                return v, through
            if isinstance(v, Expr):
                read = next((t for t in values if any(getattr(e.owner, "node", None) is t.node for e in X.leaves(v))), None)
                if read is not None:
                    return read, through
                continue
            if isinstance(v, types.FunctionType) and _author(v):
                names |= _words(v.__code__)
            inner = _holds(v)
            if inner is None and (isinstance(v, Mobject) or _author_object(v)):
                through, inner = through or v, [x for k, x in vars(v).items() if k in names]
                for n in (*names, "__call__"):
                    f = inspect.getattr_static(type(v), n, None)
                    f = getattr(f, "fget", None) or getattr(f, "func", None) or getattr(f, "__func__", None) or f
                    if isinstance(f, types.FunctionType) and _author(f):
                        inner.append(f)
            stack += [(x, through) for x in inner or ()]
    return None


def _words(code) -> set:
    """The names `code` uses, of attributes too, and those it may ask for by `getattr`."""
    out = {*code.co_names, *(c for c in code.co_consts if isinstance(c, str) and c.isidentifier())}
    for c in code.co_consts:
        if isinstance(c, types.CodeType):
            out |= _words(c)
    return out
