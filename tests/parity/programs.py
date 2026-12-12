"""The interpreter of golden programs (C3 contract Z5), shared by the generator, which
runs it on Manim under the pinned release's venv, and the test, which runs it on
Palladion's handles. It imports only numpy; each side injects its own classes, colour
constructor and recorder, so a test never imports Manim.

A program is a list of steps:

    ["new", name, class_name, *member_refs, {kwargs}]
    ["do", name, method, [args], {kwargs}]            # result discarded
    ["get", name, method_or_attribute, [args], {kwargs}]   # result recorded
    ["let", new_name, name, method, [args], {kwargs}]  # new_name = name.method(...)

An argument `"$x"` is the object named x. A dict of one key is a tagged value:
`{"point": [x, y, z]}` a point and `{"array": [[...], ...]}` an array of points (numpy,
float64), `{"list": [...]}` a list whose items are arguments, `{"color": "#RRGGBB"}` a
colour, `{"function": name}` one of `FUNCTIONS` (a map of points) and
`{"complex": name}` one of `COMPLEX_FUNCTIONS`. An untagged list keeps the reading the
programs already written rely on: three numbers are a point, a list of lists an array,
anything else a list; write `{"list": [...]}` for three numbers that are not a point.

A step's keywords are a dict of names, decoded value by value, so a keyword dict is
never read as a tag (`{"color": ...}` there is the keyword `color`). In a `new` step a
trailing dict is the keywords: end the step with `{}` to pass a tagged value last. A
`buff` keyword given as a list is a tuple.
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
    if isinstance(v, dict) and len(v) == 1:
        (tag, x), = v.items()
        if tag == "color":
            return color(x)
        if tag == "function":
            return FUNCTIONS[x]
        if tag == "complex":
            return COMPLEX_FUNCTIONS[x]
        if tag in ("point", "array"):
            return np.array(x, dtype=float)
        if tag == "list":
            return [arg(e, objs, color) for e in x]
    if isinstance(v, list):
        if v and all(isinstance(x, (int, float)) for x in v) and len(v) == 3:
            return np.array(v, dtype=float)
        if v and all(isinstance(x, list) for x in v):
            return np.array(v, dtype=float)
        return [arg(x, objs, color) for x in v]
    if isinstance(v, dict):
        return keywords(v, objs, color)
    return v


def keywords(kwargs: dict, objs: dict, color) -> dict:
    """A step's keywords, decoded value by value (their names are never a tag)."""
    return {k: tuple(x) if k == "buff" and isinstance(x, list) else arg(x, objs, color) for k, x in kwargs.items()}


def run(steps: list, classes, color, on_get, objs: dict | None = None) -> dict:
    """Runs `steps` with `classes` (a name's constructor: `getattr(classes, name)`) and
    `color` (a colour from "#RRGGBB"), calling `on_get(step, value)` for each `get`;
    returns the named objects. `objs`, when given, holds the names already made (a program
    continued between two plays) and is extended in place."""
    objs = {} if objs is None else objs
    for step in steps:
        op = step[0]
        if op == "new":
            name, cls, *rest = step[1:]
            kwargs = rest.pop() if rest and isinstance(rest[-1], dict) else {}
            objs[name] = getattr(classes, cls)(*[arg(r, objs, color) for r in rest], **keywords(kwargs, objs, color))
            continue
        if op == "let":
            new, name, method, args, *kw = step[1:]
            kwargs = keywords(kw[0] if kw else {}, objs, color)
            objs[new] = getattr(objs[name], method)(*arg(args, objs, color), **kwargs)
            continue
        name, method, *rest = step[1:]
        args = rest[0] if rest else None
        kwargs = rest[1] if len(rest) > 1 else {}
        target = getattr(objs[name], method)
        value = target(*arg(args or [], objs, color), **keywords(kwargs, objs, color)) if callable(target) else target
        if op == "get":
            on_get(step, value)
    return objs
