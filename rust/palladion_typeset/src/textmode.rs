//! What LaTeX's text mode sets for the commands the emitter meets in a text run
//! (`\text{…}`, a `Tex`'s text): characters, spaces, accents, style and size
//! declarations, as LaTeX's own definitions give them (latex.ltx, amsmath.sty, the OT1
//! encoding's `ot1enc.def`).
//!
//! mitex's specification names math-mode Typst values for most of these (`\,` is `thin`,
//! `\#` is `hash`, `\ldots` is `dots.h`), which in a text run would be set as those words.
//! The emitter asks this module first in text mode, and refuses a command it cannot set
//! rather than write its math name as text.

/// One em of the text font, in the units the emitter writes (`em`).
const THIN: f64 = 1.0 / 6.0;

/// What a command without arguments sets in text mode.
#[derive(Debug, Clone, Copy, PartialEq)]
pub(crate) enum TextSym {
    /// These characters, set in the current text font.
    Chars(&'static str),
    /// A kern or skip of this many em (`\quad`, `\,`).
    Space(f64),
    /// An interword space (`\ `, `~`): the font's space, as TeX's `\ ` uses it.
    Interword,
    /// LaTeX's `\textellipsis`: three periods, each followed by a kern of the font's
    /// interword stretch (`\fontdimen3`, 1/6 em in cmr10).
    Ellipsis,
    /// Sets nothing in a run of text (`\relax`, `\/`, `\-`, `\centering`).
    Nothing,
}

/// A command without arguments, by its name without the backslash.
pub(crate) fn symbol(name: &str) -> Option<TextSym> {
    use TextSym::*;
    Some(match name {
        // spaces: latex.ltx and amsmath.sty's text-mode definitions
        "" | " " | "\n" | "\t" | "\r" => Interword,
        "," | "thinspace" => Space(THIN),
        "!" | "negthinspace" => Space(-THIN),
        ":" | ">" | "medspace" => Space(2.0 / 9.0),
        "negmedspace" => Space(-2.0 / 9.0),
        ";" | "thickspace" => Space(5.0 / 18.0),
        "negthickspace" => Space(-5.0 / 18.0),
        "enspace" | "enskip" => Space(0.5),
        "quad" => Space(1.0),
        "qquad" => Space(2.0),
        "ldots" | "dots" | "textellipsis" => Ellipsis,
        // characters LaTeX's escapes stand for
        "%" => Chars("%"),
        "#" => Chars("#"),
        "&" => Chars("&"),
        "$" | "textdollar" | "textdollarsign" => Chars("$"),
        "_" | "textunderscore" => Chars("_"),
        "{" | "textbraceleft" => Chars("{"),
        "}" | "textbraceright" => Chars("}"),
        "textbackslash" => Chars("\\"),
        "textasciitilde" => Chars("~"),
        "textasciicircum" => Chars("^"),
        "textbar" => Chars("|"),
        "textbardbl" => Chars("\u{2016}"),
        "textless" => Chars("<"),
        "textgreater" => Chars(">"),
        "textemdash" => Chars("\u{2014}"),
        "textendash" => Chars("\u{2013}"),
        "textquoteleft" => Chars("\u{2018}"),
        "textquoteright" => Chars("\u{2019}"),
        "textquotedblleft" => Chars("\u{201C}"),
        "textquotedblright" => Chars("\u{201D}"),
        "textdagger" | "dag" => Chars("\u{2020}"),
        "textdaggerdbl" | "ddag" => Chars("\u{2021}"),
        "textsection" | "S" => Chars("\u{00A7}"),
        "textparagraph" | "P" => Chars("\u{00B6}"),
        "textbullet" => Chars("\u{2022}"),
        "textperiodcentered" => Chars("\u{00B7}"),
        "textdegree" => Chars("\u{00B0}"),
        "textregistered" => Chars("\u{00AE}"),
        "texttrademark" => Chars("\u{2122}"),
        "textcopyright" | "copyright" => Chars("\u{00A9}"),
        "textsterling" | "pounds" => Chars("\u{00A3}"),
        "textperthousand" => Chars("\u{2030}"),
        "checkmark" => Chars("\u{2713}"),
        // OT1's special letters
        "AA" => Chars("\u{00C5}"),
        "aa" => Chars("\u{00E5}"),
        "AE" => Chars("\u{00C6}"),
        "ae" => Chars("\u{00E6}"),
        "OE" => Chars("\u{0152}"),
        "oe" => Chars("\u{0153}"),
        "O" => Chars("\u{00D8}"),
        "o" => Chars("\u{00F8}"),
        "L" => Chars("\u{0141}"),
        "l" => Chars("\u{0142}"),
        "ss" => Chars("\u{00DF}"),
        "i" => Chars("\u{0131}"),
        "j" => Chars("\u{0237}"),
        // no ink in a run of text: italic correction, a discretionary hyphen (a run is
        // never broken), and paragraph declarations, which act on paragraphs a run of
        // text does not make
        "/" | "-" | "relax" | "centering" | "raggedright" | "raggedleft" | "noindent" | "indent" | "sloppy"
        | "fussy" | "nobreak" | "allowbreak" | "@" | "null" | "leavevmode" => Nothing,
        _ => return None,
    })
}

/// The combining mark of a text accent command (`\'e`, `\^{a}`, `\c c`): OT1's accents,
/// as Unicode composes them with their base.
pub(crate) fn accent(name: &str) -> Option<char> {
    Some(match name {
        "'" => '\u{0301}',
        "`" => '\u{0300}',
        "^" => '\u{0302}',
        "\"" => '\u{0308}',
        "~" => '\u{0303}',
        "=" => '\u{0304}',
        "." => '\u{0307}',
        "u" => '\u{0306}',
        "v" => '\u{030C}',
        "H" => '\u{030B}',
        "r" => '\u{030A}',
        "c" => '\u{0327}',
        "k" => '\u{0328}',
        "d" => '\u{0323}',
        "b" => '\u{0331}',
        _ => return None,
    })
}

/// A text accent set alone (`\~{}`): its spacing form.
pub(crate) fn spacing_accent(name: &str) -> Option<&'static str> {
    Some(match name {
        "'" => "\u{00B4}",
        "`" => "`",
        "^" => "\u{02C6}",
        "\"" => "\u{00A8}",
        "~" => "\u{02DC}",
        "=" => "\u{00AF}",
        "." => "\u{02D9}",
        "u" => "\u{02D8}",
        "v" => "\u{02C7}",
        "H" => "\u{02DD}",
        "r" => "\u{02DA}",
        "c" => "\u{00B8}",
        "k" => "\u{02DB}",
        _ => return None,
    })
}

