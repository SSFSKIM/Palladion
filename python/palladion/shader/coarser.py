"""Coarser copies of a field, the mean of so many samples each way in one, for a paint that shows it small: many samples to a
pixel are then read from the copy, a few to a pixel, and none is passed over (`numbers.slang`)."""

from __future__ import annotations

import math
from collections.abc import Iterator

import numpy as np

from palladion.core.fields import Axis, FieldColumn, SampledField
from palladion.field import Field
from palladion.mobject.handle import Mobject

FEW = 64  # samples along an axis: a field of no more is hardly ever seen as small as that


def coarser(field: Field, column: FieldColumn, gaps: FieldColumn | None, by: int) -> Field | None:
    """`column` of `field`, `by` samples in one along each axis, and with `gaps`, which says how much of each sample is there,
    the mean of those that are, beside how much that is: the columns "numbers" and "shown". Its sample i covers an even share
    of the field's, i / count to (i + 1) / count of them all. It stands at the field's own moment. None where nothing is won."""
    node = column.field
    counts = [a.count if a.count <= FEW or a.past == "mirror" else math.ceil(a.count / by) for a in node.axes]
    if counts == [a.count for a in node.axes]:
        return None
    axes = [Axis(k, a.first + (a.count / k - 1) / 2 * a.step, a.step * a.count / k, a.past) for a, k in zip(node.axes, counts)]
    flow = None if node.flow is None else node.columns[[c.name for c in node.columns].index(node.flow)]
    read = {"numbers": column.field.columns[column.index]}
    if gaps is not None:
        read["shown"] = node.columns[gaps.index]
    moves = any(c.values is None for c in read.values())
    made = SampledField(*axes, step=node.step if moves else 0, flow="flow" if flow and moves else None, type_name="Field")
    if flow and moves:
        read["flow"] = flow
    for name, c in read.items():
        if moves:
            made.sampled(name, c.width)
    for count, own in _moments(node, read, moves):
        there = own.get("shown")
        share = None if there is None else _means(there, counts)
        got = {}
        for name, a in own.items():
            if name == "shown":
                got[name] = share
            elif there is None:
                got[name] = _means(a, counts)
            else:
                sums = _means(np.where(there > 0, a, 0) * there, counts)
                got[name] = np.divide(sums, share, out=np.zeros_like(sums), where=share > 0)
        if moves:
            made.sample(got, count=count)
        else:
            for name, a in got.items():
                made.constant(name, a[0])
    new = Field.__new__(Field)
    Mobject.__init__(new, made)
    if moves:
        new._stand(field.time)
    new._axes, new._places, new._whole = field._axes, (None,) * len(axes), frozenset()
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


__all__ = ["coarser"]
