"""Read the SVG page dvisvgm writes for an external equation (C3 V6 M5), with no TeX.

The page is the one `engine="tex"` locks as a blob, written with `dvisvgm --no-fonts
--no-styles --exact-bbox --precision=6`: glyph paths in `<defs>`, then the page as nested
`<g id=...>` groups (Manim's part groups among them) holding `<use>` of a glyph at a
position and `<rect>` rules. `decode` turns it into outlines in paint order, in SVG big
points with y up (SVG's y negated), unscaled and uncentred, each with the exact bounds of
its ink. Anything else that would draw, or change what is drawn (a transform, a colour, a
stroke, text, an image, a path drawn on the page itself, a reference outside the file),
raises ValueError naming it rather than being dropped, so a page this reader accepts
loses no ink.

The path syntax is the one K3's `rust/palladion_typeset/fonts/make_cm_outlines.py`
(`svg_path`) reads from dvisvgm, with its closing rule: each subpath ends in Close,
written or not."""

from __future__ import annotations

import math
import re
import xml.etree.ElementTree as ET
from dataclasses import dataclass

from palladion.ir.schema_fb import PathVerb

__all__ = ["Outline", "decode"]

_SVG = "{http://www.w3.org/2000/svg}"
_XLINK_HREF = "{http://www.w3.org/1999/xlink}href"
_MOVE, _LINE, _QUAD, _CUBIC, _CLOSE = (PathVerb.MoveTo, PathVerb.LineTo, PathVerb.QuadTo, PathVerb.CubicTo,
                                       PathVerb.Close)
# a command letter or a number as dvisvgm writes one (no exponent), with its separators
_TOKEN = re.compile(r"[\s,]*(?:([A-Za-z])|([-+]?(?:\d+\.?\d*|\.\d+)))[\s,]*")
_ARITY = {"M": 2, "L": 2, "H": 1, "V": 1, "C": 6, "S": 4, "Q": 4, "T": 2}

Point = tuple[float, float]


@dataclass(frozen=True)
class Outline:
    """One drawn item of the page: a glyph's `<use>` or a `<rect>` rule.

    `verbs` are PathVerb values and `points` their points, in page coordinates (SVG big
    points, y up). `ink` is (x0, y0, x1, y1), the exact extrema of the curves, or None for
    a glyph whose path is empty. `origin` is the `<use>`'s position, or the rule's SVG
    (x, y) corner, y up. `groups` are the ids of the enclosing `<g>`s, outermost first
    (a `<g>` with no id is not named)."""

    verbs: tuple[int, ...]
    points: tuple[Point, ...]
    ink: tuple[float, float, float, float] | None
    origin: Point
    groups: tuple[str, ...]
    rule: bool


def decode(data: bytes) -> tuple[Outline, ...]:
    """The page's outlines in document (paint) order; ValueError on content it cannot read
    without losing or changing ink."""
    if b"<!DOCTYPE" in data or b"<!ENTITY" in data:
        raise ValueError("dvisvgm page: a DOCTYPE or ENTITY declaration is not accepted (no external references)")
    try:
        root = ET.fromstring(data)
    except ET.ParseError as e:
        raise ValueError(f"dvisvgm page: not well-formed XML ({e})") from None
    if root.tag != _SVG + "svg":
        raise ValueError(f"dvisvgm page: root element is {root.tag!r}, not an SVG <svg>")
    _attributes(root, {"version", "width", "height", "viewBox"})
    glyphs: dict[str, str] = {}
    for defs in root.iter(_SVG + "defs"):
        _attributes(defs, set())
        for el in defs:
            if el.tag != _SVG + "path":
                raise ValueError(f"dvisvgm page: <{_name(el)}> in <defs> is not supported (only glyph <path>s)")
            _attributes(el, {"id", "d"})
            gid = el.get("id")
            if not gid or gid in glyphs:
                raise ValueError(f"dvisvgm page: glyph path id {gid!r} missing or repeated")
            glyphs[gid] = el.get("d", "")
    paths: dict[str, tuple[tuple[int, ...], tuple[Point, ...]]] = {}
    out: list[Outline] = []

    def walk(parent: ET.Element, groups: tuple[str, ...]) -> None:
        for el in parent:
            tag = _name(el)
            _no_text(el)
            if el.tag == _SVG + "defs" and parent is root:
                continue
            if el.tag == _SVG + "g":
                _attributes(el, {"id"})
                walk(el, groups + ((el.get("id"),) if el.get("id") else ()))
            elif el.tag == _SVG + "use":
                _attributes(el, {"x", "y", "href", _XLINK_HREF})
                href = el.get(_XLINK_HREF, el.get("href", ""))
                if not href.startswith("#") or href[1:] not in glyphs:
                    raise ValueError(f"dvisvgm page: <use> of {href!r}, which is no glyph path of this file's <defs>")
                gid = href[1:]
                if gid not in paths:
                    paths[gid] = _path(glyphs[gid], gid)
                verbs, local = paths[gid]
                x, y = _number(el, "x"), _number(el, "y")
                points = tuple((px + x, 0.0 - (py + y)) for px, py in local)
                out.append(Outline(verbs, points, _ink(verbs, points), (x, 0.0 - y), groups, False))
            elif el.tag == _SVG + "rect":
                _attributes(el, {"x", "y", "width", "height"})
                x, y, w, h = (_number(el, k) for k in ("x", "y", "width", "height"))
                points = ((x, 0.0 - y), (x + w, 0.0 - y), (x + w, 0.0 - (y + h)), (x, 0.0 - (y + h)))
                verbs = (_MOVE, _LINE, _LINE, _LINE, _CLOSE)
                out.append(Outline(verbs, points, _ink(verbs, points), (x, 0.0 - y), groups, True))
            else:
                raise ValueError(f"dvisvgm page: <{tag}> on the page is not supported "
                                 "(only <g id>, <use> of a glyph and <rect> rules)")

    walk(root, ())
    return tuple(out)


