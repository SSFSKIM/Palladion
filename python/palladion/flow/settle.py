"""What a `Flow` leaves to the end of the compile, when every clip is written: how far has been gone at each moment.

The way gone is the sum of the speed over the film, divided by how much longer the line is than it was made. Where neither
changes it is their product with the time, and nothing is stepped. Else it is stepped a frame at a time as the package is
built, by the trapezium between two frames, and a frame reads what was found (`Node.step`): how far each thing has come is
then a number of the scene's time, whatever the speed follows. What takes a film from one speed to another in 20 frames is
summed 20 times, exactly for a change that is even and to a part in 10,000 of the way for an eased one."""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.core import PLACING, Tracker
from palladion.core.nodes import Updater
from palladion.core.reach import interval_frames
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.expr import Expr, Op
from palladion.mobject.own_time import Word
from palladion.mobject.values import fold, is_expr
from palladion.timeline.presence import _subtree

from .start import Begins, stands
from .ways import _refuse

_AWAY = 1e30  # the rate of a flow that is not on the scene
_ANY = [False]  # whether this process has made a Flow: until then no tree is searched for one


def settle(compiler) -> None:
    """Settles every flow of the scene; asked once a compile, before what the scene reads is put on it."""
    if not _ANY[0]:
        return
    stack, found, keepers = [compiler.core.root], [], set()
    while stack:
        n = stack.pop()
        if n.__dict__.get("course") is not None:
            found.append(n)
        elif isinstance(n, Word):
            keepers.add(id(n.of))
        stack.extend(n.children)
    # All of a film's updaters have a key or none has (`Updater`): these have one unless an updater without is there.
    keyed = found and all(c.updater.key is not None for n in _subtree(compiler.core.root) for c in n.clips() if c.kind == "step")
    for k, n in enumerate(found):  # before what an updater of the author's steps, which may follow one of them
        _settle(compiler, n, n.course, [Updater(key=(-_AWAY, 2 * k + j)) for j in range(2)] if keyed else n.course.updaters)
        if (keeper := next((a for a in _above(n) if id(a) in keepers), None)) is not None:
            for m in n.course.places():  # in a layer with time of its own, and so is where each is, whoever follows it
                compiler.core.enroll(m)
                if m.parent is not None:
                    m.parent.children[:] = [c for c in m.parent.children if c is not m]
                    m.parent = None
                keeper.add(m)


def _settle(compiler, node, course, updaters: list) -> None:
    course.refresh()
    if compiler.only is None:
        for w in course.ways:
            _refuse_bent(compiler, w)
    course.frame.of(node if not _stands_still(node) or not _as_made(node) else None)
    course.lay(_stands_still)
    pace, leaving = course.values
    core, line = compiler.core, compiler.core.timeline
    shut = _shuts(compiler, leaving) if line is not None else []
    seen = None if course.full else _seen(node)
    how = []  # the rate of each where it never changes, else None
    for gone, longer in course.groups():
        rate = fold(X.lift(pace.read("value") if not _still_node(pace) else _now(pace.read("value"))) / longer)
        core.enroll(gone)
        if line is None or course.full and not _moves(rate):
            how.append(_now(rate))
            gone.value = (fold(how[-1] * X.time()) if course.full else 0.0, 0.0)
            continue
        now = X.lift(rate) if course.full else X.where(seen, rate, _AWAY)
        gone.value = (0.0, now)
        gone.step("value", lambda s, now=now: (s.value[0] + _between(s.value[1], now, course.full) * s.dt, now), during=line, updater=updaters[0])
        how.append(None)

    def mark(frame: int) -> list:
        """How far had been gone at a frame, by group of ways, held from there on."""
        got, seconds = [], core.frame / FLICKS_PER_SECOND
        for (gone, _), rate in zip(course.groups(), how, strict=True):
            if rate is not None and not is_expr(rate):
                got.append(rate * frame * seconds)
                continue
            t = Tracker(type_name="FlowMark")
            t.value = (0.0, 0.0)
            core.enroll(t)
            t.step("value", lambda s, gone=gone: (X.where(s.elapsed < (frame + .5) * seconds, gone.read("value"), s.value[0]), 0.0),
                   during=line, updater=updaters[1])
            got.append(t.read("value"))
        return got

    course.shut([(mark(a), None if b is None else mark(b)) for a, b in shut])
    course.reseat()
    course.rows.table.begins = Begins(course.rows.table)


def _above(node):
    while (node := node.parent) is not None:
        yield node


