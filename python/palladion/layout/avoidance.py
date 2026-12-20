"""Placement over a swept interval and a cueable change of placement."""

from palladion.mobject.handle import Mobject, _guard_edit
from palladion.mobject.stepping import guard_score
from palladion.rate import linear, smooth
from palladion.timeline.animation import Animation


def _node(handle):
    if not isinstance(handle, Mobject) or handle.node is None:
        raise TypeError("avoidance needs an individual object or an owner, not a selection or collection")
    return handle.node


def avoid(label, *obstacles, candidates, clearance):
    """Place label at the first candidate proven clear until its next Rechoose.

    Candidate (x, y) origins are in the parent's frame. The label's own
    shift is added to that placement. Clearance is a positive distance in
    frame units. Include the obstacles in the scene as usual: naming one
    here neither shows it nor alters its paint order.
    """
    guard_score("avoid")
    if candidates is None:
        raise ValueError("avoid needs at least one candidate")
    node = _node(label)
    _guard_edit(label)
    node.set_avoid(candidates, [_node(m) for m in obstacles], clearance=clearance)
    return label


class Rechoose(Animation):
    """Move to the first safe candidate for the coming interval.

    The build checks the journey too. A zero-duration change steps at
    the cue. No translation is written, so an authored shift still applies.
    """

    def __init__(self, label, *, run_time=1., rate_func=smooth, key=None):
        if _node(label).avoid is None:
            raise ValueError("Rechoose needs a label placed with avoid(...)")
        super().__init__(label, run_time=run_time, rate_func=rate_func, key=key)

    def _write_clips(self, compiler, interval):
        rate = None if interval.max == 0 or self.rate_func is linear else self.rate_func
        compiler.core.rechoice(_node(self.mobject), during=interval, rate=rate, site=self.site)
