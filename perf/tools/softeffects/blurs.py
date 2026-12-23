"""Every Gaussian blur of an SVG file: what goes into it, its width, and its place on a 1080p frame.

    python3 blurs.py count FILE...            what the pictures need (colour or alpha, widths, uneven maps)
    python3 blurs.py fixtures OUT             OUT/fixtures.blurs, drawn for this study
    python3 blurs.py export OUT FILE...       OUT/<stem>.blurs, the shapes that pld-soft-effects reads

Read as far as this study needs it: paths and basic shapes, <use>, transforms, presentation attributes and style,
solid colours and gradients. Clips inside a blurred group, dashes, markers and text are left out; `count` says how often.
"""
import collections, math, re, sys
import xml.etree.ElementTree as ET
from pathlib import Path

import numpy as np
from fontTools.pens.recordingPen import RecordingPen
from fontTools.svgLib.path import parse_path
from shapely.geometry import LineString, Point, Polygon
from shapely.ops import unary_union

XL = "{http://www.w3.org/1999/xlink}href"
NUM = re.compile(r"[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?")
NAMED = dict(black="#000", white="#fff", red="#f00", blue="#00f", green="#008000", none="none", gray="#808080", yellow="#ff0", orange="#ffa500", brown="#a52a2a", silver="#c0c0c0", navy="#000080")
INHERIT = ("fill", "stroke", "fill-opacity", "stroke-opacity", "stroke-width", "fill-rule", "stroke-linecap", "stroke-linejoin", "color",
           "color-interpolation-filters", "display", "visibility", "stop-color")


def tag(e): return e.tag.rsplit("}", 1)[-1] if isinstance(e.tag, str) else ""
def nums(s): return [float(v) for v in NUM.findall(s or "")]
def num(s, d=0.0):
    v = NUM.match((s or "").strip())
    if not v: return d
    return float(v[0]) / (100 if s.strip().endswith("%") else 1)


def mat(a=1, b=0, c=0, d=1, e=0, f=0): return np.array([[a, c, e], [b, d, f], [0, 0, 1]], float)
def transform(s):
    m = mat()
    for name, args in re.findall(r"(\w+)\s*\(([^)]*)\)", s or ""):
        v = nums(args)
        if name == "matrix": t = mat(*v)
        elif name == "translate": t = mat(e=v[0], f=v[1] if len(v) > 1 else 0)
        elif name == "scale": t = mat(a=v[0], d=v[1] if len(v) > 1 else v[0])
        elif name == "rotate":
            c, s_ = math.cos(math.radians(v[0])), math.sin(math.radians(v[0])); t = mat(c, s_, -s_, c)
            if len(v) == 3: t = mat(e=v[1], f=v[2]) @ t @ mat(e=-v[1], f=-v[2])
        elif name == "skewX": t = mat(c=math.tan(math.radians(v[0])))
        elif name == "skewY": t = mat(b=math.tan(math.radians(v[0])))
        else: raise ValueError(name)
        m = m @ t
    return m


def colour(s, cur="#000"):
    s = s.strip()
    if s in ("currentColor", "context-fill"): s = cur
    s = NAMED.get(s, s)
    if s.startswith("#"):
        h = s[1:]; h = "".join(c * 2 for c in h) if len(h) in (3, 4) else h
        return tuple(int(h[i:i + 2], 16) / 255 for i in (0, 2, 4))
    if s.startswith("rgb"):
        v = nums(s); return tuple(x / (100 if "%" in s else 255) for x in v[:3])
    return (0.0, 0.0, 0.0)


