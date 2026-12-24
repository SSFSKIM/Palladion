//! What a text is set in, as its request's `font` states it (`include/palladion_typeset.h`, Fonts): a linked
//! family's name, or declarations that name an author's own faces beside the linked ones by the digests of their
//! files, whose bytes the caller has given (`add`).
use std::collections::HashMap;
use std::sync::{Mutex, OnceLock};

use typst::foundations::Bytes;
use typst::text::{Font, FontBook};
use typst::utils::LazyHash;

use crate::outline::GlyphBuilder;
use crate::world::{self, FALLBACK, MATH_FAMILY, MINUS, SANS, TEXT_FAMILY};

pub(crate) type Digest = [u8; 32];

/// A face of an author's file.
pub(crate) struct Own {
    /// The family it is in the font book, which no other face shares.
    family: String,
    font: Font,
    ttf: ttf_parser::Face<'static>,
    /// Its minus sign has the hyphen's outline.
    minus_is_hyphen: bool,
}

/// The files `add` took, each kept for the life of the process: a glyph's outline is kept by the
/// address of its font's bytes (`outline::glyph`), and a process is given few files.
fn files() -> &'static Mutex<HashMap<Digest, &'static [Own]>> {
    static FILES: OnceLock<Mutex<HashMap<Digest, &'static [Own]>>> = OnceLock::new();
    FILES.get_or_init(Mutex::default)
}

fn of(file: &Digest) -> Option<&'static [Own]> {
    files().lock().unwrap_or_else(|e| e.into_inner()).get(file).copied()
}

pub(crate) fn has(file: &Digest) -> bool {
    of(file).is_some()
}

/// Takes a font file by its SHA-256, which the caller has checked; again is no error.
pub(crate) fn add(file: Digest, bytes: &[u8]) -> Result<(), String> {
    if has(&file) {
        return Ok(());
    }
    let count = ttf_parser::fonts_in_collection(bytes).unwrap_or(1);
    if count == 0 {
        return Err("it holds no face".into());
    }
    for i in 0..count {
        let face = ttf_parser::Face::parse(bytes, i).map_err(|e| format!("it is no TrueType or OpenType font: {e}"))?;
        // The parser leaves a table that ends past the file out, and a text would lose its letters.
        let end = |t: ttf_parser::TableRecord| u64::from(t.offset) + u64::from(t.length);
        if face.raw_face().table_records.into_iter().any(|t| end(t) > bytes.len() as u64) {
            return Err("it is cut short: a table of it ends past the end of the file".into());
        }
        let tables = face.tables();
        if tables.glyf.is_none() && tables.cff.is_none() && tables.cff2.is_none() {
            return Err("it has no outlines that can be read".into());
        }
        if tables.cmap.is_none() {
            return Err("it says no character's glyph (its cmap table cannot be read)".into());
        }
    }
    let hex: String = file.iter().map(|b| format!("{b:02x}")).collect();
    let bytes: &'static [u8] = Box::leak(bytes.to_vec().into_boxed_slice());
    let faces = (0..count).map(|i| {
        let ttf = ttf_parser::Face::parse(bytes, i).map_err(|e| e.to_string())?;
        let font = Font::new(Bytes::new(bytes), i).ok_or("its tables of names and measures cannot be read")?;
        let outline = |c| {
            let mut path = GlyphBuilder::new(1.0);
            ttf.outline_glyph(ttf.glyph_index(c)?, &mut path)?;
            Some(path.finish())
        };
        let minus = outline(MINUS);
        let minus_is_hyphen = minus.is_some() && minus == outline('-');
        Ok(Own { family: format!("sha256:{hex}/{i}"), minus_is_hyphen, font, ttf })
    });
    let faces: Vec<Own> = faces.collect::<Result<_, String>>()?;
    files().lock().unwrap_or_else(|e| e.into_inner()).entry(file).or_insert_with(|| faces.leak());
    Ok(())
}

