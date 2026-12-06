//! S2 spike: in-library LaTeX -> Typst typesetting with provenance (never production code).
pub mod emitter;
pub mod texspace;
pub mod layout;
pub mod svg;

use std::collections::HashMap;
use std::sync::{Arc, OnceLock};
use std::time::Instant;

use serde::Serialize;
use typst::diag::{FileError, FileResult};
use typst::foundations::{Bytes, Datetime};
use typst::layout::{Abs, Frame, FrameItem, Point};
use typst::syntax::{FileId, RootedPath, Source, Span, VirtualPath, VirtualRoot};
use typst::text::{Font, FontBook};
use typst::utils::LazyHash;
use typst::visualize::Geometry;
use typst::{Library, LibraryExt, World, WorldExt};
use typst_layout::PagedDocument;

macro_rules! spec_file {
    ($p:literal) => {
        ($p, include_str!(concat!("../mitex-specs/", $p)))
    };
}
const SPEC_FILES: &[(&str, &str)] = &[
    spec_file!("mod.typ"),
    spec_file!("prelude.typ"),
    spec_file!("latex/standard.typ"),
];

pub struct Shared {
    library: LazyHash<Library>,
    book: LazyHash<FontBook>,
    fonts: Vec<Font>,
    files: HashMap<FileId, Source>,
    pub prelude_id: FileId,
}

fn fid(path: &str) -> FileId {
    RootedPath::new(VirtualRoot::Project, VirtualPath::new(path).unwrap()).intern()
}

pub fn main_id() -> FileId {
    fid("/main.typ")
}

/// Page/text setup shared by every equation document. Text inside `\text{}` uses
/// New Computer Modern so both engines set it in the same family.
pub const PAGE_SETUP: &str = "#set page(width: auto, height: auto, margin: 0pt)\n#set text(font: \"New Computer Modern\", size: 10pt)\n#show math.equation: set text(font: \"New Computer Modern Math\", weight: 400)\n";

impl Shared {
    pub fn new() -> Self {
        // S2_MATHFONT replaces the bundled New Computer Modern Math Regular (experiment:
        // MATH constants patched to classic TeX values).
        let patched: Option<&'static [u8]> = std::env::var("S2_MATHFONT").ok()
            .map(|p| &*Box::leak(std::fs::read(p).expect("S2_MATHFONT").into_boxed_slice()));
        let fonts: Vec<Font> = typst_assets::fonts()
            .flat_map(|data| Font::iter(Bytes::new(data)))
            .filter(|f| patched.is_none() || !(f.info().family == "New Computer Modern Math" && f.info().variant.weight.to_number() == std::env::var("S2_MATHFONT_WEIGHT").ok().and_then(|w| w.parse().ok()).unwrap_or(400)))
            .chain(patched.into_iter().flat_map(|d| Font::iter(Bytes::new(d))))
            .collect();
        if std::env::var("S2_FONTS_DEBUG").is_ok() {
            for f in &fonts { eprintln!("{} {:?}", f.info().family, f.info().variant); }
        }
        let book = FontBook::from_fonts(&fonts);
        let mut files = HashMap::new();
        for (p, text) in SPEC_FILES {
            let id = fid(&format!("/specs/{p}"));
            files.insert(id, Source::new(id, text.to_string()));
        }
        let mut sh = Shared {
            library: LazyHash::new(Library::default()),
            book: LazyHash::new(book),
            fonts,
            files,
            prelude_id: fid("/prelude.typ"),
        };
        // Discover mitex-scope's keys once, then write a prelude binding each as a name.
        let probe = "#import \"/specs/mod.typ\": mitex-scope\n#panic(mitex-scope.keys().join(\",\"))\n";
        let w = sh.world(probe.to_string());
        let res = typst::compile::<PagedDocument>(&w).output;
        let msg = match res {
            Err(e) => e.iter().map(|d| d.message.to_string()).collect::<Vec<_>>().join(""),
            Ok(_) => panic!("probe should panic"),
        };
        let body = msg.trim_start_matches("panicked with: ").trim_matches('"');
        let keys: Vec<&str> = body.split(',').filter(|k| !k.is_empty() && k.chars().next().unwrap().is_alphabetic() && k.chars().all(|c| c.is_alphanumeric() || c == '-' || c == '_')).collect();
        let mut prelude = String::from("#import \"/specs/mod.typ\": mitex-scope\n");
        for k in &keys {
            prelude.push_str(&format!("#let {k} = mitex-scope.at(\"{k}\")\n"));
        }
        // Native math functions for S2's provenance emitter (native calls keep call-site spans).
        for f in ["frac", "sqrt", "root", "display", "inline", "limits", "overbrace", "underbrace", "overbracket", "underbracket"] {
            prelude.push_str(&format!("#let pldn{f} = math.{f}\n"));
        }
        let pid = sh.prelude_id;
        sh.files.insert(pid, Source::new(pid, prelude));
        sh
    }

