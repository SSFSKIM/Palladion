//! Walk a Typst frame into ink items: glyphs (an outline shared per glyph, placed by an
//! affine transform) and shapes (their own outline), in em with y up.
use std::sync::Arc;

use kurbo::{Affine, BezPath, Cap, Join, Stroke, StrokeOpts};
use typst::layout::{Frame, FrameItem, Point, Transform};
use typst::syntax::Span;
use typst::visualize::{CurveItem, FixedStroke, Geometry, LineCap, LineJoin, Paint};

use crate::outline::{self, GlyphKey, Path};
use crate::phases::{Phase, timed};
use crate::{ErrorKind, TsError};

pub(crate) enum Ink {
    Glyph(GlyphKey, Arc<outline::Glyph>),
    Shape(Arc<Path>),
}

pub(crate) struct RawItem {
    pub ink: Ink,
    /// Outline (em, y up) -> output (em, y up, origin at `origin`).
    pub transform: [f64; 6],
    pub rgba: u32,
    pub span: Span,
    /// For glyphs: the glyph's byte offset in the text of the element its span names (0
    /// for shapes).
    pub span_off: u16,
    /// For glyphs: the glyph's byte range in its text run's text.
    pub text_range: std::ops::Range<usize>,
    /// For glyphs: the text run's text and its number in reading order.
    pub run_text: Arc<str>,
    pub run_id: u32,
    /// For glyphs: the shaped advance (kerning included) in output em; 0 for shapes.
    pub advance: f64,
}

/// The output coordinate system: `origin` (page pt, y down) becomes (0, 0), 1 em = `em`
/// pt, and y points up.
pub(crate) struct Output {
    pub origin: Point,
    pub em: f64,
}

impl Output {
    fn affine(&self) -> Affine {
        let s = 1.0 / self.em;
        Affine::new([s, 0.0, 0.0, -s, -self.origin.x.to_pt() * s, self.origin.y.to_pt() * s])
    }
}

fn to_affine(t: &Transform) -> Affine {
    Affine::new([t.sx.get(), t.ky.get(), t.kx.get(), t.sy.get(), t.tx.to_pt(), t.ty.to_pt()])
}

pub(crate) fn rgba(paint: &Paint) -> u32 {
    match paint {
        Paint::Solid(c) => {
            let c = c.to_rgb();
            let q = |v: f32| (v.clamp(0.0, 1.0) * 255.0).round() as u32;
            (q(c.red) << 24) | (q(c.green) << 16) | (q(c.blue) << 8) | q(c.alpha)
        }
        // Gradients and tilings do not occur in typeset mathematics; drawn as black.
        _ => 0x0000_00ff,
    }
}

/// Collect the ink of `frame` (placed at page transform `ts`) into `out`. A character
/// that no linked face has a glyph for (the layout engine draws `.notdef`, glyph 0, in
/// its place) fails the request with `ErrorKind::Glyph`, naming every such character.
pub(crate) fn collect(frame: &Frame, ts: Affine, to_out: &Output, out: &mut Vec<RawItem>) -> Result<(), TsError> {
    let out_affine = to_out.affine();
    let mut missing = Vec::new();
    timed(Phase::Walk, || walk(frame, ts, &out_affine, out, &mut 0, &mut missing));
    if missing.is_empty() {
        return Ok(());
    }
    missing.sort_unstable();
    missing.dedup();
    let list: Vec<String> = missing.iter().map(|c| format!("U+{:04X} {c:?}", u32::from(*c))).collect();
    Err(TsError::new(ErrorKind::Glyph, format!("no linked font has a glyph for {}", list.join(", "))))
}

