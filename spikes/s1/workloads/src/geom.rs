//! Path construction helpers, kurbo/usvg conversions and stroke expansion.
use crate::pdl::{PathData, CLOSE, CUBIC, LINE, MOVE, QUAD};
use kurbo::{BezPath, PathEl, Point};

/// Stroke tolerance in path-local units. Workloads are viewed at <= ~2.6 px/unit (4K, zoom), so
/// 0.01 units keeps the expanded outline within ~0.03 px of the true offset curve.
pub const STROKE_TOL: f64 = 0.01;

pub fn p32(p: Point) -> [f32; 2] {
    [p.x as f32, p.y as f32]
}

pub fn to_kurbo(p: &PathData) -> BezPath {
    let mut b = BezPath::new();
    let mut i = 0;
    let pt = |q: [f32; 2]| Point::new(q[0] as f64, q[1] as f64);
    for &v in &p.verbs {
        match v {
            MOVE => b.move_to(pt(p.points[i])),
            LINE => b.line_to(pt(p.points[i])),
            QUAD => b.quad_to(pt(p.points[i]), pt(p.points[i + 1])),
            CUBIC => b.curve_to(pt(p.points[i]), pt(p.points[i + 1]), pt(p.points[i + 2])),
            CLOSE => b.close_path(),
            _ => unreachable!(),
        }
        i += crate::pdl::npts(v);
    }
    b
}

pub fn from_kurbo(b: &BezPath) -> PathData {
    let mut p = PathData::default();
    for el in b.elements() {
        match *el {
            PathEl::MoveTo(a) => p.move_to(p32(a)),
            PathEl::LineTo(a) => p.line_to(p32(a)),
            PathEl::QuadTo(a, c) => p.quad_to(p32(a), p32(c)),
            PathEl::CurveTo(a, c, d) => p.cubic_to(p32(a), p32(c), p32(d)),
            PathEl::ClosePath => p.close(),
        }
    }
    p
}

pub fn from_usvg(path: &usvg::tiny_skia_path::Path) -> PathData {
    use usvg::tiny_skia_path::PathSegment as S;
    let q = |p: usvg::tiny_skia_path::Point| [p.x, p.y];
    let mut out = PathData::default();
    for seg in path.segments() {
        match seg {
            S::MoveTo(a) => out.move_to(q(a)),
            S::LineTo(a) => out.line_to(q(a)),
            S::QuadTo(a, b) => out.quad_to(q(a), q(b)),
            S::CubicTo(a, b, c) => out.cubic_to(q(a), q(b), q(c)),
            S::Close => out.close(),
        }
    }
    out
}

pub struct StrokeStyle {
    pub width: f64,
    pub join: kurbo::Join,
    pub cap: kurbo::Cap,
    pub miter_limit: f64,
    pub dashes: Vec<f64>,
    pub dash_offset: f64,
}

impl StrokeStyle {
    pub fn new(width: f64) -> Self {
        StrokeStyle { width, join: kurbo::Join::Round, cap: kurbo::Cap::Round, miter_limit: 4.0, dashes: vec![], dash_offset: 0.0 }
    }
    pub fn butt(mut self) -> Self {
        self.cap = kurbo::Cap::Butt;
        self
    }
    pub fn miter(mut self) -> Self {
        self.join = kurbo::Join::Miter;
        self
    }
}

/// Expand a stroke to a nonzero fill outline (path-local units).
pub fn stroke(p: &PathData, s: &StrokeStyle) -> PathData {
    let mut st = kurbo::Stroke::new(s.width).with_join(s.join).with_caps(s.cap).with_miter_limit(s.miter_limit);
    if !s.dashes.is_empty() {
        st = st.with_dashes(s.dash_offset, s.dashes.iter().copied());
    }
    let out = kurbo::stroke(to_kurbo(p), &st, &kurbo::StrokeOpts::default(), STROKE_TOL);
    from_kurbo(&out)
}

// ---------- shape builders (f64 in, f32 out) ----------

pub fn f(x: f64, y: f64) -> [f32; 2] {
    [x as f32, y as f32]
}

pub fn polyline(pts: &[(f64, f64)], closed: bool) -> PathData {
    let mut p = PathData::default();
    for (i, &(x, y)) in pts.iter().enumerate() {
        if i == 0 {
            p.move_to(f(x, y))
        } else {
            p.line_to(f(x, y))
        }
    }
    if closed {
        p.close();
    }
    p
}

pub fn rect(x0: f64, y0: f64, x1: f64, y1: f64) -> PathData {
    let mut p = PathData::default();
    p.move_to(f(x0, y0));
    p.line_to(f(x1, y0));
    p.line_to(f(x1, y1));
    p.line_to(f(x0, y1));
    p.close();
    p
}