class File:
    def __init__(self, path):
        self.root = ET.parse(path).getroot(); self.ids = {}; self.skipped = collections.Counter()
        for e in self.root.iter():
            if e.get("id"): self.ids.setdefault(e.get("id"), e)
        self.css = {}
        for e in self.root.iter():
            if tag(e) == "style":
                for sel, body in re.findall(r"([^{}]+)\{([^}]*)\}", e.text or ""):
                    for s in sel.split(","): self.css.setdefault(s.strip(), {}).update(self.decl(body))
        vb = nums(self.root.get("viewBox"))
        if len(vb) != 4: vb = [0, 0, num(self.root.get("width"), 100), num(self.root.get("height"), 100)]
        k = min(1920 / vb[2], 1080 / vb[3])
        self.view = mat(k, 0, 0, k, 960 - k * (vb[0] + vb[2] / 2), 540 - k * (vb[1] + vb[3] / 2)); self.blurs = []

    @staticmethod
    def decl(s): return {k.strip(): v.strip().replace("!important", "") for k, _, v in (p.partition(":") for p in (s or "").split(";")) if v}
    def props(self, e):
        p = {k: v for k, v in e.attrib.items()}
        for c in (e.get("class") or "").split(): p.update(self.css.get("." + c, {}))
        p.update(self.decl(e.get("style"))); return p
    def ref(self, s):
        m = re.search(r"#([^)\"']+)", s or ""); return self.ids.get(m[1].strip()) if m else None

    # ---- the tree
    def walk(self):
        self.visit(self.root, self.view, {}, 0, False); return self.blurs
    def child_style(self, p, inh): return {**inh, **{k: p[k] for k in INHERIT if k in p and p[k] != "inherit"}}
    def visit(self, e, m, inh, depth, clipped):
        t = tag(e)
        if t not in ("svg", "g", "a", "switch", "use", "path", "rect", "circle", "ellipse", "line", "polyline", "polygon", "symbol", "image", "foreignObject"): return
        p = self.props(e); st = self.child_style(p, inh)
        if st.get("display") == "none": return
        m = m @ transform(p.get("transform")); f = self.ref(p.get("filter")) if p.get("filter", "none") != "none" else None
        clipped = clipped or p.get("clip-path", "none") != "none"
        if f is not None: self.filtered(e, f, m, inh, depth, clipped); depth += 1
        for c, mc in self.kids(e, m): self.visit(c, mc, st, depth, clipped)
    def kids(self, e, m):
        if tag(e) == "use":
            q = self.ref(e.get("href") or e.get(XL))
            if q is not None:
                mc = m @ mat(e=num(e.get("x")), f=num(e.get("y")))
                if tag(q) == "symbol":
                    vb = nums(q.get("viewBox")); w, h = num(e.get("width"), 0), num(e.get("height"), 0)
                    if len(vb) == 4 and w and h:
                        k = min(w / vb[2], h / vb[3]); mc = mc @ mat(k, 0, 0, k, w / 2 - k * (vb[0] + vb[2] / 2), h / 2 - k * (vb[1] + vb[3] / 2))
                yield q, mc
            return
        if tag(e) in ("svg", "g", "a", "switch", "symbol"): yield from ((c, m) for c in e)

    # ---- a filter: each Gaussian in it, with the kind of its input
    def filtered(self, e, f, m, inh, depth, clipped):
        while True:
            q = self.ref(f.get("href") or f.get(XL))
            if q is None or len(f): break
            f = q
        draws = None; res = {"SourceGraphic": "colour", "SourceAlpha": "alpha"}; prev = "colour"; p0 = self.props(f)
        for q in f:
            t = tag(q)
            if not t.startswith("fe"): continue
            a = res.get(q.get("in"), prev if q.get("in") is None else "colour")
            if t == "feGaussianBlur":
                s = nums(q.get("stdDeviation")) or [0]; sx, sy = s[0], s[-1]
                if sx > 0 or sy > 0:
                    if draws is None: draws = []; self.leaves(e, mat(), inh, 1.0, draws, True)
                    light = self.props(q).get("color-interpolation-filters", self.props(e).get("color-interpolation-filters", p0.get("color-interpolation-filters", "linearRGB")))
                    self.blurs.append(dict(name=e.get("data-name") or e.get("id") or tag(e), sx=sx, sy=sy, m=m, input=a, draws=draws, depth=depth,
                                           clipped=clipped, light="srgb" if light == "sRGB" else "linear", group=tag(e) in ("g", "use", "svg")))
                out = a
            elif t == "feFlood": out = "flat"
            elif t == "feColorMatrix":
                v = nums(q.get("values")); out = "alpha" if len(v) == 20 and all(v[r * 5 + c] == 0 for r in range(3) for c in range(4)) else a
            elif t in ("feComposite", "feBlend"):
                b = res.get(q.get("in2"), "colour"); op = q.get("operator", "over")
                out = a if op in ("in", "out") else ("alpha" if a == b == "alpha" else "colour")
                if a == "flat" and op in ("in", "out"): out = "alpha"
            elif t in ("feOffset", "feComponentTransfer", "feMorphology"): out = a
            else: out = "colour"
            prev = out
            if q.get("result"): res[q.get("result")] = out

    # ---- the content: solid or gradient draws in the group's own space
    def leaves(self, e, m, inh, op, out, top=False):
        t = tag(e); p = self.props(e); st = self.child_style(p, inh)
        if st.get("display") == "none" or st.get("visibility") == "hidden": return
        if not top:
            m = m @ transform(p.get("transform"))
            if p.get("filter", "none") != "none": self.skipped["a blur inside a blurred group"] += 1
        if p.get("clip-path", "none") != "none" and not top: self.skipped["a clip inside a blurred group"] += 1
        if p.get("mask", "none") != "none" and not top: self.skipped["a mask inside a blurred group"] += 1
        if not top: op *= num(p.get("opacity"), 1.0)
        if t in ("image", "foreignObject", "text"): self.skipped[t] += 1; return
        g = self.shape(e, t)
        if g is not None: self.paint(g, st, p, m, op, out)
        else:
            for c, mc in self.kids(e, m): self.leaves(c, mc, st, op, out)
    def shape(self, e, t):
        v = lambda k, d=0.0: num(e.get(k), d)
        if t == "path": pen = RecordingPen(); parse_path(e.get("d") or "", pen); return pen.value
        if t in ("polyline", "polygon", "line"):
            q = nums(e.get("points")) if t != "line" else [v("x1"), v("y1"), v("x2"), v("y2")]
            q = list(zip(q[::2], q[1::2])); return [("moveTo", (q[0],))] + [("lineTo", (c,)) for c in q[1:]] + ([("closePath", ())] if t == "polygon" else [("endPath", ())]) if q else []
        if t == "rect":
            x, y, w, h = v("x"), v("y"), v("width"), v("height"); rx = v("rx", v("ry")); ry = v("ry", rx); rx, ry = min(rx, w / 2), min(ry, h / 2)
            if w <= 0 or h <= 0: return []
            d = f"M{x+rx} {y}H{x+w-rx}" + (f"A{rx} {ry} 0 0 1 {x+w} {y+ry}" if rx else "") + f"V{y+h-ry}" + (f"A{rx} {ry} 0 0 1 {x+w-rx} {y+h}" if rx else "") + f"H{x+rx}" + (f"A{rx} {ry} 0 0 1 {x} {y+h-ry}" if rx else "") + f"V{y+ry}" + (f"A{rx} {ry} 0 0 1 {x+rx} {y}" if rx else "") + "Z"
        elif t in ("circle", "ellipse"):
            x, y = v("cx"), v("cy"); rx = v("r") if t == "circle" else v("rx"); ry = v("r") if t == "circle" else v("ry")
            if rx <= 0 or ry <= 0: return []
            d = f"M{x-rx} {y}A{rx} {ry} 0 1 1 {x+rx} {y}A{rx} {ry} 0 1 1 {x-rx} {y}Z"
        else: return None
        pen = RecordingPen(); parse_path(d, pen); return pen.value

    def paint(self, g, st, p, m, op, out):
        if not g: return
        def server(s, o):
            if s.strip().startswith("url"):
                q = self.ref(s)
                if q is None or tag(q) not in ("linearGradient", "radialGradient"): self.skipped["a pattern"] += 1; return None
                return self.gradient(q, g, m, o)
            c = colour(s, st.get("color", "#000")); return ("solid", c, o)
        fill, stroke = st.get("fill", "#000"), st.get("stroke", "none")
        if fill != "none":
            o = op * num(st.get("fill-opacity"), 1.0); s = server(fill, o)
            if s and o > 0: out.append((1 if st.get("fill-rule") == "evenodd" else 0, s, path_of(g, m)))
        w = num(st.get("stroke-width"), 1.0)
        if stroke != "none" and w > 0:
            o = op * num(st.get("stroke-opacity"), 1.0); s = server(stroke, o)
            if s and o > 0:
                if p.get("stroke-dasharray", "none") != "none": self.skipped["dashes"] += 1
                out.append((0, s, outline(g, m, w, st.get("stroke-linecap", "butt"), st.get("stroke-linejoin", "miter"))))
    def gradient(self, q, g, m, o):
        chain = [q]
        while len(chain) < 9:
            n = self.ref(chain[-1].get("href") or chain[-1].get(XL))
            if n is None: break
            chain.append(n)
        get = lambda k, d=None: next((c.get(k) for c in chain if c.get(k) is not None), d)
        stops = []
        for c in chain:
            for s in c:
                if tag(s) == "stop": sp = self.props(s); stops.append((num(sp.get("offset")), colour(sp.get("stop-color", "#000")), num(sp.get("stop-opacity"), 1.0) * o))
            if stops: break
        if not stops: return None
        gm = transform(get("gradientTransform"))
        if get("gradientUnits", "objectBoundingBox") != "userSpaceOnUse":
            pts = np.array([c for _, a in g for c in a]); lo, hi = pts.min(0), pts.max(0); d = np.maximum(hi - lo, 1e-6); gm = mat(d[0], 0, 0, d[1], *lo) @ gm; unit = True
        else: unit = False
        try: inv = np.linalg.inv(m @ gm)
        except np.linalg.LinAlgError: return None
        if tag(q) == "linearGradient":
            x1, y1, x2, y2 = (num(get(k), d) for k, d in (("x1", 0), ("y1", 0), ("x2", 1 if unit else 1920), ("y2", 0))); L = (x2 - x1) ** 2 + (y2 - y1) ** 2
            if L == 0: return ("solid", stops[-1][1], stops[-1][2])
            t = np.array([[x2 - x1, y2 - y1, -(x1 * (x2 - x1) + y1 * (y2 - y1))]]) / L @ inv
            return ("linear", tuple(t[0]), stops)
        c = [num(get(k), .5) for k in ("cx", "cy", "r")]; fx, fy = num(get("fx"), c[0]), num(get("fy"), c[1])
        return ("radial", (*inv[0], *inv[1], *c, fx, fy), stops)


