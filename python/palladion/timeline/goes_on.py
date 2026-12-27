"""What of an object follows a value goes on following it when the object changes its shape, at the script's lines.

The film takes the target as it stands when the change begins, in numbers, and leaves the source what follows a value
(`Shapes._way`, `_rest_on`, `_paint`): on an axis on which a value places it, it stands where that puts it; one that a value
sizes has the target's size as the change begins and goes on by as many times as the value does from there; a paint that
follows a value keeps doing so. All that a leaf of the object draws goes with it, the parts that a change made more too. The
script's copy of the object is a copy of the target: here it is given the same."""

from __future__ import annotations

import numpy as np

from palladion.core.properties import LINEAR, PLACING, linear_part
from palladion.expr import Expr

# The properties of a node that say nothing of where it is, how large or of what shape; and those with which one follows a value.
_PAINTED = frozenset({"fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width", "opacity", "layer_opacity",
                      "base_color", "emission", "roughness", "metalness", "motion_blur", "visible", "z_index", "brightness"})
_FOLLOWED = frozenset(PLACING) | _PAINTED
_IN = "_drawn_in"  # of a node of the script's copies: (the id of the object in whose leaf the film draws it, whether it is a
# part that a change made more)


class NotKnown(Exception):
    """What of a change of shape goes by a value is known to the build alone."""


def of_itself(item) -> bool:
    """Whether the target of `item` is the object itself, as a line of the script edited it."""
    return "_comes_out_as" in vars(item) and "_becomes" not in vars(item)


def follows(node, props) -> list[str]:
    """Those of `props` in which `node` has an expression."""
    return [p for p, _ in node.authored_exprs() if p in props]


def _tuple(v) -> tuple:
    return v if isinstance(v, tuple) else (v,)


class _Leaf:
    """A leaf of the source as the change finds it: where its origin is, `at`, and what it draws, `its` of the script's copies."""

    def __init__(self, h, its: list, number):
        its = sorted(its, key=lambda x: x.node.__dict__.get(_IN, (0, False))[1])
        node, scale = its[0].node, its[0].node.base("scale")
        self.scale, self.size, self.own = scale, number(scale), not node.__dict__.get(_IN, (0, False))[1]
        self.sized = any(isinstance(s, Expr) for s in scale)
        if any(isinstance(v, Expr) for p in LINEAR if p != "scale" for v in _tuple(node.base(p))) or not self.size.all() or (
                self.sized and len({id(s) for s in scale}) > 1):
            raise NotKnown
        self.at, self.turn = node.base("translation"), {p: node.base(p) for p in LINEAR if p != "scale"}
        self.linear = _linear(node, number, self.size)
        self.place, self.paint = number(self.at), {p: node.base(p) for p in follows(node, _PAINTED)} if self.own else {}
        # On which axes the film has a value say where it is (`Shapes._way`).
        live, made = ([isinstance(v, Expr) for v in x] for x in (self.at, h.node.base("translation")))
        self.on = [False] * 3 if not any(live) else made if any(made) else [True] * 3


def _linear(node, number, scale) -> np.ndarray:
    rotation, angle, skew = (number(node.base(p)) for p in ("rotation", "angle", "skew"))
    return np.array(linear_part(rotation, float(angle[0]), skew, scale))


