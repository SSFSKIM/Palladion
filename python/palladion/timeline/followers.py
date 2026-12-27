"""What follows an object goes over to what takes its place.

`label.always.next_to(a)` reads the box of `a`, or of a group that `a` is in, at every moment. From where
`ReplacementTransform(a, b)` begins the read is of `b`, which is drawn as `a` was and where it was then: nothing jumps. Where
`a` goes to `b` and gives way (a `FadeTransform`, or a `b` that was in sight already) it is of `b` from the end on, and
through a `TransformMatchingShapes`, whose parts go their own ways, it goes from the one box to the other. The same for a read
of the paint.

`b` itself (`result.always.next_to(formula)`, `R(formula, result)`), and what it goes by in turn, stays with `a`'s place. A
read of anything else than a box or the paint (`axes.c2p(1, 2)`) goes on reading `a`, and is warned of.
"""

from __future__ import annotations

import warnings
from dataclasses import dataclass, replace
from functools import cached_property, reduce

from palladion import expr as X
from palladion.core import Node, Tracker
from palladion.core.nodes import ReadTarget
from palladion.ir.diagnostics import DiagnosticError
from palladion.ir.schema_fb import PropertyId
from palladion.mobject.membership import members_now

from .members import _family, _said, which
from .presence import _above
from .seats import drawn_now

PAINT = frozenset((PropertyId.FillOpacity, PropertyId.StrokeOpacity, PropertyId.StrokeWidth, PropertyId.FillColor,
                   PropertyId.StrokeColor))


class FollowRefused(DiagnosticError, NotImplementedError):
    """A follower of what several things came in the place of, or of itself (MANIM_FORM_UNSUPPORTED), by `change`."""

    def __init__(self, why: str, change, node: Node):
        super().__init__("MANIM_FORM_UNSUPPORTED", why, *node.site[:2])
        self.change = change


class FollowWarning(UserWarning):
    """Something goes on following a point of what another took the place of."""


@dataclass(frozen=True, eq=False)
class _Box:
    """What a box is read of: all under `node`, whose handle is `h`, or what it draws `alone`."""

    node: Node
    h: object = None
    alone: bool = False
    holds: object = None  # the group read, of which this is the first part (`RoleBox.holds`)

    def edge(self, r):
        from palladion.core.nodes import own_drawing
        from palladion.mobject.animate import RoleBox

        if self.h is not None and isinstance(r, RoleBox):
            return X.read(replace(r, node=self.node, role=self.h, epoch=len(vars(self.h).get("_stood", ())), holds=self.holds))
        return self.node.read_box(r.channel.removesuffix("_box"), r.component, frame=r.frame,
                                  drawing=own_drawing(self.node) if self.alone else None)


class _Since:
    """The moment at which the changes up to the `k`-th have begun (`members.Members`): what came stays what is meant."""

    def __init__(self, members, k: int, node: Node):
        self.known = {id(c): n for n, moment in enumerate(members.moments) for c in moment.changes}
        self.k, self.node, self.change = k, node, members.moments[min(max(k, 0), len(members.moments) - 1)].changes[0]

    def counts(self, change) -> bool:
        return self.known[id(change)] <= self.k

    def there(self, h) -> bool:
        return True

    def leaves(self, h) -> bool:
        return False

    def refuse(self, why: str):
        raise FollowRefused(f"what follows it {why}", self.change, self.node)


