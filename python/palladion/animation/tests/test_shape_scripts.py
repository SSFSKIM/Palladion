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
"""

import math
import random

import numpy as np
import pytest

import palladion as P
from palladion import rate as R
from palladion.animation.tests import golden

FPS, FRAMES = 10, 40
PROPS = {"fill_color": 3, "fill_opacity": 1, "stroke_color": 3, "stroke_opacity": 1, "stroke_width": 1}


# -- the model -----------------------------------------------------------------------------------
def smooth(t):
    s = lambda x: 1 / (1 + math.exp(-x))  # noqa: E731
    return min(max((s(10 * (t - .5)) - s(-5)) / (1 - 2 * s(-5)), 0.), 1.)


RATES = {"linear": lambda t: t, "smooth": smooth}


def contours(points):
    """The runs of cubic curves (n x 4 of complex points) that follow one another."""
    c = points.reshape(-1, 4)
    cuts = [0, *(i for i in range(1, len(c)) if abs(c[i, 0] - c[i - 1, 3]) > 1e-6), len(c)]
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
    while n > 1 and np.abs(c[n - 1] - c[n - 2, 3]).max() < 1e-6:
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


def middle(outlines):
    ends = np.concatenate([o.reshape(-1, 4)[:, [0, 3]].ravel() for o in outlines])
    return complex((ends.real.min() + ends.real.max()) / 2, (ends.imag.min() + ends.imag.max()) / 2)


class Span:
    def __init__(self, start, frames, rate):
        self.start, self.end, self.rate = start, start + frames, RATES[rate]

    def at(self, k, index=0, n=1, lag=0.):
        t = min(max((k - self.start) / (self.end - self.start), 0.), 1.)
        return self.rate(min(max(t * ((n - 1) * lag + 1) - index * lag, 0.), 1.))


def shares(r, arc):
    """How much of the source's point and of the target's a point on its way is, as complex numbers."""
    if not arc:
        return 1 - r, r
    c1 = (1 - np.exp(1j * arc * r)) * (1 + 1j / math.tan(arc / 2)) / 2
    return 1 - c1, c1


class Move:
    """A map z -> grow(k) (z - pivot) + pivot + go(k) of every leaf of `of`, from `span.start` on."""

    def __init__(self, of, span, go=lambda k: 0., grow=None, pivot=0.):
        self.of, self.span, self.go, self.grow, self.pivot = of, span, go, grow, pivot


class Leaf:
    """One outline that is on the screen: where it stands, and the pieces it draws (itself first)."""

    def __init__(self, points, paint):
        self.moves = []
        self.pieces = [Piece(self, points, {p: [(-1, None, v)] for p, v in paint.items()})]

    def chain(self, k, upto=None, of=None):
        """`(a, b)`: where z of its own coordinates stands at frame `k` is a z + b; by the moves before `upto`
        alone, and of these by those of all of `of`."""
        a, b = 1., 0.
        for m in self.moves:
            if m is upto:
                break
            if of is not None and not of <= m.of:
                continue
            grow, go = (1. if m.grow is None else m.grow(k)), m.go(k)
            pivot = m.pivot
            if m.grow is not None:
                (x, y), (x0, y0) = (self.chain(t, m, m.of) for t in (max(k, m.span.start), m.span.start))
                pivot = x * (pivot - y0) / x0 + y
            a, b = grow * a, grow * (b - pivot) + pivot + go
        return a, b

    def take(self, move):
        """`move` in the order the moves start, a part's before the whole's."""
        at = next((i for i, m in enumerate(self.moves) if (m.span.start, len(m.of)) > (move.span.start, len(move.of))),
                  len(self.moves))
        self.moves.insert(at, move)


class Piece:
    def __init__(self, leaf, points, paint):
        self.leaf, self.outlines, self.paint, self.until = leaf, [(-1, lambda k: points)], paint, None
        self.nothing = None  # the frame a change of shape leaves it as nothing

    def there(self, k):
        return (self.until is None or self.until[0] <= k < self.until[1]) and (self.nothing is None or k < self.nothing)

    def own(self, k):
        """Its outline in the leaf's coordinates."""
        return next(f for s, f in reversed(self.outlines) if s <= k)(k)

    def drawn(self, k):
        a, b = self.leaf.chain(k)
        return a * self.own(k) + b

    def look(self, prop, k, writes=None):
        """`paint[prop]` lists `(first frame, its progress, what it goes to)`, each from what is there when it begins."""
        its = [w for w in (self.paint[prop] if writes is None else writes) if w[0] <= k]
        start, progress, to = its[-1]
        if progress is None:
            return np.asarray(to, float)
        r = progress(k)
        return (1 - r) * self.look(prop, start, its[:-1]) + r * np.asarray(to, float)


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
                look = np.concatenate([np.atleast_1d(p.look(q, k)) for q in PROPS])
                if look[3] > 1e-12 or look[7] > 1e-12 and look[8] > 1e-12:
                    out.append((p.drawn(k), look))
        return out

    # -- what a script does
    def move(self, leaves, span, *, by=0., turn=0., size=1.):
        k = span.start
        pivot = middle([p.drawn(k) for leaf in leaves for p in leaf.pieces if p.there(k)])
        grow = None if turn == 0 and size == 1 else \
            lambda k: np.exp(1j * turn * span.at(k)) * (1 + (size - 1) * span.at(k))
        move = Move(frozenset(map(id, leaves)), span, lambda k: span.at(k) * by, grow, pivot)
        for leaf in leaves:
            leaf.take(move)

    def colour(self, leaves, span, paint):
        for p in (p for leaf in leaves for p in leaf.pieces if p.until is None or p.until[1] > span.start):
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
        sides = [p for leaf in leaves for p in leaf.pieces if p.there(s)], \
            [p for leaf in target for p in leaf.pieces]
        n = max(map(len, sides))
        pairs = []
        for side in sides:
            which = np.arange(n) * len(side) // n
            pairs.append([(side[i], j > 0 and which[j - 1] == i) for j, i in enumerate(which)])
        way = 0. if lag else middle([p.drawn(s) for p in sides[1]]) - middle([p.drawn(s) for p in sides[0]])
        looks = [[{q: np.asarray(p.look(q, s)) * (0. if copy and q.endswith("opacity") else 1.) for q in PROPS}
                  for p, copy in side] for side in pairs]
        outlines = [aligned(a.drawn(s), b.drawn(s)) for (a, _), (b, _) in zip(*pairs, strict=True)]
        if stays:
            self._stop(leaves, s)
        for j in range(n):
            (host, copy), other_copy = pairs[not stays][j], pairs[stays][j][1]
            a, b = host.leaf.chain(s)
            p, q = ((z - b) / a for z in (outlines[j][0] + (0. if stays else way), outlines[j][1] - (way if stays else 0.)))

            def progress(k, j=j):
                return span.at(k, j, n, lag)

            def between(k, p=p, q=q, progress=progress):
                c0, c1 = shares(progress(k), arc)
                return c0 * p + c1 * q

            begins = {x: [(-1, None, looks[0][j][x])] for x in PROPS}
            if copy:
                piece = Piece(host.leaf, None, begins)
                piece.until = s, math.inf if stays else span.end
                for prop in PROPS:  # a colour that is given at this very instant is given to it too
                    piece.paint[prop] += [w for w in host.paint[prop] if w[0] == s and stays]
                self.colours += [(piece, x, t) for c, x, t in self.colours if c is host and t.start == s and stays]
                host.leaf.pieces.append(piece)
                piece.outlines = [(s, between)]
            else:
                piece = host
                piece.outlines += [(s, between)] if stays else [(s, between), (span.end, piece.outlines[-1][1])]
                piece.paint = piece.paint if stays else begins
            piece.nothing = span.end if stays and other_copy else None
            for x in PROPS:
                if not any(c is piece and y == x and t.start <= s < t.end for c, y, t in self.colours):
                    self._write(piece, x, s, progress, looks[1][j][x])  # else the colour given then keeps it
        if way:
            hosts = leaves if stays else target
            move = Move(frozenset(map(id, hosts)), span, (lambda k: shares(span.at(k), arc)[1] * way) if stays else (
                lambda k: -shares(span.at(k), arc)[0] * way))
            move.way = True
            for leaf in hosts:
                leaf.take(move)

    @staticmethod
    def _stop(leaves, s):
        """The way of an earlier change of `leaves` ends where another begins."""
        for m in {id(m): m for leaf in leaves for m in leaf.moves if getattr(m, "way", False)}.values():
            m.go = lambda k, go=m.go: go(min(k, s))

    def replace(self, leaves, target, span, **kw):
        self.change(leaves, target, span, stays=False, **kw)
        next(o for o in self.on if o[2] is leaves)[1] = span.start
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

    def __init__(self, seed, *, overlaps=False):
        self.rng = rng = random.Random(seed)
        self.film, self.scene, self.plays, self.said = Film(), P.Scene(fps=FPS), [], []
        self.overlaps = overlaps
        self.objects = [self.new() for _ in range(rng.randint(1, 3))]  # [handle, leaves]: what is in its place now
        for _, leaves in self.objects:
            self.film.show(leaves)
        self.whole = P.VGroup(*(h for h, _ in self.objects)) if len(self.objects) > 1 else None
        self.scene.add(self.whole or self.objects[0][0])  # in it, what takes an object's place takes it in the group
        self.until = {}  # (what happens to it, object) -> the frame it is over
        for start in sorted(rng.choices(range(1, FRAMES - 12), k=rng.randint(2, 6))):
            self.act(start)
        self.scene.timeline = P.Parallel(P.Wait(FRAMES / FPS), *(
            P.Sequential(P.Wait(s / FPS), a) for s, a in self.plays))

    def new(self):
        rng = self.rng
        at, n = complex(rng.uniform(-4, 4), rng.uniform(-2, 2)), rng.choice((0, 0, 1, 2, 3))
        handles, leaves = [], []
        for _ in range(max(n, 1)):
            z, look = outline(rng, at + complex(rng.uniform(-1, 1), rng.uniform(-1, 1))), paint(rng)
            m = P.VMobject(**{**look, "fill_color": code(look["fill_color"]), "stroke_color": code(look["stroke_color"])})
            handles.append(m.set_points(np.stack([z.real, z.imag, 0 * z.real], axis=1)))
            leaves.append(Leaf(z, look))
        return [P.VGroup(*handles) if n else handles[0], leaves]

    def act(self, start):
        rng = self.rng
        i, frames, rate = rng.randrange(len(self.objects)), rng.randint(3, 12), rng.choice(("linear", "smooth"))
        what = rng.choice(("transform", "transform", "replace", "shift", "turn", "size", "colour"))
        span, kw = Span(start, frames, rate), {"run_time": frames / FPS, "rate_func": getattr(R, rate)}
        (handle, leaves), its = self.objects[i], [i]
        moves = what in ("shift", "turn", "size")
        if self.whole is not None and moves and rng.random() < .5:
            handle, leaves, its = self.whole, [x for _, ls in self.objects for x in ls], [*range(len(self.objects))]

        def busy(*kinds):
            return any(self.until.get((kind, j), 0) > start for kind in kinds for j in its)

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
        else:
            rgb = np.array(colour(rng)) / 255
            self.plays.append((start, handle.animate(**kw).set_color(code(rgb))))
            self.film.colour(leaves, span, {"fill_color": rgb, "stroke_color": rgb})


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
        d, i = min((np.abs(p - z).max() if len(p) == len(z) else math.inf, i) for i, (p, _) in enumerate(left))
        a = np.abs(left.pop(i)[1] - look)
        if look[3] <= 1e-12:
            a[:3] = 0.
        if look[7] <= 1e-12 or look[8] <= 1e-12:
            a[4:] = 0.
        worst = [max(worst[0], d), max(worst[1], a.max())]
    return tuple(worst)


def check(seed, pld_ir, tmp_path, **kw):
    """The script, and the worst of its frames: `(points, paint, frame)`."""
    script = Script(seed, **kw)
    ev = golden.Evaluated(pld_ir, script.scene, tmp_path)
    return script, max((*apart(drawn(ev, k), script.film.drawn(k)), -k) for k in range(FRAMES))


@pytest.mark.parametrize("seed", range(40))
def test_a_random_script_draws_what_it_says(seed, pld_ir, tmp_path) -> None:
    script, (points, look, k) = check(seed, pld_ir, tmp_path)
    assert points < 1e-9 and look < 1e-9, (-k, script.said)


@pytest.mark.parametrize("seed", range(36, 80))
def test_and_one_whose_moves_overlap(seed, pld_ir, tmp_path) -> None:
    script, (points, look, k) = check(seed, pld_ir, tmp_path, overlaps=True)
    assert points < 1e-9 and look < 1e-9, (-k, script.said)