def path_of(g, m):
    out = []; ap = lambda c: (m[0, 0] * c[0] + m[0, 1] * c[1] + m[0, 2], m[1, 0] * c[0] + m[1, 1] * c[1] + m[1, 2]); cur = None
    for op, a in g:
        if op == "moveTo": out.append(("M", [ap(a[0])]))
        elif op == "lineTo": out.append(("L", [ap(a[0])]))
        elif op == "curveTo": out.append(("C", [ap(c) for c in a]))
        elif op == "qCurveTo":
            c = list(a)
            for i in range(len(c) - 1):
                e = c[-1] if i == len(c) - 2 else ((c[i][0] + c[i + 1][0]) / 2, (c[i][1] + c[i + 1][1]) / 2); out.append(("Q", [ap(c[i]), ap(e)]))
        elif op == "closePath": out.append(("Z", []))
    return out
def flat(g):
    """Contours as points, curves cut finely against their own size."""
    cs, closed = [], []
    for op, a in g:
        if op == "moveTo": cs.append([a[0]]); closed.append(False)
        elif op == "lineTo": cs[-1].append(a[0])
        elif op in ("curveTo", "qCurveTo"):
            q = [cs[-1][-1], *a]; ts = np.linspace(0, 1, 33)[1:]
            for t in ts:
                b = [np.array(c, float) for c in q]
                while len(b) > 1: b = [x + (y - x) * t for x, y in zip(b, b[1:])]
                cs[-1].append(tuple(b[0]))
        elif op == "closePath": closed[-1] = True
    return list(zip(cs, closed))
