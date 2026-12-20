"""Observation time belongs to the chart, not the surrounding scene."""

from palladion import expr as X
from palladion.expr.containers import expressions, mapped
from palladion.mobject import ValueTracker
from palladion.mobject.typeset import Typeset
from palladion.rate import linear
from palladion.tex.matrix import KeyedGroup


COLORS = ("#338ced", "#e76624", "#b6388a", "#12b176")


def track(values, phase):
    """Piecewise linear between observations; hit integer knots exactly.

    The evaluator normalizes by the domain then multiplies by the interval
    count. A binary span makes both exact; extend the final hold, not the
    time of any observation. In particular a zero share stays exactly zero.
    """
    if all(x == values[0] for x in values):
        return values[0]
    span = 1 << (len(values) - 2).bit_length()
    knots = [*values] + [values[-1]] * (span + 1 - len(values))
    return X.sampled(X.SampledTable(0, span, knots), phase)


class PhasedChart(KeyedGroup):
    def __init__(self, *, key):
        super().__init__(key=key)
        self.phase = ValueTracker(0., key=self.child_key("phase"))
        self._phase_read = self.phase.value

    def advance(self, *, run_time=1., rate_func=linear):
        """Play the next observation. Animate phase back to retrace the transition."""
        return self.phase.animate(run_time=run_time, rate_func=rate_func).increment_value(1.)

    def _copy_companions(self):
        return [*super()._copy_companions(), self.phase]

    def _copied(self):
        """Redirect only the private clock; external controls still name the same nodes.

        A normal copy shares immutable expressions. Here their Read leaves
        can refer to a tracker which was itself copied. Substitute once for
        both the editable geometry and the lowered values a build reads.
        """
        super()._copied()
        source = self._phase_read.owner.node
        self._phase_read = self.phase.value

        def leaf(e):
            if e.op == X.Op.Read and e.owner.node is source:
                return self._phase_read

        members = self.get_family()
        fields = ("_pts", "start", "end", "arc_center", "angle", "start_angle", "shares")
        attrs = [{k: vars(m)[k] for k in fields if k in vars(m)} for m in members]
        nodes = [m.node for m in members if m.node is not None]
        props = [n.stated_properties() for n in nodes]
        geometry = [vars(n).get("points") for n in nodes]
        roots = expressions((attrs, props, geometry), [])
        remap = dict(zip(map(id, roots), X.replace_leaves(roots, leaf), strict=True))
        for m, values in zip(members, attrs):
            vars(m).update(mapped(values, remap))
        for n, values, points in zip(nodes, props, geometry):
            n.replace_stated_properties(mapped(values, remap))
            if points is not None:
                n.points = mapped(points, remap)
        for m in members:
            if isinstance(m, Typeset) and (c := vars(m).get("_correction")) is not None:
                m._correction = (c[0], m._mark())
