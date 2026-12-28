"""``form``: what an author states of a thing before it exists, which its stand-in has and the result is fitted to.

Lengths are metres in the engine's axes (x to the right, y away, z up, the front towards -y), as decimal strings.
``extent`` is the room the thing takes and what layout reads, whether or not it is there. Standard library only.
"""

from __future__ import annotations

import re
from decimal import Decimal
from typing import Any, Mapping

from ._check import Checker

AXES = ("x", "y", "z")
EXACT = (*AXES, "room")  # the axis whose length is met exactly; or the whole room, which the thing fits into and touches
ORIGINS = ("ground", "middle", "top")
FRONT = "-y"
LIMITS = {"triangles": 60_000, "picture": 2048}  # what a figure near the camera was seen to need
_PART = re.compile(r"^[^/#\x00-\x1f]+$")  # as ``P.Model`` finds parts: "/" parts a path, "#" counts equal names


_ONE_FORM = re.compile(r"^-?(0|[1-9][0-9]*)(\.[0-9]*[1-9])?$")


def check_number(ck: Checker, value: Any, where: str) -> str:
    """A decimal string in the one form a number has here (0.55, never .55 or 0.550): requests are compared by hash."""
    if value == "-0":
        raise ck.fail(where, "0 has no sign")
    return ck.match(value, where, _ONE_FORM, "a decimal string in its shortest form (0.55, not .55 or 0.550)")


def _length(ck: Checker, value: Any, where: str, *, above: bool = False) -> Decimal:
    n = Decimal(check_number(ck, value, where))
    if above and n <= 0:
        raise ck.fail(where, f"{value} is not above 0")
    return n


def _triple(ck: Checker, value: Any, where: str, *, above: bool = False) -> list[Decimal]:
    if len(ck.lst(value, where)) != 3:
        raise ck.fail(where, "expected three lengths, x, y and z")
    return [_length(ck, v, f"{where}[{i}]", above=above) for i, v in enumerate(value)]


def check_form(ck: Checker, form: Any, where: str) -> dict:
    ck.obj(form, where, required=("extent", "exact", "origin", "front", "parts", "limits"), optional=("card", "of", "wings", "lands", "hooves"))
    if "of" in form:  # what the whole of it is of, where a part doesn't say otherwise
        ck.string(form["of"], f"{where}.of")
    _triple(ck, form["extent"], f"{where}.extent", above=True)
    ck.enum(form["exact"], f"{where}.exact", EXACT)
    ck.enum(form["front"], f"{where}.front", (FRONT,))
    names = set()
    for i, part in enumerate(ck.lst(form["parts"], f"{where}.parts")):
        w = f"{where}.parts[{i}]"
        ck.obj(part, w, required=("name",), optional=("of", "box", "moves"))
        ck.match(part["name"], f"{w}.name", _PART, "a part's name (no '/' and no '#')")
        if part["name"] in names:
            raise ck.fail(f"{w}.name", f"two parts are named {part['name']!r}")
        names.add(part["name"])
        if "of" in part:
            ck.string(part["of"], f"{w}.of")
        if "moves" in part:  # the author moves it by its name: a node of its own in the file, never the whole under that name
            if part["moves"] is not True:
                raise ck.fail(f"{w}.moves", "true, or left out")
        if "box" in part:
            if len(ck.lst(part["box"], f"{w}.box")) != 2:
                raise ck.fail(f"{w}.box", "expected its lowest and its highest corner")
            low, high = (_triple(ck, c, f"{w}.box[{k}]") for k, c in enumerate(part["box"]))
            if any(a > b for a, b in zip(low, high)):
                raise ck.fail(f"{w}.box", "its lowest corner is above its highest")
    origin = ck.string(form["origin"], f"{where}.origin")
    if origin not in ORIGINS and not (origin.startswith("part:") and origin[5:] in names):
        raise ck.fail(f"{where}.origin", f"{origin!r} is not one of {', '.join(ORIGINS)}, or part:<one of its parts>")
    ck.obj(form["limits"], f"{where}.limits", required=tuple(LIMITS))
    for k in LIMITS:
        ck.integer(form["limits"][k], f"{where}.limits.{k}", lo=1)
    if "card" in form:
        ck.segment(form["card"], f"{where}.card")
    if "wings" in form:  # which a creature opens: the width of its extent is from tip to tip then
        ck.integer(form["wings"], f"{where}.wings", lo=2)
        if "card" not in form:
            raise ck.fail(f"{where}.wings", "what has wings is a figure, whose kind of body `card` says")
    if "lands" in form and (form["lands"] is not False or form.get("wings") != 2):
        raise ck.fail(f"{where}.lands", "false for a figure with two wings, or left out")
    if "hooves" in form:  # what a creature stands on, which no mesh says: it lies down otherwise than one on paws, and doesn't sit
        if not isinstance(form["hooves"], bool):
            raise ck.fail(f"{where}.hooves", f"{form['hooves']!r} is neither true nor false")
        if form.get("card") != "four-legged":
            raise ck.fail(f"{where}.hooves", "what has hooves is a creature on four legs")
    return form


def room(form: Mapping[str, Any]) -> tuple[tuple[float, float, float], tuple[float, float, float]]:
    """The corners of the room the thing takes, about its origin, in metres; where that is a part, about the ground's middle."""
    x, y, z = (float(v) for v in form["extent"])
    low, high = [-x / 2, -y / 2, 0.0], [x / 2, y / 2, z]
    origin = form["origin"]
    if origin == "middle":
        low[2], high[2] = -z / 2, z / 2
    elif origin == "top":
        low[2], high[2] = -z, 0.0
    return tuple(low), tuple(high)
