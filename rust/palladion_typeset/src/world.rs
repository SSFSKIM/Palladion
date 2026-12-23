//! The Typst world every request compiles in: the linked fonts, the mitex scope and
//! the prelude, shared read-only by every thread. Nothing is read from disk.
use std::collections::HashMap;
use std::sync::OnceLock;

use typst::diag::{FileError, FileResult};
use typst::foundations::{Bytes, Datetime};
use typst::syntax::{FileId, RootedPath, Source, VirtualPath, VirtualRoot};
use typst::text::{Font, FontBook};
use typst::utils::LazyHash;
use typst::{Library, LibraryExt, World};

/// A font licence the allowlist admits (C1 FD2: GUST- and OFL-licensed faces only; no
/// GPL face is linked into the engine, ledger rule 028f9cb).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub(crate) enum Licence {
    /// The GUST Font License (LPPL 1.3c with a request to rename modified versions).
    Gust,
    /// The SIL Open Font License 1.1.
    Ofl,
}

/// A linked face: its bytes, the PostScript name they must carry, and its licence.
pub(crate) struct Face {
    pub bytes: &'static [u8],
    pub postscript: &'static str,
    pub licence: Licence,
}

/// The allowlist: every font the library links and resolves families against, and the
/// one place a face enters. Palladion Math and Palladion Text are GUST-licensed faces
/// patched to Computer Modern's metrics, renamed and committed: Palladion Math is New
/// Computer Modern Math (fonts/README-PalladionMath.txt), Palladion Text is Latin Modern
/// Roman 10 with Computer Modern's kerns, generated from the archive deps.d/k3.lock pins
/// (fonts/README-PalladionText.txt). Noto Serif is Debian's, unmodified: the four faces
/// the image the owner's Manim videos were rendered in resolves Pango's text to
/// (fonts/README-NotoSerif.txt). Noto Sans, Noto Sans Mono, Noto Sans Symbols 2 and Noto
/// Sans Math are the Noto project's (fonts/README-NotoSans.txt). The LaTeX faces come
/// first, `LATEX_FACES` of them: they alone make the book every equation, `\text{}` and
/// Palladion Text request is set against (`Shared::world`), and Palladion Math is first
/// (`script_shift`).
pub(crate) const FACES: &[Face] = &[
    Face { bytes: include_bytes!("../fonts/PalladionMath-Regular.otf"), postscript: "PalladionMath-Regular", licence: Licence::Gust },
    Face { bytes: include_bytes!("../fonts/PalladionText-Regular.otf"), postscript: "PalladionText-Regular", licence: Licence::Gust },
    Face { bytes: include_bytes!("../fonts/PalladionText-Bold.otf"), postscript: "PalladionText-Bold", licence: Licence::Gust },
    Face { bytes: include_bytes!("../fonts/PalladionText-Italic.otf"), postscript: "PalladionText-Italic", licence: Licence::Gust },
    Face { bytes: include_bytes!("../fonts/PalladionText-BoldItalic.otf"), postscript: "PalladionText-BoldItalic", licence: Licence::Gust },
    Face { bytes: include_bytes!("../fonts/NotoSerif-Regular.ttf"), postscript: "NotoSerif-Regular", licence: Licence::Ofl },
    Face { bytes: include_bytes!("../fonts/NotoSerif-Bold.ttf"), postscript: "NotoSerif-Bold", licence: Licence::Ofl },
    Face { bytes: include_bytes!("../fonts/NotoSerif-Italic.ttf"), postscript: "NotoSerif-Italic", licence: Licence::Ofl },
    Face { bytes: include_bytes!("../fonts/NotoSerif-BoldItalic.ttf"), postscript: "NotoSerif-BoldItalic", licence: Licence::Ofl },
    Face { bytes: include_bytes!("../fonts/NotoSans-Regular.ttf"), postscript: "NotoSans-Regular", licence: Licence::Ofl },
    Face { bytes: include_bytes!("../fonts/NotoSans-Bold.ttf"), postscript: "NotoSans-Bold", licence: Licence::Ofl },
    Face { bytes: include_bytes!("../fonts/NotoSans-Italic.ttf"), postscript: "NotoSans-Italic", licence: Licence::Ofl },
    Face { bytes: include_bytes!("../fonts/NotoSans-BoldItalic.ttf"), postscript: "NotoSans-BoldItalic", licence: Licence::Ofl },
    Face { bytes: include_bytes!("../fonts/NotoSansMono-Regular.ttf"), postscript: "NotoSansMono-Regular", licence: Licence::Ofl },
    Face { bytes: include_bytes!("../fonts/NotoSansMono-Bold.ttf"), postscript: "NotoSansMono-Bold", licence: Licence::Ofl },
    Face { bytes: include_bytes!("../fonts/NotoSansSymbols2-Regular.ttf"), postscript: "NotoSansSymbols2-Regular", licence: Licence::Ofl },
    Face { bytes: include_bytes!("../fonts/NotoSansMath-Regular.ttf"), postscript: "NotoSansMath-Regular", licence: Licence::Ofl },
];