/// The accent commands, as argument shapes for the parser (`spec.rs`).
pub(crate) const ACCENTS: &[&str] = &["'", "`", "^", "\"", "~", "=", ".", "u", "v", "H", "r", "c", "k", "d", "b"];

/// What a font declaration sets on the text after it, to the end of its group, as a
/// Typst `text` set rule's arguments: LaTeX's size commands at the 10pt class
/// (`size10.clo`; absolute, as LaTeX's are: `\small\small` is 9pt, and the document's
/// 10pt is the library's em) and its weight and shape declarations.
pub(crate) fn declaration(name: &str) -> Option<&'static str> {
    Some(match name {
        "tiny" => "size: 5pt",
        "scriptsize" => "size: 7pt",
        "footnotesize" => "size: 8pt",
        "small" => "size: 9pt",
        "normalsize" => "size: 10pt",
        "large" => "size: 12pt",
        "Large" => "size: 14.4pt",
        "LARGE" => "size: 17.28pt",
        "huge" => "size: 20.74pt",
        "Huge" => "size: 24.88pt",
        "bf" => "weight: \"bold\", style: \"normal\"",
        "bfseries" => "weight: \"bold\"",
        "mdseries" => "weight: \"regular\"",
        "it" | "sl" => "style: \"italic\", weight: \"regular\"",
        "itshape" | "slshape" | "em" => "style: \"italic\"",
        "upshape" => "style: \"normal\"",
        "rm" | "normalfont" => "style: \"normal\", weight: \"regular\"",
        // the one family there is: no change of series or shape
        "rmfamily" => "",
        _ => return None,
    })
}

/// A TeX dimension: absolute, in points, or relative to the current font, in em.
#[derive(Debug, Clone, Copy, PartialEq)]
pub(crate) enum Dimen {
    Pt(f64),
    Em(f64),
}

