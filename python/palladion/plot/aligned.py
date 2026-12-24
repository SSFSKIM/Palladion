"""Plots whose edges line up (`aligned_axes`).

Each plot is fitted to its own area first, which gives the room its own labels leave it. The
edges plots have in common are the innermost of those, and each is fitted again between them;
the fit (`_fit.py`) does the rest. Nothing is drawn until the places agree.

A unit of the other direction as long in every plot (`one_scale="y"` of plots one above
another) is the longest every area holds. The areas are the author's, so none grows into its
neighbour: heights in the proportion of the ranges come of giving one area for all the plots,
which they share out, each taking what its labels need and its range times the unit."""

from __future__ import annotations

import numbers
from collections.abc import Mapping
from types import SimpleNamespace

from palladion.layout.areas import Area
from palladion.mobject import Mobject

from ._fit import LEAST, Shared, check_area
from .axes import Axes
from .scale import LinearBase

_SAYS = "aligned_axes"
_SHORT = .2  # the least length of a range drawn at the unit of longer ones
_ROUNDS = 12  # each settles the edges, or takes a coarser step somewhere


def aligned_axes(areas, x_range=None, y_range=None, *, one_scale: bool | str = False, gap: float = .35,
                 key: str | None = None, **config) -> list[Axes]:
    """`Axes` in several areas, their edges lined up: plots one above another begin and end at
    the same x, and plots side by side at the same height, however wide their numbers are.

        rows = P.aligned_axes([page.area(f"row{i}") for i in range(3)],
                              x_range=P.bar_range(chances), y_range=[P.data_range(c, zero=True) for c in chances],
                              names=[None, None, ("share", None)],
                              numbers=[(False, True), (False, True), True])

    One area is shared out among the plots, one above another with `gap` between them:

        parts = P.aligned_axes(page.area("plots"), x_range=(0, P.TAU), y_range=[(-1.3, 1.3), (-.5, .5)], one_scale="y")

    Every keyword of `Axes` is taken (`names`, `numbers`, `axis_config`, `cross_at`, ...). One
    value is for all the plots; a list with an entry for each plot gives each its own, so
    write a range as a tuple, `(0, 1)`. Plots lined up that have the same range tick it alike.

    `one_scale=True` also draws the shared direction to one scale, so that equal values stand
    level and a unit is as long in every plot, whatever their ranges: a circle beside a graph
    of its height, with `equal_units=[True, False]` to keep the circle round. The ground line
    of both is then one line. Plots whose shared range is a `LiveRange` take the same one, so
    that they stay at one scale.

    `one_scale="y"` makes a unit of y as long in every plot, plots one above another
    included, and `one_scale="x"` a unit of x. In one area the plots then share the height by
    their ranges. Areas given one by one keep their edges: the unit is the longest that fits
    them all, and each plot stands in the middle of its own.

    Returns the axes in the order of the areas. A name or label given as an object goes to
    one plot only."""
    given = {"x_range": x_range, "y_range": y_range, **config}
    if "within" in config:
        raise TypeError(f"{_SAYS}: the areas are the first argument: leave out within=")
    if not (isinstance(one_scale, bool) or one_scale in ("x", "y")):
        raise ValueError(f'{_SAYS}: one_scale= is "x" or "y", the direction whose unit is as long in every plot, or True '
                         f"for the one whose edges they share, not {one_scale!r}")
    across = None if isinstance(one_scale, bool) else "xy".index(one_scale)
    room = None
    if not isinstance(areas, (list, tuple)) and all(hasattr(areas, k) for k in ("x0", "y0", "x1", "y1")):
        room, n = areas, _count(given)
        if not (isinstance(gap, numbers.Real) and gap >= 0 and gap * (n - 1) < room.y1 - room.y0):
            raise ValueError(f"{_SAYS}: gap={gap!r} is the height left between plots, 0 or more, and has to leave room for "
                             f"them in an area {room.y1 - room.y0:.2f} high")
        areas = [Area(room.x0, room.y0, room.x1, room.y1, room.name, room.type_scale) for _ in range(n)]
    areas = list(areas) if isinstance(areas, (list, tuple)) else areas
    if not isinstance(areas, list) or len(areas) < 2:
        raise TypeError(f'{_SAYS}: the first argument is a list of two areas or more, [page.area("top"), '
                        'page.area("bottom")], or one area for all the plots')
    for area in areas:
        check_area(area, _SAYS)
    plots = _each(given, len(areas))
    for i, (area, kwargs) in enumerate(zip(areas, plots)):
        kwargs.update(within=area, key=None if key is None else f"{key}{i}")
    least = LEAST if across is None else _SHORT
    shares = [SimpleNamespace(measuring=True, places=(None, None), plans=None, least=least) for _ in areas]

    def measure() -> None:
        for share, kwargs in zip(shares, plots):
            Axes(**kwargs, _share=share)

    if room is not None:  # each alone in all of it, for what its labels take
        measure()
        _share_out(room, areas, shares, across == 1, gap)
    groups = [(d, [g], False) for d in (0, 1) for g in _lined_up(areas, d)]
    if not groups and across is None:
        raise ValueError(f"{_SAYS}: no two of the areas stand one above another or side by side, so they have no edge "
                         "to share: make each with P.Axes(within=...)")
    if across is not None:  # one unit for all: those whose edges line up together, then each of the others
        lined = [gs[0] for d, gs, _ in groups if d == across]
        rest = [[i] for i in range(len(areas)) if not any(i in g for g in lined)]
        groups = [g for g in groups if g[0] != across] + [(across, lined + rest, True)]
    for n in range(_ROUNDS):
        measure()
        settling = room is not None and shares[0].places[1] is None and n < _ROUNDS / 2
        if settling and _share_out(room, areas, shares, across == 1, gap):
            continue
        if not _agree(shares, groups, areas, one_scale is True):
            break
    for share in shares:
        share.measuring = False
    return [Axes(**kwargs, _share=share) for share, kwargs in zip(shares, plots)]


