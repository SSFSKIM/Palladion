"""The author's names of a container's members and of an item's, as the core's (C3 V8, M2).

`Flex` and `Grid` take their members by the names an author writes (`justify` on a grid,
`align` on an item, `columns=("auto", "1fr")`); the core (`palladion.core`'s
`set_layout`, `set_layout_item`, `Scene.layout_pose`) takes the schema's (`justify_items`,
`align_self`, `column_tracks`). This module is that one translation, used by the
constructors, `layout(...)` and the poses `.animate` declares, so the three accept the
same words. The core coerces the values and refuses a value of the wrong kind.
"""

from __future__ import annotations

import math
from numbers import Integral, Real

from palladion.core import GridTrack
from palladion.mobject.membership import is_item_group, members_now

FLEX = ("direction", "wrap", "align", "justify", "gap", "padding", "width", "height")
GRID = ("columns", "rows", "column_gap", "row_gap", "width", "height", "padding", "areas", "align", "justify")
ITEM = ("grow", "shrink", "basis", "align", "justify", "area", "column", "row", "column_span", "row_span", "width",
        "height", "in_flow")
_ITEM_NAMES = {"align": "align_self", "justify": "justify_self"}
_TRACK_WORDS = {"auto": "auto", "min": "min_content", "max": "max_content"}


def label(handle) -> str:
    n = handle.node
    if n is None:  # a collection: a keyed one (a table, a matrix, a brace label) by its class and key
        k = getattr(handle, "key", None)
        return collection(handle) if k is None else f"{type(handle).__name__} {k!r}"
    return n.type_name if n.key is None else f"{n.type_name} {n.key!r}"


def collection(handle) -> str:
    """A group by its class, how many it holds and the line that made it: `VGroup of 3 (scene.py:12)`."""
    site = handle.__dict__.get("_made_at")
    at = f" ({site[0].rsplit('/', 1)[-1]}:{site[1]})" if site is not None and site[1] > 0 else ""
    return f"{type(handle).__name__} of {len(members_now(handle))}{at}"


def _unknown(what: str, given, allowed, extra: str = "") -> ValueError:
    return ValueError(f"{what} takes {', '.join(allowed)}; not {given!r}{extra}")


def track(t, what: str) -> GridTrack:
    """One track as an author writes it: "auto", a length (a number: a fixed track), "1fr"
    (any positive number before `fr`), "min", "max", or a `GridTrack`."""
    if isinstance(t, GridTrack):
        return t
    form = ('a track is "auto", a length (a number, frame units), "<n>fr" with n > 0, "min" (min-content) or '
            '"max" (max-content)')
    if isinstance(t, Real) and not isinstance(t, bool):
        if not (math.isfinite(t) and t >= 0):
            raise ValueError(f"{what}: a fixed track's length is finite and >= 0, not {t!r}")
        return GridTrack("fixed", float(t))
    if isinstance(t, str):
        s = t.strip()
        if s in _TRACK_WORDS:
            return GridTrack(_TRACK_WORDS[s])
        if s.endswith("fr"):
            try:
                n = float(s[:-2])
            except ValueError:
                n = math.nan
            if math.isfinite(n) and n > 0:
                return GridTrack("fraction", n)
    raise ValueError(f"{what}: {form}, not {t!r}")


def _axis(name: str, v, what: str) -> dict:
    """A grid's `columns=` or `rows=`: a count (its tracks auto) or the tracks themselves.
    Tracks name the count too, and a count names the tracks absent: the tracks, when
    present, are what the build reads."""
    tracks = "column_tracks" if name == "columns" else "row_tracks"
    if isinstance(v, bool):
        raise TypeError(f"{what}={v!r}: a whole number of tracks, or a sequence of tracks")
    if v is None or isinstance(v, Integral):  # None: the core refuses it, naming the member
        return {name: v, tracks: None}
    if not isinstance(v, (list, tuple)):
        raise TypeError(f'{what}={v!r}: a count of tracks, or the tracks as a list or tuple ("auto", a length, "1fr", '
                        '"min", "max"), in order')
    out = tuple(track(t, f"{what}[{i}]") for i, t in enumerate(v))
    return {name: len(out), tracks: out}


def container_members(table: str, members: dict, call: str, var: str) -> dict:
    """`members` of a container of `table` ("FlexContainer" or "GridContainer") by the
    author's names, as the core's table names them. `call` names the author's call in a
    refusal, and `var` the container as a variable in the form it names."""
    grid = table == "GridContainer"
    allowed = GRID if grid else FLEX
    out: dict = {}
    for name, v in members.items():
        if name not in allowed:
            extra = ""
            if name in ITEM:
                extra = f": {name} is an item's member, given with the item first, `{var}.layout(item, {name}=...)`"
            raise _unknown(call, name, allowed, extra)
        if name == "wrap":
            _flag(v, f"{call}: wrap")
        if grid and name in ("columns", "rows"):
            out.update(_axis(name, v, f"{call}: {name}"))
        elif grid and name == "areas":
            if v is not None and not isinstance(v, (list, tuple)):
                raise TypeError(f"{call}: areas={v!r}: one string per row, as a list or tuple, in order")
            out[name] = v if v is None else tuple(v)
        elif grid and name == "justify":
            out["justify_items"] = v
        else:
            out[name] = v
    return out


def item_members(container, item, members: dict, call: str) -> dict:
    """`members` of `item`, an item of `container` (a layout `Flex` or `Grid`), by the
    author's names, as the core's LayoutItem names them."""
    out: dict = {}
    for name, v in members.items():
        if name == "order":
            raise ValueError(f"{call}: an item's place in the flow is not a member: write "
                             f"`{var(container)}.reorder(...)` with every item of the flow in its new order, or "
                             "one of the family methods (`add`, `insert`, `add_to_back`, `remove`, `sort`, `invert`, "
                             "`shuffle`)")
        if name not in ITEM:
            extra = ""
            if name in (GRID if container.node.TABLE == "GridContainer" else FLEX):
                extra = (f": {name} is the container's own member, given without an item, "
                         f"`{var(container)}.layout({name}=...)`")
            raise _unknown(f"{call}: an item of {label(container)}", name, ITEM, extra)
        if name in ("width", "height") and is_container(item):
            raise ValueError(f"{call}: {label(item)} is itself a container, whose own {name} is its member: write "
                             f"`{var(item)}.layout({name}=...)`")
        if name in ("grow", "shrink", "basis", "width", "height") and not (v is None or isinstance(v, Real) and v == 0) \
                and getattr(container._group_of(item), "KEEPS_ROOM", False):
            raise ValueError(f"{call}: {label(item)} changes with a value, and its room is that of its widest value: it "
                             f"takes no {name}. Give the rest of the room to another item, to the tracks or to the gap")
        if name == "in_flow":
            _flag(v, f"{call}: in_flow of {label(item)}")
        if name == "area" and v == "":
            raise ValueError(f"{call}: area of {label(item)} is a name of the grid's `areas`; to place it by its "
                             "lines again, give area=None")
        out[_ITEM_NAMES.get(name, name)] = v
    return out


def _flag(v, what: str) -> None:
    if not isinstance(v, bool):
        raise TypeError(f"{what} is True or False, not {v!r}")


def var(handle) -> str:
    """The handle as a variable in a form a message names: its key, else its class's name."""
    return type(handle).__name__.lower() if handle.node.key is None else handle.node.key


def is_container(handle) -> bool:
    n = getattr(handle, "node", None)
    return n is not None and getattr(n, "TABLE", "") in ("FlexContainer", "GridContainer") and not is_item_group(handle)
