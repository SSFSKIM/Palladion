"""What the SDK as it stands does with the things a character needs, each tried by itself: the answer, or the refusal's
first line, and the time. `tools/env python3 perf/tools/rigs/sdk_probe.py`"""
import math
import time
import traceback

import numpy as np

import palladion as P
from palladion import expr as X


def probe(name):
    def wrap(f):
        t = time.perf_counter()
        try:
            r = f()
        except Exception as e:  # noqa: BLE001
            at = traceback.extract_tb(e.__traceback__)[-1]
            r = f"{type(e).__name__}: {str(e)[:230]} [{at.filename.split('/')[-1]}:{at.lineno}]"
        print(f"{name:34s} {1000 * (time.perf_counter() - t):7.0f} ms  {r}", flush=True)
    return wrap


def wire(s, **k):
    return f"wire {len(s.to_wire(**k)) / 1e3:.0f} kB"


@probe("full character, SDK objects")
def _():
    s = P.Scene(fps=60)
    a = [P.ValueTracker(.1 * i) for i in range(40)]
    J = [(X.cos(a[i].value) + .1 * i, X.sin(a[i].value), 0) for i in range(40)]
    g = P.VGroup()
    t0 = time.perf_counter()
    for i in range(200):
        j = i % 40
        g.add(P.Circle(.2).rotate(a[j].value).shift(J[j]))
    t1 = time.perf_counter()
    base = np.array(P.Circle(.3).points)
    for i in range(40):
        c, d = X.cos(a[i].value), X.sin(a[i].value)
        pts = np.array([(x * c - y * d, x * d + y * c, 0.) for x, y, _ in base], object)
        g.add(P.VMobject(fill_opacity=1).set_points(pts))
    t2 = time.perf_counter()
    s.add(g)
    for k in range(6):
        s.play(*[t.animate.set_value(k * .3) for t in a])
    t3 = time.perf_counter()
    w = wire(s)
    t4 = time.perf_counter()
    one = wire(s, at=2)
    return (f"rigid {1000 * (t1 - t0):.0f}, bent {1000 * (t2 - t1):.0f}, plays {1000 * (t3 - t2):.0f}, {w} in "
            f"{1000 * (t4 - t3):.0f}, one frame {1000 * (time.perf_counter() - t4):.0f}")


@probe("depth changes in a play")
def _():
    s, a, b = P.Scene(), P.Square(fill_opacity=1), P.Circle(fill_opacity=1)
    s.add(a, b)
    s.play(a.animate(run_time=0).set_z_index(1))
    return wire(s)


@probe("depth follows a value")
def _():
    s, a, b, t = P.Scene(), P.Square(fill_opacity=1), P.Circle(fill_opacity=1), P.ValueTracker(0)
    a.set_z_index(X.where(t.value > .5, 1, -1))
    s.add(a, b)
    s.play(t.animate.set_value(1))
    return wire(s)


@probe("one drawing of several, by a value")
def _():
    s, t = P.Scene(), P.ValueTracker(0)
    a, b = P.Square(fill_opacity=X.where(t.value < .5, 1, 0)), P.Circle(fill_opacity=X.where(t.value < .5, 0, 1))
    s.add(a, b)
    s.play(t.animate.set_value(1))
    return wire(s)


@probe("a slider between two drawings")
def _():
    s, t = P.Scene(), P.ValueTracker(0)
    a, b = np.array(P.Circle().points), 1.3 * np.array(P.Circle().points)
    m = P.VMobject(fill_opacity=1).set_points(np.array([[P.interpolate(x, y, t.value) for x, y in zip(p, q)] for p, q in zip(a, b)], object))
    s.add(m)
    s.play(t.animate.set_value(1))
    return wire(s)


@probe("a spring that follows a moving value")
def _():
    s, t = P.Scene(), P.ValueTracker(0)
    x, v = P.ValueTracker(0), P.ValueTracker(0)
    x.add_updater(lambda m, dt: (v.increment_value(dt * (100 * (t.value - x.value) - 6 * v.value)), m.increment_value(v.value * dt)))
    d = P.Dot((x.value, 0, 0))
    s.add(t, x, v, d)
    s.play(t.animate.set_value(3))
    s.wait(1)
    return wire(s)


@probe("a pose of 40 values, played beside another")
def _():
    s = P.Scene()
    a = [P.ValueTracker(0) for _ in range(40)]
    s.add(*[P.Dot((t.value, 0, 0)) for t in a])
    s.play(*[t.animate.set_value(1) for t in a[:20]], *[t.animate(run_time=2).set_value(1) for t in a[20:]])
    return wire(s)


@probe("a value held on twos")
def _():
    s, t = P.Scene(fps=24), P.ValueTracker(0)
    held, n = P.ValueTracker(0), P.ValueTracker(0)
    held.add_updater(lambda m, dt: m.set_value(X.where((X.time() * 12) % 1 < .25, t.value, m.value)))
    s.add(held, P.Dot((held.value, 0, 0)))
    s.play(t.animate.set_value(3))
    return wire(s)


@probe("a part that turns about a moving joint")
def _():
    s, t = P.Scene(), P.ValueTracker(0)
    m = P.Square(fill_opacity=1)
    m.rotate(t.value, about_point=(2 * t.value, 0, 0))
    s.add(m)
    s.play(t.animate.set_value(1))
    s.play(m.animate.shift(P.UP))
    return wire(s)


@probe("a gradient on a moving part")
def _():
    return repr(P.LinearGradient("#ff0000", "#0000ff"))


@probe("an image")
def _():
    return repr(P.ImageMobject(np.zeros((4, 4, 3), np.uint8)))
