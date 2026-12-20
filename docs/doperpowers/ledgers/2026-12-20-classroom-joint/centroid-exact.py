"""Sparse, diagnostic-only rational replay of decoded binary64 geometry.

python3 -I centroid-exact.py ./centroid COLD FRESH1 FRESH2 room.txt
Only an escalated pixel is sent over the worker's stdio.
"""
from fractions import Fraction
from math import isfinite
import subprocess
import sys


def require(ok, message):
    if not ok:
        raise ValueError(message)


def side(a, b, p):
    return (b[0]-a[0])*(p[1]-a[1]) - (b[1]-a[1])*(p[0]-a[0])


def clip(poly, a, b):
    out = []
    if len(poly) < 3:
        return out
    p = poly[-1]
    u = side(a, b, p)
    for q in poly:
        v = side(a, b, q)
        if u*v < 0:
            out.append(tuple((u*y-v*x)/(u-v) for x, y in zip(p, q)))
        if v >= 0:
            out.append(q)
        p, u = q, v
    return out


def triangles(poly):
    for i in range(2, len(poly)):
        a, b, c = poly[0], poly[i-1], poly[i]
        twice = side(a, b, c)
        require(twice >= 0, "nonconvex exact reference")
        if twice:
            yield twice/2, a, b, c


def project(poly, level):
    for m, a, b, c in triangles(poly):
        t = m*level
        yield t, t*(a[0]+b[0]+c[0])/3, t*(a[1]+b[1]+c[1])/3


def exact(edges, pieces):
    o = (Fraction(), Fraction())
    fans = []
    walls = set()
    for a, b, level in edges:
        d = side(o, a, b)
        if not d or not level:
            continue
        if d < 0:
            a, b, level = b, a, -level
        tri = ((o, a), (a, b), (b, o))
        fans.append((tri, level))
        walls.update(tuple(sorted(pair)) for pair in tri)
    result = []
    for face, poly in pieces:
        # Direct signed integration, independently checked against positive
        # regions obtained by extending every wall across the entire polygon.
        signed = [Fraction()]*3
        for tri, level in (fans if edges else [((), Fraction(1))]):
            q = poly
            for a, b in reversed(tri):
                q = clip(q, a, b)
            for m in project(q, level):
                signed = [x+y for x, y in zip(signed, m)]
        cells = [poly]
        for a, b in sorted(walls):
            refined = []
            for q in cells:
                s = [side(a, b, p) for p in q]
                if min(s) < 0 < max(s):
                    refined.extend((clip(q, a, b), clip(q, b, a)))
                else:
                    refined.append(q)
            require(len(refined) <= 16384, "exact reference cell limit")
            cells = refined
        positive = [Fraction()]*3
        for q in cells:
            # A strict interior point of a positive-area convex cell.
            center = tuple(sum(xs)/len(q) for xs in zip(*q))
            level = sum(t for tri, t in fans
                        if all(side(a, b, center) > 0 for a, b in tri)) if edges else 1
            require(level >= 0, "negative decoded transmission on open cell")
            if not level:
                continue
            for m in project(q, level):
                positive = [x+y for x, y in zip(positive, m)]
            for area, a, b, c in triangles(q):
                result.append((face, area*level, *a, *b, *c))
        require(positive == signed, "exact signed and positive moments differ")
    return result


def controls():
    f = Fraction
    o, x, y, d = [(f(a), f(b)) for a, b in ((0, 0), (1, 0), (0, 1), (1, 1))]
    p = [(17, [o, x, d, y])]
    # Exact annihilation even when a later cut splits the support.
    a, b = (f(1, 2), f(1)), (f(1), f(1, 2))
    pair = [(a, b, f(1)), (b, a, f(1))]
    tiny = f(1, 2**170)
    require(not exact(pair, p), "ghost region")
    r = exact(pair+[(x, d, tiny)], p)
    require(sum(t[1] for t in r) == tiny/2, "positive sliver censored")
    print("centroidExactControls zero=1 retained=2^-171", flush=True)


def answer(line):
    words = iter(line.split())
    require(next(words) == "centroidOracle", "invalid witness")
    def point():
        return (Fraction(float(next(words))), Fraction(float(next(words))))
    ne, np = int(next(words)), int(next(words))
    edges = [(point(), point(), Fraction(float(next(words)))) for _ in range(ne)]
    pieces = [(int(next(words)), [point() for _ in range(int(next(words)))]) for _ in range(np)]
    require(next(words, None) is None, "trailing witness")
    result = exact(edges, pieces)
    reply = [str(len(result))]
    for face, mass, *coords in result:
        require(float(mass) > 0 and isfinite(float(mass)), "unrepresentable exact mass")
        reply.append(str(face))
        reply.extend(repr(float(x)) for x in (mass, *coords))
    return " ".join(reply)+"\n"


def main():
    require(len(sys.argv) == 6, "expected ./centroid COLD FRESH1 FRESH2 room.txt")
    controls()
    calls = 0
    with subprocess.Popen(sys.argv[1:], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          text=True) as worker:
        try:
            for line in worker.stdout:
                if line.startswith("centroidOracle "):
                    calls += 1
                    worker.stdin.write(answer(line))
                    worker.stdin.flush()
                else:
                    print(line, end="", flush=True)
        finally:
            worker.stdin.close()
        status = worker.wait()
    if status:
        raise SystemExit(status)
    print("centroidExactReplays", calls)


if __name__ == "__main__":
    main()
