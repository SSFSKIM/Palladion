"""Plots whose edges line up (`aligned_axes`).

Each plot is fitted to its own area first, which gives the room its own labels leave it. The
edges plots have in common are the innermost of those, and each is fitted again between them;
the fit (`_fit.py`) does the rest. Nothing is drawn until the places agree."""

from __future__ import annotations

import numbers
from collections.abc import Mapping
from types import SimpleNamespace

from palladion.mobject import Mobject

from ._fit import LEAST, Shared, check_area
from .axes import Axes
from .scale import LinearBase

_SAYS = "aligned_axes"


def aligned_axes(areas, x_range=None, y_range=None, *, one_scale: bool = False, key: str | None = None,
                 **config) -> list[Axes]:
    """`Axes` in several areas, their edges lined up: plots one above another begin and end at
    the same x, and plots side by side at the same height, however wide their numbers are.

        rows = P.aligned_axes([page.area(f"row{i}") for i in range(3)],
                              x_range=P.bar_range(chances), y_range=[P.data_range(c, zero=True) for c in chances],
                              names=[None, None, ("share", None)],
                              numbers=[(False, True), (False, True), True])

    Every keyword of `Axes` is taken (`names`, `numbers`, `axis_config`, `cross_at`, ...). One
    value is for all the plots; a list with an entry for each plot gives each its own, so
    write a range as a tuple, `(0, 1)`. Plots lined up that have the same range tick it alike.

    `one_scale=True` also draws the shared direction to one scale, so that equal values stand
    level and a unit is as long in every plot, whatever their ranges: a circle beside a graph
    of its height, with `equal_units=[True, False]` to keep the circle round. The ground line
    of both is then one line. Plots whose shared range is a `LiveRange` take the same one, so
    that they stay at one scale.

    Returns the axes in the order of the areas. A name or label given as an object goes to
    one plot only."""
    areas = list(areas) if isinstance(areas, (list, tuple)) else areas
    if not isinstance(areas, list) or len(areas) < 2:
        raise TypeError(f'{_SAYS}: the first argument is a list of two areas or more, [page.area("top"), page.area("bottom")]')
    for area in areas:
        check_area(area, _SAYS)
    if "within" in config:
        raise TypeError(f"{_SAYS}: the areas are the first argument: leave out within=")
    plots = _each({"x_range": x_range, "y_range": y_range, **config}, len(areas))
    for i, (area, kwargs) in enumerate(zip(areas, plots)):
        kwargs.update(within=area, key=None if key is None else f"{key}{i}")
    groups = [(d, g) for d in (0, 1) for g in _lined_up(areas, d)]
    if not groups:
        raise ValueError(f"{_SAYS}: no two of the areas stand one above another or side by side, so they have no edge "
                         "to share: make each with P.Axes(within=...)")

    shares = [SimpleNamespace(measuring=True, places=(None, None), plans=None) for _ in areas]
    for _ in range(12):  # each round settles the edges, or takes a coarser step somewhere
        for share, kwargs in zip(shares, plots):
            Axes(**kwargs, _share=share)
        if not _agree(shares, groups, areas, one_scale):
            break
    for share in shares:
        share.measuring = False
    return [Axes(**kwargs, _share=share) for share, kwargs in zip(shares, plots)]


def _agree(shares, groups, areas, one_scale: bool) -> bool:
    """Gives each lined-up axis the place it shares; whether that changed anything."""
    changed = False
    for d, group in groups:
        plans = [shares[i].plans[d] for i in group]
        if shares[group[0]].places[d] is None:
            places, step = _places(plans, [(areas[i].x0, areas[i].y0)[d] for i in group], one_scale), 0.0
        else:
            places, step = [p.shared for p in plans], plans[0].shared.step
        alike = len({(p.low, p.high) for p in plans}) == 1 and all(p.chosen for p in plans)
        coarsest = max(p.step for p in plans) if alike else 0.0
        for i, place in zip(group, places):
            if shares[i].places[d] is None or coarsest > step * (1 + 1e-9):
                held = list(shares[i].places)
                held[d] = Shared(place.start, place.end, coarsest)
                shares[i].places = tuple(held)
                changed = True
    return changed


def _places(plans, origins, one_scale: bool) -> list[Shared]:
    """Where the ranges of lined-up axes start and end, each axis having been fitted alone."""
    starts = [o + p.start for p, o in zip(plans, origins)]
    ends = [s + p.length for p, s in zip(plans, starts)]
    if one_scale:
        for p in plans:
            if type(p.scaling) is not LinearBase or not p.scaling.scale_factor > 0:
                raise ValueError(f"{_SAYS}: one_scale= compares lengths, and {p.name} is not a linear axis with its numbers "
                                 "going up: leave it out")
        if len({id(getattr(p, "view", None)) for p in plans}) > 1:
            raise ValueError(f"{_SAYS}: one_scale= is one scale the whole time, and {plans[0].name} does not move alike in "
                             "these plots: give them all the same LiveRange, or all fixed ranges, or leave out one_scale=")
        # The largest unit that keeps each range inside the place its plot has for it.
        shown = [p.shown for p in plans]
        unit = min((e - s) / (high - low) for (low, _), s in zip(shown, starts) for (_, high), e in zip(shown, ends)
                   if high > low)
        zero = max(s - unit * low for (low, _), s in zip(shown, starts))
        out = [Shared(zero + unit * low, zero + unit * high) for low, high in shown]
    else:
        out = [Shared(max(starts), min(ends))] * len(plans)
    for p, place in zip(plans, out):
        if place.end - place.start < LEAST:
            raise ValueError(f"{_SAYS}: the edges the plots share leave {p.name} {max(0., place.end - place.start):.2f} long: "
                             "give the plots more room, shorter labels or names, or line them up without one_scale=")
    return out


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
        if isinstance(value, list) and not (value and all(isinstance(v, numbers.Real) and not isinstance(v, bool)
                                                          for v in value)):
            if len(value) != n:
                raise ValueError(f"{_SAYS}: {name}= has {len(value)} entries for {n} plots: a list gives each plot its "
                                 "own; write a value for all of them as it is, a range or a pair as a tuple")
            each = value
        for kwargs, v in zip(out, each):
            if v is not None:
                kwargs[name] = v
    return out


__all__ = ["aligned_axes"]
