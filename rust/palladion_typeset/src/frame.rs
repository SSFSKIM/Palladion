//! Walk a Typst frame into ink items: glyphs (an outline shared per glyph, placed by an
//! affine transform) and shapes (their own outline), in em with y up.
use std::sync::Arc;

use kurbo::{Affine, BezPath, Cap, Join, PathEl, Stroke, StrokeOpts};
use typst::layout::{Frame, FrameItem, Point, Transform};
use typst::syntax::Span;
use typst::visualize::{CurveItem, FixedStroke, Geometry, LineCap, LineJoin, Paint};

use crate::outline::{self, GlyphKey, Path};
use crate::phases::{Phase, timed};
use crate::{ErrorKind, TsError};

#[derive(Clone)]
pub(crate) enum Ink {
    Glyph(GlyphKey, Arc<outline::Glyph>),
    /// A shape the layout synthesized: a fraction bar, a radical's vinculum, a stroke.
    Shape(Arc<Path>),
    /// A glyph assembly's parts as one outline.
    Assembly(Arc<Path>),
}

#[derive(Clone)]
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
    /// For glyphs: the text run's text.
    pub run_text: Arc<str>,
    /// For glyphs: the shaped advance (kerning included) in output em; 0 for shapes.
    pub advance: f64,
    /// For glyphs: how high the baseline of their run is, in output em.
    pub base: f64,
}

