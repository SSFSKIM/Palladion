"""Two drawings that are made of the same parts, two poses of a figure, a man and a wolf, on the way from the one to the other: every part that both have stays one thing all the way.

`parts` says which parts those are, `limbs` how they turn and stay joined. Here it is drawn, from the back to the front, each part once: its outline bends, its paint goes over from the one's to the
other's, and is as sharp as they are. What only one of the two has hangs on what both have, moves with that, and has drawn back into the place where it is joined before the middle; what only the second
has grows out of there after it.

**The order.** A part that lies behind another in the one drawing and before it in the other, an arm that swings past the body, is drawn at both places of the order for a moment: the one before the other
comes, or goes, softly while what lies behind is whole. That happens when the two are least over one another."""

from __future__ import annotations

import math
from typing import Sequence

import numpy as np

from palladion import expr as X
from palladion.core import nodes as N
from palladion.core.linear import moving
from palladion.expr import Expr
from palladion.ir import schema_fb as fb
from palladion.morph.laid.outline import area
from palladion.rig.net import net

from .contour import _within
from .drawn import Drawn, copied
from .limbs import Moved
from .parts import Looks, NoParts, Part, _SHARES, even, looked, met, tops_of

#: So much of what is seen of both drawings must be parts that both have, of the one that has less of it; and one part alone is no figure.
ENOUGH, LEAST = .5, 2
#: And what is painted on a part may slide on it no further than this, of the size of all.
SLIDES = .07
#: From where to where of the way what only the first has draws back; what only the second has grows as long before the end. The paint goes over; and how long one comes before another, half of it.
BACK, OVER, PASSES = (.04, .5), (.2, .8), .07
#: From where to where a shape that becomes a line takes the line's paint.
FLAT = .72, .98
#: And from where to where what is painted on such a one draws back: the lid closes over it.
LIDS = .5, .92


