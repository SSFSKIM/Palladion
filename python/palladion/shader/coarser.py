"""What a paint reads beside or in place of a field that an author gave it (`numbers.slang`). `coarser`: copies of it with the mean
of so many samples each way in one, for a paint that shows it small: many samples to a pixel are then read from the copy, a few
to a pixel, and none is passed over. `filled`: one whose gaps have numbers too, those that lead on from what is beside them."""

from __future__ import annotations

import math
from collections.abc import Iterator
from dataclasses import replace

import numpy as np

from palladion.core.fields import Axis, FieldColumn, SampledField, within
from palladion.field import Field
from palladion.mobject.handle import Mobject

FEW = 64  # samples along an axis: a field of no more is hardly ever seen as small as that


def coarser(field: Field, column: FieldColumn, gaps: FieldColumn | None, by: int) -> Field | None:
    """`column` of `field`, `by` samples in one along each axis, the column "numbers". With `gaps`, which says how much of each
    sample is there, the mean of the numbers by how much of them is, and in "shown" of that itself: their quotient is the mean of
    those that are there, at a moment between two samples too. Its sample i covers an even share of the field's, i / count to
    (i + 1) / count of them all. It stands at the field's own moment. None where nothing is won."""
    node = column.field
    counts = [a.count if a.count <= FEW or a.past == "mirror" else math.ceil(a.count / by) for a in node.axes]
    if counts == [a.count for a in node.axes]:
        return None
    axes = [Axis(k, a.first + (a.count / k - 1) / 2 * a.step, a.step * a.count / k, a.past) for a, k in zip(node.axes, counts)]
    read, moves = _read(node, column, gaps)
    made = _like(node, axes, read, moves)
    for count, own in _moments(node, read, moves):
        if gaps is not None:
            own["numbers"] = np.where(own["shown"] > 0, own["numbers"], 0) * own["shown"]
        got = {name: _means(a, counts) for name, a in own.items()}
        if moves:
            made.sample(got, count=count)
        else:
            for name, a in got.items():
                made.constant(name, a[0], between=read[name].between)
    return _field(field, made)


def filled(field: Field, column: FieldColumn, gaps: FieldColumn) -> Field:
    """`field` with a number at each place where `gaps` says that there is none, so that what is read beside a gap knows nothing of it: the
    columns "numbers" and "shown", the latter as it was, but a mask of true and false as a number that goes between its places as
    those do, so that the gap's edge does. Where there is a number at another moment it is the one that was there last,
    or else the first that comes, since between that moment and the next the colour goes over from the one to the other (a mask
    of true and false then goes over as evenly as they do). Elsewhere, at each moment, the numbers go on straight (`_led_on`)."""
    node = column.field
    read, moves = _read(node, column, gaps)
    own, mask = read["numbers"], read["shown"]
    if mask.kind != "number":
        read["shown"] = mask = replace(mask, kind="number", between=own.between)
    as_kept = (own.values if own.values is not None else node.samples[0].values[own.name]).dtype
    if mask.values is None:
        all_of = [got for _, got in _moments(node, read, moves)]
        a, there, *flow = (np.concatenate([got[n] for got in all_of]) for n in read)
        is_ = there > 0
        last = np.maximum.accumulate(np.where(is_, np.arange(len(a)).reshape(-1, *(1,) * (a.ndim - 1)), -1), axis=0)
        a = np.take_along_axis(a, np.where(last < 0, is_.argmax(axis=0, keepdims=True), last), axis=0)
        a = _led_on(a, np.broadcast_to(is_.any(axis=0), a.shape), node.axes).astype(as_kept)
        made = _like(node, node.axes, read, moves)
        made.sample({"numbers": a, "shown": there, **{"flow": f for f in flow}}, count=len(a))
        return _field(field, made)
    made = SampledField(*node.axes, step=node.step if moves else 0, flow="flow" if "flow" in read else None, type_name="Field")
    for name, c in read.items():
        if c.values is None:
            made.sampled(name, c.width, between=c.between)
    made.constant("shown", mask.values.reshape(*node.shape, 1), between=mask.between)
    for count, got in _moments(node, read, moves):
        got["numbers"] = _led_on(got["numbers"], np.broadcast_to(got["shown"] > 0, got["numbers"].shape), node.axes).astype(as_kept)
        if moves:
            made.sample({n: got[n] for n in read if n != "shown"}, count=count)
        else:
            made.constant("numbers", got["numbers"][0], between=own.between)
    return _field(field, made)