class GoesOn:
    """What follows a value of the two ends of the change of shape `item`, taken before the script's copy changes. `writing`:
    the nodes that animations of the play write; `began`: what of these trackers hold as it begins, by their ids."""

    def __init__(self, state, item, writing=frozenset(), began=None):
        from palladion.mobject.membership import reachable
        from palladion.mobject.plain_reads import Off

        from .script_state import _carries_updater, _owners_above

        self.state, self.item, self.writing, self.began = state, item, writing, began or {}
        source = item.mobjects[0]
        real = {id(h): h for h in reachable([source])}
        over = {id(o): o for h in real.values() for o in _owners_above(h)}
        family = [*real.values(), *over.values(), *reachable([item.target_mobject])]
        self.leaves: dict[int, _Leaf] = {}  # by the id of its object
        self.real, untold = real, state.untold
        self.by = next((x for x in family if _carries_updater(x) is not None or id(x) in untold), None)
        self.known = self.by is None
        if self.known:
            self.by = next((x for x in family for m in self._drawing(x) if follows(m.node, _FOLLOWED)), None)
        if self.by is None or not self.known:
            return
        try:
            with Off():
                nothing = {id(state.state(h)) for k, h in real.items() if k in state.vanished}
                ours = [x for x in self._drawing(source) if id(x) not in nothing]
                self.whole = self._middle(ours) if ours else None
                drawn, stands = {}, {id(state.state(h)): h for h in real.values()}
                for x in ours:
                    if (h := self._host(x, stands)) is not None:
                        drawn.setdefault(id(h), []).append(x)
                gone = {k: [state.state(h)] for k, h in real.items() if k in state.vanished and h.node is not None and k not in drawn}
                for k, its in (*drawn.items(), *gone.items()):
                    if any(follows(x.node, _FOLLOWED) for x in its):
                        self.leaves[k] = leaf = _Leaf(real[k], its, self._number)
                        leaf.middle, leaf.above = None if k in gone else self._middle(its), np.eye(3)
                        for o in reversed([state.state(o) for o in _owners_above(real[k])]):
                            if o.node is not None:
                                leaf.above = leaf.above @ _linear(o.node, self._number, self._number(o.node.base("scale")))
                self.stands = stands
        except Exception:  # noqa: BLE001 - what a value is, or a box that goes by one, is not known here
            self.known = False

    def _drawing(self, h) -> list:
        """The script's copies that draw `h` now."""
        out, stack, seen = [], [h], set()
        while stack:
            if id(x := self.state.state(stack.pop())) not in seen:
                seen.add(id(x))
                out += [x] if x.node is not None else []
                stack += x._placed_members()[::-1]
        return out

    def _host(self, x, stands):
        """The object in whose leaf `x`, one of the script's copies, is drawn; None where nothing says it."""
        inside = x.node.__dict__.get(_IN) if x.node is not None else None
        return next((h for h in stands.values() if id(h) == inside[0]), None) if inside is not None else stands.get(id(x))

    def _number(self, v) -> np.ndarray:
        from palladion.plot.regions import at_base

        def held(node, prop):
            if (value := self.began.get(id(node))) is not None:
                return value
            if id(node) in self.writing:
                raise NotKnown
            return self.state._left_at(node, prop)

        return at_base(v if isinstance(v, (tuple, list, np.ndarray)) else (v,), "", held, self.state._when)

    def _middle(self, its) -> np.ndarray:
        lo, hi = zip(*((self._number(x.get_corner((-1., -1., -1.))), self._number(x.get_corner((1., 1., 1.)))) for x in its))
        return (np.min(lo, 0) + np.max(hi, 0)) / 2

    def lost(self) -> None:
        """Where what goes on is not known here, nor is it after a later change of the same objects."""
        self.state.untold.update(k for k, h in self.real.items() if h.node is not None and follows(h.node, _FOLLOWED))

    def apply(self, draws) -> None:
        """Gives what the object is drawn as now what of it goes on. `draws`: `(what drew it so far, what draws it now)` for each outline
        (None: nothing), in the order of the alignment: the first of a leaf is drawn by itself, and the others in it."""
        from palladion.mobject.plain_reads import Off
        from palladion.mobject.pose import place

        if not self.known:
            raise NotKnown
        state, item = self.state, self.item
        now = self._drawing(item.mobjects[0])
        with Off():
            for x in now:
                for prop in follows(x.node, _FOLLOWED):
                    n = self._number(x.node.base(prop))
                    setattr(x.node, prop, tuple(map(float, n)) if len(n) > 1 else float(n[0]))
            staggers = bool(item.lag_ratio) and len(draws) > 1
            way = np.zeros(3) if staggers or not item.run_time or self.whole is None else self._middle(now) - self.whole
            hosts: dict[int, list] = {}
            for of, x in ((of, x) for of, x in draws if x is not None):
                h = self._host(of, self.stands) or (of if id(of) in self.real else None)
                if x.node is None:
                    raise NotKnown
                if h is not None and id(h) not in self.leaves and follows(h.node, _FOLLOWED):
                    raise NotKnown  # one that had become nothing by then, or whose values a play had taken off
                hosts.setdefault(id(h), []).append(x)
            for k, leaf in self.leaves.items():
                if k not in hosts and k not in state.vanished:
                    raise NotKnown
                self._leaf(k, leaf, hosts.get(k, ()), way)
        for k, h in self.real.items():  # which has noted how the target stands
            if (drawn := state.drawn.get(k)) is not None and drawn.by == item._made_seq:
                its = state.state(h)
                state.drawn[k] = drawn._replace(at=list(map(place, its._carriers() if drawn.whole else [its])))

    def _leaf(self, k: int, leaf, news, way) -> None:
        way = np.linalg.solve(leaf.above, way)
        own = way if leaf.middle is None or not news else np.linalg.solve(leaf.above, self._middle(news) - leaf.middle)
        goes = [own[d] if leaf.on[d] else way[d] for d in range(3)]
        origin = [leaf.at[d] if leaf.on[d] else float(leaf.place[d] + way[d]) for d in range(3)]
        if not news:  # nothing of it is seen: it goes along, and is taken up again from there
            if (node := self.state.touch(self.real[k]).node) is None:
                raise NotKnown
            node.translation = tuple(origin)
        for copied, x in enumerate(news):
            off = self._number(x.node.base("translation")) - goes - leaf.place
            x.node.__dict__[_IN] = k, copied > 0
            if leaf.sized:  # its points are those of the film's leaf
                self._in_leaf(x, leaf, off)
                x.node.translation = tuple(origin)
            else:
                x.node.translation = tuple(o + (float(e) if abs(e) > 1e-12 else 0.) for o, e in zip(origin, off))
            if "opacity" in leaf.paint and len(news) > 1:
                raise NotKnown
            for prop, v in {} if copied else leaf.paint.items():
                setattr(x.node, prop, v)

    def _in_leaf(self, x, leaf, off) -> None:
        """Has `x`, whose origin is `off` from the leaf's, stand as the leaf does, with its points where it draws the same."""
        if not x._has_own_points():
            raise NotKnown
        x.node.translation = (0., 0., 0.)
        size = self._number(x.node.base("scale"))
        A = np.linalg.solve(leaf.linear, _linear(x.node, self._number, size))
        for p, v in {"scale": (1., 1., 1.), "rotation": (0., 0., 0., 1.), "angle": 0., "skew": (0., 0., 0.)}.items():
            setattr(x.node, p, v)
        x._affine_own(lambda points: points @ A.T, A, np.zeros(3))
        x._shift_own(np.linalg.solve(leaf.linear, off))
        if any(self._number(x.node.base("translation"))):
            raise NotKnown
        for p, v in {**leaf.turn, "scale": leaf.scale}.items():
            setattr(x.node, p, v)
