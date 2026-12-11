"""Approximates cpp/eval/src/plot.cpp's sample_curve point count: 64 uniform segments per piece, each bisected until
the chord stays within the tolerance. The engine certifies with interval enclosures of the derivative (more
conservative than the true deviation used here), so the result is calibrated against its measured rows."""
import math, sys

def deviation(f, a, b, n=16):
    (xa, ya), (xb, yb) = f(a), f(b)
    dx, dy = xb - xa, yb - ya
    L = math.hypot(dx, dy) or 1e-300
    m = 0.0
    for i in range(1, n):
        t = a + (b - a) * i / n
        x, y = f(t)
        m = max(m, abs((x - xa) * dy - (y - ya) * dx) / L)
    return m

def count(f, t0, t1, tol, factor=1.0):
    pts = 1
    def seg(a, b, d):
        nonlocal pts
        if deviation(f, a, b) * factor <= tol or d > 30:
            pts += 1
            return
        m = 0.5 * (a + b)
        seg(a, m, d + 1); seg(m, b, d + 1)
    for i in range(64):
        seg(t0 + (t1 - t0) * i / 64, t0 + (t1 - t0) * (i + 1) / 64, 0)
    return pts

TOL = 2.0 ** -13  # frame height 8 units x 2^-16, the evaluator's curve_tolerance (scene.cpp:437)
if __name__ == "__main__":
    for factor in (1, 2, 4, 8):
        a = count(lambda t: (2 * t, math.sin(6 * t)), 0, 1, TOL, factor)
        b = count(lambda t: (2 * t, math.sin(60 * t)), 0, 1, TOL, factor)
        print("factor", factor, "sin6t", a, "(234 measured)", "sin60t", b, "(918 measured)")
