"""Seeded 2D cases for check.py: `case("polygon:17")` is the same scene on every host.

A case is JSON: {"id", "judge", "background", "draws": [{"contours", "rule", "color", "alpha",
"stroke"}]}, in pixels of a 640 x 360 frame, y down. A contour is {"p": [x, y], "segs": [...],
"closed"}, a segment the 2, 4 or 6 numbers of a line, quadratic or cubic after its start point.
`judge` names the row of C9's tolerance table (check.py, `TOLERANCES`) the family belongs to; it is
part of the family, fixed before the family was first run.

A `stroke` {"width", "cap", "join", "miter"} is drawn by the engine's stroker. In the families
`stroke` and `curve-stroke` the reference does not come from that stroker: `stroke_outline` writes the
region down from its definition, the union of a rectangle per piece, the join at every
corner and the caps, each a contour of its own wound the same way under the nonzero rule.
"""
import math
import random

W, H = 640, 360
WHITE, BLACK = [255, 255, 255], [0, 0, 0]
BACKGROUNDS = [WHITE, [15, 18, 23], [214, 60, 40], [90, 150, 200]]  # of the `colour` families: few, since a package has one


# ---- helpers ------------------------------------------------------------------------------

def q(v):
    """Rounded far below what a pixel can show, so a last-bit difference between two hosts' maths
    libraries does not reach the package."""
    return round(v * 2**20) / 2**20


def log_uniform(r, lo, hi):
    return math.exp(r.uniform(math.log(lo), math.log(hi)))


def polar(c, radius, a):
    return [c[0] + radius * math.cos(a), c[1] + radius * math.sin(a)]


def contour(points, closed=True):
    """A polygon or polyline."""
    return {'p': list(points[0]), 'segs': [list(p) for p in points[1:]], 'closed': closed}


