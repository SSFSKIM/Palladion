"""What was played on things that name a theme's tokens, where the theme then changes (`theme.tokens`).

An animation holds the value it ended on, and starts from the one it found, as numbers. But `card.animate.set_fill("coat")` says
no number: it leaves the card in what the scene's theme calls coat, whatever that is by then. So a property that names a token
an animation of the theme changes gets no clip in the package. It is written as its whole history, one expression of the time
(`moments`): what each animation makes of what was there before it, as it runs and as it ends, with the tokens as they are at
the frame, and all else as it was at the instant the animation took it or let it go.

A Transform's drawing has its fill and its stroke from the build, made of its two shapes' as the play began and ended. From
its end on a clip says them in the same way, of the shape it turned into, and so on through the next Transform.

The theme is the film's: it changes in a layer with time of its own (`mobject.own_time`) when it changes in the film, and all
else in that layer goes by the layer's. So a layer has a tracker of its own for each number of a token that changes, which
says what that is in the film as the layer is seen (`_Themed.within`): where its drawings are held, as each began. That takes a
time which says when in the film it is shown: one that is late or goes at a steady speed. Of a round and a speed that changes it is
refused."""

from __future__ import annotations

from palladion import expr as X
from palladion.core import PLACING, Morph, Tracker
from palladion.core import nodes as N
from palladion.core.reach import interval_frames
from palladion.core.timing import FLICKS_PER_SECOND, Flicks
from palladion.expr.containers import expressions
from palladion.ir.diagnostics import DiagnosticError

from .moments import _Moments, _label, _own_times, _tree, _When

Op = X.Op
_PAINT = "fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width"  # what a morph takes from its ends


def go_on(compiler, trackers: dict) -> _Themed | None:
    """Makes what names a token follow it, whatever was played on it. `trackers`: of each token that an animation changes, by name, those of
    its numbers. Gives, for a scene with layers that keep time of their own, who says what those are there (`_Themed.within`)."""
    themed = _Themed(compiler, trackers)
    if not themed.changes:
        return None
    themed.write()
    return themed if any(n.keeps_time() for n in _tree(compiler.core.root)) else None


