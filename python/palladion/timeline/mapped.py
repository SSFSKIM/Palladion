"""Move a binding, not a sample of it.

A clip holds numbers. Put its clock and inputs (including start captures)
on trackers, so what holds is the map. Its argument stays in the node's
base expression. Every reader then sees the same pose.
"""

from dataclasses import replace
from functools import cmp_to_key

from palladion import expr as X
from palladion.core import Node, Tracker
from palladion.ir.diagnostics import DiagnosticError

from .presence import _read_targets, _subtree

TRANSFORM = frozenset(("translation", "angle", "rotation", "scale"))


def maps(writer, prop):
    return prop in writer._mapped_props and writer.suspend_mobject_updating


def _carried(node, moved):
    """An attachment already reads the group's motion from its anchor."""
    from .trails import _reached

    if len(moved) < 2:
        return False
    reads = _read_targets([e for e in node.base("translation") if isinstance(e, X.Expr)])
    _, _, targets = _reached(None, reads)
    return any(nid in moved and nid != id(node) and (channel != "property" or prop == Node.translation.pid)
               for nid, channel, prop, *_ in targets)


def _absolute(chain):
    """A point set outright replaces its driver; a group is moved as a unit."""
    from .script_state import _ends

    axes = set()
    for name, args, kw in chain._calls:
        if name == "move_to":
            mask = args[2] if len(args) > 2 else kw.get("coor_mask", (1, 1, 1))
            axes.update(i for i, v in enumerate(mask) if v)
        elif name in ("put_start_and_end_on", "center"):
            axes.update(range(3))
        elif name in ("set_x", "set_y", "set_z"):
            axes.add("xyz".index(name[-1]))
        elif name == "set_coord":
            axes.add(args[1] if len(args) > 1 else kw["dim"])
    return set() if axes and _ends(chain, 1., None) == 0. else axes


def expression(c, writer, fn, progress):
    """The recorded edit of a free input (params 1..n), shared with Cut."""
    from palladion.mobject.animate import AnimationBuilder

    node, prop = c.node, c.prop
    live = tuple(X.param(i + 1) for i in range(getattr(type(node), prop).components))
    if prop != "translation":
        return fn(progress, *live)
    chain = writer if isinstance(writer, AnimationBuilder) else c.chain
    moved = (chain if chain is not None else writer)._moved
    if _carried(node, moved):
        return live
    absolute = _absolute(chain) if len(moved) == 1 and chain is not None else set()
    local = len(moved) == 1 and (moved[id(node)] if chain is not None else writer._local_translation(node))
    if not local and not absolute:
        return fn(progress, *live)
    # A single object's own centre travels with it. Apply the displacement
    # from the captured pose; a shared or explicit pivot instead maps the input.
    start = tuple(node.read(prop, i, captured=True) for i in range(len(live)))
    out = fn(progress, *start)
    return tuple(v if i in absolute else x if v is s else x + (v - s)
                 for i, (v, x, s) in enumerate(zip(out, live, start, strict=True)))


def _incoming(compiler, edits):
    """A step reads after all steps at its cut. To capture its own box,
    keep the pose entering the edit off stage and read that box instead."""
    prior = {}
    for (node, _), changes in edits.items():
        for _, iv, expr in changes:
            if id(iv) not in compiler.brief or (node, iv) in prior:
                continue
            if not any(r.node is node and r.captured for r in _read_targets(expr)):
                continue
            copy = node.copy()
            for a, b in zip(_subtree(node), _subtree(copy), strict=True):
                b._clips.extend(c for c in a.clips() if c.interval is not iv and c.kind != "step")
            copy.visible = False
            compiler.core.root.add(copy)
            prior[node, iv] = copy
    return prior


def _capture(expr, prior, iv):
    def incoming(e):
        if e.op == X.Op.Read and e.owner.captured:
            old = prior.get((e.owner.node, iv))
            if old is not None:
                return X.read(replace(e.owner, node=old))

    return X.replace_leaves(expr, incoming)


class _Inputs:
    """One clock per interval. A group's members share their captured reads."""

    def __init__(self, compiler, interval, site):
        self.compiler, self.interval, self.site = compiler, interval, site
        self.progress, self.active = self._pair(X.param(), 1.)
        self.held = {}

    def _pair(self, a, b=0.):
        t = Tracker()
        t.site = self.site
        self.compiler._exprs(t.progress("value", lambda p, *_: (a, b), during=self.interval, site=self.site))
        return t.read("value"), t.read("value", 1)

    def apply(self, expr, cur):
        # Only the input of the map stays live. An argument supplied to a
        # move (e.g. an expression for the distance) holds its end value.
        inputs = list({id(e): e for root in expr for e in X.leaves(root)
                       if e.op in (X.Op.Read, X.Op.Time) and id(e) not in self.held}.values())
        for i in range(0, len(inputs), 2):
            pair = inputs[i:i+2]
            self.held.update((id(e), read) for e, read in zip(pair, self._pair(*pair), strict=False))

        def bind(e):
            if e.op == X.Op.Param:
                return cur[e.index - 1] if e.index else self.progress
            return self.held.get(id(e))

        out = X.replace_leaves(expr, bind)
        return tuple(x if x is y else X.where(self.active > 0., y, x) for x, y in zip(cur, out, strict=True))


class Maps:
    def __init__(self):
        self.offsets = []
        self.edits = {}

    def record(self, compiler, c, interval, fn):
        writer, = c.by or (compiler.current,)
        expr = tuple(map(X.lift, expression(c, writer, fn, X.param())))
        self.edits.setdefault((c.node, c.prop), []).append((compiler.current, interval, expr))

    def apply(self, compiler):
        inputs = {}
        prior = _incoming(compiler, self.edits)
        for node, iv in prior:
            for clip in node.clips():
                if clip.interval is iv and clip.expr:
                    clip.expr = _capture(clip.expr, prior, iv)

        for (node, prop), edits in self.edits.items():
            # These are still writers of the same property even though the
            # engine sees clips of different trackers. Respect solved pins.
            def order(a, b):
                if compiler.before(a, b):
                    return -1
                if compiler.before(b, a):
                    return 1
                raise DiagnosticError("PROPERTY_CONFLICT", f"Two clips move {node.key or node.type_name}'s {prop} "
                                      f"at once. {compiler.put_in_order(a, b)}", *b.site[:2])

            writers = compiler.absolute_writers[id(node), prop]
            ranked = {item: i for i, item in enumerate(sorted(writers, key=cmp_to_key(order)))}
            base = node.base(prop)
            cur = base if isinstance(base, tuple) else (base,)
            for item, iv, expr in sorted(edits, key=lambda edit: ranked[edit[0]]):
                if (node, iv) in prior:
                    setattr(prior[node, iv], prop, cur[0] if len(cur) == 1 else cur)
                    expr = _capture(expr, prior, iv)
                if iv not in inputs:
                    inputs[iv] = _Inputs(compiler, iv, item.site)
                cur = inputs[iv].apply(expr, cur)
            setattr(node, prop, cur[0] if len(cur) == 1 else cur)
        # Returning accents ride the final binding, even when listed first.
        for node, clip, delta in self.offsets:
            if (node, "translation") in self.edits:
                clip.expr = tuple(b + d for b, d in zip(node.base("translation"), delta, strict=True))
