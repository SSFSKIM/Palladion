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

/// A linked face's licence, its text beside the face in fonts/. Faces are chosen on
/// engineering merit (the owner's ruling of 2026-12-07, which replaced ledger rule 028f9cb's
/// GUST-or-OFL allowlist).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub(crate) enum Licence {
    /// The GUST Font License (LPPL 1.3c with a request to rename modified versions).
    Gust,
    /// The SIL Open Font License 1.1.
    Ofl,
    /// The GNU Affero General Public License 3 with URW's font exception (URW base35).
    AgplFontException,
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
/// (fonts/README-PalladionText.txt). The rest are the faces of Pango's text in the image
/// the owner's Manim videos were rendered in, Debian's, unmodified: Noto Serif (Manim's
/// default), Noto Sans, Noto Sans Mono and Noto Mono (the faces the owner's scripts name),
/// and the faces fontconfig falls back to there for what those lack, Nimbus Roman, Nimbus
/// Sans, Noto Sans Symbols2 and Noto Sans Math (fonts/README-Pango.txt; the order is
/// `fallback_table`'s). The LaTeX faces come first, `LATEX_FACES` of them: they
/// alone make the book every equation, `\text{}` and Palladion Text request is set
/// against (`Shared::world`), and Palladion Math is first (`script_shift`).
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
    Face { bytes: include_bytes!("../fonts/NotoMono-Regular.ttf"), postscript: "NotoMono", licence: Licence::Ofl },
    Face { bytes: include_bytes!("../fonts/NotoSansSymbols2-Regular.ttf"), postscript: "NotoSansSymbols2-Regular", licence: Licence::Ofl },
    Face { bytes: include_bytes!("../fonts/NotoSansMath-Regular.ttf"), postscript: "NotoSansMath-Regular", licence: Licence::Ofl },
    Face { bytes: include_bytes!("../fonts/NimbusRoman-Regular.otf"), postscript: "NimbusRoman-Regular", licence: Licence::AgplFontException },
    Face { bytes: include_bytes!("../fonts/NimbusRoman-Bold.otf"), postscript: "NimbusRoman-Bold", licence: Licence::AgplFontException },
    Face { bytes: include_bytes!("../fonts/NimbusRoman-Italic.otf"), postscript: "NimbusRoman-Italic", licence: Licence::AgplFontException },
    Face { bytes: include_bytes!("../fonts/NimbusRoman-BoldItalic.otf"), postscript: "NimbusRoman-BoldItalic", licence: Licence::AgplFontException },
    Face { bytes: include_bytes!("../fonts/NimbusSans-Regular.otf"), postscript: "NimbusSans-Regular", licence: Licence::AgplFontException },
    Face { bytes: include_bytes!("../fonts/NimbusSans-Bold.otf"), postscript: "NimbusSans-Bold", licence: Licence::AgplFontException },
    Face { bytes: include_bytes!("../fonts/NimbusSans-Italic.otf"), postscript: "NimbusSans-Italic", licence: Licence::AgplFontException },
    Face { bytes: include_bytes!("../fonts/NimbusSans-BoldItalic.otf"), postscript: "NimbusSans-BoldItalic", licence: Licence::AgplFontException },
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

/// The linked family a requested name sets text in: a linked family by its name, or a name
/// the owner's render image's fontconfig resolves to one (`fallback_table::ALIASES`:
/// `serif`, `monospace`, DejaVu Sans, Arial, ...), case-insensitively as both match. `None`
/// for any other name.
pub(crate) fn resolve(name: &str) -> Option<&'static str> {
    let linked = regular_faces().iter().find(|(f, _)| f.eq_ignore_ascii_case(name)).map(|(f, _)| f.as_str());
    linked.or_else(|| {
        let lower = name.to_ascii_lowercase();
        crate::fallback_table::ALIASES.iter().find(|(n, _)| *n == lower).map(|(_, f)| *f)
    })
}