def outline(g, m, w, cap, join):
    cap = {"butt": "flat"}.get(cap, cap); join = {"miter": "mitre"}.get(join, join); parts = []
    for c, z in flat(g):
        c = [q for i, q in enumerate(c) if i == 0 or q != c[i - 1]]
        if len(c) == 1: parts.append(Point(c[0]).buffer(w / 2, quad_segs=16) if cap == "round" else Point(c[0]).buffer(1e-9)); continue
        if z and c[0] != c[-1]: c.append(c[0])
        if z and len(c) > 3: b = Polygon(c).exterior.buffer(w / 2, quad_segs=16, join_style=join, mitre_limit=4)
        else: b = LineString(c).buffer(w / 2, quad_segs=16, cap_style=cap, join_style=join, mitre_limit=4)
        parts.append(b)
    out = []; u = unary_union(parts)
    for q in (getattr(u, "geoms", [u])):
        if q.is_empty or q.geom_type != "Polygon": continue
        from shapely.geometry.polygon import orient
        q = orient(q)
        for r in (q.exterior, *q.interiors):
            c = list(r.coords)[:-1]; out += [("moveTo", (c[0],))] + [("lineTo", (x,)) for x in c[1:]] + [("closePath", ())]
    return path_of(out, m)


def needs(b):
    """What the picture must hold: 'alpha', or 'colour' with the reason."""
    if b["input"] == "alpha": return "alpha: the shape's alone"
    ps = [d[1] for d in b["draws"]]
    if not ps: return "nothing drawn"
    if all(p[0] == "solid" for p in ps) and len({p[1] for p in ps}) == 1: return "alpha: one colour"
    if all(p[0] != "solid" and len({s[1] for s in p[2]}) == 1 for p in ps) and len({p[2][0][1] for p in ps}) == 1: return "alpha: one colour, its opacity a gradient"
    if len(ps) == 1: return "colour: one shape, a gradient"
    return "colour: several"
