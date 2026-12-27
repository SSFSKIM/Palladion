"""What a function of the author's can come to: an updater runs on every frame, so what it asks at a line
after a play is the film's, on the stage or not."""

from __future__ import annotations

import functools
import inspect
import types

import numpy as np

_PLAIN = (str, bytes, int, float, complex, type, types.ModuleType, types.CodeType, types.BuiltinFunctionType, type(None),
          np.generic)


def reaches(fns, ids: set) -> bool:
    """Whether one of `fns` can come to an object of `ids`, or to what holds one, by the names it uses and by
    what it holds. A name taken from an object is one the functions spell."""
    if not fns:
        return False
    from palladion.animation.updaters import _author_object, _global_names
    from palladion.expr import Expr
    from palladion.mobject.handle import Mobject
    from palladion.mobject.membership import reachable

    from .scene import Scene

    seen, stack, names, objects = set(), list(fns), set(), {}

    def use(spelt) -> None:
        for v, asked in objects.values():
            for n in spelt - asked:
                asked.add(n)
                stack.append(vars(v).get(n))
                if (made := inspect.getattr_static(type(v), n, None)) is not None:
                    stack.append(getattr(made, "fget", None) or getattr(made, "__func__", made))
        names.update(spelt)

    while stack:
        v = stack.pop()
        if id(v) in seen or isinstance(v, _PLAIN):
            continue
        seen.add(id(v))
        if isinstance(v, types.FunctionType):
            used = _global_names(v.__code__)
            stack += [v.__globals__[n] for n in used if n in v.__globals__]
            stack += [c.cell_contents for c in v.__closure__ or () if filled(c)]
            stack += [*(v.__defaults__ or ()), *(v.__kwdefaults__ or {}).values()]
            use(used)
        elif isinstance(v, types.MethodType):
            stack += [v.__func__, v.__self__]
        elif isinstance(v, functools.partial):
            stack += [v.func, *v.args, *v.keywords.values()]
        elif isinstance(v, dict):
            stack += [*v, *v.values()]
        elif isinstance(v, (list, tuple, set, frozenset)):
            stack.extend(v)
        elif isinstance(v, np.ndarray):
            stack += [] if v.dtype != object else list(v.flat)
        elif isinstance(v, Expr):  # what it reads is the film's already (`ScriptState.holds`)
            continue
        elif isinstance(v, (Mobject, Scene)) or _author_object(v) or type(v) is types.SimpleNamespace:
            if isinstance(v, Mobject) and any(id(m) in ids for m in reachable([v])):
                return True
            objects[id(v)] = v, set()
            use(set(names))
    return False


def filled(cell) -> bool:
    try:
        cell.cell_contents
    except ValueError:
        return False
    return True
