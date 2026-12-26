"""Flat maps, each a formula that is written once (`Projection`): the borders go through it as an expression, what is worked out here through the same with
numpy, and what lies under the borders through the Slang that is written from it."""

from __future__ import annotations

import functools
import itertools
import math
from typing import Callable

import numpy as np

from palladion import expr as X
from palladion.expr import Expr, Op

PI = math.pi
#: How many flat maps a film's paints can tell apart.
MOST = 8


class Projection:
    """A flat map of your own, for `P.WorldMap(projection=...)`; the globe unrolls into it as into any.

        P.Projection(lambda lon, lat: (lon * X.cos(lat), lat))                       # from palladion import expr as X
        P.Projection(lambda lon, lat: (lon, X.log(X.tan(math.pi / 4 + lat / 2))), latitudes=(-80, 80))
        P.Projection(lambda lon, lat: ((1.9 - lat) * X.sin(.6 * lon), 1.3 - (1.9 - lat) * X.cos(.6 * lon)), latitudes=(-40, 85))   # a cone laid flat

    The formula takes radians, the longitude counted from the map's `middle`, and gives two lengths, to the right and up, in radii of the Earth. It is asked
    for longitudes from -pi to pi and for the latitudes between `latitudes`, in degrees, beyond which the map ends. It may not fold, two places in
    one spot, nor tear.

    A map about a point says how far from its middle a place is drawn that is `c` radians away on the Earth; every direction from there is true:

        P.WorldMap(P.Projection(distance=lambda c: 2 * X.sin(c / 2)), middle="Seoul")
        P.Projection(distance=X.tan, reach=60 * P.DEGREES)

    `reach` is where it ends, radians from the middle; left out, the place opposite."""

    def __init__(self, formula: Callable | None = None, *, latitudes=(-90, 90), distance: Callable | None = None, reach: float | None = None, _name: str | None = None):
        if (formula is None) == (distance is None):
            raise TypeError("P.Projection takes a formula of the longitude and the latitude, or distance=, one of how far a place is from the map's middle")
        self.about = distance is not None
        self.name = _name or f"projection {next(_COUNT)}"
        if self.about:
            if tuple(latitudes) != (-90, 90):
                raise TypeError("latitudes= is for a formula of the longitude and the latitude; a map about a point ends at reach=")
            self.ends = 0.0, float(PI if reach is None else reach)
            if not 0 < self.ends[1] <= PI + 1e-9:
                raise ValueError(f"P.Projection(reach={reach!r}): how far a map goes from its middle, in radians, at most pi: `reach=75 * P.DEGREES`")
        else:
            if reach is not None:
                raise TypeError("reach= is for a map about a point, distance=; a formula of the longitude and the latitude ends at latitudes=")
            low, high = map(float, latitudes)
            if not -90 <= low < high <= 90:
                raise ValueError(f"P.Projection(latitudes={latitudes!r}): the southernmost and the northernmost, in degrees")
            self.ends = math.radians(low), math.radians(high)
        wants = 1 if self.about else 2
        try:
            out = X.trace(distance if self.about else formula, wants)
        except Exception as e:
            raise ValueError(f"P.Projection: the formula can't be followed ({e}). It is written with X, as `from palladion import expr as X`: X.sin(lat), X.where(lat > 0, a, b)") from e
        if len(out) != wants:
            raise ValueError(f"P.Projection: the formula gives {len(out)} number{'s'[:len(out) != 1]}, and it is to give " + ("one, a distance" if self.about else "two, how far to the right and how far up"))
        self._trace = out
        self._ops = _in_order(out)
        self._scale = 1.0  # of a map about a point: one long at the middle, whatever the author's unit
        if _name is None:
            self._ask()
        MAPS[self.name] = self

    def __repr__(self) -> str:
        return f"<P.Projection {self.name!r}>"

    def __call__(self, x, y):
        """Where a place is on the sheet, by numbers, arrays or expressions."""
        lo, hi = self.ends
        if lo > -PI / 2 or hi < PI / 2:
            y = held(y, lo, hi)
        if isinstance(x, Expr) or isinstance(y, Expr):
            return X.substitute(self._trace, {0: X.lift(x), 1: X.lift(y)})
        return tuple(self._numbers(x, y))

    def at(self, c):
        """How far from the middle a place is drawn, `c` radians away."""
        c = least(c, self.ends[1])
        return (X.substitute(self._trace, {0: c})[0] if isinstance(c, Expr) else self._numbers(c)[0]) * self._scale

    def _numbers(self, *given) -> list:
        shape = np.broadcast_shapes(*(np.shape(v) for v in given))
        given = [np.asarray(v, float) for v in given]
        seen: dict[int, object] = {}
        with np.errstate(all="ignore"):
            for e in self._ops:
                seen[id(e)] = e.value if e.op == Op.Const else given[e.index] if e.op == Op.Param else _RULES[e.op][0](*(seen[id(a)] for a in e.args))
        out = [np.broadcast_to(np.asarray(seen[id(e)], float), shape) for e in self._trace]
        return [float(v) for v in out] if shape == () else out

    # -- what it has to be
    def _ask(self) -> None:
        if self.about:
            c = np.linspace(0, self.ends[1], 721)
            r = self.at(c)
            some = min(1e-2, self.ends[1])
            one, near = (float(self.at(v)) / v for v in (some / 100, some))
            if abs(r[0]) > 1e-9 or not np.isfinite([one, near]).all() or one <= 0 or not .5 < near / one < 2:
                raise ValueError(f"P.Projection(distance=...): the distance is 0 in the middle and grows evenly from there, as `c` does, and this one is {r[0]:g} there, "
                                 f"{near * some:.3g} at {some:g} and {one * some / 100:.3g} at {some / 100:g}")
            self._scale = 1 / one
            r = r / one
            if not np.isfinite(r).all() or r.max() > 20:
                bad = float(np.degrees(c[~np.isfinite(r) | (r > 20)][0]))
                raise ValueError(f"P.Projection(distance=...): {bad:.0f} degrees from the middle it goes beyond 20 radii of the Earth: say where the map ends, reach={max(int(bad) - 10, 5)} * P.DEGREES")
            if (np.diff(r) <= 0).any():
                raise ValueError(f"P.Projection(distance=...): the distance grows all the way, and this one no more at {np.degrees(c[1:][np.diff(r) <= 0][0]):.0f} degrees: say where the map ends, reach=")
            w = np.linspace(0, 1, 101)
            c = PI - (PI - self.ends[1]) * np.minimum(3 * w, 1)
            if ((1 - w) * (w * self.at(c) + (1 - w) * c)).max() > PI + 1e-6:
                raise ValueError(f"P.Projection(distance=...): its edge lies {r[-1]:.1f} radii of the Earth from the middle, too far for a globe to open into: let the map end nearer, reach=")
            return
        lo, hi = self.ends
        lon, lat = np.linspace(-PI, PI, 145), np.linspace(lo, hi, 91)
        x, y = np.meshgrid(lon, lat)
        a, b = self(x, y)
        far = ~np.isfinite(a) | ~np.isfinite(b) | (np.abs(a) > 20) | (np.abs(b) > 20)

        def place(k):
            i, j = np.argwhere(k)[0]
            return f"at longitude {math.degrees(x[i, j]):.0f}, latitude {math.degrees(y[i, j]):.0f}"

        if far.any():
            raise ValueError(f"P.Projection: {place(far)} (degrees) the formula goes beyond 20 radii of the Earth: say where the map ends, latitudes=(-80, 80)")
        poles = np.where(y == lo, -PI / 2, np.where(y == hi, PI / 2, y))
        far = np.any([np.abs((1 - w) * (w * b + (1 - w) * poles)) > PI / 2 + 1e-3 for w in np.linspace(0, 1, 41)], axis=0)
        if far.any():
            raise ValueError(f"P.Projection: {place(far)} (degrees) a place is drawn {b[tuple(np.argwhere(far)[0])]:.1f} radii of the Earth up, too far for a globe to open into: a radian "
                             "of the Earth is about 1 long, and latitudes= says where the map ends")
        h = 1e-5
        u, v = np.meshgrid(lon[1:-1] + .003, lat[2:-2] + .002)
        (a0, b0), (ax, bx), (ay, by) = self(u, v), self(u + h, v), self(u, v + h)
        turn = ((ax - a0) * (by - b0) - (ay - a0) * (bx - b0)) / (h * h * np.maximum(np.cos(v), .02))
        x, y = u, v
        if (turn < 1e-4).any():
            raise ValueError(f"P.Projection: {place(turn < 1e-4)} (degrees) the formula folds, or shows the Earth from within: two neighbours, one to the east and one to the north, are to be "
                             "drawn to the right and up")
        for along, slope in ((1, np.hypot(ax - a0, bx - b0)), (0, np.hypot(ay - a0, by - b0))):  # to the next place eastwards, and northwards
            wide = (lon, lat)[1 - along]
            gone = np.hypot(np.diff(a0, axis=along), np.diff(b0, axis=along))
            ends = [np.delete(slope, n, axis=along) for n in (0, -1)]
            if (torn := gone > (4 * np.maximum(*ends) / h * (wide[1] - wide[0]) + .05)).any():
                raise ValueError(f"P.Projection: {place(torn)} (degrees) the map is cut, and its parts lie apart. One without cuts inside is drawn; its edge is the meridian opposite to the middle")

    # -- its sheet
    @functools.cached_property
    def box(self) -> tuple[float, float, float, float]:
        """The sheet's left, bottom, right and top, in radii."""
        if self.about:
            r = float(self.at(self.ends[1]))
            return -r, -r, r, r
        x, y = np.meshgrid(np.linspace(-PI, PI, 73), np.linspace(*self.ends, 361))
        a, b = self(x, y)
        return float(a.min()), float(b.min()), float(a.max()), float(b.max())

    @functools.cached_property
    def centre(self) -> tuple[float, float]:
        """The place in the middle of the sheet: how far from its middle meridian, and the latitude."""
        left, low, right, top = self.box
        a, b = (left + right) / 2, (low + top) / 2
        return (0.0, 0.0) if self.about or max(abs(a), abs(b)) < 1e-6 else self.back(a, b)

    @functools.cached_property
    def straight(self) -> bool:
        """Whether its parallels are straight and evenly divided."""
        y = np.linspace(self.ends[0], self.ends[1], 25)[1:-1]
        (a, b), (c, d) = self(np.full_like(y, 1.0), y), self(np.full_like(y, 3.0), y)
        return bool(np.allclose(3 * a, c, atol=1e-6) and np.allclose(b, d, atol=1e-6))

    def back(self, a: float, b: float) -> tuple[float, float]:
        """The place whose lengths on the sheet are a and b."""
        p = np.array([held(a / 2, -PI, PI), held(b, -1.4, 1.4)], float)
        want, h = np.array([a, b]), 1e-6
        for _ in range(60):
            at = np.array(self(*p), float)
            j = np.array([(np.array(self(p[0] + h, p[1]), float) - at) / h, (np.array(self(p[0], p[1] + h), float) - at) / h]).T
            if abs(np.linalg.det(j)) < 1e-9:
                break
            step = np.linalg.solve(j, want - at)
            p = np.clip(p + np.clip(step, -.5, .5), [-PI, -1.55], [PI, 1.55])
            if np.abs(step).max() < 1e-12:
                break
        return float(p[0]), float(p[1])

    @functools.cached_property
    def start(self) -> tuple | None:
        """About where the place of a point of the sheet is, for the way back to it (`place` in earth.slang) to start from: the sheet's box, and what each of `_powers`
        counts in a polynomial of the fifth degree. None for those of ours where the way leads there from the point itself."""
        if self.about or self.name in OURS and self.name != "mercator":
            return None
        lo, hi = self.ends
        x, y = np.meshgrid(np.linspace(-PI, PI, 61) * .999, lo + (hi - lo) * np.linspace(.005, .995, 61))
        p, w = _powers(*_in(self.box, *self(x, y))).reshape(-1, 21), np.sqrt(np.cos(y) + .02).reshape(-1, 1)
        return self.box, np.linalg.lstsq(p * w, np.c_[x.ravel(), y.ravel()] * w, rcond=None)[0].round(9)

    @functools.cached_property
    def found(self) -> bool:
        """Whether the shader's eight steps lead back to a point's place, on the flat map and as the globe opens into it: `place` in earth.slang, with numpy."""
        e = 2e-3
        for w in (.6, .9, 1.0):
            lo, hi = self.ends if w == 1 else (-PI / 2, PI / 2)

            def sheet(x, y):
                a, b = self(x, held(y, *self.ends))
                return w * a + (1 - w) * x * np.cos(y), w * b + (1 - w) * y

            a, b = sheet(*np.meshgrid(np.linspace(-PI, PI, 61) * .999, lo + (hi - lo) * np.linspace(.005, .995, 61)))
            x, y = x0, y0 = held(a, -3.0, 3.0), held(b, -1.3, 1.3)
            if self.start is not None:
                x, y = (o + w * (v - o) for o, v in zip((x0, y0), self.begin(a, b)))
            best, reach = np.inf, .5
            for i in range(9):
                p, q = sheet(x, y)
                u, v = a - p, b - q
                best = np.minimum(best, np.hypot(u, v))
                s = np.where(y > 0, -e, e)
                (px, qx), (py, qy) = sheet(x + e, y), sheet(x, y + s)
                px, qx, py, qy = (px - p) / e, (qx - q) / e, (py - p) / s, (qy - q) / s
                d = px * qy - py * qx
                d = np.where(np.abs(d) > 1e-4, d, 1e-4)
                reach *= .6 if i > 3 else 1
                x, y = held(x + held((u * qy - v * py) / d, -1, 1), -PI, PI), held(y + held((v * px - u * qx) / d, -reach, reach), lo, hi)
            if (best > .02).mean() > .02:
                return False
        return True

    def begin(self, a, b) -> tuple:
        """About where the place is that lies at (a, b) on the sheet, by `start`; of a point out of the sheet, by the nearest one of its box."""
        box, c = self.start
        u, v = (held(w, -1, 1) for w in _in(box, a, b))
        at = [sum(c[n, i] * u ** p * v ** q for n, (p, q) in enumerate((p, q) for p in range(6) for q in range(6 - p))) for i in (0, 1)]
        return held(at[0], -3.1, 3.1), held(at[1], .97 * self.ends[0], .97 * self.ends[1])

    def _missed(self, a, b, x, y) -> float:
        """How far from (a, b) the shader's steps end that start at (x, y): `place` in earth.slang."""
        e, reach, (lo, hi) = 2e-3, .5, self.ends
        for i in range(8):
            s = np.where(y > 0, -e, e)
            (p, q), (px, qx), (py, qy) = self(x, y), self(x + e, y), self(x, y + s)
            u, v, px, qx, py, qy = a - p, b - q, (px - p) / e, (qx - q) / e, (py - p) / s, (qy - q) / s
            d = px * qy - py * qx
            d = np.where(np.abs(d) > 1e-4, d, 1e-4)
            reach *= .4 if i > 3 else 1
            x, y = held(x + held((u * qy - v * py) / d, -1, 1), -PI, PI), held(y + held((v * px - u * qx) / d, -reach, reach), lo, hi)
        p, q = self(x, y)
        return float(np.hypot(a - p, b - q).max())

    def away(self, r):
        """How far from the middle the place is that is drawn at the distance r."""
        c = np.linspace(0, self.ends[1], 20001)
        return np.interp(r, self.at(c), c)

    @functools.cached_property
    def larger(self) -> Callable:
        """How much larger than on the Earth it draws what lies at a latitude, or at an angle from its middle, along or across."""
        if self.about:
            c = np.linspace(0, self.ends[1], 721)
            r = self.at(c)
            most = np.maximum(np.gradient(r, c), r / np.maximum(np.sin(c), .01))
            return lambda at: np.interp(at, c, np.clip(most, 1, 60))
        y = np.linspace(-PI / 2, PI / 2, 181)
        most = np.ones_like(y)
        for x in (0.0, 1.5, PI):
            (a, b), (c, d) = self(np.full_like(y, x), y), self(np.full_like(y, x - .01), y)
            most = np.maximum(most, np.maximum(np.hypot(np.gradient(a, y), np.gradient(b, y)), np.minimum(np.hypot(a - c, b - d) / .01 / np.maximum(np.cos(y), .02), 8)))
        return lambda at: np.interp(at, y, np.minimum(most, 12))

    # -- for the graphics card
    def slang(self, name: str) -> str:
        """The formula as a function of Slang."""
        said, lines = {}, []
        for e in self._ops:
            if e.op == Op.Const:
                said[id(e)] = _number(e.value)
            elif e.op == Op.Param:
                said[id(e)] = "xy"[e.index]
            elif e.op == Op.Pow and e.args[1].op == Op.Const and float(e.args[1].value).is_integer() and abs(e.args[1].value) <= 64:  # Slang's own takes no base below 0
                n, by = int(e.args[1].value), " * ".join([said[id(e.args[0])]] * int(abs(e.args[1].value))) or "1.0"
                said[id(e)] = t = f"t{len(lines)}"
                lines.append(f"    const float {t} = {f'1.0 / ({by})' if n < 0 else by};")
            else:
                said[id(e)] = n = f"t{len(lines)}"
                lines.append(f"    const {'bool' if e.type == X.Type.Bool else 'float'} {n} = {_RULES[e.op][1].format(*(said[id(a)] for a in e.args))};")
        if self.about:
            return "\n".join([f"float {name}(float x) {{", *lines, f"    return {said[id(self._trace[0])]} * {_number(self._scale)};", "}"])
        a, b = (said[id(e)] for e in self._trace)
        out = [f"float2 {name}(float x, float y) {{", *lines, f"    return float2({a}, {b});", "}"]
        if self.start is not None:
            (left, low, right, top), c = self.start
            u, v = (f"(2.0 * p.{n} - {_number(i + j)}) / {_number(j - i)}" for n, i, j in (("x", left, right), ("y", low, top)))
            rows = [" + v * (".join(f"float2({_number(c[k, 0])}, {_number(c[k, 1])})" for k in _POWERS[i]) + ")" * (5 - i) for i in range(6)]
            out += [f"float2 {name}_start(float2 p) {{", f"    const float u = clamp({u}, -1.0, 1.0), v = clamp({v}, -1.0, 1.0);", "    float2 at = " + rows[5] + ";",
                    *(f"    at = at * u + {rows[i]};" for i in range(4, -1, -1)),
                    f"    return clamp(at, float2(-3.1, {_number(.97 * self.ends[0])}), float2(3.1, {_number(.97 * self.ends[1])}));", "}"]
        return "\n".join(out)