/// A TeX dimension (`12cm`, `-0.5em`, `3 pt`); `None` for anything else (a register such as
/// `\linewidth`, glue with `plus` or `minus`). em and ex are the font's (cmr10's ex is
/// 0.430554 em).
pub(crate) fn dimen(s: &str) -> Option<Dimen> {
    let pt = dimen_pt(s)?;
    let unit = s.trim().trim_end_matches(char::is_whitespace);
    Some(if unit.ends_with("em") || unit.ends_with("ex") { Dimen::Em(pt / 10.0) } else { Dimen::Pt(pt) })
}

/// A TeX dimension (`12cm`, `-0.5em`, `3 pt`) in points, em and ex at 10pt; `None` for
/// anything else (a register such as `\linewidth`, glue with `plus` or `minus`).
pub(crate) fn dimen_pt(s: &str) -> Option<f64> {
    let s: String = s.chars().filter(|c| !c.is_whitespace()).collect();
    let digits = s.find(|c: char| !(c.is_ascii_digit() || matches!(c, '.' | ',' | '+' | '-'))).unwrap_or(s.len());
    let (num, unit) = s.split_at(digits);
    let num = num.replace(',', ".");
    let neg = num.matches('-').count() % 2 == 1;
    let num = num.trim_start_matches(['+', '-']);
    if num.is_empty() || num.contains(['+', '-']) || num.matches('.').count() > 1 {
        return None;
    }
    let v: f64 = if num == "." { 0.0 } else { num.parse().ok()? };
    // TeX's units (The TeXbook, chapter 10); em and ex of cmr10
    let per = match unit {
        "pt" => 1.0,
        "pc" => 12.0,
        "in" => 72.27,
        "bp" => 72.27 / 72.0,
        "cm" => 72.27 / 2.54,
        "mm" => 72.27 / 25.4,
        "dd" => 1238.0 / 1157.0,
        "cc" => 12.0 * 1238.0 / 1157.0,
        "sp" => 1.0 / 65536.0,
        "em" => 10.0,
        "ex" => 4.30554,
        _ => return None,
    };
    Some(if neg { -v * per } else { v * per })
}

/// A TeX parameter an assignment can set inside text (`\hyphenpenalty=10000`), and
/// whether its value is a number or a dimension. The paragraph builder reads some
/// (`paragraph::Params`); the rest are read and have no effect here (penalties for breaks
/// the builder never takes: hyphens, display math, pages).
pub(crate) fn parameter(name: &str) -> Option<bool> {
    Some(match name {
        "hyphenpenalty" | "exhyphenpenalty" | "tolerance" | "pretolerance" | "linepenalty" | "adjdemerits"
        | "looseness" | "clubpenalty" | "widowpenalty" | "brokenpenalty" | "binoppenalty" | "relpenalty"
        | "hbadness" | "vbadness" | "uchyph" | "lefthyphenmin" | "righthyphenmin" | "doublehyphendemerits"
        | "finalhyphendemerits" | "interlinepenalty" | "displaywidowpenalty" | "predisplaypenalty"
        | "postdisplaypenalty" => false,
        "emergencystretch" | "parindent" | "hfuzz" | "vfuzz" | "lineskiplimit" | "baselineskip" | "lineskip"
        | "parskip" => true,
        _ => return None,
    })
}

/// The names `parameter` knows, for messages.
pub(crate) const PARAMETERS: &[&str] = &[
    "hyphenpenalty", "exhyphenpenalty", "tolerance", "pretolerance", "linepenalty", "adjdemerits", "looseness",
    "clubpenalty", "widowpenalty", "brokenpenalty", "binoppenalty", "relpenalty", "hbadness", "vbadness", "uchyph",
    "lefthyphenmin", "righthyphenmin", "doublehyphendemerits", "finalhyphendemerits", "interlinepenalty",
    "displaywidowpenalty", "predisplaypenalty", "postdisplaypenalty", "emergencystretch", "parindent", "hfuzz",
    "vfuzz", "lineskiplimit", "baselineskip", "lineskip", "parskip",
];

