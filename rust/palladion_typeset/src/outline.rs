//! Paths in em units (y up): glyph outlines, read once per glyph and shared, and the
//! outlines of rules and other shapes Typst draws, strokes expanded to fills.
use std::collections::HashMap;
use std::sync::{Arc, Mutex, OnceLock};

use kurbo::{BezPath, PathEl};
use typst::text::FontInstance;

pub const MOVE: u8 = 0;
pub const LINE: u8 = 1;
pub const QUAD: u8 = 2;
pub const CUBIC: u8 = 3;
pub const CLOSE: u8 = 4;

/// A path's identity by value: its verbs and the bits of its points.
#[derive(Debug, Clone, PartialEq, Eq, Hash)]
pub(crate) struct ShapeKey(Vec<u8>, Vec<u32>);

impl ShapeKey {
    pub(crate) fn of(p: &Path) -> Self {
        ShapeKey(p.verbs.clone(), p.points.iter().map(|v| v.to_bits()).collect())
    }
}

/// A path: verbs, and their points as (x, y) pairs, in em with y up.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct Path {
    pub verbs: Vec<u8>,
    pub points: Vec<f32>,
    /// x0, y0, x1, y1 of the points (control points included; empty paths are zeros).
    pub bounds: [f32; 4],
}

impl Path {
    pub(crate) fn finish(mut self) -> Self {
        let mut b = [f32::INFINITY, f32::INFINITY, f32::NEG_INFINITY, f32::NEG_INFINITY];
        for p in self.points.chunks_exact(2) {
            b = [b[0].min(p[0]), b[1].min(p[1]), b[2].max(p[0]), b[3].max(p[1])];
        }
        self.bounds = if self.points.is_empty() { [0.0; 4] } else { b };
        self
    }

    pub fn is_empty(&self) -> bool {
        self.verbs.is_empty()
    }

    /// The exact bounds (x0, y0, x1, y1) of the path's ink mapped through the affine
    /// `m` = (a b c d e f): x' = a x + c y + e, y' = b x + d y + f. Each segment is mapped
    /// (an affine map of a Bézier curve is the curve of its mapped control points) and
    /// bounded by its extrema with kurbo, not by its control points; nothing is
    /// allocated. `None` for a path with no points.
    pub fn bounds_through(&self, m: [f64; 6]) -> Option<[f64; 4]> {
        use kurbo::{CubicBez, Line, ParamCurveExtrema, PathSeg, QuadBez};
        let a = kurbo::Affine::new(m);
        let pt = |i: usize| a * kurbo::Point::new(f64::from(self.points[2 * i]), f64::from(self.points[2 * i + 1]));
        let mut b: Option<kurbo::Rect> = None;
        let mut add = |r: kurbo::Rect| b = Some(b.map_or(r, |b| b.union(r)));
        let (mut k, mut cur, mut start) = (0usize, kurbo::Point::ZERO, kurbo::Point::ZERO);
        for &v in &self.verbs {
            let seg = match v {
                MOVE => {
                    (cur, start) = (pt(k), pt(k));
                    k += 1;
                    add(kurbo::Rect::from_points(cur, cur));
                    continue;
                }
                LINE => {
                    k += 1;
                    PathSeg::Line(Line::new(cur, pt(k - 1)))
                }
                QUAD => {
                    k += 2;
                    PathSeg::Quad(QuadBez::new(cur, pt(k - 2), pt(k - 1)))
                }
                CUBIC => {
                    k += 3;
                    PathSeg::Cubic(CubicBez::new(cur, pt(k - 3), pt(k - 2), pt(k - 1)))
                }
                // the closing line ends at the subpath's start, already bounded
                _ => {
                    cur = start;
                    continue;
                }
            };
            add(seg.bounding_box());
            cur = match seg {
                PathSeg::Line(l) => l.p1,
                PathSeg::Quad(q) => q.p2,
                PathSeg::Cubic(c) => c.p3,
            };
        }
        b.map(|r| [r.x0, r.y0, r.x1, r.y1])
    }

