//! Palladion's typesetting library (C1 K3, contract Y6): LaTeX equations, text and
//! layout trees in, glyph outlines with provenance and solved boxes out.
//!
//! The C interface (`include/palladion_typeset.h`, `ffi`) takes a batch of requests and
//! returns one result arena. This module is the same pipeline as a Rust API, which the
//! crate's tests and its corpus runner use.
//!
//! Everything runs inside the library: mitex parses the LaTeX (vendored with a macro
//! budget and a depth limit), the emitter writes Typst math with a source map, Typst
//! lays it out with the bundled fonts, and taffy places layout trees whose leaves are
//! measured by typesetting them. Nothing reads the file system or the network.
use std::collections::HashMap;
use std::panic::{AssertUnwindSafe, catch_unwind};
use std::sync::{Arc, OnceLock};

use rayon::prelude::*;

mod css;
mod emitter;
pub mod ffi;
mod frame;
mod boxtree;
mod layout;
mod math;
pub mod outline;
mod paragraph;
#[doc(hidden)]
pub mod phases;
mod spec;
mod syntax;
mod dots_table;
mod texclass_table;
mod script_chars_table;
mod texspace;
mod text;
mod textmode;
mod world;

pub use math::MAX_SOURCE_BYTES;
pub use outline::Path;
pub use syntax::SyntaxNodeOut as SyntaxNode;

/// "No index" in item and node references.
pub const NONE: u32 = u32::MAX;

/// Why a request produced no result. Every failure is one of these; panics are caught
/// and reported as `Internal`.
#[derive(Debug, Clone, Copy, PartialEq, Eq, serde::Serialize)]
pub enum ErrorKind {
    /// The request itself is malformed (unknown font family, bad style, bad tree).
    Invalid,
    /// The LaTeX is not understood (unknown command, malformed construct).
    Convert,
    /// Typst rejected the converted document.
    Compile,
    /// The input exceeds a hardening limit (size, nesting depth, macro budget).
    Limit,
    /// A bug: a panic inside the library, caught at the request boundary.
    Internal,
    /// A character no linked face has a glyph for (a non-Latin script in the text face,
    /// for one), which would otherwise be drawn as an empty box.
    Glyph,
}

#[derive(Debug, Clone, PartialEq, serde::Serialize)]
pub struct TsError {
    pub kind: ErrorKind,
    pub message: String,
}

impl TsError {
    pub(crate) fn new(kind: ErrorKind, message: impl Into<String>) -> Self {
        TsError { kind, message: message.into() }
    }
}

/// A text request. Lengths are in em of the base size (10 pt).
#[derive(Debug, Clone, Copy, Default)]
pub struct TextRequest<'a> {
    pub text: &'a str,
    /// A bundled family; `None` is the default text family (`world::TEXT_FAMILY`).
    pub family: Option<&'a str>,
    /// CSS weight (100-900); 0 is 400.
    pub weight: u16,
    pub italic: bool,
    /// Wrap width in em; `None` sets the text on one line per paragraph.
    pub wrap: Option<f32>,
    /// The distance from each line's baseline to the next, in em; `None` sets the lines at
    /// the face's own gap. With a gap, every line's top and bottom edges are its baseline.
    pub line_gap: Option<f64>,
}

#[derive(Debug, Clone, Copy)]
pub enum Leaf<'a> {
    Math(&'a str),
    Text(TextRequest<'a>),
}

/// A node of a layout tree. Node 0 is the root; every other node names an earlier
/// node as its parent, and children are ordered as they appear.
#[derive(Debug, Clone, Default)]
pub struct LayoutNode<'a> {
    pub parent: Option<usize>,
    /// CSS declarations (`ffi`'s header lists the supported subset); lengths in em.
    pub style: &'a str,
    /// The content of a leaf; `None` for a container.
    pub leaf: Option<Leaf<'a>>,
    /// A leaf's em in the tree's em (`None`: the tree's): Y6's `PLD_TS_NODE_SCALE`.
    pub scale: Option<f32>,
    /// A sized box's first baseline, in em below its border box's top: Y6's
    /// `PLD_TS_NODE_BASELINE`.
    pub baseline: Option<f32>,
}

