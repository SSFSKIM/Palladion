//! The Typst world every request compiles in: bundled fonts, the mitex scope and
//! the prelude, shared read-only by every thread. Nothing is read from disk.
use std::collections::HashMap;
use std::sync::OnceLock;

use typst::diag::{FileError, FileResult};
use typst::foundations::{Bytes, Datetime};
use typst::syntax::{FileId, RootedPath, Source, VirtualPath, VirtualRoot};
use typst::text::{Font, FontBook};
use typst::utils::LazyHash;
use typst::{Library, LibraryExt, World};

/// The bundled math font: New Computer Modern Math with classic TeX script
/// parameters, renamed (fonts/README-PalladionMath.txt).
const MATH_FONT: &[u8] = include_bytes!("../fonts/PalladionMath-Regular.otf");
pub(crate) const MATH_FAMILY: &str = "Palladion Math";
/// The text family when a request names none. The one definition of the default face
/// (with `font_set` below, the one definition of the linked fonts).
pub(crate) const TEXT_FAMILY: &str = "New Computer Modern";
/// Every request is typeset at this size, so 1 em = 10 pt (Manim's reference size).
pub(crate) const EM_PT: f64 = 10.0;

macro_rules! spec_file {
    ($p:literal) => {
        ($p, include_str!(concat!("../mitex-specs/", $p)))
    };
}
/// mitex's Typst scope (vendored, unmodified), which converted LaTeX calls into.
const SPEC_FILES: &[(&str, &str)] = &[
    spec_file!("mod.typ"),
    spec_file!("prelude.typ"),
    spec_file!("latex/standard.typ"),
];

/// Typst functions the emitter calls directly, so that the marks they draw keep a
/// span at the call site (C1 FD13: mark-synthesizing constructs are native calls).
const NATIVE: &[&str] = &[
    "frac", "sqrt", "root", "display", "inline", "limits", "overbrace", "underbrace",
    "overbracket", "underbracket", "lr", "class", "stretch",
];

/// Every font the library links and resolves families against: the one definition of
/// the font set. Typst's bundled faces (from the typst-assets crate, through Cargo; never
/// copied into the repository) minus its copies of New Computer Modern Math, plus
/// Palladion Math: the math font is the bundled one, and nothing may fall back to the
/// other math weights silently.
fn font_set() -> Vec<Font> {
    typst_assets::fonts()
        .flat_map(|data| Font::iter(Bytes::new(data)))
        .filter(|f| f.info().family != "New Computer Modern Math")
        .chain(Font::iter(Bytes::new(MATH_FONT)))
        .collect()
}

pub(crate) struct Shared {
    library: LazyHash<Library>,
    book: LazyHash<FontBook>,
    fonts: Vec<Font>,
    files: HashMap<FileId, Source>,
    pub(crate) prelude_id: FileId,
}

fn fid(path: &str) -> FileId {
    RootedPath::new(VirtualRoot::Project, VirtualPath::new(path).expect("valid path")).intern()
}

pub(crate) fn main_id() -> FileId {
    fid("/main.typ")
}

/// The process-wide world, built on first use (fonts and the scope probe, ~20 ms).
pub(crate) fn shared() -> &'static Shared {
    static S: OnceLock<Shared> = OnceLock::new();
    S.get_or_init(Shared::new)
}

impl Shared {
    fn new() -> Self {
        let fonts = font_set();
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
        let mut prelude = String::from("#import \"/specs/mod.typ\": mitex-scope\n");
        for k in sh.scope_keys() {
            prelude.push_str(&format!("#let {k} = mitex-scope.at(\"{k}\")\n"));
        }
        for f in NATIVE {
            prelude.push_str(&format!("#let pldn{f} = math.{f}\n"));
        }
        // the row struts of emitter.rs (TeX's \strut, and its \arraystretch-1.2 form)
        prelude.push_str("#let pldnstrut() = std.box(height: 1.2em, baseline: 0.36em)\n");
        prelude.push_str("#let pldnarraystrut() = std.box(height: 1.44em, baseline: 0.432em)\n");
        let pid = sh.prelude_id;
        sh.files.insert(pid, Source::new(pid, prelude));
        sh
    }

    /// The names mitex's scope defines, read by compiling a document that fails with
    /// them as its message (the scope is a Typst dictionary).
    fn scope_keys(&self) -> Vec<String> {
        let probe = "#import \"/specs/mod.typ\": mitex-scope\n#panic(mitex-scope.keys().join(\",\"))\n";
        let w = self.world(probe.to_string());
        let msg = match typst::compile::<typst_layout::PagedDocument>(&w).output {
            Err(e) => e.iter().map(|d| d.message.to_string()).collect::<String>(),
            Ok(_) => String::new(),
        };
        let body = msg.trim_start_matches("panicked with: ").trim_matches('"');
        body.split(',')
            .filter(|k| {
                k.chars().next().is_some_and(char::is_alphabetic)
                    && k.chars().all(|c| c.is_alphanumeric() || c == '-' || c == '_')
            })
            .map(str::to_string)
            .collect()
    }

    pub(crate) fn world(&self, main_text: String) -> EqWorld<'_> {
        EqWorld { sh: self, main: Source::new(main_id(), main_text) }
    }

    /// Whether a family is bundled (case-insensitive, as Typst matches families).
    pub(crate) fn has_family(&self, family: &str) -> bool {
        self.book.contains_family(&family.to_lowercase())
    }
}

pub(crate) struct EqWorld<'a> {
    sh: &'a Shared,
    main: Source,
}

impl EqWorld<'_> {
    pub(crate) fn main_source(&self) -> &Source {
        &self.main
    }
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
        self.sh.files.get(&id).cloned().ok_or_else(|| FileError::NotFound(id.vpath().get_without_slash().into()))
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
