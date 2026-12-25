//! `pld-svg-draws SIDE OUT FILE...`: each SVG file as `palladion_vector` imports it, as OUT/<name>.draws: words and
//! numbers apart by white space, in the order drawn, for a picture whose longer side is SIDE pixels (0: the size the
//! file gives).
//!
//!     size WIDTH HEIGHT                    in whole pixels
//!     note TEXT                            to the line's end: what the list lacks or the import reports
//!     draw
//!       path N  M x y | L x y | Q (2) | C (3) | Z ...   N verbs, in the path's own coordinates
//!       to a b c d e f                     from there to pixels, y down
//!       rule nonzero|evenodd
//!       stroke WIDTH JOIN CAP LIMIT        only of a stroke: the width in pixels
//!       color r g b                        or
//!       linear|radial SPREAD encoded|linear  a b c d e f  x0 y0 r0  x1 y1 r1  N  (place r g b a)...
//!                                          its own coordinates to the path's; its circles at 0 and 1; its stops
//!       opacity A
//!     group OPACITY BLEND plain|isolated open|clipped none|alpha|luminance
//!     ... mask ... close                   its draws, the first of them its clip; then with a mask, the mask's
//!     end
//!
//! A stroke that a dash cuts, or whose map to pixels is not a uniform scale, is outlined here and filled.
use std::fmt::Write as _;
use std::path::Path as File;

use kurbo::{Affine, BezPath, PathEl, Shape};
use palladion_vector::svg::{
    Blend, Cap, Document, Ends, Fonts, Join, Kind, NodeId, Paint, Path, Spread, Stop, Stroke, Use, import,
};
use palladion_vector::shape::FillRule;

struct Draws<'a> {
    document: &'a Document,
    notes: Vec<String>,
    draws: Vec<Item>,
}

enum Item {
    Draw(String, f64), // all but the opacity
    Border(String),
}

fn numbers(v: &[f64]) -> String {
    v.iter().map(|x| format!(" {x}")).collect()
}

fn verbs(path: &BezPath) -> String {
    let mut out = format!("path {}", path.elements().len());
    for e in path.elements() {
        let (verb, points) = match *e {
            PathEl::MoveTo(p) => ("M", vec![p]),
            PathEl::LineTo(p) => ("L", vec![p]),
            PathEl::QuadTo(a, p) => ("Q", vec![a, p]),
            PathEl::CurveTo(a, b, p) => ("C", vec![a, b, p]),
            PathEl::ClosePath => ("Z", vec![]),
        };
        write!(out, " {verb}{}", points.iter().map(|p| numbers(&[p.x, p.y])).collect::<String>()).unwrap();
    }
    out
}

fn color(s: &Stop) -> [f64; 4] {
    let c = s.color;
    [f64::from(c.r) / 255.0, f64::from(c.g) / 255.0, f64::from(c.b) / 255.0, s.opacity]
}

/// The scale of a map that keeps every shape's proportions.
fn uniform(m: Affine) -> Option<f64> {
    let [a, b, c, d, ..] = m.as_coeffs();
    let s = a.hypot(b);
    let same = |p: f64, q: f64| (p - q).abs() <= 1e-9 * s;
    ((same(a, d) && same(b, -c)) || (same(a, -d) && same(b, c))).then_some(s)
}

