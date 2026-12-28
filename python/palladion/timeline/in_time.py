"""What follows one another in time, found again without a look at each: an object may change hundreds of times, and each change asks
what the ones before it left."""

from __future__ import annotations

_FEW = 8  # a shorter list is looked through


class InTime:
    """`before(a, b)`: whether `a` comes before `b`, as the timeline's own order has it."""

    def __init__(self, before):
        self.before = before
        self._read: dict[int, tuple] = {}  # id of a list -> (it, how much of it was read, the last of that, whether each comes after the one before)

    def holds(self, its: list) -> bool:
        """Whether each of `its` comes after the one before it. The list may have grown since it was asked, at its end or within."""
        n = len(its)
        was, k, last, so = self._read.get(id(its), (None, 0, None, True))
        if was is not its or k > n or k and its[k - 1] is not last:
            k, so = 0, True
        if k < n:
            so = so and all(self.before(its[j - 1], its[j]) for j in range(max(k, 1), n))
            self._read[id(its)] = its, n, its[-1], so
        return so

    def count(self, its: list, begun) -> int | None:
        """How many of `its` are `begun(x)`, all of them before those that are not; None where they are few, or in no order."""
        if len(its) < _FEW or not self.holds(its):
            return None
        no, yes, step = len(its), len(its) - 1, 1  # most ask for what lies near the end
        while yes >= 0 and not begun(its[yes]):
            no, yes, step = yes, yes - step, 2 * step
        yes = max(yes, -1)
        while no - yes > 1:
            mid = (no + yes) // 2
            if begun(its[mid]):
                yes = mid
            else:
                no = mid
        return no