/// The families text in linked `family` draws from, in order: the family, then, for a face of
/// Pango's text, the other linked faces in the order fontconfig sorts them for its pattern in
/// the owner's render image (`fallback_table::FALLBACK`; the bold row for a weight above 550,
/// where Typst picks a family's 700 face over its 400 one, a tie going to the 400), then the
/// LaTeX faces. A LaTeX family draws from its own world's two faces,
/// by Typst's fallback (`Shared::world`).
pub(crate) fn chain(family: &str, weight: u16, italic: bool) -> Vec<&'static str> {
    let bold = weight > 550;
    let lower = family.to_ascii_lowercase();
    if let Some((_, _, _, fams)) =
        crate::fallback_table::FALLBACK.iter().find(|(f, b, i, _)| *f == lower && *b == bold && *i == italic)
    {
        return fams.to_vec();
    }
    let own = resolve(family).unwrap_or(TEXT_FAMILY);
    if own == MATH_FAMILY { vec![MATH_FAMILY, TEXT_FAMILY] } else { vec![own, MATH_FAMILY, TEXT_FAMILY] }
}

/// The characters linked `family`'s cmap lacks that its shaping would still draw in it, from
/// a decomposition or as U+2010 for U+2011, where Pango takes another face
/// (`fallback_table::DECOMPOSED_ONLY`), ascending: none for a LaTeX family, which keeps
/// Typst's own behaviour.
pub(crate) fn decomposed_only(family: &str) -> &'static [char] {
    crate::fallback_table::DECOMPOSED_ONLY.iter().find(|(f, _)| f.eq_ignore_ascii_case(family)).map_or(&[], |(_, c)| c)
}

/// Whether `family` is one of the two LaTeX faces (Palladion Math, Palladion Text).
pub(crate) fn is_latex_family(family: &str) -> bool {
    family.eq_ignore_ascii_case(MATH_FAMILY) || family.eq_ignore_ascii_case(TEXT_FAMILY)
}

/// Whether a face a request in `family` can draw from has a glyph for `c`: a LaTeX
/// family's world holds only the two LaTeX faces (`Shared::world`), so equations,
/// `\text{}` and Palladion Text never reach another face; any other family draws from
/// every linked face (`chain`). A family's styles cover the same characters, so its
/// regular face answers.
pub(crate) fn covered(c: char, family: &str) -> bool {
    if is_latex_family(family) {
        own_glyph(c, MATH_FAMILY) || own_glyph(c, TEXT_FAMILY)
    } else {
        regular_faces().iter().any(|(_, f)| f.glyph_index(c).is_some())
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
    "overbracket", "underbracket", "lr", "class", "stretch",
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
        // the calls mitex's \not and \boxed make, written by the emitter at the call site
        prelude.push_str("#let pldncancel = math.cancel\n#let pldnbox = std.box\n");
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
                // a PostScript name's family part, its words spaced: NotoSansSymbols2 -> Noto Sans Symbols2
                let stem = f.postscript.split('-').next().unwrap();
                let mut family = String::new();
                for (i, c) in stem.char_indices() {
                    if i > 0 && c.is_ascii_uppercase() {
                        family.push(' ');
                    }
                    family.push(c);
                }
                (family, Some(f.postscript.to_string()))
            })
            .collect();
        assert_eq!(faces, want);
        for (name, family) in [("Palladion Text", TEXT_FAMILY), ("noto serif", "Noto Serif"), ("Serif", "Noto Serif"),
                               ("DejaVu Sans", "Noto Sans"), ("monospace", "Noto Mono"), ("Arial", "Nimbus Sans")] {
            assert_eq!(resolve(name), Some(family), "{name}");
        }
        assert_eq!(resolve("Courier New"), None, "Nimbus Mono PS is not linked");
        // every family of Pango's text has its order, in every style
        for (family, _) in regular_faces().iter().filter(|(f, _)| !is_latex_family(f)) {
            for (weight, italic) in [(400, false), (700, false), (400, true), (700, true)] {
                let order = chain(family, weight, italic);
                assert_eq!(order.first(), Some(&family.as_str()), "{family}");
                let mut sorted = order.clone();
                sorted.sort_unstable();
                sorted.dedup();
                assert_eq!(sorted.len(), regular_faces().len(), "{family}: {order:?}");
            }
            assert!(decomposed_only(family).windows(2).all(|w| w[0] < w[1]), "{family}: searched by bisection");
        }
        // the LaTeX faces' book holds them alone
        assert_eq!(sh.latex_book.families().map(|(name, _)| name.to_string()).collect::<Vec<_>>(), ["Palladion Math", "Palladion Text"]);
    }
}
