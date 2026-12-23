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

/// The families of each class, and after them those that lend a character: the ones the typesetting library
/// sets text in, and its order (`FALLBACK` in rust/palladion_typeset/src/world.rs).
const SERIF: &str = "Noto Serif";
const SANS: &str = "Noto Sans";
const MONO: &str = "Noto Sans Mono";
const LENDERS: [&str; 4] = [SANS, "Noto Sans Symbols 2", "Noto Sans Math", "Palladion Math"];

/// Parts of names of families that have serifs, and of those with one width. Any other family is taken for a
/// sans, as most in illustrations are.
const SERIFS: [&str; 16] = [
    "serif", "times", "roman", "georgia", "garamond", "palatino", "bookman", "cambria", "schoolbook", "baskerville",
    "caslon", "didot", "bodoni", "minion", "antiqua", "charter",
];
const MONOS: [&str; 7] = ["mono", "courier", "consol", "menlo", "typewriter", "code", "terminal"];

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
                let name = plain(name);
                let has = |parts: &[&str]| parts.iter().any(|p| name.contains(p));
                if has(&MONOS) {
                    Class::Mono
                } else if has(&SERIFS) && !name.contains("sans") {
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
/// `sans-serif`, `monospace`) stands for Noto's, and else the first name says which of the three to take, and
/// whether bold or slanted (`DejaVuSans-Bold`). Without Noto's families here the first face's is taken.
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
    pub fn has(&self, families: &[FontFamily]) -> bool {
        let named = |f: &FontFamily| matches!(f, FontFamily::Named(n) if self.named(n).is_some());
        let generic = |f: &&FontFamily| !matches!(f, FontFamily::Named(_));
        families.iter().any(named)
            || families.first().filter(generic).is_some_and(|f| self.named(Class::of(f).family()).is_some())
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
        let here = families.iter().find_map(|f| match f {
            FontFamily::Named(name) => self.named(name),
            generic => self.named(Class::of(generic).family()),
        });
        if let Some(name) = here {
            return self.key(self.select(name, font, false, false)?);
        }
        let first = families.first()?;
        let said = if let FontFamily::Named(name) = first { plain(name) } else { String::new() };
        let bold = ["bold", "black", "heavy"].iter().any(|w| said.contains(w));
        let slanted = ["italic", "oblique"].iter().any(|w| said.contains(w));
        let stand_in = self.named(Class::of(first).family());
        let name = stand_in.or_else(|| Some(self.db.face(*self.ids.first()?)?.families.first()?.0.as_str()))?;
        self.key(self.select(name, font, bold, slanted)?)
    }

    fn select_fallback(&self, c: char, font: &Font, used: &[FontKey]) -> Option<FontKey> {
        // As heavy and as slanted as the face it stands beside, whatever the text asked for.
        let beside = self.db.face(self.id(*used.first()?)?)?;
        let (bold, slanted) = (beside.weight >= Weight::BOLD, beside.style != Style::Normal);
        // The faces for symbols and mathematics have one weight; the monospace's operators have the bold.
        let operator = bold && ('\u{2200}'..='\u{22ff}').contains(&c);
        let order = LENDERS[..1].iter().chain(operator.then_some(&MONO)).chain(&LENDERS[1..]);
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
