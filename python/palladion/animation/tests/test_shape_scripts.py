"""Random scripts with changes of shape against a model in numpy that knows nothing of the SDK.

A script takes a few objects, each an outline or a `VGroup` of them, and lets them change shape, move, turn, grow and
take colours, in intervals that overlap as they fall. `Film` says what each frame shows, from the script alone:

- an outline between two is Manim's `Transform`: contours paired in order, the shorter side's curves split evenly, each
  point on its way straight or along an arc;
- where a leaf stands is the maps of its moves one after another, in the order they start (of two that start together
  the part's first), the middle a move turns or grows about carried along by the earlier moves of the whole object;
- the way of a change of shape is such a move of the whole object, from the middle of the source to the target's, and
  what is left between the outlines is inside the leaf, so it turns with it;
- a colour that is given meanwhile keeps the paint from where it begins.

`Wide` scripts also fade an object and bring it back, edit it without time, act on one part alone (what a change of the
whole drew beside that part stays the whole's), play accents, which leave a paint as they found it and play on what a
change makes of it, let a paint start on a change's first frame, take the same few paints again and again, and have
outlines that reach far out, as a graph with a pole does. A way goes between middles taken within `REACH` of the scene's.
In `Leaning` and `WideLeaning` scripts things are stretched and leaned too, before, while and after they turn and change
shape: the outlines between two are those of the frame it begins on, and what the leaf does goes on them from there.
"""

import math
import random

import numpy as np
import pytest

import palladion as P
from palladion import rate as R
from palladion.animation.tests import golden
from palladion.ir.diagnostics import DiagnosticError

FPS, FRAMES = 10, 40
PROPS = {"fill_color": 3, "fill_opacity": 1, "stroke_color": 3, "stroke_opacity": 1, "stroke_width": 1}


# -- the model -----------------------------------------------------------------------------------
def smooth(t):
    s = lambda x: 1 / (1 + math.exp(-x))  # noqa: E731
    return min(max((s(10 * (t - .5)) - s(-5)) / (1 - 2 * s(-5)), 0.), 1.)


RATES = {"linear": lambda t: t, "smooth": smooth}
REACH = 1024.


def one(a, b):
    """Whether Manim takes points for one: by how far out they lie."""
    return all(np.all(np.abs(x - y) <= 1e-6 + 1e-5 * np.abs(y)) for x, y in ((np.real(a), np.real(b)), (np.imag(a), np.imag(b))))


def contours(points):
    """The runs of cubic curves (n x 4 of complex points) that follow one another."""
    c = points.reshape(-1, 4)
    cuts = [0, *(i for i in range(1, len(c)) if not one(c[i - 1, 3], c[i, 0])), len(c)]
    return [c[a:b] for a, b in zip(cuts, cuts[1:], strict=False)]


