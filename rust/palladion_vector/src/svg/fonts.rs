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

/// The families of each class: as wide as those that browsers and drawing programs take where a file says no more
/// than that. A label is placed by its width, so one in a wider face runs over its box or into its line.
const SERIF: &str = "Liberation Serif";
const SANS: &str = "Liberation Sans";
const MONO: &str = "Liberation Mono";
/// Of a family whose name says that it is narrow.
const NARROW: &str = "Carlito";

/// Those that lend a character, the first ones in the order of a scene's own text (`fonts` in
/// rust/palladion_typeset/src/text.rs).
const NOTO: &str = "Noto Sans";
const NOTO_MONO: &str = "Noto Sans Mono";
const LENDERS: [&str; 5] = ["Noto Sans Symbols 2", "Noto Sans Math", "Palladion Math", SANS, "DejaVu Sans"];

/// Families here whose letters are exactly as wide as those of others. A name that goes on after one of these with more
/// than a style is another family ("Arial Rounded MT", "Times Ten"), of which this is the nearest that is known.
const AS_WIDE: [(&str, &[&str]); 7] = [
    ("Liberation Sans", &["arial", "helvetica", "arimo", "nimbussans", "nimbussansl"]),
    ("Liberation Serif", &["times", "timesnewroman", "tinos", "nimbusroman", "nimbusromanno9l", "stixgeneral"]),
    ("Liberation Mono", &["courier", "couriernew", "cousine", "nimbusmono", "nimbusmonol", "andalemono"]),
    ("Carlito", &["calibri"]),
    ("Caladea", &["cambria", "cambriamath"]),
    ("DejaVu Sans", &["bitstreamverasans"]),
    ("DejaVu Sans Mono", &["bitstreamverasansmono", "menlo"]),
];
/// And whose widths are only the nearest: summed over a line of English text, within 7% of those of the named (measured
/// on macOS's and Office's), and rather below them.
const NEAREST: [(&str, &[&str]); 7] = [
    ("Liberation Sans", &["helveticaneue"]),
    ("Liberation Serif", &["linuxlibertine", "libertine"]),
    ("Carlito", &["gillsans", "twcen", "corbel", "candara", "dubai"]),
    ("Caladea", &["georgia", "palatino", "bookantiqua", "constantia", "charter", "didot", "iowan", "hoefler", "stixtwo"]),
    ("DejaVu Sans", &["verdana", "arialblack", "galvji", "msreferencesansserif", "lucidafax"]),
    ("Noto Sans", &["opensans", "droidsans", "lucidasans", "lucidagrande", "avenirnext", "comicsans"]),
    ("Noto Serif", &["droidserif", "bookman", "centuryschoolbook", "newcenturyschoolbook", "americantypewriter", "lucidabright", "bitstreamveraserif", "dejavuserif"]),
];

/// Words, or how they begin, in names of families that have serifs, and of those with one width. Any other family
/// is taken for a sans, as most in illustrations are.
const SERIFS: [&str; 17] = [
    "serif", "times", "roman", "georgia", "garamond", "palatino", "bookman", "cambria", "schoolbook", "baskerville",
    "caslon", "didot", "bodoni", "minion", "antiqua", "charter", "libertine",
];
const MONOS: [&str; 8] = ["mono", "courier", "consol", "inconsolata", "menlo", "typewriter", "code", "terminal"];
const NARROWS: [&str; 3] = ["narrow", "condensed", "compressed"];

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

/// A plain name without the style at its end ("dejavusansboldoblique"), and whether that is bold and slanted. Only
/// what the faces here come in counts as a style: a light one's letters have widths of their own.
fn styled(name: &str) -> (&str, [bool; 2]) {
    let (mut rest, mut style) = (name, [false; 2]);
    loop {
        let ends = |of: &[&str]| of.iter().find_map(|w| rest.strip_suffix(w));
        rest = if let Some(rest) = ends(&["bold"]) {
            style[0] = true;
            rest
        } else if let Some(rest) = ends(&["italic", "oblique"]) {
            style[1] = true;
            rest
        } else if let Some(rest) = ends(&["regular", "roman", "book", "normal"]) {
            rest
        } else {
            return (rest, style);
        };
    }
}

/// Whether a name's words say bold and slanted, of whatever family it is.
fn says(name: &FontFamily) -> [bool; 2] {
    let FontFamily::Named(name) = name else { return [false; 2] };
    let (mut said, style) = words(name);
    said.push(style);
    [&["bold", "black", "heavy"][..], &["italic", "oblique"]].map(|of| of.iter().any(|w| said.iter().any(|s| s.contains(w))))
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

/// What a family here is to the one that a text asks for.
#[derive(Clone, Copy, PartialEq, Eq)]
enum Fits {
    Itself,
    AsWide,
    Otherwise,
}

/// The family here for a text, what it is to the one asked for, and whether the names say bold and slanted.
type Here<'a> = (&'a str, Fits, [bool; 2]);

