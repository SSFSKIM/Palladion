//! SVG import: a file becomes a [`Document`] whose parts keep their names and whose definitions stay
//! shared, and a list of everything in the file that the document doesn't carry.
//!
//! `usvg` reads the file (`vendor/usvg/PATCHES.md` says what is added to it); `import.rs` builds the document
//! from its tree; `source.rs` holds the file to account. Nothing outside the file is read: an address of
//! another file or a site is reported.
mod clip;
pub mod document;
mod import;
pub mod lower;
pub mod nodes;
mod noise;
mod pixels;
mod print;
mod raise;
mod source;
mod sweep;
mod wire;
mod write;

use std::collections::HashSet;
use std::sync::Arc;

pub use clip::{ClipPart, Clips};
pub use document::*;
use usvg::fontdb;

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

/// The fonts text is set in. Text in a family that isn't among them is set in the first one's.
#[derive(Debug)]
pub struct Fonts {
    resolver: usvg::FontdbResolver,
    families: HashSet<String>,
}

impl Fonts {
    pub fn new(files: impl IntoIterator<Item = Vec<u8>>) -> Self {
        let mut db = fontdb::Database::new();
        files.into_iter().for_each(|f| db.load_font_data(f));
        let families: Vec<String> = db.faces().flat_map(|f| f.families.iter().map(|(n, _)| n.clone())).collect();
        if let Some(first) = families.first() {
            db.set_serif_family(first);
            db.set_sans_serif_family(first);
            db.set_monospace_family(first);
            db.set_cursive_family(first);
            db.set_fantasy_family(first);
        }
        let db = Arc::new(db);
        Fonts { resolver: usvg::FontdbResolver::new(move || db), families: families.into_iter().collect() }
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
    std::thread::scope(|scope| {
        let worker = std::thread::Builder::new()
            .stack_size(STACK)
            .spawn_scoped(scope, || read(data, fonts))
            .map_err(|e| Unreadable(format!("no thread to read it on: {e}")))?;
        worker.join().unwrap_or_else(|_| Err(Unreadable("the reader stopped on a fault of its own".into())))
    })
}

fn parse(text: &str) -> Result<usvg::roxmltree::Document<'_>, usvg::roxmltree::Error> {
    let options =
        usvg::roxmltree::ParsingOptions { allow_dtd: true, nodes_limit: 4_000_000, ..Default::default() };
    usvg::roxmltree::Document::parse_with_options(text, options)
}

fn read(data: &[u8], fonts: &Fonts) -> Result<Import, Unreadable> {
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
        font: &fonts.resolver,
    };
    let tree = usvg::Tree::from_xmltree(&xml, &usvg::Options::default(), &resolvers).map_err(|e| unreadable(&e))?;

    let names = source::names(&xml);
    let document = sweep::sweep(import::document(&tree, &names));
    if !document.is_finite() {
        return Err(Unreadable("a number in it is too large".into()));
    }
    let mut reports = source::Reports::default();
    fonts.gather(&xml, &tree, None, &mut reports);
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
                        self.gather(&xml, tree, Some(line_of(element)), &mut reports);
                    }
                }
            }
        }
        let styles = source::style_texts(xml);
        source::account(xml, &styles, &mut reports);
        out.take(reports, inside);
    }

    /// What a text asks for that is not here: its family, when none of those it names is, and characters
    /// no font has.
    fn missing(&self, t: &usvg::Text, line: u32, reports: &mut source::Reports) {
        for font in t.chunks().iter().flat_map(|c| c.spans()).map(|s| s.font()) {
            let named = font.families().iter().map(|f| f.to_string().trim_matches('"').to_string());
            let named: Vec<String> = named.collect();
            if let Some(first) = named.first().filter(|_| !named.iter().any(|n| self.families.contains(n))) {
                reports.add("SVG_FONT_SUBSTITUTED", first, "", line);
            }
        }
        let glyphs = t.layouted().iter().flat_map(|s| &s.positioned_glyphs);
        glyphs.filter(|g| g.id.0 == 0).for_each(|g| reports.add("SVG_CHARACTER_MISSING", &g.text, "", line));
    }
}