    /// Paths, each mapped through its affine, as one path: their contours concatenated,
    /// overlaps kept (not a union).
    pub(crate) fn concat<'a>(parts: impl IntoIterator<Item = (&'a Path, [f64; 6])>) -> Self {
        let mut out = Path::default();
        for (p, [a, b, c, d, e, f]) in parts {
            out.verbs.extend_from_slice(&p.verbs);
            for q in p.points.chunks_exact(2) {
                let (x, y) = (f64::from(q[0]), f64::from(q[1]));
                out.points.extend([(a * x + c * y + e) as f32, (b * x + d * y + f) as f32]);
            }
        }
        out.finish()
    }

    /// The path of a kurbo shape in some coordinate system, mapped through `m`.
    pub(crate) fn from_kurbo(path: &BezPath, m: &kurbo::Affine) -> Self {
        let mut out = Path::default();
        let pt = |out: &mut Path, p: kurbo::Point| {
            let q = *m * p;
            out.points.push(q.x as f32);
            out.points.push(q.y as f32);
        };
        for el in path.elements() {
            match *el {
                PathEl::MoveTo(p) => {
                    out.verbs.push(MOVE);
                    pt(&mut out, p);
                }
                PathEl::LineTo(p) => {
                    out.verbs.push(LINE);
                    pt(&mut out, p);
                }
                PathEl::QuadTo(a, b) => {
                    out.verbs.push(QUAD);
                    pt(&mut out, a);
                    pt(&mut out, b);
                }
                PathEl::CurveTo(a, b, c) => {
                    out.verbs.push(CUBIC);
                    pt(&mut out, a);
                    pt(&mut out, b);
                    pt(&mut out, c);
                }
                PathEl::ClosePath => out.verbs.push(CLOSE),
            }
        }
        out.finish()
    }
}

pub(crate) struct GlyphBuilder {
    path: Path,
    scale: f32,
}

impl GlyphBuilder {
    pub(crate) fn new(scale: f32) -> Self {
        GlyphBuilder { path: Path::default(), scale }
    }

    pub(crate) fn finish(self) -> Path {
        self.path.finish()
    }
}

impl ttf_parser::OutlineBuilder for GlyphBuilder {
    fn move_to(&mut self, x: f32, y: f32) {
        self.path.verbs.push(MOVE);
        self.path.points.extend([x * self.scale, y * self.scale]);
    }
    fn line_to(&mut self, x: f32, y: f32) {
        self.path.verbs.push(LINE);
        self.path.points.extend([x * self.scale, y * self.scale]);
    }
    fn quad_to(&mut self, x1: f32, y1: f32, x: f32, y: f32) {
        self.path.verbs.push(QUAD);
        self.path.points.extend([x1 * self.scale, y1 * self.scale, x * self.scale, y * self.scale]);
    }
    fn curve_to(&mut self, x1: f32, y1: f32, x2: f32, y2: f32, x: f32, y: f32) {
        self.path.verbs.push(CUBIC);
        let s = self.scale;
        self.path.points.extend([x1 * s, y1 * s, x2 * s, y2 * s, x * s, y * s]);
    }
    fn close(&mut self) {
        self.path.verbs.push(CLOSE);
    }
}

/// Identity of a glyph across the process: its font's data, index and place on its axes, and the
/// glyph id.
#[derive(Clone, Copy, PartialEq, Eq, Hash, Debug)]
pub(crate) struct GlyphKey {
    font_data: usize,
    font_index: u32,
    /// A digest of the axes' values, for a variable font; else 0.
    axes: u64,
    pub glyph: u16,
    /// Drawn with Computer Modern's outline where LaTeX sets one (LaTeX content).
    cm: bool,
}

pub(crate) struct Glyph {
    pub path: Arc<Path>,
    pub font_name: Arc<str>,
}

fn axes_digest(instance: &FontInstance) -> u64 {
    use std::hash::{Hash, Hasher};
    let mut h = std::hash::DefaultHasher::new();
    instance.variations().hash(&mut h);
    h.finish().max(1)
}