pub type File = Arc<dyn AsRef<[u8]> + Send + Sync>;

/// The faces text is set in.
///
/// A text takes the first of its families that is here, by that name or with a style after it (`DejaVuSans-Bold`), or that has one here whose letters are as wide or nearly; a
/// generic one (`serif`, `sans-serif`, `monospace`) is Liberation's. Where there is none, the first name says which of
/// Liberation's three to take, and whether bold or slanted (`FrutigerLTStd-Bold`). Without any of them here the first
/// face's is taken. A character that the face lacks comes from Noto's, whatever the script.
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

    /// A family here by the name of one of its faces.
    fn face(&self, name: &str) -> Option<Here<'_>> {
        if let Some(here) = self.named(name) {
            return Some((here, Fits::Itself, [false; 2]));
        }
        let plain = plain(name);
        let (family, style) = styled(&plain);
        if let Some(here) = self.named(family) {
            return Some((here, Fits::Itself, style));
        }
        // The family is here, and a face of that style isn't.
        let (family, _) = name.split_once('-').filter(|_| !NARROWS.iter().any(|n| plain.contains(n)))?;
        Some((self.named(family)?, Fits::Otherwise, says(&FontFamily::Named(name.into()))))
    }

    /// The name under which a family is here.
    fn named(&self, name: &str) -> Option<&str> {
        let wanted = plain(name);
        self.db.faces().flat_map(|f| &f.families).map(|(n, _)| n.as_str()).find(|n| plain(n) == wanted)
    }

    /// The family here whose letters are as wide as those of the one that `name` begins with (true) or come nearest.
    fn like(&self, name: &str) -> Option<(&str, bool)> {
        let name = plain(name);
        if NARROWS.iter().any(|n| name.contains(n)) {
            return None;
        }
        // The longest beginning says most: "Helvetica Neue" is no Helvetica.
        let rows = AS_WIDE.iter().map(|r| (r, true)).chain(NEAREST.iter().map(|r| (r, false)));
        let begins = rows.flat_map(|((here, names), exact)| names.iter().map(move |n| (*n, *here, exact)));
        let (known, here, exact) = begins.filter(|(n, ..)| name.starts_with(n)).max_by_key(|(n, ..)| n.len())?;
        // What foundries put in a name beside its style: "ArialMT", "TimesNewRomanPS-BoldMT", "NimbusMonoPS-Bold".
        let bare = |rest: &str| matches!(styled(rest.trim_end_matches("mt")).0, "" | "ps" | "mt" | "psmt");
        Some((self.named(here)?, exact && bare(&name[known.len()..])))
    }

    /// The first of a text's families that is here, or has one here that is like it, and what that is to the one
    /// the text asks for. A generic family is itself only where it stands first.
    fn first_here(&self, families: &[FontFamily]) -> Option<Here<'_>> {
        let first = says(families.first()?);
        families.iter().enumerate().find_map(|(i, f)| match f {
            FontFamily::Named(name) => self.face(name).or_else(|| {
                let (n, exact) = self.like(name)?;
                let own = says(f);
                let style = [first[0] || own[0], first[1] || own[1]];
                Some((n, if exact && i == 0 { Fits::AsWide } else { Fits::Otherwise }, style))
            }),
            generic => {
                let fits = if i == 0 { Fits::Itself } else { Fits::Otherwise };
                Some((self.named(Class::of(generic).family())?, fits, first))
            }
        })
    }

    /// The family that a text is set in when it has none of its own here.
    fn stand_in(&self, first: &FontFamily) -> Option<&str> {
        let narrow = matches!(first, FontFamily::Named(n) if NARROWS.iter().any(|w| plain(n).contains(w)));
        let class = Class::of(first);
        let family = if narrow && class == Class::Sans { NARROW } else { class.family() };
        self.named(family)
            .or_else(|| Some(self.db.face(*self.ids.first()?)?.families.first()?.0.as_str()))
    }

    /// The family a text is set in, where that isn't one it asks for, and whether the letters are exactly as wide as those
    /// of the first it asks for.
    pub fn instead(&self, families: &[FontFamily]) -> Option<(&str, bool)> {
        match self.first_here(families) {
            Some((_, Fits::Itself, _)) => None,
            Some((name, fits, _)) => Some((name, fits == Fits::AsWide)),
            None => self.stand_in(families.first()?).map(|name| (name, false)),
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
        let first = families.first()?;
        let stand_in = || Some((self.stand_in(first)?, Fits::Otherwise, says(first)));
        let (name, _, [bold, slanted]) = self.first_here(families).or_else(stand_in)?;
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
        // Noto Sans Math has Arabic's letters as signs, which don't join.
        let joined = ('\u{600}'..='\u{6ff}').contains(&c).then_some(&"DejaVu Sans");
        let order = joined.into_iter().chain((!minus).then_some(&NOTO)).chain(mono.then_some(&NOTO_MONO)).chain(&LENDERS);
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