#[derive(Debug, Clone)]
pub enum Request<'a> {
    /// A LaTeX math body, typeset in display style as Manim's `MathTex` does.
    Math(&'a str),
    Text(TextRequest<'a>),
    Layout(Vec<LayoutNode<'a>>),
}

/// One drawn item: an outline of the batch's table placed by an affine transform.
#[derive(Debug, Clone, PartialEq, serde::Serialize)]
pub struct Item {
    /// Index into `Batch::outlines`.
    pub outline: u32,
    /// A shape Typst synthesized (a fraction bar, a radical's vinculum) rather than a glyph.
    /// Clear on a glyph assembly (a stretched delimiter, arrow or brace drawn from its
    /// parts), whose outline, like a rule's, has no glyph id.
    pub rule: bool,
    /// a b c d e f: outline (em, y up) -> content (em, y up): x' = a x + c y + e,
    /// y' = b x + d y + f.
    pub transform: [f32; 6],
    /// sRGB-encoded RGBA8, 0xRRGGBBAA.
    pub rgba: u32,
    /// Provenance: index into `Content::syntax`, or `NONE`.
    pub node: u32,
    /// Provenance: byte range in the request's source, or (`NONE`, `NONE`).
    pub source: (u32, u32),
    /// x0, y0, x1, y1 of this item's ink in the content's frame, exact (the extrema of its
    /// placed outline, the values the content's `ink` is the union of); NaN, all four,
    /// when it draws nothing.
    pub ink: [f32; 4],
    /// A glyph's shaped advance in em (kerning included); 0 for a rule or an assembly. Rust-side only,
    /// for the layout measures: not part of the C interface.
    pub advance: f32,
}

/// Typeset content. Lengths in em; the origin is the left end of the first baseline,
/// y up.
#[derive(Debug, Clone, PartialEq, serde::Serialize, Default)]
pub struct Content {
    /// Advance width.
    pub width: f32,
    /// Extent above the first baseline.
    pub height: f32,
    /// Extent below the first baseline.
    pub depth: f32,
    /// x0, y0, x1, y1 of the drawn ink, exact (curve extrema, not control points); zeros
    /// when nothing is drawn.
    pub ink: [f32; 4],
    pub items: Vec<Item>,
    /// The LaTeX syntax tree (math only), pre-order.
    pub syntax: Vec<SyntaxNode>,
}

/// A solved layout node. Lengths in em, relative to the root's top-left corner, y down.
#[derive(Debug, Clone, PartialEq, serde::Serialize)]
pub struct LayoutBox {
    pub left: f32,
    pub top: f32,
    pub width: f32,
    pub height: f32,
    /// Left edge of the content box (inside padding and border): a leaf's content origin
    /// sits at (`content_left`, `top + baseline`).
    pub content_left: f32,
    /// The first baseline below `top`: a leaf's content's, a sized box's stated one, a
    /// container's as its layout computed it (CSS's rule, Y6's `PldTsLayoutBox`); NaN
    /// when there is none.
    pub baseline: f32,
    /// A leaf's content, typeset at the leaf's solved width.
    pub content: Option<Content>,
}

#[derive(Debug, Clone, PartialEq, serde::Serialize)]
pub enum Output {
    Content(Content),
    Layout(Vec<LayoutBox>),
}

/// An outline of the batch's table: a glyph (`glyph` and `font` set) or a shape.
#[derive(Debug, Clone, PartialEq)]
pub struct Outline {
    pub glyph: Option<u16>,
    pub font: Option<Arc<str>>,
    pub path: Arc<Path>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct Batch {
    pub results: Vec<Result<Output, TsError>>,
    /// Every outline the results draw, each glyph once, in order of first use.
    pub outlines: Vec<Outline>,
}

/// An outline a request draws, before the batch's table is assembled.
#[derive(Clone)]
pub(crate) enum OutlineRef {
    Glyph(outline::GlyphKey, Arc<outline::Glyph>),
    Shape(Arc<Path>),
}

/// One request's content with request-local outline indices.
pub(crate) struct Typeset {
    pub content: Content,
    refs: Vec<OutlineRef>,
    glyphs: HashMap<outline::GlyphKey, u32>,
    shapes: HashMap<outline::ShapeKey, u32>,
}

impl Typeset {
    pub(crate) fn new(width: f64, height: f64, depth: f64) -> Self {
        Typeset {
            content: Content { width: width as f32, height: height as f32, depth: depth as f32, ..Default::default() },
            refs: Vec::new(),
            glyphs: HashMap::new(),
            shapes: HashMap::new(),
        }
    }

    pub(crate) fn push(&mut self, item: frame::RawItem, node: u32, source: Option<(u32, u32)>) {
        let rule = matches!(item.ink, frame::Ink::Shape(_));
        let (outline, path) = match item.ink {
            frame::Ink::Glyph(key, glyph) => {
                let path = glyph.path.clone();
                let n = self.refs.len() as u32;
                let idx = *self.glyphs.entry(key).or_insert_with(|| {
                    self.refs.push(OutlineRef::Glyph(key, glyph));
                    n
                });
                (idx, path)
            }
            // equal shapes and assemblies (outlines free of position) share an entry
            frame::Ink::Shape(path) | frame::Ink::Assembly(path) => {
                let n = self.refs.len() as u32;
                let idx = *self.shapes.entry(outline::ShapeKey::of(&path)).or_insert_with(|| {
                    self.refs.push(OutlineRef::Shape(path.clone()));
                    n
                });
                (idx, path)
            }
        };
        let bounds = frame::item_bounds(&path, &item.transform).map(|b| b.map(|v| v as f32));
        if let Some(b) = bounds {
            let ink = &mut self.content.ink;
            *ink = if self.content.items.is_empty() {
                b
            } else {
                [ink[0].min(b[0]), ink[1].min(b[1]), ink[2].max(b[2]), ink[3].max(b[3])]
            };
        }
        self.content.items.push(Item {
            outline,
            rule,
            transform: item.transform.map(|v| v as f32),
            rgba: item.rgba,
            node,
            source: source.unwrap_or((NONE, NONE)),
            ink: bounds.unwrap_or([f32::NAN; 4]),
            advance: item.advance as f32,
        });
    }
}

/// A request's result before the batch's outline table is assembled.
pub(crate) enum Partial {
    Content(Typeset),
    Layout(Vec<(LayoutBox, Option<Typeset>)>),
}

fn pool() -> &'static rayon::ThreadPool {
    static POOL: OnceLock<rayon::ThreadPool> = OnceLock::new();
    POOL.get_or_init(|| {
        let threads = std::thread::available_parallelism().map_or(4, |n| n.get()).min(8);
        rayon::ThreadPoolBuilder::new()
            .num_threads(threads)
            // Typesetting recurses along the equation; the parser's depth limit bounds
            // the recursion and a large stack keeps it far from the end (C1 FD13).
            .stack_size(STACK_BYTES)
            .thread_name(|i| format!("pld-typeset-{i}"))
            .build()
            .expect("typesetting thread pool")
    })
}

/// Stack of each typesetting thread (reserved, not committed, until touched).
pub const STACK_BYTES: usize = 256 << 20;

fn run_one(req: &Request) -> Result<Partial, TsError> {
    phases::timed(phases::Phase::Request, || match req {
        Request::Math(tex) => math::typeset(tex).map(Partial::Content),
        Request::Text(t) => text::typeset(t).map(Partial::Content),
        Request::Layout(nodes) => layout::solve(nodes).map(Partial::Layout),
    })
}

fn panic_message(p: Box<dyn std::any::Any + Send>) -> String {
    p.downcast_ref::<String>()
        .cloned()
        .or_else(|| p.downcast_ref::<&str>().map(|s| s.to_string()))
        .unwrap_or_else(|| "panic".to_string())
}

/// Typeset a batch. Requests run in parallel; the results, and the outline table they
/// share, depend only on the requests (not on scheduling).
pub fn typeset_batch(requests: &[Request]) -> Batch {
    phases::timed(phases::Phase::Batch, || batch(requests))
}

fn batch(requests: &[Request]) -> Batch {
    let partials: Vec<Result<Partial, TsError>> = pool().install(|| {
        requests
            .par_iter()
            .map(|r| {
                catch_unwind(AssertUnwindSafe(|| run_one(r))).unwrap_or_else(|p| {
                    Err(TsError::new(ErrorKind::Internal, format!("panic: {}", panic_message(p))))
                })
            })
            .collect()
    });
    // Keep memoized layout from recent batches only, so a long-lived daemon's memory
    // stays bounded.
    phases::timed(phases::Phase::Evict, || comemo::evict(10));
    assemble(partials)
}

/// Build the batch's outline table in request order and remap item indices into it.
fn assemble(partials: Vec<Result<Partial, TsError>>) -> Batch {
    let mut outlines: Vec<Outline> = Vec::new();
    let mut glyphs: HashMap<outline::GlyphKey, u32> = HashMap::new();
    let mut shapes: HashMap<outline::ShapeKey, u32> = HashMap::new();
    let mut finish = |ts: Typeset| -> Content {
        let map: Vec<u32> = ts
            .refs
            .into_iter()
            .map(|r| match r {
                OutlineRef::Glyph(key, g) => *glyphs.entry(key).or_insert_with(|| {
                    outlines.push(Outline { glyph: Some(key.glyph), font: Some(g.font_name.clone()), path: g.path.clone() });
                    outlines.len() as u32 - 1
                }),
                OutlineRef::Shape(path) => *shapes.entry(outline::ShapeKey::of(&path)).or_insert_with(|| {
                    outlines.push(Outline { glyph: None, font: None, path });
                    outlines.len() as u32 - 1
                }),
            })
            .collect();
        let mut c = ts.content;
        for it in &mut c.items {
            it.outline = map[it.outline as usize];
        }
        c
    };
    let results = partials
        .into_iter()
        .map(|p| {
            p.map(|p| match p {
                Partial::Content(ts) => Output::Content(finish(ts)),
                Partial::Layout(boxes) => Output::Layout(
                    boxes
                        .into_iter()
                        .map(|(mut b, ts)| {
                            b.content = ts.map(&mut finish);
                            b
                        })
                        .collect(),
                ),
            })
        })
        .collect();
    Batch { results, outlines }
}

/// The Typst markup an equation converts to (for diagnostics).
#[doc(hidden)]
pub fn debug_typst(tex: &str) -> Result<String, TsError> {
    match emitter::convert(tex) {
        Ok(c) => Ok(c.typst),
        Err(emitter::ConvertFailure::Convert(m)) => Err(TsError::new(ErrorKind::Convert, m)),
        Err(emitter::ConvertFailure::Compile(m)) => Err(TsError::new(ErrorKind::Compile, m)),
        Err(emitter::ConvertFailure::Limit(l)) => Err(TsError::new(ErrorKind::Limit, format!("{l:?}"))),
    }
}

/// Diagnostics: the box (width, height, depth, in em) of raw Typst math in the
/// equation document, and the y (em, up) of each glyph's baseline.
#[doc(hidden)]
pub fn debug_typst_box(typst_math: &str) -> Result<([f32; 3], Vec<(f32, f32)>), TsError> {
    math::raw_box(typst_math)
}
