//! SVG import: a file becomes a [`Document`] whose parts keep their names and whose definitions stay
//! shared, and a list of everything in the file that the document doesn't carry.
//!
//! `usvg` reads the file (`vendor/usvg/PATCHES.md` says what is added to it); `import.rs` builds the document
//! from its tree; `source.rs` holds the file to account. Nothing outside the file is read: an address of
//! another file or a site is reported.
mod clip;
mod colors;
pub mod document;
mod fonts;
mod import;
pub mod lower;
pub mod nodes;
mod noise;
pub mod parts;
pub(crate) mod pixels;
mod print;
mod raise;
mod source;
mod sweep;
mod wire;
mod write;

use std::sync::Arc;

pub use clip::{ClipPart, Clips};
pub use document::*;
use usvg;

/// Something in the file that the document doesn't carry, or carries otherwise. The codes are in
/// `cpp/ir/diagnostics/c2.toml`.
#[derive(Clone, PartialEq, Eq, Debug)]
pub struct Report {
    pub code: &'static str,
    /// The element, attribute or property.
    pub name: String,
    pub text: String,
    /// Every line it stands on.
    pub lines: Vec<u32>,
}

/// Why a file gave no document. Its code is `SVG_UNREADABLE`.
#[derive(Clone, PartialEq, Eq, Debug)]
pub struct Unreadable(pub String);

impl std::fmt::Display for Unreadable {
    fn fmt(&self, f: &mut std::fmt::Formatter) -> std::fmt::Result {
        write!(f, "SVG_UNREADABLE: {}", self.0)
    }
}

impl std::error::Error for Unreadable {}

#[derive(Clone, Debug)]
pub struct Import {
    pub document: Document,
    pub reports: Vec<Report>,
}

/// The fonts text is set in; those of `fonts/` stand in for a family that isn't among them (`fonts::Faces`).
#[derive(Debug)]
pub struct Fonts(fonts::Faces);

/// `fonts/`, each file by its name.
pub const FACES: [(&str, &[u8]); 28] = {
    macro_rules! faces {
        ($($name:literal)*) => { [$(($name, include_bytes!(concat!("../../fonts/", $name, ".ttf")))),*] };
    }
    faces!(
        "Caladea-Bold" "Caladea-BoldItalic" "Caladea-Italic" "Caladea-Regular"
        "Carlito-Bold" "Carlito-BoldItalic" "Carlito-Italic" "Carlito-Regular"
        "DejaVuSans" "DejaVuSans-Bold" "DejaVuSans-BoldOblique" "DejaVuSans-Oblique"
        "DejaVuSansMono" "DejaVuSansMono-Bold" "DejaVuSansMono-BoldOblique" "DejaVuSansMono-Oblique"
        "LiberationMono-Bold" "LiberationMono-BoldItalic" "LiberationMono-Italic" "LiberationMono-Regular"
        "LiberationSans-Bold" "LiberationSans-BoldItalic" "LiberationSans-Italic" "LiberationSans-Regular"
        "LiberationSerif-Bold" "LiberationSerif-BoldItalic" "LiberationSerif-Italic" "LiberationSerif-Regular"
    )
};

impl Fonts {
    pub fn new(files: impl IntoIterator<Item = Vec<u8>>) -> Self {
        Fonts(fonts::Faces::new(files))
    }

    /// Of files that are a part of the program.
    pub fn built_in(files: impl IntoIterator<Item = &'static [u8]>) -> Self {
        Fonts(fonts::Faces::of(files.into_iter().map(|f| Arc::new(f) as fonts::File)))
    }
}

/// The nesting a stack must hold: usvg's converter goes this deep before it refuses.
const STACK: usize = 256 << 20;

/// Runs `f` on a stack that holds a file's nesting.
fn deep<T: Send>(f: impl FnOnce() -> T + Send) -> T {
    std::thread::scope(|scope| {
        let worker = std::thread::Builder::new().stack_size(STACK).spawn_scoped(scope, f).expect("a thread");
        worker.join().unwrap_or_else(|fault| std::panic::resume_unwind(fault))
    })
}

/// Reads an SVG file, compressed or not.
pub fn import(data: &[u8], fonts: &Fonts) -> Result<Import, Unreadable> {
    reads(data, fonts, false)
}

/// [`import`], with what the file hides (`display: none`, `visibility: hidden`, an opacity of 0) as nodes that say so
/// ([`Node::hidden`]). A file that is unreadable for what it hides comes without that.
pub fn import_parts(data: &[u8], fonts: &Fonts) -> Result<Import, Unreadable> {
    reads(data, fonts, true).or_else(|_| import(data, fonts))
}

fn reads(data: &[u8], fonts: &Fonts, parts: bool) -> Result<Import, Unreadable> {
    std::thread::scope(|scope| {
        let worker = std::thread::Builder::new()
            .stack_size(STACK)
            .spawn_scoped(scope, || read(data, fonts, parts))
            .map_err(|e| Unreadable(format!("no thread to read it on: {e}")))?;
        worker.join().unwrap_or_else(|_| Err(Unreadable("the reader stopped on a fault of its own".into())))
    })
}

fn parse(text: &str) -> Result<usvg::roxmltree::Document<'_>, usvg::roxmltree::Error> {
    let options =
        usvg::roxmltree::ParsingOptions { allow_dtd: true, nodes_limit: 4_000_000, ..Default::default() };
    usvg::roxmltree::Document::parse_with_options(text, options)
}