def module(names) -> str:
    """The Slang of several flat maps, `charts.slang`, which `shader/earth.slang` reads: each has its share in one of eight slots."""
    maps = [MAPS[n] for n in names]
    for p in maps:
        if not p.about and p.name not in OURS and not p.found:
            raise ValueError(f"{p!r}: a picture or numbers under its borders, and relief=, need the way back from a point of the map to its place on the Earth, and for this formula it isn't "
                             "found everywhere. The map is drawn without them, or with latitudes= nearer to its middle")
    slot = [f"{'ab'[i // 4]}.{'xyzw'[i % 4]}" for i in range(len(maps))]
    given = "float4 a, float4 b"
    sheets, points = [(i, p) for i, p in enumerate(maps) if not p.about], [(i, p) for i, p in enumerate(maps) if p.about]
    out = ["// Written by palladion/maps/charts.py from the formulas of the flat maps that a film shows.", *(p.slang(f"chart{i}") for i, p in enumerate(maps))]
    out += [f"float charts_all({given}) {{ return dot(a, float4(1.0)) + dot(b, float4(1.0)); }}",
            f"float2 charts_at({given}, float2 q) {{", "    float2 at = float2(0.0);",
            *(f"    if ({slot[i]} > 0.0) at += {slot[i]} * chart{i}(q.x, clamp(q.y, {_number(p.ends[0])}, {_number(p.ends[1])}));" for i, p in sheets), "    return at;", "}",
            f"float2 charts_ends({given}) {{",
            *(f"    if ({slot[i]} > 0.999) return float2({_number(p.ends[0])}, {_number(p.ends[1])});" for i, p in sheets), f"    return float2({_number(-PI / 2)}, {_number(PI / 2)});", "}",
            f"float2 charts_start({given}, float2 p) {{", "    const float2 own = clamp(p, float2(-3.0, -1.3), float2(3.0, 1.3));", "    float2 at = own;",
            *(f"    if ({slot[i]} > 0.0) at += {slot[i]} * (chart{i}_start(p) - own);" for i, p in sheets if p.start is not None), "    return at;", "}",
            f"float charts_away({given}, float c) {{", "    float r = 0.0;",
            *(f"    if ({slot[i]} > 0.0) r += {slot[i]} * chart{i}(min(c, {_number(p.ends[1])}));" for i, p in points), "    return r;", "}",
            f"float charts_reach({given}) {{", "    float less = 0.0;",
            *(f"    less += {_number(PI - p.ends[1])} * {slot[i]};" for i, p in points if p.ends[1] < PI - 1e-9),
            f"    return {_number(PI)} - less * min(3.0, 1.0 / max(charts_all(a, b), 1e-6));", "}", ""]
    return "\n".join(out)