def _count(given: dict) -> int:
    """How many plots the keywords speak of, for one area to share out."""
    counts = {name: len(v) for name, v in given.items() if _is_each(v)}
    if len(set(counts.values())) != 1 or min(counts.values()) < 2:
        raise ValueError(f"{_SAYS}: the first argument is a list of areas, or one area to share out among as many plots "
                         "as the lists have entries, y_range=[(0, 1), (0, 5)]"
                         + (f", and here {', '.join(f'{k}= has {v}' for k, v in counts.items())}" if counts else ""))
    return next(iter(counts.values()))


def _share_out(room, areas, shares, by_range: bool, gap: float) -> bool:
    """Gives each plot its part of `room`, from the top: what its labels take, and a height as
    its range (or, unless `by_range`, the same for all). Whether that moved any."""
    plans = [s.plans[1] for s in shares]
    if by_range:
        _comparable(plans)
    ranges = [abs(p.shown[1] - p.shown[0]) if by_range else 1.0 for p in plans]
    height = room.y1 - room.y0
    free = height - gap * (len(areas) - 1)

    def taken(unit: float) -> list[float]:
        return [p.room(r * unit) for p, r in zip(plans, ranges)]

    unit, over = 0.0, height / min(ranges)
    for _ in range(60):  # the longest unit whose plots, labels and all, fit one under another
        mid = (unit + over) / 2
        unit, over = (mid, over) if sum(taken(mid)) <= free else (unit, mid)
    if unit * min(ranges) < shares[0].least:
        k = ranges.index(min(ranges))
        name = f"the area {room.name!r}" if room.name else "the area"
        raise ValueError(
            f"{_SAYS}: {name} is {height:.2f} high for {len(areas)} plots and their labels"
            + (f", and one unit of y for all makes the plot of y_range={plans[k].shown} {unit * ranges[k]:.2f} high: give it "
               "more height, or leave out one_scale=" if by_range else ": give it more height, or show fewer plots"))
    top, moved = room.y1, False
    for area, h in zip(areas, taken(unit)):
        low = top - h
        moved |= abs(area.y0 - low) + abs(area.y1 - top) > 1e-9
        area.y0, area.y1, top = low, top, low - gap
    return moved


def _agree(shares, groups, areas, one_scale: bool) -> bool:
    """Gives each lined-up axis the place it shares; whether that changed anything. `groups` are
    `(direction, those that line up in it, whether all of them have one unit)`."""
    changed = False
    for d, lined, one_unit in groups:
        def room(g):
            return [shares[i].plans[d] for i in g], [(areas[i].x0, areas[i].y0)[d] for i in g]

        unit = None
        if one_unit:
            _comparable([shares[i].plans[d] for g in lined for i in g])
            unit = min(_unit(*room(g)) for g in lined)
        for g in lined:
            plans, origins = room(g)
            if shares[g[0]].places[d] is None:
                places, step = _places(plans, origins, one_scale, unit), 0.0
            else:
                places, step = [p.shared for p in plans], plans[0].shared.step
            alike = len({(p.low, p.high) for p in plans}) == 1 and all(p.chosen for p in plans)
            coarsest = max(p.step for p in plans) if alike else 0.0
            for i, place in zip(g, places):
                if shares[i].places[d] is None or coarsest > step * (1 + 1e-9):
                    held = list(shares[i].places)
                    held[d] = Shared(place.start, place.end, coarsest)
                    shares[i].places = tuple(held)
                    changed = True
    return changed