def _between(was, now, full: bool):
    """The rate from one frame to the next: none until the flow is there."""
    mean = (was + now) / 2
    return mean if full else X.where(X.logical_or(was >= _AWAY, now >= _AWAY), 0.0, mean)


def _shuts(compiler, leaving) -> list:
    """From which frame to which none leaves the start; the last may have no end."""
    said = [(0, fold(leaving.base("value")[0]))]
    if clips := leaving.clips("value"):
        frames, _ = interval_frames(compiler.core, compiler.table_frames, compiler.known_frames)
        said += sorted(((frames[id(c.interval)][0], fold(c.end[0]) if getattr(c, "end", None) is not None else None) for c in clips), key=lambda s: s[0])
    out, since = [], None
    for frame, v in said:
        if v is None or is_expr(v):
            _refuse("a flow's stop() and start() are said at a line of the script or by P.Do.")
        if v < .5 and since is None:
            since = frame
        elif v >= .5 and since is not None:
            out.append((since, frame))
            since = None
    return out if since is None else [*out, (since, None)]


# -- what changes over the film ------------------------------------------------------------------------------------------------
def _reads(e) -> list:
    return X.reads_in([X.lift(e)])


def _still_node(node, prop: str = "value") -> bool:
    if node.clips(prop):
        return False
    base = node.base(prop)
    return not any(_moves(v) for v in (base if isinstance(base, tuple) else (base,)))


def _stands_still(node) -> bool:
    """Whether a node is where it was made all through the film, by its clips and those of all that holds it."""
    while node is not None:
        if any(not _still_node(node, p) for p in PLACING) or node.layout_item or getattr(node, "world", None) or _laid_out(node):
            return False
        node = node.parent
    return True


def _laid_out(node) -> bool:
    from palladion.core.nodes import _Container

    return isinstance(node.parent, _Container) or node.avoid is not None


def _as_made(node) -> bool:
    return bool(np.array_equal(stands(node), np.eye(3, 4)))


def _moves(e) -> bool:
    """Whether a value ever changes in the film: it has the time in it, or reads what does."""
    e = fold(e)
    if not is_expr(e) or not e.has_time:
        return False
    if any(x.op not in (Op.Read, Op.Param) and x.has_time and not x.args for x in X.leaves(e)):
        return True
    for r in _reads(e):
        if r.channel == "world":
            if not _stands_still(r.node):
                return True
        elif r.channel != "property" or not _still_node(r.node, r.node.property_names()[r.property]):
            return True
    return False


def _now(e):
    """The number that a value which never changes has."""
    def leaf(x):
        if x.op != Op.Read:
            return None
        r = x.owner
        if r.channel == "world":
            M = np.vstack((stands(r.node), (0, 0, 0, 1)))
            return X.const(float(M[r.component % 4, r.component // 4]))
        name = r.node.property_names()[r.property]
        v = r.node.base(name)
        return X.lift(_now(v[r.component] if isinstance(v, tuple) else v))

    e = fold(e)
    return fold(X.replace_leaves((e,), leaf)[0]) if isinstance(e, Expr) else e


def _seen(node) -> Expr:
    """Whether the flow is on the scene, at each moment: it and all that holds it shows."""
    out = X.lift(True)
    while node is not None:
        if node.clips("visible") or is_expr(fold(node.base("visible"))) or fold(node.base("visible")) == 0:
            out = X.logical_and(out, node.read("visible") > 0)
        node = node.parent
    return out


def _refuse_bent(compiler, way) -> None:
    """Refuses a path whose shape an animation changes: Python has the shape it was made with."""
    node = way.node
    if node is None:
        return
    writers = compiler.writers(node, "geometry") if hasattr(compiler, "authors") else []
    for it in getattr(compiler, "items", ()):
        if not getattr(it, "animations", None) and hasattr(it, "replaces"):
            writers += [it for _, new in it.replaces() if getattr(new, "node", None) is node] + \
                [it for old, _ in it.replaces() if getattr(old, "node", None) is node]
    if writers:
        w = writers[0]
        at = f" at {w.site[0]}:{w.site[1]}" if getattr(w, "site", None) else ""
        _refuse(f"things flow along {way.said}, and {type(w).__name__}{at} changes its shape: how far along it each is would be known "
                "only once that is worked out.", "Draw the line by values that change, `P.Line(a.live.get_center(), b.live.get_center())` or "
                "`ax.plot(lambda x: k.value * x**2)`, and what flows follows it; a move, a turn and a size need nothing.")


__all__ = ["settle"]
