"""Follow a plain group's live box through Scene.replace (AD14).

An item sees one list. A live read sees all its versions, and during the
replacement it is the *moving* source that contributes to the box. Keep
the authored extrema expression; rebind its box leaves to a reduction
over the same list with each slot switching on its own play's clock.
"""

from __future__ import annotations

from palladion import expr as X
from palladion.core import Tracker
from palladion.ir.schema_fb import ExprOp
from palladion.mobject.family_box import FamilyBox
from palladion.mobject.membership import members_now

from .lens import _family, _site
from .view import _replace_reads


def substitute(compiler):
    edges = {}
    for edge in compiler.owners.edges:
        edges.setdefault(id(edge.owner), []).append(edge)
    clocks = {id(a): (start.start, end.end) for a, start, end, _, _ in compiler.presence_items}
    markers, boxes = {}, {}

    def step(edge, end):
        # Distinct markers even for coincident edges. Which choice wins at
        # one instant is the list's order, never the order of two writes.
        item = edge.item
        key = id(item), end
        if key not in markers:
            marker = Tracker(label="member change")
            marker.site = item.site
            marker.value = (0., 0.)
            compiler.core.enroll(marker)
            iv = compiler.core.beat(0, label="member change", site=item.site)
            compiler.core.constrain(clocks[id(item)][end], iv.start, lo=0, hi=0,
                                    label="member change", site=item.site)
            marker.tween("value", start=(1., 0.), to=(1., 0.), during=iv, site=item.site)
            markers[key] = marker
        return markers[key].read("value", 0) > 0.5

    def box(root, which, dim):
        reduce = X.minimum if dim < 3 else X.maximum
        visiting = set()

        def visit(h):
            key = id(h)
            if key in visiting:
                raise NotImplementedError("LIVE_OWNER_CYCLE: the member history loops back on itself. "
                                          "Read the replacement target directly instead.")
            if h.node is not None:
                for member in _family(h):
                    if id(member) in edges:
                        edge = edges[id(member)][0]
                        raise NotImplementedError(
                            f"LIVE_OWNER: {_site(edge.item)} changes the members drawn by {h!r}, "
                            "which has its own node. Use a VGroup of the parts as the live reader instead.")
                return h.node.read_box(which, dim)
            visiting.add(key)
            value = None
            for member in members_now(h):
                current = member
                part = visit(current)
                for edge in edges.get(key, ()):
                    if edge.index is None and current is edge.target:
                        raise NotImplementedError(
                            f"LIVE_OWNER_REMOVAL: {_site(edge.item)} removes the target from a live group. "
                            "Use a VGroup of the surviving members as the live reader instead.")
                    if edge.index is None or current is not edge.source:
                        continue
                    pairs = compiler.replacements.of(edge.item)
                    if len(pairs) != 1 or pairs[0][0].node is None or id(edge.item) not in clocks:
                        raise NotImplementedError(
                            f"LIVE_OWNER_PLAY: {_site(edge.item)} has no single moving box for this member. "
                            "Use a ReplacementTransform of that member instead.")
                    moving = pairs[0][0].node.read_box(which, dim)
                    current = edge.target
                    part = X.where(step(edge, False), moving, part)
                    part = X.where(step(edge, True), visit(current), part)
                value = part if value is None else reduce(value, part)
            visiting.remove(key)
            return value if value is not None else 0.

        return visit(root)

    def leaf(e):
        if e.op != ExprOp.Read or not isinstance(e.owner, FamilyBox):
            return None
        r = e.owner
        key = id(r.root), r.channel, r.component
        if key not in boxes:
            changed = any(id(h) in edges for h in _family(r.root))
            boxes[key] = box(r.root, r.channel.removesuffix("_box"), r.component) if changed else None
        return boxes[key]

    _replace_reads(compiler.core.root, leaf)
    view = compiler.s.__dict__.get("_view")
    if view is not None:
        _replace_reads(view, leaf)
    if markers:
        compiler.core.root.add(*markers.values())
