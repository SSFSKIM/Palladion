//! Which face a text of an SVG file is set in. The comparisons of pictures (`compare/`) set text with this file
//! too, on resvg's own copy of the types.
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

/// A name's words, in small letters: "DejaVuSansMono-Bold" has five. What follows a hyphen names the style
/// ("HelveticaNeue-Roman") and is the second part.
fn words(name: &str) -> (Vec<String>, String) {
    let (family, style) = name.split_once('-').unwrap_or((name, ""));
    let mut words = vec![String::new()];
    let mut small = false;
    for c in family.chars() {
        if c == ' ' || c == '_' || small && c.is_uppercase() {
            words.push(String::new());
        }
        small = c.is_lowercase();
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
                let (words, _) = words(name);
                let has = |parts: &[&str]| {
                    words.iter().any(|w| w != "monotype" && parts.iter().any(|p| w.starts_with(p)))
                };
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

/// The faces text is set in.
///
/// A text takes the first family it names that is here. Where none is, a generic one it names (`serif`,
/// `sans-serif`, `monospace`) stands for Noto's, and else the first name says which to take, one as wide or else
/// one of the three, and whether bold or slanted (`DejaVuSans-Bold`). Without any of them here the first face's is
/// taken.
#[derive(Debug)]
pub struct Faces {
    db: Database,
    /// In the order they were given; a key is a place in it.
    ids: Vec<ID>,
}

impl Faces {
    pub fn new(files: impl IntoIterator<Item = Vec<u8>>) -> Self {
        let mut db = Database::new();
        files.into_iter().for_each(|f| db.load_font_data(f));
        let ids = db.faces().map(|f| f.id).collect();
        Faces { db, ids }
    }

    /// The name under which a family is here.
    fn named(&self, name: &str) -> Option<&str> {
        let wanted = plain(name);
        self.db.faces().flat_map(|f| &f.families).map(|(n, _)| n.as_str()).find(|n| plain(n) == wanted)
    }

    /// Whether a text's families are here: one it names, or, where it starts with a generic one, that.
    fn has(&self, families: &[FontFamily]) -> bool {
        let named = |f: &FontFamily| matches!(f, FontFamily::Named(n) if self.named(n).is_some());
        let generic = |f: &&FontFamily| !matches!(f, FontFamily::Named(_));
        families.iter().any(named)
            || families.first().filter(generic).is_some_and(|f| self.named(Class::of(f).family()).is_some())
    }

    /// The family that a text is set in when none of those it names is here.
    pub fn stand_in(&self, first: &FontFamily) -> Option<&str> {
        let as_wide = AS_WIDE.iter().find(|(_, names)| {
            matches!(first, FontFamily::Named(n) if names.iter().any(|w| plain(n).starts_with(w)))
        });
        as_wide
            .and_then(|(name, _)| self.named(name))
            .or_else(|| self.named(Class::of(first).family()))
            .or_else(|| Some(self.db.face(*self.ids.first()?)?.families.first()?.0.as_str()))
    }

    /// The first of a text's families that is here, a generic one by the family it stands for.
    fn first_here(&self, families: &[FontFamily]) -> Option<&str> {
        families.iter().find_map(|f| match f {
            FontFamily::Named(name) => self.named(name),
            generic => self.named(Class::of(generic).family()),
        })
    }

    /// The family a text is set in, where that isn't one it asks for: where it names one, and none it names is here.
    pub fn instead(&self, families: &[FontFamily]) -> Option<&str> {
        let first = families.first()?;
        (!self.has(families)).then(|| self.first_here(families).or_else(|| self.stand_in(first)))?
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
        if let Some(name) = self.first_here(families) {
            return self.key(self.select(name, font, false, false)?);
        }
        let first = families.first()?;
        let (mut said, style) = if let FontFamily::Named(name) = first { words(name) } else { Default::default() };
        said.push(style);
        let says = |words: &[&str]| words.iter().any(|w| said.iter().any(|s| s.contains(w)));
        let (bold, slanted) = (says(&["bold", "black", "heavy"]), says(&["italic", "oblique"]));
        self.key(self.select(self.stand_in(first)?, font, bold, slanted)?)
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
