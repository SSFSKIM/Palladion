"""The interpreter of golden programs (C3 contract Z5), shared by the generator, which
runs it on Manim under the pinned release's venv, and the test, which runs it on
Palladion's handles. It imports only numpy; each side injects its own classes, colour
constructor and recorder, so a test never imports Manim.

A program is a list of steps:

    ["new", name, class_name, *member_refs, {kwargs}]
    ["do", name, method, [args], {kwargs}]            # result discarded
    ["get", name, method_or_attribute, [args], {kwargs}]   # result recorded
    ["let", new_name, name, method, [args], {kwargs}]  # new_name = name.method(...)

An argument `"$x"` is the object named x; a list of three numbers is a point (a numpy
array) and a list of lists an array; `{"color": "#RRGGBB"}` is a colour,
`{"function": name}` one of `FUNCTIONS` (a map of points) and `{"complex": name}` one
of `COMPLEX_FUNCTIONS`; a `buff` keyword given as a list is a tuple.
"""

from __future__ import annotations

import numpy as np

FUNCTIONS = {
    "bend": lambda p: np.array([p[0] + 0.1 * p[1] ** 2, p[1] + 0.2 * np.sin(p[0]), p[2]]),
}
COMPLEX_FUNCTIONS = {
    "square": lambda z: 0.3 * z * z + 0.1j,
}


def arg(v, objs: dict, color):
    if isinstance(v, str) and v.startswith("$"):
        return objs[v[1:]]
    if isinstance(v, dict) and set(v) == {"color"}:
        return color(v["color"])
    if isinstance(v, dict) and set(v) == {"function"}:
        return FUNCTIONS[v["function"]]
    if isinstance(v, dict) and set(v) == {"complex"}:
        return COMPLEX_FUNCTIONS[v["complex"]]
    if isinstance(v, list):
        if v and all(isinstance(x, (int, float)) for x in v) and len(v) == 3:
            return np.array(v, dtype=float)
        if v and all(isinstance(x, list) for x in v):
            return np.array(v, dtype=float)
        return [arg(x, objs, color) for x in v]
    if isinstance(v, dict):
        return {k: tuple(x) if k == "buff" and isinstance(x, list) else arg(x, objs, color) for k, x in v.items()}
    return v


def run(steps: list, classes, color, on_get) -> dict:
    """Runs `steps` with `classes` (a name's constructor: `getattr(classes, name)`) and
    `color` (a colour from "#RRGGBB"), calling `on_get(step, value)` for each `get`;
    returns the named objects."""
    objs: dict = {}
    for step in steps:
        op = step[0]
        if op == "new":
            name, cls, *rest = step[1:]
            kwargs = rest.pop() if rest and isinstance(rest[-1], dict) else {}
            objs[name] = getattr(classes, cls)(*[arg(r, objs, color) for r in rest], **arg(kwargs, objs, color))
            continue
        if op == "let":
            new, name, method, args, *kw = step[1:]
            objs[new] = getattr(objs[name], method)(*arg(args, objs, color), **arg(kw[0] if kw else {}, objs, color))
            continue
        name, method, *rest = step[1:]
        args = rest[0] if rest else None
        kwargs = rest[1] if len(rest) > 1 else {}
        target = getattr(objs[name], method)
        value = target(*arg(args or [], objs, color), **arg(kwargs, objs, color)) if callable(target) else target
        if op == "get":
            on_get(step, value)
    return objs
