//! Which face a text of an SVG file is set in. The comparisons of pictures (`compare/`) set text with this file
//! too, on resvg's own copy of the types.
use std::sync::Arc;

use super::usvg;
use usvg::fontdb::{Database, Family, ID, Query, Source, Style, Weight};
use usvg::{Font, FontData, FontFamily, FontKey, FontResolver};

/// What a family's name says of its faces, for a family that isn't here.
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
enum Class {
    Serif,
    Sans,
    Mono,
}

/// The families of each class, and those that lend a character after Noto Sans: the ones the typesetting
/// library sets text in, and its order (`fonts` in rust/palladion_typeset/src/text.rs).
const SERIF: &str = "Noto Serif";
const SANS: &str = "Noto Sans";
const MONO: &str = "Noto Sans Mono";
const LENDERS: [&str; 3] = ["Noto Sans Symbols 2", "Noto Sans Math", "Palladion Math"];

/// Families whose letters are exactly as wide as those of the most named ones, whose names begin so.
const AS_WIDE: [(&str, &[&str]); 2] = [
    ("Liberation Sans", &["arial", "helvetica", "arimo", "nimbussans"]),
    ("Liberation Serif", &["times", "tinos", "nimbusroman"]),
];

/// Words, or how they begin, in names of families that have serifs, and of those with one width. Any other family
/// is taken for a sans, as most in illustrations are.
const SERIFS: [&str; 16] = [
    "serif", "times", "roman", "georgia", "garamond", "palatino", "bookman", "cambria", "schoolbook", "baskerville",
    "caslon", "didot", "bodoni", "minion", "antiqua", "charter",
];
const MONOS: [&str; 8] = ["mono", "courier", "consol", "inconsolata", "menlo", "typewriter", "code", "terminal"];

/// A name's words, in small letters: "DejaVuSansMono-Bold" has five, "PTSerif" two. What follows a hyphen names the
/// style ("HelveticaNeue-Roman") and is the second part.
fn words(name: &str) -> (Vec<String>, String) {
    let (family, style) = name.split_once('-').unwrap_or((name, ""));
    let mut words = vec![String::new()];
    let mut last = ' ';
    let mut letters = family.chars().peekable();
    while let Some(c) = letters.next() {
        let begins = last.is_lowercase() || last.is_uppercase() && letters.peek().is_some_and(|n| n.is_lowercase());
        if c == ' ' || c == '_' || begins && c.is_uppercase() {
            words.push(String::new());
        }
        last = c;
        words.last_mut().unwrap().extend(c.to_lowercase().filter(|c| !matches!(c, ' ' | '_')));
    }
    (words, style.to_lowercase())
}

fn plain(name: &str) -> String {
    name.chars().filter(|c| !matches!(c, ' ' | '-' | '_')).flat_map(char::to_lowercase).collect()
}

impl Class {
    fn of(family: &FontFamily) -> Class {
        match family {
            FontFamily::Serif => Class::Serif,
            FontFamily::Monospace => Class::Mono,
            FontFamily::SansSerif | FontFamily::Cursive | FontFamily::Fantasy => Class::Sans,
            FontFamily::Named(name) => {
                let (mut words, _) = words(name);
                // Neither says "mono" or "code" of the face.
                words.iter_mut().for_each(|w| *w = w.replace("monotype", "").replace("unicode", ""));
                // A name in small letters throughout doesn't show where its words begin.
                let one = words.len() == 1;
                let says = |w: &str, part: &str| w.starts_with(part) || one && w.contains(part);
                let has = |parts: &[&str]| words.iter().any(|w| parts.iter().any(|p| says(w, p)));
                if has(&MONOS) {
                    Class::Mono
                } else if has(&SERIFS) && !has(&["sans"]) {
                    Class::Serif
                } else {
                    Class::Sans
                }
            }
        }
    }

    fn family(self) -> &'static str {
        match self {
            Class::Serif => SERIF,
            Class::Sans => SANS,
            Class::Mono => MONO,
        }
    }
}

pub type File = Arc<dyn AsRef<[u8]> + Send + Sync>;

/// The faces text is set in.
///
/// A text takes the first of its families that is here, or that has one here whose letters are as wide; a generic
/// one (`serif`, `sans-serif`, `monospace`) is Noto's. Where there is none, the first name says which of Noto's
/// three to take, and whether bold or slanted (`DejaVuSans-Bold`). Without any of them here the first face's is taken.
#[derive(Debug)]
pub struct Faces {
    db: Database,
    /// In the order they were given; a key is a place in it.
    ids: Vec<ID>,
}

impl Faces {
    pub fn new(files: impl IntoIterator<Item = Vec<u8>>) -> Self {
        Faces::of(files.into_iter().map(|f| Arc::new(f) as File))
    }

    pub fn of(files: impl IntoIterator<Item = File>) -> Self {
        let mut db = Database::new();
        files.into_iter().for_each(|f| { db.load_font_source(Source::Binary(f)); });
        let ids = db.faces().map(|f| f.id).collect();
        Faces { db, ids }
    }

