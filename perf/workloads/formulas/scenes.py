"""Curves by formulas that read or add up a lot, as an author writes them: what the evaluation of a curve costs the processor.

    python3 perf/workloads/formulas/scenes.py KIND[:COUNT] [the runner's flags]      e.g.  waves:11 --out DIR
    pld-scene describe DIR/scene.pldn --frames 0:24 --laps 2                         milliseconds a frame, without a GPU

`waves` is the shot that asked for this: a solved field, the sum over 42 frequencies of a complex table times a rotation of the
time, under a camera that moves. Its tables are made here, as smooth as the solver's.
"""
import math
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path[:0] = [p for p in (str(ROOT / "python"), str(ROOT)) if p not in sys.path]

import numpy as np  # noqa: E402

import palladion as P  # noqa: E402
from palladion import expr as X  # noqa: E402

SECONDS, FPS, TERMS = 4, 24, 42
T = X.time()
INKS = ("#f2a65a", "#58c4dd", "#e56b6f", "#83c167", "#b38df7", "#ffd166")
XS = np.linspace(-9, 16, 401)
NU = np.linspace(.62, 1.42, TERMS)


def ease(t, a, b):
    u = X.clip((t - a) / (b - a), 0, 1)
    return u * u * u * (u * (6 * u - 15) + 10)


def field(seed: int, terms: int = TERMS):
    """An answer of a medium: for each frequency a complex table over XS, wavy at that frequency's own length."""
    r = np.random.default_rng(seed)
    size = r.normal(size=(terms, 2)) @ (1, 1j) * np.exp(-((NU[:terms] - 1) / .2) ** 2) / 6
    grown = 1 / (1 + np.exp(-2.2 * (XS + 4 + r.uniform(-1, 1))))
    g = size[:, None] * grown * np.exp(2j * np.pi * NU[:terms, None] * XS * (1 + .01 * r.normal(size=(terms, 1))))
    return X.SampledTable(XS[0], XS[-1], np.concatenate([g.real, g.imag]).T)


def answer(table, x, tau, terms: int = TERMS):
    s = 0.
    for k in range(terms):
        a = -2 * np.pi * float(NU[k]) * tau
        s = s + X.sampled(table, x, k) * X.cos(a) - X.sampled(table, x, terms + k) * X.sin(a)
    return s * ease(tau - x, -.2, 1.2)


def flying(scene, azimuth=-62, elevation=24):
    scene.camera.set(azimuth=(azimuth + 6 * T) * P.DEGREES, elevation=(elevation - 2 * T) * P.DEGREES, distance=17 - .8 * T,
                     look_at=(.4 * T, 0, 0), fov=30 * P.DEGREES)
    return scene.camera


def waves(n: int, strokes: int = 1):
    """`n` threads of light in a solved field, each drawn by `strokes` strokes of its one formula."""
    s = P.Scene(fps=FPS, background="#000000")
    view, tau = flying(s), 2.7 * (T + 2.4)
    for i in range(n):
        table, own, y = field(i), 1.28 - .06 * i, 9 * (i + .5) / n - 4.5

        def height(x, table=table, own=own):
            ph = tau - x
            return X.cos(2 * np.pi * own * ph) * ease(ph, 0, 1.6) + answer(table, x, tau)
        for k in range(strokes):
            s.add(P.ParametricFunction(lambda x, y=y, height=height: tuple(view.project((x, y, .34 * height(x)))), t_range=(-9, 9),
                                       color=INKS[i % len(INKS)], stroke_width=2.5 + 3 * k, stroke_opacity=1 / (1 + k), fill_opacity=0))
    return s


def strokes(n: int):
    """The same formula in ten strokes over one another, a glow made by hand."""
    return waves(n, 10)


def sums(n: int):
    """Sums over a loop: a wave from 42 of its harmonics, each with a size and a pace out of a table."""
    s = P.Scene(fps=FPS, background="#0e1424")
    for i in range(n):
        r = np.random.default_rng(i)
        parts = X.SampledTable(0, TERMS - 1, np.column_stack([r.normal(size=TERMS) / (1 + np.arange(TERMS)) ** .8, r.uniform(1, 4, TERMS)]))
        y = 6.4 * (i + .5) / n - 3.2
        s.add(P.FunctionGraph(lambda x, y=y, parts=parts: y + .3 * X.summation(
            TERMS, lambda k: X.sampled(parts, k, 0) * X.sin((k + 1) * x + X.sampled(parts, k, 1) * T)), x_range=(-6.5, 6.5), color=INKS[i % len(INKS)]))
    return s


