"""How a mark (`marks.py`) goes along with what it lies on (C5; docs/doperpowers/specs/2026-12-25-marks.md).

What a mark lies on is remembered as it stood at the line that laid it, so what is edited later at the very same moment takes the mark
along too. What one play does to both, `Group(box, label).animate.shift(...)`, moves the mark once: it is among the `taken` steps of its
node, by which the engine counts it as the thing's motion and not as a move of the mark over it."""

from __future__ import annotations

from dataclasses import dataclass, replace

import numpy as np

from palladion.core.lighting import _Start, _Unknown
from palladion.core.nodes import Group, LaidOn, Surface, SurfaceMark, TakenAlong
from palladion.core.properties import PLACING
from palladion.core.tables import Copies as Rowed
from palladion.expr import call_site
from palladion.mobject import at_line, plain_reads
from palladion.mobject.frame import is_live
from palladion.mobject.values import is_expr


@dataclass(frozen=True, eq=False)
class Laid:
    """The line that laid a mark, and where the surfaces that it lies on stood there: a 4 x 4 matrix for each node, or None where that
    follows a value; `above`, the same of all that holds them, by the node's id. Of a copy, `of` is what the original had, which went
    on till the line `till`; of the shadow that answers for a mark at a line, `real` is that mark's."""

    mark: SurfaceMark
    things: tuple  # what it lies on, as the author names it
    line: object
    nodes: tuple = ()
    ways: tuple = ()
    above: dict = None
    of: Laid | None = None
    till: object = None
    real: Laid | None = None

    def under(self, memo: dict, mark: SurfaceMark, shadow: bool) -> Laid:
        """Of the copy `mark` (`mobject/copying.py`)."""
        if self.mark is mark:
            return self
        nodes = tuple(memo.get(id(n), n) for n in self.nodes)
        above = {id(m): (m, w) for n, w in (self.above or {}).values() for m in (memo.get(id(n), n),)}
        things = tuple(memo.get(id(h), h) for h in self.things)
        if shadow:  # which stands for the original
            return replace(self, things=things, nodes=nodes, above=above, real=self.real or self)
        return Laid(mark, things, self.line, nodes, self.ways, above, self.real or self, line())


def line():
    """This line of the script, None before the first play."""
    state = plain_reads.HOOK[0]
    scene = None if state is None else state._scene()
    return None if scene is None or not state.plays else scene._plays[-1].end


def laid(mark: SurfaceMark, things: tuple) -> Laid:
    """`mark` as laid on `things`, handles, at this line."""
    from .copies import Copies
    from .strewn import _surfaces

    state, nodes, ways, above = at_line.script(), [], [], {}
    handled = {id(h.node) for t in things for h in t.get_family()}
    for h in dict.fromkeys(h for t in things for h in t.get_family()):
        if h.node is None or isinstance(h, Copies):  # whose own rows are where they are by the table
            continue
        for n, real in _surfaces((h if state is None else state.state(h)).node, h.node, handled):
            nodes.append(real)
            ways.append(_stands(n, real, above))
    return Laid(mark, tuple(things), line(), tuple(nodes), tuple(ways), above)


def _stands(n, real, above: dict):
    start, chain = _Start(), []
    while real is not None:  # a shadow is held by those that are read with it alone
        chain.append((n or real, real))
        n, real = None if n is None else n.parent, real.parent
    at = np.eye(4)
    for n, real in reversed(chain):
        if at is not None:
            try:
                at = at @ start.placed(n)
            except _Unknown:
                at = None
        above[id(real)] = real, at
    return at


def again(was: Laid, now: Laid, L, about, v, carriers) -> Laid:
    """After an edit of `carriers`, handles, that moved the mark, by a shift `v` or a map: it stays as it was on those of its things that
    were moved with it."""
    if v is not None:
        L, about = np.eye(3), None
    try:
        A = mapped(L, about)
        if v is not None:
            A[:3, 3] = np.asarray(v, float)
    except (TypeError, ValueError):  # it follows a value
        return now
    moved = {id(h.node) for h in carriers if h.node is not None}

    def along(n) -> bool:
        while n is not None and id(n) not in moved:
            n = n.parent
        return n is not None

    ways = tuple(A @ w if w is not None and along(n) else x for n, w, x in zip(was.nodes, was.ways, now.ways, strict=True))
    return replace(now, ways=ways)


# -- at the compile -----------------------------------------------------------------------------------------------------
def _refuse(n: SurfaceMark, message: str, fix: str):
    from palladion.ir.diagnostics import DiagnosticError

    raise DiagnosticError("NOT_DRAWN_YET", message, *(n.site or call_site())[:2], fix=fix)


