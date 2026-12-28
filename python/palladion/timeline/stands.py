"""Whether what an animation moves stands as its changes take it to.

A turn is an addition to a node's `angle`, and a stretch a factor of its `scale`, only where the node and what it is drawn
inside stand in a certain way (`mobject.form`). Its base says how it stands before the film. Here, once every clip is
written, the plays do: a change that may meet its node turned, stretched or leaned by another animation is written at
length. A change that has no longer form (an arrow's parts, a clip of a property by itself) is refused there."""

from __future__ import annotations

from dataclasses import dataclass, field

from palladion.core.nodes import DeferredClip
from palladion.core.properties import LINEAR
from palladion.mobject.form import DEEP, LEANED, STRETCHED, TILTED, TURNED, UNEVEN, by_hand, stands
from palladion.mobject.frame import numbers
from palladion.mobject.membership import CARRIER, HELD

from .animation import Sequential
from .composition import Succession, _called

_STEPPED = {"angle": {TURNED}, "rotation": {TURNED, TILTED}, "skew": {LEANED, DEEP}}  # what an updater's steps may do


@dataclass
class _Write:
    """What `item` leaves a node as, from its start on."""

    item: object
    by: tuple
    chain: object
    how: frozenset


@dataclass
class _Moved:
    """A form, with its changes as the compile was given them, and the clips of those it has written."""

    form: object
    item: object
    by: tuple
    changes: list = field(default_factory=list)  # [change, interval, its clip, fn, its displacement, whether written]