def _name(el: ET.Element) -> str:
    return el.tag.removeprefix(_SVG)


def _attributes(el: ET.Element, allowed: set[str]) -> None:
    extra = sorted(set(el.attrib) - allowed)
    if extra:
        names = ", ".join(a.replace(_XLINK_HREF, "xlink:href") for a in extra)
        raise ValueError(f"dvisvgm page: attribute {names} on <{_name(el)}> is not supported "
                         "(expected dvisvgm --no-fonts --no-styles output with no colour or transform)")


def _no_text(el: ET.Element) -> None:
    if (el.text or "").strip():
        raise ValueError(f"dvisvgm page: text content in <{_name(el)}> is not supported")


def _number(el: ET.Element, key: str) -> float:
    raw = el.get(key, "0")
    try:
        return float(raw)
    except ValueError:
        raise ValueError(f"dvisvgm page: {key}={raw!r} on <{_name(el)}> is not a number") from None


def _path(d: str, gid: str) -> tuple[tuple[int, ...], tuple[Point, ...]]:
    """Absolute (verbs, points) of a glyph path, SVG y down (K3's `svg_path`, with Q and T,
    and checked: an unread character, a relative or unknown command, a missing number, a
    drawing command before M or after Z raise)."""
    toks: list[tuple[int, str | float]] = []
    pos = 0
    while pos < len(d):
        m = _TOKEN.match(d, pos)
        if not m or m.end() == pos:
            raise ValueError(f"glyph path {gid}: cannot read {d[pos:pos + 16]!r}")
        toks.append((pos, m.group(1)) if m.group(1) else (pos, float(m.group(2))))
        pos = m.end()

    def where(at: int) -> str:
        return f"glyph path {gid} at {d[at:at + 16]!r}"

    verbs: list[int] = []
    pts: list[Point] = []
    cur = start = (0.0, 0.0)
    prev_cubic = prev_quad = None
    cmd = None
    i = 0
    while i < len(toks):
        at, tok = toks[i]
        if isinstance(tok, str):
            if tok.islower():
                raise ValueError(f"{where(at)}: relative command {tok!r} is not supported (dvisvgm --relative)")
            if tok != "Z" and tok not in _ARITY:
                raise ValueError(f"{where(at)}: unsupported path command {tok!r}")
            cmd = tok
            i += 1
            if cmd == "Z":
                if not verbs or verbs[-1] == _CLOSE:
                    raise ValueError(f"{where(at)}: Z with no open subpath")
                verbs.append(_CLOSE)
                cur, prev_cubic, prev_quad = start, None, None
                continue
        elif cmd is None or cmd == "Z":
            raise ValueError(f"{where(at)}: number {'before M' if cmd is None else 'after Z'} with no command")
        if cmd != "M" and (not verbs or verbs[-1] == _CLOSE):
            raise ValueError(f"{where(at)}: drawing command {cmd!r} {'before M' if not verbs else 'after Z'}")
        n = _ARITY[cmd]
        args = toks[i:i + n]
        if len(args) < n or any(isinstance(t, str) for _, t in args):
            raise ValueError(f"{where(at)}: path command {cmd!r} needs {n} numbers")
        v = [float(t) for _, t in args]
        i += n
        if cmd == "M":
            if verbs and verbs[-1] != _CLOSE:
                verbs.append(_CLOSE)
            verbs.append(_MOVE)
            cur = start = (v[0], v[1])
            pts.append(cur)
            prev_cubic = prev_quad = None
            cmd = "L"  # numbers after M's pair are lines
        elif cmd in "LHV":
            cur = (v[0], v[1]) if cmd == "L" else (v[0], cur[1]) if cmd == "H" else (cur[0], v[0])
            verbs.append(_LINE)
            pts.append(cur)
            prev_cubic = prev_quad = None
        elif cmd in "CS":
            if cmd == "S":
                c1 = (2 * cur[0] - prev_cubic[0], 2 * cur[1] - prev_cubic[1]) if prev_cubic else cur
                c2, end = (v[0], v[1]), (v[2], v[3])
            else:
                c1, c2, end = (v[0], v[1]), (v[2], v[3]), (v[4], v[5])
            verbs.append(_CUBIC)
            pts += [c1, c2, end]
            prev_cubic, prev_quad, cur = c2, None, end
        else:
            if cmd == "T":
                c = (2 * cur[0] - prev_quad[0], 2 * cur[1] - prev_quad[1]) if prev_quad else cur
                end = (v[0], v[1])
            else:
                c, end = (v[0], v[1]), (v[2], v[3])
            verbs.append(_QUAD)
            pts += [c, end]
            prev_quad, prev_cubic, cur = c, None, end
    if verbs and verbs[-1] != _CLOSE:
        verbs.append(_CLOSE)
    return tuple(verbs), tuple(pts)