def screen(b):
    """The blur's covariance on a 1080p frame: its wide and narrow widths."""
    a = b["m"][:2, :2] @ np.diag([b["sx"], b["sy"]]); s = np.linalg.svd(a, compute_uv=False); return s[0], s[1]


def fixtures():
    """Shapes on which a cell holds more than one edge or colour. One unit is a pixel; the blur is 6 wide, a cell 2."""
    rng = np.random.default_rng(5); C, S = math.cos(math.radians(17)), math.sin(math.radians(17))
    at = lambda x, y: (960 + C * (x - 150) - S * (y - 100), 540 + S * (x - 150) + C * (y - 100))
    def poly(q): c = [at(*v) for v in q]; return [("M", [c[0]])] + [("L", [v]) for v in c[1:]] + [("Z", [])]
    def box(x, y, w, h): return poly([(x, y), (x + w, y), (x + w, y + h), (x, y + h)])
    solid = lambda *c: ("solid", tuple(v / 255 for v in c[:3]), c[3] if len(c) > 3 else 1.0); out = {}
    white = solid(255, 255, 255)
    out["edge"] = [(0, white, box(0, 0, 300, 200))]
    out["hairlines"] = [(0, white, box(3.7 * i, 0, 0.3, 200)) for i in range(80)]
    out["hairline"] = [(0, white, box(150, 0, 0.3, 200))]
    out["crossing_strokes"] = [(0, white, poly([(x, y), (x + 200 * math.cos(a), y + 200 * math.sin(a)), (x + 200 * math.cos(a) + 0.8, y + 200 * math.sin(a) + 0.8), (x + .8, y + .8)])) for x, y, a in zip(rng.uniform(0, 150, 60), rng.uniform(0, 100, 60), rng.uniform(0, 1.5, 60))]
    dark = solid(6, 8, 16)
    out["stripes_black_white"] = [(0, solid(0, 0, 0), box(0, 0, 300, 200))] + [(0, white, box(1.3 * i, 0, 0.65, 200)) for i in range(230)]
    out["stripes_dark"] = [(0, solid(0, 0, 0), box(0, 0, 300, 200))] + [(0, solid(40, 44, 60), box(1.3 * i, 0, 0.65, 200)) for i in range(230)]
    out["edge_two_colours"] = [(0, solid(20, 24, 60), box(0, 0, 300, 200)), (0, solid(255, 236, 170), box(150, 0, 150, 200))]
    out["line_on_dark"] = [(0, dark, box(0, 0, 300, 200))] + [(0, solid(120, 220, 255), box(20 + 40 * i, 10, 0.5 + 0.25 * i, 180)) for i in range(7)]
    out["confetti"] = [(0, dark, box(0, 0, 300, 200))] + [(0, solid(*rng.integers(0, 256, 3)), poly([(x + r * math.cos(k * 2.1 + a), y + r * math.sin(k * 2.1 + a)) for k in range(3)])) for x, y, r, a in zip(rng.uniform(0, 300, 9000), rng.uniform(0, 200, 9000), rng.uniform(.4, 1.4, 9000), rng.uniform(0, 6, 9000))]
    out["glass_confetti"] = [(0, dark, box(0, 0, 300, 200))] + [(0, solid(*rng.integers(0, 256, 3), 0.5), poly([(x + r * math.cos(k * 2.1 + a), y + r * math.sin(k * 2.1 + a)) for k in range(3)])) for x, y, r, a in zip(rng.uniform(0, 300, 9000), rng.uniform(0, 200, 9000), rng.uniform(.4, 1.4, 9000), rng.uniform(0, 6, 9000))]
    L = []
    for n, ds in out.items():
        L.append(f"blur {n} 6 6 1 0 0 1 0 0 linear {'alpha' if len({d[1][1] for d in ds}) == 1 else 'colour'} {len(ds)}")
        for r, s, q in ds: L.append(f"draw {r} solid %.6g %.6g %.6g %.6g {len(q)}" % (*s[1], s[2])); L.append(" ".join(v + " " + " ".join("%.7g %.7g" % c for c in p) for v, p in q))
    return "\n".join(L) + "\n"


