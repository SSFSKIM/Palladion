"""What is worked out frame by frame over the whole film (`P.Spring`, a rig's loose chains, which of several drawings shows).

A tracker says so by `node._stepped`, a `Stepped`: the writes of one moment, made when the frame's length is known. The
compile finds those the scene reads and gives each its step clip from the film's first frame to its last, after every
updater of the author's has run in a frame and before a trail takes its point. Among themselves they run in the order they
were made: one that reads another made later has that one's value a frame late."""

from __future__ import annotations

import itertools
import sys

from palladion.core import Tracker
from palladion.core import nodes as N
from palladion.ir.diagnostics import DiagnosticError

_AFTER = 1e29  # after every updater's rank, before the trails' (`trails._FAR`)
_MADE = itertools.count()


class Stepped:
    """`writes(dt)`: `[(tracker, step), ...]`, which read each other as the frame before left them (`Node.step`). `hold`: a value
    stands for the whole of its frame."""

    def __init__(self, writes, hold: bool = False):
        self.writes, self.hold, self.seq = writes, hold, next(_MADE)


def refuse_joint(node, item) -> None:
    """Refuses `item`, which would put a joint or a mark of a figure somewhere (`rig.points.Place`): its limb says where it is."""
    name = node._follows
    raise NotImplementedError(
        f"{type(item).__name__} at {item.site[0]}:{item.site[1]} moves the figure's {name!r}, which goes where its limb takes it. Have it reach "
        f"for something that moves: `d = P.Dot(fill_opacity=0).move_to(figure[{name!r}])`, `figure[{name!r}].reach(d.live.get_center())`, "
        "then this animation of `d`; or turn the joints (`figure.animate.set_pose(...)`)")


def clash(compiler) -> None:
    """Refuses two plays that move one control of a figure at once, by the control's name."""
    seen = {}
    for n, _ in list(compiler.touched.values()):
        called = n.__dict__.get("_called")
        if called is None or id(n) in seen:
            continue
        seen[id(n)] = n
        writers = compiler.writers(n, "value")
        for i, b in enumerate(writers):
            a = next((a for a in writers[:i] if not compiler.before(a, b) and not compiler.before(b, a)), None)
            if a is not None:
                (figure, control), (file, line) = called, a.site[:2]
                raise DiagnosticError(
                    "PROPERTY_CONFLICT", f"{type(a).__name__} at line {line} and {type(b).__name__} at line {b.site[1]} move {control!r} of "
                    f"{figure} at the same time.", *b.site[:2],
                    fix="put both in one act, `P.Act(figure, {.3: A | B})`, leave it out of one of the poses (`pose.only(\"right arm\")`), or "
                    "begin the second when the first has ended.")


def emit(compiler, more=()) -> None:
    """`more`: values that nothing in the scene reads yet."""
    core = compiler.core
    if core.timeline is None:
        return
    clash(compiler)
    from .footage import followed
    from .presence import _reads_in_scene

    dt = 1.0 / float(core.frame_rate)
    along = [] if (shoved := sys.modules.get("palladion.rig.shoved")) is None else shoved.trackers(compiler)  # they place groups that are only put round things after this
    found, seen = [r.node for r in _reads_in_scene(core.root, (*compiler.extra_exprs, *followed(compiler)))] + [n for n, _ in compiler.touched.values()] + [*more, *along], set()
    done = set()
    while found:
        n = found.pop()
        if id(n) in seen:
            continue
        seen.add(id(n))
        if not isinstance(n, Tracker):
            continue
        how = n.__dict__.get("_stepped")
        if how is not None and id(how) not in done:
            done.add(id(how))
            updater = N.Updater(key=(_AFTER, how.seq))
            for node, step in how.writes(dt):
                compiler._enroll(node)
                clip = node.step("value", step, during=core.timeline, updater=updater, hold=how.hold, site=node.site)
                compiler._exprs(clip)
                if node.parent is None:
                    core.root.add(node)  # where the trails find that the film's updaters are keyed
                found += [r.node for r in _reads_in_scene(node, ())]
        else:
            found += [r.node for r in _reads_in_scene(n, ())]
