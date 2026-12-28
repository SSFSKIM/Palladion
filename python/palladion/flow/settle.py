"""What a `Flow` leaves to the end of the compile, when every clip is written: how far has been gone at each moment.

The way gone is the sum of the speed over the film, divided by how much longer the line is than it was made. Where neither
changes it is their product with the time, and nothing is stepped. Else it is stepped a frame at a time as the package is
built, by the trapezium between two frames, and a frame reads what was found (`Node.step`): how far each thing has come is
then a number of the scene's time, whatever the speed follows. What takes a film from one speed to another in 20 frames is
summed 20 times, exactly for a change that is even and to a part in 10,000 of the way for an eased one.

A course has one owner in the tree, the node of its flow. A copy that a script makes has one of its own, which up to that line
of the script has gone as the original's had (`Course.past`), and so has what an edit keeps of a flow off stage, as it finds it
(`Course.kept_by`)."""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.core import PLACING, Tracker
from palladion.core.nodes import Updater
from palladion.core.reach import interval_frames
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.expr import Expr, Op
from palladion.ir import schema_fb as fb
from palladion.mobject.animate import FLOWS
from palladion.mobject.own_time import Word
from palladion.mobject.values import fold, is_expr
from palladion.three_d.copies import stand_close
from palladion.timeline.presence import _subtree

from .start import Begins, placed, stands
from .ways import _refuse

_AWAY = 1e30  # the rate of a flow that is not on the scene


def settle(compiler) -> None:
    """Settles every flow of the scene; asked once a compile, before what the scene reads is put on it."""
    if not FLOWS[0]:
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
    found.sort(key=_forebears)  # a copy after what it is of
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
    for n in found:
        n.course.settled = None


def _forebears(node) -> int:
    n, course = 0, node.course
    while course.past is not None:
        n, course = n + 1, course.past[0]
    return n


def _past(compiler, course) -> tuple | None:
    """What a course is a copy of and the frame of its line, where the film has that too."""
    while course.past is not None:
        of, point = course.past
        if (interval := compiler.intervals.get(id(point.item))) is None:
            return None
        if of.settled is compiler:
            frames, _ = interval_frames(compiler.core, compiler.table_frames, compiler.known_frames)
            return of, frames[id(interval)][1]
        course = of  # which is not in the film: what that one is of
    return None


def _settle(compiler, node, course, updaters: list) -> None:
    course.refresh(node)
    if compiler.only is None:
        _refuse_bent(compiler, course)
        _refuse_left_behind(compiler, course)
    course.frame.of(node if not _stands_still(node) or not _as_made(node) else None)
    course.lay(_stands_still)
    course.settled = compiler
    pace, leaving = course.values
    core, line, seconds = compiler.core, compiler.core.timeline, compiler.core.frame / FLICKS_PER_SECOND
    of, since = _past(compiler, course) or (None, 0) if line is not None else (None, 0)
    if of is not None and [g for g in of.group] != [g for g in course.group]:
        of = None
    course.shuts = _shuts(compiler, leaving, of, since) if line is not None else []
    seen = X.lift(True)
    if not course.full or course.how["at"] is not None:  # they begin as they come on the scene
        seen = _seen(course.seen)
    waits = seen.has_time
    course.rates = []  # of each its value where that is so much a second and what it was at the start, else None
    for g, (gone, longer) in enumerate(course.groups()):
        rate = fold(X.lift(pace.read("value") if not _still_node(pace) else _now(pace.read("value"))) / longer)
        core.enroll(gone)
        was = None if of is None else of.rates[g]
        if line is None or not waits and not _moves(rate) and (of is None or was is not None):
            rate = _now(rate)
            begins = 0.0 if of is None else was[1] + (was[0] - rate) * since * seconds
            course.rates.append((rate, begins))
            gone.value = (fold(rate * X.time() + begins), 0.0)
            continue
        now = X.where(seen, rate, _AWAY) if waits else X.lift(rate)
        course.rates.append(None)
        gone.value = (0.0, now)

        def step(s, now=now, before=None if of is None else of.gones[g][0]):
            so_far = s.value[0] + _between(s.value[1], now, waits) * s.dt
            return (so_far if before is None else X.where(s.elapsed < (since + .5) * seconds, before.read("value"), so_far)), now

        gone.step("value", step, during=line, updater=updaters[0])

    def mark(frame: int) -> list:
        """How far had been gone at a frame, by group of ways, held from there on."""
        got = []
        for g, ((gone, _), rate) in enumerate(zip(course.groups(), course.rates, strict=True)):
            if rate is not None and not any(map(is_expr, rate)):
                rate = rate if of is None or frame >= since else of.rates[g]
                got.append(rate[0] * frame * seconds + rate[1])
                continue
            t = Tracker(type_name="FlowMark")
            t.value = (0.0, 0.0)
            core.enroll(t)
            t.step("value", lambda s, gone=gone: (X.where(s.elapsed < (frame + .5) * seconds, gone.read("value"), s.value[0]), 0.0),
                   during=line, updater=updaters[1])
            got.append(t.read("value"))
        return got

    course.shut([(mark(a), None if b is None else mark(b), (a - .5) * seconds, None if b is None else (b - .5) * seconds)
                 for a, b in course.shuts])
    course.reseat()
    course.rows.table.begins = Begins(course.rows.table)
    node.thins = stand_close(node.sides, course.rows)


def _above(node):
    while (node := node.parent) is not None:
        yield node


def _between(was, now, waits: bool):
    """The rate from one frame to the next: none until the flow is there."""
    mean = (was + now) / 2
    return mean if not waits else X.where(X.logical_or(was >= _AWAY, now >= _AWAY), 0.0, mean)