class Followers:
    """The followers of one compile."""

    def __init__(self, compiler):
        self.compiler, self.members = compiler, compiler.lens.members
        self._shares: dict[int, object] = {}  # id of an item -> how far a read has gone over, 0 to 1
        self._stages: dict[tuple, list] = {}
        self._readers: dict[int, list] | None = None  # id of a node -> the nodes that read it
        self.windows: dict[int, tuple] = {}  # id of what shows a part of the picture (`P.View(window)`) -> which, middle and height

    def go_over(self) -> Followers:
        """Rewrites the reads of what something takes the place of. After presence: its clips are read too."""
        from palladion.mobject import inset

        from .presence import _read_targets
        from .view import replace_reads

        if not self.members.moments:
            return self
        for n in self._nodes():
            new = {}
            for r in _read_targets(self._exprs(n)):
                if not r.captured and self._concerns(r):
                    try:
                        if (got := self._now(n, r)) is not None:
                            new[r] = got
                    except FollowRefused as e:
                        if self._seen_after(n, e.change.item):
                            raise
            if new:
                replace_reads(n, lambda e, new=new: new.get(e.owner) if e.op == X.Op.Read else None, alone=True)
                self._reads.pop(id(n), None)
        for n, shown in inset.windows(self.compiler.core.root):
            if any(isinstance(e, X.Expr) for e in shown):
                self.windows[id(n)] = X.replace_leaves(shown, lambda e, n=n: self._now(n, e.owner) if e.op == X.Op.Read and hasattr(
                    e.owner, "channel") and self._concerns(e.owner) else None)
                self.compiler.extra_exprs += self.windows[id(n)]
        return self

    @cached_property
    def gone(self) -> dict[int, list]:
        """The changes that take the object of a node off, by the id of that."""
        out: dict[int, list] = {}
        for c in (c for moment in self.members.moments for c in moment.changes):
            for i in {id(m.node) for s, _ in c.went for m in _family(s).values() if m.node is not None}:
                out.setdefault(i, []).append(c)
        return out

    def now(self, r: ReadTarget, item=None) -> list[ReadTarget]:
        """The live read `r` of a box, by what it is of as `item` begins (None: at any time)."""
        if r.captured or not r.channel.endswith("_box") or not self._concerns(r):
            return [r]
        try:
            stages = self._stages_of(r.node, self._asked(r))
        except FollowRefused:  # which `go_over` says, if anybody sees it
            return [r]
        when = None if item is None else self.compiler.lens.moment(item)
        its = [boxes.get(id(r.node)) for change, boxes in stages if when is None or change is None or when.counts(change)]
        its = [r, *(b.edge(r).owner for boxes in its for b in boxes or ())] if when is None else [
            b.edge(r).owner for b in its[-1]] if its and its[-1] else [r]
        return list(dict.fromkeys(its))

    # -- what is read --------------------------------------------------------------------------------------
    def _nodes(self) -> list[Node]:
        from .presence import _subtree

        c, out = self.compiler, _subtree(self.compiler.core.root)
        if (view := c.s.__dict__.get("_view")) is not None:
            out += _subtree(view)
        return [n for n in out if all(x.casts is None for x in (n, n.parent) if x is not None)]  # an object's shadow is its own

    @staticmethod
    def _exprs(n: Node) -> list:
        from .presence import _stated_exprs
        from .view import _exprs

        out = list(_stated_exprs(n))
        for clip in n.clips():
            _exprs((clip.start, clip.end, clip.rate, clip.expr, clip.spring), out)
        return out

    def _concerns(self, r: ReadTarget) -> bool:
        from palladion.mobject.animate import RoleBox

        if isinstance(r, RoleBox):
            return self.members.touches(r.group)
        if r.channel.endswith("_box"):
            return r.drawing is None and (id(r.node) in self.gone or id(r.node) in self.compiler.seats.over)
        return id(r.node) in self.gone and r.channel == "property" and r.property in PAINT

    def _now(self, n: Node, r: ReadTarget):
        """What stands in the place of the read `r` in a value of `n`; None where that stays as it is."""
        from palladion.mobject.animate import RoleBox

        if any(self._draws(n, change, isinstance(r, RoleBox)) for change in self.gone.get(id(r.node), ())):
            return None  # what draws the change reads its two ends
        if r.channel == "property":
            return self._paint(n, r)
        h = self._asked(r)
        out = X.read(r)
        for change, its in self._stages_of(n, h):
            boxes = its.get(id(r.node))
            if boxes is None or len(boxes) == 1 and boxes[0].node is r.node and not boxes[0].alone:
                now = X.read(r)
            else:
                if any(self._goes_by(b.node, n) for b in boxes):
                    if self.members.name(h, _Since(self.members, len(self.members.moments), n)) is not h:
                        break  # it stays with the place of what it took over
                    self._refuse_itself(n, r, h, change)
                if not boxes:
                    raise FollowRefused(
                        f"{n.key or n.type_name} follows {which(h)}, out of which {_said(change.item)} takes the last of what it "
                        "draws, so that it has no box from there on. Take what follows it off with that, or have it follow something "
                        "else", change, n)
                now = reduce(X.minimum if r.component < 3 else X.maximum, (b.edge(r) for b in boxes))
            if now is not out:
                out = self._over(change, out, now) if change is not None else now
        return None if out is X.read(r) else out

    def _asked(self, r):
        """The object whose box `r` reads."""
        from palladion.mobject.animate import RoleBox

        return r.group if isinstance(r, RoleBox) else self._handle(r.node)

    def _handle(self, node):
        if id(node) in self.compiler.seats.over:
            return node._palladion_owner
        return next(m for moment in self.members.moments for c in moment.changes for s, _ in c.went
                    for m in _family(s).values() if m.node is node)

    # -- what stands there ----------------------------------------------------------------------------------
    def _stages_of(self, n: Node, h) -> list[tuple]:
        """`(the change, what each box read for `h` is of from there on, by the id of its node)`, in time; the change None
        for what it is of at first, where what comes into it later is drawn in it."""
        got = self._stages.get(id(h))
        if got is None:
            got, seen, last = [], set(_family(h)), None
            if any(m.node is not None and id(m.node) in self.compiler.seats.over for m in _family(h).values()):
                got.append((None, self._stand(h, _Since(self.members, -1, n))))
            for k, moment in enumerate(self.members.moments):
                change = next((c for c in moment.changes if id(c.into) in seen or not seen.isdisjoint(
                    (c.over or {}).keys() | c.came | {i for _, those, _ in c.several for i in those})), None)
                if change is None:
                    continue
                for c in moment.changes:
                    seen |= c.came | (_family_ids(c.joins) if id(c.into) in seen else set())
                its = self._stand(h, _Since(self.members, k, n))
                key = {i: [(id(b.node), b.alone) for b in boxes] for i, boxes in its.items()}
                if key != last:
                    got.append((change, its))
                    last = key
            self._stages[id(h)] = got
        return got

    def _stand(self, h, when) -> dict[int, list[_Box]]:
        now = self.members.name(h, when)
        if now is not h:
            whole = self._whole(now, when)
            return {id(c.node): whole for c in h._carriers()}
        if h.node is not None:
            return {id(h.node): self._whole(h, when)}
        out, new = {}, []
        places, lacks = self.members.places(h, when)
        self.members._refuse_part(h, lacks, when)
        for m in members_now(h):
            p = next((p for p in places if any(x is m for x in p.ever())), None)
            at = self.compiler.lens.moment(when.change.item)
            other = None if p is None else p.beside.h if p.beside is not None and self._both(p, when) else next((
                x for x in self.members.others(p, when) if at.there(x) and not at.leaves(x)), None)
            if other is not None:
                raise FollowRefused(
                    f"{when.node.key or when.node.type_name} follows {which(h)}, which held {which(p.h)} until {which(other)} took "
                    "its place. The first is back, and the second is on the screen too, so either could be meant. Have it follow the "
                    "one that you mean", when.change, when.node)
            if p is None or p.h is m:
                its = self._stand(m, when)  # by its name: what came may be in the group already
            else:
                whole = self._whole(p.h, when)
                its = {id(c.node): whole for c in m._carriers()}
                new += () if its else whole
            out |= its
        for i in list(out)[:1]:
            its = [*out[i], *new]  # (what came had nothing to read a box of)
            k = next((k for k, b in enumerate(its) if b.h is not None and not b.alone), None)
            out[i] = [replace(b, holds=h) if j == k else b for j, b in enumerate(its)]
        return out

    def _both(self, p, when) -> bool:
        """Whether the one that had taken the place `p`, which what it took it from has again, is on the screen after that too,
        before anything else is put there."""
        lens, item = self.compiler.lens, when.change.item
        then = [k for x in (p.h, p.beside.h) if (k := self.members._next(x, when.k)) is not None]
        until = self.members.moments[min(then)].changes[0].item if then else None
        at = lens.moment(item)
        return at.there(p.beside.h) and not at.leaves(p.beside.h) or any(
            on is not None and on[0] is not item and lens.begun(on[0], item) is not True and (
                until is None or on[0] is not until and not lens.begun(until, on[0])) for on, _ in self.compiler.on_screen(p.beside.h))

    def _whole(self, h, when) -> list[_Box]:
        """What the box of `h` is of then."""
        return [_Box(*b) for b in drawn_now(h, self.members, when)]

    # -- the paint --------------------------------------------------------------------------------------------
    def _paint(self, n: Node, r: ReadTarget):
        from palladion.core.nodes import DRAWS

        from .presence import _subtree

        first = out = X.read(r)
        at = {id(r.node): r.node}
        now = r.node
        for moment in self.members.moments:
            for change in moment.changes:
                to = next((t for s, t in change.went if s.node is not None and s.node is now), None)
                if to is None:
                    if now is not r.node and change.source is None and change.target is not None and any(
                            m.node is r.node for m in _family(change.target).values()):
                        now, to = r.node, change.target
                        out = self._over(change, out, first)
                    continue
                leaf = next((x for top in to.family_nodes() for x in _subtree(top) if isinstance(x, DRAWS)), None)
                if leaf is None:
                    raise FollowRefused(
                        f"{n.key or n.type_name} follows the paint of what {_said(change.item)} puts {which(to)} in the "
                        "place of, which has none of its own: read the paint of a part of that", change, n)
                if self._goes_by(leaf, n):
                    return None if out is first else out
                now = leaf
                at[id(leaf)] = leaf
                out = self._over(change, out, X.read(replace(r, node=leaf)))
        return None if out is first else out

    # -- how it goes over --------------------------------------------------------------------------------------
    def _over(self, change, was, now):
        """`was` until `change`, then `now`."""
        item = change.item
        share = self._share(item)
        if self._glides(item):
            return X.where(share <= 0.0, was, X.where(share >= 1.0, now, was * (1.0 - share) + now * share))
        return X.where(share > .5, now, was)

    @staticmethod
    def _glides(item) -> bool:
        from palladion.morph.matching import TransformMatchingShapes

        return isinstance(item, TransformMatchingShapes) and not item.replaces()

    def _share(self, item):
        """How far what is read has gone over by `item`: a step where it begins or ends, or its way through."""
        from palladion.morph.fade import FadeTransform

        from .presence import _Event

        got = self._shares.get(id(item))
        if got is None:
            c = self.compiler
            t = Tracker(label="follows")
            t.site = item.site
            iv = c.lens.interval(item)
            if c.lens.late(item) or isinstance(item, FadeTransform):
                c.write_ranks(t, 0.0, [(_Event(0.0, iv, "end", item, 0), 1.0)], prop="value")
            else:
                # Over all of its time, as what comes is drawn over: what another takes of a read where this begins, `x.move_to(w)`
                # directly before it, finds what was there before both.
                t.value = (0.0, 0.0)
                t.tween("value", start=(0.0 if self._glides(item) else 1.0, 0.0), to=(1.0, 0.0), during=iv, rate=item.rate_func,
                        site=item.site)
            c.presence_trackers.append(t)
            got = self._shares[id(item)] = t.read("value", 0)
        return got

    def _seen_after(self, n: Node, play) -> bool:
        """Whether `n`, or what goes by it, is in sight once `play` has begun."""
        from .presence import _read_targets

        if self._readers is None:
            self._readers = {}
            for x in self._nodes():
                for r in _read_targets(self._exprs(x)):
                    self._readers.setdefault(id(r.node), []).append(x)
        c, stack, seen = self.compiler, [n], set()
        while stack:
            if id(x := stack.pop()) in seen:
                continue
            seen.add(id(x))
            if isinstance(x, Tracker):
                stack += self._readers.get(id(x), ())
                continue
            if x is c.core.root or any(off is None or not c.before(off[0], play) for _, off in c.on_screen(x)):
                return True
            stack += [y for up in _above(x) for y in self._readers.get(id(up), ())]
        return False

    # -- what follows itself -------------------------------------------------------------------------------------
    @cached_property
    def _reads(self) -> dict[int, list]:
        return {}

    def _goes_by(self, node: Node, n: Node) -> bool:
        """Whether where `node` is, or how it looks, goes by a value of `n`."""
        from .presence import _read_targets, _subtree

        stack, seen = [node], set()
        while stack:
            top = stack.pop()
            its, up = _subtree(top), top.parent
            while up is not None:
                its.append(up)
                up = up.parent
            for x in its:
                if id(x) in seen:
                    continue
                seen.add(id(x))
                if x is n:
                    return True
                if id(x) not in self._reads:
                    self._reads[id(x)] = [r.node for r in _read_targets(self._exprs(x)) if not r.captured]
                stack += self._reads[id(x)]
        return False

    def _refuse_itself(self, n: Node, r: ReadTarget, h, change):
        raise FollowRefused(
            f"{n.key or n.type_name} follows {which(h)}, and {_said(change.item)} puts {which(change.target)}, whose place "
            "goes by that, into it: it would follow itself. Have it follow the others there, or replace a copy", change, n)

    def _draws(self, n: Node, change, said: bool) -> bool:
        """Whether `n` draws `change`. `said`: the read is one that an author wrote, not the change's own."""
        c, item = self.compiler, change.item
        if c.__dict__.get("_kept_for", {}).get(id(n)) is item:
            return True
        above = {id(x) for x in _above(n)}
        between = getattr(item, "_between", None)
        return between is not None and any(id(m.node) in above for m in between.submobjects) or not said and any(
            m.node is not None and id(m.node) in above for m in _family(change.target).values())


def _family_ids(handles) -> set:
    return {k for h in handles for k in _family(h)}


def warn_left(n: Node, change) -> None:
    """`n` goes on following a point of what `change` took off the screen."""
    said = f"{n.key or n.type_name} follows a point of what {_said(change.item)} puts {which(change.target)} in the place " \
        "of, and goes on by where that was. Have it follow that point of what comes from the start, or a box, which goes over"
    warnings.warn_explicit(FollowWarning(said), FollowWarning, *n.site[:2])


__all__ = ["FollowRefused", "FollowWarning", "Followers", "warn_left"]