/// How many of `FACES`, from the first, are the LaTeX faces (Palladion Math and Palladion
/// Text's four).
pub(crate) const LATEX_FACES: usize = 5;

pub(crate) const MATH_FAMILY: &str = "Palladion Math";
/// The text family when a request names none, and the face of text inside equations
/// (`\text{}` and its kin): Latin Modern Roman 10 with Computer Modern's kerns, the
/// Computer Modern that LaTeX and Manim's `Tex` set text in (C1 FD13). Non-Latin scripts are not covered; a character
/// no linked face has is an error (`ErrorKind::Glyph`).
pub(crate) const TEXT_FAMILY: &str = "Palladion Text";
/// Every request is typeset at this size, so 1 em = 10 pt (Manim's reference size).
pub(crate) const EM_PT: f64 = 10.0;

/// How Text and `\text{}` set a character that Unicode decomposes to a raised or
/// lowered form of its base (C3's choice, K3.f): Typst's synthesized `super` and `sub`
/// at Palladion Math's script size and shifts, read from its MATH table
/// (ScriptPercentScaleDown, SuperscriptShiftUp, SubscriptShiftDown), in em of the
/// surrounding text (Typst 0.15.1 resolves a script's `size` and `baseline` against the
/// text outside it, so they hold inside an equation's scripts as well).
pub(crate) struct ScriptShift {
    pub size: f64,
    pub up: f64,
    pub down: f64,
}

pub(crate) fn script_shift() -> &'static ScriptShift {
    static S: OnceLock<ScriptShift> = OnceLock::new();
    S.get_or_init(|| {
        let face = ttf_parser::Face::parse(FACES[0].bytes, 0).expect("Palladion Math parses");
        let upm = f64::from(face.units_per_em());
        let c = face.tables().math.and_then(|m| m.constants).expect("Palladion Math has MATH constants");
        ScriptShift {
            size: f64::from(c.script_percent_scale_down()) / 100.0,
            up: f64::from(c.superscript_shift_up().value) / upm,
            down: f64::from(c.subscript_shift_down().value) / upm,
        }
    })
}

pub(crate) const MONO_FAMILY: &str = "Noto Sans Mono";
/// Where text in a family other than the LaTeX ones takes a character its own faces lack, in
/// order, the same for every such family (fonts/README-NotoSans.txt says why). The LaTeX
/// faces come last: they have a few characters no other face has.
pub(crate) const FALLBACK: [&str; 5] = ["Noto Sans", "Noto Sans Symbols 2", "Noto Sans Math", MATH_FAMILY, TEXT_FAMILY];
/// The names a request may give for a linked family instead of its own: CSS's, and Pango's
/// short one for the sans.
const GENERIC: [(&str, &str); 4] =
    [("serif", "Noto Serif"), ("sans-serif", "Noto Sans"), ("sans", "Noto Sans"), ("monospace", MONO_FAMILY)];

/// The linked family a requested name stands for, by any case; `None` where no face is linked
/// for it.
pub(crate) fn resolve(name: &str) -> Option<&'static str> {
    let generic = GENERIC.iter().find(|(n, _)| n.eq_ignore_ascii_case(name)).map(|(_, f)| *f);
    generic.or_else(|| families().find(|f| f.eq_ignore_ascii_case(name)))
}

/// Every linked family, in the order of `FACES`.
pub(crate) fn families() -> impl Iterator<Item = &'static str> {
    regular_faces().iter().map(|(name, _)| name.as_str())
}

/// Whether `family` is one of the two LaTeX faces (Palladion Math, Palladion Text).
pub(crate) fn is_latex_family(family: &str) -> bool {
    family.eq_ignore_ascii_case(MATH_FAMILY) || family.eq_ignore_ascii_case(TEXT_FAMILY)
}