/// A family of a text's list: a linked one, or a face of a file with the name its author gave the file.
#[derive(Clone)]
pub(crate) enum Family {
    Linked(&'static str),
    Own(&'static Own, String),
}

impl Family {
    /// Its name in the font book.
    pub(crate) fn name(&self) -> &str {
        match self {
            Family::Linked(name) => name,
            Family::Own(face, _) => &face.family,
        }
    }

    /// Whether its character map has `c`.
    pub(crate) fn has(&self, c: char) -> bool {
        match self {
            Family::Linked(name) => world::own_glyph(c, name),
            Family::Own(face, _) => face.ttf.glyph_index(c).is_some(),
        }
    }

    /// Whether it draws `c` as that character: a face may give the minus sign the hyphen's outline, as
    /// Noto Sans's two italics do.
    pub(crate) fn draws(&self, c: char, italic: bool) -> bool {
        self.has(c)
            && !(c == MINUS
                && match self {
                    Family::Linked(name) => italic && *name == SANS,
                    Family::Own(face, _) => face.minus_is_hyphen,
                })
    }

    /// Its capitals' height in em; about a usual one's for a face that states none.
    fn cap_height(&self) -> f64 {
        let ttf = match self {
            Family::Linked(name) => return world::cap_height(name).unwrap_or(0.7),
            Family::Own(face, _) => &face.ttf,
        };
        let em = f64::from(ttf.units_per_em());
        ttf.capital_height().filter(|h| *h > 0).map_or(0.7, |h| f64::from(h) / em)
    }
}

/// What a text is set in.
pub(crate) struct Setting {
    /// The family asked for, then those that lend it what it lacks before the linked ones do.
    pub families: Vec<Family>,
    /// OpenType features by tag, and the variable faces' axes.
    pub features: Vec<(String, u32)>,
    pub axes: Vec<(String, f64)>,
    /// From one line's baseline to the next, in em.
    pub line_height: Option<f64>,
}

impl Setting {
    pub(crate) fn linked(family: &'static str) -> Setting {
        Setting { families: vec![Family::Linked(family)], features: vec![], axes: vec![], line_height: None }
    }

    /// `font` as a request states it; empty is the library's default family.
    pub(crate) fn parse(font: &str) -> Result<Setting, String> {
        if font.is_empty() {
            return Ok(Setting::linked(TEXT_FAMILY));
        }
        if !font.contains(':') {
            return linked(font).map(Setting::linked);
        }
        let mut out = Setting { families: vec![], ..Setting::linked(TEXT_FAMILY) };
        for (property, value) in crate::css::declarations(font)? {
            let bad = |why: &str| format!("{property}: {value}: {why}");
            match property.as_str() {
                "font-family" => {
                    out.families = list(&value).map_err(|e| bad(&e))?.into_iter().map(family).collect::<Result<_, _>>().map_err(|e| bad(&e))?
                }
                "font-feature-settings" => {
                    for (tag, rest) in list(&value).map_err(|e| bad(&e))? {
                        let on = if rest.is_empty() { Ok(1) } else { rest.parse() };
                        out.features.push((known(tag).map_err(|e| bad(&e))?, on.map_err(|_| bad("a feature's value is a whole number"))?));
                    }
                }
                "font-variation-settings" => {
                    for (tag, rest) in list(&value).map_err(|e| bad(&e))? {
                        let at = rest.parse().ok().filter(|v: &f64| v.is_finite()).ok_or_else(|| bad("an axis has a number"))?;
                        out.axes.push((known(tag).map_err(|e| bad(&e))?, at));
                    }
                }
                "line-height" => {
                    let height = value.parse().ok().filter(|v: &f64| v.is_finite() && *v >= 0.0);
                    out.line_height = Some(height.ok_or_else(|| bad("a number of em, 0 or more"))?);
                }
                _ => return Err(format!("a text's font has no {property:?}")),
            }
        }
        if out.families.is_empty() {
            return Err("a text's font names no font-family".into());
        }
        Ok(out)
    }

    pub(crate) fn first(&self) -> &Family {
        &self.families[0]
    }

    /// Whether it is set as LaTeX sets text, in its two faces alone (`Shared::world`).
    pub(crate) fn is_latex(&self) -> bool {
        matches!(&self.families[..], [Family::Linked(name)] if world::is_latex_family(name))
    }

    /// Whether some face it can draw from has a glyph for `c`. A family's regular face answers for its
    /// styles: they cover the same characters, but for three rare ones Noto Sans's italics lack.
    pub(crate) fn covers(&self, c: char) -> bool {
        let lends: &[&str] = if self.is_latex() { &[MATH_FAMILY, TEXT_FAMILY] } else { &FALLBACK };
        self.families.iter().any(|f| f.has(c)) || lends.iter().any(|f| world::own_glyph(c, f))
    }

    pub(crate) fn cap_height(&self) -> f64 {
        self.first().cap_height()
    }

    /// The files' names, for a message; `None` where all is linked.
    pub(crate) fn files(&self) -> Option<String> {
        let names: Vec<&str> = self.families.iter().filter_map(|f| if let Family::Own(_, n) = f { Some(&**n) } else { None }).collect();
        (!names.is_empty()).then(|| names.join(" nor "))
    }

    /// The font book of the linked faces and its own, and the fonts that come after the linked ones in it.
    pub(crate) fn book(&self) -> Option<&'static Book> {
        let own = self.families.iter().filter_map(|f| if let Family::Own(face, _) = f { Some(*face) } else { None });
        let own: Vec<&'static Own> = own.collect();
        if own.is_empty() {
            return None;
        }
        static BOOKS: OnceLock<Mutex<HashMap<Vec<&'static str>, &'static Book>>> = OnceLock::new();
        let mut books = BOOKS.get_or_init(Mutex::default).lock().unwrap_or_else(|e| e.into_inner());
        Some(*books.entry(own.iter().map(|f| &*f.family).collect()).or_insert_with(|| {
            let mut book: FontBook = world::shared().linked_book();
            for face in &own {
                book.push(typst::text::FontInfo { family: face.family.clone(), ..face.font.info().clone() });
            }
            Box::leak(Box::new(Book { book: LazyHash::new(book), fonts: own.iter().map(|f| f.font.clone()).collect() }))
        }))
    }
}

pub(crate) struct Book {
    pub book: LazyHash<FontBook>,
    pub fonts: Vec<Font>,
}

fn linked(name: &str) -> Result<&'static str, String> {
    world::resolve(name).ok_or_else(|| {
        let linked: Vec<&str> = world::families().collect();
        format!("no bundled font family {name:?}; there are {}", linked.join(", "))
    })
}