    /// The name under which a family is here.
    fn named(&self, name: &str) -> Option<&str> {
        let wanted = plain(name);
        self.db.faces().flat_map(|f| &f.families).map(|(n, _)| n.as_str()).find(|n| plain(n) == wanted)
    }

    /// The family whose letters are as wide as those of the one that `name` begins with.
    fn as_wide(&self, name: &str) -> Option<&str> {
        let name = plain(name);
        let (wide, _) = AS_WIDE.iter().find(|(_, names)| names.iter().any(|n| name.starts_with(n)))?;
        self.named(wide)
    }

    /// The first of a text's families that is here, or has one here that is as wide, and whether it is itself what
    /// the text asks for: a generic family is that only where it stands first.
    fn first_here(&self, families: &[FontFamily]) -> Option<(&str, bool)> {
        families.iter().enumerate().find_map(|(i, f)| match f {
            FontFamily::Named(name) => {
                self.named(name).map(|n| (n, true)).or_else(|| Some((self.as_wide(name)?, false)))
            }
            generic => Some((self.named(Class::of(generic).family())?, i == 0)),
        })
    }

    /// The family that a text is set in when it has none of its own here.
    fn stand_in(&self, first: &FontFamily) -> Option<&str> {
        self.named(Class::of(first).family())
            .or_else(|| Some(self.db.face(*self.ids.first()?)?.families.first()?.0.as_str()))
    }

    /// The family a text is set in, where that isn't one it asks for.
    pub fn instead(&self, families: &[FontFamily]) -> Option<&str> {
        match self.first_here(families) {
            Some((_, true)) => None,
            Some((name, false)) => Some(name),
            None => self.stand_in(families.first()?),
        }
    }

    fn select(&self, family: &str, font: &Font, bold: bool, slanted: bool) -> Option<ID> {
        let style = Style::from(font.style());
        self.db.query(&Query {
            families: &[Family::Name(family)],
            weight: Weight(if bold { font.weight().max(700) } else { font.weight() }),
            stretch: font.stretch().into(),
            style: if slanted && style == Style::Normal { Style::Italic } else { style },
        })
    }

    fn key(&self, id: ID) -> Option<FontKey> {
        self.ids.iter().position(|i| *i == id).map(|i| FontKey(i as u64))
    }

    fn id(&self, key: FontKey) -> Option<ID> {
        self.ids.get(key.0 as usize).copied()
    }

    fn draws(&self, id: ID, c: char) -> bool {
        let map = |data: &[u8], index| {
            let font = skrifa::FontRef::from_index(data, index).ok()?;
            skrifa::charmap::Charmap::new(&font).map(c)
        };
        self.db.with_face_data(id, map).flatten().is_some()
    }
}

impl FontResolver for Faces {
    fn select_font(&self, font: &Font) -> Option<FontKey> {
        let families = font.families();
        let here = self.first_here(families);
        if let Some((name, true)) = here {
            return self.key(self.select(name, font, false, false)?);
        }
        let first = families.first()?;
        let (mut said, style) = if let FontFamily::Named(name) = first { words(name) } else { Default::default() };
        said.push(style);
        let says = |words: &[&str]| words.iter().any(|w| said.iter().any(|s| s.contains(w)));
        let (bold, slanted) = (says(&["bold", "black", "heavy"]), says(&["italic", "oblique"]));
        let name = here.map(|(name, _)| name).or_else(|| self.stand_in(first))?;
        self.key(self.select(name, font, bold, slanted)?)
    }

    fn select_fallback(&self, c: char, font: &Font, used: &[FontKey]) -> Option<FontKey> {
        // As heavy and as slanted as the face it stands beside, whatever the text asked for.
        let beside = self.db.face(self.id(*used.first()?)?)?;
        let (bold, slanted) = (beside.weight >= Weight::BOLD, beside.style != Style::Normal);
        // The faces for symbols and mathematics have one weight; the monospace's operators have the bold. Noto
        // Sans's italics have the hyphen's outline for the minus sign.
        let minus = slanted && c == '\u{2212}';
        let mono = minus || bold && ('\u{2200}'..='\u{22ff}').contains(&c);
        let order = (!minus).then_some(&SANS).into_iter().chain(mono.then_some(&MONO)).chain(&LENDERS);
        let lent = order.filter_map(|name| self.select(self.named(name)?, font, bold, slanted));
        let fit = |id: &ID| !self.key(*id).is_some_and(|k| used.contains(&k)) && self.draws(*id, c);
        self.key(lent.chain(self.ids.iter().copied()).find(fit)?)
    }

    fn load(&self, key: FontKey) -> Option<FontData> {
        let id = self.id(key)?;
        match self.db.face_source(id)? {
            (Source::Binary(data), index) => Some(FontData { data, index }),
            #[allow(unreachable_patterns)]
            _ => self.db.with_face_data(id, |data, index| FontData::new(data.to_vec(), index)),
        }
    }
}