def _shuts(compiler, leaving, of, line: int) -> list:
    """From which frame to which none leaves the start; the last may have no end. `of`: what this is a copy of, made at the frame `line`."""
    said = [(0, fold(leaving.base("value")[0]))]
    if of is not None:
        said = [(0, 1.0), *(at for a, b in of.shuts for at in ((a, 0.0), (b, 1.0)) if at[0] is not None and at[0] < line), (line, said[0][1])]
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


def _refuse_bent(compiler, course) -> None:
    """Refuses a path whose shape an animation changes while things flow along it, or before that: Python has the shape it was made
    with."""
    shown = None
    for way in course.ways:
        writers = [] if way.node is None else [(it, True) for it in compiler.writers(way.node, "geometry")] if hasattr(compiler, "authors") else []
        for it in getattr(compiler, "items", ()) if way.node is not None else ():
            if getattr(it, "_changes_shape", False) and any(h.node is way.node for h in _bends(it)):
                writers.append((it, getattr(it, "_stays", False)))  # any other leaves another object in its place, which has its own shape
        for w, stays in writers:
            interval = compiler.intervals.get(id(w))
            if interval is not None:
                frames, _ = interval_frames(compiler.core, compiler.table_frames, compiler.known_frames)
                shown = _shown(course.seen, frames) if shown is None else shown
                since, until = frames[id(interval)]
                if not any(b > since and (stays or a < until) for a, b in shown):
                    continue
            at = f" at {w.site[0]}:{w.site[1]}" if getattr(w, "site", None) else ""
            _refuse(f"things flow along {way.said}, and {type(w).__name__}{at} changes its shape: how far along it each is would be known "
                    "only once that is worked out.", "Let them flow along `line.copy()`, which keeps the shape and need not be on the scene. For "
                    "a line that bends while they flow, draw it by values that change, `P.Line(a.live.get_center(), b.live.get_center())` or "
                    "`ax.plot(lambda x: k.value * x**2)`: they follow it. A move, a turn and a size need nothing.")


def _refuse_left_behind(compiler, course) -> None:
    """Refuses the mask of a layer that goes somewhere without the line on which the mask's things stay."""
    mask = course.seen
    while mask is not None and mask.group_part != fb.Part.Mask:
        mask = mask.parent
    if mask is None or mask.parent is None or course.kept is not None or not hasattr(compiler, "authors"):
        return
    layer = [mask.parent, *_above(mask.parent)]
    for k, way in enumerate(course.ways):
        line = [] if way.node is None else [way.node, *_above(way.node)]
        if any(n is mask.parent for n in line):
            continue
        alone = "" if course.masked is None or _went_alike(*course.masked[k], stands(mask.parent), placed(way)) else "was moved"
        if not alone:
            moves, goes = (_moved_by(compiler, a, b) for a, b in ((layer, line), (line, layer)))
            alone = next((f"moves{f' at {w.site[0]}:{w.site[1]}' if getattr(w, 'site', None) else ''}"
                          for w, span in moves if all(w is not v and span != other for v, other in goes)), "")
        if alone:
            _refuse(f"the things that flow along {way.said} are the mask of a layer that {alone} without that line: they stay where the "
                    "line is, so the layer would not show where it goes.", "Put the line into the layer too, `layer.add(line)`; one of "
                    "`stroke_width=0` is not drawn. Or leave the layer where it is and move what it shows, `picture.animate.shift(...)`.")


def _went_alike(layer, line, layer_now, line_now) -> bool:
    """Whether a line has gone as a layer has since the one stood so, 3 by 4, and the other had these points; true where that isn't known."""
    if line.shape != line_now.shape or not all(np.isfinite(M).all() for M in (layer, line, layer_now, line_now)) or not abs(np.linalg.det(layer[:, :3])) > 1e-12:
        return True
    by = np.vstack((layer_now, (0, 0, 0, 1))) @ np.linalg.inv(np.vstack((layer, (0, 0, 0, 1))))
    return bool(np.allclose(line @ by[:3, :3].T + by[:3, 3], line_now, atol=1e-6))


def _moved_by(compiler, these: list, others: list) -> list:
    """What moves one of `these` nodes that is none of the `others`, and from which frame to which."""
    frames, _ = interval_frames(compiler.core, compiler.table_frames, compiler.known_frames)
    found = {id(w): w for n in these if all(n is not m for m in others) for p in PLACING for w in compiler.writers(n, p)}
    return [(w, frames[id(i)] if (i := compiler.intervals.get(id(w))) is not None else None) for w in found.values()]


def _bends(item) -> list:
    """The objects in whose place an animation draws one shape that becomes another."""
    from palladion.morph.kin import TransformFromCopy

    a, b = getattr(item, "mobject", None), getattr(item, "target_mobject", None)
    ends = (a,) if getattr(item, "_stays", False) else (b,) if isinstance(item, TransformFromCopy) else (a, b)
    return [h for end in ends if end is not None for h in end.get_family()]


def _shown(node, frames: dict) -> list:
    """From which frame to which, that one not included, a node is on the scene, as far as Python can tell."""
    out = [(0, np.inf)]
    while node is not None:
        base, clips = fold(node.base("visible")), node.clips("visible")
        if not is_expr(base) and all(c.start == c.end and not any(map(is_expr, c.end or (None,))) for c in clips):
            steps = [(0, float(base)), *sorted(((frames[id(c.interval)][0], float(c.end[0])) for c in clips), key=lambda s: s[0])]
            spans = [(a, b) for (a, v), (b, _) in zip(steps, [*steps[1:], (np.inf, 0.0)], strict=True) if v > 0 and b > a]
            out = [(max(a, c), min(b, d)) for a, b in out for c, d in spans if max(a, c) < min(b, d)]
        node = node.parent
    return out


__all__ = ["settle"]