fn read(data: &[u8], fonts: &Fonts, parts: bool) -> Result<Import, Unreadable> {
    let unreadable = |e: &dyn std::fmt::Display| Unreadable(e.to_string());
    let unpacked;
    let data = if data.starts_with(&[0x1f, 0x8b]) {
        unpacked = usvg::decompress_svgz(data).map_err(|e| unreadable(&e))?;
        &unpacked
    } else {
        data
    };
    let text = std::str::from_utf8(data).map_err(|_| Unreadable("not UTF-8 text".into()))?;
    let xml = parse(text).map_err(|e| unreadable(&e))?;

    let resolvers = usvg::Resolvers {
        image_href: usvg::ImageHrefResolver {
            resolve_data: usvg::ImageHrefResolver::default_data_resolver(),
            resolve_string: Box::new(|_, _, _| None),
        },
        font: &fonts.0,
    };
    let options = usvg::Options { keep_hidden: parts, ..Default::default() };
    let tree = usvg::Tree::from_xmltree(&xml, &options, &resolvers).map_err(|e| unreadable(&e))?;

    let names = source::names(&xml);
    let document = sweep::sweep(import::document(&tree, &names, parts));
    if !document.is_finite() {
        return Err(Unreadable("a number in it is too large".into()));
    }
    let mut reports = source::Reports::default();
    fonts.gather(&xml, &tree, None, options, &mut reports);
    Ok(Import { document, reports: reports.finish() })
}

/// A text or a picture in a tree, with its element.
enum Part<'a> {
    Text(&'a usvg::Text),
    Picture(&'a usvg::Tree, u32),
}

/// Every text and every embedded SVG picture, those in definitions included.
fn parts(tree: &usvg::Tree) -> Vec<Part<'_>> {
    use usvg::DefinitionKind as K;
    let mut open: Vec<(&usvg::Group, u32)> = vec![(tree.root(), 0)];
    for d in tree.definitions() {
        match &d.kind {
            K::Pattern(p) => open.push((&p.content, d.element)),
            K::Clip(c) => open.push((&c.content, d.element)),
            K::Mask(m) => open.push((&m.content, d.element)),
            K::Filter(f) => {
                let pictures = f.primitives.nodes().iter().filter_map(|p| match &p.primitive {
                    filter::Primitive::Image(i) => Some((&i.content, d.element)),
                    _ => None,
                });
                open.extend(pictures);
            }
            K::Gradient(_) => {}
        }
    }
    let mut out = Vec::new();
    while let Some((group, element)) = open.pop() {
        for node in group.children() {
            match node {
                usvg::Node::Group(g) => open.push((g, g.element().unwrap_or(element))),
                usvg::Node::Text(t) => out.push(Part::Text(t)),
                usvg::Node::Image(i) => {
                    if let usvg::ImageKind::SVG(tree) = i.kind() {
                        out.push(Part::Picture(tree, element));
                    }
                }
                usvg::Node::Path(_) => {}
            }
        }
    }
    out
}

impl Fonts {
    /// Everything in a file that its tree doesn't carry. `inside` is the line of the picture the file is
    /// embedded as.
    fn gather(
        &self,
        xml: &usvg::roxmltree::Document,
        tree: &usvg::Tree,
        inside: Option<u32>,
        options: usvg::Options,
        out: &mut source::Reports,
    ) {
        let names = source::names(xml);
        let line_of = |element: u32| names.get(&element).map_or(0, |s| s.line);
        let mut reports = source::Reports::default();
        for note in tree.notes() {
            let line = line_of(note.element);
            match note.kind {
                // `letter-spacing: normal` is no length, and no fault.
                usvg::NoteKind::Value if source::INITIAL.contains(&note.text.as_str()) => {}
                usvg::NoteKind::Value => reports.add("SVG_VALUE_INVALID", &note.name, &note.text, line),
                usvg::NoteKind::Skipped => {
                    let element = names.get(&note.element).map_or("", |s| &s.element);
                    reports.add("SVG_NOT_DRAWN", element, &note.text, line);
                }
            }
        }
        for part in parts(tree) {
            match part {
                Part::Text(t) => self.missing(t, line_of(t.element()), &mut reports),
                Part::Picture(tree, element) => {
                    let text = tree.source().unwrap_or("");
                    if let Ok(xml) = parse(text) {
                        self.gather(&xml, tree, Some(line_of(element)), usvg::Options::default(), &mut reports);
                    }
                }
            }
        }
        let styles = source::style_texts(xml);
        source::account(xml, &styles, options, &mut reports);
        out.take(reports, inside);
    }

    /// What a text asks for that is not here: its family, when none of those it names is, and characters
    /// no font has.
    fn missing(&self, t: &usvg::Text, line: u32, reports: &mut source::Reports) {
        for font in t.chunks().iter().flat_map(|c| c.spans()).map(|s| s.font()) {
            if let (Some(first), Some((name, as_wide))) = (font.families().first(), self.0.instead(font.families())) {
                let widths = if as_wide { "which is as wide" } else { "which may be wider or narrower" };
                let set_in = format!("set in {name}, {widths}");
                reports.add("SVG_FONT_SUBSTITUTED", first.to_string().trim_matches('"'), &set_in, line);
            }
        }
        let glyphs = t.layouted().iter().flat_map(|s| &s.positioned_glyphs);
        glyphs.filter(|g| g.id.0 == 0).for_each(|g| reports.add("SVG_CHARACTER_MISSING", &g.text, "", line));
    }
}