/// Circular arc as cubics, appended to `p` (which must already be at the start point).
/// Splits into segments of at most 90 degrees.
pub fn arc_to(p: &mut PathData, cx: f64, cy: f64, r: f64, a0: f64, a1: f64) {
    let n = ((a1 - a0).abs() / (std::f64::consts::FRAC_PI_2) - 1e-9).ceil().max(1.0) as usize;
    let da = (a1 - a0) / n as f64;
    let k = 4.0 / 3.0 * (da / 4.0).tan();
    for i in 0..n {
        let t0 = a0 + da * i as f64;
        let t1 = t0 + da;
        let (s0, c0) = t0.sin_cos();
        let (s1, c1) = t1.sin_cos();
        p.cubic_to(
            f(cx + r * (c0 - k * s0), cy + r * (s0 + k * c0)),
            f(cx + r * (c1 + k * s1), cy + r * (s1 - k * c1)),
            f(cx + r * c1, cy + r * s1),
        );
    }
}

pub fn circle(cx: f64, cy: f64, r: f64) -> PathData {
    let mut p = PathData::default();
    p.move_to(f(cx + r, cy));
    arc_to(&mut p, cx, cy, r, 0.0, std::f64::consts::TAU);
    p.close();
    p
}

pub fn rounded_rect(x0: f64, y0: f64, x1: f64, y1: f64, r: f64) -> PathData {
    use std::f64::consts::PI;
    let mut p = PathData::default();
    p.move_to(f(x0 + r, y0));
    p.line_to(f(x1 - r, y0));
    arc_to(&mut p, x1 - r, y0 + r, r, -PI / 2.0, 0.0);
    p.line_to(f(x1, y1 - r));
    arc_to(&mut p, x1 - r, y1 - r, r, 0.0, PI / 2.0);
    p.line_to(f(x0 + r, y1));
    arc_to(&mut p, x0 + r, y1 - r, r, PI / 2.0, PI);
    p.line_to(f(x0, y0 + r));
    arc_to(&mut p, x0 + r, y0 + r, r, PI, 1.5 * PI);
    p.close();
    p
}

/// Smooth curve through points as cubics (Catmull-Rom, tension 1/6), as Manim's smooth plots do.
pub fn smooth_through(pts: &[(f64, f64)], p: &mut PathData, start: bool) {
    if start {
        p.move_to(f(pts[0].0, pts[0].1));
    }
    for i in 0..pts.len() - 1 {
        let p0 = if i == 0 { pts[0] } else { pts[i - 1] };
        let p1 = pts[i];
        let p2 = pts[i + 1];
        let p3 = if i + 2 < pts.len() { pts[i + 2] } else { pts[i + 1] };
        let c1 = (p1.0 + (p2.0 - p0.0) / 6.0, p1.1 + (p2.1 - p0.1) / 6.0);
        let c2 = (p2.0 - (p3.0 - p1.0) / 6.0, p2.1 - (p3.1 - p1.1) / 6.0);
        p.cubic_to(f(c1.0, c1.1), f(c2.0, c2.1), f(p2.0, p2.1));
    }
}

/// Deterministic PRNG (SplitMix64).
pub struct Rng(pub u64);
impl Rng {
    pub fn next_u64(&mut self) -> u64 {
        self.0 = self.0.wrapping_add(0x9E37_79B9_7F4A_7C15);
        let mut z = self.0;
        z = (z ^ (z >> 30)).wrapping_mul(0xBF58_476D_1CE4_E5B9);
        z = (z ^ (z >> 27)).wrapping_mul(0x94D0_49BB_1331_11EB);
        z ^ (z >> 31)
    }
    /// Uniform in [0, 1).
    pub fn f(&mut self) -> f64 {
        (self.next_u64() >> 11) as f64 / (1u64 << 53) as f64
    }
    pub fn range(&mut self, a: f64, b: f64) -> f64 {
        a + (b - a) * self.f()
    }
    pub fn below(&mut self, n: usize) -> usize {
        (self.next_u64() % n as u64) as usize
    }
    /// Random saturated opaque colour.
    pub fn saturated(&mut self) -> [u8; 4] {
        let (r, g, b) = hsv(self.f() * 360.0, self.range(0.65, 1.0), self.range(0.75, 1.0));
        [r, g, b, 255]
    }
}

pub fn hsv(h: f64, s: f64, v: f64) -> (u8, u8, u8) {
    let c = v * s;
    let hp = (h % 360.0) / 60.0;
    let x = c * (1.0 - (hp % 2.0 - 1.0).abs());
    let (r, g, b) = match hp as u32 {
        0 => (c, x, 0.0),
        1 => (x, c, 0.0),
        2 => (0.0, c, x),
        3 => (0.0, x, c),
        4 => (x, 0.0, c),
        _ => (c, 0.0, x),
    };
    let m = v - c;
    let q = |t: f64| ((t + m) * 255.0).round().clamp(0.0, 255.0) as u8;
    (q(r), q(g), q(b))
}

pub fn hex(s: &str) -> [u8; 4] {
    let s = s.trim_start_matches('#');
    let v = u32::from_str_radix(s, 16).unwrap();
    [(v >> 16) as u8, (v >> 8) as u8, v as u8, 255]
}