impl Draws<'_> {
    fn node(&mut self, id: NodeId, above: Affine) {
        let node = &self.document.nodes[id];
        let to = above * node.place;
        let first = self.draws.len();
        match &node.kind {
            Kind::Path(p) => {
                if p.visible {
                    if !p.antialias {
                        self.notes.push("outside: drawn without antialiasing".into());
                    }
                    self.path(id, p, to);
                }
            }
            Kind::Image(_) => self.notes.push("outside: a raster image".into()),
            _ => node.children.iter().for_each(|&c| self.node(c, to)),
        }
        // An effect on nothing is nothing; an opacity on one draw is the draw's.
        if self.draws.len() == first {
            return;
        }
        if !node.filters.is_empty() {
            self.notes.push("outside: a filter".into());
        }
        if node.clip.is_none() && node.mask.is_none() && node.blend == Blend::Normal {
            match &mut self.draws[first..] {
                [Item::Draw(_, opacity)] => return *opacity *= node.opacity,
                _ if node.opacity == 1.0 && !node.isolate => return,
                _ => {}
            }
        }
        let content = self.draws.split_off(first);
        self.group(id, content, to);
    }

    /// A node's own effects around its content.
    fn group(&mut self, id: NodeId, mut content: Vec<Item>, to: Affine) {
        let document = self.document;
        let node = &document.nodes[id];
        let border = |s: String| Item::Border(s);
        let solid = |path: &BezPath, even_odd: bool| {
            let rule = if even_odd { "evenodd" } else { "nonzero" };
            Item::Draw(format!("draw\n  {}\n  to{}\n  rule {rule}\n  color 0 0 0\n", verbs(path), numbers(&to.as_coeffs())), 1.0)
        };
        let mut clip = None;
        if let Some(u) = &node.clip {
            match document.clip_region(&document.clips(u, id)) {
                Ok(region) => clip = region.map(|r| solid(&r.path, r.rule == FillRule::EvenOdd)),
                Err(e) => self.notes.push(format!("outside: a clip, {e}")),
            }
        }
        // All but the innermost of a chain of masks are groups of their own.
        let masks = match &node.mask {
            Some(u) => match document.masks(u, id) {
                Some(masks) => masks,
                None => return,
            },
            None => Vec::new(),
        };
        let blend = match node.blend {
            Blend::Normal => "normal",
            Blend::Multiply => "multiply",
            Blend::Screen => "screen",
            Blend::Darken => "darken",
            Blend::Lighten => "lighten",
            Blend::Overlay => "overlay",
            Blend::SoftLight => "soft-light",
            Blend::HardLight => "hard-light",
            Blend::ColorDodge => "color-dodge",
            Blend::ColorBurn => "color-burn",
            Blend::Difference => "difference",
            Blend::Exclusion => "exclusion",
            Blend::Hue => "hue",
            Blend::Saturation => "saturation",
            Blend::Color => "color",
            Blend::Luminosity => "luminosity",
            Blend::PlusLighter => {
                self.notes.push("outside: the blend mode plus-lighter".into());
                "normal"
            }
        };
        let mut open = |all: &mut Vec<Item>, opacity: f64, blend: &str, isolate: bool, clip: Option<Item>, mask: &str| {
            let (isolate, clipped) = (if isolate { "isolated" } else { "plain" }, if clip.is_some() { "clipped" } else { "open" });
            all.push(border(format!("group {opacity} {blend} {isolate} {clipped} {mask}")));
            all.extend(clip);
        };
        if masks.is_empty() {
            open(&mut self.draws, node.opacity, blend, node.isolate, clip, "none");
            self.draws.append(&mut content);
            self.draws.push(border("close".into()));
            return;
        }
        let last = masks.len() - 1;
        for (k, (mask, region, map)) in masks.into_iter().enumerate() {
            let Kind::Mask(m) = &document.nodes[mask].kind else { unreachable!() };
            if m.linear_light && !m.alpha {
                self.notes.push("outside: a mask of linear light".into());
            }
            let first = self.draws.len();
            let (opacity, blend) = if k == last { (node.opacity, blend) } else { (1.0, "normal") };
            open(&mut self.draws, opacity, blend, false, clip.take(), if m.alpha { "alpha" } else { "luminance" });
            self.draws.append(&mut content);
            self.draws.push(border("mask".into()));
            open(&mut self.draws, 1.0, "normal", false, Some(solid(&region.to_path(0.1), false)), "none");
            for &c in &document.nodes[mask].children {
                self.node(c, to * map);
            }
            self.draws.push(border("close".into()));
            self.draws.push(border("close".into()));
            content = self.draws.split_off(first);
        }
        self.draws.append(&mut content);
    }

    fn path(&mut self, id: NodeId, p: &Path, to: Affine) {
        let fill = |all: &mut Self| {
            if let Some(f) = &p.fill {
                all.draw(id, &p.outline, to, f.even_odd, "", &f.paint, f.opacity);
            }
        };
        let stroke = |all: &mut Self| {
            if let Some(s) = &p.stroke {
                let (outline, line) = stroked(&p.outline, s, to);
                all.draw(id, &outline, to, false, &line, &s.paint, s.opacity);
            }
        };
        if p.stroke_first {
            stroke(self);
            fill(self);
        } else {
            fill(self);
            stroke(self);
        }
    }

    fn draw(&mut self, id: NodeId, path: &BezPath, to: Affine, even_odd: bool, stroke: &str, paint: &Paint, opacity: f64) {
        let (paint, own) = match paint {
            Paint::Color(c) => {
                (format!("color{}", numbers(&[c.r, c.g, c.b].map(|v| f64::from(v) / 255.0))), 1.0)
            }
            Paint::Server(u) => match self.server(id, u) {
                Some(p) => p,
                None => return,
            },
        };
        let rule = if even_odd { "evenodd" } else { "nonzero" };
        let text =
            format!("draw\n  {}\n  to{}\n  rule {rule}\n{stroke}  {paint}\n", verbs(path), numbers(&to.as_coeffs()));
        self.draws.push(Item::Draw(text, opacity * own));
    }

    /// The paint and what it adds to the opacity; `None` where it doesn't draw.
    fn server(&mut self, id: NodeId, u: &Use) -> Option<(String, f64)> {
        let Kind::Gradient(g) = &self.document.nodes[u.node].kind else {
            self.notes.push("outside: a pattern".into());
            return None;
        };
        if let Some(s) = self.document.solid(u.node) {
            let [r, g, b, a] = color(&s);
            return Some((format!("color{}", numbers(&[r, g, b])), a));
        }
        let place = self.document.gradient_map(u, id)?;
        let ramp = self.document.ramp(u.node);
        let (kind, ends) = match g.ends {
            Ends::Linear(a, b) => ("linear", [a.x, a.y, 0.0, b.x, b.y, 0.0]),
            Ends::Radial { center: c, radius, focus: f, focus_radius } => {
                ("radial", [f.x, f.y, focus_radius, c.x, c.y, radius])
            }
        };
        let spread = match g.spread {
            Spread::Pad => "pad",
            Spread::Reflect => "reflect",
            Spread::Repeat => "repeat",
        };
        let light = if g.linear_light { "linear" } else { "encoded" };
        let mut out = format!("{kind} {spread} {light} {} {}  {}", numbers(&place.as_coeffs()), numbers(&ends), ramp.len());
        for s in &ramp {
            write!(out, " {}{}", numbers(&[s.offset]), numbers(&color(s))).unwrap();
        }
        Some((out, 1.0))
    }
}