class Stands:
    def __init__(self, compiler):
        self.compiler = compiler
        self.writes: dict[int, list[_Write]] = {}
        self.rotated: set = set()  # the ids of nodes whose `rotation` a clip writes
        self.forms: dict[int, _Moved] = {}
        self.asks: list = []  # (item, by, change): right only as its flags say, and written in no other way
        self.settling = False
        self.plays: dict[int, int] = {}

    # -- what the compile says of each change it writes
    def note(self, item, c, interval) -> None:
        if not self.settling:
            moved = self.forms.setdefault(id(c.form), _Moved(c.form, item, c.by))
            moved.changes.append([c, interval, None, None, None, False])

    def drew(self, c, clip, fn, displacement) -> None:
        for one in self.forms[id(c.form)].changes:
            if one[0] is c:
                one[2:] = clip, fn, displacement, True

    def wrote(self, item, c, given=None) -> None:
        """`given`: the change that `c` is what was left of, if it isn't itself (`mapped.left_to`)."""
        if c.form is not None:
            for one in self.forms[id(c.form)].changes:
                one[5] = one[5] or one[0] is (given or c)
        how = set()
        if c.prop == "angle":
            how = {TURNED}
        elif c.prop == "rotation":
            level = c.level or c.tween is not None and all(map(_about_out, c.tween[:2]))
            how = {TURNED} if level else {TURNED, TILTED}
            self.rotated.add(id(c.node))
        elif c.prop == "skew":
            how = {LEANED} if c.level or c.form is not None and c.form.flat else {LEANED, DEEP}
        elif c.prop == "scale":
            how = {UNEVEN, STRETCHED} if c.stretches or c.form is not None and c.form.general else \
                {STRETCHED} if c.deepens else set()
        if how:
            self.writes.setdefault(id(c.node), []).append(_Write(item, c.by, c.chain, frozenset(how)))
        if c.form is None and (c.stretches or c.from_scene or c.deepens or c.rigid):
            self.asks.append((item, c))

    def turned(self, item, node, prop, level: bool) -> None:
        """A clip of `prop` by itself, that no `Change` says."""
        if prop in ("angle", "rotation"):
            self.writes.setdefault(id(node), []).append(_Write(item, (), None, frozenset(
                {TURNED} if level or prop == "angle" else {TURNED, TILTED})))
        if prop == "rotation":
            self.rotated.add(id(node))

    def tilters(self, node) -> list:
        """The animations that may take `node` out of the picture's plane."""
        return [w.item for w in self.writes.get(id(node), ()) if w.how & {TILTED, DEEP}]

    # -- what may stand otherwise
    def play(self, item) -> int:
        """Which of the script's plays `item` is in, these being in turn: most writes are told apart by that alone."""
        got = self.plays.get(id(item))
        if got is None:
            place = self.compiler.places[id(item)]
            up = place.parent
            got = self.plays[id(item)] = 0 if up is None else self.play(up) if self.compiler.places[id(up)].parent is not None \
                else place.index if isinstance(up, (Sequential, Succession)) else 0
        return got

    def _found(self, item, by, chain, node, how) -> _Write | None:
        """What may have left `node` as one of `how` when `item` starts."""
        if hasattr(node, CARRIER):  # it goes by what others are left as, one inside the other
            its, any_of = self.compiler.carriers.goes_by(node), {TILTED, DEEP} if how <= {TILTED, DEEP} else {
                TILTED, DEEP, UNEVEN, STRETCHED, LEANED} | how
            return next((w for n in its if (w := _Write(None, (), None, how) if stands(n) & any_of else self._found(
                item, by, None, n, any_of)) is not None), None)
        mine = self.play(item)
        for w in self.writes.get(id(node), ()):
            if not w.how & how or (its := self.play(w.item)) > mine:
                continue
            if its < mine or not (w.item is item and w.by == by) and not (chain is not None and w.chain is chain) \
                    and not self.compiler.before(item, w.item):
                return w
        stepped = self.compiler.__dict__.get("_stepped", ())
        if any((id(node), prop) in stepped and does & how for prop, does in _STEPPED.items()):
            return _Write(None, (), None, frozenset(how))
        return None

    def _breaks(self, item, by, chain, node, own, above) -> tuple | None:
        """`(node, write)` of the first that may break what an animation of `node` needs of it (`own`) and of what it is
        drawn inside (`above`), a hand that has it among that."""
        from palladion.mobject.lowering import _chain, hand_of

        for n, how in ((node, own), *((n, above) for n in (_chain(node) if above else ()))):
            if how and (w := self._found(item, by, chain, n, how)) is not None:
                return n, w
        if above and (hand := hand_of(node)) is not None and (how := above & self._turned_by(hand, item, by)):
            return hand, _Write(None, (), None, how)
        return None

    @staticmethod
    def _turned_by(hand, item, by) -> frozenset:
        """How a hand has turned what it has in its group `hand` as `item` starts, where the script knew that (`Cut._lies`)."""
        lies = next((at for x in (item, *by) if (at := vars(x).get("_held_at", {}).get(id(hand))) is not None), None)
        return frozenset() if lies is None else by_hand(lies)

    def unwritten(self, node) -> set:
        """The properties of `node` that changes so far are yet to write, at length: its clips don't say what they leave."""
        out = set()
        for m in self.forms.values():
            f = m.form
            if f.node is node and not f.general and self._breaks(m.item, m.by, f.chain, node, f.own, f.above):
                out |= {"angle", "skew", "scale", *(() if f.flat and not self._leaves_the_plane(m) else ("rotation",))}
        return out

    # -- the changes that are written at length
    def settle(self) -> None:
        short = [m for m in self.forms.values() if not m.form.general]
        long = [m for m in self.forms.values() if m.form.general]
        if not long and not self.writes and not self.compiler.__dict__.get("_stepped") and not HELD[0]:
            return
        told = {id(m): m.form.flat for m in long}  # how its clips were written
        more = True
        while more:
            more = False
            following = {id(m.form.node) for m in long if not numbers(m.form.node)}
            for m in [*short]:
                f = m.form
                if id(f.node) in following or self._breaks(m.item, m.by, f.chain, f.node, f.own, f.above):
                    f.general, more = True, True
                    short.remove(m)
                    long.append(m)
                    self._leaves(m)
            for m in long:
                if m.form.flat and self._leaves_the_plane(m):
                    m.form.flat, more = False, True
                    self._leaves(m)
        self.settling = True
        try:
            for m in self.forms.values():
                if m.form.general and told.get(id(m)) is not m.form.flat:
                    self._write_at_length(m)
            self.compiler.moves.in_order()
        finally:
            self.settling = False
            self.compiler.current = None

    def _leaves(self, m) -> None:
        how = {TURNED, LEANED, UNEVEN, STRETCHED} | (set() if m.form.flat else {TILTED, DEEP})
        self.writes.setdefault(id(m.form.node), []).append(_Write(m.item, m.by, m.form.chain, frozenset(how)))

    def _leaves_the_plane(self, m) -> bool:
        from palladion.mobject.lowering import _chain, hand_of

        def deep(node) -> bool:
            if hasattr(node, CARRIER):
                return any(deep(n) or stands(n) & {TILTED, DEEP} for n in self.compiler.carriers.goes_by(node))
            return any(w.how & {TILTED, DEEP} for w in self.writes.get(id(node), ()))

        form, hand = m.form, hand_of(m.form.node)
        return id(form.node) in self.rotated or deep(form.node) or not form.card and any(map(deep, _chain(form.node))) or (
            hand is not None and TILTED in self._turned_by(hand, m.item, m.by))

    def _write_at_length(self, m) -> None:
        c = self.compiler
        follows = not numbers(m.form.node)
        for one in m.changes:
            change, interval, clip, fn, displacement, written = one
            node = change.node
            c.current = m.item
            if clip is not None and follows and change.prop in LINEAR:  # an edit of what it follows, no clip
                node.drop_clip(clip)
                key = id(node), change.prop
                c.moves.of[id(node)] = [w for w in c.moves.of.get(id(node), ()) if w.clip is not clip]
                c.written[key] = [w for w in c.written.get(key, ()) if not (w[0] is m.item and w[1] == (change.by or (m.item,)))]
                c.change(change, interval)
            elif clip is not None:
                if isinstance(clip, DeferredClip) and "expr" not in clip._own:
                    continue  # traced when it is read
                fresh = node.progress(change.prop, fn, during=interval, release=clip.release, site=clip.site)
                node.drop_clip(fresh)
                clip.expr = fresh.expr
                c._exprs(clip)
                if displacement is not None:
                    c.maps.offsets = [(n, x, displacement[0] if x is clip else d) for n, x, d in c.maps.offsets]
            elif not written and not change.silent:
                c._record_changes(m.item, [change])
                c.change(change, interval)

    # -- the changes that have no other form
    def check(self) -> None:
        from .presence import _name

        for item, c in self.asks:
            needs = [("turns {} about OUT", c.from_scene, {TILTED}, {TILTED, UNEVEN, LEANED}),
                     ("stretches {} unevenly", c.stretches, {TURNED, LEANED}, {TURNED, LEANED}),
                     ("stretches {} in depth", c.deepens, {TILTED, DEEP}, {TILTED, DEEP}),
                     ("turns {}", c.rigid, set(), {STRETCHED, LEANED})]
            for does, asked, own, above in needs:
                if not asked or (broken := self._breaks(item, c.by, c.chain, c.node, own, above)) is None:
                    continue
                node, w = broken
                where = "it" if node is c.node else f"{_name(node)}, which draws it"
                leaves = next(h for h in (TILTED, TURNED, LEANED, UNEVEN, DEEP, STRETCHED) if h in w.how & (
                    own if node is c.node else above))
                by = _called(w.item) if w.item is not None else "a hand that has it" if "_moves_with" in vars(node) else "an updater"
                where = "it" if by == "a hand that has it" else where
                raise NotImplementedError(
                    f"{_called(item)} {does.format(_name(c.node))}, and {by} "
                    f"may leave {where} {leaves}, before it or beside it: the change is not made for that. Put it first, in a "
                    "Sequential, or write it with `.animate`")


def _about_out(q) -> bool:
    """Whether a quaternion value is known to be a turn about OUT (x = y = 0)."""
    if hasattr(q, "tolist"):  # an array, as the core takes one
        q = q.tolist()
    return (isinstance(q, (tuple, list)) and len(q) == 4
            and all(isinstance(c, (int, float)) and c == 0 for c in q[:2]))