if __name__ == "__main__":
    mode, args = sys.argv[1], sys.argv[2:]
    if mode == "fixtures": Path(args[0]).mkdir(parents=True, exist_ok=True); (Path(args[0]) / "fixtures.blurs").write_text(fixtures())
    elif mode == "count":
        rows, skipped, uneven = collections.Counter(), collections.Counter(), []; ws = []; nest = clip = 0; light = collections.Counter()
        area = collections.Counter(); load = collections.defaultdict(list)
        for f in args:
            try: F = File(f); bs = F.walk()
            except Exception as x: print("  not read:", Path(f).name, type(x).__name__, x); continue
            skipped += F.skipped
            for b in bs:
                n = needs(b); rows[n] += 1; w, s = screen(b); ws.append((w, s)); nest += b["depth"] > 0; clip += b["clipped"]
                if n.startswith("colour"): light[b["light"]] += 1
                pts = np.array([c for d in b["draws"] for _, q in d[2] for c in q])
                if len(pts) and min(b["sx"], b["sy"]) > 0:
                    d = pts.max(0) - pts.min(0) + 6.7 * np.array([b["sx"], b["sy"]]); area[n.split(":")[0]] += d[0] * d[1] * 9 / b["sx"] / b["sy"]
                if w > 1.02 * s: uneven.append((Path(f).stem, b["name"], float(w), float(s)))
            for k in (1, 2):   # what stays, and what a moving camera draws afresh each frame: at 1080p, at 4K
                for at in (2, 1):
                    kept = fresh = 0.0
                    for b in bs:
                        pts = np.array([c for d in b["draws"] for _, q in d[2] for c in q]); w, s = screen(b)
                        if not len(pts) or s == 0: continue
                        lo, hi = pts.min(0) - 3.5 * np.array([b["sx"], b["sy"]]), pts.max(0) + 3.5 * np.array([b["sx"], b["sy"]])
                        q = np.array([[x, y, 1] for x in (lo[0], hi[0]) for y in (lo[1], hi[1])]) @ b["m"][:2].T
                        d = np.minimum(q.max(0), (1920, 1080)) - np.maximum(q.min(0), 0)
                        if (d <= 0).any(): continue
                        px = d[0] * d[1] * k * k * (1 if needs(b).startswith("alpha") else 4)
                        if w * k >= at: kept += px * 9 / (w * s * k * k)
                        else: fresh += px
                    load[k, at].append((kept / 1e6, fresh / 1e6, Path(f).stem))
        print(sum(rows.values()), "blurs"); [print(f"  {n:5d}  {k}") for k, n in rows.most_common()]
        print("  cells of a third of the width, summed:", {k: f"{v / 1e6:.1f} M" for k, v in area.items()}); print("  light, where several colours are blurred:", dict(light))
        if ws:
            s = np.array(ws)[:, 1]; print("  narrow width on a 1080p frame: percentiles 10 50 90 100:", np.percentile(s, [10, 50, 90, 100]).round(2), "| under 1, 1.5, 2 px:", [int((s < t).sum()) for t in (1, 1.5, 2)], "| at 4K:", [int((2 * s < t).sum()) for t in (1, 1.5, 2)])
        for (k, at), v in load.items():
            print(f"  numbers of 16 bits in the frame's part (a colour is four), {'1080p' if k == 1 else '4K':5s}, kept from {at} px: millions a file, kept", [f"{n[:12]} {a:.1f}" for a, _, n in sorted(v, reverse=True)[:3]], "| afresh", [f"{n[:12]} {c:.2f}" for _, c, n in sorted(v, key=lambda v: -v[1])[:3]])
        print("  nested in a blurred group:", nest, "| under a clip:", clip, "| not read:", dict(skipped)); r = np.array([(w / s, w, s) for _, _, w, s in uneven]).reshape(-1, 3)
        print("  uneven:", len(r), "| wide over narrow above 1.5, 2, 4:", [int((r[:, 0] > t).sum()) for t in (1.5, 2, 4)], "| largest", r[:, 0].max().round(1) if len(r) else "-",
              "| narrow side under 2 px and wide side over: 1080p", int(((r[:, 2] < 2) & (r[:, 1] >= 2)).sum()), "4K", int(((r[:, 2] < 1) & (r[:, 1] >= 1)).sum()))
        for u in sorted(uneven, key=lambda u: -u[2] / u[3])[:6]: print("   ", u[0], u[1], f"{u[2]:.2f} x {u[3]:.2f} px")
    else:
        out = Path(args[0]); out.mkdir(parents=True, exist_ok=True)
        for f in args[1:]:
            F = File(f); L = []
            for i, b in enumerate(F.walk()):
                if not b["draws"] or min(b["sx"], b["sy"]) <= 0: continue
                m = b["m"]; n = needs(b)
                L.append(f"blur {re.sub(r'[^A-Za-z0-9_./-]+', '_', b['name'])}#{i} {b['sx']:.8g} {b['sy']:.8g} {m[0,0]:.9g} {m[1,0]:.9g} {m[0,1]:.9g} {m[1,1]:.9g} {m[0,2]:.9g} {m[1,2]:.9g} {b['light']} {'alpha' if n.startswith('alpha') else 'colour'} {len(b['draws'])}")
                for rule, s, path in b["draws"]:
                    if s[0] == "solid": h = "solid %.6g %.6g %.6g %.6g" % (*s[1], s[2])
                    else: h = s[0] + " " + " ".join("%.9g" % v for v in s[1]) + f" {len(s[2])} " + " ".join("%.6g %.6g %.6g %.6g %.6g" % (t, *c, a) for t, c, a in s[2])
                    L.append(f"draw {rule} {h} {len(path)}"); L.append(" ".join(v + " " + " ".join("%.7g %.7g" % c for c in q) for v, q in path))
            (out / (Path(f).stem + ".blurs")).write_text("\n".join(L) + "\n"); print(Path(f).stem, sum(x.startswith("blur") for x in L), "blurs", dict(F.skipped))