fn walk(frame: &Frame, ts: Affine, out_affine: &Affine, out: &mut Vec<RawItem>, runs: &mut u32, missing: &mut Vec<char>) {
    for (pos, item) in frame.items() {
        let at = ts * Affine::translate((pos.x.to_pt(), pos.y.to_pt()));
        match item {
            FrameItem::Group(g) => walk(&g.frame, at * to_affine(&g.transform), out_affine, out, runs, missing),
            FrameItem::Text(t) => {
                let size = t.size.to_pt();
                let mut x = 0.0;
                let mut y = 0.0;
                let paint = rgba(&t.fill);
                let run_text: Arc<str> = t.text.as_str().into();
                *runs += 1;
                for g in &t.glyphs {
                    let gx = x + g.x_offset.at(t.size).to_pt();
                    let gy = y - g.y_offset.at(t.size).to_pt();
                    let advance = g.x_advance.at(t.size).to_pt();
                    x += advance;
                    y -= g.y_advance.at(t.size).to_pt();
                    if g.id == 0 {
                        missing.extend(t.text.get(g.range()).unwrap_or("\u{fffd}").chars());
                        continue;
                    }
                    let (key, glyph) = timed(Phase::Outline, || outline::glyph(&t.font, g.id));
                    if glyph.path.is_empty() {
                        continue;
                    }
                    let local = Affine::new([size, 0.0, 0.0, -size, gx, gy]);
                    let m = *out_affine * at * local;
                    let [a, b, ..] = (*out_affine * at).as_coeffs();
                    out.push(RawItem {
                        ink: Ink::Glyph(key, glyph),
                        transform: m.as_coeffs(),
                        rgba: paint,
                        span: g.span.0,
                        span_off: g.span.1,
                        text_range: g.range(),
                        run_text: run_text.clone(),
                        run_id: *runs,
                        advance: advance * a.hypot(b),
                    });
                }
            }
            FrameItem::Shape(shape, span) => {
                let path = geometry(&shape.geometry);
                let m = *out_affine * at;
                if let Some(fill) = &shape.fill {
                    let mut closed = path.clone();
                    if !matches!(shape.geometry, Geometry::Line(_)) {
                        close_subpaths(&mut closed);
                        push_shape(out, Path::from_kurbo(&closed, &m), rgba(fill), *span);
                    }
                }
                if let Some(stroke) = &shape.stroke {
                    let outline = timed(Phase::Stroke, || stroke_outline(&path, stroke));
                    push_shape(out, Path::from_kurbo(&outline, &m), rgba(&stroke.paint), *span);
                }
            }
            // Images, links and introspection tags carry no typeset ink.
            FrameItem::Image(..) | FrameItem::Link(..) | FrameItem::Tag(..) => {}
        }
    }
}

fn push_shape(out: &mut Vec<RawItem>, path: Path, rgba: u32, span: Span) {
    if path.is_empty() {
        return;
    }
    out.push(RawItem {
        ink: Ink::Shape(Arc::new(path)),
        transform: Affine::IDENTITY.as_coeffs(),
        rgba,
        span,
        span_off: 0,
        text_range: 0..0,
        run_text: Arc::from(""),
        run_id: 0,
        advance: 0.0,
    });
}

fn pt(p: Point) -> kurbo::Point {
    kurbo::Point::new(p.x.to_pt(), p.y.to_pt())
}

fn geometry(g: &Geometry) -> BezPath {
    let mut path = BezPath::new();
    match g {
        Geometry::Line(q) => {
            path.move_to((0.0, 0.0));
            path.line_to(pt(*q));
        }
        Geometry::Rect(size) => {
            let (w, h) = (size.x.to_pt(), size.y.to_pt());
            path.move_to((0.0, 0.0));
            path.line_to((w, 0.0));
            path.line_to((w, h));
            path.line_to((0.0, h));
            path.close_path();
        }
        Geometry::Curve(c) => {
            for item in &c.0 {
                match item {
                    CurveItem::Move(p) => path.move_to(pt(*p)),
                    CurveItem::Line(p) => path.line_to(pt(*p)),
                    CurveItem::Cubic(a, b, p) => path.curve_to(pt(*a), pt(*b), pt(*p)),
                    CurveItem::Close => path.close_path(),
                }
            }
        }
    }
    path
}

fn close_subpaths(path: &mut BezPath) {
    let els: Vec<_> = path.elements().to_vec();
    let mut out = BezPath::new();
    let mut open = false;
    for el in els {
        if let kurbo::PathEl::MoveTo(_) = el {
            if open {
                out.close_path();
            }
            open = true;
        }
        if let kurbo::PathEl::ClosePath = el {
            open = false;
        }
        out.push(el);
    }
    if open {
        out.close_path();
    }
    *path = out;
}

/// A stroke as the outline of the area it covers (dash patterns are not applied; Typst
/// draws none in typeset mathematics).
fn stroke_outline(path: &BezPath, stroke: &FixedStroke) -> BezPath {
    let style = Stroke::new(stroke.thickness.to_pt())
        .with_caps(match stroke.cap {
            LineCap::Butt => Cap::Butt,
            LineCap::Round => Cap::Round,
            LineCap::Square => Cap::Square,
        })
        .with_join(match stroke.join {
            LineJoin::Miter => Join::Miter,
            LineJoin::Round => Join::Round,
            LineJoin::Bevel => Join::Bevel,
        })
        .with_miter_limit(stroke.miter_limit.get());
    kurbo::stroke(path.elements().iter().copied(), &style, &StrokeOpts::default(), 1e-3)
}

/// Ink bounds (em, y up) of an item: the exact extrema of its outline placed by `m`.
pub(crate) fn item_bounds(path: &Path, m: &[f64; 6]) -> Option<[f64; 4]> {
    path.bounds_through(*m)
}
