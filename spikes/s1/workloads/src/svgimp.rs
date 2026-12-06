//! SVG import through usvg: flattens a tree to a list of draws in SVG root coordinates.
//! Nested group transforms are folded into each draw's local transform, nested group opacity
//! into draw opacity; strokes are expanded to fills. Anything PDL cannot express is dropped and
//! counted in `Drops`.
use crate::geom::{self, StrokeStyle};
use crate::pdl::{Affine, Draw, Paint};
use std::collections::BTreeMap;

#[derive(Default, Debug, Clone)]
pub struct Drops {
    pub counts: BTreeMap<String, usize>,
}
impl Drops {
    pub fn add(&mut self, k: impl Into<String>) {
        *self.counts.entry(k.into()).or_default() += 1;
    }
    pub fn merge(&mut self, o: &Drops) {
        for (k, v) in &o.counts {
            *self.counts.entry(k.clone()).or_default() += v;
        }
    }
    pub fn json(&self) -> serde_json::Value {
        serde_json::to_value(&self.counts).unwrap()
    }
}

pub struct Svg {
    pub width: f64,
    pub height: f64,
    pub draws: Vec<Draw>,
    pub drops: Drops,
}

pub fn load(path: &std::path::Path) -> Svg {
    let data = std::fs::read(path).unwrap_or_else(|e| panic!("{}: {e}", path.display()));
    parse(&data, &path.display().to_string())
}

pub fn parse(data: &[u8], name: &str) -> Svg {
    let opt = usvg::Options::default();
    let tree = usvg::Tree::from_data(data, &opt).unwrap_or_else(|e| panic!("{name}: {e}"));
    let mut drops = Drops::default();
    // Text is not converted (usvg built without its text feature); count source elements.
    let src = String::from_utf8_lossy(data);
    let n_text = src.matches("<text").count();
    if n_text > 0 {
        drops.counts.insert("text elements".into(), n_text);
    }
    let mut draws = vec![];
    walk(tree.root(), 1.0, &mut draws, &mut drops);
    Svg { width: tree.size().width() as f64, height: tree.size().height() as f64, draws, drops }
}

fn aff(t: usvg::Transform) -> Affine {
    Affine([t.sx, t.ky, t.kx, t.sy, t.tx, t.ty].map(|v| v as f64))
}

fn walk(g: &usvg::Group, opacity: f32, out: &mut Vec<Draw>, drops: &mut Drops) {
    let opacity = opacity * g.opacity().get();
    for f in g.filters() {
        for p in f.primitives() {
            use usvg::filter::Kind as K;
            let k = match p.kind() {
                K::GaussianBlur(_) => "blur",
                K::DropShadow(_) => "dropshadow",
                K::Offset(_) => "offset",
                K::ColorMatrix(_) => "colormatrix",
                K::Flood(_) => "flood",
                K::Composite(_) => "composite",
                K::Blend(_) => "blend",
                K::Merge(_) => "merge",
                _ => "other",
            };
            drops.add(format!("filter primitive {k} (filter dropped, content kept)"));
        }
    }
    if g.mask().is_some() {
        drops.add("mask (dropped, content kept unmasked)");
    }
    if g.clip_path().is_some() {
        drops.add("clip-path inside source art (dropped, content kept unclipped)");
    }
    if g.blend_mode() != usvg::BlendMode::Normal {
        drops.add("blend mode (treated as normal)");
    }
    for n in g.children() {
        match n {
            usvg::Node::Group(c) => walk(c, opacity, out, drops),
            usvg::Node::Path(p) => path(p, opacity, out, drops),
            usvg::Node::Image(_) => drops.add("image"),
            usvg::Node::Text(_) => drops.add("text node"),
        }
    }
}

fn rgba(c: usvg::Color, a: f32) -> [u8; 4] {
    [c.red, c.green, c.blue, (a * 255.0).round().clamp(0.0, 255.0) as u8]
}

fn stops(s: &[usvg::Stop]) -> Vec<(f32, [u8; 4])> {
    s.iter().map(|s| (s.offset().get(), rgba(s.color(), s.opacity().get()))).collect()
}

fn spread(s: usvg::SpreadMethod) -> u32 {
    match s {
        usvg::SpreadMethod::Pad => 0,
        usvg::SpreadMethod::Reflect => 1,
        usvg::SpreadMethod::Repeat => 2,
    }
}

pub fn paint(p: &usvg::Paint, drops: &mut Drops) -> Option<Paint> {
    Some(match p {
        usvg::Paint::Color(c) => Paint::solid(rgba(*c, 1.0)),
        usvg::Paint::LinearGradient(g) => Paint::linear([g.x1(), g.y1()], [g.x2(), g.y2()], stops(g.stops()), aff(g.transform()), spread(g.spread_method())),
        usvg::Paint::RadialGradient(g) => Paint::radial([g.cx(), g.cy()], g.r().get(), [g.fx(), g.fy()], g.fr().get(), stops(g.stops()), aff(g.transform()), spread(g.spread_method())),
        usvg::Paint::Pattern(_) => {
            drops.add("pattern paint (draw dropped)");
            return None;
        }
    })
}

fn path(p: &usvg::Path, opacity: f32, out: &mut Vec<Draw>, drops: &mut Drops) {
    if !p.is_visible() {
        return;
    }
    let data = geom::from_usvg(p.data());
    let local = aff(p.abs_transform());
    let mut fill = None;
    if let Some(fl) = p.fill() {
        if let Some(pt) = paint(fl.paint(), drops) {
            let rule = if fl.rule() == usvg::FillRule::EvenOdd { 1 } else { 0 };
            fill = Some(Draw { path: data.clone(), paint: pt, fill_rule: rule, local, opacity: opacity * fl.opacity().get(), stroke_width: None });
        }
    }
    let mut stroke = None;
    if let Some(s) = p.stroke() {
        if let Some(pt) = paint(s.paint(), drops) {
            let mut st = StrokeStyle::new(s.width().get() as f64);
            st.join = match s.linejoin() {
                usvg::LineJoin::Miter | usvg::LineJoin::MiterClip => kurbo::Join::Miter,
                usvg::LineJoin::Round => kurbo::Join::Round,
                usvg::LineJoin::Bevel => kurbo::Join::Bevel,
            };
            st.cap = match s.linecap() {
                usvg::LineCap::Butt => kurbo::Cap::Butt,
                usvg::LineCap::Round => kurbo::Cap::Round,
                usvg::LineCap::Square => kurbo::Cap::Square,
            };
            st.miter_limit = s.miterlimit().get() as f64;
            if let Some(d) = s.dasharray() {
                st.dashes = d.iter().map(|&v| v as f64).collect();
                st.dash_offset = s.dashoffset() as f64;
            }
            let outline = geom::stroke(&data, &st);
            stroke = Some(Draw { path: outline, paint: pt, fill_rule: 0, local, opacity: opacity * s.opacity().get(), stroke_width: Some(st.width as f32) });
        }
    }
    let (a, b) = if p.paint_order() == usvg::PaintOrder::StrokeAndFill { (stroke, fill) } else { (fill, stroke) };
    out.extend(a);
    out.extend(b);
}
