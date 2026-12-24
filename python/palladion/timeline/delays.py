"""`.delay(s)`: an action starts `s` seconds after it would otherwise start.

In a play or a `Parallel` it would start with the others, in a `Sequential` when all that stands before it is over. So a
delay is a wait put before the action, and one below zero, which only a `Sequential` can give, has the action start
beside what stands before it, that long before its end. `settle` writes both, in the tree itself, as an author would
without the word:

    Parallel(a, b.delay(s))         Parallel(a, Sequential(Wait(s), b))
    Sequential(a, b.delay(s), c)    Sequential(a, Wait(s), b, c)
    Sequential(a, b.delay(-s), c)   Sequential(Parallel(a, b.at(a.end - s)), c)

A play is settled when it is played, a `scene.timeline` for each hand-over, which gives it back as it was written. A copy
is one of what was written.
"""

from __future__ import annotations

import contextlib

from palladion.core import timing as T
from palladion.ir.diagnostics import DiagnosticError

from .animation import Animation, Hold, Parallel, Sequential, TimePoint, Wait, _Group, held
from .composition import AnimationGroup, _written


def settle(item) -> None:
    """Writes the delays of all that `item` holds as waits and anchors."""
    stack = [item]
    while stack:
        it = stack.pop()
        if isinstance(it, _Group):
            stack.extend(it.items)
            if any(c._delay is not None and c._at is None for c in it.items):
                _settled(it)
        else:
            for c in held(it):
                if c._delay is not None:
                    _refuse_member(it, c)
                stack.append(c)


@contextlib.contextmanager
def settled(root):
    """`root` with its delays written, given back as it was."""
    try:
        if root is not None:
            settle(root)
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


def _settled(group) -> None:
    sites = [group._site_of(i) for i in range(len(group.items))]
    out, at = [], []  # the items, and where each was placed
    for c, site in zip(group.items, sites, strict=True):
        d = c._delay
        if d is None or c._at is not None:
            out.append(c)
        elif not isinstance(d, tuple) and d < 0:
            if not out or not isinstance(group, Sequential):
                _refuse_before(c, d, group, 0)
            k = _back(out, d)
            if k == 0 and (lasts := _length(out, longest=True)) is not None and lasts < T.to_flicks(-d):
                _refuse_before(c, d, group, lasts)
            before = out[k] if k + 1 == len(out) else _made(Sequential(*out[k:]), c)
            pin = TimePoint(before, "end") - -d
            vars(c)["_at"] = pin
            out[k:], at[k:] = [_made(Parallel(before, c), c)], []
        elif isinstance(group, Sequential):
            out += [_wait(c), c]
            at.append(site)
        else:
            out.append(_made(Sequential(_wait(c), c), c))
        at.append(site)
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
    vars(new)["site"] = item._delay_site
    return new


def _back(items: list, d) -> int:
    """How many of `items` are over before the last `-d` seconds of them begin, however long they last."""
    k = len(items) - 1
    while k > 0 and _length(items[k:], longest=False) < T.to_flicks(-d):
        k -= 1
    return k


def _length(items: list, *, longest: bool) -> int | None:
    """The Flicks that `items` last, one after another: the most (None where nothing says), or the least."""
    from palladion.narration.narration import Narration

    def of(it):
        if longest and (it._at is not None or it._until is not None or it._stands_for() is not None):
            return None
        if isinstance(it, Narration):
            return it.duration_flicks if it.entry is not None else None if longest else 0
        if isinstance(it, Sequential):
            return _length(it.items, longest=longest)
        if isinstance(it, Parallel):
            each = [of(x) for x in it.items]
            return None if None in each else max(each, default=0)
        try:
            kind, lo, *hi = it.length if isinstance(it, Animation) else ("elastic", 0, None)
        except DiagnosticError:  # as long as an equation that is not compiled has glyphs
            return None if longest else 0
        most = lo if kind == "fixed" else hi[0]
        return T.to_flicks(lo) if not longest else None if most is None else T.to_flicks(most)

    each = [of(x) for x in items]
    return None if None in each else sum(each)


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