def _chain(n, top) -> list:
    out = []
    while n is not top:
        out.append(n)
        n = n.parent
    return out


def _holding(mark, n):
    """The nearest node that holds both."""
    up = {id(m) for m in _chain(mark, None)}
    while n is not None and id(n) not in up:
        n = n.parent
    return n


class _Moves:
    """What each play moves, by the clips that the compile has written."""

    def __init__(self, compiler):
        self.compiler, self.kept = compiler, {}

    def of(self, node) -> dict:
        """The items whose clips place `node`, by id: the item, its interval, and the leaf of the timeline that wrote it."""
        if (got := self.kept.get(id(node))) is None:
            got = self.kept[id(node)] = {}
            for prop in PLACING:
                for (leaf, by, *_), clip in zip(self.compiler.written.get((id(node), prop), ()), node.clips(prop)):
                    for a in by:
                        got.setdefault(id(a), (a, clip.interval, leaf))
        return got

    def along(self, chain: list) -> dict:
        return {k: v for n in reversed(chain) for k, v in self.of(n).items()}

    def ops(self, item, chain: list):
        """What a `.animate` does to what `chain` begins with, a step for each word; None where that isn't known."""
        views = getattr(getattr(item, "_views", None), "views", None)
        if views is None:
            return None
        ids = {id(n) for n in chain}
        found = [v._ops for v in views.values() if v._ops and id(v._real.node) in ids]
        return found[0] if len(found) == 1 and all(op[0] in ("shift", "affine") for op in found[0]) else None


def _alike(a: list, b: list) -> bool:
    """Whether two such lists of steps move the scene alike."""
    def same(x, y) -> bool:
        if x is None or y is None:
            return x is y
        return all(u is v or not is_expr(u) and not is_expr(v) and abs(u - v) <= 1e-9 * (1 + abs(u)) for u, v in zip(np.ravel(x), np.ravel(y), strict=True))

    return len(a) == len(b) and all(p[0] == q[0] and same(p[1], q[1]) and (p[0] == "shift" or same(p[2], q[2])) for p, q in zip(a, b))


def _map(ops):
    """What they are together, a 4 x 4 matrix; None where that isn't one of numbers."""
    if ops is None:
        return None
    out = np.eye(4)
    for op in ops:
        L, about, v = (np.eye(3), None, op[1]) if op[0] == "shift" else (op[1], op[2], (0, 0, 0))
        if is_live(*np.ravel(L), *(() if about is None else about), *v):
            return None
        A = mapped(L, about)
        A[:3, 3] += np.asarray(v, float)
        out = A @ out
    return out


def mapped(L, about) -> np.ndarray:
    A, p = np.eye(4), np.zeros(3) if about is None else np.asarray(about, float)
    A[:3, :3] = np.asarray(L, float)
    A[:3, 3] = p - A[:3, :3] @ p
    return A


def _since(compiler, leaf, at) -> bool:
    """Whether `leaf` plays after the line `at`."""
    return at is None or not (leaf is at.item or compiler._holds(at.item, leaf) or compiler.before(leaf, at.item))


def _steps(compiler, moves: _Moves, mark, receivers: list) -> list:
    """What plays move the mark and some of `receivers` alike, in their order: `(leaf, interval, which, the map or None)` each."""
    tops = [_holding(mark, n) for n in receivers]
    chains = {id(t): _chain(mark, t) for t in tops}
    its = {k: moves.along(c) for k, c in chains.items()}
    if not any(its.values()):
        return []
    found: dict = {}
    for k, (n, top) in enumerate(zip(receivers, tops, strict=True)):
        if not its[id(top)]:
            continue
        chain = _chain(n, top)
        theirs = moves.along(chain)
        for key, (item, interval, leaf) in its[id(top)].items():
            if key not in theirs:
                continue
            A, B = moves.ops(item, chains[id(top)]), moves.ops(item, chain)
            if A is not None and B is not None and not _alike(A, B):
                continue  # it moves each its own way, as `arrange` does
            found.setdefault(key, (leaf, interval, [], _map(A)))[2].append(k)
    steps = sorted(found.values(), key=lambda s: sum(compiler.before(o[0], s[0]) for o in found.values() if o is not s))
    others = {id(leaf): leaf for i in its.values() for _, _, leaf in i.values()}
    for leaf, interval, _, A in steps:
        if len(steps) != len({id(s[0]) for s in steps}) or any(o is not leaf and not compiler.before(o, leaf) and not compiler.before(leaf, o) for o in others.values()):
            _refuse(mark, f"{mark.type_name}: two animations move it at once, and one of them moves what it lies on too: that is not drawn yet.",
                    "Play one after the other, or move only the thing: the mark goes along.")
        if interval.max == 0 and A is None:
            _refuse(mark, f"{mark.type_name}: it is moved with what it lies on at one moment, by a change that isn't one of numbers: that is not drawn yet.",
                    "Move only the thing: the mark goes along.")
    return steps


