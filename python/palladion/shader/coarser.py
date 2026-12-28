"""What a paint reads beside or in place of a field that an author gave it (`numbers.slang`). `coarser`: copies of it with the mean
of so many samples each way in one, for a paint that shows it small: many samples to a pixel are then read from the copy, a few
to a pixel, and none is passed over. `settled`: one whose gaps come and go without a colour of their own."""

from __future__ import annotations

import math
from collections.abc import Iterator

import numpy as np

from palladion.core.fields import Axis, FieldColumn, SampledField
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
                made.constant(name, a[0])
    return _field(field, made)


def settled(field: Field, column: FieldColumn, gaps: FieldColumn) -> Field:
    """`field` with gaps that come and go: at a moment where there is no number, the one that was there last stands in its place, or
    else the first that comes, since between that moment and the next the colour goes over from the one to the other. A mask of true
    and false goes over as evenly as they do."""
    node = column.field
    read, moves = _read(node, column, gaps)
    all_of = [own for _, own in _moments(node, read, moves)]
    a, there = (np.concatenate([own[n] for own in all_of]) for n in ("numbers", "shown"))
    is_ = there > 0
    last = np.maximum.accumulate(np.where(is_, np.arange(len(a)).reshape(-1, *(1,) * (a.ndim - 1)), -1), axis=0)
    a = np.take_along_axis(a, np.where(last < 0, is_.argmax(axis=0, keepdims=True), last), axis=0)
    made = _like(node, node.axes, read, moves)
    rest = {n: np.concatenate([own[n] for own in all_of]) for n in read if n == "flow"}
    made.sample({"numbers": a, "shown": there, **rest}, count=len(a))
    return _field(field, made)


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
        made.sampled(name, c.width)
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


__all__ = ["coarser", "settled"]