def _led_on(a: np.ndarray, there: np.ndarray, axes) -> np.ndarray:
    """Moments of a grid by its width, with a number at each place where `there` says that there is none. Beside those that are there along
    an axis it is the mean of where they lead, each on straight from the one behind it; where none has one behind it, their own
    mean; beside a corner alone the mean of those; and so once more from these. What lies farther has the nearest along x, or else y."""
    along = [(a.ndim - 2 - j, axis) for j, axis in enumerate(axes)]

    def beside(v: np.ndarray, by: tuple, lost) -> np.ndarray:
        """What stands `by` so many samples off along each axis."""
        for (at, axis), step in zip(along, by, strict=True):
            if step:
                i = np.arange(axis.count) + step
                v = np.take(v, within(axis, i), axis=at)
                if axis.past == "edge":
                    v = np.where(((i >= 0) & (i < axis.count)).reshape(-1, *(1,) * (v.ndim - 1 - at)), v, lost)
        return v

    if there.all() or not there.any():
        return a
    a = np.where(there, a, 0.0)
    ways = [tuple(d - 1 for d in by) for by in np.ndindex(*(3,) * len(axes))]
    for _ in range(2):
        known, given = there, a
        for steps, straight in ((1, True), (1, False), (2, False)):  # along an axis from two, from one, and across a corner
            total, many = np.zeros(a.shape), np.zeros(a.shape, int)
            for by in (by for by in ways if sum(map(abs, by)) == steps):
                near, is_ = beside(given, by, 0.0), beside(known, by, False)
                if straight:
                    twice = tuple(2 * d for d in by)
                    near, is_ = 2 * near - beside(given, twice, 0.0), is_ & beside(known, twice, False)
                total, many = total + np.where(is_, near, 0.0), many + is_
            new = ~there & (many > 0)
            a, there = np.where(new, total / np.maximum(many, 1), a), there | new
    for at, _ in along:
        i, n = np.arange(a.shape[at]).reshape(-1, *(1,) * (a.ndim - 1 - at)), a.shape[at]
        low = np.maximum.accumulate(np.where(there, i, -1), axis=at)
        high = np.flip(np.minimum.accumulate(np.flip(np.where(there, i, n), at), axis=at), at)
        near = np.where((low >= 0) & ((high >= n) | (i - low <= high - i)), low, high)
        a = np.where(there, a, np.take_along_axis(a, near.clip(0, n - 1), axis=at))
        there = np.broadcast_to(there.any(axis=at, keepdims=True), there.shape)
    return a


def _read(node: SampledField, column: FieldColumn, gaps: FieldColumn | None) -> tuple[dict, bool]:
    """The record's columns that a copy is made of, by the names they have there, and whether any goes by moments."""
    read = {"numbers": node.columns[column.index]}
    if gaps is not None:
        read["shown"] = node.columns[gaps.index]
    moves = any(c.values is None for c in read.values())
    if moves and node.flow is not None:
        read["flow"] = next(c for c in node.columns if c.name == node.flow)
    return read, moves


def _like(node: SampledField, axes, read: dict, moves: bool) -> SampledField:
    made = SampledField(*axes, step=node.step if moves else 0, flow="flow" if "flow" in read else None, type_name="Field")
    for name, c in read.items() if moves else ():
        made.sampled(name, c.width, between=c.between)
    return made


def _field(field: Field, made: SampledField) -> Field:
    """An author's handle of it, at the moment of `field`."""
    new = Field.__new__(Field)
    Mobject.__init__(new, made)
    if made.step:
        new._stand(field.time)
    new._axes, new._places, new._whole = field._axes, (None,) * len(made.axes), frozenset()
    new._between = {c.name: c.between for c in made.columns}
    return new


def _moments(node: SampledField, read: dict, moves: bool) -> Iterator[tuple[int, dict]]:
    """Some moments at a time, by name: moments by grid by width; what stands still, as one that goes with any of them."""
    still = {n: np.asarray(c.values, float).reshape(1, *node.shape, c.width) for n, c in read.items() if c.values is not None}
    if not moves:
        yield 1, still
        return
    most = max(1, 2 ** 24 // node.rows)  # a field may be larger than there is room for in doubles
    for s in node.samples:
        for k in range(0, s.count, most):
            count = min(most, s.count - k)
            own = {n: np.asarray(s.values[c.name][k * node.rows:(k + count) * node.rows], float).reshape(count, *node.shape, c.width)
                   for n, c in read.items() if c.values is None}
            yield count, {n: own[n] if n in own else np.broadcast_to(still[n], (count, *still[n].shape[1:])) for n in read}


def _means(a: np.ndarray, counts: list[int]) -> np.ndarray:
    """Moments by grid by width, the grid's last axis the first of `counts`: of each even share of an axis the mean."""
    for k, count in enumerate(counts):
        axis = a.ndim - 2 - k
        n = a.shape[axis]
        if count == n:
            continue
        a = np.moveaxis(a, axis, 0)
        sums = np.zeros((n + 1, *a.shape[1:]))
        np.cumsum(a, axis=0, out=sums[1:])
        ends = np.arange(count + 1) * (n / count)
        low = np.minimum(ends.astype(int), n - 1)
        at = sums[low] + (ends - low).reshape(-1, *(1,) * (a.ndim - 1)) * a[low]
        a = np.moveaxis(np.diff(at, axis=0) * (count / n), 0, axis)
    return a


__all__ = ["coarser", "filled"]
