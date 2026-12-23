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
//!       blend MODE                         only of one that isn't normal
//!       color r g b                        or
//!       linear|radial SPREAD encoded|linear  a b c d e f  x0 y0 r0  x1 y1 r1  N  (place r g b a)...
//!                                          its own coordinates to the path's; its circles at 0 and 1; its stops
//!       opacity A
//!     group OPACITY BLEND plain|isolated open|clipped none|alpha|luminance
//!     ... mask ... close                   its draws, the first of them its clip; then with a mask, the mask's
//!     end
//!
//! What to draw is `palladion_vector`'s to say (`svg/lower.rs`): resolved paints, filters as items, one region for a
//! clip, outlines for strokes that no width can say.
use std::fmt::Write as _;
use std::path::Path as File;

use kurbo::{Affine, BezPath, PathEl};
use palladion_vector::shape::FillRule;
use palladion_vector::svg::lower::{Draw, Ground, Group, Ink, Item};
use palladion_vector::svg::{Blend, Cap, Color, Ends, Fonts, Join, Spread, import};

#[derive(Default)]
struct List {
    notes: Vec<String>,
    text: String,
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

fn codes(c: Color) -> [f64; 3] {
    [c.r, c.g, c.b].map(|v| f64::from(v) / 255.0)
}

fn mode(b: Blend) -> &'static str {
    match b {
        Blend::Normal => "normal",
        Blend::PlusLighter => "plus",
        Blend::Screen => "screen",
        Blend::Multiply => "multiply",
        Blend::Darken => "darken",
        Blend::Lighten => "lighten",
        Blend::Overlay => "overlay",
        Blend::SoftLight => "soft-light",
        b => unreachable!("{b} is refused"),
    }
}

impl List {
    fn items(&mut self, items: &[Item], to: Affine) {
        for item in items {
            match item {
                Item::Draw(d) => self.draw(d, to * d.place),
                Item::Group(g) => self.group(g, to * g.place),
            }
        }
    }

    fn group(&mut self, g: &Group, to: Affine) {
        if g.clip.is_none() && g.mask.is_none() && g.opacity == 1.0 && g.blend == Blend::Normal && !g.isolate {
            return self.items(&g.items, to);
        }
        if g.mask.as_ref().is_some_and(|m| m.linear_light && !m.alpha) {
            self.notes.push("outside: a mask of linear light".into());
        }
        let isolate = if g.isolate { "isolated" } else { "plain" };
        let clip = if g.clip.is_some() { "clipped" } else { "open" };
        let mask = g.mask.as_ref().map_or("none", |m| if m.alpha { "alpha" } else { "luminance" });
        writeln!(self.text, "group {} {} {isolate} {clip} {mask}", g.opacity, mode(g.blend)).unwrap();
        if let Some(r) = &g.clip {
            self.shape(&r.path, r.rule, to);
            self.text += "  color 0 0 0\n  opacity 1\n";
        }
        self.items(&g.items, to);
        if let Some(m) = &g.mask {
            self.text += "mask\n";
            self.items(&m.items, to);
        }
        self.text += "close\n";
    }

    fn shape(&mut self, path: &BezPath, rule: FillRule, to: Affine) {
        let rule = if rule == FillRule::EvenOdd { "evenodd" } else { "nonzero" };
        writeln!(self.text, "draw\n  {}\n  to{}\n  rule {rule}", verbs(path), numbers(&to.as_coeffs())).unwrap();
    }

    fn draw(&mut self, d: &Draw, to: Affine) {
        let paint = match &d.paint {
            Ground::Color(c) => format!("color{}", numbers(&codes(*c))),
            Ground::Gradient(g) => {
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
                let (place, count) = (numbers(&g.place.as_coeffs()), g.stops.len());
                let mut out = format!("{kind} {spread} {light} {place} {}  {count}", numbers(&ends));
                for s in &g.stops {
                    let [r, g, b] = codes(s.color);
                    write!(out, " {}", numbers(&[s.offset, r, g, b, s.opacity])).unwrap();
                }
                out
            }
            Ground::Pixels(_) => return self.notes.push("outside: a raster image".into()),
            Ground::Soft(_) => return self.notes.push("outside: a blurred picture".into()),
        };
        let rule = if let Ink::Fill(rule) = d.ink { rule } else { FillRule::NonZero };
        self.shape(&d.outline, rule, to);
        if let Ink::Stroke { width, cap, join } = d.ink {
            let cap = match cap {
                Cap::Butt => "butt",
                Cap::Round => "round",
                Cap::Square => "square",
            };
            let (join, limit) = match join {
                Join::Miter(limit) | Join::MiterClip(limit) => ("miter", limit),
                Join::Round => ("round", 4.0),
                Join::Bevel => ("bevel", 4.0),
            };
            let width = width * to.determinant().abs().sqrt();
            writeln!(self.text, "  stroke {width} {join} {cap} {limit}").unwrap();
        }
        if d.blend != Blend::Normal {
            writeln!(self.text, "  blend {}", mode(d.blend)).unwrap();
        }
        writeln!(self.text, "  {paint}\n  opacity {}", d.opacity).unwrap();
    }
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
        let lowered = import.document.lower();
        let mut list = List::default();
        list.items(&lowered.items, Affine::scale(scale));
        // What is drawn otherwise than the file says says nothing about who draws it.
        list.notes.extend(lowered.refused.iter().chain(&lowered.altered).map(|r| format!("outside: {}", r.what)));
        let reports = import.reports.iter();
        list.notes.extend(reports.map(|r| format!("{} {}: {}", r.code, r.name, r.text.replace('\n', " "))));
        list.notes.sort();
        list.notes.dedup();
        let mut text = format!("size {} {}\n", pixels(w), pixels(h));
        list.notes.iter().for_each(|n| writeln!(text, "note {n}").unwrap());
        text += &list.text;
        text += "end\n";
        let name = File::new(file).file_stem().unwrap().to_string_lossy();
        std::fs::write(File::new(out).join(format!("{name}.draws")), text).unwrap();
    }
}
