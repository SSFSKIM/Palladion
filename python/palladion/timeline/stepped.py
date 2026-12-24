"""What is worked out frame by frame over the whole film (`P.Spring`, a rig's loose chains, which of several drawings shows).

A tracker says so by `node._stepped`, a `Stepped`: the writes of one moment, made when the frame's length is known. The
compile finds those the scene reads and gives each its step clip from the film's first frame to its last, after every
updater of the author's has run in a frame and before a trail takes its point. Among themselves they run in the order they
were made: one that reads another made later has that one's value a frame late."""

from __future__ import annotations

import itertools

from palladion.core import Tracker
from palladion.core import nodes as N

_AFTER = 1e29  # after every updater's rank, before the trails' (`trails._FAR`)
_MADE = itertools.count()


class Stepped:
    """`writes(dt)`: `[(tracker, step), ...]`, which read each other as the frame before left them (`Node.step`). `hold`: a value
    stands for the whole of its frame."""

    def __init__(self, writes, hold: bool = False):
        self.writes, self.hold, self.seq = writes, hold, next(_MADE)


def emit(compiler) -> None:
    core = compiler.core
    if core.timeline is None:
        return
    from .presence import _reads_in_scene

    dt = 1.0 / float(core.frame_rate)
    found, seen = [r.node for r in _reads_in_scene(core.root, compiler.extra_exprs)] + [n for n, _ in compiler.touched.values()], set()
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