def _in(box, a, b) -> tuple:
    """A point of the sheet from -1 to 1 along each side of its box."""
    left, low, right, top = box
    return (2 * a - left - right) / (right - left), (2 * b - low - top) / (top - low)


def _powers(u, v) -> np.ndarray:
    """The products of powers of u and v up to the fifth degree together, those of u's first power after those without it."""
    return np.stack([u ** i * v ** j for i in range(6) for j in range(6 - i)], axis=-1)


#: Which of them have each power of u, by the power of v.
_POWERS = [list(range(6 * i - i * (i - 1) // 2, 6 * (i + 1) - i * (i + 1) // 2)) for i in range(6)]
MAPS: dict[str, Projection] = {}
_COUNT = itertools.count(1)


def _in_order(roots) -> list:
    """The nodes of a formula, each after what it reads."""
    out, seen, stack = [], set(), [(r, False) for r in reversed(roots)]
    while stack:
        e, done = stack.pop()
        if done:
            out.append(e)
        elif id(e) not in seen:
            seen.add(id(e))
            if e.op not in _RULES and e.op not in (Op.Const, Op.Param):
                what = {Op.Loop: "a loop of X's: write it out with Python's `for`", Op.LoopResult: "a loop of X's: write it out with Python's `for`"}.get(e.op, "something that changes in time, or a table")
                raise ValueError(f"P.Projection: the formula reads {what}")
            stack.append((e, True))
            stack += [(a, False) for a in reversed(e.args)]
    return out


def _number(v: float) -> str:
    if not math.isfinite(v):
        raise ValueError(f"P.Projection: the formula has {v} in it")
    s = f"{v:.9g}"
    return f"({s if any(c in s for c in '.e') else s + '.0'})"


def _truth(f):
    return lambda *a: f(*(np.asarray(v) != 0 for v in a))


#: What each operation is with numpy and in Slang.
_RULES = {
    Op.Add: (np.add, "{0} + {1}"), Op.Sub: (np.subtract, "{0} - {1}"), Op.Mul: (np.multiply, "{0} * {1}"), Op.Div: (np.true_divide, "{0} / {1}"),
    Op.Neg: (np.negative, "-{0}"), Op.Sqrt: (np.sqrt, "sqrt(max({0}, 0.0))"), Op.Abs: (np.abs, "abs({0})"), Op.Floor: (np.floor, "floor({0})"), Op.Ceil: (np.ceil, "ceil({0})"),
    Op.Min: (np.minimum, "min({0}, {1})"), Op.Max: (np.maximum, "max({0}, {1})"), Op.Mod: (np.mod, "{0} - {1} * floor({0} / {1})"),
    Op.Pow: (np.power, "pow(max({0}, 0.0), {1})"), Op.Sin: (np.sin, "sin({0})"), Op.Cos: (np.cos, "cos({0})"), Op.Tan: (np.tan, "tan({0})"),
    Op.Asin: (np.arcsin, "asin(clamp({0}, -1.0, 1.0))"), Op.Acos: (np.arccos, "acos(clamp({0}, -1.0, 1.0))"), Op.Atan: (np.arctan, "atan({0})"), Op.Atan2: (np.arctan2, "atan2({0}, {1})"),
    Op.Sinh: (np.sinh, "sinh({0})"), Op.Cosh: (np.cosh, "cosh({0})"), Op.Tanh: (np.tanh, "tanh({0})"), Op.Exp: (np.exp, "exp({0})"), Op.Log: (np.log, "log(max({0}, 1e-30))"),
    Op.Lt: (np.less, "{0} < {1}"), Op.Le: (np.less_equal, "{0} <= {1}"), Op.Eq: (np.equal, "{0} == {1}"), Op.Not: (_truth(np.logical_not), "!{0}"),
    Op.And: (_truth(np.logical_and), "{0} && {1}"), Op.Or: (_truth(np.logical_or), "{0} || {1}"), Op.Select: (lambda c, a, b: np.where(np.asarray(c) != 0, a, b), "{0} ? {1} : {2}"),
}


def where(c, a, b):
    return X.where(c, a, b) if any(isinstance(v, Expr) for v in (c, a, b)) else np.where(c, a, b)


def most(a, b):
    return X.maximum(a, b) if isinstance(a, Expr) or isinstance(b, Expr) else np.maximum(a, b)


def least(a, b):
    return X.minimum(a, b) if isinstance(a, Expr) or isinstance(b, Expr) else np.minimum(a, b)


def held(v, lo, hi):
    return least(most(v, lo), hi)


# -- ours ----------------------------------------------------------------------------------------------------------------

def _equal_earth(x, y):  # Savric, Patterson and Jenny, 2018
    t = np.arcsin(.8660254037844386 * np.sin(y))
    t2 = t * t
    t6 = t2 * t2 * t2
    slope = 1.340264 + 3 * -.081106 * t2 + t6 * (7 * .000893 + 9 * .003796 * t2)
    return x * np.cos(t) / (.8660254037844386 * slope), t * (1.340264 + -.081106 * t2 + t6 * (.000893 + .003796 * t2))


def _natural_earth(x, y):  # Patterson; the polynomial of Savric and others, 2011
    q = y * y
    s = q * q
    return (x * (.8707 - .131979 * q + s * (-.013791 + s * (.003971 * q - .001529 * s))),
            y * (1.007226 + q * (.015085 + s * (-.044475 + .028874 * q - .005916 * s))))


def _winkel_tripel(x, y):
    c = np.cos(y)
    d = np.arccos(held(c * np.cos(x / 2), -1, 1))
    n = where(d > 1e-3, d / most(np.sin(d), 1e-6), 1 + d * d / 6)
    return (x * (2 / PI) + 2 * c * np.sin(x / 2) * n) / 2, (y + np.sin(y) * n) / 2


def _mollweide(x, y):
    """Its angle has no closed form: three steps of Newton's from a start that is right at the equator and the poles."""
    s = PI * np.sin(y)
    q = abs(y) * (2 / PI)
    t = y * (.7854 + q * q * (-.05 + .2646 * q))
    for _ in range(3):
        t = t - (2 * t + np.sin(2 * t) - s) / most(2 + 2 * np.cos(2 * t), 1e-3)
    return x * (2 * math.sqrt(2) / PI) * np.cos(t), math.sqrt(2) * np.sin(t)


def _robinson(x, y):  # Canters and Decleir's polynomial, 1989, of Robinson's table
    q = y * y
    return x * (.8507 + q * (-.1450 - .0104 * q)), y * (.9642 + q * (-.0013 - .0129 * q))


for _said, _f in {"equal earth": _equal_earth, "natural earth": _natural_earth, "winkel tripel": _winkel_tripel, "mollweide": _mollweide, "robinson": _robinson,
                  "gall peters": lambda x, y: (x * math.sqrt(.5), np.sin(y) * math.sqrt(2)), "sinusoidal": lambda x, y: (x * np.cos(y), y),
                  "equirectangular": lambda x, y: (x, y), "miller": lambda x, y: (x, 1.25 * np.log(np.tan(PI / 4 + .4 * y)))}.items():
    Projection(_f, _name=_said)
#: Mercator's goes on without an end: this is past the northernmost land, and nearer the poles it shows nothing but its own stretching.
Projection(lambda x, y: (x, np.log(np.tan(PI / 4 + y / 2))), latitudes=(-83.7, 83.7), _name="mercator")
Projection(distance=lambda c: c + 0.0, _name="azimuthal equidistant")
Projection(distance=lambda c: 2 * np.sin(c / 2), _name="azimuthal equal area")
Projection(distance=lambda c: 2 * np.tan(c / 2), reach=math.radians(130), _name="stereographic")
Projection(distance=np.tan, reach=math.radians(70), _name="gnomonic")

OURS = tuple(MAPS)  # by the names they have in a script
#: Those that a cut along a meridian lays flat.
SHEETS = [n for n, p in MAPS.items() if not p.about]


__all__ = ["Projection"]
