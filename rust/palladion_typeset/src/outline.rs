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