    pub fn world(&self, main_text: String) -> EqWorld<'_> {
        EqWorld { sh: self, main: Source::new(main_id(), main_text) }
    }
}

impl Default for Shared {
    fn default() -> Self {
        Self::new()
    }
}

pub struct EqWorld<'a> {
    sh: &'a Shared,
    main: Source,
}

impl World for EqWorld<'_> {
    fn library(&self) -> &LazyHash<Library> {
        &self.sh.library
    }
    fn book(&self) -> &LazyHash<FontBook> {
        &self.sh.book
    }
    fn main(&self) -> FileId {
        self.main.id()
    }
    fn source(&self, id: FileId) -> FileResult<Source> {
        if id == self.main.id() {
            return Ok(self.main.clone());
        }
        self.sh
            .files
            .get(&id)
            .cloned()
            .ok_or_else(|| FileError::NotFound(id.vpath().get_without_slash().into()))
    }
    fn file(&self, id: FileId) -> FileResult<Bytes> {
        Err(FileError::NotFound(id.vpath().get_without_slash().into()))
    }
    fn font(&self, index: usize) -> Option<Font> {
        self.sh.fonts.get(index).cloned()
    }
    fn today(&self, _: Option<typst::foundations::Duration>) -> Option<Datetime> {
        None
    }
}

/// One ink-bearing item of the typeset equation. Coordinates in pt, y up, origin at the
/// equation's left edge on its baseline.
#[derive(Debug, Clone, Serialize)]
pub struct Item {
    pub k: &'static str, // "g" glyph, "s" shape
    pub x0: f64,
    pub y0: f64,
    pub x1: f64,
    pub y1: f64,
    /// LaTeX node of provenance (byte range + kind), None when the span does not
    /// resolve into the equation file.
    pub l0: Option<u32>,
    pub l1: Option<u32>,
    pub node: Option<String>,
    /// Where the span points when not into the equation: "prelude", "spec", "detached".
    pub span_file: &'static str,
    pub glyph: Option<u16>,
    pub text: Option<String>,
    /// Ink extent in x (glyph outline bounds; equals x0/x1 for shapes).
    pub ix0: f64,
    pub ix1: f64,
}

#[derive(Debug, Clone, Serialize, Default)]
pub struct EqResult {
    pub ok: bool,
    pub stage: &'static str,
    pub error: Option<String>,
    pub typst: Option<String>,
    pub warnings: Vec<String>,
    pub t_convert_us: u64,
    pub t_compile_us: u64,
    pub width: f64,
    pub height: f64,
    pub ascent: f64,
    pub items: Option<Vec<Item>>,
    pub n_items: usize,
    pub n_unprov: usize,
    pub terms: Option<Vec<(u32, u32, String)>>,
}

pub struct Options {
    pub native: bool,
    pub items: bool,
    pub ext: bool,
}

/// Wrap converted math into the equation document. Returns (text, offset of the math).
pub fn equation_doc(typst_math: &str) -> (String, usize) {
    let (pre, post) = match std::env::var("S2_WRAP").as_deref() {
        Ok("box") => ("#box[$ ", " $]"),
        Ok("block") => ("#block[$ ", " $]"),
        Ok("bare") => ("$ ", " $"),
        _ => ("#box[$ ", " $]"),
    };
    let head = format!("{PAGE_SETUP}#import \"/prelude.typ\": *\n{pre}");
    let off = head.len();
    (format!("{head}{typst_math}{post}\n"), off)
}

