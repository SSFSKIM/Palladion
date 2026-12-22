//! SVG import: a file becomes a [`Document`] whose parts keep their names and whose definitions stay
//! shared, and a list of everything in the file that the document doesn't carry.
//!
//! `usvg` reads the file (`vendor/usvg/PATCHES.md` says what is added to it); `import.rs` builds the document
//! from its tree; `source.rs` holds the file to account. Nothing outside the file is read: an address of
//! another file or a site is reported.
mod clip;
pub mod document;
mod import;
mod print;
mod source;
mod sweep;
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
    let options = usvg::roxmltree::ParsingOptions {
        allow_dtd: true,
        nodes_limit: 4_000_000,
        ..Default::default()
    };
    let xml = usvg::roxmltree::Document::parse_with_options(text, options).map_err(|e| unreadable(&e))?;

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
    let lines = source::element_lines(&names);
    for note in tree.notes() {
        let line = lines.get(&note.element).copied().unwrap_or(0);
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
    for (code, name, element) in fonts.missing(&tree) {
        reports.add(code, &name, "", lines.get(&element).copied().unwrap_or(0));
    }
    let styles = source::style_texts(&xml);
    let reports = source::account(&xml, &styles, reports).finish();
    Ok(Import { document, reports })
}

impl Fonts {
    /// What the texts ask for that is not here: the first family of each whose families are all absent, and
    /// characters no font has. Each with its code and its text's element.
    fn missing(&self, tree: &usvg::Tree) -> Vec<(&'static str, String, u32)> {
        let mut out = Vec::new();
        self.visit(tree.root(), &mut out);
        for d in tree.definitions() {
            use usvg::DefinitionKind as K;
            match &d.kind {
                K::Pattern(p) => self.visit(&p.content, &mut out),
                K::Clip(c) => self.visit(&c.content, &mut out),
                K::Mask(m) => self.visit(&m.content, &mut out),
                K::Gradient(_) | K::Filter(_) => {}
            }
        }
        out
    }

    fn visit(&self, group: &usvg::Group, out: &mut Vec<(&'static str, String, u32)>) {
        for node in group.children() {
            let t = match node {
                usvg::Node::Group(g) => {
                    self.visit(g, out);
                    continue;
                }
                usvg::Node::Text(t) => t,
                _ => continue,
            };
            for font in t.chunks().iter().flat_map(|c| c.spans()).map(|s| s.font()) {
                let named = font.families().iter().map(|f| f.to_string().trim_matches('"').to_string());
                let named: Vec<String> = named.collect();
                if !named.iter().any(|n| self.families.contains(n)) {
                    let first = named.into_iter().next();
                    out.extend(first.map(|n| ("SVG_FONT_SUBSTITUTED", n, t.element())));
                }
            }
            let glyphs = t.layouted().iter().flat_map(|s| &s.positioned_glyphs);
            out.extend(glyphs.filter(|g| g.id.0 == 0).map(|g| ("SVG_CHARACTER_MISSING", g.text.clone(), t.element())));
        }
    }
}