class _Themed(_Moments):
    MIXED = frozenset({"rotation"})  # all else a tween mixes number by number

    def __init__(self, compiler, trackers: dict):
        super().__init__(compiler)
        self.tokens = trackers.keys()
        self.frames, self.length = interval_frames(compiler.core, compiler.table_frames, compiler.known_frames)
        self.changes = [(*self._span(c), c) for ts in trackers.values() for t in ts for c in t.clips("value")]
        self.last = max((end for _, end, _ in self.changes), default=0)  # after it the theme stays
        self.now = _When(X.time())
        self.flicks = X.floor(self.now.time * FLICKS_PER_SECOND + .5)
        self.said: dict[int, tuple] = {}  # an expression, and the token it names
        self.named: dict[tuple, str | None] = {}  # (node, property) -> the token it names
        self.made: dict[tuple, tuple] = {}  # what many clips share (a rate's curve), written out once, by all it is made of
        self.alike: dict[int, bool] = {}  # an expression -> whether it reads tokens alone
        self.of = None  # the node, the property and the token being written
        self.held: dict[tuple, Tracker] = {}  # (a layer with time of its own, a token's tracker) -> the layer's own

    def write(self) -> None:
        core, new = self.compiler.core, []
        nodes = _tree(core.root)
        morphs = [n for n in nodes if type(n) is Morph and n.during is not None]
        for n in sorted(morphs, key=lambda n: self._span_of(n)):  # each asks its source, an earlier one
            for name in _PAINT:
                self.token(n, name)
        for n in nodes:
            if not hasattr(n, "swatch") and type(n) is not Morph:
                for name in dict.fromkeys(c.prop.name for c in n.clips() if c.kind != "warp"):
                    if self.token(n, name) and self._stale(n, name):
                        new.append((n, name, self._values(n, name)))
        drawn = self._results()
        after = [(n, name, self._values(n, name)) for n in morphs if id(n) in drawn and self._goes_stale(n, drawn[id(n)])
                 for name in _PAINT if self.token(n, name)]
        for n, name, values in new:
            n.replace_stated_properties({**n.stated_properties(), name: values})
        for n, name, _ in (*new, *after):
            for c in n.clips(name):
                n.drop_clip(c)
        rest: dict = {}  # an interval -> the one from its end to the film's
        for n, name, values in after:
            during, frames = n.during, self.length - self.frames[id(n.during)][1]
            if id(during) not in rest:
                rest[id(during)] = core.beat(Flicks(frames * core.frame), label="theme", site=during.site)
                core.constrain(during.end, rest[id(during)].start, lo=0, hi=0, label="theme", site=during.site)
            n.follow(name, lambda _, values=values: values, during=rest[id(during)], site=drawn[id(n)].site)

    # -- in a layer with time of its own ----------------------------------------------------------------
    def _line(self, node) -> tuple | None:
        """`(speed, begun)`, where the time that `node` goes by is `speed * t + begun` at the film's second `t`, or, where that is
        held, at the second at which the drawing began; None where it is no such line."""
        speed, begun = 1.0, 0.0
        for layer in _own_times(node):
            line = _line_of(layer.own_time)
            if line is None or line[0] == 0:
                return None
            speed, begun = speed * line[0], begun * line[0] + line[1]
        return speed, begun

    def _last(self, node) -> float:
        """The Flick of its own time after which the theme stays for `node`."""
        line = self._line(node)
        return float("inf") if line is None or line[0] < 0 else line[0] * self.last + line[1] * FLICKS_PER_SECOND

    def within(self, node, tracker):
        """The tracker that says for `node` what `tracker`, a token's, is in the film."""
        layers = _own_times(node)
        if not layers:
            return tracker
        key = id(layers[-1]), id(tracker)
        if key not in self.held:
            line = self._line(node)
            if line is None:
                name = tracker.swatch[0]
                self._refuse_in(node, layers, f"has the token {name!r}: nothing in a time that goes round or changes its speed says "
                                              "when in the film it is seen. A layer that is only late, `delay=.5`, or goes at one speed, "
                                              f"`speed=.8`, changes with the theme. Else give what is in it a value that stays, `theme[{name!r}]`")
            self.reader = tracker
            now = _When((X.time() - line[1]) / line[0])
            own = self.held[key] = Tracker(label=tracker.label, type_name="Theme")
            own.value = tuple(_Moments.property(self, tracker, "value", k, now) for k in range(2))
            layers[-1].add(own)
        return self.held[key]

    def check(self, node, read) -> None:
        """Refuses that `node`, in such a layer, reads a value outside it that a token says: it has that as it was at its own time."""
        layers = _own_times(node)
        if not layers or read.channel != "property" or layers[-1] in _own_times(read.node) or (name := self._named_by(read)) is None:
            return
        self._refuse_in(node, layers, f"follows {_label(read.node)} outside it, which the token {name!r} says: it would have that as it was at "
                                      f"the layer's own time. Let it name the token itself, `P.token({name!r})`")

    def _refuse_in(self, node, layers: list, why: str) -> None:
        start, _, c = min(self.changes, key=lambda x: x[0])
        layer = layers[-1] if layers[-1].type_name != "OwnTime" else layers[-1].parent
        raise DiagnosticError(
            "OWN_TIME_UNSUPPORTED",
            f"the scene goes over into another theme at {start / FLICKS_PER_SECOND:g} s, and {_label(node)}, in {_label(layer)}, which keeps "
            f"time of its own, {why}", *c.site[:2])

    # -- what names a token ---------------------------------------------------------------------------
    @staticmethod
    def _is_token(read) -> bool:
        """Whether a read is of a token, this scene's or another's, which stays a read (`theme.tokens.settle` says what of)."""
        return hasattr(read.node, "swatch")

    def _names(self, *values) -> str | None:
        """The first token that changes of those that expressions in `values` name, themselves or by a property they read."""
        for e in expressions(values, []):
            if not e.has_time:
                continue
            if id(e) not in self.said:
                self.said[id(e)] = e, next(filter(None, (self._named_by(x.owner) for x in X.leaves(e) if x.op == Op.Read)), None)
            if found := self.said[id(e)][1]:
                return found
        return None

    def _named_by(self, read) -> str | None:
        if self._is_token(read):
            return read.node.swatch[0] if read.node.swatch[0] in self.tokens else None
        return self.token(read.node, read.node.property_names()[read.property]) if read.channel == "property" else None

    def token(self, node, name: str) -> str | None:
        """A token that says what the property is, or was."""
        key = id(node), name
        if key not in self.named:
            self.named[key] = None  # of what reads itself
            found = self._names(node.base(name), *map(_told, node.clips(name)))
            if found is None and type(node) is Morph and name in _PAINT:
                found = self.token(node.source, name) or self.token(node.target, name)
            self.named[key] = found
        return self.named[key]

    def _stale(self, node, name: str) -> bool:
        """Whether a clip would hold, or go on from, what a token was before the theme changed."""
        stands, last = self._names(node.base(name)), self._last(node)
        for start, end, c in sorted(((*self._span(c), c) for c in node.clips(name)), key=lambda x: x[:2]):
            said = self._names(_told(c))
            if c.kind in ("step", "spring"):  # made anew at each frame, of what it reads there
                if said and end < last:
                    return True
            else:
                said = said or _begins(c) and stands
                if said and start < last:
                    return True
            if not c.release:
                stands = said
        return False

    # -- a property's history, the tokens as they are now -----------------------------------------------
    def _values(self, node, name: str) -> tuple:
        self.of = node, name, self.token(node, name)
        self.reader = node  # in a layer with time of its own all instants here are of that
        k = getattr(type(node), name).components
        for start, _, c in sorted(((*self._span(c), c) for c in node.clips(name)), key=lambda x: x[:2]):
            if _begins(c):  # in time, so that none of a long history waits for all before it
                for i in range(k):
                    self.property(node, name, i, _When(start / FLICKS_PER_SECOND, start, "capture"), c)
        return tuple(self.property(node, name, i, self.now) for i in range(k))

    def at(self, e, when, params=None, clip=None):
        if id(e) not in self.alike:
            self.alike[id(e)] = all(x.op != Op.Read or self._is_token(x.owner) for x in X.leaves(e))
        if not self.alike[id(e)]:
            return super().at(e, when, params, clip)
        by = lambda v: id(v) if isinstance(v, X.Expr) else v  # noqa: E731
        key = id(e), by(when.time), *((i, by(v)) for i, v in (params or {}).items())
        if key not in self.made:
            self.made[key] = super().at(e, when, params, clip), e, when, params  # kept, so that their ids stay theirs
        return self.made[key][0]

    def _leaf(self, x, when, params, clip):
        if x.op == Op.Read and self._is_token(x.owner):
            return x.owner.node.read("value", x.owner.component)
        if when is self.now and (x.op == Op.Time or x.op == Op.Read and not x.owner.captured):
            return x
        return super()._leaf(x, when, params, clip)

    def _moves(self, leaf) -> bool:
        return super()._moves(leaf) and not (leaf.op == Op.Read and self._is_token(leaf.owner))

    def _since(self, when, start: int, end: int) -> tuple:
        """As the engine has a clip's progress, to the bit."""
        if when is not self.now:
            return super()._since(when, start, end)
        since = self.flicks - float(start)
        return since / FLICKS_PER_SECOND, since / float(end - start)

    def _base(self, node, name, k, when):
        if type(node) is not Morph or name not in _PAINT:
            return super()._base(node, name, k, when)
        start, end = self._span_of(node)
        at = when if when.flicks is not None and when.flicks < end else _When(end / FLICKS_PER_SECOND, end)
        p = self.property(node, "morph_progress", 0, at)
        first = lambda: self.property(node.source, name, k, _When(start / FLICKS_PER_SECOND, start, "capture"))  # noqa: E731
        last = lambda: self.property(node.target, name, k, _When(end / FLICKS_PER_SECOND, end, "left"))  # noqa: E731
        if p.op == Op.Const and p.value in (0.0, 1.0):
            return last() if p.value else first()
        return (1.0 - p) * first() + p * last()

    def _frames_of(self, interval) -> tuple[int, int] | None:
        return self.frames.get(id(interval))

    def _span_of(self, morph) -> tuple[int, int]:
        start, end = self.frames[id(morph.during)]
        return start * self.compiler.core.frame, end * self.compiler.core.frame

    # -- what a Transform leaves ------------------------------------------------------------------------
    def _results(self) -> dict:
        """The Transform of each drawing that stays when its play has ended, by the drawing's id."""
        lens = self.compiler.__dict__.get("lens")
        return {} if lens is None else {id(d.node): d.transform for v in lens.versions() for d in v.drawings if not d.transform.remover}

    def _goes_stale(self, node, item) -> bool:
        """Whether the theme changes once `item` has begun, whose drawing `node` is, and the film goes on after it."""
        start, end = self._span_of(node)
        if self.compiler.only is None and end < self.last:
            self._check_outline(node, end, item)
        return start < self.last and self.frames[id(node.during)][1] < self.length

    def _check_outline(self, node, end: int, item) -> None:
        """Refuses a drawing whose outline a token says, which the build makes once."""
        of, up = node.target, node.target
        name = self._names(*(v for a, v in vars(of).items() if not a.startswith("_") and a not in ("parent", "children")))
        while up is not None and name is None:
            name = next(filter(None, (self.token(up, p) for p in PLACING)), None)
            up = up.parent
        if name is None or not any(self._shown(node, t) for start, stop, _ in self.changes if stop > end for t in (max(start, end), stop)):
            return
        what, (file, line) = item.__dict__.get("_read_at_line") or type(item).__name__, item.site[:2]
        raise DiagnosticError(
            "MANIM_FORM_UNSUPPORTED",
            f"{what}(...) leaves {_label(of)}'s outline as it was when it ended, which the theme's {name!r} says, and the scene goes over into "
            "another theme after it. Write `ReplacementTransform(a, b)`, or `scene.replace(a, b)` at a line: then b itself is on screen, and "
            "follows the theme", file, line)

    def _shown(self, node, t: int) -> bool:
        while node is not None:
            try:
                seen = self.property(node, "visible", 0, _When(t / FLICKS_PER_SECOND, t))
            except DiagnosticError:  # not known in closed form
                return True
            if seen.op == Op.Const and seen.value == 0:
                return False
            node = node.parent
        return True

    def _refuse(self, why: str):
        node, name, token = self.of or (None, None, None)
        file, line = self.changes[0][2].site[:2]
        what = "a shape" if node is None else f"the {name.replace('_', ' ')} of {_label(node)}, which the token {token!r} says,"
        raise DiagnosticError(
            "MANIM_FORM_UNSUPPORTED",
            f"the scene goes over into another theme, and {what} can't follow it there: {why}. Change the theme before that, or give it a "
            "colour or a number of its own where that begins", file, line)


def _line_of(e) -> tuple | None:
    """`(a, b)` of an expression, None the time itself, that is `a * time + b`."""
    if e is None or e.op == Op.Time:
        return 1.0, 0.0
    if e.op == Op.Const:
        return 0.0, float(e.value)
    if e.op not in (Op.Add, Op.Sub, Op.Mul, Op.Div, Op.Neg) or None in (of := [_line_of(x) for x in e.args]):
        return None
    (a, b), (c, d) = of if len(of) == 2 else ((0.0, 0.0), *of)
    if e.op == Op.Add:
        return a + c, b + d
    if e.op in (Op.Sub, Op.Neg):
        return a - c, b - d
    if e.op == Op.Mul:
        return None if a and c else (a * d + b * c, b * d)
    return None if c or not d else (a / d, b / d)


def _told(clip) -> tuple:
    return clip.start, clip.end, clip.rate, clip.expr, clip.spring


def _begins(clip) -> bool:
    """Whether what a clip gives depends on what was there before it."""
    if clip.kind == "tween":
        return isinstance(clip.start, N.FromCurrent)
    return clip.kind == "progress" and any(x.op == Op.Param and 1 <= x.index <= clip.prop.components for x in X.leaves(*clip.expr))
