"""`.delay(s)`: an action starts `s` seconds after it would otherwise start.

In a play or a `Parallel` it would start with the others, in a `Sequential` when all that stands before it is over. So a
delay is a wait put before the action, and one below zero, which only a `Sequential` can give, has the action start
beside what stands before it, that long before its end. `settle` writes both, in the tree itself, as an author would
without the word:

    Parallel(a, b.delay(s))         Parallel(a, Sequential(Wait(s), b))
    Sequential(a, b.delay(s), c)    Sequential(a, Wait(s), b, c)
    Sequential(a, b.delay(-s), c)   Sequential(Parallel(a, b.at(a.end - s)), c)

A play is settled while the script's state takes it, and all of the timeline for each hand-over; both give it back as it was
written. A copy is one of what was written.
"""

from __future__ import annotations

import contextlib

from palladion.core import timing as T
from palladion.ir.diagnostics import DiagnosticError

from .animation import Animation, Hold, Parallel, Sequential, TimePoint, Wait, _Group, held
from .composition import AnimationGroup, _written


def settle(item, frame: int) -> None:
    """Writes the delays of all that `item` holds as waits and anchors, in a scene of `frame` Flicks a frame."""
    stack = [item]
    while stack:
        it = stack.pop()
        if isinstance(it, _Group):
            stack.extend(it.items)
            if not vars(it).keys() & {"_as_written", "_for_delay"} and any(c._delay is not None for c in it.items):
                _settled(it, frame)
        else:
            for c in held(it):
                if c._delay is not None:
                    _refuse_member(it, c)
                stack.append(c)


@contextlib.contextmanager
def settled(root, frame: int):
    """`root` with its delays written, given back as it was."""
    try:
        if root is not None:
            settle(root, frame)
        yield
    finally:
        stack = [root] if root is not None else []
        while stack:
            it = stack.pop()
            if "_as_written" in vars(it):
                _put(it, *vars(it).pop("_as_written"))
            if it._delay is not None:
                vars(it)["_at"] = None
            stack.extend(held(it))


def _settled(group, frame: int) -> None:
    sites = [group._site_of(i) for i in range(len(group.items))]
    out, at, lasts = [], [], []  # the items, where each was placed, and how long it lasts
    for c, site in zip(group.items, sites, strict=True):
        d, its = c._delay, _lasts(c, frame)
        if d is None:
            out.append(c)
        elif not isinstance(d, tuple) and d < 0:
            if not out or not isinstance(group, Sequential):
                _refuse_before(c, d, group, 0)
            back = -_flicks(d, frame)[0]
            if (most := _all(lasts)[1]) is not None and most < back:
                _refuse_before(c, d, group, most)
            k = len(out) - 1  # the first that may still run when `c` starts
            while k > 0 and _all(lasts[k:])[0] < back:
                k -= 1
            before = out[k] if k + 1 == len(out) else _made(Sequential(*out[k:]), c)
            vars(c)["_at"] = TimePoint(before, "end") - -d
            its = _then(_all(lasts[k:]), d, its, frame)
            out[k:], at[k:], lasts[k:] = [_made(Parallel(before, c), c)], [], []
        elif isinstance(group, Sequential):
            out += [_wait(c), c]
            at.append(site)
            lasts.append(_flicks(d, frame))
        else:
            out.append(_made(Sequential(_wait(c), c), c))
        at.append(site)
        lasts.append(its)
    vars(group)["_as_written"] = [*group.items], sites
    _put(group, out, at)


def _put(group, items: list, sites: list) -> None:
    list.__setitem__(group.items, slice(None), items)  # in the author's list, played or not
    vars(group)["_sites"] = sites


def _wait(item):
    d = item._delay
    wait = _made(Hold() if isinstance(d, tuple) and d[1] is None else Wait(d), item)
    if isinstance(d, tuple):
        vars(wait)["length"] = ("elastic", *d)
    vars(wait)["_written_as"] = as_given(item)
    return wait


def as_given(item) -> str:
    d = item._delay
    return f"{_written(item).removesuffix('...')}.delay({d if isinstance(d, tuple) else f'{float(d):g}'})"


def _made(new, item):
    vars(new).update(site=item._delay_site, _for_delay=True)
    return new


# -- how long an item lasts: the least and the most Flicks, whole frames, and None where nothing says ----------------
def _lasts(it, frame: int) -> tuple:
    from palladion.narration.narration import Narration

    if isinstance(it, Narration):
        n = None if it.entry is None else -(-it.duration_flicks // frame) * frame
        return n or 0, n
    if isinstance(it, Sequential):
        least, most = 0, 0
        for x in it.items:
            least, most = _then((least, most), x._delay or 0, _lasts(x, frame), frame)
    elif isinstance(it, Parallel):
        each = [_then((0, 0), x._delay or 0, _lasts(x, frame), frame) for x in it.items]
        least, most = (None if None in n else max(n) for n in zip((0, 0), *each))
    else:
        try:
            kind, *length = it.length if isinstance(it, Animation) else ("elastic", 0, None)
            least, most = _flicks(length[0] if kind == "fixed" else tuple(length), frame)
        except DiagnosticError:  # as long as an equation that is not compiled has glyphs
            least, most = 0, None
    return least, None if it._at is not None or it._until is not None or it._stands_for() is not None else most


def _flicks(d, frame: int) -> tuple:
    """Those of a length or a delay."""
    if isinstance(d, tuple):
        return T.to_flicks(d[0]), None if d[1] is None else T.to_flicks(d[1])
    iv = T.make_interval(abs(d), frame=frame)
    return (iv.min, iv.max) if d >= 0 else (-iv.max, -iv.min)


def _then(ends, d, lasts, frame: int) -> tuple:
    """When all is over that ran until `ends` and what then, with the delay `d`, `lasts` so long."""
    return tuple(None if None in x else max(x[0], sum(x)) for x in zip(ends, _flicks(d, frame), lasts))


def _all(lasts: list) -> tuple:
    return tuple(None if None in n else sum(n) for n in zip((0, 0), *lasts))


def _refuse_before(item, d, group, lasts: int) -> None:
    said = as_given(item)
    play = "_a_play" in vars(group)
    if isinstance(group, Sequential) and lasts:
        s = lasts / T.FLICKS_PER_SECOND
        why, fix = (f"would start {-float(d) - s:.4g} s before the Sequential it is in: all that stands before it there "
                    f"lasts {s:.4g} s", f"Write .delay({-s:g}) or more.")
    elif isinstance(group, Sequential) and not play:
        why, fix = ("would start before the Sequential it is in, whose first action it is",
                    "Give the delay to the Sequential, or put the action after the one it is to overlap.")
    else:
        why = f"would start before the {'play' if play else 'Parallel'} it is in"
        fix = f"A delay below zero overlaps the action before it in a Sequential: Sequential(first, {said})."
    raise DiagnosticError("TIMING_CONFLICT", f"{said} {why}.", *item._delay_site[:2], fix=fix)


def _refuse_member(group, item) -> None:
    said = as_given(item)
    kind = type(group).__name__
    if isinstance(group, AnimationGroup):
        raise ValueError(f"{said}: a member of a {kind} starts where the group's lag_ratio puts it. Write the members in a "
                         "Parallel or a Sequential, or give the delay to the group")
    raise ValueError(f"{said}: a {kind} plays what it holds from its own start. Give it the delay: {kind}(...).delay(...)")