def reverse(c):
    """The same curve run backwards, on exactly the same points."""
    pts, kinds = [c['p']], []
    for s in c['segs']:
        kinds.append(len(s))
        pts += [s[i:i + 2] for i in range(0, len(s), 2)]
    pts.reverse()
    out, i = [], 1
    for k in reversed(kinds):
        out.append([v for p in pts[i:i + k // 2] for v in p])
        i += k // 2
    return {'p': pts[0], 'segs': out, 'closed': c['closed']}


def draw(contours, rule='nonzero', color=WHITE, alpha=1.0, stroke=None):
    return {'contours': contours, 'rule': rule, 'color': list(color), 'alpha': alpha, 'stroke': stroke}


def centre(r, margin=0.0):
    return [r.uniform(margin, W - margin), r.uniform(margin, H - margin)]


def rule(r):
    return r.choice(['nonzero', 'evenodd'])


def colour(r):
    return [r.randrange(256) for _ in range(3)]


def blob(r, c, size, n=None, wild=0.6):
    """A closed contour of curves around `c`; a large `wild` gives loops, cusps and crossings."""
    n = n or r.randint(2, 7)
    turn, a0 = 2 * math.pi / n, r.uniform(0, 7)
    knots = [polar(c, size * r.uniform(0.4, 1), a0 + turn * (k + r.uniform(-0.3, 0.3))) for k in range(n)]
    off = lambda p: [p[0] + size * r.uniform(-wild, wild), p[1] + size * r.uniform(-wild, wild)]  # noqa: E731
    segs = []
    for k in range(n):
        a, b = knots[k], knots[(k + 1) % n]
        kind = r.choice([2, 4, 6, 6, 6])
        segs.append((off(a) if kind > 2 else []) + (off(b) if kind > 4 else []) + b)
    return {'p': knots[0], 'segs': segs, 'closed': True}


def quad(a, b, width):
    """The rectangle of a straight stroke from a to b."""
    dx, dy = b[0] - a[0], b[1] - a[1]
    n = math.hypot(dx, dy) or 1.0
    nx, ny = -dy / n * width / 2, dx / n * width / 2
    return contour([[a[0] + nx, a[1] + ny], [b[0] + nx, b[1] + ny], [b[0] - nx, b[1] - ny], [a[0] - nx, a[1] - ny]])


# ---- one draw, judged by coverage ----------------------------------------------------------

def polygon(r):
    size = log_uniform(r, 3, 300)
    c = centre(r)
    return [draw([contour([[c[0] + r.gauss(0, size), c[1] + r.gauss(0, size)] for _ in range(r.randint(3, 8))])
                  for _ in range(r.randint(1, 3))], rule(r))]


def curves(r):
    size = log_uniform(r, 3, 250)
    cs = [blob(r, centre(r) if k else [W / 2, H / 2], size, wild=r.choice([0.3, 0.6, 2.0])) for k in range(r.randint(1, 3))]
    if r.random() < 0.5:  # a hole, or under nonzero a second winding
        cs.append(blob(r, [W / 2, H / 2], size / 2))
        cs[-1] = reverse(cs[-1]) if r.random() < 0.5 else cs[-1]
    return [draw(cs, rule(r))]


def cusp(r):
    """Exact and near cusps, and lenses between two curves that almost touch."""
    out = []
    for _ in range(r.randint(1, 4)):
        c, size, a = centre(r, 60), log_uniform(r, 5, 150), r.uniform(0, 7)
        at = lambda x, y: [c[0] + size * (x * math.cos(a) - y * math.sin(a)),  # noqa: E731
                           c[1] + size * (x * math.sin(a) + y * math.cos(a))]
        slip = r.choice([0, 0, 1e-4, 1e-2, 0.1]) * r.uniform(-1, 1)
        if r.random() < 0.5:  # handles crossing at one point: a cusp in the middle of the cubic
            out.append({'p': at(-0.5, 0), 'segs': [at(0.5 + slip, 1) + at(-0.5, 1) + at(0.5, 0)], 'closed': True})
        else:
            bend = r.uniform(-1, 1)
            gap = r.choice([0, 0.01, 0.1, 0.5, 2]) / size
            out.append({'p': at(-1, 0), 'segs': [at(-0.3, bend) + at(0.3, bend) + at(1, 0),
                                                 at(0.3, bend + gap) + at(-0.3, bend + gap) + at(-1, 0)], 'closed': True})
    return [draw(out, rule(r))]


def hairline(r):
    out = []
    for _ in range(r.randint(1, 8)):
        a = centre(r)
        b = polar(a, log_uniform(r, 1, 900), r.choice([0, math.pi / 2, r.uniform(0, 7), r.uniform(-0.01, 0.01)]))
        width = log_uniform(r, 0.01, 1.5)
        if r.random() < 0.6:
            out.append(quad(a, b, width))
        else:  # a sliver: a triangle that narrows to nothing
            t = quad(a, b, width)
            out.append(contour([t['p'], t['segs'][0], t['segs'][2]]))
    return [draw(out, rule(r))]


def huge(r):
    size = log_uniform(r, 2e3, 4e6)
    edge = centre(r)  # an edge of the shape passes through here
    a = r.uniform(0, 7)
    c = polar(edge, size * r.uniform(0.5, 1), a)
    if r.random() < 0.5:
        n = r.randint(3, 40)
        big = contour([polar(c, size, 2 * math.pi * k / n + a) for k in range(n)])
    else:
        k = 4 * (math.sqrt(2) - 1) / 3 * size
        x, y = c
        big = {'p': [x + size, y], 'segs': [[x + size, y + k, x + k, y + size, x, y + size], [x - k, y + size, x - size, y + k, x - size, y],
               [x - size, y - k, x - k, y - size, x, y - size], [x + k, y - size, x + size, y - k, x + size, y]], 'closed': True}
    out = [big]
    if r.random() < 0.7:
        out.append(blob(r, centre(r), log_uniform(r, 10, 200)))
    return [draw(out, rule(r))]


def tiny(r):
    """Shapes from 0.05 to 3 px, one to a cell of 8 px, so at most two share a pixel."""
    out = []
    for gy in range(r.randint(4, 40)):
        for gx in range(r.randint(4, 70)):
            c = [8 * gx + r.uniform(3, 5) + 40, 8 * gy + r.uniform(3, 5) + 10]
            size = log_uniform(r, 0.05, 3)
            out.append(contour([polar(c, size, r.uniform(0, 7)) for _ in range(r.randint(3, 5))]) if r.random() < 0.7
                       else blob(r, c, size, 3, 0.4))
    return [draw(out, rule(r))]


def grid(r):
    """Coordinates on pixel, half-pixel, strip and tile boundaries, with the degenerate parts a
    program writes: repeated points, edges run twice, contours left open or without area."""
    step = r.choice([0.5, 1, 4, 16, 64])
    at = lambda: [step * r.randint(0, int(W / step)), step * r.randint(0, int(H / step))]  # noqa: E731
    out = []
    for _ in range(r.randint(1, 4)):
        kind = r.randrange(4)
        if kind == 0:  # an axis-aligned rectangle
            (x0, y0), (x1, y1) = at(), at()
            pts = [[x0, y0], [x1, y0], [x1, y1], [x0, y1]]
        elif kind == 1:  # a staircase
            x, y = at()
            pts = [[x, y]]
            for k in range(r.randint(3, 12)):
                pts.append([pts[-1][0] + step * r.randint(-3, 3) * (k % 2), pts[-1][1] + step * r.randint(-3, 3) * (1 - k % 2)])
        else:
            pts = [at() for _ in range(r.randint(3, 6))]
        if r.random() < 0.4:
            k = r.randrange(len(pts))
            pts.insert(k, list(pts[k]))
        if r.random() < 0.3:  # out along an edge and back
            pts += [at(), list(pts[-1])]
        out.append(contour(pts, r.random() < 0.7))
        if r.random() < 0.3:
            out.append(reverse(out[-1]) if r.random() < 0.5 else out[-1])
    return [draw(out, rule(r))]


# ---- many edges in a pixel -----------------------------------------------------------------

def comb(r):
    period, a, c = log_uniform(r, 0.4, 6), r.choice([0, math.pi / 2, r.uniform(0, 7)]), [W / 2, H / 2]
    duty, length, n = r.uniform(0.1, 0.9), r.uniform(20, 300), r.randint(5, 80)
    out = []
    for k in range(n):
        o = (k - n / 2) * period
        p = [c[0] - o * math.sin(a), c[1] + o * math.cos(a)]
        out.append(quad(polar(p, -length / 2, a), polar(p, length / 2, a), period * duty))
    return [draw(out, rule(r))]


def fan(r):
    c, n, size = centre(r, 80), r.randint(10, 120), r.uniform(20, 300)
    return [draw([contour([c, polar(c, size, 2 * math.pi * k / n), polar(c, size, 2 * math.pi * (k + 0.5) / n)])
                  for k in range(n)], rule(r))]


def scribble(r):
    size = r.uniform(5, 250)
    c = centre(r, 40)
    if r.random() < 0.5:
        return [draw([contour([[c[0] + r.gauss(0, size), c[1] + r.gauss(0, size)] for _ in range(r.randint(12, 90))])], rule(r))]
    return [draw([blob(r, c, size, r.randint(8, 40), 1.5)], rule(r))]


def wound(r):
    """One contour run many times: windings up to 40, which a narrow counter would lose."""
    b = blob(r, centre(r, 60), log_uniform(r, 5, 150), wild=0.3)
    n, back = r.randint(2, 40), r.randint(0, 3)
    return [draw([b] * n + [reverse(b)] * back, rule(r))]


# ---- strokes -------------------------------------------------------------------------------

def style(r, width=None):
    return {'width': width or log_uniform(r, 0.05, 60), 'cap': r.choice(['butt', 'round', 'square']),
            'join': r.choice(['miter', 'round', 'bevel']), 'miter': r.choice([1.0, 1.5, 4.0, 10.0])}


def stroke(r):
    """A segment, a corner or a polyline, open or closed, at every cap and join."""
    s = style(r)
    c = centre(r, 60)
    pts = [c]
    for _ in range(r.choice([1, 1, 2, 2, 2, 3, 5])):
        a = r.choice([r.uniform(0, 7), r.randint(0, 7) * math.pi / 4])
        pts.append(polar(pts[-1], log_uniform(r, 1, 250), a))
    return [draw([contour(pts, len(pts) > 2 and r.random() < 0.3)], stroke=s)]


def curve_stroke(r):
    c, size, a = centre(r, 60), log_uniform(r, 10, 250), r.uniform(0, 7)
    p = [polar(c, size, a + k + r.uniform(-0.4, 0.4)) for k in range(4)]
    return [draw([{'p': p[0], 'segs': [p[1] + p[2] + p[3]], 'closed': False}], stroke=style(r, log_uniform(r, 0.05, 40)))]


def stroked_scribble(r):
    """The engine's own outline of a tangled stroke: this judges how it is filled, not where it is.
    Short, because the exact reference's time grows with the square of the edges in a row."""
    c, size = centre(r, 40), log_uniform(r, 10, 250)
    if r.random() < 0.5:
        path = contour([[c[0] + r.gauss(0, size), c[1] + r.gauss(0, size)] for _ in range(r.randint(3, 16))], r.random() < 0.5)
    else:
        path = blob(r, c, size, r.randint(2, 6), 1.5)
        path['closed'] = r.random() < 0.5
    return [draw([path], stroke=style(r, log_uniform(r, 0.05, 40)))]


def _arc(c, radius, a0, turn):
    """The cubics of an arc around c from angle a0 through `turn`, each at most an eighth of a circle
    (within 1e-6 of the radius)."""
    n = max(1, math.ceil(abs(turn) / (math.pi / 4)))
    k = 4 / 3 * math.tan(turn / n / 4) * radius
    segs = []
    for i in range(n):
        a, b = a0 + turn * i / n, a0 + turn * (i + 1) / n
        p, e = polar(c, radius, a), polar(c, radius, b)
        segs.append([p[0] - k * math.sin(a), p[1] + k * math.cos(a), e[0] + k * math.sin(b), e[1] - k * math.cos(b), *e])
    return segs


def _disc(c, radius):
    return {'p': polar(c, radius, 0), 'segs': _arc(c, radius, 0, 2 * math.pi), 'closed': True}


def _join(v, a, b, radius, kind, limit):
    """The join at v from unit direction a to unit direction b: what fills the wedge between the two
    pieces' outer corners. A round one is the sector between them, as Cairo's is, not a whole disc:
    where a piece is shorter than the radius the two differ."""
    dot = a[0] * b[0] + a[1] * b[1]
    turn = math.atan2(a[0] * b[1] - a[1] * b[0], dot)  # a half turn goes round the end of a, whichever its sign
    side = -radius if turn > 0 else radius
    p, e = [v[0] - side * a[1], v[1] + side * a[0]], [v[0] - side * b[1], v[1] + side * b[0]]
    if kind == 'round':
        return [{'p': list(v), 'segs': [p, *_arc(v, radius, math.atan2(p[1] - v[1], p[0] - v[0]), turn)],
                 'closed': True}]
    out = [contour([v, p, e])]
    # The miter length over the width is 1 / cos(half the turn), and cos^2(half) = (1 + dot) / 2.
    if kind == 'miter' and dot > -1 + 1e-12 and 2 / (1 + dot) <= limit * limit:
        m = [(p[0] + e[0] - 2 * v[0]) / (1 + dot), (p[1] + e[1] - 2 * v[1]) / (1 + dot)]
        out.append(contour([p, [v[0] + m[0], v[1] + m[1]], e]))
    return out


def _ccw(c):
    """`c` run so that its signed area is positive (its control polygon decides: every piece here
    is convex)."""
    pts = [c['p']] + [s[i:i + 2] for s in c['segs'] for i in range(0, len(s), 2)]
    area = sum(a[0] * b[1] - a[1] * b[0] for a, b in zip(pts, pts[1:] + pts[:1]))
    return c if area >= 0 else reverse(c)


def _swept(a, b, u, v, radius):
    """What the normals of a curve sweep between two near points a and b with unit tangents u and v:
    on each side two triangles between the true normals, and a sector where they turn fast. The side that
    is a piece of the offset curve is written as a cubic, for check.outline to know it from a straight end."""
    out = []
    for side in (radius, -radius):
        p, q = [a[0] - side * u[1], a[1] + side * u[0]], [b[0] - side * v[1], b[1] + side * v[0]]
        third = [(p[k] - q[k]) / 3 for k in (0, 1)]
        out += [contour([a, b, q]),
                {'p': a, 'segs': [q, [q[0] + third[0], q[1] + third[1], p[0] - third[0], p[1] - third[1], *p]], 'closed': True}]
    return out + (_join(a, u, v, radius, 'round', 1) if u[0] * v[0] + u[1] * v[1] < 0.9995 else [])


def stroke_outline(d):
    """The stroke of a draw of lines and cubics, written down from the definition."""
    s, out = d['stroke'], []
    radius = s['width'] / 2
    unit = lambda x, y: [x / math.hypot(x, y), y / math.hypot(x, y)]  # noqa: E731
    for c in d['contours']:
        ends, at = [], c['p']  # per segment with a length: its start, end, and unit tangents there
        for seg in c['segs'] + ([list(c['p'])] if c['closed'] else []):
            p = [at, *(seg[i:i + 2] for i in range(0, len(seg), 2))]
            at = p[-1]
            if len(seg) == 2:
                if p[0] != p[1]:
                    u = unit(p[1][0] - p[0][0], p[1][1] - p[0][1])
                    ends.append((*p, u, u))
                    out.append(quad(*p, s['width']))
                continue
            if all(v == p[0] for v in p):
                continue

            def slope(t):
                dw = [(1 - t)**2, 2 * t * (1 - t), t * t]
                return [sum(dw[k] * (p[k + 1][j] - p[k][j]) for k in range(3)) for j in (0, 1)]
            n, points, tangents = 256, [], []
            for t in (i / n for i in range(n + 1)):
                w = [(1 - t)**3, 3 * t * (1 - t)**2, 3 * t * t * (1 - t), t**3]
                points.append([sum(w[k] * p[k][j] for k in range(4)) for j in (0, 1)])
                along = slope(t)
                if along == [0, 0]:  # a handle on its end, or a cusp: the tangent from one side
                    along = slope(t + 1e-4 if t < 1 else t - 1e-4)
                tangents.append(unit(*along))
            for i in range(n):
                out += _swept(*points[i:i + 2], *tangents[i:i + 2], radius)
            ends.append((points[0], points[-1], tangents[0], tangents[-1]))
        if not ends:
            if s['cap'] == 'round':
                out.append(_disc(c['p'], radius))
            continue
        closed = c['p'] == at  # the pinned Manim joins a path whose ends meet
        for i, (_, v, _, a) in enumerate(ends if closed else ends[:-1]):
            b = ends[(i + 1) % len(ends)][2]
            if a != b:
                out += _join(v, a, b, radius, s['join'], s['miter'])
        if not closed and s['cap'] != 'butt':
            for p, u in ((ends[0][0], [-v for v in ends[0][2]]), (ends[-1][1], ends[-1][3])):
                e = [p[0] + radius * u[0], p[1] + radius * u[1]]  # a half disc or half a square, outward only
                out.append({'p': [p[0] + radius * u[1], p[1] - radius * u[0]], 'closed': True,
                            'segs': _arc(p, radius, math.atan2(-u[0], u[1]), math.pi)} if s['cap'] == 'round' else quad(p, e, s['width']))
    return draw([_ccw(c) for c in out], color=d['color'], alpha=d['alpha'])


# ---- several draws, judged by colour -------------------------------------------------------

def _mosaic(r, paint):
    """Cells of a bent grid, each its own draw; neighbours share an edge, line or curve, point for
    point and run opposite ways."""
    n, m = r.randint(2, 9), r.randint(2, 6)
    size = log_uniform(r, 1.5, 70)
    x0, y0 = r.uniform(0, max(1, W - n * size)), r.uniform(0, max(1, H - m * size))
    jig = r.uniform(0, 0.45) * size
    v = {(i, j): [x0 + i * size + r.uniform(-jig, jig), y0 + j * size + r.uniform(-jig, jig)] for i in range(n + 1) for j in range(m + 1)}
    bend = r.choice([0, 0, 0.3]) * size

    def edge(a, b):
        p, e = v[a], v[b]
        if not bend:
            return {'p': p, 'segs': [list(e)], 'closed': False}
        c = [[p[k] + (e[k] - p[k]) * t + r.uniform(-bend, bend) for k in (0, 1)] for t in (1 / 3, 2 / 3)]
        return {'p': p, 'segs': [c[0] + c[1] + list(e)], 'closed': False}

    across = {(i, j): edge((i, j), (i + 1, j)) for i in range(n) for j in range(m + 1)}
    down = {(i, j): edge((i, j), (i, j + 1)) for i in range(n + 1) for j in range(m)}
    out = []
    for i in range(n):
        for j in range(m):
            run = [across[i, j], down[i + 1, j], reverse(across[i, j + 1]), reverse(down[i, j])]
            c = {'p': run[0]['p'], 'segs': [s for e in run for s in e['segs']], 'closed': r.random() < 0.7}
            out.append(draw([c if r.random() < 0.5 else reverse(c)], rule(r) if not bend and jig < size / 4 else 'nonzero', *paint()))
    r.shuffle(out)
    return out


def abutting(r):
    return _mosaic(r, lambda: (WHITE, 1.0))


def mosaic(r):
    return _mosaic(r, lambda: (colour(r), 1.0))


def rectangles(r):
    """A rectangle cut again and again along both axes, at any coordinate; every part touches the
    next along part of a side."""
    out, todo = [], [[r.uniform(0, 80), r.uniform(0, 60), r.uniform(300, W), r.uniform(200, H)]]
    while todo:
        x0, y0, x1, y1 = b = todo.pop()
        if len(out) + len(todo) > 25 or max(x1 - x0, y1 - y0) < 12 or (len(out) > 2 and r.random() < 0.1):
            out.append(draw([contour([[x0, y0], [x1, y0], [x1, y1], [x0, y1]])]))
            continue
        k = 0 if x1 - x0 > y1 - y0 else 1
        t = r.uniform(b[k], b[k + 2])
        lo, hi = list(b), list(b)
        lo[k + 2] = hi[k] = t
        todo += [lo, hi]
    return out


def overlapping(r):
    out = []
    for _ in range(r.randint(2, 7)):
        make = r.choice([polygon, curves, hairline, grid, stroke, stroked_scribble, huge])
        [d] = make(r)
        d['color'], d['alpha'] = colour(r), r.choice([1.0, 1.0, r.randrange(1, 255) / 255])
        out.append(d)
    return out


# family: (generator, judge)
FAMILIES = {
    'polygon': (polygon, 'coverage'), 'curves': (curves, 'coverage'), 'cusp': (cusp, 'coverage'),
    'hairline': (hairline, 'coverage'), 'huge': (huge, 'coverage'), 'tiny': (tiny, 'coverage'),
    'grid': (grid, 'coverage'), 'stroke': (stroke, 'coverage'), 'curve-stroke': (curve_stroke, 'coverage'),
    'comb': (comb, 'coverage-dense'), 'fan': (fan, 'coverage-dense'), 'scribble': (scribble, 'coverage-dense'),
    'wound': (wound, 'coverage-dense'), 'stroked-scribble': (stroked_scribble, 'coverage-dense'),
    'abutting': (abutting, 'abutting'), 'rectangles': (rectangles, 'abutting'),
    'mosaic': (mosaic, 'colour'), 'overlapping': (overlapping, 'colour'),
}
OWN_OUTLINE = {'stroke', 'curve-stroke'}


def case(name):
    family, seed = name.rsplit(':', 1)
    make, judge = FAMILIES[family]
    seed = int(seed)
    r = random.Random(f'{family}:{seed}')
    out = {'id': name, 'family': family, 'judge': judge, 'draws': make(r)}
    out['background'] = list(BACKGROUNDS[seed % len(BACKGROUNDS)]) if judge == 'colour' else BLACK
    for d in out['draws']:
        for c in d['contours']:
            c['p'], c['segs'] = [q(v) for v in c['p']], [[q(v) for v in s] for s in c['segs']]
        if d['stroke']:
            d['stroke']['width'] = q(d['stroke']['width'])
    return out