pub fn typeset(sh: &Shared, tex: &str, opt: &Options) -> EqResult {
    let mut r = EqResult::default();
    let t0 = Instant::now();
    let conv = emitter::convert_math_ext(tex, opt.native, opt.ext);
    r.t_convert_us = t0.elapsed().as_micros() as u64;
    let conv = match conv {
        Ok(c) => c,
        Err(e) => {
            r.stage = "convert";
            r.error = Some(e);
            return r;
        }
    };
    let (doc, off) = equation_doc(&conv.typst);
    r.typst = Some(conv.typst.clone());
    let w = sh.world(doc);
    let t1 = Instant::now();
    let warned = typst::compile::<PagedDocument>(&w);
    r.t_compile_us = t1.elapsed().as_micros() as u64;
    r.warnings = warned.warnings.iter().map(|d| d.message.to_string()).collect();
    let doc = match warned.output {
        Ok(d) => d,
        Err(errs) => {
            r.stage = "compile";
            r.error = Some(errs.iter().map(|d| d.message.to_string()).collect::<Vec<_>>().join(" | "));
            return r;
        }
    };
    r.ok = true;
    r.stage = "ok";
    let page = &doc.pages()[0].frame;
    // The block equation is the page's content; find its frame (first group) for baseline.
    let (eq_frame, eq_pos) = find_eq_frame(page);
    r.width = eq_frame.width().to_pt();
    r.height = eq_frame.height().to_pt();
    let base = eq_pos.y + eq_frame.baseline();
    r.ascent = eq_frame.baseline().to_pt();
    let mut items = Vec::new();
    collect(page, Point::zero(), &mut items);
    let ix = MapIndex::new(&conv.map);
    let mut spans = HashMap::new();
    {
        let src = w.source(main_id()).unwrap();
        let mut stack = vec![typst::syntax::LinkedNode::new(src.root())];
        while let Some(n) = stack.pop() {
            spans.insert(n.span(), n.range());
            stack.extend(n.children());
        }
    }
    let mut out = Vec::with_capacity(items.len());
    for (kind, bb, span, glyph, text, ink) in items {
        let (l0, l1, node, file) = resolve(&w, sh, span, off, &ix, &spans);
        out.push(Item {
            k: kind,
            x0: (bb.0 - eq_pos.x).to_pt(),
            x1: (bb.2 - eq_pos.x).to_pt(),
            y0: (base - bb.3).to_pt(),
            y1: (base - bb.1).to_pt(),
            l0,
            l1,
            node,
            span_file: file,
            glyph,
            text,
            ix0: (ink.0 - eq_pos.x).to_pt(),
            ix1: (ink.1 - eq_pos.x).to_pt(),
        });
    }
    r.n_items = out.len();
    r.n_unprov = out.iter().filter(|i| i.l0.is_none()).count();
    if opt.items {
        r.items = Some(out);
        r.terms = Some(emitter::top_level_terms(tex));
    }
    r
}

fn find_eq_frame(page: &Frame) -> (&Frame, Point) {
    for (p, it) in page.items() {
        if let FrameItem::Group(g) = it {
            return (&g.frame, *p);
        }
    }
    (page, Point::zero())
}

type Bb = (Abs, Abs, Abs, Abs); // x0, y0(top), x1, y1(bottom), y down

