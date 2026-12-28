"""An item with a transform of its own, in its slot of a layout and out of it (C3 AD11).

A layout boxes a path or a group wherever its points are. A text, an equation and a layout inside
another have a node transform, which the engine adds to the slot. Where such a handle was put
before it joined (`move_to`, `arrange`, an area) is no offset from the slot, and what its author
shifted it by since is. So each keeps that shift, `_shifted`, with where it stood when it was
recorded. Every edit of a handle keeps the record; what else writes the transform says what it means
(a copy takes the place it is drawn at, `copy_slot`, `copied_at_pose`), and a number the author
assigns to the node is an offset as it was. `to_slot` takes the rest off as the handle gets a slot,
and keeps it for `from_slot`, which puts it back where the handle has a slot no more: it leaves the
layout or its flow, where a path is drawn at its own points."""

from __future__ import annotations

from contextlib import contextmanager

import numpy as np

from .frame import add, affine_vector, authored, mul
from .values import is_expr, split_constant

_NONE = (0.0, 0.0, 0.0)


def _slotted(handle) -> bool:
    if handle._PATH:  # boxed wherever its points are
        return False
    from palladion.mobject.typeset import Typeset  # a relative name costs more here: it is asked of every edit

    return handle.node is not None and (isinstance(handle, Typeset) or (handle._owns_members() and handle.RIGID))


def _stands(handle) -> tuple:
    """`handle`'s translation without a typeset's automatic centring."""
    from palladion.mobject.typeset import Typeset

    t = authored(handle.node, "translation")
    centring = handle._correction_now() if isinstance(handle, Typeset) else None
    return tuple(t) if centring is None else tuple([add(a, mul(-1.0, c)) for a, c in zip(t, centring, strict=True)])


def _less(a, b) -> float | None:
    """`a - b` where it is a number: both numbers, or what they follow is one."""
    if type(a) is float and type(b) is float:
        return a - b
    (f, x), (g, y) = split_constant(a), split_constant(b)
    return x - y if f is g else None


def _apart(at, now) -> bool:
    return any([(d := _less(a, b)) is None or abs(d) > 1e-9 for a, b in zip(at, now, strict=True)])


def shifted(handle) -> tuple:
    """What `handle`'s author shifted it by since it was last put somewhere, in its own coordinates."""
    return _shifted_from(handle, _stands(handle))


def _shifted_from(handle, now: tuple) -> tuple:
    """`shifted`, where the caller has where `handle` stands `now`."""
    v, at = handle.__dict__.get("_shifted", (None, None))
    return now if v is None or _apart(at, now) else v


_LATER: list = [None]


@contextmanager
def edited_together(carriers):
    """Around an edit of all of `carriers`: what one of them goes by another of them for (a mark by what it lies on) is asked `after`
    each has been edited."""
    was, _LATER[0] = _LATER[0], []
    try:
        yield
        later = _LATER[0]
    finally:
        _LATER[0] = was
    for ask in later:
        ask(carriers)


def after(ask) -> None:
    """Calls `ask(carriers)` once the edit under way has reached all that it edits; not at all where it edits one object alone."""
    if _LATER[0] is not None:
        _LATER[0].append(ask)


def note_edit(handle, edit, v=None, L=None) -> None:
    """Runs `edit` on `handle`, a base edit that shifts it by `v`, or maps it by `L`, and keeps its
    record of its author's shifts: a map about its own middle leaves them as they are."""
    if not _slotted(handle) or getattr(type(handle), "_IS_VIEW", False):  # `handle.is_view`
        edit()
        return
    at = _stands(handle)
    was = _shifted_from(handle, at)
    edit()
    now = _stands(handle)
    if v is not None:
        was = [add(a, b) for a, b in zip(was, v, strict=True)]
    elif L is not None and any([is_expr(x) or x != 0 for x in was]) and _apart(at, now):
        was = affine_vector(L, was, np.zeros(3))
    handle._shifted = tuple(was), now


def note_shift(handle, v=_NONE) -> None:
    """Records `v` as what the author of `handle` shifted it by, where it stands now: nothing, for
    what was put there."""
    if _slotted(handle):
        handle._shifted = tuple(v), _stands(handle)


def in_slot(handle) -> bool:
    return "_slot_place" in handle.__dict__


def to_slot(handle):
    """`handle` gets a slot: takes off where it was put before. Returns the undo, or None."""
    from .typeset import Typeset

    if in_slot(handle) or not _slotted(handle):
        return None
    t = _stands(handle)
    v = _shifted_from(handle, t)
    place = [_less(a, b) for a, b in zip(t[:2], v[:2], strict=True)]  # a layout says x and y; a depth is the item's own
    if None in place:
        place = [0.0, 0.0]  # it follows something, as its author wrote: no layout has a slot that moves
    record = handle.__dict__.get("_shifted")
    handle._slot_place = place = (*place, 0.0)
    back = _move(handle, [-x for x in place]) if any(abs(x) > 1e-9 for x in place) else None
    note_shift(handle, v)
    lines = handle._join_container() if isinstance(handle, Typeset) else None

    def undo() -> None:
        for one in (lines, back):
            if one is not None:
                one()
        handle.__dict__.pop("_slot_place", None)
        handle.__dict__.pop("_shifted", None)
        if record is not None:
            handle._shifted = record

    return undo


def from_slot(handle, *, back: bool = True):
    """`handle` has no slot any more: puts back what `to_slot` took off, unless its owner has just
    written it where it is drawn (`back=False`). Returns the undo, or None."""
    if not in_slot(handle):
        return None
    place, v, record = handle.__dict__.pop("_slot_place"), shifted(handle), handle.__dict__.get("_shifted")
    moved = _move(handle, place) if back and any(abs(x) > 1e-9 for x in place) else None
    note_shift(handle, v)

    def undo() -> None:
        if moved is not None:
            moved()
        handle._slot_place = place
        handle.__dict__.pop("_shifted", None)
        if record is not None:
            handle._shifted = record

    return undo


def copy_slot(copy, item, v) -> None:
    """`copy`, of an item of a layout, drawn where it is to be: in the slot `item` has in the copy of its
    layout, or (None) on its own; `v` is what its author shifted it by, in its coordinates now."""
    copy.__dict__.pop("_slot_place", None)
    if item is not None and in_slot(item):
        copy._slot_place = item._slot_place
    note_shift(copy, v)


def copied_at_pose(copy, real, played) -> None:
    """`copy` was made of `played`, `real` as the plays before it leave it: what a play moved was put
    where it stands."""
    if _slotted(copy) and (real.node is None or _apart(_stands(real), _stands(played))):
        note_shift(copy)


def _move(handle, v):
    """Adds `v` to the translation beneath a typeset's centring, which stays recorded; returns the undo."""
    from .typeset import Typeset

    node, t = handle.node, authored(handle.node, "translation")
    centring = handle._correction_now() if isinstance(handle, Typeset) else None

    def put(translation) -> None:
        node.translation = translation
        if centring is not None:
            handle._correction = (centring, handle._mark())

    put(tuple(add(a, b) for a, b in zip(t, v, strict=True)))
    return lambda: put(t)
