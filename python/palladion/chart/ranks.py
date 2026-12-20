"""Layout knots for persistent category labels. No frame grid or playback state."""

from __future__ import annotations

from palladion import expr as X


def placement(key, routes, phase):
    result = None
    for i, paths in enumerate(routes):
        table = paths.get(key)
        if table is None:
            pose = (0., 0., 0.)
        else:
            layout = X.SampledTable(i, i + 1, table)
            pose = tuple(X.sampled(layout, phase, j) for j in range(layout.dims))
        result = pose if result is None else tuple(X.where(phase >= i, a, b) for a, b in zip(pose, result))
    return result


def route(start, finish):
    """Map each key to uniform (row, label lane, visibility) knots.

    A slot is at least one label high and a lane at least one label wide.
    Approach the exchange rows in order, then only disjoint adjacent exchanges need
    clearance. Sliding the descending label aside first keeps the labels
    separated throughout linear interpolation. Two lanes suffice even
    for a complete reversal.
    """
    old = {key: i for i, key in enumerate(start)}
    new = {key: i for i, key in enumerate(finish)}
    order = [key for key in old if key in new]
    home = new | old
    paths = {key: [] for key in home}
    # Exchange at ranks halfway between the two ordered sets of occupied
    # rows. Both sets have unit clearance, so their midpoint does too.
    destinations = sorted(new[k] for k in order)
    slots = [(old[key] + final) / 2 for key, final in zip(order, destinations)]

    def put(rows, aside=()):
        for key, knots in paths.items():
            row = rows.get(key, home[key])
            knots.append((row, int(key in aside), int(key in rows)))

    def spine(aside=()):
        put(dict(zip(order, slots)), aside)

    put(old)
    if len(old) > len(order):
        put({key: old[key] for key in order})
    if any(old[k] != row for k, row in zip(order, slots)):
        spine()

    # Odd-even transposition: one move per label per round. Don't
    # allocate empty beats for a parity with no crossings.
    for k in range(len(order)):
        swaps = [i for i in range(k % 2, len(order) - 1, 2)
                 if new[order[i]] > new[order[i + 1]]]
        if not swaps:
            continue
        aside = {order[i] for i in swaps}
        spine(aside)
        for i in swaps:
            order[i], order[i + 1] = order[i + 1], order[i]
        spine(aside)
        spine()

    if any(new[k] != row for k, row in zip(order, slots)):
        put({key: new[key] for key in order})
    if len(new) > len(order) or new == old:
        put(new)
    return paths