/// Whether a face a request in `family` can draw from has a glyph for `c`: a LaTeX
/// family's world holds only the two LaTeX faces (`Shared::world`), so equations,
/// `\text{}` and Palladion Text never reach another face; text in any other family names the
/// families it falls back to (`FALLBACK`). A family's regular face answers for its styles:
/// they cover the same characters, but for three rare ones Noto Sans's italics lack.
pub(crate) fn covered(c: char, family: &str) -> bool {
    if is_latex_family(family) {
        own_glyph(c, MATH_FAMILY) || own_glyph(c, TEXT_FAMILY)
    } else {
        own_glyph(c, family) || FALLBACK.iter().any(|f| own_glyph(c, f))
    }
}

/// Whether `family`'s own regular face has a glyph for `c`.
pub(crate) fn own_glyph(c: char, family: &str) -> bool {
    regular_face(family).is_some_and(|f| f.glyph_index(c).is_some())
}

/// `family`'s cap height in em, as its regular face states it (OS/2), which is where Typst
/// puts the top edge of a line of text (`text.top-edge` is `cap-height`).
pub(crate) fn cap_height(family: &str) -> Option<f64> {
    let f = regular_face(family)?;
    Some(f64::from(f.capital_height()?) / f64::from(f.units_per_em()))
}

/// The regular face of a linked family (case-insensitive, as Typst matches families).
fn regular_face(family: &str) -> Option<&'static ttf_parser::Face<'static>> {
    regular_faces().iter().find(|(name, _)| name.eq_ignore_ascii_case(family)).map(|(_, face)| face)
}

/// Every linked family's regular face, with the family's name.
fn regular_faces() -> &'static [(String, ttf_parser::Face<'static>)] {
    static FACES_PARSED: OnceLock<Vec<(String, ttf_parser::Face<'static>)>> = OnceLock::new();
    FACES_PARSED.get_or_init(|| {
        let book = &shared().book;
        FACES
            .iter()
            .enumerate()
            .filter(|(i, _)| book.info(*i).is_some_and(|f| f.variant == Default::default()))
            .map(|(i, f)| {
                let family = book.info(i).expect("a linked face is in the book").family.clone();
                (family, ttf_parser::Face::parse(f.bytes, 0).expect("a linked face parses"))
            })
            .collect()
    })
}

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

/// mitex's names for LaTeX's text-mode commands (`\text` is `textmath`), with the style
/// each adds to the text face.
const TEXT_COMMANDS: &[(&str, &str)] = &[
    ("textmath", ""),
    ("textnormal", ""),
    ("textrm", ""),
    ("textup", ""),
    ("textmd", ""),
    ("textbf", ", weight: \"bold\""),
    ("textit", ", style: \"italic\""),
];

/// Typst functions the emitter calls directly, so that the marks they draw keep a
/// span at the call site (C1 FD13: mark-synthesizing constructs are native calls).
const NATIVE: &[&str] = &[
    "frac", "sqrt", "root", "display", "inline", "limits", "overbrace", "underbrace",
    "overbracket", "underbracket", "lr", "class", "stretch", "accent",
];

/// The allowlisted faces as Typst fonts. A face whose bytes do not carry the PostScript
/// name the allowlist gives is a build mistake and panics at first use.
fn font_set() -> Vec<Font> {
    FACES
        .iter()
        .flat_map(|face| {
            let fonts: Vec<Font> = Font::iter(Bytes::new(face.bytes)).collect();
            let names: Vec<_> = fonts.iter().map(Font::post_script_name).collect();
            assert!(
                fonts.len() == 1 && names[0].as_deref() == Some(face.postscript),
                "allowlisted face {} ({:?} licence) has PostScript names {names:?}",
                face.postscript,
                face.licence
            );
            fonts
        })
        .collect()
}

pub(crate) struct Shared {
    library: LazyHash<Library>,
    /// The LaTeX faces alone (`FACES[..LATEX_FACES]`): the book of every equation and of
    /// text in a LaTeX family, the same book those requests had before another face was
    /// linked, so their font selection and fallback are unchanged.
    latex_book: LazyHash<FontBook>,
    /// Every linked face (a font's index is the same in both books).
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
        let latex_book = FontBook::from_fonts(&fonts[..LATEX_FACES]);
        let book = FontBook::from_fonts(&fonts);
        let mut files = HashMap::new();
        for (p, text) in SPEC_FILES {
            let id = fid(&format!("/specs/{p}"));
            files.insert(id, Source::new(id, text.to_string()));
        }
        let mut sh = Shared {
            library: LazyHash::new(Library::default()),
            latex_book: LazyHash::new(latex_book),
            book: LazyHash::new(book),
            fonts,
            files,
            prelude_id: fid("/prelude.typ"),
        };
        let mut prelude = String::from("#import \"/specs/mod.typ\": mitex-scope\n");
        for k in sh.scope_keys() {
            prelude.push_str(&format!("#let {k} = mitex-scope.at(\"{k}\")\n"));
        }
        // Text inside an equation is set in the text face, as LaTeX sets it in its text
        // font (C1 FD13); mitex's scope leaves it in the math font. LaTeX's \text is an
        // \hbox: one ordinary atom of the math list, its inside set in text mode (word
        // spaces, punctuation without math spacing). A box is that in Typst; bare text
        // content in an equation would be split into math atoms.
        for (k, style) in TEXT_COMMANDS {
            prelude.push_str(&format!("#let {k}(it) = std.box(std.text(font: \"{TEXT_FAMILY}\"{style}, it))\n"));
        }
        for f in NATIVE {
            prelude.push_str(&format!("#let pldn{f} = math.{f}\n"));
        }
        // the call mitex's \boxed makes, written by the emitter at the call site
        prelude.push_str("#let pldnbox = std.box\n");
        // the row struts of emitter.rs (TeX's \strut, and its \arraystretch-1.2 form)
        prelude.push_str("#let pldnstrut() = std.box(height: 1.2em, baseline: 0.36em)\n");
        prelude.push_str("#let pldnarraystrut() = std.box(height: 1.44em, baseline: 0.432em)\n");
        // a row's `\\[len]` (emitter.rs): a strut of a depth alone, and the skip below a row
        // that the vendored layout reads (`math/run.rs`, `row_skip`)
        prelude.push_str("#let pldndepth(d) = std.box(height: d, baseline: d)\n");
        prelude.push_str("#let pldnrowskip(s) = metadata((\"pldn-rowskip\", s))\n");
        // a piece of a paragraph box (paragraph.rs): a run of text set as in \text, its
        // box from its glyphs' bounds as TeX's from their heights and depths
        prelude.push_str("#let pldnpiece(it) = std.box(std.text(top-edge: \"bounds\", bottom-edge: \"bounds\", overhang: false, math.equation(block: true, textmath(it))))\n");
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

    /// A world with the LaTeX faces' book: for equations and text in a LaTeX family.
    pub(crate) fn world(&self, main_text: String) -> EqWorld<'_> {
        EqWorld { sh: self, book: &self.latex_book, main: Source::new(main_id(), main_text) }
    }

    /// The world text in `family` is set in: the LaTeX faces' book for a LaTeX family,
    /// every linked face's for another.
    pub(crate) fn text_world(&self, family: &str, main_text: String) -> EqWorld<'_> {
        let book = if is_latex_family(family) { &self.latex_book } else { &self.book };
        EqWorld { sh: self, book, main: Source::new(main_id(), main_text) }
    }

}