def _under(top) -> list:
    out, stack = [], [top]
    while stack:
        n = stack.pop()
        if isinstance(n, Surface):
            out.append(n)
        stack.extend(reversed(n.children))
    return out


def _fades(compiler, node):
    """A single fade played on several members, not one staggered from member to member."""
    from palladion.animation.fading import FadeIn, FadeOut

    records = compiler.written.get((id(node), "opacity"), ())
    for i, ((leaf, authors, *_), _) in enumerate(zip(records, node.clips("opacity"))):
        for item in authors:
            if isinstance(item, (FadeIn, FadeOut)) and not item.lag_ratio:
                yield (leaf, item), i


def _unfade(node, common):
    """Leave the paint alone. A FadeIn after a change of opacity still resets it to the authored value."""
    changed = False
    for i, clip in enumerate(node.clips("opacity")):
        if i not in common:
            changed = True
        elif common[i].fade_in and changed:
            base = node.base("opacity")
            node.tween("opacity", start=base, to=base, during=clip.interval, release=clip.release, site=clip.site)
            node.put_clip_for(clip)
        else:
            node.drop_clip(clip)


def _wrap(node):
    """An identity group in the same place in paint order, and the same column of a Copies."""
    parent, group = node.parent, Group()
    at = parent.children.index(node)
    parent.add(group)
    parent.children[at] = parent.children.pop()
    node.parent = None
    group.add(node)
    return group


def _over(node, fades):
    group = _wrap(node)
    for clip, fade in fades:
        group.progress("opacity", lambda p, cur, *, f=fade: f._paint_fade.read("value"), during=clip.interval, release=clip.release, site=clip.site)


def _fade_once(compiler, marks):
    """A Group need not have a node. Its fade then has a clip on each member. Keep the surface's, not both.
    Paint that crosses the group's edge needs a different opacity track on either side of it."""
    panes, shared, parts = {}, {}, {}
    for mark, receivers in marks:
        fades = {key: (node, i) for node in _chain(mark, None) for key, i in _fades(compiler, node)}
        if not fades:
            continue
        groups = {}
        for surface in receivers:
            common = set()
            for node in _chain(surface, _holding(mark, surface)):
                for key, i in _fades(compiler, node):
                    if key not in fades:
                        continue
                    carrier, at = fades[key]
                    if carrier is not mark and _under(carrier):
                        continue
                    common.add(key)
                    shared.setdefault(carrier, {})[at] = key[1]
                    if node is surface:
                        panes.setdefault(surface, {})[i] = key[1]
            groups.setdefault(frozenset(common), []).append(surface)
        parts[mark] = groups, fades

    # Keep the row choice on the original child, even when the paint it carries splits in two.
    for mark, (groups, fades) in parts.items():
        if not groups:
            continue
        parent = _wrap(mark) if len(groups) > 1 else None
        for j, (common, on) in enumerate(groups.items()):
            part = mark if not j else mark.copy(keep_clip=lambda _: True)
            if parent:
                if j:
                    parent.add(part)
                part.on = tuple(on)
            extra = [(node.clips("opacity")[i], key[1]) for key, (node, i) in fades.items()
                     if node is not mark and i in shared.get(node, {}) and key not in common]
            if extra:
                _over(part, extra)
            if j:
                _unfade(part, {fades[k][1]: k[1] for k in common if fades[k][0] is mark})
        shared[mark] = {fades[k][1]: k[1] for k in next(iter(groups)) if fades[k][0] is mark}
    for node, common in shared.items():
        _unfade(node, common)
    for surface, common in panes.items():
        # The renderer takes a pane's own opacity for its transmission beneath the paint. Fade the two from above.
        base = surface.base("opacity")
        clips = surface.clips("opacity")
        if not is_expr(base) and base == 1 and not surface.maps and surface.shader is None and len(clips) == len(common):
            continue
        _over(surface, [(clips[i], fade) for i, fade in common.items()])
        _unfade(surface, common)