def split(curves, n):
    """`curves` cut into `n`, each into equal parts, the parts spread evenly over them (Manim's `insert_n_curves`)."""
    parts = np.bincount(np.arange(n) * len(curves) // n, minlength=len(curves))
    out = []
    for c, k in zip(curves, parts, strict=True):
        for j in range(k):
            a, b = j / k, (j + 1) / k

            def blossom(x, y, z, c=c):
                d = c
                for t in (x, y, z):
                    d = d[:-1] * (1 - t) + d[1:] * t
                return d[0]

            out.append([blossom(a, a, a), blossom(a, a, b), blossom(a, b, b), blossom(b, b, b)])
    return np.array(out)


def stripped(c):
    """A contour without the curves at its end that go nowhere."""
    n = len(c)
    while n > 1 and one(c[n - 1], c[n - 2, 3]):
        n -= 1
    return c[:n]


def aligned(p, q):
    """Two outlines as `Transform` pairs them, point by point: as they are where they have as many curves."""
    if len(p) == len(q):
        return p, q
    a, b = ([stripped(c) for c in contours(s)] for s in (p, q))
    out = [], []
    for i in range(max(len(a), len(b))):
        x, y = (s[i] if i < len(s) else np.full((1, 4), s[-1][-1, -1]) for s in (a, b))
        n = max(len(x), len(y))
        for side, c in zip(out, (x, y), strict=True):
            side.append(split(c, n) if len(c) < n else c)
    return tuple(np.concatenate(side).ravel() for side in out)


def middle(outlines, reach=math.inf):
    ends = np.concatenate([o.reshape(-1, 4)[:, [0, 3]].ravel() for o in outlines])
    return complex(*((np.clip(x.min(), -reach, reach) + np.clip(x.max(), -reach, reach)) / 2 for x in (ends.real, ends.imag)))


class Span:
    def __init__(self, start, frames, rate):
        self.start, self.end, self.rate = start, start + frames, RATES[rate]

    def at(self, k, index=0, n=1, lag=0.):
        if self.end == self.start:
            return float(k >= self.start)
        t = min(max((k - self.start) / (self.end - self.start), 0.), 1.)
        return self.rate(min(max(t * ((n - 1) * lag + 1) - index * lag, 0.), 1.))


def shares(r, arc):
    """How much of the source's point and of the target's a point on its way is, as complex numbers."""
    if not arc:
        return 1 - r, r
    c1 = (1 - np.exp(1j * arc * r)) * (1 + 1j / math.tan(arc / 2)) / 2
    return 1 - c1, c1


class Map:
    """z -> a z + c conj(z) + b: where a point of the plane goes that is turned, sized, stretched, leaned and moved."""

    def __init__(self, a=1., c=0., b=0.):
        self.a, self.c, self.b = a, c, b

    def __call__(self, z):
        return self.a * z + self.c * np.conj(z) + self.b

    def after(self, m):
        return Map(self.a * m.a + self.c * np.conj(m.c), self.a * m.c + self.c * np.conj(m.a), self(m.b))

    def back(self, w):
        w = w - self.b
        return (np.conj(self.a) * w - self.c * np.conj(w)) / (abs(self.a) ** 2 - abs(self.c) ** 2)

    @staticmethod
    def matrix(xx, xy, yx, yy):
        return Map((xx + yy + 1j * (yx - xy)) / 2, (xx - yy + 1j * (yx + xy)) / 2)


class Move:
    """What `grow(k)`, a `Map`, does about `pivot`, and then `go(k)`, to every leaf of `of` from `span.start` on. The
    pivot goes along with what else moves the object, but one `held` to a place in the scene."""

    def __init__(self, of, span, go=lambda k: 0., grow=None, pivot=0., held=False):
        self.of, self.span, self.go, self.grow, self.pivot, self.held = of, span, go, grow, pivot, held


class Leaf:
    """One outline that is on the screen: where it stands, and the pieces it draws (itself first)."""

    def __init__(self, points, paint):
        self.moves = []
        self.fades = []  # (its span, whether it comes)
        self.pieces = [Piece(self, points, {p: [(-1, None, v)] for p, v in paint.items()})]

    def shown(self, k):
        """How much of it a fade leaves."""
        span, comes = next((f for f in reversed(self.fades) if f[0].start <= k), (None, True))
        return 1. if span is None else span.at(k) if comes else 1 - span.at(k) if k < span.end else 1.

    def chain(self, k, upto=None, of=None, without=lambda m: False):
        """The `Map` of its own coordinates to where they stand at frame `k`; by the moves before `upto` alone, and
        of these by those of all of `of`."""
        out = Map()
        for m in self.moves:
            if m is upto:
                break
            if of is not None and not of <= m.of or without(m):
                continue
            grow, pivot = Map() if m.grow is None else m.grow(k), m.pivot
            if m.grow is not None and not m.held:
                now, then = (self.chain(t, m, m.of) for t in (max(k, m.span.start), m.span.start))
                pivot = now(then.back(pivot))
            out = Map(grow.a, grow.c, pivot - grow(pivot) + m.go(k)).after(out)
        return out

    def take(self, move):
        """`move` in the order the moves start, a part's before the whole's."""
        at = next((i for i, m in enumerate(self.moves) if (m.span.start, len(m.of)) > (move.span.start, len(move.of))),
                  len(self.moves))
        self.moves.insert(at, move)


class Piece:
    def __init__(self, leaf, points, paint):
        self.leaf, self.outlines, self.paint, self.until = leaf, [(-1, lambda k: points)], paint, None
        self.nothing = None  # the frame a change of shape leaves it as nothing
        self.born, self.whose = -1, None  # of one that a change drew beside its leaf: when, and the leaves of that object
        self.accents = []  # (its span, what goes there and back, to what)
        self.ahead = []  # (first frame, last, how far): of one that goes to another shape in its own time, what its leaf's way is not

    def belongs(self, leaves):
        return self.whose is None or self.whose <= {id(x) for x in leaves}

    def stays_behind(self, move):
        """Whether `move` is one of its leaf alone, which begins after a change of the whole drew it."""
        return self.whose is not None and move.span.start >= self.born and not self.whose <= move.of

    def there(self, k):
        return (self.until is None or self.until[0] <= k < self.until[1]) and (self.nothing is None or k < self.nothing)

    def own(self, k):
        """Its outline in the leaf's coordinates."""
        return next(f for s, f in reversed(self.outlines) if s <= k)(k)

    def drawn(self, k):
        return self.place(k)(self.own(k)) + next((far(k) for a, b, far in reversed(self.ahead) if a <= k < b), 0.)

    def place(self, k):
        return self.leaf.chain(k, without=self.stays_behind)

    def look(self, prop, k, writes=None):
        """`paint[prop]` lists `(first frame, its progress, what it goes to)`, each from what is there when it begins."""
        its = [w for w in (self.paint[prop] if writes is None else writes) if w[0] <= k]
        start, progress, to = its[-1]
        if progress is None:
            return np.asarray(to, float)
        r = progress(k)
        return (1 - r) * self.look(prop, start, its[:-1]) + r * np.asarray(to, float)

    def seen(self, prop, k, fades=True):
        """`look`, with the accents and fades that play on it."""
        out = self.look(prop, k)
        for span, p, to in self.accents:
            if p == prop and span.start <= k < span.end:
                r = smooth(1 - abs(2 * (k - span.start) / (span.end - span.start) - 1))
                out = (1 - r) * out + r * np.asarray(to, float)
        return out * self.leaf.shown(k) if fades and prop.endswith("opacity") else out


class Film:
    """What a script shows: `on` lists `(first frame, last frame or None, leaves)`."""

    def __init__(self):
        self.on = []
        self.colours = []  # (piece, prop, span) of what a colour that is given has

    def show(self, leaves, first=0):
        self.on.append([first, None, leaves])

    def drawn(self, k):
        out = []
        for first, last, leaves in self.on:
            if k < first or last is not None and k >= last:
                continue
            for p in (p for leaf in leaves for p in leaf.pieces if p.there(k)):
                look = np.concatenate([np.atleast_1d(p.seen(q, k)) for q in PROPS])
                if look[3] > 1e-12 or look[7] > 1e-12 and look[8] > 1e-12:
                    out.append((p.drawn(k), look))
        return out

    # -- what a script does
    def move(self, leaves, span, *, by=0., turn=0., size=1., to=None, about=None):
        """`to`: a matrix `(xx, xy, yx, yy)` that every point goes straight to its image by."""
        k = span.start
        pivot = middle([p.drawn(k) for p in self.its(leaves, k)]) if about is None else about
        grow = None if turn == 0 and size == 1 else \
            lambda k: Map(np.exp(1j * turn * span.at(k)) * (1 + (size - 1) * span.at(k)))
        if to is not None:
            grow = lambda k: Map.matrix(*(i + span.at(k) * (x - i) for x, i in zip(to, (1, 0, 0, 1), strict=True)))  # noqa: E731
        move = Move(frozenset(map(id, leaves)), span, lambda k: span.at(k) * by, grow, pivot, about is not None)
        for leaf in leaves:
            leaf.take(move)

    @staticmethod
    def its(leaves, k):
        """What the object of `leaves` draws at frame `k`."""
        return [p for leaf in leaves for p in leaf.pieces if p.there(k) and p.belongs(leaves)]

    @staticmethod
    def painted(leaves, k):
        return [p for leaf in leaves for p in leaf.pieces if (p.until is None or p.until[1] > k) and p.belongs(leaves)]

    def accent(self, leaves, span, paint):
        for p in self.painted(leaves, span.start):
            p.accents += [(span, prop, value) for prop, value in paint.items()]

    def fade(self, leaves, span, comes):
        for leaf in leaves:
            leaf.fades.append((span, comes))
        if comes:
            self.show(leaves, span.start)
        else:
            next(o for o in reversed(self.on) if o[2] is leaves)[1] = span.end

    def colour(self, leaves, span, paint):
        for p in self.painted(leaves, span.start):
            for prop, value in paint.items():
                self.colours.append((p, prop, span))
                self._write(p, prop, span.start, span.at, value)

    @staticmethod
    def _write(piece, prop, start, progress, to):
        its = piece.paint[prop]
        its[:] = [w for w in its if w[0] != start] + [(start, progress, to)]

    def change(self, leaves, target, span, *, stays, arc=0., lag=0.):
        """`leaves` into `target` (a list of leaves, which stand still)."""
        s = span.start
        sides = self.its(leaves, s), \
            [p for leaf in target for p in leaf.pieces]
        n = max(map(len, sides))
        pairs = []
        for side in sides:
            which = np.arange(n) * len(side) // n
            pairs.append([(side[i], j > 0 and which[j - 1] == i) for j, i in enumerate(which)])
        way = middle([p.drawn(s) for p in sides[1]], REACH) - middle([p.drawn(s) for p in sides[0]], REACH)
        looks = [[{q: np.asarray(p.seen(q, s, False) if copy and stays else p.look(q, s)) * (0. if copy and q.endswith("opacity") else 1.) for q in PROPS}
                  for p, copy in side] for side in pairs]
        outlines = [aligned(a.drawn(s), b.drawn(s)) for (a, _), (b, _) in zip(*pairs, strict=True)]
        if stays:
            self._stop(leaves, s)
        of_leaf = {}  # which pair's way a leaf goes, where each has a time of its own: that of what it draws itself
        for j in range(n):
            (host, copy), other_copy = pairs[not stays][j], pairs[stays][j][1]
            place = host.place(s)
            p, q = outlines[j][0] + (0. if stays else way), outlines[j][1] - (way if stays else 0.)

            def progress(k, j=j):
                return span.at(k, j, n, lag)

            def between(k, p=p, q=q, progress=progress, place=place):
                c0, c1 = shares(progress(k), arc)
                return place.back(c0 * p + c1 * q)

            begins = {x: [(-1, None, looks[0][j][x])] for x in PROPS}
            if copy:
                piece = Piece(host.leaf, None, begins)
                piece.until = s, math.inf if stays else span.end
                piece.born, piece.whose = s, frozenset(map(id, leaves if stays else target))
                piece.accents = [t for t in host.accents if t[0].start == s and stays]
                for prop in PROPS:  # a colour that is given at this very instant is given to it too
                    piece.paint[prop] += [w for w in host.paint[prop] if w[0] == s and stays]
                self.colours += [(piece, x, t) for c, x, t in self.colours if c is host and t.start == s and stays]
                its = host.leaf.pieces  # directly after what the pair before it draws
                its.insert(next(i for i, x in enumerate(its) if x is last) + 1, piece)
                piece.outlines = [(s, between)]
            else:
                piece = host
                piece.outlines += [(s, between)] if stays else [(s, between), (span.end, piece.outlines[-1][1])]
                piece.paint = piece.paint if stays else begins
            last, first = piece, of_leaf.setdefault(id(piece.leaf), j)
            piece.ahead = [(a, min(b, s), far) for a, b, far in piece.ahead]
            if lag and way and j != first:
                piece.ahead.append((s, math.inf, lambda k, j=j, first=first: (
                    shares(span.at(k, j, n, lag), arc)[1] - shares(span.at(k, first, n, lag), arc)[1]) * way))
            piece.nothing = span.end if stays and other_copy else None
            for x in PROPS:
                if not any(c is piece and y == x and t.start <= s < t.end for c, y, t in self.colours):
                    self._write(piece, x, s, progress, looks[1][j][x])  # else the colour given then keeps it
        if way:
            hosts = leaves if stays else target
            for leaf in hosts:
                def at(k, j=of_leaf.get(id(leaf), 0)):
                    return span.at(k, j, n, lag)

                move = Move(frozenset(map(id, hosts)), span, (lambda k, at=at: shares(at(k), arc)[1] * way) if stays else (
                    lambda k, at=at: -shares(at(k), arc)[0] * way))
                move.way = True
                leaf.take(move)

    @staticmethod
    def _stop(leaves, s):
        """The way of an earlier change of `leaves` ends where another begins."""
        for m in {id(m): m for leaf in leaves for m in leaf.moves if getattr(m, "way", False)}.values():
            m.go = lambda k, go=m.go: go(min(k, s))

    def replace(self, leaves, target, span, **kw):
        self.change(leaves, target, span, stays=False, **kw)
        next(o for o in reversed(self.on) if o[2] is leaves)[1] = span.start
        self.show(target, span.start)


# -- scripts -------------------------------------------------------------------------------------
def outline(rng, near):
    out = []
    for _ in range(rng.choice((1, 1, 2, 3))):
        n, c = rng.randint(3, 6), near + complex(rng.uniform(-.6, .6), rng.uniform(-.6, .6))
        ends = [c + rng.uniform(.3, 1.) * np.exp(2j * math.pi * (i + rng.uniform(-.2, .2)) / n) for i in range(n)]
        for a, b in zip(ends, ends[1:] + ends[:1] if rng.random() < .8 else ends[1:], strict=False):
            bent = [complex(rng.uniform(-.3, .3), rng.uniform(-.3, .3)) if rng.random() < .5 else 0. for _ in "ab"]
            out += [a, a + (b - a) / 3 + bent[0], a + 2 * (b - a) / 3 + bent[1], b]
    return np.array(out)


def colour(rng):
    return tuple(rng.randint(0, 255) for _ in "rgb")


def code(rgb):
    return "#%02x%02x%02x" % tuple(round(255 * x) for x in rgb)


def paint(rng):
    return {"fill_color": np.array(colour(rng)) / 255, "fill_opacity": rng.choice((0., .5, 1.)),
            "stroke_color": np.array(colour(rng)) / 255, "stroke_opacity": rng.choice((.6, 1.)),
            "stroke_width": rng.choice((2., 4., 7.))}


class Script:
    """One random script, said to the SDK and to the model at once."""

    OBJECTS, PLAYS, PARTS = 3, (2, 6), (0, 0, 1, 2, 3)
    MOVES = "shift", "turn", "size"

    def __init__(self, seed, *, overlaps=False):
        self.rng = rng = random.Random(seed)
        self.film, self.scene, self.plays, self.said = Film(), P.Scene(fps=FPS), [], []
        self.overlaps = overlaps
        self.objects = [self.new() for _ in range(rng.randint(1, self.OBJECTS))]  # [handle, leaves]: what is in its place now
        for _, leaves in self.objects:
            self.film.show(leaves)
        self.whole = P.VGroup(*(h for h, _ in self.objects)) if len(self.objects) > 1 else None
        self.scene.add(self.whole or self.objects[0][0])  # in it, what takes an object's place takes it in the group
        self.until = {}  # (what happens to it, object) -> the frame it is over
        for start in sorted(rng.choices(range(1, FRAMES - 12), k=rng.randint(*self.PLAYS))):
            self.act(start)
        self.scene.timeline = P.Parallel(P.Wait(FRAMES / FPS), *(
            P.Sequential(P.Wait(s / FPS), a) for s, a in self.plays))

    def new(self):
        rng = self.rng
        at, n = complex(rng.uniform(-4, 4), rng.uniform(-2, 2)), rng.choice(self.PARTS)
        handles, leaves = [], []
        for _ in range(max(n, 1)):
            z, look = outline(rng, at + complex(rng.uniform(-1, 1), rng.uniform(-1, 1))), paint(rng)
            m = P.VMobject(**{**look, "fill_color": code(look["fill_color"]), "stroke_color": code(look["stroke_color"])})
            handles.append(m.set_points(np.stack([z.real, z.imag, 0 * z.real], axis=1)))
            leaves.append(Leaf(z, look))
        return [P.VGroup(*handles) if n else handles[0], leaves]

    def free(self, what, its, start):
        return True

    def act(self, start):
        rng = self.rng
        i, frames, rate = rng.randrange(len(self.objects)), rng.randint(3, 12), rng.choice(("linear", "smooth"))
        what = rng.choice(("transform", "transform", "replace", *self.MOVES, "colour"))
        span, kw = Span(start, frames, rate), {"run_time": frames / FPS, "rate_func": getattr(R, rate)}
        (handle, leaves), its = self.objects[i], [i]
        moves = what in self.MOVES
        if self.whole is not None and moves and rng.random() < .5:
            handle, leaves, its = self.whole, [x for _, ls in self.objects for x in ls], [*range(len(self.objects))]

        def busy(*kinds):
            return any(self.until.get((kind, j), 0) > start for kind in kinds for j in its)

        if not self.free(what, its, start):
            return
        if not self.overlaps and what != "colour" and busy("move") or what == "colour" and busy("colour") or \
                what == "replace" and busy("move", "colour", "transform") or not moves and (
                    busy("replace") or ("starts", i, start) in self.until):
            return  # refused by name, or (moves) composed by `timeline.moves`
        for j in its:
            for kind in {"move" if moves else what, *(() if what == "colour" else ("move",))}:
                self.until[kind, j] = max(span.end, self.until.get((kind, j), 0))
        self.said.append((what, its, start, span.end, rate))
        if what in ("transform", "replace"):
            self.until["starts", i, start] = 0
            to, others = self.new()
            kinds = {"path_arc": rng.choice((0., 0., 1.2, -math.pi / 2)), "lag_ratio": rng.choice((0., 0., 0., .4))}
            model = {"arc": kinds["path_arc"], "lag": kinds["lag_ratio"]}
            self.said[-1] += tuple(kinds.values()), len(leaves), len(others)
            if what == "transform":
                self.plays.append((start, P.Transform(handle, to, **kinds, **kw)))
                self.film.change(leaves, others, span, stays=True, **model)
            else:
                self.plays.append((start, P.ReplacementTransform(handle, to, **kinds, **kw)))
                self.film.replace(leaves, others, span, **model)
                self.objects[i] = [to, others]
        elif what == "shift":
            v = complex(rng.uniform(-2, 2), rng.uniform(-2, 2))
            self.plays.append((start, handle.animate(**kw).shift((v.real, v.imag, 0.))))
            self.film.move(leaves, span, by=v)
        elif what == "turn":
            a = rng.uniform(-3, 3)
            self.plays.append((start, P.Rotate(handle, a, **kw)))
            self.film.move(leaves, span, turn=a)
        elif what == "size":
            f = rng.uniform(.4, 2.)
            self.plays.append((start, handle.animate(**kw).scale(f)))
            self.film.move(leaves, span, size=f)
        elif what == "stretch":
            f, axis = rng.choice((.4, .7, 1.4, 2.)), rng.randrange(2)
            self.plays.append((start, handle.animate(**kw).stretch(f, axis)))
            self.film.move(leaves, span, to=(1., 0., 0., f) if axis else (f, 0., 0., 1.))
        elif what == "lean":
            m, at = (1., rng.uniform(-.8, .8), rng.uniform(-.4, .4), 1.), complex(rng.uniform(-2, 2), rng.uniform(-2, 2))
            self.plays.append((start, handle.animate(**kw).apply_matrix([m[:2], m[2:]], about_point=(at.real, at.imag, 0.))))
            self.film.move(leaves, span, to=m, about=at)
        else:
            rgb = np.array(colour(rng)) / 255
            self.plays.append((start, handle.animate(**kw).set_color(code(rgb))))
            self.film.colour(leaves, span, {"fill_color": rgb, "stroke_color": rgb})


class Leaning(Script):
    MOVES = "shift", "turn", "turn", "stretch", "lean"


FEW = [(255, 80, 80), (70, 90, 255), (40, 200, 90)]


class Wide(Script):
    """Scripts of the other kinds of plays too, on few frames, so that plays start together and paints come again."""

    OBJECTS, PLAYS, PARTS = 2, (8, 14), (0, 1, 2, 2, 3, 3)
    GROWS = "size", "turn"

    def __init__(self, seed):
        self.often = random.Random(seed).sample(range(1, FRAMES - 12), 4)
        self.off = {}  # object -> the frame it goes off, until something puts it on again
        self.nested = set()  # the objects a part of which is a family of its own now: `change` pairs a flat one
        super().__init__(seed)

    def new(self):
        h, leaves = super().new()
        rng = self.rng
        for m, leaf in zip(h.submobjects or [h], leaves, strict=True):
            (piece,) = leaf.pieces
            if rng.random() < .6:
                rgb = np.array(rng.choice(FEW)) / 255
                m.set_color(code(rgb))
                for prop in ("fill_color", "stroke_color"):
                    piece.paint[prop] = [(-1, None, rgb)]
            if rng.random() < .1:  # a spike, whose two handles and end lie far out
                far, i = piece.own(0).copy(), 4 * rng.randrange(len(piece.own(0)) // 4)
                far[i + 1:i + 4] += complex(0, rng.choice((-1, 1)) * 10 ** rng.uniform(3, 5))
                if i + 4 < len(far):
                    far[i + 4] = far[i + 3]
                piece.outlines = [(-1, lambda k, far=far: far)]
                m.set_points(np.stack([far.real, far.imag, 0 * far.real], axis=1))
        return [h, leaves]

    def busy(self, i, start, *kinds):
        return any(self.until.get((kind, i), 0) > start for kind in kinds)

    def free(self, what, its, start):
        if what in ("transform", "replace") and not self.nested.isdisjoint(its):
            return False
        return not any(i in self.off and (self.off[i] <= start or what == "replace") for i in its) and not any(
            self.busy(i, start, "accent", "fade") if what == "replace" else what == "colour" and self.busy(i, start, "accent")
            or what == "transform" and ("jump", i, start) in self.until for i in its)

    def act(self, start):
        rng = self.rng
        start = max([rng.choice(self.often) if rng.random() < .6 else start, *(s for s, _ in self.plays)])
        what = rng.choice(("old",) * 7 + ("fade", "jump", "part", "part", "part", "part", "accent", "accent", "colour", "colour"))
        i, frames = rng.randrange(len(self.objects)), rng.randint(3, 8)
        if self.off.get(i, math.inf) <= start:
            what = "fade"
        if what == "old":
            return super().act(start)
        (handle, leaves), j = self.objects[i], None
        if self.busy(i, start, "replace"):
            return None
        rgb = np.array(rng.choice(FEW)) / 255
        paints = {"fill_color": rgb, "stroke_color": rgb}
        if what == "fade":
            comes = self.off.get(i, math.inf) <= start
            if not comes and (i in self.off or self.busy(i, start, "fade")):
                return None
            span = Span(start, frames, "linear")
            self.film.fade(leaves, span, comes)
            self.until["fade", i], self.off[i] = span.end, span.end
            if comes:
                del self.off[i]
            return self.say(span, i, "in" if comes else "out", (P.FadeIn if comes else P.FadeOut)(
                handle, run_time=frames / FPS, rate_func=R.linear))
        if i in self.off:
            return None
        if what == "accent":
            if self.busy(i, start, "colour", "accent"):
                return None
            span = Span(start, frames, "linear")
            self.until["accent", i] = span.end
            self.film.accent(leaves, span, paints)
            return self.say(span, i, what, handle.animate(run_time=frames / FPS, rate_func=R.there_and_back).set_color(code(rgb)))
        if what == "part":
            if len(leaves) < 2:
                return None
            j = rng.randrange(len(leaves))
            handle, leaves = handle[j], [leaves[j]]
            if leaves[0].pieces[0].nothing is not None:
                return None
        does = rng.choice(("shift", *self.GROWS, "colour", "change", "change") if what == "part" else
                          ("colour",) if what == "colour" else ("shift", *self.GROWS, "to"))
        if self.busy(i, start, "colour", "accent") if does == "colour" else self.busy(i, start, "move"):
            return None
        if does == "change" and (("starts", i, start) in self.until or self.busy(i, start, "colour", "accent")) or \
                what == "jump" and ("starts", i, start) in self.until:
            return None
        span = Span(start, 0 if what == "jump" else frames, "linear")
        kw = {"run_time": 0. if what == "jump" else frames / FPS, "rate_func": R.linear}
        self.until["colour" if does == "colour" else "move", i] = max(span.end, start + 1)
        if what == "jump":
            self.until["jump", i, start] = 0
        v = complex(rng.uniform(-2, 2), rng.uniform(-2, 2))
        if does == "colour":
            self.film.colour(leaves, span, paints)
            play = handle.animate(**kw).set_color(code(rgb))
        elif does == "change":
            to, others = self.new()
            if len(others) > 1 or to.submobjects:
                self.nested.add(i)
            self.until["starts", i, start], self.until["transform", i] = 0, span.end
            self.film.change(leaves, others, span, stays=True)
            play = P.Transform(handle, to, **kw)
        elif does == "shift":
            self.film.move(leaves, span, by=v)
            play = handle.animate(**kw).shift((v.real, v.imag, 0.))
        elif does == "to":
            self.film.move(leaves, span, by=v - middle([p.drawn(start) for p in self.film.its(leaves, start)]))
            play = handle.animate(**kw).move_to((v.real, v.imag, 0.))
        elif does == "turn":
            self.film.move(leaves, span, turn=v.real)
            play = P.Rotate(handle, v.real, **kw)
        elif does == "stretch":
            f, axis = 1.2 + .4 * v.real, int(v.imag > 0)
            self.film.move(leaves, span, to=(1., 0., 0., f) if axis else (f, 0., 0., 1.))
            play = handle.animate(**kw).stretch(f, axis)
        else:
            self.film.move(leaves, span, size=1.2 + .4 * v.real)
            play = handle.animate(**kw).scale(1.2 + .4 * v.real)
        return self.say(span, i, (what, does, j), play)

    def say(self, span, i, what, play):
        self.said.append((what, i, span.start, span.end))
        self.plays.append((span.start, play))


class WideLeaning(Wide):
    MOVES = Leaning.MOVES
    GROWS = "size", "turn", "turn", "stretch", "stretch"


# -- the engine's side ---------------------------------------------------------------------------
def drawn(ev, k):
    """What a frame draws: `(points as complex numbers, its paint)` of each outline whose ink is seen."""
    out, up = [], {-1: True}
    for i, n in enumerate(ev.nodes):
        f = ev.frames[k][str(n["id"])]
        up[i] = f["visible"] and up[n["parent"]]
        g = f.get("geometry")
        if not up[i] or not g or g["kind"] not in ("Path", "PathResource") or g["kind"] == "Path" and not g["verbs"]:
            continue
        look = ev.style_of(f)
        if look[3] > 1e-12 or look[7] > 1e-12 and look[8] > 1e-12:
            p = ev.points_of(f)
            assert np.abs(p[:, 2]).max(initial=0.) < 1e-12
            if len(p):
                out.append((p[:, 0] + 1j * p[:, 1], look))
    return out


def apart(got, want):
    """How far what is drawn is from what should be: `(points, paint)`, each drawing with the one nearest to it."""
    if len(got) != len(want):
        return math.inf, math.inf
    left, worst = list(got), [0., 0.]
    for z, look in want:
        far = max(1., np.abs(z).max() / 100)
        d, i = min((np.abs(p - z).max() / far if len(p) == len(z) else math.inf, i) for i, (p, _) in enumerate(left))
        a = np.abs(left.pop(i)[1] - look)
        if look[3] <= 1e-12:
            a[:3] = 0.
        if look[7] <= 1e-12 or look[8] <= 1e-12:
            a[4:] = 0.
        worst = [max(worst[0], d), max(worst[1], a.max())]
    return tuple(worst)


def check(seed, pld_ir, tmp_path, kind=Script, **kw):
    """The script, and the worst of its frames: `(points, paint, frame)`; none where a turn or a size, or another change of its
    shape, begins while its parts go to another shape one after the other, which is refused by name."""
    script = kind(seed, **kw)
    try:
        ev = golden.Evaluated(pld_ir, script.scene, tmp_path)
    except DiagnosticError as e:
        if "Leave out lag_ratio" in str(e) and any(what in ("transform", "replace") and more[1] for what, _, _, _, _, *more in script.said):
            return script, (0., 0., 0)
        raise
    return script, max((*apart(drawn(ev, k), script.film.drawn(k)), -k) for k in range(FRAMES))


@pytest.mark.parametrize("seed", range(40))
def test_a_random_script_draws_what_it_says(seed, pld_ir, tmp_path) -> None:
    script, (points, look, k) = check(seed, pld_ir, tmp_path)
    assert points < 1e-9 and look < 1e-9, (-k, script.said)


@pytest.mark.parametrize("seed", range(36, 80))
def test_and_one_whose_moves_overlap(seed, pld_ir, tmp_path) -> None:
    script, (points, look, k) = check(seed, pld_ir, tmp_path, overlaps=True)
    assert points < 1e-9 and look < 1e-9, (-k, script.said)


@pytest.mark.parametrize("seed", range(60))
def test_and_one_of_every_kind_of_play(seed, pld_ir, tmp_path) -> None:
    script, (points, look, k) = check(seed, pld_ir, tmp_path, Wide)
    assert points < 1e-9 and look < 1e-9, (-k, script.said)


@pytest.mark.parametrize("seed", range(40))
def test_and_one_that_stretches_and_leans_what_turns_and_changes_shape(seed, pld_ir, tmp_path) -> None:
    script, (points, look, k) = check(seed, pld_ir, tmp_path, Leaning if seed % 2 else WideLeaning, **({"overlaps": True} if seed % 4 == 1 else {}))
    assert points < 1e-9 and look < 1e-9, (-k, script.said)


@pytest.mark.parametrize("nothing", [P.VGroup, P.VMobject])
@pytest.mark.parametrize("start", [P.Square, lambda: P.VGroup(P.Square(), P.Dot())])
def test_what_has_become_nothing_becomes_something_again(start, nothing, pld_ir, tmp_path) -> None:
    for play in (P.Transform, P.ReplacementTransform):
        s, x, y = P.Scene(fps=FPS), start(), P.Circle(key="circle").shift(P.RIGHT)
        s.add(x)
        s.play(P.Transform(x, nothing()))
        s.play(play(x, y))
        if play is P.ReplacementTransform:
            assert np.allclose(y.get_center(), P.RIGHT)
        s.play(P.FadeOut(x if play is P.Transform else y))
        golden.Evaluated(pld_ir, s, tmp_path)
