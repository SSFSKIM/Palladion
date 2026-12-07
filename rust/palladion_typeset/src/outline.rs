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

/// A path: verbs, and their points as (x, y) pairs, in em with y up.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct Path {
    pub verbs: Vec<u8>,
    pub points: Vec<f32>,
    /// x0, y0, x1, y1 of the points (control points included; empty paths are zeros).
    pub bounds: [f32; 4],
}

impl Path {
    fn finish(mut self) -> Self {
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

    /// The exact bounds (x0, y0, x1, y1) of the path mapped through the affine
    /// `m` = (a b c d e f): x' = a x + c y + e, y' = b x + d y + f. Curves are bounded by
    /// their extrema, not their control points (an affine map of a Bézier curve is the
    /// curve of the mapped control points). `None` for a path with no points.
    pub fn bounds_through(&self, m: [f64; 6]) -> Option<[f64; 4]> {
        let map = |i: usize| {
            let (x, y) = (f64::from(self.points[2 * i]), f64::from(self.points[2 * i + 1]));
            [m[0] * x + m[2] * y + m[4], m[1] * x + m[3] * y + m[5]]
        };
        let mut b = [f64::INFINITY, f64::INFINITY, f64::NEG_INFINITY, f64::NEG_INFINITY];
        let mut add = |p: [f64; 2]| b = [b[0].min(p[0]), b[1].min(p[1]), b[2].max(p[0]), b[3].max(p[1])];
        let (mut k, mut cur) = (0usize, [0.0f64; 2]);
        for &v in &self.verbs {
            let n = match v {
                MOVE | LINE => 1,
                QUAD => 2,
                CUBIC => 3,
                _ => 0,
            };
            let pts: Vec<[f64; 2]> = (k..k + n).map(map).collect();
            k += n;
            match v {
                MOVE | LINE => add(pts[0]),
                QUAD => {
                    let (p0, p1, p2) = (cur, pts[0], pts[1]);
                    add(p2);
                    for ax in 0..2 {
                        let d = p0[ax] - 2.0 * p1[ax] + p2[ax];
                        if d != 0.0 {
                            let t = (p0[ax] - p1[ax]) / d;
                            if t > 0.0 && t < 1.0 {
                                let u = 1.0 - t;
                                add(std::array::from_fn(|i| u * u * p0[i] + 2.0 * u * t * p1[i] + t * t * p2[i]));
                            }
                        }
                    }
                }
                CUBIC => {
                    let (p0, p1, p2, p3) = (cur, pts[0], pts[1], pts[2]);
                    add(p3);
                    for ax in 0..2 {
                        // derivative / 3 = a t^2 + b t + c
                        let a = -p0[ax] + 3.0 * p1[ax] - 3.0 * p2[ax] + p3[ax];
                        let bq = 2.0 * (p0[ax] - 2.0 * p1[ax] + p2[ax]);
                        let c = p1[ax] - p0[ax];
                        let mut ts = Vec::new();
                        if a.abs() < 1e-12 {
                            if bq.abs() > 1e-12 {
                                ts.push(-c / bq);
                            }
                        } else {
                            let disc = bq * bq - 4.0 * a * c;
                            if disc >= 0.0 {
                                let r = disc.sqrt();
                                ts.extend([(-bq + r) / (2.0 * a), (-bq - r) / (2.0 * a)]);
                            }
                        }
                        for t in ts.into_iter().filter(|t| *t > 0.0 && *t < 1.0) {
                            let u = 1.0 - t;
                            add(std::array::from_fn(|i| {
                                u * u * u * p0[i] + 3.0 * u * u * t * p1[i] + 3.0 * u * t * t * p2[i] + t * t * t * p3[i]
                            }));
                        }
                    }
                }
                _ => {}
            }
            if let Some(last) = pts.last() {
                cur = *last;
            }
        }
        b[0].is_finite().then_some(b)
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

struct GlyphBuilder {
    path: Path,
    scale: f32,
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

/// Identity of a glyph across the process: its font's data and index, and the glyph id.
#[derive(Clone, Copy, PartialEq, Eq, Hash, Debug)]
pub(crate) struct GlyphKey {
    font_data: usize,
    font_index: u32,
    pub glyph: u16,
}

pub(crate) struct Glyph {
    pub path: Arc<Path>,
    pub font_name: Arc<str>,
}

/// A glyph's outline in em (1 em = the font's units per em), read once per process.
pub(crate) fn glyph(instance: &FontInstance, id: u16) -> (GlyphKey, Arc<Glyph>) {
    let font = instance.font();
    static CACHE: OnceLock<Mutex<HashMap<GlyphKey, Arc<Glyph>>>> = OnceLock::new();
    let key = GlyphKey { font_data: font.data().as_ptr() as usize, font_index: font.index(), glyph: id };
    let cache = CACHE.get_or_init(Default::default);
    if let Some(g) = cache.lock().unwrap_or_else(|e| e.into_inner()).get(&key) {
        return (key, g.clone());
    }
    let ttf = instance.ttf();
    let mut b = GlyphBuilder { path: Path::default(), scale: 1.0 / f32::from(ttf.units_per_em()) };
    ttf.outline_glyph(ttf_parser::GlyphId(id), &mut b);
    let name: Arc<str> = font.post_script_name().unwrap_or_else(|| font.info().family.clone()).into();
    let g = Arc::new(Glyph { path: Arc::new(b.path.finish()), font_name: name });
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
    }
}