/// The output coordinate system: `origin` (page pt, y down) becomes (0, 0), 1 em = `em`
/// pt, and y points up.
pub(crate) struct Output {
    pub origin: Point,
    pub em: f64,
    /// LaTeX content (an equation, a Tex body), drawn with Computer Modern's own outlines
    /// where LaTeX sets a Computer Modern character (crate::cm); a Text (Manim's Pango text,
    /// drawn from the font file) keeps the face's.
    pub tex: bool,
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

/// A text box's place (`emitter::Converted::text_boxes`): the box by index, the transform
/// from its top left (pt, y down) to the output, its text's
/// colour, and how many items came before it, for its glyphs to keep their place in the
/// drawing order.
pub(crate) struct Mark {
    pub index: usize,
    pub transform: Affine,
    pub rgba: u32,
    pub at: usize,
}

/// Collect the ink of `frame` (placed at page transform `ts`) into `out`. A character
/// that no linked face has a glyph for (the layout engine draws `.notdef`, glyph 0, in
/// its place) fails the request with `ErrorKind::Glyph`, naming every such character.
pub(crate) fn collect(frame: &Frame, ts: Affine, to_out: &Output, out: &mut Vec<RawItem>) -> Result<(), TsError> {
    collect_marked(frame, ts, to_out, out, &mut Vec::new())
}

/// `collect`, with the text boxes' places in `marks`.
pub(crate) fn collect_marked(frame: &Frame, ts: Affine, to_out: &Output, out: &mut Vec<RawItem>, marks: &mut Vec<Mark>) -> Result<(), TsError> {
    let out_affine = to_out.affine();
    let mut missing = Missing::default();
    timed(Phase::Walk, || walk(frame, ts, &out_affine, to_out.tex, out, &mut missing, marks));
    let list = |mut chars: Vec<char>| {
        chars.sort_unstable();
        chars.dedup();
        chars.iter().map(|c| format!("U+{:04X} {c:?}", u32::from(*c))).collect::<Vec<_>>().join(", ")
    };
    let glyph = |message| Err(TsError::new(ErrorKind::Glyph, message));
    if !missing.none.is_empty() {
        return glyph(format!("no linked font has a glyph for {}", list(missing.none)));
    }
    if !missing.pictures.is_empty() {
        return glyph(format!("the font has a picture and no outline for {}, and a text is drawn from outlines", list(missing.pictures)));
    }
    Ok(())
}

/// The characters a frame cannot draw.
#[derive(Default)]
struct Missing {
    /// No face has them.
    none: Vec<char>,
    /// Their face draws them in colours of its own, as emoji are, and has no outline for them.
    pictures: Vec<char>,
}

/// Whether a glyph with no outline has a picture.
fn is_picture(font: &typst::text::FontInstance, id: u16) -> bool {
    let (ttf, id) = (font.ttf(), ttf_parser::GlyphId(id));
    ttf.is_color_glyph(id) || ttf.glyph_svg_image(id).is_some() || ttf.glyph_raster_image(id, u16::MAX).is_some()
}

/// A vertical assembly of a delimiter TeX builds from one of cmex10's extensible recipes,
/// drawn as TeX draws it (tex.web §713): the recipe's top piece at the assembly's top, then
/// the repeated piece, the middle and the repeated piece again, the bottom piece last, each
/// piece's box (TFM height and depth) abutting the one above, so the outline holds TeX's
/// pieces in the order its DVI sets them, and Manim's SVG draws them. `top` and `bottom` are
/// the assembly's extent in output em (y up), `origin` the item's. None for a horizontal
/// assembly, a character with no recipe, or a radical whose height is not one TeX's recipe
/// makes (the layout grows TeX's delimiter recipes in whole repeats,
/// vendor/typst-layout/PATCHES.md, and a radical to any height).
fn tex_extensible(parts: &[RawItem], top: f64, bottom: f64, origin: (f64, f64)) -> Option<Path> {
    let first = parts.first()?;
    let mut chars = first.run_text.chars();
    let (Some(ch), None) = (chars.next(), chars.next()) else { return None };
    let recipe = crate::cm::recipe(ch)?;
    let [scale, b, c, d, x, _] = first.transform;
    if b != 0.0 || c != 0.0 || d != scale || parts.iter().any(|p| (p.transform[4] - x).abs() > 1e-9) {
        return None;
    }
    let size = |i: usize| crate::cm::outline(i).height + crate::cm::outline(i).depth;
    let fixed: f64 = [recipe.top, recipe.mid, recipe.bot].into_iter().flatten().map(size).sum();
    let sides = if recipe.mid.is_some() { 2.0 } else { 1.0 };
    let steps = ((top - bottom) / scale - fixed) / (sides * size(recipe.rep));
    // the layout makes the assembly at least TeX's size, a little over it where the face's
    // parts cannot meet it (a `|` of 2.404 em for TeX's 2.4, 3.642 for 3.6): the whole
    // repeats TeX's size holds; a radical it grows to any height, TeX's only when whole
    let n = (steps + 1e-3).floor();
    if n < 0.0 || ch == '√' && (steps - steps.round()).abs() > 1e-3 {
        return None;
    }
    // TeX centres a delimiter on the axis, as the layout centres the assembly; a radical's
    // top meets its rule
    let height = (fixed + sides * n * size(recipe.rep)) * scale;
    let top = if ch == '√' { top } else { (top + bottom + height) / 2.0 };
    let reps = std::iter::repeat_n(recipe.rep, n as usize);
    let pieces: Vec<usize> = recipe
        .top
        .into_iter()
        .chain(reps.clone())
        .chain(recipe.mid.into_iter().flat_map(|m| std::iter::once(m).chain(reps.clone())))
        .chain(recipe.bot)
        .collect();
    let mut path = Path::default();
    let mut y = top;
    for i in pieces {
        let o = crate::cm::outline(i);
        let baseline = y - o.height * scale;
        crate::cm::append(&mut path, o, scale, x - origin.0, baseline - origin.1);
        y = baseline - o.depth * scale;
    }
    Some(path.finish())
}

/// The text box a tag starts (`emitter::TEXT_BOX_KEY`): its index and colour.
fn text_box_mark(tag: &typst::introspection::Tag) -> Option<(usize, u32)> {
    use typst::foundations::Value;
    use typst::introspection::{MetadataElem, Tag};
    let Tag::Start(elem, _) = tag else { return None };
    let m = elem.to_packed::<MetadataElem>()?;
    let Value::Array(a) = &m.value else { return None };
    let [Value::Str(k), Value::Int(i), fill] = a.as_slice() else { return None };
    if k.as_str() != crate::emitter::TEXT_BOX_KEY {
        return None;
    }
    let rgba = match fill {
        Value::Color(c) => rgba(&Paint::Solid(c.clone())),
        _ => 0x0000_00ff,
    };
    Some((usize::try_from(*i).ok()?, rgba))
}

#[allow(clippy::too_many_arguments)]
fn walk(frame: &Frame, ts: Affine, out_affine: &Affine, tex: bool, out: &mut Vec<RawItem>, missing: &mut Missing, marks: &mut Vec<Mark>) {
    for (pos, item) in frame.items() {
        let at = ts * Affine::translate((pos.x.to_pt(), pos.y.to_pt()));
        match item {
            // A glyph assembly (a stretched delimiter, arrow or brace, built from its
            // parts) is one item: its parts' contours in one path, placed relative to the
            // first part's origin (which the item's transform carries, as a glyph's does,
            // so the f32 outline holds no large offset), with the provenance its parts share.
            FrameItem::Group(g) if g.label.is_some_and(|l| l.resolve().as_str() == typst_layout::ASSEMBLY_LABEL) => {
                let mut parts = Vec::new();
                walk(&g.frame, at * to_affine(&g.transform), out_affine, tex, &mut parts, missing, marks);
                let Some((e0, f0)) = parts.first().map(|p| (p.transform[4], p.transform[5])) else { continue };
                // the group holds the parts' text item at its origin, and a vertical assembly's
                // baseline is its bottom (it has none of its own, vendor/typst-layout
                // glyph.rs `into_frame`): the parts rise the frame's height above the origin
                let extent = *out_affine * at * to_affine(&g.transform);
                let (bottom, top) = (extent * kurbo::Point::ZERO, extent * kurbo::Point::new(0.0, -g.frame.size().y.to_pt()));
                let drawn = if tex { tex_extensible(&parts, top.y, bottom.y, (e0, f0)) } else { None };
                let path = drawn.unwrap_or_else(|| {
                    Path::concat(parts.iter().map(|p| {
                        let [a, b, c, d, e, f] = p.transform;
                        let local = [a, b, c, d, e - e0, f - f0];
                        match &p.ink {
                            Ink::Glyph(_, g) => (&*g.path, local),
                            Ink::Shape(s) | Ink::Assembly(s) => (&**s, local),
                        }
                    }))
                });
                let first = parts.into_iter().next().expect("a part");
                out.push(RawItem { ink: Ink::Assembly(Arc::new(path)), transform: [1.0, 0.0, 0.0, 1.0, e0, f0], advance: 0.0, ..first });
            }
            FrameItem::Group(g) => walk(&g.frame, at * to_affine(&g.transform), out_affine, tex, out, missing, marks),
            FrameItem::Text(t) => {
                let size = t.size.to_pt();
                let mut x = 0.0;
                let mut y = 0.0;
                let paint = rgba(&t.fill);
                let run_text: Arc<str> = t.text.as_str().into();
                let base = (*out_affine * at).as_coeffs()[5];
                for g in &t.glyphs {
                    let gx = x + g.x_offset.at(t.size).to_pt();
                    let gy = y - g.y_offset.at(t.size).to_pt();
                    let advance = g.x_advance.at(t.size).to_pt();
                    x += advance;
                    y -= g.y_advance.at(t.size).to_pt();
                    let chars = || t.text.get(g.range()).unwrap_or("\u{fffd}").chars();
                    if g.id == 0 {
                        missing.none.extend(chars());
                        continue;
                    }
                    let (key, glyph) = timed(Phase::Outline, || outline::glyph(&t.font, g.id, tex));
                    if glyph.path.is_empty() {
                        if is_picture(&t.font, g.id) {
                            missing.pictures.extend(chars());
                        }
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
                        advance: advance * a.hypot(b),
                        base,
                    });
                }
            }
            FrameItem::Shape(shape, span) => {
                let path = geometry(&shape.geometry);
                // the outline in the shape's own frame (its origin, at its size, in em with
                // y up); the item's transform carries its position, as a glyph's does, so
                // equal shapes are equal outlines wherever they stand
                let m = *out_affine * at;
                let [a, b, c, d, e, f] = m.as_coeffs();
                let linear = Affine::new([a, b, c, d, 0.0, 0.0]);
                if let Some(fill) = &shape.fill {
                    let mut closed = path.clone();
                    if !matches!(shape.geometry, Geometry::Line(_)) {
                        close_subpaths(&mut closed);
                        push_shape(out, Path::from_kurbo(&closed, &linear), (e, f), rgba(fill), *span);
                    }
                }
                if let Some(stroke) = &shape.stroke {
                    let outline = timed(Phase::Stroke, || stroke_outline(&path, stroke));
                    push_shape(out, Path::from_kurbo(&outline, &linear), (e, f), rgba(&stroke.paint), *span);
                }
            }
            // a text box's metadata (emitter.rs `tfm_text`), at the box's top left: its glyphs
            // are the caller's to place
            FrameItem::Tag(tag) => {
                if let Some((index, rgba)) = text_box_mark(tag) {
                    marks.push(Mark { index, transform: *out_affine * at, rgba, at: out.len() });
                }
            }
            // Images and links carry no typeset ink.
            FrameItem::Image(..) | FrameItem::Link(..) => {}
        }
    }
}