/// What is drawn of a stroke: the path itself and its `stroke` line, or its outline to fill.
fn stroked(path: &BezPath, s: &Stroke, to: Affine) -> (BezPath, String) {
    let cap = match s.cap {
        Cap::Butt => "butt",
        Cap::Round => "round",
        Cap::Square => "square",
    };
    let (join, limit) = match s.join {
        Join::Miter(limit) => ("miter", limit),
        Join::MiterClip(limit) => ("clip", limit),
        Join::Round => ("round", 4.0),
        Join::Bevel => ("bevel", 4.0),
    };
    if let Some(k) = uniform(to).filter(|_| s.dash.is_empty() && join != "clip") {
        return (path.clone(), format!("  stroke {} {join} {cap} {limit}\n", s.width * k));
    }
    let style = kurbo::Stroke {
        width: s.width,
        join: match s.join {
            Join::Round => kurbo::Join::Round,
            Join::Bevel => kurbo::Join::Bevel,
            _ => kurbo::Join::Miter,
        },
        miter_limit: limit,
        start_cap: match s.cap {
            Cap::Butt => kurbo::Cap::Butt,
            Cap::Round => kurbo::Cap::Round,
            Cap::Square => kurbo::Cap::Square,
        },
        end_cap: match s.cap {
            Cap::Butt => kurbo::Cap::Butt,
            Cap::Round => kurbo::Cap::Round,
            Cap::Square => kurbo::Cap::Square,
        },
        dash_pattern: s.dash.iter().copied().collect(),
        dash_offset: s.dash_offset,
    };
    let [a, b, c, d, ..] = to.as_coeffs();
    let fine = 0.01 / a.hypot(b).max(c.hypot(d)).max(1e-9);
    (kurbo::stroke(path.iter(), &style, &kurbo::StrokeOpts::default(), fine), String::new())
}

fn main() {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let [side, out, files @ ..] = &args[..] else { panic!("usage: pld-svg-draws SIDE OUT FILE...") };
    let side: f64 = side.parse().unwrap();
    let fonts = Fonts::new([]);
    for file in files {
        let import = match import(&std::fs::read(file).unwrap(), &fonts) {
            Ok(import) => import,
            Err(e) => {
                eprintln!("{file}: {e}");
                continue;
            }
        };
        let [w, h] = import.document.size;
        let scale = if side > 0.0 { side / w.max(h) } else { 1.0 };
        // As pld-svg-judge, in binary32: the size must be the same.
        let pixels = |v: f64| ((v as f32 * scale as f32).ceil() as u32).max(1);
        let mut all = Draws { document: &import.document, notes: Vec::new(), draws: Vec::new() };
        all.node(import.document.root, Affine::scale(scale));
        let mut text = format!("size {} {}\n", pixels(w), pixels(h));
        for r in &import.reports {
            all.notes.push(format!("{} {}: {}", r.code, r.name, r.text.replace('\n', " ")));
        }
        all.notes.dedup();
        all.notes.iter().for_each(|n| writeln!(text, "note {n}").unwrap());
        for item in &all.draws {
            match item {
                Item::Draw(draw, opacity) => writeln!(text, "{draw}  opacity {opacity}").unwrap(),
                Item::Border(line) => writeln!(text, "{line}").unwrap(),
            }
        }
        text += "end\n";
        let name = File::new(file).file_stem().unwrap().to_string_lossy();
        std::fs::write(File::new(out).join(format!("{name}.draws")), text).unwrap();
    }
}