/// A glyph's outline in em (1 em = the font's units per em), read once per process. In
/// LaTeX content (`tex`) a glyph LaTeX sets as a Computer Modern character is that
/// character's outline (crate::cm).
pub(crate) fn glyph(instance: &FontInstance, id: u16, tex: bool) -> (GlyphKey, Arc<Glyph>) {
    let font = instance.font();
    static CACHE: OnceLock<Mutex<HashMap<GlyphKey, Arc<Glyph>>>> = OnceLock::new();
    let axes = if font.info().axes.is_empty() { 0 } else { axes_digest(instance) };
    let key = GlyphKey { font_data: font.data().as_ptr() as usize, font_index: font.index(), axes, glyph: id, cm: tex };
    let cache = CACHE.get_or_init(Default::default);
    if let Some(g) = cache.lock().unwrap_or_else(|e| e.into_inner()).get(&key) {
        return (key, g.clone());
    }
    let mut name = font.post_script_name().unwrap_or_else(|| font.info().family.clone());
    if axes != 0 {
        // one glyph id stands for as many outlines as the axes have places
        name.push_str(&format!("@{axes:016x}"));
    }
    let name: Arc<str> = name.into();
    // in LaTeX content a glyph LaTeX sets as a Computer Modern character is drawn with that
    // character's own outline (crate::cm); any other with the face's
    let path = tex.then(|| crate::cm::glyph(&name, id)).flatten().unwrap_or_else(|| {
        let ttf = instance.ttf();
        let mut b = GlyphBuilder::new(1.0 / f32::from(ttf.units_per_em()));
        ttf.outline_glyph(ttf_parser::GlyphId(id), &mut b);
        b.finish()
    });
    let g = Arc::new(Glyph { path: Arc::new(path), font_name: name });
    cache.lock().unwrap_or_else(|e| e.into_inner()).insert(key, g.clone());
    (key, g)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn close(a: [f64; 4], b: [f64; 4]) -> bool {
        a.iter().zip(b).all(|(x, y)| (x - y).abs() < 1e-9)
    }

    #[test]
    fn curved_paths_are_bounded_by_their_extrema() {
        // a quadratic arch from (0,0) to (2,0) through control (1,2): its top is y = 1, not 2
        let quad = Path { verbs: vec![MOVE, QUAD, CLOSE], points: vec![0.0, 0.0, 1.0, 2.0, 2.0, 0.0], bounds: [0.0, 0.0, 2.0, 2.0] };
        assert!(close(quad.bounds_through([1.0, 0.0, 0.0, 1.0, 0.0, 0.0]).unwrap(), [0.0, 0.0, 2.0, 1.0]));
        // scaled by 2, moved by (3, 4): the arch's top at y = 4 + 2
        assert!(close(quad.bounds_through([2.0, 0.0, 0.0, 2.0, 3.0, 4.0]).unwrap(), [3.0, 4.0, 7.0, 6.0]));
        // rotated a quarter turn (x' = -y, y' = x): the arch bulges to x = -1
        assert!(close(quad.bounds_through([0.0, 1.0, -1.0, 0.0, 0.0, 0.0]).unwrap(), [-1.0, 0.0, 0.0, 2.0]));
        // a cubic from (0,0) to (3,0) with controls (0,4) and (3,4): its top is 0.75 * 4 = 3
        let cubic = Path { verbs: vec![MOVE, CUBIC], points: vec![0.0, 0.0, 0.0, 4.0, 3.0, 4.0, 3.0, 0.0], bounds: [0.0, 0.0, 3.0, 4.0] };
        assert!(close(cubic.bounds_through([1.0, 0.0, 0.0, 1.0, 0.0, 0.0]).unwrap(), [0.0, 0.0, 3.0, 3.0]));
        assert_eq!(Path::default().bounds_through([1.0, 0.0, 0.0, 1.0, 0.0, 0.0]), None);
        // after CLOSE the pen is back at the subpath's start: a line drawn without a new
        // MOVE starts there, not at the last point before the close
        let closed = Path { verbs: vec![MOVE, LINE, LINE, CLOSE, LINE], points: vec![0.0, 0.0, 4.0, 0.0, 4.0, 1.0, -1.0, 0.5], bounds: [0.0; 4] };
        assert!(close(closed.bounds_through([1.0, 0.0, 0.0, 1.0, 0.0, 0.0]).unwrap(), [-1.0, 0.0, 4.0, 1.0]));
    }
}