def packets(n: int):
    """Sums that no table can stand for: each frequency runs at a pace of its own, its size by place out of a table."""
    s = P.Scene(fps=FPS, background="#0e1424")
    for i in range(n):
        table, y = field(i), 6.4 * (i + .5) / n - 3.2

        def height(x, y=y, table=table):
            total = 0.
            for k in range(TERMS):
                total = total + X.sampled(table, 1.35 * x, k) * X.cos(6 * float(NU[k]) * x - 3 * float(NU[k]) ** 2 * T)
            return y + .4 * total
        s.add(P.FunctionGraph(height, x_range=(-6.6, 6.6), color=INKS[i % len(INKS)]))
    return s


def shared(n: int):
    """Curves that differ by a few numbers: one field, at `n` shares of itself."""
    s = P.Scene(fps=FPS, background="#0e1424")
    table, tau = field(3), 2.7 * (T + 2.4)
    for i in range(n):
        part, y = 1 - i / n, 6.4 * (i + .5) / n - 3.2
        s.add(P.FunctionGraph(lambda x, y=y, part=part: y + .4 * part * answer(table, 1.35 * x, tau), x_range=(-6.6, 6.6), color=INKS[i % len(INKS)]))
    return s


def projected(n: int):
    """A formula without a table through the camera: rings of a drum seen as it is flown round."""
    s = P.Scene(fps=FPS, background="#0e1424")
    view = flying(s)
    for i in range(n):
        q = .35 + 4 * i / n

        def ring(u, q=q):
            z = .5 * X.cos(3 * u + 2 * T) * X.sin(1.6 * q - 3 * T) + .2 * X.sin(7 * u - T)
            return tuple(view.project((q * X.cos(u), q * X.sin(u), z)))
        s.add(P.ParametricFunction(ring, t_range=(0, 2 * math.pi), color=INKS[i % len(INKS)], fill_opacity=0))
    return s


def standing(n: int):
    """The field at rest: what a frame costs when nothing of the curves moves but one."""
    s = P.Scene(fps=FPS, background="#0e1424")
    for i in range(n):
        table, y = field(i), 6.4 * (i + .5) / n - 3.2
        s.add(P.FunctionGraph(lambda x, y=y, table=table, t=4. if i else 4 + T: y + .4 * answer(table, 1.35 * x, 2.7 * (t + 2.4)), x_range=(-6.6, 6.6),
                              color=INKS[i % len(INKS)]))
    return s


PLAIN = (
    lambda x, a: X.sin(x + a), lambda x, a: 2 * X.exp(-(x - X.sin(a)) ** 2), lambda x, a: .2 * x * x - X.cos(a),
    lambda x, a: X.tan(.5 * x + .2 * X.sin(a)), lambda x, a: X.exp(-.1 * x * x) * X.cos(6 * x - 2 * a), lambda x, a: abs(X.sin(x + a)),
    lambda x, a: 1 / (x - .3 * X.sin(a)), lambda x, a: X.sqrt(x + 6.7 + X.sin(a)), lambda x, a: 1 / (1 + X.exp(-2 * (x - X.cos(a)))),
    lambda x, a: X.minimum(X.sin(x + a), .3 * x), lambda x, a: X.floor(x + .3 * a), lambda x, a: X.sin(x) * X.sin(a) + .3 * X.sin(3 * x + a))


def plain(n: int):
    """Ordinary plots, each moving."""
    s = P.Scene(fps=FPS, background="#0e1424")
    for i in range(n):
        s.add(P.FunctionGraph(lambda x, f=PLAIN[i % len(PLAIN)], a=1.3 * T + .7 * i: f(x, a), x_range=(-6.5, 6.5), color=INKS[i % len(INKS)]))
    return s


KINDS = {"waves": (waves, 11), "strokes": (strokes, 11), "sums": (sums, 11), "packets": (packets, 11), "shared": (shared, 11), "projected": (projected, 11),
         "standing": (standing, 11), "plain": (plain, 48)}


def scene_of(spec: str, seconds: float = SECONDS):
    kind, _, count = spec.partition(":")
    make, usual = KINDS[kind]
    s = make(int(count or usual))
    s.wait(seconds)
    return s


if __name__ == "__main__":
    P.run(scene_of(sys.argv.pop(1)))