def lie(compiler) -> None:
    """Once every clip is written: from what each of the scene's marks goes along with the things that it lies on, and what moves both."""
    marks, stack = [], [compiler.core.root]
    while stack:
        n = stack.pop()
        stack.extend(n.children)
        if not isinstance(n, SurfaceMark):
            continue
        if n.by_row is not None:
            up = n.parent
            while up is not None and not isinstance(up, Rowed):
                up = up.parent
            if up is None:
                from palladion.ir.diagnostics import DiagnosticError

                raise DiagnosticError("MARK_INVALID", f"{n.type_name}: where does it lie?", *n.by_row,
                                      fix="Say at=, a point near its place on the thing, or facing=, the way it faces, or both; in P.Copies(mark, rows) the rows say it.")
        if n.sticks and not n.goes_along or any(m.clips("opacity") for m in _chain(n, None)):
            marks.append(n)
    moves, painted = _Moves(compiler), []
    for n in marks:
        receivers = list({id(s): s for top in (n.on or (compiler.core.root,)) for s in _under(top)}.values())
        painted.append((n, receivers))
        if not n.sticks or n.goes_along:
            continue
        lay: Laid | None = n.__dict__.get("laid_as")
        if lay is not None and lay.line is not None:
            n.laid_at = compiler.point(lay.line, n.site)[0]
        steps = [s for s in _steps(compiler, moves, n, receivers) if lay is None or _since(compiler, s[0], lay.till if lay.of else lay.line)]
        taken = []
        if lay is not None and lay.of is not None:
            taken = _earlier(compiler, moves, lay, {id(s): s for s in receivers})
        taken += [TakenAlong(iv.start, iv.end, tuple(receivers[k] for k in which), None if iv.max else A, None) for _, iv, which, A in steps]
        n.taken = tuple(taken)
        n.laid_on = () if lay is None else tuple(_stated(compiler, moves, n, lay, receivers, {id(m) for t in taken for m in t.on}))
    _fade_once(compiler, painted)


def _earlier(compiler, moves: _Moves, lay: Laid, receivers: dict) -> list:
    """What moved the mark that this is a copy of along with its things, up to the line of the copy: `lay.nodes` stand for those of `lay.of`."""
    of = lay.of
    out = [] if of.of is None else _earlier(compiler, moves, replace(of, nodes=lay.nodes), receivers)
    if of.mark.parent is None:  # no film has it
        return out
    now = [n if n.parent is not None else None for n in of.nodes]
    known = [k for k, n in enumerate(now) if n is not None and _root(n) is _root(of.mark)]
    for item, iv, which, A in _steps(compiler, moves, of.mark, [of.nodes[k] for k in known]):
        if _since(compiler, item, of.till if of.of else of.line) and lay.till is not None and not _since(compiler, item, lay.till):
            on = tuple(m for k in which if id(m := lay.nodes[known[k]]) in receivers)
            if on:
                out.append(TakenAlong(iv.start, iv.end, on, None if iv.max else A, of.mark))
    return out


def _root(n):
    while n.parent is not None:
        n = n.parent
    return n


def _stated(compiler, moves: _Moves, mark, lay: Laid, receivers: list, taken: set):
    """Where they stood, of those that the moment of laying doesn't say."""
    here = {id(n) for n in receivers}
    for n, way in zip(lay.nodes, lay.ways, strict=True):
        if id(n) not in here:
            continue
        top = _holding(mark, n)
        chain, above = _chain(n, top), (lay.above or {}).get(id(top))
        if way is not None and (above is None or above[1] is not None):
            to = way if above is None else np.linalg.inv(above[1]) @ way
            if above is None and any(moves.of(m) or m.stated_properties().keys() & set(PLACING) for m in _chain(top, None)):
                to = None
        else:
            to = None
        if to is None:
            if lay.of is not None and n not in lay.of.nodes:
                _refuse(mark, f"{mark.type_name}: it is a copy of a mark on a thing whose place followed a value as that mark was laid: that is not drawn yet.",
                        "Lay a new mark on the copy.")
            continue
        if not any(moves.of(m) for m in chain) and id(n) not in taken:
            start, now = _Start(), np.eye(4)
            try:
                for m in reversed(chain):
                    now = now @ start.placed(m)
            except _Unknown:
                now = None
            if now is not None and np.allclose(now, to, rtol=0, atol=1e-12 * (1 + np.abs(to).max())):
                continue
        yield LaidOn(n, tuple(map(float, to[:3].T.reshape(-1))))