pub(crate) struct EqWorld<'a> {
    sh: &'a Shared,
    book: &'a LazyHash<FontBook>,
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
        self.book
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

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_font_book_is_the_allowlist() {
        let sh = shared();
        let faces: Vec<(String, Option<String>)> =
            sh.fonts.iter().map(|f| (f.info().family.clone(), f.post_script_name())).collect();
        let want: Vec<(String, Option<String>)> = FACES
            .iter()
            .map(|f| {
                let family = if f.postscript.starts_with("PalladionMath") {
                    MATH_FAMILY
                } else if let Some(noto) = f.postscript.strip_prefix("Noto") {
                    match noto.split('-').next() {
                        Some("Serif") => "Noto Serif",
                        Some("Sans") => "Noto Sans",
                        Some("SansMono") => MONO_FAMILY,
                        Some("SansSymbols2") => "Noto Sans Symbols 2",
                        _ => "Noto Sans Math",
                    }
                } else {
                    TEXT_FAMILY
                };
                (family.to_string(), Some(f.postscript.to_string()))
            })
            .collect();
        assert_eq!(faces, want);
        assert!(FALLBACK.iter().all(|f| resolve(f) == Some(f)));
        for (name, family) in [("palladion text", TEXT_FAMILY), ("Serif", "Noto Serif"), ("sans-serif", "Noto Sans"), ("Monospace", MONO_FAMILY)] {
            assert_eq!(resolve(name), Some(family));
        }
        assert_eq!(resolve("Courier New"), None);
        // the LaTeX faces' book holds them alone
        assert_eq!(sh.latex_book.families().map(|(name, _)| name.to_string()).collect::<Vec<_>>(), ["Palladion Math", "Palladion Text"]);
    }
}
