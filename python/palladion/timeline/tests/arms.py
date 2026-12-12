"""The arms of presence, for tests (C3 AD17, stage A): a scene's wire drawn by the tree's
presence (the default, `to_wire`), by the tree's alone with the model never run
(`listpresence.TREE_ONLY`), or by the scene-list model's arm (`MODEL`), so a wrong picture
can be bisected to the arm that drew it. Nothing outside the tests reaches the model's arm.

**`provisional_z_rank` is provisional.** The model's arm writes its paint order through
one function, its order writer. Stage A's only writer is this one: it folds the model's
order into `z_index` (each node's rank among its authored `z_index` band), for tests
alone. Stage B replaces it, not extends it, with the paint-rank property C1 and main
ruled for (`PropertyId::PaintRank`, sorted after `ZIndex`); were that refused, a `z_index`
fold would be designed then. A node whose authored `z_index` is an expression is refused
here (stage C retires that refusal), and two rank steps of one node at edges that solve
to one frame are a clip overlap here: what stage C's writer must not be.
"""

from __future__ import annotations

from palladion.timeline import listpresence as LP
from palladion.timeline.presence import _Event, _name

TREE_ONLY = LP.TREE_ONLY


def provisional_z_rank(compiler, order) -> None:
    """Stage A's provisional order writer (the module's docstring): every top node the
    model's order holds gets `z_index` = its band's index (its authored `z_index` among the
    scene's distinct ones) times the width, plus its place in the order, as a base before
    the timeline and a step at each boundary where it changes; a top node no order holds
    sits below every ranked node of its band."""
    from palladion import expr as X

    root = compiler.core.root
    lists = [order.initial, *(seq for _, seq in order.steps)]
    width = max((len(x) for x in lists), default=0) + 1
    z: dict = {}

    def authored(n) -> float:
        v = n.base("z_index")
        if isinstance(v, X.Expr):
            if v.op != X.Op.Const:
                raise NotImplementedError(
                    f"{_name(n)}: its z_index is an expression, and stage A's provisional writer of the model's "
                    "paint order folds the order into z_index (stage C retires this refusal)")
            v = v.value
        return float(v)

    for n in root.children:
        z[id(n)] = authored(order.band.get(id(n), n))
    index = {v: k for k, v in enumerate(sorted(set(z.values())))}

    def value(n, pos: int) -> float:
        return float(index[z[id(n)]] * width + pos)

    base: dict = {}
    for pos, n in enumerate(order.initial):
        base[id(n)] = value(n, pos)
    for _, seq in order.steps:
        for pos, n in enumerate(seq):
            base.setdefault(id(n), value(n, pos))
    by_instant: dict = {}  # canonical instant -> (step, {id(node): (node, value)}), the latest step's
    for s, seq in order.steps:
        iv = compiler.intervals[id(s.item)]
        key = compiler.canonical(_Event(0.0, iv, s.edge, s.item, s.index))
        got = by_instant.setdefault(key, [s, {}])
        got[0] = s
        for pos, n in enumerate(seq):
            got[1][id(n)] = (n, value(n, pos))
    for n in root.children:
        n.z_index = base.get(id(n), index[z[id(n)]] * width - 0.5)
    current = {nid: v for nid, v in base.items()}
    for s, values in by_instant.values():
        iv = compiler.intervals[id(s.item)]
        point = iv.start if s.edge == "start" else iv.end
        for nid, (n, v) in values.items():
            if current.get(nid) == v:
                continue
            current[nid] = v
            compiler.current = s.item
            step = compiler.core.beat(0, label="placement", site=s.item.site)
            compiler.core.constrain(point, step.start, lo=0, hi=0, label="placement", site=s.item.site)
            n.tween("z_index", start=v, to=v, during=step, site=s.item.site)
    compiler.current = None


class _Model:
    """The model's arm with stage A's provisional order writer."""

    def write_order(self, compiler, order) -> None:
        provisional_z_rank(compiler, order)

    def __repr__(self) -> str:
        return "MODEL (provisional_z_rank)"


MODEL = _Model()


def wire(scene, arm=None) -> bytes:
    """The scene's wire drawn by `arm` (None: the default)."""
    return scene._to_wire(arm)


__all__ = ["MODEL", "TREE_ONLY", "provisional_z_rank", "wire"]