def _comparable(plans) -> None:
    for p in plans:
        if type(p.scaling) is not LinearBase or not p.scaling.scale_factor > 0:
            raise ValueError(f"{_SAYS}: one_scale= compares lengths, and {p.name} is not a linear axis with its numbers "
                             "going up: leave it out")
    if len({id(getattr(p, "view", None)) for p in plans}) > 1:
        raise ValueError(f"{_SAYS}: one_scale= is one scale the whole time, and {plans[0].name} does not move alike in "
                         "these plots: give them all the same LiveRange, or all fixed ranges, or leave out one_scale=")


def _unit(plans, origins) -> float:
    """The largest unit that keeps the range of each of these lined-up axes in the place its plot
    has for it."""
    shown, starts = [p.shown for p in plans], [o + p.start for p, o in zip(plans, origins)]
    ends = [s + p.length for p, s in zip(plans, starts)]
    return min((e - s) / (high - low) for (low, _), s in zip(shown, starts) for (_, high), e in zip(shown, ends)
               if high > low)


def _places(plans, origins, one_scale: bool, unit: float | None = None) -> list[Shared]:
    """Where the ranges of lined-up axes start and end, each axis having been fitted alone; with
    `unit`, at that length of a unit, in the middle of the room it leaves."""
    starts = [o + p.start for p, o in zip(plans, origins)]
    ends = [s + p.length for p, s in zip(plans, starts)]
    if one_scale or unit is not None:
        _comparable(plans)
        shown = [p.shown for p in plans]
        longest = _unit(plans, origins)
        unit = longest if unit is None else unit
        zero = max(s - unit * low for (low, _), s in zip(shown, starts))
        if unit < longest * (1 - 1e-9):
            highest = min(e - unit * high for (_, high), e in zip(shown, ends))
            zero = (zero + highest) / 2
        out = [Shared(zero + unit * low, zero + unit * high) for low, high in shown]
    else:
        out = [Shared(max(starts), min(ends))] * len(plans)
    for p, place in zip(plans, out):
        if place.end - place.start < p.least:
            raise ValueError(_too_short(p, place, together=unit is not None))
    return out


def _too_short(p, place, together: bool) -> str:
    long = max(0., place.end - place.start)
    if together:  # one unit for plots in areas of their own
        return (f"{_SAYS}: one unit of {'xy'[p.dim]} for all the plots, the longest their areas hold, leaves "
                f"{p.name}={p.shown} {long:.2f} long: make these areas' {('widths', 'heights')[p.dim]} nearer the "
                "proportion of the ranges, "
                + (f'give the plots one area to share out by their ranges, {_SAYS}(page.area("plots"), ...), ' if p.dim
                   else "") + "or leave out one_scale=")
    return (f"{_SAYS}: the edges the plots share leave {p.name} {long:.2f} long: "
            "give the plots more room, shorter labels or names, or line them up without one_scale=")


def _lined_up(areas, d: int) -> list[list[int]]:
    """The areas that stand in one column (`d` 0) or one row (1), where there are several."""
    spans = [((a.x0, a.x1), (a.y0, a.y1))[d] for a in areas]
    groups: list[list[int]] = []
    for i, (a, b) in enumerate(spans):
        mine = [g for g in groups if any(min(b, spans[j][1]) - max(a, spans[j][0])
                                         > .5 * min(b - a, spans[j][1] - spans[j][0]) for j in g)]
        groups = [g for g in groups if g not in mine] + [sorted([i, *(j for g in mine for j in g)])]
    return [g for g in groups if len(g) > 1]


def _holds_object(v) -> bool:
    if isinstance(v, Mapping):
        v = v.values()
    elif not isinstance(v, tuple):
        return isinstance(v, Mobject)
    return any(map(_holds_object, v))


def _is_each(value) -> bool:
    """Whether a keyword's value is a list with an entry for each plot, not a range written as one."""
    return isinstance(value, list) and not (value and all(isinstance(v, numbers.Real) and not isinstance(v, bool)
                                                          for v in value))


def _each(given: dict, n: int) -> list[dict]:
    """The keywords of each plot."""
    out: list[dict] = [{} for _ in range(n)]
    for name, value in given.items():
        if value is None:
            continue
        if not isinstance(value, list) and _holds_object(value):
            raise ValueError(f"{_SAYS}: {name}= holds an object, which stands in one plot: give a list with an entry for "
                             "each plot, or strings")
        each = [value] * n
        if _is_each(value):
            if len(value) != n:
                raise ValueError(f"{_SAYS}: {name}= has {len(value)} entries for {n} plots: a list gives each plot its "
                                 "own; write a value for all of them as it is, a range or a pair as a tuple")
            each = value
        for kwargs, v in zip(out, each):
            if v is not None:
                kwargs[name] = v
    return out


__all__ = ["aligned_axes"]