/// The value at the start of `word` (after an optional `=`), and how many bytes it takes:
/// an integer, or a dimension in pt (`dimen`).
pub(crate) fn parameter_value(word: &str, dimen: bool) -> Option<(f64, usize)> {
    let lead = word.len() - word.trim_start_matches('=').len();
    let rest = &word[lead..];
    let digits = rest
        .char_indices()
        .find(|&(i, c)| !(c.is_ascii_digit() || (dimen && matches!(c, '.' | ',')) || (i == 0 && matches!(c, '-' | '+'))))
        .map_or(rest.len(), |(i, _)| i);
    if digits == 0 {
        return None;
    }
    if !dimen {
        return Some((rest[..digits].parse::<i64>().ok()? as f64, lead + digits));
    }
    let unit = rest.get(digits..digits + 2)?;
    Some((dimen_pt(&rest[..digits + 2])?, lead + digits + unit.len()))
}

/// The interword glue of TeX's text fonts at 10pt (`\fontdimen` 2, 3, 4 and 7: space,
/// stretch, shrink, extra space after a sentence), for a series and shape.
pub(crate) fn interword(bold: bool, italic: bool) -> (f64, f64, f64, f64) {
    match (bold, italic) {
        (false, false) => (3.33333, 1.66666, 1.11111, 1.11111), // cmr10
        (true, false) => (3.83331, 1.91666, 1.27777, 1.27777),  // cmbx10
        (false, true) => (3.57774, 1.53333, 1.0222, 1.0222),    // cmti10
        (true, true) => (4.14441, 1.76663, 1.17776, 1.17776),   // cmbxti10
    }
}

/// TeX's `\sfcode` of a character under LaTeX's `\nonfrenchspacing`: 3000 after a sentence's
/// end, 2000 after a colon, 1500 a semicolon, 1250 a comma, 999 an uppercase letter, 0 (no
/// change) a closing parenthesis, bracket or quote, else 1000.
pub(crate) fn sfcode(c: char) -> u32 {
    match c {
        '.' | '?' | '!' => 3000,
        ':' => 2000,
        ';' => 1500,
        ',' => 1250,
        ')' | ']' | '\'' | '\u{2019}' | '\u{201D}' => 0,
        c if c.is_ascii_uppercase() => 999,
        _ => 1000,
    }
}

/// The space factor after a character of code `f`, from `sf` (TeX's main loop, §1034).
pub(crate) fn space_factor(sf: u32, f: u32) -> u32 {
    match f {
        0 => sf,
        f if f > 1000 && sf < 1000 => 1000,
        f => f,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn dimensions_take_tex_units() {
        assert!((dimen_pt("12cm").unwrap() - 341.433_07).abs() < 1e-4);
        assert!((dimen_pt("1in").unwrap() - 72.27).abs() < 1e-9);
        assert_eq!(dimen_pt("11em"), Some(110.0));
        assert_eq!(dimen_pt("-2.5pt"), Some(-2.5));
        assert_eq!(dimen_pt(" 3 pt "), Some(3.0));
        assert_eq!(dimen_pt(".5em"), Some(5.0));
        assert_eq!(dimen_pt("\\linewidth"), None);
        assert_eq!(dimen_pt("12"), None);
        assert_eq!(dimen_pt("1pt plus 1fil"), None);
    }

    #[test]
    fn parameter_values_read_as_tex_reads_them() {
        assert_eq!(parameter_value("=10000", false), Some((10000.0, 6)));
        assert_eq!(parameter_value("200x", false), Some((200.0, 3)));
        assert_eq!(parameter_value("=-50", false), Some((-50.0, 4)));
        assert_eq!(parameter_value("=3em", true), Some((30.0, 4)));
        assert_eq!(parameter_value("1.5pt", true), Some((1.5, 5)));
        assert_eq!(parameter_value("=", false), None);
        assert_eq!(parameter_value("pt", true), None);
    }

    #[test]
    fn the_space_factor_follows_texs_rule() {
        // a period after a capital is not a sentence's end
        assert_eq!(space_factor(space_factor(1000, sfcode('A')), sfcode('.')), 1000);
        assert_eq!(space_factor(space_factor(1000, sfcode('a')), sfcode('.')), 3000);
        // a closing parenthesis keeps what came before it
        assert_eq!(space_factor(3000, sfcode(')')), 3000);
    }
}