/// `"name"` is a linked family, `"name" sha256:<hex> <index>` a face of the file with that digest.
fn family((name, rest): (String, String)) -> Result<Family, String> {
    if rest.is_empty() {
        return linked(&name).map(Family::Linked);
    }
    let (file, index) = rest.split_once(' ').unwrap_or((&rest, "0"));
    let digest = file.strip_prefix("sha256:").and_then(digest).ok_or("a file is named by its SHA-256, sha256:<64 hex digits>")?;
    let faces = of(&digest).ok_or_else(|| format!("the bytes of {name} ({file}) were not given to the typesetter"))?;
    let face = index.trim().parse().ok().and_then(|i: usize| faces.get(i));
    Ok(Family::Own(face.ok_or_else(|| format!("{name} has {} faces, none numbered {index}", faces.len()))?, name))
}

fn digest(hex: &str) -> Option<Digest> {
    let mut out = [0; 32];
    if hex.len() != 64 || !hex.is_ascii() {
        return None;
    }
    for (b, h) in out.iter_mut().zip(hex.as_bytes().chunks_exact(2)) {
        *b = u8::from_str_radix(std::str::from_utf8(h).ok()?, 16).ok()?;
    }
    Some(out)
}

/// The entries of `"a" x, "b" y z`: each quoted string with what follows it.
fn list(value: &str) -> Result<Vec<(String, String)>, String> {
    let mut out = Vec::new();
    let mut rest = value.trim();
    loop {
        let quoted = rest.strip_prefix('"').and_then(|r| r.split_once('"')).ok_or("a list of quoted names")?;
        let (more, next) = quoted.1.split_once(',').map_or((quoted.1, None), |(a, b)| (a, Some(b)));
        out.push((quoted.0.to_string(), more.trim().to_string()));
        match next {
            Some(n) => rest = n.trim(),
            None => return Ok(out),
        }
    }
}

/// An OpenType tag, which goes into a document's source.
fn known(tag: String) -> Result<String, String> {
    let ok = tag.len() == 4 && tag.bytes().all(|b| b.is_ascii_alphanumeric());
    if ok { Ok(tag) } else { Err(format!("{tag:?} is no tag of four letters or digits")) }
}