fn push_shape(out: &mut Vec<RawItem>, path: Path, (e, f): (f64, f64), rgba: u32, span: Span) {
    if path.is_empty() {
        return;
    }
    out.push(RawItem {
        ink: Ink::Shape(Arc::new(path)),
        transform: [1.0, 0.0, 0.0, 1.0, e, f],
        rgba,
        span,
        span_off: 0,
        text_range: 0..0,
        run_text: Arc::from(""),
        advance: 0.0,
        base: 0.0,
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
            // as Manim builds a rule from dvisvgm's <rect> (a Rectangle, flipped to y up):
            // from the lower right corner, leftwards along the bottom, then round
            let (w, h) = (size.x.to_pt(), size.y.to_pt());
            path.move_to((w, h));
            path.line_to((0.0, h));
            path.line_to((0.0, 0.0));
            path.line_to((w, 0.0));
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
    if let Some(rule) = rule_outline(path, stroke) {
        return rule;
    }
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

/// A rule (a fraction bar, a radical's vinculum: a horizontal or vertical line with butt
/// caps) as Manim builds dvisvgm's <rect> for it: from the lower right corner (y up),
/// leftwards along the bottom, then round. None for any other stroke.
fn rule_outline(path: &BezPath, stroke: &FixedStroke) -> Option<BezPath> {
    let [PathEl::MoveTo(p), PathEl::LineTo(q)] = path.elements() else { return None };
    if !matches!(stroke.cap, LineCap::Butt) || (p.x != q.x && p.y != q.y) {
        return None;
    }
    let t = stroke.thickness.to_pt() / 2.0;
    let (dx, dy) = if p.y == q.y { (0.0, t) } else { (t, 0.0) };
    let (x0, x1) = (p.x.min(q.x) - dx, p.x.max(q.x) + dx);
    let (y0, y1) = (p.y.min(q.y) - dy, p.y.max(q.y) + dy);
    // y down here: the lower edge is y1
    let mut r = BezPath::new();
    r.move_to((x1, y1));
    r.line_to((x0, y1));
    r.line_to((x0, y0));
    r.line_to((x1, y0));
    r.close_path();
    Some(r)
}

/// Ink bounds (em, y up) of an item: the exact extrema of its outline placed by `m`.
pub(crate) fn item_bounds(path: &Path, m: &[f64; 6]) -> Option<[f64; 4]> {
    path.bounds_through(*m)
}

#[cfg(test)]
mod tests {
    use kurbo::{BezPath, Point as KPoint, Shape};

    use super::*;
    use crate::{emitter, math, world};

    /// The kurbo path of `p` mapped through `m`.
    fn bez(p: &Path, m: [f64; 6]) -> BezPath {
        let [a, b, c, d, e, f] = m;
        let pt = |i: usize| {
            let (x, y) = (f64::from(p.points[2 * i]), f64::from(p.points[2 * i + 1]));
            KPoint::new(a * x + c * y + e, b * x + d * y + f)
        };
        let (mut out, mut i) = (BezPath::new(), 0);
        for &v in &p.verbs {
            match v {
                outline::MOVE => out.move_to(pt(i)),
                outline::LINE => out.line_to(pt(i)),
                outline::QUAD => out.quad_to(pt(i), pt(i + 1)),
                outline::CUBIC => out.curve_to(pt(i), pt(i + 1), pt(i + 2)),
                _ => out.close_path(),
            }
            i += match v {
                outline::MOVE | outline::LINE => 1,
                outline::QUAD => 2,
                outline::CUBIC => 3,
                _ => 0,
            };
        }
        out
    }

    fn path(ink: &Ink) -> &Path {
        match ink {
            Ink::Glyph(_, g) => &g.path,
            Ink::Shape(p) | Ink::Assembly(p) => p,
        }
    }

    /// Each glyph assembly of `tex`: the item the library makes of it, and its parts as
    /// the walk would have drawn them without the label (each part its own glyph item).
    fn assemblies(tex: &str) -> Vec<(RawItem, Vec<RawItem>)> {
        let conv = emitter::convert(tex).ok().expect(tex);
        let (doc, _) = math::equation_doc(&conv.typst);
        let w = world::shared().world(doc);
        let doc = math::compile(&w).expect(tex);
        let page = &doc.pages()[0].frame;
        let to_out = Output { origin: Point::zero(), em: 10.0, tex: true }.affine();
        let mut merged = Vec::new();
        walk(page, Affine::IDENTITY, &to_out, true, &mut merged, &mut Missing::default(), &mut Vec::new());
        let mut parts = Vec::new();
        fn find(frame: &Frame, ts: Affine, to_out: &Affine, out: &mut Vec<Vec<RawItem>>) {
            for (pos, item) in frame.items() {
                let at = ts * Affine::translate((pos.x.to_pt(), pos.y.to_pt()));
                if let FrameItem::Group(g) = item {
                    let inner = at * to_affine(&g.transform);
                    if g.label.is_some_and(|l| l.resolve().as_str() == typst_layout::ASSEMBLY_LABEL) {
                        let mut p = Vec::new();
                        walk(&g.frame, inner, to_out, true, &mut p, &mut Missing::default(), &mut Vec::new());
                        out.push(p);
                    } else {
                        find(&g.frame, inner, to_out, out);
                    }
                }
            }
        }
        find(page, Affine::IDENTITY, &to_out, &mut parts);
        let merged: Vec<RawItem> = merged.into_iter().filter(|i| matches!(i.ink, Ink::Assembly(_))).collect();
        assert_eq!(merged.len(), parts.len(), "{tex}");
        merged.into_iter().zip(parts).collect()
    }

    /// The fourteen constructs the item-5 survey drew, and the stretched bars whose parts
    /// Palladion Math rewinds (fonts/README-PalladionMath.txt, change 8).
    const CONSTRUCTS: [&str; 18] = [
        r"\overrightarrow{AB}",
        r"\overleftrightarrow{AB}",
        r"\overleftarrow{ABCDEF}",
        r"\xrightarrow{\text{long label}}",
        r"\xlongequal{abc}",
        r"\xrightarrow{abcdef}",
        r"\left\{ \begin{matrix} a \\ b \\ c \\ d \end{matrix} \right.",
        r"\left| \frac{\frac{a}{b}}{c} \right|",
        r"\begin{pmatrix} a \\ b \\ c \\ d \end{pmatrix}",
        r"\begin{cases} a & b \\ c & d \\ e & f \end{cases}",
        r"\overbrace{a+b+c+d+e+f+g+h+i+j+k+l+m+n+o+p}",
        r"\sqrt{\frac{\frac{\frac{a}{b}}{\frac{c}{d}}}{\frac{\frac{a}{b}}{\frac{c}{d}}}}",
        r"\left( \frac{\frac{\frac{a}{b}}{\frac{c}{d}}}{\frac{\frac{a}{b}}{\frac{c}{d}}} \right)",
        r"\left\lfloor \frac{\frac{\frac{a}{b}}{\frac{c}{d}}}{\frac{\frac{a}{b}}{\frac{c}{d}}} \right\rfloor",
        r"\left| \begin{matrix} a \\ b \\ c \\ d \\ e \end{matrix} \right|",
        r"\left\| \begin{matrix} a \\ b \\ c \\ d \\ e \end{matrix} \right\|",
        r"\left. \begin{matrix} a \\ b \\ c \\ d \\ e \end{matrix} \middle\mid x \right.",
        r"\left⦀ \begin{matrix} a \\ b \\ c \\ d \\ e \end{matrix} \right⦀",
    ];

    /// Whether `p` is filled under the non-zero rule.
    fn filled(p: &BezPath, at: KPoint) -> bool {
        p.winding(at) != 0
    }

    /// The parts' contours in the layout's order, relative to the first part: what an
    /// assembly is drawn with unless TeX builds it from a recipe.
    fn parts_merged(parts: &[RawItem]) -> Path {
        let [_, _, _, _, e0, f0] = parts[0].transform;
        Path::concat(parts.iter().map(|p| {
            let [a, b, c, d, e, f] = p.transform;
            (path(&p.ink), [a, b, c, d, e - e0, f - f0])
        }))
    }

    #[test]
    fn an_assembly_fills_the_union_of_its_parts() {
        // the merged outline, sampled on a grid over its bounds (offset so that no sample
        // lies on an edge the parts share), against the union of the parts' own fills; a
        // delimiter TeX builds from a recipe is drawn from TeX's pieces instead (below)
        for tex in CONSTRUCTS {
            let found = assemblies(tex);
            assert!(!found.is_empty(), "{tex}: no assembly");
            for (merged, parts) in found {
                if *path(&merged.ink) != parts_merged(&parts) {
                    continue;
                }
                let one = bez(path(&merged.ink), merged.transform);
                let each: Vec<BezPath> = parts.iter().map(|p| bez(path(&p.ink), p.transform)).collect();
                for p in &each {
                    assert!(p.area() > 0.0, "{tex}: a part winds the other way");
                }
                let [x0, y0, x1, y1] = path(&merged.ink).bounds_through(merged.transform).expect(tex);
                let step = ((x1 - x0) * (y1 - y0) / 20_000.0).sqrt().max(0.002);
                let (nx, ny) = (((x1 - x0) / step) as usize + 2, ((y1 - y0) / step) as usize + 2);
                let (mut inside, mut differ) = (0, 0);
                for j in 0..ny {
                    for i in 0..nx {
                        let at = KPoint::new(x0 - step + (i as f64 + 0.618_034) * step, y0 - step + (j as f64 + 0.414_214) * step);
                        let union = each.iter().any(|p| filled(p, at));
                        inside += usize::from(union);
                        differ += usize::from(union != filled(&one, at));
                    }
                }
                assert!(inside > 100, "{tex}: {inside} samples inside");
                assert_eq!(differ, 0, "{tex}: {differ} of {} samples differ ({inside} inside)", nx * ny);
            }
        }
    }

    #[test]
    fn an_assembly_draws_its_parts_in_the_layouts_order() {
        // the parts' contours in the order the layout placed the parts, every time
        for tex in CONSTRUCTS {
            let first = assemblies(tex);
            let again = assemblies(tex);
            for ((merged, parts), (merged2, _)) in first.iter().zip(&again) {
                let [_, _, _, _, e0, f0] = parts[0].transform;
                let recipe = parts[0].run_text.chars().next().and_then(crate::cm::recipe);
                if recipe.is_none() {
                    assert_eq!(path(&merged.ink), &parts_merged(parts), "{tex}");
                }
                assert_eq!(path(&merged.ink), path(&merged2.ink), "{tex}");
                assert_eq!(merged.transform, [1.0, 0.0, 0.0, 1.0, e0, f0], "{tex}");
            }
        }
    }

    #[test]
    fn a_tex_delimiter_is_drawn_from_its_recipe_top_first() {
        // a stretched delimiter that TeX builds from cmex10's recipe is TeX's pieces: whole
        // repeats, the top piece first (as the DVI sets them), spanning what the face's
        // parts span
        let mut drawn = 0;
        for tex in CONSTRUCTS {
            for (merged, parts) in assemblies(tex) {
                let Some(ch) = parts[0].run_text.chars().next() else { continue };
                let Some(r) = crate::cm::recipe(ch) else { continue };
                let p = path(&merged.ink);
                if ch == '√' && *p == parts_merged(&parts) {
                    continue; // the layout grows a radical to any height, not in whole repeats
                }
                drawn += 1;
                let scale = parts[0].transform[0];
                let o = crate::cm::outline;
                let contours = p.verbs.iter().filter(|&&v| v == outline::MOVE).count();
                let fixed: usize = [r.top, r.mid, r.bot].into_iter().flatten().map(|i| o(i).contours()).sum();
                let per = o(r.rep).contours() * if r.mid.is_some() { 2 } else { 1 };
                assert!(contours >= fixed && (contours - fixed) % per == 0, "{tex}: {contours} contours");
                let (x, _) = o(r.top.unwrap_or(r.rep)).first_point();
                let dx = parts[0].transform[4] - merged.transform[4];
                assert!((f64::from(p.points[0]) - (x * scale + dx)).abs() < 1e-5, "{tex}: starts elsewhere");
                let ink = |p: &Path, t: [f64; 6]| p.bounds_through(t).expect(tex);
                let [_, y0, _, y1] = ink(p, merged.transform);
                let union = parts.iter().map(|q| ink(path(&q.ink), q.transform)).fold([f64::MAX, f64::MIN], |u, b| [u[0].min(b[1]), u[1].max(b[3])]);
                assert!((y0 - union[0]).abs() < 0.03 && (y1 - union[1]).abs() < 0.03, "{tex}: spans {y0}..{y1}, parts {union:?}");
            }
        }
        assert!(drawn >= 10, "{drawn} delimiters drawn from recipes");
    }

    #[test]
    fn a_drawn_glyph_stays_clear_of_its_neighbours() {
        // the layout keeps the face's advances, so a Computer Modern character wider than
        // its glyph's box (msbm's arrows in \mathbb's lowercase slots, \diagup's 0.889 em
        // in a 0.5 em box) keeps the face's outline rather than cross the next glyph
        for tex in [r"\mathbb{xx}", r"\mathbb{yy}", r"\mathbb{99}", r"\mathcal{jj}", r"\diagup\diagup", r"xx", r"\mathbb{RR}"] {
            let conv = emitter::convert(tex).ok().expect(tex);
            let (doc, _) = math::equation_doc(&conv.typst);
            let w = world::shared().world(doc);
            let doc = math::compile(&w).expect(tex);
            let to_out = Output { origin: Point::zero(), em: 10.0, tex: true }.affine();
            let mut items = Vec::new();
            walk(&doc.pages()[0].frame, Affine::IDENTITY, &to_out, true, &mut items, &mut Missing::default(), &mut Vec::new());
            let mut inks: Vec<[f64; 4]> = items.iter().map(|it| path(&it.ink).bounds_through(it.transform).expect(tex)).collect();
            assert_eq!(inks.len(), 2, "{tex}");
            inks.sort_by(|a, b| a[0].total_cmp(&b[0]));
            assert!(inks[0][2] <= inks[1][0] + 0.01, "{tex}: the first glyph's ink ends at {}, the second's starts at {}", inks[0][2], inks[1][0]);
        }
    }

    #[test]
    fn an_assembly_takes_the_provenance_its_parts_share() {
        for tex in CONSTRUCTS {
            for (merged, parts) in assemblies(tex) {
                // what attribution reads (math.rs: `text_glyph`, `resolve`) is the same for
                // every part and for the item
                let key = |p: &RawItem| (p.span, p.span_off, p.text_range.clone());
                for p in &parts {
                    assert_eq!(key(p), key(&parts[0]), "{tex}: parts name different sources");
                }
                assert_eq!(key(&merged), key(&parts[0]), "{tex}");
            }
        }
    }

    #[test]
    fn an_extensible_takes_no_more_extenders_than_its_length_needs() {
        // two letters under an arrow need a handful of extenders (Typst's loop, an ulp
        // short of the target, added them up to its cap of 38)
        let found = assemblies(r"\overrightarrow{AB}");
        assert_eq!(found.len(), 1);
        assert!(found[0].1.len() < 15, "{} parts", found[0].1.len());
    }

    #[test]
    fn an_assembly_far_from_the_origin_keeps_its_shape() {
        // the outline is in the assembly's own coordinates; the offset rides on the item
        let found = assemblies(r"\hspace{100000em} \left| \begin{matrix} a \\ b \\ c \\ d \\ e \end{matrix} \right|");
        assert_eq!(found.len(), 2);
        for (merged, _) in found {
            let [x0, _, x1, _] = path(&merged.ink).bounds;
            assert!((x1 - x0 - 0.043).abs() < 1e-3, "bar {} em wide", x1 - x0);
            assert!(merged.transform[4] > 99_000.0);
        }
    }

    #[test]
    fn a_label_in_the_source_makes_no_assembly() {
        // `\label` writes a label literal, which cannot hold the assembly label's space
        let forged = r"\text{\colorbox{red}{AB}\label{palladion-assembly}}";
        assert!(assemblies(forged).is_empty(), "{forged}");
        // with the space it is no label literal at all: text, or an error, never a group
        let spaced = r"\text{\colorbox{red}{AB}\label{palladion assembly}}";
        if let Ok(conv) = emitter::convert(spaced) {
            let (doc, _) = math::equation_doc(&conv.typst);
            if math::compile(&world::shared().world(doc)).is_ok() {
                assert!(assemblies(spaced).is_empty(), "{spaced}");
            }
        }
    }
}
