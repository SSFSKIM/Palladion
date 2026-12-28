"""`Do(x.method)` gives `x` what the method is worked out to give it as the script is read (a new shape, another
object's look, a count one higher), unless an animation holds the change as it is. What the film does to `x`, or to
what the method reads, before that moment or beside it is not in it, so the build refuses such a `Do`: a line of its
own between two plays is worked out where it stands."""

from __future__ import annotations

from palladion.ir.diagnostics import DiagnosticError


def refuse(compiler) -> None:
    from palladion.mobject.membership import reachable

    from .asked import reaches
    from .composition import AnimationGroup
    from .regroup import _items
    from .script_state import _where, _written

    leaves = [it for it in compiler.items if hasattr(it, "mobjects") and not isinstance(it, AnimationGroup)]
    worked = [it for it in leaves if "_from" in vars(it)]
    if not worked:
        return
    plays: dict = {}  # an item -> the play that holds it, and how many it holds
    for k, play in enumerate(compiler.s._plays):
        its = _items([play])
        plays.update((id(it), (k, len(its))) for it in its)

    def play_of(it) -> tuple:
        while id(it) not in plays:
            it = compiler.places[id(it)].parent
            if it is None:
                return 0, 0
        return plays[id(it)]

    changes: dict = {}
    for it in worked:
        (k, count), found = play_of(it), it._from
        if count == 1 and k == found.plays:  # a line: nothing plays with it, and it was worked out there
            continue
        ids = {id(m) for h in found.objects for m in reachable([h])}
        for other in leaves:
            if other is it or not found.plays <= play_of(other)[0] <= k or other.__dict__.get("_from") is found:
                continue
            if id(other) not in changes:
                changes[id(other)] = _changes(other)
            changed, of = changes[id(other)]
            if not changed or found.of.isdisjoint(of) or compiler.before(it, other):
                continue
            if not changed.keys().isdisjoint(ids) or found.functions and reaches(found.functions, set(changed)):
                name, x = it._read_at_line, it.mobjects[0]
                h = next((m for k, m in changed.items() if k in ids), x)
                raise DiagnosticError(
                    "MANIM_FORM_UNSUPPORTED", f"Do({name}) gives {x!r} what {name}(...) comes to as it is written, and "
                    f"{_written(other)} at {_where(other.site)} changes {h!r} before that, or beside it. Write "
                    f"`x.{name}(...)` on a line of its own, after the play it is to follow", *it.site[:2])


def _changes(item) -> tuple:
    """`({id: object}` of what `item` leaves changed, what of them: "look", "place"`)`."""
    from palladion.animation.movement import MoveAlongPath
    from palladion.animation.rotation import Rotate, Rotating
    from palladion.mobject.animate import AnimationBuilder
    from palladion.mobject.membership import reachable

    from .script_state import _NOOP, ScriptState, _touched

    if ScriptState._decide(item, None).kind == _NOOP:
        return {}, ()
    of = ("place",) if isinstance(item, (Rotate, Rotating, MoveAlongPath)) else ("look", "place")
    if isinstance(item, AnimationBuilder):
        views = item._views.views.values()
        if any(v._paint or v.__dict__.get("_cast_ends") for v in views) != (moves := any(v._ops or v._values for v in views)):
            of = ("place",) if moves else ("look",)
    tracker = vars(item).get("tracker")
    return {id(m): m for m in reachable([*_touched(item), *([] if tracker is None else [tracker])])}, of


__all__ = ["refuse"]