class Figure:
    """Two drawings as parts that go over. Its places are told from the middle of the first. `good`: whether it is so."""

    weak = None

    def __init__(self, first: Drawn, second: Drawn, names: Sequence[dict] = ({}, {}), same: Sequence[tuple] = (), marks: Sequence[tuple] = ()):
        self.drawings = first, second
        boxes = np.array([first.box, second.box])
        self.middles = (boxes[:, :2] + boxes[:, 2:]) / 2
        self.good = False
        try:
            self.looks = tuple(looked(d, n) for d, n in zip(self.drawings, names))
        except NoParts:
            return
        self.got = met(*self.looks, [tuple({k for k, p in enumerate(x.parts) if any(id(q.node) in its for q in (p.piece, *p.leaves))} for x, its in zip(self.looks, one)) for one in same], marks)
        self.good = len(self.got.pairs) >= LEAST and min(self.got.much) >= ENOUGH
        if not self.good:
            return
        parts = [x.parts for x in self.looks]
        w = np.array([parts[0][i].much for i, _ in self.got.pairs])
        self.grows = float(np.exp(np.average([math.log(parts[1][j].much / parts[0][i].much) / 2 for i, j in self.got.pairs], weights=w)))
        if abs(self.grows - 1) < .03:
            self.grows = 1.0
        self.cell = self.looks[0].size / 488
        self.moved = Moved(*self.looks, self.got, self.middles, self.grows, .1 * self.cell, marks)
        if self.slips() > SLIDES:
            self.good = False
            return
        self.riders = [*self._riders(0), *self._riders(1)]
        self._seen: dict = {}
        self.order = self._ordered()

    def slips(self) -> float:
        """How far what is painted on a part slides on it, on the mean, of the size of all. On a coat a button stays, or nearly. The shapes of a traced picture are no parts: a finger of it is a patch of light,
        one of shade and one of line, a patch goes with another as large that lies elsewhere, and all of it would fall apart."""
        m, parts = self.moved, [x.parts for x in self.looks]
        much = far = 0.0
        for k, (i, j) in enumerate(self.got.pairs):
            on = [h for h in np.flatnonzero(m.on_other[k] >= .8) if h != k and h not in self.got.behind]
            if k in self.got.behind or not on:
                continue
            seen = min(parts[0][i].seen, parts[1][j].seen / self.grows ** 2)
            much, far = much + seen, far + seen * min(m.slides(k, h) for h in on)
        return far / max(much, .005 * sum(p.seen for p in parts[0])) / self.looks[0].size

    # -- what only one of the two has --------------------------------------------------------------------------------
    def _riders(self, of: int) -> list:
        """Each such part with the limb it goes with, and where all its lines go: `(of, part, limb, its map)`."""
        look, alone = self.looks[of], self.got.alone[of]
        limb = {p[of]: k for k, p in enumerate(self.got.pairs) if self.got.behind.get(k, (2, 0))[0] != of}
        out, left = [], list(alone)
        mine = np.array(sorted(limb))
        size = look.masks.reshape(len(look.parts), -1).sum(1)
        while left:
            group, todo = [left.pop(0)], None
            todo = list(group)
            while todo:
                k = todo.pop()
                on = [m for m in left if look.touch[k, m] > 0 and not self._lies_in(look, m, mine, size) and not self._lies_in(look, k, mine, size)]
                for m in on:
                    left.remove(m)
                group += on
                todo += on
            touch = look.touch[np.ix_(group, mine)]
            if touch.max() > 0:
                i, j = np.unravel_index(int((touch * (1 + .2 * (np.array([look.parts[m].much for m in mine]) / max(p.much for p in look.parts)))[None]).argmax()), touch.shape)
                at, host = look.at[group[i], mine[j]], int(mine[j])
            else:
                far = [np.linalg.norm(look.parts[m].middle - look.parts[group[0]].middle) for m in mine]
                host = int(mine[int(np.argmin(far))])
                at = look.parts[group[0]].middle
            for k in group:
                if len(group) == 1 and self._lies_in(look, k, mine, size):  # painted on it: it bends with it, and goes where it is
                    on = [m for m in mine if (look.masks[k] & look.masks[m]).sum() > .8 * size[k]]
                    host = int(min(on, key=lambda m: (size[m], m)))
                    out.append((of, k, limb[host], None, look.parts[k].middle))
                else:
                    out.append((of, k, limb[host], at, at))
        return out

    @staticmethod
    def _lies_in(look: Looks, k: int, mine: np.ndarray, size: np.ndarray) -> bool:
        return bool(((look.masks[mine] & look.masks[k]).sum((1, 2)) > .8 * size[k]).any())

    # -- from the back to the front -------------------------------------------------------------------------------------
    def _ordered(self) -> list[tuple]:
        """All that is drawn, from the back to the front: `(what, fade)`, `what` the number of a pair, or of a rider after them; `fade`: None, or how what is at two places of the order comes and
        goes at this one (`_passing`)."""
        n = len(self.got.pairs)
        pairs = [tuple(self.got.behind[k][1] if k in self.got.behind and self.got.behind[k][0] == of else p[of] for of in (0, 1)) for k, p in enumerate(self.got.pairs)]
        numbers = self.got.pairs
        much = np.array([self.looks[0].parts[i].much * (.01 if k in self.got.behind else 1) for k, (i, _) in enumerate(numbers)]) + 1e-12
        by = sorted(range(n), key=lambda k: pairs[k][0])
        # the most that keeps its order
        best, before = {}, {}
        for x, k in enumerate(by):
            its = [(best[m], m) for m in by[:x] if pairs[m][1] < pairs[k][1]]
            top = max(its, default=(0.0, None))
            best[k], before[k] = top[0] + much[k], top[1]
        k = max(best, key=best.get)
        stays = []
        while k is not None:
            stays.append(k)
            k = before[k]
        stays = stays[::-1]
        slots, key = [], {}
        for k in range(n):
            slots.append([sum(pairs[s][of] < pairs[k][of] for s in stays) for of in (0, 1)])
            if k in stays:
                key[k] = [((stays.index(k), 1, 0), None)]
                continue
            a, b = slots[k]
            between = stays[min(a, b):max(a, b)]
            over = [any(self.looks[of].touch[numbers[k][of], numbers[s][of]] > 0 for s in between) for of in (0, 1)]
            one, two = (a, 0, pairs[k][0]), (b, 0, pairs[k][1])
            if a == b or not over[1]:
                key[k] = [(one, None)]
            elif not over[0]:
                key[k] = [(two, None)]
            else:
                when = self._apart(k, [m for m in between if any(self.looks[of].touch[numbers[k][of], numbers[m][of]] > 0 for of in (0, 1))])
                key[k] = [(one, (-1, when, -1) if a > b else (0, when, 1)), (two, (1, when, 1) if b > a else (0, when, -1))]
        # a hand goes with its arm, though the hand itself lies over nothing
        way, joined = lambda k: slots[k][1] - slots[k][0], lambda k, m: all(look.touch[numbers[k][of], numbers[m][of]] > 0 for of, look in enumerate(self.looks))  # noqa: E731
        todo = [k for k in key if len(key[k]) == 2]
        while todo:
            m = todo.pop()
            for k in key:
                if k not in stays and len(key[k]) == 1 and way(k) * way(m) > 0 and joined(k, m):
                    key[k] = [((slots[k][of], 0, pairs[k][of]), f) for of, (_, f) in enumerate(key[m])]
                    todo.append(k)
        # movers that lie together go at one time
        for k in key:
            for m in key:
                if m < k and len(key[k]) == len(key[m]) == 2 and slots[k] == slots[m]:
                    key[k] = [(x, (f[0], key[m][0][1][1], f[2])) for x, f in key[k]]
                    break
        out = [((*x, 0, 0), k, f) for k in key for x, f in key[k]]
        for r, (of, k, host, *_) in enumerate(self.riders):
            mine = [m for m in range(n) if (slots[m] == slots[host] and m not in stays)] if host not in stays else stays
            ranks = {pairs[m][of]: m for m in mine}
            under = max((x for x in ranks if x < k), default=None)
            on, side = (ranks[under], 1) if under is not None else (ranks[min(ranks)], -1)
            out += [((*x, side, k), n + r, f) for x, f in key[on]]
        return [(what, fade) for _, what, fade in sorted(out, key=lambda x: x[0])]

    def _apart(self, k: int, between: Sequence[int]) -> float:
        """When on its way a limb lies least over some others."""
        its = [(sum(int((self._there(k, r) & self._there(m, r)).sum()) for m in between) + 40 * abs(r - .5), r) for r in np.linspace(.2, .8, 7)]
        return float(min(its)[1])

    def _there(self, k: int, r: float, n: int = 80) -> np.ndarray:
        """The squares that a limb covers at a share of the way."""
        if (k, r) not in self._seen:
            from .stage import shares

            told, s = self.moved.told, self.moved.limbs[k].strands[0]
            low, high = told.min((0, 1)), told.max((0, 1))
            cell = float((high - low).max()) / n
            p = (np.einsum("nkd,k->nd", told[s.at:s.at + len(s.ends[0])], np.array(shares(r, self.moved.shares), float)) - low) / cell - .5
            p = p if s.closed else np.vstack([p + (0, .5 * max(1.0, s.wide / cell)), (p - (0, .5 * max(1.0, s.wide / cell)))[::-1]])
            out = np.zeros((n, n), bool)
            a, b = np.clip(np.floor(p.min(0)).astype(int), 0, n), np.clip(np.ceil(p.max(0)).astype(int) + 1, 0, n)
            y, x = np.mgrid[a[1]:b[1], a[0]:b[0]]
            out[a[1]:b[1], a[0]:b[0]] = _within(p, np.stack([x.ravel(), y.ravel()], 1).astype(float)).reshape(x.shape)
            self._seen[k, r] = out
        return self._seen[k, r]

    # -- drawing ----------------------------------------------------------------------------------------------------------
    def stage(self, r, at=None) -> N.Group:
        from .stage import eased, shares, xy

        out = N.Group(type_name="OneShape")
        out.translation = (*map(float, self.middles[0] if at is None else at), 0.0)
        g = 1.0 if self.grows == 1.0 else X.exp(r * math.log(self.grows))
        self.r, self.over = r, eased(r, *OVER)
        self.parts = [v * g for v in shares(r, self.moved.shares)]
        self.moves = xy(self.parts)
        self.sizes = 1.0 if self.grows == 1.0 else g, 1.0 if self.grows == 1.0 else X.exp((r - 1.0) * math.log(self.grows))
        self.nets, self.paints, self.sources = N.Group(type_name="Nets"), {}, self._sources()
        shares_ = [tops_of(d)[1] for d in self.drawings]
        for k, name in enumerate(_SHARES):
            a, b = shares_[0][k], shares_[1][k]
            if (a, b) != (1.0, 1.0):
                setattr(out, name, a if a == b else a * (1.0 - self.over) + b * self.over)
        if (page := self._page()) is not None:
            page.group_part = fb.Part.Clip
            out.add(page)
        run: list = []
        for what, fade in [*self.order, (None, "end")]:
            if run and fade != run[-1][1]:
                its = [x for w, _ in run for x in self._made(w)]
                much = run[0][1]
                if much is None:
                    out.add(*its)
                elif its:
                    out.add(self._passing(its, *much))
                run = []
            if what is not None:
                run.append((what, fade))
        if self.nets.children:
            kids = list(self.nets.children)
            self.nets.children = []
            for x in kids:
                x.parent = None
            out.add(*kids)
        return out

    def _page(self) -> N.LinearPath | None:
        """The edge of the page, where one of the two is cut at it: from that of the one to that of the other, or to what holds all of it."""
        from .parts import lines_of

        pages = [tops_of(d)[2] for d in self.drawings]
        if pages == [None, None]:
            return None
        told, n = self.moved.told, 8
        low, high = told.min((0, 1)), told.max((0, 1))
        low, high = low - .5 * (high - low), high + .5 * (high - low)
        all_ = np.array([low, (high[0], low[1]), high, (low[0], high[1])])
        out = []
        for page, middle, s in zip(pages, self.middles, (1.0, self.grows)):
            line = all_ if page is None else (lines_of(page, self.cell, True)[0][0] - middle) / s
            line = line if area(line) > 0 else line[::-1]
            line = np.roll(line, -int((line @ (1, 1)).argmin()), 0)  # from its lower left corner on
            out.append(line)
        if len(out[0]) != len(out[1]) or len(out[0]) > n:  # other than corners
            out = [np.stack([even(np.asarray(x), True, 256).real, even(np.asarray(x), True, 256).imag], 1) for x in out]
        parts = [(1.0 - t) * out[0] + t * out[1] for t in self.moved.shares]
        return N.LinearPath(_verbs(len(out[0]), True), moving(np.stack(parts, 1).reshape(len(out[0]), -1).astype(np.float32), self.moves), type_name="Page")

    def _passing(self, its: list, way: int, when: float, front: int) -> N.Group:
        """What is at one of its two places in the order: before the others it comes (1) or goes (-1) softly, behind them (0) it is there till that has come, or from when it begins to go."""
        from .stage import eased

        g = N.Group(type_name="Passes")
        g.add(*its)
        a, b = when - PASSES, when + PASSES
        if way:
            g.isolate = True
            much = eased(self.r, a, b)
            g.layer_opacity = much if way > 0 else 1.0 - much
            g.visible = X.where(self.r > a, 1.0, 0.0) if way > 0 else X.where(self.r < b, 1.0, 0.0)
        else:
            g.visible = X.where(self.r < b, 1.0, 0.0) if front > 0 else X.where(self.r > a, 1.0, 0.0)
        return g

    def _made(self, what: int) -> list:
        n = len(self.got.pairs)
        return self._pair(what) if what < n else self._rider(*self.riders[what - n])

    def _pair(self, k: int) -> list:
        a, b = (x.parts[i] for x, i in zip(self.looks, self.got.pairs[k]))
        limb = self.moved.limbs[k]
        verbs = np.concatenate([_verbs(len(s.ends[0]), s.closed) for s in limb.strands])
        told = np.concatenate([self.moved.told[s.at:s.at + len(s.ends[0])] for s in limb.strands])
        weights = told.reshape(len(told), -1).astype(np.float32)
        line = lambda name: N.LinearPath(verbs, moving(weights, self.moves), type_name=name)  # noqa: E731
        kinds = bool(a.wide) == bool(b.wide)
        lit = any(d.needs(p.piece) for d, p in zip(self.drawings, (a, b)))
        if a.plain and b.plain and kinds and not lit:
            return [self._mixed(line("Part"), a, b)]
        if a.plain and b.plain and not lit:  # a line in the one, a shape in the other
            return [self._mixed(line("Part"), a, b, True)]
        both = N.Group(type_name="Part")
        both.isolate = True
        for of, p in ((0, a), (1, b)):
            much = self.over if of else 1.0 - self.over
            made = self._copy(p, of, lambda x, of=of: self.moved.along(k, x, of), k, None, line if not p.formed and bool(p.wide) == (not limb.strands[0].closed or bool(a.wide and b.wide)) else None)
            if made is None:
                continue
            g = N.Group(type_name="Side")
            g.isolate, g.blend, g.layer_opacity = True, fb.BlendMode.PlusLighter, much
            g.visible = X.where(much > 0.0, 1.0, 0.0)
            g.add(made)
            both.add(g)
        return [both]

    def _mixed(self, g: N.LinearPath, a: Part, b: Part, shape: bool = False) -> N.LinearPath:
        """One outline with the paint of both."""
        p, q = a.leaves[0], b.leaves[0]
        from .stage import eased

        # a shape that becomes a line keeps its paint till it is nearly that, a lid that comes down over an eye
        over = self.over if not shape else eased(self.r, *(FLAT if b.wide else (1 - FLAT[1], 1 - FLAT[0])))
        mixed = lambda x, y: tuple(u if u is v or not isinstance(u, Expr) and not isinstance(v, Expr) and u == v else u * (1.0 - over) + v * over for u, v in zip(x, y, strict=True))  # noqa: E731
        node = p.node if len(a.lines) >= len(b.lines) else q.node
        for k in ("fill_rule", "join", "cap", "miter_limit"):
            setattr(g, k, getattr(node, k))
        if shape:
            paints = [[x.paint(f"{'stroke' if part.wide else 'fill'}_{what}") for x, part in ((p, a), (q, b))] for what in ("color", "opacity")]
            g.fill_color, g.fill_opacity = mixed(*paints[0]), mixed(*paints[1])[0]
            wide = [(0.0,) if part.wide else (x.paint("stroke_width")[0] * x.thick * s,) for x, part, s in ((p, a, self.sizes[0]), (q, b, self.sizes[1]))]
            line = q if a.wide else p
            g.stroke_color, g.stroke_opacity, g.stroke_width = line.paint("stroke_color"), line.paint("stroke_opacity")[0], mixed(*wide)[0]
        else:
            for part in ("fill", "stroke"):
                colours = [x.paint(f"{part}_color") for x in (p, q)]
                much = [x.paint(f"{part}_opacity") for x in (p, q)]
                if part == "stroke":  # a line that only one has has its colour all the way
                    much = [m if x.wide else (0.0,) for m, x in zip(much, (p, q))]
                none = [not isinstance(m[0], Expr) and m[0] == 0 for m in much]
                if none[0] != none[1]:
                    colours = [colours[none[0]]] * 2
                    if part == "stroke":
                        much = [much[none[0]]] * 2
                setattr(g, f"{part}_color", mixed(*colours))
                setattr(g, f"{part}_opacity", mixed(*much)[0])
            g.stroke_width = mixed(*[(x.paint("stroke_width")[0] * x.thick * s if x.wide else 0.0,) for x, s in zip((p, q), self.sizes)])[0]
        share = [tuple(u * v for u, v in zip(part.share, [float(x.value(k)[0]) for k in _SHARES])) for part, x in ((a, p), (b, q))]
        for k, name in enumerate(_SHARES):
            if (share[0][k], share[1][k]) != (1.0, 1.0):
                setattr(g, name, mixed((share[0][k],), (share[1][k],))[0])
        return g

    def _copy(self, p: Part, of: int, way, limb: int, held=None, line=None, sized=1.0, moves=None) -> N.Node | None:
        """A part of one of the two as it is painted there, bent by `way`: where places of it are at each of the shares; it goes with a `limb`, `held` stiffly at a place of it or not. `line(name)`: its own outline, where that is another."""
        from .stage import _MARGIN, flat

        moves = moves or self.moves
        if self.drawings[of].needs(p.piece):
            return self._pictured(p, of, way, moves, limb, held)
        flatten = lambda x: (lambda w: w.reshape(len(w), -1).astype(np.float32))(way(x))  # noqa: E731
        cell = self.looks[of].size / 488
        nets: dict = {}

        def lines(q, clips):
            if line is not None and not p.whole and q is p.leaves[0]:
                return {"fill": line(q.node.type_name)}
            return {part: N.LinearPath(verbs, moving(flatten(places), moves), widths=widths, type_name=q.node.type_name) for part, (verbs, places, widths) in flat(q, cell)
                    if part == "fill" or not clips}

        def rest(node):
            key = None if node is None else id(node.rest)
            if key not in nets:
                if node is None:
                    places, triangles = self._sheet(p, way, _MARGIN * cell + max((q.wide for q in p.leaves), default=0.0) / 2)
                    nets[key] = N.RestMesh(places, triangles, moving(flatten(places), moves))
                else:
                    at = self.drawings[of].nets[key]
                    nets[key] = N.RestMesh(at.rest.places, at.rest.triangles, moving(flatten(at.at), moves))
                self.nets.add(nets[key])
            return nets[key]

        made = copied(p.piece, lines, rest, self.sizes[of] * sized)
        if made is not None and p.share != (1.0, 1.0, 1.0):
            for name, v in zip(_SHARES, p.share):
                setattr(made, name, getattr(made, name) * v)
        return made

    def _sources(self) -> dict:
        """What can't be bent by its outlines, light, soft edges, letters, films, as a source for each part that has such: by which of the two, the part, and the limb that it goes with."""
        out = {}
        for of, drawing in enumerate(self.drawings):
            its = {(of, p[of], k): None for k, p in enumerate(self.got.pairs)} | {(of, k, limb): None for o, k, limb, *_ in self.riders if o == of}
            its = [x for x in its if drawing.needs(self.looks[of].parts[x[1]].piece)]
            its.sort(key=lambda x: x[1])  # from the back to the front, as what throws a shadow is before what it falls on
            if its:
                out |= zip(its, drawing.of_pieces([self.looks[of].parts[k].piece for _, k, _ in its]), strict=True)
        return out

    def _pictured(self, p: Part, of: int, way, moves, limb: int, held) -> N.Node:
        """A part as a picture of itself that lies on a net. Its source is turned and moved as the part is, so its lamps light it where it is."""
        from .picture import carried
        from .stage import _MARGIN, flat, shares, xy

        cell = self.looks[of].size / 488
        flatten = lambda x: (lambda w: w.reshape(len(w), -1).astype(np.float32))(way(x))  # noqa: E731
        beyond = _MARGIN * cell + max((q.wide for q in p.leaves), default=0.0) / 2 + max((q.margin() for q in p.piece.all()), default=0.0)
        places, triangles = self._sheet(p, way, beyond)
        k = next(i for i, q in enumerate(self.looks[of].parts) if q is p)
        if (of, k, limb) not in self.paints:
            source, told = self.sources[of, k, limb], self.moved.shares
            near = np.vstack([x for x, _ in p.lines])
            w = self.moved.along(limb, near, of) if held is None else self.moved.carried(limb, held, near, of)[0]
            u, v = near - near.mean(0), w - w.mean(0)
            turns = np.unwrap(np.arctan2((u[:, :1] * v[..., 1] - u[:, 1:] * v[..., 0]).sum(0), (u[:, :1] * v[..., 0] + u[:, 1:] * v[..., 1]).sum(0)))
            turns -= turns[0 if of == 0 else -1]
            angle = sum(float(a) * s for a, s in zip(turns, shares(self.r, told)))
            x, y = (sum(s * float(a) for s, a in zip(self.parts, w.mean(0)[:, d])) for d in (0, 1))
            size, m = self.sizes[of], near.mean(0)
            c, s = X.cos(angle) * size, X.sin(angle) * size
            source.angle, source.scale = angle, (size, size, 1.0)
            source.translation = (x - c * float(m[0]) + s * float(m[1]), y - s * float(m[0]) - c * float(m[1]), 0.0)
            source.group_part = fb.Part.Source
            self.paints[of, k, limb] = paint = N.SoftPicture(source)
            paint._like = tuple(map(float, p.colour))
            self.nets.add(source, paint)
        net_ = N.RestMesh(places, triangles, moving(flatten(places), moves))
        self.nets.add(net_)
        out = carried(net_, self.paints[of, k, limb], flatten(places), moves)
        q = p.leaves[0]
        verbs, at, _ = flat(q, cell)[0][1]
        out._like = verbs, N.LinearPath(verbs, moving(flatten(at), moves)).terms, beyond
        out.blend = p.piece.node.blend
        for name, v in zip(_SHARES, p.share):
            setattr(out, name, v)
        return out

    def _sheet(self, p: Part, way, margin: float) -> tuple[np.ndarray, np.ndarray]:
        """The net that a part's paints lie on: one square, where the part goes by one map; else as fine as it bends."""
        q = np.concatenate([x.points for x in p.leaves])
        low, high = q.min(0) - margin, q.max(0) + margin
        near = np.concatenate([even(x, closed, 48) for x, closed in p.lines[:3]])
        near = np.stack([near.real, near.imag], 1)
        if half := max((x.wide for x in p.leaves), default=0.0) / 2:  # one map takes any two pieces of a line to any two, but not what is beside them
            near = np.concatenate([near + half * np.array(d) for d in ((0, 0), (1, 0), (-1, 0), (0, 1), (0, -1))])
        w = way(near)
        ones = np.column_stack([near, np.ones(len(near))])
        fit, *_ = np.linalg.lstsq(ones, w.reshape(len(w), -1), rcond=None)
        if np.linalg.matrix_rank(ones, 1e-6) == 3 and np.abs(ones @ fit - w.reshape(len(w), -1)).max() < 2 * self.cell:
            corners = np.array([low, (high[0], low[1]), high, (low[0], high[1])])
            return corners, np.array([(0, 1, 2), (0, 2, 3)])

        class Bends:
            @staticmethod
            def weights(x):
                return (lambda w: w.reshape(len(w), -1))(way(np.asarray(x).reshape(-1, 2)))

        from .stage import shares, xy

        outlines = [(x.line.verbs, x.points) for x in p.leaves]
        told = len(self.moved.shares)  # of what draws back too, the places it goes to come after those: it is bent the most while none of it has
        got = net(outlines, Bends, moves=[np.array(xy([*shares(t, self.moved.shares), *[0.0] * (w.shape[1] - told)]), float) for t in (0.0, .25, .5, .75, 1.0)], margin=margin)
        return got.places, got.triangles

    def _rider(self, of: int, k: int, limb: int, held, middle) -> list:
        """A part that only one of the two has."""
        from .stage import eased, xy

        p = self.looks[of].parts[k]
        host = [x.parts[i] for x, i in zip(self.looks, self.got.pairs[limb])]
        a, b = LIDS if held is None and host[1 - of].wide and not host[of].wide else BACK
        much = 1.0 - eased(self.r, a, b) if of == 0 else eased(self.r, 1 - b, 1 - a)
        back = self.moved.along(limb, middle, of)

        def way(x):
            w = self.moved.along(limb, x, of) if held is None else self.moved.carried(limb, held, x, of)[0]
            return np.concatenate([w, np.broadcast_to(back, w.shape)], 1)

        moves = xy([*(v * much for v in self.parts), *(v * (1.0 - much) for v in self.parts)])
        made = self._copy(p, of, way, limb, held, None, much, moves)
        if made is None:
            return []
        g = N.Group(type_name="Alone")
        g.visible = X.where(much > 0.0, 1.0, 0.0)
        g.add(made)
        return [g]


def _verbs(n: int, closed: bool) -> np.ndarray:
    V = fb.PathVerb
    return np.r_[V.MoveTo, np.full(n - 1, V.LineTo), *([V.Close] if closed else [])].astype(np.uint8)


__all__ = ["Figure"]