fn collect(frame: &Frame, at: Point, out: &mut Vec<(&'static str, Bb, Span, Option<u16>, Option<String>, (Abs, Abs))>) {
    for (p, it) in frame.items() {
        let pos = at + *p;
        match it {
            FrameItem::Group(g) => {
                let t = g.transform;
                // Math layout uses translations only; apply translation part.
                collect(&g.frame, pos + Point::new(t.tx, t.ty), out);
            }
            FrameItem::Text(t) => {
                let font = &t.font;
                let upem = font.units_per_em();
                let s = t.size.to_pt() / upem;
                let mut x = pos.x;
                let mut y = pos.y;
                for g in &t.glyphs {
                    let adv = g.x_advance.at(t.size);
                    let gx = x + g.x_offset.at(t.size);
                    let gy = y - g.y_offset.at(t.size);
                    let (top, bot, xl, xr) = match font.ttf().glyph_bounding_box(ttf_parser::GlyphId(g.id)) {
                        Some(b) => (b.y_max as f64 * s, b.y_min as f64 * s, b.x_min as f64 * s, b.x_max as f64 * s),
                        None => (0.0, 0.0, 0.0, 0.0),
                    };
                    let txt = t.text.get(g.range()).map(|s| s.to_string());
                    if !(adv.to_pt() == 0.0 && top == 0.0 && bot == 0.0) {
                        out.push((
                            "g",
                            (gx, gy - Abs::pt(top), gx + adv, gy - Abs::pt(bot)),
                            g.span.0,
                            Some(g.id),
                            txt,
                            (gx + Abs::pt(xl), gx + Abs::pt(xr)),
                        ));
                    }
                    x += adv;
                    y -= g.y_advance.at(t.size);
                }
            }
            FrameItem::Shape(sh, span) => {
                let th = sh.stroke.as_ref().map(|s| s.thickness).unwrap_or(Abs::zero()) / 2.0;
                let (a, b) = match &sh.geometry {
                    Geometry::Line(q) => (Point::zero(), *q),
                    Geometry::Rect(sz) => (Point::zero(), Point::new(sz.x, sz.y)),
                    Geometry::Curve(c) => {
                        let r = c.bbox(sh.stroke.as_ref());
                        (r.min, r.max)
                    }
                };
                let x0 = pos.x + a.x.min(b.x) - th;
                let x1 = pos.x + a.x.max(b.x) + th;
                let y0 = pos.y + a.y.min(b.y) - th;
                let y1 = pos.y + a.y.max(b.y) + th;
                out.push(("s", (x0, y0, x1, y1), *span, None, None, (x0, x1)));
            }
            _ => {}
        }
    }
}

/// Innermost-containing-record index over the emitter's source map. The records form a
/// laminar family (nested or disjoint), so after sorting by (t0 asc, t1 desc, child last)
/// the innermost record containing [s, e) is on the parent chain of the last record whose
/// t0 <= s.
pub struct MapIndex<'a> {
    recs: Vec<&'a emitter::SpanRec>,
    parent: Vec<Option<usize>>,
}

impl<'a> MapIndex<'a> {
    pub fn new(map: &'a [emitter::SpanRec]) -> Self {
        let mut idx: Vec<usize> = (0..map.len()).collect();
        idx.sort_by(|&a, &b| {
            (map[a].t0, std::cmp::Reverse(map[a].t1), std::cmp::Reverse(a))
                .cmp(&(map[b].t0, std::cmp::Reverse(map[b].t1), std::cmp::Reverse(b)))
        });
        let recs: Vec<&emitter::SpanRec> = idx.iter().map(|&k| &map[k]).collect();
        let mut parent = vec![None; recs.len()];
        let mut stack: Vec<usize> = Vec::new();
        for k in 0..recs.len() {
            while let Some(&top) = stack.last() {
                if recs[top].t1 >= recs[k].t1 && recs[top].t0 <= recs[k].t0 {
                    break;
                }
                stack.pop();
            }
            parent[k] = stack.last().copied();
            stack.push(k);
        }
        MapIndex { recs, parent }
    }

    pub fn innermost(&self, s: u32, e: u32) -> Option<&'a emitter::SpanRec> {
        let n = self.recs.partition_point(|r| r.t0 <= s);
        if n == 0 {
            return None;
        }
        let mut k = Some(n - 1);
        while let Some(i) = k {
            let r = self.recs[i];
            if r.t0 <= s && e <= r.t1 {
                return Some(r);
            }
            k = self.parent[i];
        }
        None
    }
}

fn resolve(
    w: &EqWorld,
    sh: &Shared,
    span: Span,
    off: usize,
    ix: &MapIndex,
    spans: &HashMap<Span, std::ops::Range<usize>>,
) -> (Option<u32>, Option<u32>, Option<String>, &'static str) {
    let Some(id) = span.id() else { return (None, None, None, "detached") };
    if id != main_id() {
        let f = if id == sh.prelude_id { "prelude" } else { "spec" };
        return (None, None, None, f);
    }
    // Typst's own span lookup walks the tree per call (quadratic on long flat equations),
    // so ranges come from a span table built once per equation.
    let r = match spans.get(&span) {
        Some(r) => r.clone(),
        None => match w.range(span) {
            Some(r) => r,
            None => return (None, None, None, "detached"),
        },
    };
    if r.start < off {
        return (None, None, None, "setup");
    }
    let (s, e) = ((r.start - off) as u32, (r.end - off) as u32);
    match ix.innermost(s, e) {
        Some(b) => (Some(b.l0), Some(b.l1), Some(b.kind.clone()), "eq"),
        None => (None, None, None, "eq-unmapped"),
    }
}

pub fn shared() -> &'static Shared {
    static S: OnceLock<Shared> = OnceLock::new();
    S.get_or_init(Shared::new)
}

pub fn arc_shared() -> Arc<Shared> {
    Arc::new(Shared::new())
}
