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
                return h.node.read_box(which, dim), True
            visiting.add(key)
            value, any_part = 0., False
            for member in members_now(h):
                current = member
                part, present = visit(current)
                for edge in edges.get(key, ()):
                    if edge.index is None and current is edge.target:
                        # Scene.replace removes an existing occurrence of
                        # the target from every list it searches. An absent
                        # slot cannot contribute 0 to a min/max reduction.
                        present = X.logical_and(present, X.logical_not(step(edge, True)))
                        break
                    if edge.index is None or current is not edge.source:
                        continue
                    pairs = compiler.replacements.of(edge.item)
                    if len(pairs) != 1 or pairs[0][0].node is None or id(edge.item) not in clocks:
                        raise NotImplementedError(
                            f"LIVE_OWNER_PLAY: {_site(edge.item)} has no single moving box for this member. "
                            "Use a ReplacementTransform of that member instead.")
                    moving = pairs[0][0].node.read_box(which, dim)
                    current = edge.target
                    start, end = step(edge, False), step(edge, True)
                    arriving, holds = visit(current)
                    part = X.where(end, arriving, X.where(start, moving, part))
                    if present is not True or holds is not True:
                        present = X.where(end, holds, X.logical_or(start, present))
                if any_part is False:
                    value, any_part = part, present
                    continue
                both = reduce(value, part)
                choose = both if any_part is True else X.where(any_part, both, part)
                value = choose if present is True else X.where(present, choose, value)
                any_part = True if present is True or any_part is True else X.logical_or(any_part, present)
            visiting.remove(key)
            return value, any_part

        value, any_part = visit(root)
        return value if any_part is True else X.where(any_part, value, 0.)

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