def _ink(verbs: tuple[int, ...], points: tuple[Point, ...]) -> tuple[float, float, float, float] | None:
    """Exact bounds of the drawn curves: on-curve points plus each curve's interior extrema."""
    if not points:
        return None
    xs: list[float] = []
    ys: list[float] = []
    k = 0
    cur = points[0]
    for verb in verbs:
        if verb in (_MOVE, _LINE):
            cur = points[k]
            k += 1
            xs.append(cur[0])
            ys.append(cur[1])
        elif verb == _QUAD:
            c, end = points[k], points[k + 1]
            k += 2
            for axis, acc in ((0, xs), (1, ys)):
                p0, p1, p2 = cur[axis], c[axis], end[axis]
                den = p0 - 2 * p1 + p2
                if den != 0:
                    t = (p0 - p1) / den
                    if 0 < t < 1:
                        acc.append((1 - t) ** 2 * p0 + 2 * (1 - t) * t * p1 + t * t * p2)
            cur = end
            xs.append(cur[0])
            ys.append(cur[1])
        elif verb == _CUBIC:
            c1, c2, end = points[k], points[k + 1], points[k + 2]
            k += 3
            for axis, acc in ((0, xs), (1, ys)):
                p0, p1, p2, p3 = cur[axis], c1[axis], c2[axis], end[axis]
                acc.extend(_cubic_extrema(p0, p1, p2, p3))
            cur = end
            xs.append(cur[0])
            ys.append(cur[1])
    return (min(xs), min(ys), max(xs), max(ys))


def _cubic_extrema(p0: float, p1: float, p2: float, p3: float) -> list[float]:
    """Values of a cubic Bezier coordinate where its derivative vanishes inside (0, 1)."""
    # B'(t)/3 = a t^2 + b t + c
    a = -p0 + 3 * p1 - 3 * p2 + p3
    b = 2 * (p0 - 2 * p1 + p2)
    c = p1 - p0
    roots: list[float] = []
    if abs(a) < 1e-12 * (abs(b) + abs(c) + 1e-300):
        if b != 0:
            roots.append(-c / b)
    else:
        disc = b * b - 4 * a * c
        if disc >= 0:
            s = math.sqrt(disc)
            q = -0.5 * (b + math.copysign(s, b))  # the stable pair of quadratic roots
            if q != 0:
                roots += [q / a, c / q]
            else:
                roots.append(-b / (2 * a))
    out = []
    for t in roots:
        if 0 < t < 1:
            u = 1 - t
            out.append(u * u * u * p0 + 3 * u * u * t * p1 + 3 * u * t * t * p2 + t * t * t * p3)
    return out
