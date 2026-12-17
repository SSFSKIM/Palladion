//! A `Tex` set as LaTeX sets Manim's file (Y6's `PLD_TS_TEX`): the author's string is a
//! paragraph of TeX's text mode in the environment Manim writes around it, each `$…$` its
//! own math list in text style, the lines broken by TeX's algorithm (`paragraph`).
//!
//! Text is set from Computer Modern's TFM files as TeX sets it (`tfm`): each character at
//! the position the DVI gives it, its ligatures and kerns from the font's program, its
//! spaces from the font's parameters and the space factor, each glyph drawn with its
//! character's own outline. Mathematics keeps the math layout (`math::typeset_in`).
//!
//! Markers. Manim puts a `\special` at each group boundary; a marker ends a control word
//! (the source is read with a space there, which TeX's reading of the `\special` amounts
//! to) and no ligature or kern crosses it.
//!
//! The result. Items come line-major, each line left to right, a formula's in the math
//! layout's order, each with its line. The syntax tree is the paragraph's root, its text
//! runs (between formulas) and their words (the glyphs between two spaces), the commands
//! that nest among them, and each formula with its math tree below it. A natural paragraph
//! (`center`, none, `flushleft`, `flushright`) reports the union of its boxes, set where
//! the lines' glue puts them, with its origin at the union's left on the first baseline; a
//! `minipage` reports TeX's box.
use mitex_parser::syntax::{CmdItem, EnvItem, SyntaxElement as Elem, SyntaxKind as K, SyntaxNode};
use rowan::ast::AstNode;

use crate::emitter::OffsetMap;
use crate::paragraph::{self, Align, Flex, Item as PItem, Metrics, Params, Pos};
use crate::tfm::{self, Input, Shaped, Sized, UNITY};
use crate::{ErrorKind, NONE, SyntaxNode as NodeOut, TexRequest, TsError, Typeset};

/// LaTeX's `\linewidth` in Manim's template (`standalone` on `article` at 10pt).
const LINE_WIDTH: f64 = 345.0;
/// The library's em, in pt.
const EM: f64 = crate::world::EM_PT;

fn pt(sp: i64) -> f64 {
    sp as f64 / UNITY as f64
}

fn invalid(m: impl Into<String>) -> TsError {
    TsError::new(ErrorKind::Invalid, m)
}

fn refuse(m: impl Into<String>) -> TsError {
    TsError::new(ErrorKind::Convert, m)
}

/// How the environment sets the paragraph: its parameters, and for a sized box its width
/// and position.
struct Env {
    params: Params,
    sized: Option<(f64, Pos)>,
    /// standalone's preview takes the last line back out of a paragraph the document ends in
    /// (Manim's file for no environment) and sets it again at its natural width: its glue
    /// takes no stretch or shrink, a `\hfil` none (measured: `A\hfil B` is 14.58337pt)
    natural_last: bool,
}

fn environment(env: &str) -> Result<Env, TsError> {
    // the parameters LaTeX has inside standalone's preview box (\@parboxrestore, then
    // \sloppy: tolerance 9999, \emergencystretch 30pt), measured with \showthe; the
    // environments change only the alignment
    let with = |align| Env { params: Params { align, ..Params::default() }, sized: None, natural_last: false };
    match env {
        "center" => Ok(with(Align::Centering)),
        "" => Ok(Env { natural_last: true, ..with(Align::Justified) }),
        "flushleft" => Ok(with(Align::RaggedRight)),
        "flushright" => Ok(with(Align::RaggedLeft)),
        e if e.starts_with("minipage}") => {
            let rest = &e["minipage}".len()..];
            let (pos, rest) = match rest.strip_prefix('[') {
                Some(r) => {
                    let (p, r) = r.split_once(']').ok_or_else(|| invalid(format!("environment {env:?}: an unclosed position")))?;
                    let pos = match p.trim() {
                        "c" => Pos::Center,
                        "t" => Pos::Top,
                        "b" => Pos::Bottom,
                        p => return Err(invalid(format!("environment {env:?}: position [{p}] is not one of t, c, b"))),
                    };
                    (pos, r)
                }
                None => (Pos::Center, rest),
            };
            let w = rest
                .strip_prefix('{')
                .and_then(|w| crate::textmode::dimen_pt(w.trim_end_matches('}')))
                .ok_or_else(|| invalid(format!("environment {env:?}: not a minipage width the library reads")))?;
            Ok(Env { params: Params::default(), sized: Some((w, pos)), natural_last: false })
        }
        e => Err(invalid(format!(
            "environment {e:?} is not one a Tex is set in here (center, flushleft, flushright, minipage}}{{width}}, or none)"
        ))),
    }
}

/// The source as it is read: a space where a marker ends a control word, which the source
/// would otherwise continue (`\quad` then a marker then `cofactors`), and where a marker
/// parts two `$` (`Tex("$a$", "$b$")`), which would otherwise read as `$$`. `ins` holds
/// the source offsets of the spaces; such a space is no glue (`inserted`), as TeX's
/// `\special` is none.
struct Prepared {
    text: String,
    ins: Vec<u32>,
}

impl Prepared {
    fn new(src: &str, markers: &[u32]) -> Prepared {
        let b = src.as_bytes();
        let mut ins = Vec::new();
        let mut i = 0;
        while i < b.len() {
            match b[i] {
                b'%' => {
                    while i < b.len() && b[i] != b'\n' {
                        i += 1;
                    }
                }
                b'\\' if i + 1 < b.len() && b[i + 1].is_ascii_alphabetic() => {
                    let mut j = i + 1;
                    while j < b.len() && b[j].is_ascii_alphabetic() {
                        j += 1;
                    }
                    let lo = markers.partition_point(|&m| (m as usize) <= i + 1);
                    let hi = markers.partition_point(|&m| (m as usize) < j);
                    for &m in &markers[lo..hi] {
                        if ins.last() != Some(&m) {
                            ins.push(m);
                        }
                    }
                    i = j;
                    continue;
                }
                b'\\' => i += 1,
                // a marker between two dollars: each closes or opens its own formula, as
                // the `\special` between them makes them in TeX, never one `$$`
                b'$' if b.get(i + 1) == Some(&b'$') && markers.binary_search(&((i + 1) as u32)).is_ok() => {
                    if ins.last() != Some(&((i + 1) as u32)) {
                        ins.push((i + 1) as u32);
                    }
                }
                _ => {}
            }
            i += 1;
        }
        let mut text = String::with_capacity(src.len() + ins.len());
        let mut last = 0;
        for &m in &ins {
            text.push_str(&src[last..m as usize]);
            text.push(' ');
            last = m as usize;
        }
        text.push_str(&src[last..]);
        Prepared { text, ins }
    }

    /// A read offset as a source offset.
    fn orig(&self, p: u32) -> u32 {
        // the k-th space sits at read offset ins[k] + k
        let k = self.ins.iter().enumerate().take_while(|&(k, &m)| m + (k as u32) < p).count();
        p - k as u32
    }

    /// A source offset (a marker) as a read offset, before any space inserted there.
    fn read(&self, m: u32) -> u32 {
        m + self.ins.partition_point(|&q| q < m) as u32
    }

    /// Whether read range `r` is exactly one space this reading inserted: a marker's,
    /// which sets no glue.
    fn inserted(&self, r: (u32, u32)) -> bool {
        r.1 == r.0 + 1 && self.ins.iter().enumerate().any(|(k, &m)| m + k as u32 == r.0)
    }
}

/// The font LaTeX selects: family, series, shape and size (the 10pt class's sizes).
#[derive(Debug, Clone, Copy, PartialEq)]
struct Style {
    tt: bool,
    bold: bool,
    shape: Shape,
    size: usize,
}

#[derive(Debug, Clone, Copy, PartialEq)]
enum Shape {
    Up,
    It,
    Sl,
    Sc,
}

/// LaTeX's sizes at the 10pt class (`size10.clo`): the size as the font is loaded and its
/// `\baselineskip`.
const SIZES: [(&str, f64); 10] = [
    ("5", 6.0),
    ("7", 8.0),
    ("8", 9.5),
    ("9", 11.0),
    ("10", 12.0),
    ("12", 14.0),
    ("14.4", 18.0),
    ("17.28", 22.0),
    ("20.74", 25.0),
    ("24.88", 30.0),
];
const NORMAL: usize = 4;

impl Style {
    const fn normal() -> Style {
        Style { tt: false, bold: false, shape: Shape::Up, size: NORMAL }
    }

    /// The TFM file LaTeX's `ot1cmr.fd` and `ot1cmtt.fd` name for the style, at its size.
    fn font(&self) -> Result<Sized, TsError> {
        let s = SIZES[self.size].0;
        let pick = |small: &[(&str, &'static str)], big: &'static str| small.iter().find(|(k, _)| *k == s).map_or(big, |(_, f)| *f);
        let name: &str = if self.tt {
            if !matches!(self.shape, Shape::Up) {
                return Err(refuse("a typewriter font in italic, slanted or small capitals is not set here"));
            }
            // ot1cmtt.fd: bold typewriter substitutes the medium
            pick(&[("5", "cmtt8"), ("7", "cmtt8"), ("8", "cmtt8"), ("9", "cmtt9"), ("10", "cmtt10")], "cmtt12")
        } else {
            match (self.bold, self.shape) {
                (false, Shape::Up) => pick(&[("5", "cmr5"), ("7", "cmr7"), ("8", "cmr8"), ("9", "cmr9"), ("10", "cmr10"), ("12", "cmr12"), ("14.4", "cmr12")], "cmr17"),
                // ot1cmr.fd has no bold small capitals: LaTeX substitutes bold upright
                (true, Shape::Up | Shape::Sc) => pick(&[("5", "cmbx5"), ("7", "cmbx7"), ("8", "cmbx8"), ("9", "cmbx9"), ("10", "cmbx10")], "cmbx12"),
                (false, Shape::It) => pick(&[("5", "cmti7"), ("7", "cmti7"), ("8", "cmti8"), ("9", "cmti9"), ("10", "cmti10")], "cmti12"),
                (true, Shape::It) => "cmbxti10",
                (false, Shape::Sl) => pick(&[("5", "cmsl8"), ("7", "cmsl8"), ("8", "cmsl8"), ("9", "cmsl9"), ("10", "cmsl10")], "cmsl12"),
                (true, Shape::Sl) => "cmbxsl10",
                (false, Shape::Sc) => "cmcsc10",
            }
        };
        let f = tfm::font(name).expect("every font the selection names is bundled");
        Ok(Sized::new(f, tfm::pt_to_sp(s)))
    }

    /// The size in pt.
    fn size_pt(&self) -> f64 {
        SIZES[self.size].0.parse().unwrap()
    }
}

/// One element of a horizontal list, between the glue and breaks the paragraph builder
/// sees. Lengths in pt.
#[derive(Debug, Clone)]
enum H {
    /// A character of a text font, raised by `raise` (an accent over a taller letter), with
    /// the source it sets and its word.
    Glyph { font: Sized, code: u8, source: (u32, u32), raise: f64, word: u32 },
    Kern(f64),
    /// A kern of the font's ligature and kern program, between two of its characters.
    FontKern(f64),
    /// A formula, by index.
    Math(usize),
    /// A box (`\mbox`, `\parbox`, `minipage`), by index.
    Boxed(usize),
}

/// A set formula: its content, and the read range of the `$…$` and of its body; a symbol
/// set in mathematics for a text command (`\checkmark`) has no body and its command's range.
struct Formula {
    ts: Typeset,
    range: (u32, u32),
    body: Option<u32>,
    scale: f64,
}

impl Formula {
    fn metrics(&self) -> Metrics {
        let c = &self.ts.content;
        let k = EM * self.scale;
        Metrics { w: f64::from(c.width) * k, h: f64::from(c.height) * k, d: f64::from(c.depth) * k }
    }
}

/// What a box holds, placed: each leaf at (x, y) from the box's origin (its left end on its
/// reference line, y up), in pt.
#[derive(Debug, Clone, Copy)]
enum Leaf {
    Glyph { font: Sized, code: u8, source: (u32, u32), word: u32 },
    Math(usize),
}

struct HBox {
    m: Metrics,
    leaves: Vec<(Leaf, f64, f64)>,
}

/// A horizontal list as it is collected: the pieces (runs between breakable glue) and the
/// list of pieces, glue and breaks `paragraph::set` reads, with TeX's paragraph state.
struct Coll {
    items: Vec<PItem>,
    pieces: Vec<Vec<H>>,
    open: bool,
    /// characters not yet shaped, all in `run_font`, and where the last of them ends
    run: Vec<Input>,
    run_font: Option<Sized>,
    run_end: u32,
    style: Style,
    params: Params,
    seg_params: Vec<Params>,
    sf: u32,
    started: bool,
    newlines: u32,
    segments: usize,
    spaced: bool,
    noindent: bool,
    parskip: f64,
    /// the word the next character belongs to: a new one after each space, glue, break or
    /// formula
    cur_word: u32,
    /// where the last interword space came from (a read offset)
    space_at: u32,
}

impl Coll {
    fn new(style: Style, params: Params) -> Coll {
        Coll {
            items: vec![],
            pieces: vec![],
            open: false,
            run: vec![],
            run_font: None,
            run_end: 0,
            style,
            params,
            seg_params: vec![],
            sf: 1000,
            started: false,
            newlines: 0,
            segments: 0,
            spaced: false,
            noindent: false,
            parskip: 0.0,
            cur_word: 0,
            space_at: 0,
        }
    }

    fn begin(&mut self) {
        if !self.started {
            self.started = true;
            self.parskip = self.params.parskip;
            if self.params.parindent != 0.0 && !self.noindent {
                self.items.push(PItem::Glue { w: self.params.parindent, stretch: Flex::default(), shrink: 0.0, breakable: false });
            }
            self.noindent = false;
        }
    }

    fn open_piece(&mut self) {
        if !self.open {
            self.begin();
            self.pieces.push(vec![]);
            self.items.push(PItem::Piece(self.pieces.len() - 1));
            self.open = true;
            self.spaced = false;
        }
    }

    /// Shapes the pending characters into the open piece: TeX's main loop over the run,
    /// with a break opportunity after an explicit hyphen inside it.
    fn flush(&mut self) {
        let Some(font) = self.run_font.take() else { return };
        let run = std::mem::take(&mut self.run);
        let shaped = font.shape(&run);
        // LaTeX's \hyphenchar: the hyphen in its text fonts, none in the typewriter's
        let hyphen = (!font.font.name.starts_with("cmtt")).then_some(b'-');
        for (i, s) in shaped.iter().enumerate() {
            match *s {
                Shaped::Char { code, source, .. } => {
                    let w = self.cur_word;
                    self.pieces.last_mut().unwrap().push(H::Glyph { font, code, source, raise: 0.0, word: w });
                    if Some(code) == hyphen && i + 1 < shaped.len() {
                        self.open = false;
                        self.items.push(PItem::ExHyphen);
                        self.open_piece();
                    }
                }
                Shaped::Kern(k) => self.pieces.last_mut().unwrap().push(H::FontKern(pt(k))),
            }
        }
    }

    fn close(&mut self) {
        self.flush();
        self.open = false;
    }

    /// Appends an element after the pending characters.
    fn push(&mut self, h: H) {
        self.flush();
        self.open_piece();
        self.pieces.last_mut().unwrap().push(h);
    }

    /// The interword glue after the last character (§1041–§1044), in the font in force.
    fn space(&mut self, sf: u32, breakable: bool) -> Result<(), TsError> {
        if !self.started {
            return Ok(());
        }
        self.close();
        let f = self.style.font()?;
        let (mut w, mut st, mut sh) = (f.param(2), f.param(3), f.param(4));
        if sf != 1000 {
            if sf >= 2000 {
                w += f.param(7);
            }
            st = xn_over_d(st, i64::from(sf), 1000);
            sh = xn_over_d(sh, 1000, i64::from(sf));
        }
        self.items.push(PItem::Glue { w: pt(w), stretch: Flex::finite(pt(st)), shrink: pt(sh), breakable });
        self.spaced = breakable;
        self.cur_word += 1;
        Ok(())
    }

    fn glue(&mut self, w: f64, stretch: Flex) {
        self.close();
        self.begin();
        self.items.push(PItem::Glue { w, stretch, shrink: 0.0, breakable: true });
        self.spaced = false;
        self.cur_word += 1;
    }

    fn brk(&mut self, skip: f64, justify: bool, par: bool) {
        self.close();
        if self.started {
            self.items.push(PItem::Break { skip, justify, par });
            self.segments += 1;
            if par {
                self.end_paragraph();
            }
        } else if let Some(PItem::Break { skip: s, .. }) = self.items.last_mut() {
            *s += skip;
        }
        self.started = !par && self.started;
        self.sf = 1000;
        self.cur_word += 1;
    }

    fn end_paragraph(&mut self) {
        let params = Params { parskip: self.parskip, ..self.params };
        self.seg_params.extend(std::iter::repeat_n(params, self.segments));
        self.segments = 0;
    }

    fn newline(&mut self, skip: f64) {
        let par = !matches!(self.params.align, Align::Justified);
        self.brk(skip, false, par);
    }

    fn finish(&mut self) {
        self.close();
        self.segments += 1;
        self.end_paragraph();
    }
}

/// A length in pt, its em the font's quad and its ex the font's x-height (`textmode::dimen_pt`
/// reads them as cmr10's, 10pt and 4.30554pt).
fn font_length(s: &str, f: Sized) -> Option<f64> {
    let v = crate::textmode::dimen_pt(s)?;
    let unit = s.trim();
    Some(if unit.ends_with("em") {
        v / 10.0 * pt(f.param(6))
    } else if unit.ends_with("ex") {
        v / 4.30554 * pt(f.param(5))
    } else {
        v
    })
}

/// TeX's `xn_over_d` (§107): x·n/d, truncated toward zero.
fn xn_over_d(x: i64, n: i64, d: i64) -> i64 {
    let (neg, x) = (x < 0, x.abs());
    let t = (x % 32768) * n;
    let mut u = (x / 32768) * n + (t / 32768);
    let v = (u % d) * 32768 + (t % 32768);
    u = 32768 * (u / d) + (v / d);
    if neg { -u } else { u }
}

/// A character's position in the OT1 encoding of the font, or the accent and the letter
/// LaTeX composes it from.
enum Ot1 {
    Code(u8),
    Accented(u8, u8),
    /// Å: `ot1enc.def`'s `\AA`, a ring over the A that is no `\accent`
    RingA,
}

/// The accents of OT1 (`ot1enc.def`): `\` ' ^ " ~ = . u v H r` and the cedilla.
fn accent_code(name: &str) -> Option<u8> {
    Some(match name {
        "`" => 0o22,
        "'" => 0o23,
        "v" => 0o24,
        "u" => 0o25,
        "=" => 0o26,
        "r" => 0o27,
        "c" => 0o30,
        "^" => 0o136,
        "." => 0o137,
        "H" => 0o175,
        "~" => 0o176,
        "\"" => 0o177,
        _ => return None,
    })
}

fn ot1(c: char, tt: bool) -> Option<Ot1> {
    use Ot1::*;
    if tt {
        return (c.is_ascii_graphic()).then_some(Code(c as u8));
    }
    Some(match c {
        '"' => Code(0o42),
        '<' => Code(0o74), // ¡ in OT1, as LaTeX sets a typed <
        '>' => Code(0o76), // ¿
        '|' => Code(0o174), // the em dash
        '\\' | '{' | '}' | '_' | '^' | '~' | '$' => return None,
        c if c.is_ascii_graphic() => Code(c as u8),
        '\u{2018}' => Code(0o140),
        '\u{2019}' => Code(0o47),
        '\u{201C}' => Code(0o134),
        '\u{201D}' => Code(0o42),
        '\u{2013}' => Code(0o173),
        '\u{2014}' => Code(0o174),
        '¡' => Code(0o74),
        '¿' => Code(0o76),
        'ı' => Code(0o20),
        'ȷ' => Code(0o21),
        'ß' => Code(0o31),
        'æ' => Code(0o32),
        'œ' => Code(0o33),
        'ø' => Code(0o34),
        'Æ' => Code(0o35),
        'Œ' => Code(0o36),
        'Ø' => Code(0o37),
        'Å' => RingA,
        c => {
            let (base, acc) = accented(c)?;
            // LaTeX accents i's dotless form (`ot1enc.def`'s composites)
            let b = if base == 'i' && acc != "." { 0o20 } else { base as u8 };
            Accented(accent_code(acc)?, b)
        }
    })
}

/// A precomposed letter as LaTeX's `utf8` input sets it in OT1: its base and accent.
fn accented(c: char) -> Option<(char, &'static str)> {
    const T: &[(&str, char, &str)] = &[
        ("ÀÈÌÒÙàèìòù", '`', ""),
        ("ÁÉÍÓÚÝáéíóúýĆćĹĺŃńŔŕŚśŹź", '\'', ""),
        ("ÂÊÎÔÛâêîôûĈĉĜĝĤĥĴĵŜŝŴŵŶŷ", '^', ""),
        ("ÄËÏÖÜäëïöüÿŸ", '"', ""),
        ("ÃÑÕãñõĨĩŨũ", '~', ""),
        ("ĀāĒēĪīŌōŪū", '=', ""),
        ("ĊċĖėĠġŻżİ", '.', ""),
        ("ĂăĔĕĞğĬĭŎŏŬŭ", 'u', ""),
        ("ČčĎďĚěĽľŇňŘřŠšŤťŽž", 'v', ""),
        ("ŐőŰű", 'H', ""),
        ("åŮů", 'r', ""),
        ("ç", 'c', ""),
    ];
    const BASES: &[(&str, &str)] = &[
        ("ÀÈÌÒÙàèìòù", "AEIOUaeiou"),
        ("ÁÉÍÓÚÝáéíóúýĆćĹĺŃńŔŕŚśŹź", "AEIOUYaeiouyCcLlNnRrSsZz"),
        ("ÂÊÎÔÛâêîôûĈĉĜĝĤĥĴĵŜŝŴŵŶŷ", "AEIOUaeiouCcGgHhJjSsWwYy"),
        ("ÄËÏÖÜäëïöüÿŸ", "AEIOUaeiouyY"),
        ("ÃÑÕãñõĨĩŨũ", "ANOanoIiUu"),
        ("ĀāĒēĪīŌōŪū", "AaEeIiOoUu"),
        ("ĊċĖėĠġŻżİ", "CcEeGgZzI"),
        ("ĂăĔĕĞğĬĭŎŏŬŭ", "AaEeGgIiOoUu"),
        ("ČčĎďĚěĽľŇňŘřŠšŤťŽž", "CcDdEeLlNnRrSsTtZz"),
        ("ŐőŰű", "OoUu"),
        ("åŮů", "aUu"),
        ("ç", "c"),
    ];
    for ((set, acc, _), (_, bases)) in T.iter().zip(BASES) {
        if let Some(i) = set.chars().position(|x| x == c) {
            let base = bases.chars().nth(i)?;
            let name: &'static str = match acc {
                '`' => "`",
                '\'' => "'",
                '^' => "^",
                '"' => "\"",
                '~' => "~",
                '=' => "=",
                '.' => ".",
                'u' => "u",
                'v' => "v",
                'H' => "H",
                'r' => "r",
                _ => "c",
            };
            return Some((base, name));
        }
    }
    None
}

/// Text commands LaTeX takes from a mathematics font (OMS, OML, the AMS symbols): set as
/// that symbol in mathematics, at the size in force.
fn math_symbol(name: &str) -> Option<&'static str> {
    Some(match name {
        "checkmark" => "\\checkmark",
        "textbullet" => "\\bullet",
        "textperiodcentered" => "\\cdot",
        "textsection" | "S" => "\\S",
        "textparagraph" | "P" => "\\P",
        "textdagger" | "dag" => "\\dagger",
        "textdaggerdbl" | "ddag" => "\\ddagger",
        "{" | "textbraceleft" => "\\{",
        "}" | "textbraceright" => "\\}",
        "textbackslash" => "\\backslash",
        "textless" => "<",
        "textgreater" => ">",
        "textbar" => "|",
        "textbardbl" => "\\|",
        _ => return None,
    })
}

/// The walk of the syntax tree into horizontal lists.
struct Ctx<'a> {
    read: &'a Prepared,
    om: &'a OffsetMap,
    /// marker offsets, as read offsets
    markers: Vec<u32>,
    formulas: Vec<Formula>,
    boxes: Vec<HBox>,
    /// read ranges of the commands and environments met in text, for the tree
    cmds: Vec<(u32, u32, &'static str)>,
    pending_param: Option<(&'static str, bool)>,
    /// a `\kern` whose length is the text that follows
    pending_kern: bool,
    /// a run of text in mathematics (`text_box`), which refuses a formula before setting it
    in_math: bool,
    skip_next_space: bool,
}

fn text_of(e: &Elem) -> String {
    match e {
        Elem::Token(t) => t.text().to_string(),
        Elem::Node(n) => n.text().to_string(),
    }
}

fn unbrace(s: &str) -> &str {
    let t = s.trim();
    t.strip_prefix('{').and_then(|t| t.strip_suffix('}')).unwrap_or(t)
}

impl Ctx<'_> {
    /// An element's range, as read offsets.
    fn range(&self, e: &Elem) -> (u32, u32) {
        let r = e.text_range();
        (self.om.start(r.start().into()), self.om.end(r.end().into()))
    }

    fn marker_between(&self, a: u32, b: u32) -> bool {
        let i = self.markers.partition_point(|&m| m < a);
        self.markers.get(i).is_some_and(|&m| m <= b)
    }

    /// A character of text at read range `src`.
    fn char(&mut self, c: &mut Coll, ch: char, src: (u32, u32)) -> Result<(), TsError> {
        let font = c.style.font()?;
        // what LaTeX's utf8 input makes of a no-break space and an ellipsis
        if ch == '\u{A0}' {
            c.begin();
            return c.space(1000, false);
        }
        if ch == '\u{2026}' {
            return self.ellipsis(c, font, src);
        }
        let code = ot1(ch, c.style.tt).ok_or_else(|| TsError::new(ErrorKind::Glyph, format!("{ch:?} is not a character LaTeX's OT1 text fonts set")))?;
        match code {
            Ot1::Code(code) => self.code(c, font, code, src),
            Ot1::Accented(acc, base) => self.accent(c, font, acc, Some((base, src)), src),
            Ot1::RingA => self.ring_a(c, font, src),
        }?;
        c.sf = crate::textmode::space_factor(c.sf, crate::textmode::sfcode(ch));
        Ok(())
    }

    /// Character `code` of `font` into the run, which ends at a marker, a change of font or
    /// anything not a character.
    fn code(&mut self, c: &mut Coll, font: Sized, code: u8, src: (u32, u32)) -> Result<(), TsError> {
        if !font.exists(code) {
            return Err(TsError::new(ErrorKind::Glyph, format!("{} has no character {code:#o}", font.font.name)));
        }
        if c.run_font != Some(font) || (!c.run.is_empty() && self.marker_between(c.run_end, src.0)) {
            c.flush();
        }
        c.open_piece();
        c.run_font = Some(font);
        c.run.push(Input { code, source: src });
        c.run_end = src.1;
        Ok(())
    }

    /// LaTeX's `\textellipsis`: three full stops, each followed by a kern of the font's
    /// interword stretch.
    fn ellipsis(&mut self, c: &mut Coll, font: Sized, src: (u32, u32)) -> Result<(), TsError> {
        let k = pt(font.param(3));
        for _ in 0..3 {
            self.code(c, font, b'.', src)?;
            c.push(H::Kern(k));
        }
        c.sf = 1000;
        Ok(())
    }

    /// `ot1enc.def`'s `\AA`: `\rlap{\raise.67\dimen@\hbox{\char23}}A`, `\dimen@` the height of
    /// an h less the x-height.
    fn ring_a(&mut self, c: &mut Coll, font: Sized, src: (u32, u32)) -> Result<(), TsError> {
        c.flush();
        // TeX reads .67 as a fraction of 2^16, rounded, and scales the dimension by it
        let raise = xn_over_d(font.height(b'h') - font.param(5), 43909, 65536);
        let word = c.cur_word;
        c.push(H::Glyph { font, code: 0o27, source: src, raise: pt(raise), word });
        c.push(H::Kern(-pt(font.width(0o27))));
        self.code(c, font, b'A', src)?;
        c.sf = 1000;
        Ok(())
    }

    /// TeX's `\accent` (§1123–§1125): the accent centred over the letter by their widths,
    /// the letter's height and the fonts' slants, raised by the letter's height above the
    /// x-height.
    fn accent(&mut self, c: &mut Coll, font: Sized, acc: u8, base: Option<(u8, (u32, u32))>, cmd: (u32, u32)) -> Result<(), TsError> {
        c.flush();
        let a = font.width(acc);
        let x = font.param(5);
        let s = font.slant();
        let word = c.cur_word;
        match base {
            None => c.push(H::Glyph { font, code: acc, source: cmd, raise: 0.0, word }),
            Some((b, src)) => {
                if !font.exists(b) {
                    return Err(TsError::new(ErrorKind::Glyph, format!("{} has no character {b:#o}", font.font.name)));
                }
                let (w, h, t) = (font.width(b), font.height(b), font.slant());
                let raise = if h != x { pt(h - x) } else { 0.0 };
                let delta = ((w - a) as f64 / 2.0 + h as f64 * t - x as f64 * s).round() as i64;
                c.push(H::Kern(pt(delta)));
                c.push(H::Glyph { font, code: acc, source: cmd, raise, word });
                c.push(H::Kern(pt(-a - delta)));
                c.push(H::Glyph { font, code: b, source: src, raise: 0.0, word });
            }
        }
        c.sf = 1000;
        Ok(())
    }

    /// The elements of a list, in order (2a's `collect`, for text set from TFM).
    fn collect(&mut self, c: &mut Coll, elems: Vec<Elem>) -> Result<(), TsError> {
        let mut i = 0;
        while i < elems.len() {
            let elem = elems[i].clone();
            i += 1;
            let kind = elem.kind();
            if !matches!(kind, K::TokenWhiteSpace | K::TokenLineBreak) {
                c.newlines = 0;
            }
            if self.pending_kern && !matches!(kind, K::ItemText | K::ClauseArgument) {
                match kind {
                    K::TokenWhiteSpace | K::TokenLineBreak => continue,
                    K::TokenWord => {
                        // TeX's \kern: its em the font's quad, its ex the font's x-height
                        let text = text_of(&elem);
                        let (_, used) = crate::textmode::parameter_value(&text, true).ok_or_else(|| refuse("\\kern needs a length"))?;
                        let k = font_length(&text[..used], c.style.font()?).ok_or_else(|| refuse("\\kern needs a length"))?;
                        self.pending_kern = false;
                        c.push(H::Kern(k));
                        self.skip_next_space = true;
                        if used < text.len() {
                            self.skip_next_space = false;
                            let (s, _) = self.range(&elem);
                            self.word(c, &text[used..], s + used as u32)?;
                        }
                        continue;
                    }
                    _ => return Err(refuse("\\kern needs a length")),
                }
            }
            if let (Some((name, dimen)), false) = (self.pending_param, matches!(kind, K::ItemText | K::ClauseArgument)) {
                match kind {
                    K::TokenWhiteSpace | K::TokenLineBreak => continue,
                    K::TokenWord => {
                        let text = text_of(&elem);
                        if text.chars().all(|c| c == '=') {
                            continue;
                        }
                        let (mut v, used) =
                            crate::textmode::parameter_value(&text, dimen).ok_or_else(|| refuse(format!("\\{name} needs a value")))?;
                        if dimen && (text[..used].ends_with("em") || text[..used].ends_with("ex")) {
                            v *= c.style.size_pt() / 10.0;
                        }
                        self.pending_param = None;
                        set_parameter(&mut c.params, name, v)?;
                        self.skip_next_space = true;
                        if used < text.len() {
                            self.skip_next_space = false;
                            let (s, _) = self.range(&elem);
                            self.word(c, &text[used..], s + used as u32)?;
                        }
                        continue;
                    }
                    _ => return Err(refuse(format!("\\{name} needs a value"))),
                }
            }
            match kind {
                K::TokenWhiteSpace | K::TokenLineBreak => {
                    let r = self.range(&elem);
                    if self.read.inserted(r) {
                        continue;
                    }
                    // a marker in a run of spaces: TeX reads the spaces on each side of its
                    // `\special` as tokens of their own, so each side sets a space, and a
                    // control word's skipped space is only one before the marker
                    // (`Tex("one ", " two")`, `Tex(r"A\quad", " B")`)
                    let cuts: Vec<u32> = self.markers.iter().copied().filter(|&m| m >= r.0 && m < r.1).collect();
                    if !cuts.is_empty() && !text_of(&elem).contains('\n') {
                        let mut ends = cuts.clone();
                        ends.push(r.1);
                        let mut at = r.0;
                        let mut set = false;
                        for &e in &ends {
                            let skip = at == r.0 && self.skip_next_space && cuts[0] != r.0;
                            if e > at && !skip && c.started {
                                if set {
                                    c.spaced = false;
                                }
                                if !c.spaced || c.open {
                                    c.space(c.sf, true)?;
                                    c.space_at = at;
                                    set = true;
                                }
                            }
                            at = e;
                        }
                        self.skip_next_space = false;
                        continue;
                    }
                    // a control word takes the line's end, not the blank line after it (TeX's
                    // state S, then \par), even one holding spaces, which the lexer gives as
                    // several tokens: the line ends are counted across them
                    let nl = text_of(&elem).matches('\n').count() as u32;
                    if self.skip_next_space && c.newlines + nl < 2 {
                        c.newlines += nl;
                        continue;
                    }
                    self.skip_next_space = false;
                    let had = c.newlines;
                    c.newlines += text_of(&elem).matches('\n').count() as u32;
                    if c.newlines >= 2 {
                        if had < 2 {
                            c.flush();
                            if let Some(PItem::Glue { .. }) = c.items.last() {
                                c.items.pop();
                            }
                            c.brk(0.0, false, true);
                        }
                    } else if !c.spaced || c.open {
                        c.space(c.sf, true)?;
                        c.space_at = self.range(&elem).0;
                    }
                }
                // runs of text and what the parser groups in them (parentheses, brackets, a
                // word with its apostrophe, which it reads as a prime)
                K::ItemText | K::ItemParen | K::ItemBracket | K::ClauseArgument | K::ItemAttachComponent => {
                    let children = elem.as_node().unwrap().children_with_tokens().collect();
                    self.collect(c, children)?;
                }
                K::ItemCurly => {
                    // a group: its boundaries end a run of characters; font changes and
                    // paragraph parameters set inside end with it
                    c.flush();
                    let (style, params) = (c.style, c.params);
                    let children = elem.as_node().unwrap().children_with_tokens().collect();
                    self.collect(c, children)?;
                    c.flush();
                    c.style = style;
                    c.params = params;
                }
                K::TokenComment => {
                    if elems.get(i).is_some_and(|e| e.kind() == K::TokenLineBreak && text_of(e).matches('\n').count() == 1) {
                        i += 1;
                        while elems.get(i).is_some_and(|e| e.kind() == K::TokenWhiteSpace) {
                            i += 1;
                        }
                        c.newlines = 1;
                    }
                }
                // a brace ends a control word's skipping of spaces (`\ss{} ist`)
                // and the spaces on either side of a group are each a space (`a {} b`)
                K::TokenLBrace | K::TokenRBrace => {
                    self.skip_next_space = false;
                    c.flush();
                    c.spaced = false;
                }
                K::ItemBlockComment => {}
                K::TokenWord
                | K::TokenComma
                | K::TokenSlash
                | K::TokenApostrophe
                | K::TokenDitto
                | K::TokenSemicolon
                | K::TokenAsterisk
                | K::TokenAtSign
                | K::TokenLParen
                | K::TokenRParen
                | K::TokenLBracket
                | K::TokenRBracket => {
                    self.skip_next_space = false;
                    let (s, _) = self.range(&elem);
                    self.word(c, &text_of(&elem), s)?;
                }
                K::TokenTilde => {
                    self.skip_next_space = false;
                    c.begin();
                    c.space(1000, false)?;
                }
                K::ItemNewLine => {
                    self.keep_marked_space(c, self.range(&elem).0);
                    let (skip, next) = self.newline_skip(c, &elems, i)?;
                    i = next;
                    c.newline(skip);
                    self.skip_next_space = true;
                }
                K::ItemCmd => {
                    self.skip_next_space = false;
                    // a one-argument text command the parser's specification lacks
                    // (`\textsc`, `\textsl`) is read with the group after it
                    let mut extra = None;
                    let lacks = elem.as_node().unwrap().children().all(|n| n.kind() != K::ClauseArgument);
                    if lacks && CmdItem::cast(elem.as_node().unwrap().clone()).and_then(|c| c.name_tok()).is_some_and(|t| text_style(&t.text()[1..]).is_some()) {
                        let mut j = i;
                        while elems.get(j).is_some_and(|e| matches!(e.kind(), K::TokenWhiteSpace | K::TokenLineBreak)) {
                            j += 1;
                        }
                        if let Some(e) = elems.get(j).filter(|e| e.kind() == K::ItemCurly) {
                            extra = e.as_node().cloned();
                            i = j + 1;
                        }
                    }
                    self.command(c, &elem, extra)?;
                }
                K::ItemEnv => {
                    self.skip_next_space = false;
                    self.env(c, &elem)?;
                }
                K::ItemFormula => {
                    self.skip_next_space = false;
                    self.formula(c, &elem)?;
                }
                K::TokenError => return Err(refuse(format!("LaTeX the library does not read: {}", text_of(&elem).trim()))),
                k => {
                    return Err(refuse(format!("{} is not set in a Tex paragraph ({k:?})", text_of(&elem).trim())));
                }
            }
        }
        Ok(())
    }

    /// A marker after the list's last space keeps it there: TeX removes a paragraph's last
    /// glue (and `\\`'s `\unskip` the line's) only when it is the list's last node, and the
    /// marker's `\special` follows it. The kept space is an empty piece, as the whatsit is.
    fn keep_marked_space(&self, c: &mut Coll, upto: u32) {
        c.flush();
        if matches!(c.items.last(), Some(PItem::Glue { .. })) && self.marker_between(c.space_at + 1, upto) {
            c.open = false;
            c.open_piece();
            c.open = false;
        }
    }

    /// `\\[skip]` and `\\*`: the skip, and the index of the element after them.
    fn newline_skip(&self, c: &Coll, elems: &[Elem], mut i: usize) -> Result<(f64, usize), TsError> {
        let mut skip = 0.0;
        let mut j = i;
        while j < elems.len() && elems[j].kind().is_trivia() {
            j += 1;
        }
        let Some(next) = elems.get(j) else { return Ok((0.0, i)) };
        let mut next = next.clone();
        let mut t = text_of(&next);
        if t == "*" {
            i = j + 1;
            j = i;
            while j < elems.len() && elems[j].kind().is_trivia() {
                j += 1;
            }
            match elems.get(j) {
                Some(n) => {
                    next = n.clone();
                    t = text_of(n);
                }
                None => return Ok((0.0, i)),
            }
        }
        if !t.is_empty() && matches!(next.kind(), K::ItemBracket | K::TokenLBracket) {
            let (arg, end) = if next.kind() == K::ItemBracket {
                (t.clone(), j)
            } else {
                let close = (j + 1..elems.len()).find(|&k| elems[k].kind() == K::TokenRBracket).ok_or_else(|| refuse("\\\\[: the skip has no closing bracket"))?;
                (elems[j..=close].iter().map(text_of).collect::<String>(), close)
            };
            let inner = arg.trim().trim_start_matches('[').trim_end_matches(']');
            skip = match crate::textmode::dimen(inner.trim()) {
                Some(crate::textmode::Dimen::Pt(v)) => v,
                Some(crate::textmode::Dimen::Em(v)) => v * c.style.size_pt(),
                None => return Err(refuse(format!("\\\\{}: not a length the library reads", arg.trim()))),
            };
            i = end + 1;
        }
        Ok((skip, i))
    }

    /// The characters of a token at read offset `base`.
    fn word(&mut self, c: &mut Coll, text: &str, base: u32) -> Result<(), TsError> {
        for (off, ch) in text.char_indices() {
            let s = base + off as u32;
            self.char(c, ch, (s, s + ch.len_utf8() as u32))?;
        }
        Ok(())
    }

    /// A math formula, `$…$`: its own math list in text style.
    fn formula(&mut self, c: &mut Coll, elem: &Elem) -> Result<(), TsError> {
        if self.in_math {
            return Err(refuse("a formula in a run of text is set by the math layout"));
        }
        let node = elem.as_node().unwrap();
        let toks: Vec<_> = node.children_with_tokens().filter(|t| matches!(t.kind(), K::TokenDollar | K::TokenBeginMath | K::TokenEndMath)).collect();
        let (Some(open), Some(close)) = (toks.first(), toks.last()) else { return Err(refuse("a formula without its delimiters")) };
        if toks.len() < 2 || text_of(open) == "$$" || text_of(open) == "\\[" {
            return Err(refuse("display mathematics in a Tex paragraph is not set here"));
        }
        let range = self.range(elem);
        let body = (self.range(open).1, self.range(close).0);
        let src = &self.read.text[body.0 as usize..body.1 as usize];
        let ts = crate::math::typeset_in(src, true)?;
        // at the size in force (`{\\Huge … $x^2$}`), the 10pt formula scaled whole: LaTeX's own
        // script sizes at other sizes (\\DeclareMathSizes) are not modelled
        let scale = c.style.size_pt() / 10.0;
        self.formulas.push(Formula { ts, range, body: Some(body.0), scale });
        c.cur_word += 1;
        c.push(H::Math(self.formulas.len() - 1));
        c.cur_word += 1;
        c.sf = 1000;
        Ok(())
    }

    /// A text command LaTeX takes from a mathematics font, set as that symbol in text style
    /// at the size in force.
    fn symbol_formula(&mut self, c: &mut Coll, tex: &str, range: (u32, u32)) -> Result<(), TsError> {
        if self.in_math {
            return Err(refuse("a symbol from a math font in a run of text is set by the math layout"));
        }
        let ts = crate::math::typeset_in(tex, true)?;
        let scale = c.style.size_pt() / 10.0;
        self.formulas.push(Formula { ts, range, body: None, scale });
        c.push(H::Math(self.formulas.len() - 1));
        c.sf = 1000;
        Ok(())
    }

    fn command(&mut self, c: &mut Coll, elem: &Elem, extra: Option<SyntaxNode>) -> Result<(), TsError> {
        let cmd = CmdItem::cast(elem.as_node().unwrap().clone()).unwrap();
        let name = cmd.name_tok().map(|t| t.text()[1..].to_string()).unwrap_or_default();
        let mut args: Vec<SyntaxNode> = cmd.syntax().children().filter(|n| n.kind() == K::ClauseArgument).collect();
        let mut range = self.range(elem);
        if let Some(x) = extra {
            range.1 = self.range(&Elem::Node(x.clone())).1;
            args.push(x);
        }
        let word = name.chars().all(|c| c.is_ascii_alphabetic()) && !name.is_empty();
        let mut skip_space = word;
        match name.as_str() {
            "par" => c.brk(0.0, false, true),
            "newline" => c.brk(0.0, false, false),
            "linebreak" => c.brk(0.0, true, false),
            "raggedright" => c.params.align = Align::RaggedRight,
            "centering" => c.params.align = Align::Centering,
            "raggedleft" => c.params.align = Align::RaggedLeft,
            "sloppy" => (c.params.tolerance, c.params.emergency_stretch) = (9999, 30.0),
            "fussy" => (c.params.tolerance, c.params.emergency_stretch) = (200, 0.0),
            "noindent" => {
                c.noindent = !c.started;
                c.begin();
            }
            "indent" | "leavevmode" => c.begin(),
            "relax" => c.flush(),
            "" => {
                // `\ `: the font's space at the normal space factor
                c.begin();
                c.space(1000, true)?;
                skip_space = true;
            }
            "/" => {
                // the italic correction of the last character
                c.flush();
                let last = c.pieces.last().filter(|_| c.open).and_then(|p| p.last()).cloned();
                if let Some(H::Glyph { font, code, .. }) = last {
                    let k = font.italic(code);
                    if k != 0 {
                        c.push(H::Kern(pt(k)));
                    }
                }
            }
            "-" | "@" | "nobreak" | "allowbreak" | "null" | "protect" => c.flush(),
            "quad" | "qquad" | "enskip" if args.is_empty() => {
                let em = match name.as_str() {
                    "quad" => 1.0,
                    "qquad" => 2.0,
                    _ => 0.5,
                };
                let quad = pt(c.style.font()?.param(6));
                c.glue(em * quad, Flex::default());
            }
            "hfil" | "hfill" if args.is_empty() => {
                let fil = if name == "hfil" { Flex { fil: 1.0, ..Flex::default() } } else { Flex { fill: 1.0, ..Flex::default() } };
                c.glue(0.0, fil);
            }
            "hspace" => {
                let [arg] = &args[..] else { return Err(refuse("\\hspace needs a length")) };
                let text = arg.text().to_string();
                let w = font_length(unbrace(&text), c.style.font()?)
                    .ok_or_else(|| refuse(format!("\\hspace: {text} is not a length the library reads")))?;
                c.glue(w, Flex::default());
                skip_space = false;
            }
            n if crate::textmode::parameter(n).is_some() => {
                let known = crate::textmode::PARAMETERS.iter().find(|p| **p == n).copied().unwrap();
                self.pending_param = Some((known, crate::textmode::parameter(n).unwrap()));
                skip_space = false;
            }
            n if declaration(n, &mut c.style.clone()).is_some() => {
                c.flush();
                let mut st = c.style;
                declaration(n, &mut st);
                if size_index(n).is_some() {
                    c.params.baselineskip = SIZES[st.size].1;
                }
                c.style = st;
                for arg in &args {
                    // a greedy form (`\bf`) holds the rest of its group as its argument
                    self.skip_next_space = true;
                    self.collect(c, arg.children_with_tokens().collect())?;
                }
            }
            n if text_style(n).is_some() && args.len() == 1 => {
                let f = text_style(n).unwrap();
                c.flush();
                let (outer, params) = (c.style, c.params);
                let mut st = c.style;
                f(&mut st);
                c.style = st;
                self.cmds.push((range.0, range.1, "ItemCmd"));
                self.collect(c, args[0].children_with_tokens().collect())?;
                c.flush();
                // LaTeX's \check@icr: the italic correction after a slanted argument, unless
                // a full stop or comma follows
                if c.style.font()?.slant() > 0.0 && !self.next_is_stop(elem) {
                    let last = c.pieces.last().filter(|_| c.open).and_then(|p| p.last()).cloned();
                    if let Some(H::Glyph { font, code, .. }) = last {
                        let k = font.italic(code);
                        if k != 0 {
                            c.push(H::Kern(pt(k)));
                        }
                    }
                }
                c.style = outer;
                c.params = params;
                skip_space = false;
            }
            "mbox" | "text" | "hbox" if args.len() == 1 => {
                self.cmds.push((range.0, range.1, "ItemCmd"));
                let b = self.hbox(c, args[0].children_with_tokens().collect())?;
                c.push(H::Boxed(b));
                c.sf = 1000;
                skip_space = false;
            }
            "parbox" => {
                self.cmds.push((range.0, range.1, "ItemCmd"));
                let (opts, rest): (Vec<_>, Vec<_>) = args.into_iter().partition(|a| a.first_child().is_some_and(|c| c.kind() == K::ItemBracket));
                let [width, body] = &rest[..] else { return Err(refuse("\\parbox needs a width and a text")) };
                let body: Vec<Elem> = body.first_child().map(|n| n.children_with_tokens().collect()).unwrap_or_default();
                let b = self.parbox(c, "\\parbox", &opts, width, body)?;
                c.push(H::Boxed(b));
                c.sf = 1000;
                skip_space = false;
            }
            n if accent_code(n).is_some() => {
                let acc = accent_code(n).unwrap();
                let font = c.style.font()?;
                if c.style.tt {
                    return Err(refuse(format!("\\{n} in a typewriter font is not set here")));
                }
                let [arg] = &args[..] else { return Err(refuse(format!("\\{n} needs the letter it accents"))) };
                let inner = unbrace(&arg.text().to_string()).to_string();
                let (s, e) = self.range(&Elem::Node(arg.clone()));
                let base = match inner.as_str() {
                    "" => None,
                    "\\i" => Some((0o20, (s, e))),
                    "\\j" => Some((0o21, (s, e))),
                    t if t.chars().count() == 1 => {
                        let ch = t.chars().next().unwrap();
                        let at = s + arg.text().to_string().find(ch).unwrap_or(0) as u32;
                        let b = match (ch, n) {
                            // `ot1enc.def`: an accented i is set on the dotless i
                            ('i', a) if a != "." => 0o20,
                            (ch, _) if ch.is_ascii_alphanumeric() => ch as u8,
                            _ => return Err(refuse(format!("\\{n}{{{t}}}: an accent over that is not set here"))),
                        };
                        Some((b, (at, at + ch.len_utf8() as u32)))
                    }
                    t => return Err(refuse(format!("\\{n}{{{t}}}: an accent over more than one letter is not set here"))),
                };
                if n == "c" && base.is_some_and(|(b, _)| font.height(b) != font.param(5)) {
                    return Err(refuse("\\c over a letter taller than the x-height is not set here"));
                }
                self.cmds.push((range.0, range.1, "ItemCmd"));
                self.accent(c, font, acc, base, range)?;
                // an argument that is a control word unbraced (`\"\i ve`) ends with it, and
                // TeX's reading skips the spaces after it
                skip_space = arg.text().to_string().trim_start().starts_with("\\") && matches!(inner.as_str(), "\\i" | "\\j");
            }
            n if math_symbol(n).is_some() && args.is_empty() => {
                self.cmds.push((range.0, range.1, "ItemCmd"));
                self.symbol_formula(c, math_symbol(n).unwrap(), range)?;
            }
            n if args.is_empty() && crate::textmode::symbol(n).is_some() => {
                use crate::textmode::TextSym;
                match crate::textmode::symbol(n).unwrap() {
                    TextSym::Chars(s) => {
                        let font = c.style.font()?;
                        for ch in s.chars() {
                            if ch == '$' && font.slant() > 0.0 {
                                // OT1's \textdollar: the slanted face's, in an italic font
                                let st = Style { shape: Shape::Sl, ..c.style };
                                self.code(c, st.font()?, 0o44, range)?;
                                continue;
                            }
                            // what OT1 has no slot for, LaTeX's escapes set otherwise: `\$` is cmr's
                            // own dollar; `\{`, `\}`, `\textbackslash` and `\_` come from
                            // mathematics (`\ensuremath`, `\textunderscore`'s rule); `\textasciicircum`
                            // and `\textasciitilde` are accents over nothing
                            if !c.style.tt {
                                let math = match ch {
                                    '{' => Some("\\lbrace"),
                                    '}' => Some("\\rbrace"),
                                    '\\' => Some("\\backslash"),
                                    '_' => Some("\\_"),
                                    _ => None,
                                };
                                if let Some(tex) = math {
                                    self.symbol_formula(c, tex, range)?;
                                    continue;
                                }
                                match ch {
                                    '$' => {
                                        self.code(c, font, 0o44, range)?;
                                        c.sf = crate::textmode::space_factor(c.sf, crate::textmode::sfcode(ch));
                                        continue;
                                    }
                                    '^' | '~' => {
                                        self.accent(c, font, if ch == '^' { 0o136 } else { 0o176 }, None, range)?;
                                        continue;
                                    }
                                    _ => {}
                                }
                            }
                            match ot1(ch, c.style.tt) {
                                Some(Ot1::Code(code)) => self.code(c, font, code, range)?,
                                Some(Ot1::Accented(a, b)) => self.accent(c, font, a, Some((b, range)), range)?,
                                Some(Ot1::RingA) => self.ring_a(c, font, range)?,
                                None => return Err(TsError::new(ErrorKind::Glyph, format!("\\{n} is not set in LaTeX's OT1 text fonts"))),
                            }
                            c.sf = crate::textmode::space_factor(c.sf, crate::textmode::sfcode(ch));
                        }
                        self.cmds.push((range.0, range.1, "ItemCmd"));
                    }
                    TextSym::Space(em) => {
                        let quad = pt(c.style.font()?.param(6));
                        c.push(H::Kern(em * quad));
                    }
                    TextSym::Interword => {
                        c.begin();
                        c.space(1000, true)?;
                    }
                    TextSym::Ellipsis => {
                        let font = c.style.font()?;
                        self.ellipsis(c, font, range)?;
                        self.cmds.push((range.0, range.1, "ItemCmd"));
                    }
                    TextSym::Nothing => c.flush(),
                }
            }
            "kern" if args.is_empty() => {
                c.flush();
                self.pending_kern = true;
            }
            "i" | "j" if args.is_empty() => {
                let font = c.style.font()?;
                self.code(c, font, if name == "i" { 0o20 } else { 0o21 }, range)?;
            }
            "vspace" | "vskip" | "smallskip" | "medskip" | "bigskip" => {
                return Err(refuse(format!("\\{name} (vertical space) in a Tex paragraph is not set here")));
            }
            _ => return Err(refuse(format!("\\{name} is not set in a Tex paragraph here"))),
        }
        self.skip_next_space = skip_space;
        Ok(())
    }

    /// Whether a full stop or comma follows the element (LaTeX's `\nocorrlist`).
    fn next_is_stop(&self, elem: &Elem) -> bool {
        // the next token, the first of a run of text the parser groups (`, otherwise`)
        let next = match elem.next_sibling_or_token() {
            Some(Elem::Node(n)) => n.first_token(),
            Some(Elem::Token(t)) => Some(t),
            None => None,
        };
        match next {
            Some(t) if matches!(t.kind(), K::TokenWord | K::TokenComma) => t.text().starts_with('.') || t.text().starts_with(','),
            _ => false,
        }
    }

    fn env(&mut self, c: &mut Coll, elem: &Elem) -> Result<(), TsError> {
        let env = EnvItem::cast(elem.as_node().unwrap().clone()).unwrap();
        let name = env.name_tok().map(|t| t.text().trim().to_string()).unwrap_or_default();
        if name != "minipage" {
            return Err(refuse(format!("environment {name} in a Tex paragraph is not set here")));
        }
        let range = self.range(elem);
        self.cmds.push((range.0, range.1, "ItemEnv"));
        let (opts, rest): (Vec<_>, Vec<_>) = env.arguments().partition(|a| a.first_child().is_some_and(|c| c.kind() == K::ItemBracket));
        let [width] = &rest[..] else { return Err(refuse("minipage needs a width")) };
        let body: Vec<Elem> = elem
            .as_node()
            .unwrap()
            .children_with_tokens()
            .filter(|c| !matches!(c.kind(), K::ItemBegin | K::ItemEnd))
            .collect();
        let b = self.parbox(c, "minipage", &opts, width, body)?;
        c.push(H::Boxed(b));
        c.sf = 1000;
        Ok(())
    }

    /// `\mbox{…}`: its material in one line at its natural width.
    fn hbox(&mut self, outer: &mut Coll, body: Vec<Elem>) -> Result<usize, TsError> {
        outer.flush();
        let mut c = Coll::new(outer.style, outer.params);
        c.cur_word = outer.cur_word;
        let skip = self.skip_next_space;
        self.skip_next_space = false;
        c.started = true;
        self.collect(&mut c, body)?;
        c.close();
        self.skip_next_space = skip;
        outer.cur_word = c.cur_word + 1;
        let metrics = self.metrics(&c.pieces);
        let mut x = 0.0;
        let mut leaves = Vec::new();
        let (mut h, mut d) = (0.0f64, 0.0f64);
        for it in &c.items {
            match it {
                PItem::Piece(k) => {
                    self.place(&c.pieces[*k], x, 0.0, &mut leaves);
                    x += metrics[*k].w;
                    h = h.max(metrics[*k].h);
                    d = d.max(metrics[*k].d);
                }
                PItem::Glue { w, .. } => x += w,
                PItem::ExHyphen => {}
                PItem::Break { .. } => return Err(refuse("a line break inside \\mbox is not set here")),
            }
        }
        self.boxes.push(HBox { m: Metrics { w: x, h, d }, leaves });
        Ok(self.boxes.len() - 1)
    }

    /// `\parbox[pos]{width}{…}` and `minipage`: the body broken into lines `width` wide, as
    /// LaTeX's `\vbox` holds them.
    fn parbox(&mut self, outer: &mut Coll, what: &str, opts: &[SyntaxNode], width: &SyntaxNode, body: Vec<Elem>) -> Result<usize, TsError> {
        outer.flush();
        let pos = match opts.first().map(|o| unbrace(&o.text().to_string()).trim_matches(['[', ']']).trim().to_string()).as_deref() {
            None | Some("c") => Pos::Center,
            Some("t") => Pos::Top,
            Some("b") => Pos::Bottom,
            Some(p) => return Err(refuse(format!("{what}: position [{p}] is not one of t, c, b"))),
        };
        if opts.len() > 1 {
            return Err(refuse(format!("{what}: a height and an inner position are not supported")));
        }
        let wtext = width.text().to_string();
        let hsize = crate::textmode::dimen_pt(unbrace(&wtext)).ok_or_else(|| refuse(format!("{what}: {} is not a width the library reads", wtext.trim())))?;
        let mut c = Coll::new(outer.style, Params::default());
        c.cur_word = outer.cur_word + 1;
        let skip = self.skip_next_space;
        self.skip_next_space = true;
        let r = self.collect(&mut c, body);
        c.finish();
        self.skip_next_space = skip;
        r?;
        if let Some((name, _)) = self.pending_param.take() {
            return Err(refuse(format!("\\{name} needs a value")));
        }
        outer.cur_word = c.cur_word + 1;
        let (set, _) = self.set(&c, hsize, pos);
        let mut leaves = Vec::new();
        for (&(k, x, y), _) in set.at.iter().zip(&set.line_of) {
            self.place(&c.pieces[k], x, set.height - y, &mut leaves);
        }
        self.boxes.push(HBox { m: Metrics { w: set.width, h: set.height, d: set.depth }, leaves });
        Ok(self.boxes.len() - 1)
    }

    /// The pieces' boxes, as TeX's `hpack` makes them from their characters, formulas and
    /// boxes.
    fn metrics(&self, pieces: &[Vec<H>]) -> Vec<Metrics> {
        pieces
            .iter()
            .map(|p| {
                let mut m = Metrics::default();
                for h in p {
                    let (w, ht, dp) = self.dims(h);
                    m.w += w;
                    if !matches!(h, H::Kern(_) | H::FontKern(_)) {
                        m.h = m.h.max(ht);
                        m.d = m.d.max(dp);
                    }
                }
                m
            })
            .collect()
    }

    /// An element's width, height and depth, in pt.
    fn dims(&self, h: &H) -> (f64, f64, f64) {
        match *h {
            H::Glyph { font, code, raise, .. } => (pt(font.width(code)), pt(font.height(code)) + raise, pt(font.depth(code)) - raise),
            H::Kern(k) | H::FontKern(k) => (k, 0.0, 0.0),
            H::Math(i) => {
                let m = self.formulas[i].metrics();
                (m.w, m.h, m.d)
            }
            H::Boxed(i) => {
                let m = self.boxes[i].m;
                (m.w, m.h, m.d)
            }
        }
    }

    /// The lines of a list `hsize` wide.
    fn set(&self, c: &Coll, hsize: f64, pos: Pos) -> (paragraph::SetBox, Vec<Metrics>) {
        let m = self.metrics(&c.pieces);
        let set = paragraph::set(&c.items, &m, hsize, &c.seg_params, pos);
        (set, m)
    }

    /// A piece's leaves at (x, y) (y up), flattening boxes.
    fn place(&self, piece: &[H], mut x: f64, y: f64, out: &mut Vec<(Leaf, f64, f64)>) {
        for h in piece {
            match *h {
                H::Glyph { font, code, source, raise, word } => out.push((Leaf::Glyph { font, code, source, word }, x, y + raise)),
                H::Math(i) => out.push((Leaf::Math(i), x, y)),
                H::Boxed(i) => {
                    for &(l, lx, ly) in &self.boxes[i].leaves {
                        out.push((l, x + lx, y + ly));
                    }
                }
                H::Kern(_) | H::FontKern(_) => {}
            }
            x += self.dims(h).0;
        }
    }
}

/// A font declaration's effect on the style (`\bf`, `\itshape`, `\large`, …); `None` for
/// anything else.
fn declaration(name: &str, st: &mut Style) -> Option<()> {
    if let Some(i) = size_index(name) {
        st.size = i;
        return Some(());
    }
    match name {
        "bf" => *st = Style { tt: false, bold: true, shape: Shape::Up, size: st.size },
        "it" => *st = Style { tt: false, bold: false, shape: Shape::It, size: st.size },
        "sl" => *st = Style { tt: false, bold: false, shape: Shape::Sl, size: st.size },
        "sc" => *st = Style { tt: false, bold: false, shape: Shape::Sc, size: st.size },
        "rm" | "normalfont" => *st = Style { size: st.size, ..Style::normal() },
        "tt" => *st = Style { tt: true, bold: false, shape: Shape::Up, size: st.size },
        "bfseries" => st.bold = true,
        "mdseries" => st.bold = false,
        "itshape" => st.shape = Shape::It,
        "slshape" => st.shape = Shape::Sl,
        "scshape" => st.shape = Shape::Sc,
        "upshape" => st.shape = Shape::Up,
        "em" => st.shape = if st.shape == Shape::Up { Shape::It } else { Shape::Up },
        "rmfamily" => st.tt = false,
        "ttfamily" => st.tt = true,
        _ => return None,
    }
    Some(())
}

fn size_index(name: &str) -> Option<usize> {
    ["tiny", "scriptsize", "footnotesize", "small", "normalsize", "large", "Large", "LARGE", "huge", "Huge"]
        .iter()
        .position(|n| *n == name)
}

/// The text style commands, as their effect on the style.
fn text_style(name: &str) -> Option<fn(&mut Style)> {
    Some(match name {
        "textbf" => |s| s.bold = true,
        "textmd" => |s| s.bold = false,
        "textit" => |s| s.shape = Shape::It,
        "textsl" => |s| s.shape = Shape::Sl,
        "textsc" => |s| s.shape = Shape::Sc,
        "textup" => |s| s.shape = Shape::Up,
        "textrm" => |s| s.tt = false,
        "texttt" => |s| s.tt = true,
        "textnormal" => |s| *s = Style { size: s.size, ..Style::normal() },
        "emph" => |s| s.shape = if s.shape == Shape::Up { Shape::It } else { Shape::Up },
        _ => return None,
    })
}

fn set_parameter(p: &mut Params, name: &str, v: f64) -> Result<(), TsError> {
    match name {
        "exhyphenpenalty" => p.ex_hyphen_penalty = v as i32,
        "parskip" => p.parskip = v,
        "parindent" => p.parindent = v,
        "looseness" if v != 0.0 => return Err(refuse("\\looseness other than 0 is not supported")),
        "tolerance" => p.tolerance = v as i32,
        "pretolerance" => p.pretolerance = v as i32,
        "linepenalty" => p.line_penalty = v as i32,
        "adjdemerits" => p.adj_demerits = v as i32,
        "emergencystretch" => p.emergency_stretch = v,
        "baselineskip" => p.baselineskip = v,
        "lineskip" => p.lineskip = v,
        "lineskiplimit" => p.lineskiplimit = v,
        _ => {}
    }
    Ok(())
}

/// Sets the last line again at its natural width from where it starts: each piece after the
/// first follows the one before by its width and the natural width of the glue between.
fn natural_last_line(set: &mut paragraph::SetBox, items: &[PItem], m: &[Metrics]) {
    let Some(&last) = set.line_of.last() else { return };
    let first = set.line_of.iter().position(|&l| l == last).unwrap();
    let at = |k: usize| items.iter().position(|it| *it == PItem::Piece(k)).unwrap();
    for i in first + 1..set.at.len() {
        let (prev, px, _) = set.at[i - 1];
        let k = set.at[i].0;
        let glue: f64 = items[at(prev) + 1..at(k)].iter().map(|it| if let PItem::Glue { w, .. } = it { *w } else { 0.0 }).sum();
        set.at[i].1 = px + m[prev].w + glue;
    }
}

/// An interval of the source the tree is built from.
#[derive(Debug, Clone, Copy)]
struct Iv {
    s: u32,
    e: u32,
    kind: &'static str,
    rank: u8,
    formula: Option<usize>,
}

/// Typeset a `Tex` paragraph.
pub(crate) fn typeset(req: &TexRequest) -> Result<Typeset, TsError> {
    let src = req.source;
    if src.len() > crate::math::MAX_SOURCE_BYTES {
        return Err(TsError::new(ErrorKind::Limit, format!("input is {} bytes; the limit is {}", src.len(), crate::math::MAX_SOURCE_BYTES)));
    }
    let env = environment(req.environment)?;
    let mut last = None;
    for &m in req.markers {
        if m as usize > src.len() || !src.is_char_boundary(m as usize) {
            return Err(invalid(format!("marker {m} is not a character boundary of the {}-byte source", src.len())));
        }
        if last.is_some_and(|l| m < l) {
            return Err(invalid("markers are not sorted"));
        }
        last = Some(m);
    }
    let read = Prepared::new(src, req.markers);
    let spec = crate::spec::spec();
    let (root, origins) = mitex_parser::parse_limited(&read.text, spec.clone())
        .map_err(|l| crate::math::convert_error(crate::emitter::ConvertFailure::Limit(l)))?;
    let om = OffsetMap::new(&read.text, &root, &origins);
    let mut ctx = Ctx {
        read: &read,
        om: &om,
        markers: req.markers.iter().map(|&m| read.read(m)).collect(),
        formulas: vec![],
        boxes: vec![],
        cmds: vec![],
        pending_param: None,
        pending_kern: false,
        in_math: false,
        skip_next_space: true,
    };
    let mut c = Coll::new(Style::normal(), env.params);
    ctx.collect(&mut c, root.children_with_tokens().collect())?;
    ctx.keep_marked_space(&mut c, read.text.len() as u32);
    c.finish();
    if let Some((name, _)) = ctx.pending_param.take() {
        return Err(refuse(format!("\\{name} needs a value")));
    }
    if ctx.pending_kern {
        return Err(refuse("\\kern needs a length"));
    }
    let (hsize, pos) = env.sized.unwrap_or((LINE_WIDTH, Pos::Top));
    let (mut set, m) = ctx.set(&c, hsize, pos);
    if env.natural_last {
        natural_last_line(&mut set, &c.items, &m);
    }

    // where each top-level element goes: (element, x, y down from the top, line)
    let mut placed: Vec<(&H, f64, f64, usize)> = Vec::new();
    for (&(k, x, y), &line) in set.at.iter().zip(&set.line_of) {
        let mut cx = x;
        for h in &c.pieces[k] {
            placed.push((h, cx, y, line));
            cx += ctx.dims(h).0;
        }
    }
    // the box, its origin, and the y (down from the top) of the origin's line
    let (x0, width, height, depth, base) = match env.sized {
        Some(_) => (0.0, set.width, set.height, set.depth, set.height),
        None => {
            // each line's material from its first box or kern to its last, glue between
            // them included and none at its ends (an italic correction at the end is in, an
            // accent's mark over the next letter adds nothing): the width TeX gives that
            // material in an \hbox
            let mut lo = f64::INFINITY;
            let mut hi = f64::NEG_INFINITY;
            for (i, &(h, x, _, line)) in placed.iter().enumerate() {
                if i == 0 || placed[i - 1].3 != line {
                    lo = lo.min(x);
                }
                if placed.get(i + 1).is_none_or(|n| n.3 != line) {
                    hi = hi.max(x + ctx.dims(h).0);
                }
            }
            if !lo.is_finite() {
                (lo, hi) = (0.0, 0.0);
            }
            let first = set.lines.first().copied().unwrap_or((0.0, 0.0, 0.0));
            let last = set.lines.last().copied().unwrap_or((0.0, 0.0, 0.0));
            (lo, hi - lo, first.1, last.0 - first.0 + last.2, first.0)
        }
    };
    let mut ts = Typeset::new(width / EM, height / EM, depth / EM);

    // the tree: the paragraph, its text runs and words, the commands among them, and the
    // formulas with their math trees
    let orig = |p: u32| read.orig(p);
    let mut glyph_words: std::collections::BTreeMap<u32, (u32, u32)> = std::collections::BTreeMap::new();
    let mut all_leaves: Vec<(Leaf, f64, f64, usize)> = Vec::new();
    for &(h, x, y, line) in &placed {
        let mut leaves = Vec::new();
        ctx.place(std::slice::from_ref(h), x, -y, &mut leaves);
        for (l, lx, ly) in leaves {
            all_leaves.push((l, lx, ly, line));
        }
    }
    let formula_ranges: Vec<(u32, u32)> =
        ctx.formulas.iter().filter(|f| f.body.is_some()).map(|f| (orig(f.range.0), orig(f.range.1))).collect();
    for &(l, _, _, _) in &all_leaves {
        if let Leaf::Glyph { source, word, .. } = l {
            let s = (orig(source.0), orig(source.1));
            let e = glyph_words.entry(word).or_insert(s);
            *e = (e.0.min(s.0), e.1.max(s.1));
        }
    }
    let mut ivs: Vec<Iv> = vec![Iv { s: 0, e: src.len() as u32, kind: "TexParagraph", rank: 0, formula: None }];
    for (i, f) in ctx.formulas.iter().enumerate() {
        if f.body.is_some() {
            ivs.push(Iv { s: orig(f.range.0), e: orig(f.range.1), kind: "Formula", rank: 1, formula: Some(i) });
        }
    }
    // text runs: the stretches between formulas, from their first word to their last
    let mut bounds: Vec<u32> = vec![0];
    for &(s, e) in &formula_ranges {
        bounds.push(s);
        bounds.push(e);
    }
    bounds.push(src.len() as u32);
    for seg in bounds.chunks(2) {
        let (a, b) = (seg[0], seg[1]);
        let inside: Vec<&(u32, u32)> = glyph_words.values().filter(|w| w.0 >= a && w.1 <= b).collect();
        if let (Some(s), Some(e)) = (inside.iter().map(|w| w.0).min(), inside.iter().map(|w| w.1).max()) {
            ivs.push(Iv { s, e, kind: "TextRun", rank: 1, formula: None });
        }
    }
    for w in glyph_words.values() {
        ivs.push(Iv { s: w.0, e: w.1, kind: "Word", rank: 3, formula: None });
    }
    let crosses = |a: &Iv, b: &Iv| a.s < b.e && b.s < a.e && !(a.s <= b.s && b.e <= a.e) && !(b.s <= a.s && a.e <= b.e);
    let structural = ivs.clone();
    for &(s, e, kind) in &ctx.cmds {
        let iv = Iv { s: orig(s), e: orig(e), kind, rank: 2, formula: None };
        if !structural.iter().any(|o| crosses(o, &iv)) {
            ivs.push(iv);
        }
    }
    // laminar: sorted outer first, each under the innermost open interval holding it; one
    // that crosses an earlier one is left out
    let root = ivs.remove(0);
    ivs.sort_by(|a, b| (a.s, std::cmp::Reverse(a.e), a.rank).cmp(&(b.s, std::cmp::Reverse(b.e), b.rank)));
    ivs.dedup_by(|a, b| a.s == b.s && a.e == b.e && a.kind == b.kind);
    let mut kept: Vec<(Iv, usize)> = vec![(root, usize::MAX)];
    let mut stack: Vec<usize> = vec![0];
    for iv in ivs {
        let mut crossed = false;
        while let Some(&top) = stack.last() {
            let t = kept[top].0;
            if t.s <= iv.s && iv.e <= t.e {
                break;
            }
            if iv.s < t.e {
                crossed = true;
            }
            stack.pop();
        }
        if crossed || stack.is_empty() {
            // restore the stack's path to the root for the next interval
            if stack.is_empty() {
                stack.push(0);
            }
            continue;
        }
        let parent = *stack.last().unwrap();
        kept.push((iv, parent));
        stack.push(kept.len() - 1);
    }
    // pre-order, with each formula's math tree after its node
    let mut children: Vec<Vec<usize>> = vec![vec![]; kept.len()];
    for (i, (_, p)) in kept.iter().enumerate().skip(1) {
        children[*p].push(i);
    }
    let mut nodes: Vec<NodeOut> = Vec::new();
    let mut math_base: Vec<u32> = vec![NONE; ctx.formulas.len()];
    let mut text_nodes: Vec<(u32, u32, u32)> = Vec::new(); // (start, end, node) of the non-math nodes
    let mut order = vec![(0usize, NONE)];
    while let Some((k, parent)) = order.pop() {
        let (iv, _) = kept[k];
        let me = nodes.len() as u32;
        nodes.push(NodeOut { parent, start: iv.s, end: iv.e, kind: iv.kind });
        text_nodes.push((iv.s, iv.e, me));
        if let Some(fi) = iv.formula {
            let f = &ctx.formulas[fi];
            let body = f.body.unwrap();
            math_base[fi] = nodes.len() as u32;
            let base = nodes.len() as u32;
            for n in &f.ts.content.syntax {
                let parent = if n.parent == NONE { me } else { n.parent + base };
                let (s, e) = if n.start == NONE { (NONE, NONE) } else { (orig(body + n.start), orig(body + n.end)) };
                nodes.push(NodeOut { parent, start: s, end: e, kind: n.kind });
            }
        }
        for &ch in children[k].iter().rev() {
            order.push((ch, me));
        }
    }
    // the innermost text node holding a range
    let holder = |s: u32, e: u32| -> u32 {
        let mut best = 0u32;
        let mut best_len = u32::MAX;
        for &(ns, ne, n) in &text_nodes {
            if ns <= s && e <= ne && ne - ns <= best_len {
                // ties go to the deeper node, which comes later in pre-order
                best = n;
                best_len = ne - ns;
            }
        }
        best
    };

    // the items, line by line, each line left to right
    for &(l, x, y, line) in &all_leaves {
        let (ex, ey) = ((x - x0) / EM, (y + base) / EM);
        match l {
            Leaf::Glyph { font, code, source, .. } => {
                let path = tfm::outline(font.font.name, code).expect("every character of a bundled font has its outline");
                let k = pt(font.size) / EM;
                let s = (orig(source.0), orig(source.1));
                let node = holder(s.0, s.1);
                ts.push_text(font.font.name, &font.font.ps_name, code, path, [k, 0.0, 0.0, k, ex, ey], 0x0000_00ff, node, s, pt(font.width(code)) / EM, line as u32);
            }
            Leaf::Math(i) => {
                let f = &ctx.formulas[i];
                match f.body {
                    Some(body) => {
                        let mb = math_base[i];
                        ts.absorb(
                            &f.ts,
                            ex,
                            ey,
                            f.scale,
                            |n| if mb == NONE { NONE } else { n + mb },
                            |(s, e)| (orig(body + s), orig(body + e)),
                            line as u32,
                        );
                    }
                    None => {
                        let r = (orig(f.range.0), orig(f.range.1));
                        let node = holder(r.0, r.1);
                        ts.absorb(&f.ts, ex, ey, f.scale, |_| node, |_| r, line as u32);
                    }
                }
            }
        }
    }
    ts.content.syntax = nodes;
    Ok(ts)
}

/// A run of text in mathematics (`\text{…}`, `\mbox{…}`, `\textbf{…}`), set as LaTeX sets
/// it: amstext's `\hbox` in the text font at the math style's size, its characters,
/// ligatures, kerns and spaces from the font's TFM file (`tfm`), as a Tex paragraph sets
/// its text. Lengths in pt; each glyph's source is a range of the argument.
pub(crate) struct TextBox {
    pub w: f64,
    pub h: f64,
    pub d: f64,
    pub glyphs: Vec<TextGlyph>,
}

#[derive(Debug, Clone, Copy)]
pub(crate) struct TextGlyph {
    pub font: Sized,
    pub code: u8,
    pub source: (u32, u32),
    /// from the box's origin (its left end on its baseline), y up, in pt
    pub x: f64,
    pub y: f64,
    /// its width and the kern after it in its run (the distance to the next character's
    /// origin, as a shaped glyph's advance is), in pt
    pub advance: f64,
}

/// LaTeX's text sizes a math style sets `\text` at (amstext's `\textdef@`: the text size,
/// `\sf@size` and `\ssf@size` of the 10pt class), as indices of `SIZES`.
pub(crate) const TEXT_SIZE: usize = NORMAL;
pub(crate) const SCRIPT_SIZE: usize = 1;
pub(crate) const SCRIPTSCRIPT_SIZE: usize = 0;

/// `src` (a text command's argument, its braces included) set as a box by `command` (`text`,
/// `textbf`, `mbox`, …) at the text size `size` (an index of `SIZES`). Refused, for the
/// caller to set the run otherwise, when the run holds what this box does not set: a formula,
/// a symbol LaTeX takes from a math font, a paragraph box or an environment, a line break,
/// or a character outside the OT1 fonts.
pub(crate) fn text_box(command: &str, src: &str, size: usize) -> Result<TextBox, TsError> {
    // a paragraph box (`\parbox`, `minipage`) or an environment is the emitter's to set
    // (a conditional skips what the parser reads as text)
    if src.contains("\\parbox") || src.contains("\\begin") || src.contains("\\if") {
        return Err(refuse("a paragraph box in a run of text is set by the math layout"));
    }
    let mut style = Style { size, ..Style::normal() };
    match command {
        "text" | "mbox" | "hbox" => {}
        c => text_style(c).ok_or_else(|| refuse(format!("\\{c} is not a text command")))?(&mut style),
    }
    let read = Prepared::new(src, &[]);
    let spec = crate::spec::spec();
    let (root, origins) = mitex_parser::parse_limited(&read.text, spec.clone())
        .map_err(|l| crate::math::convert_error(crate::emitter::ConvertFailure::Limit(l)))?;
    let om = OffsetMap::new(&read.text, &root, &origins);
    let mut ctx = Ctx {
        read: &read,
        om: &om,
        markers: vec![],
        formulas: vec![],
        boxes: vec![],
        cmds: vec![],
        pending_param: None,
        pending_kern: false,
        in_math: true,
        skip_next_space: false,
    };
    // TeX's \hbox: its list from the start, a space at either end kept
    let mut c = Coll::new(style, Params::default());
    c.started = true;
    ctx.collect(&mut c, root.children_with_tokens().collect())?;
    c.close();
    if let Some((name, _)) = ctx.pending_param.take() {
        return Err(refuse(format!("\\{name} needs a value")));
    }
    if ctx.pending_kern {
        return Err(refuse("\\kern needs a length"));
    }
    if !ctx.formulas.is_empty() {
        return Err(refuse("a formula in a run of text is set by the math layout"));
    }
    let metrics = ctx.metrics(&c.pieces);
    let (mut x, mut h, mut d) = (0.0, 0.0f64, 0.0f64);
    let mut glyphs: Vec<TextGlyph> = Vec::new();
    for it in &c.items {
        match it {
            PItem::Piece(k) => {
                // each character at its place; a kern right after it is part of its advance
                let mut cx = x;
                let mut last: Option<usize> = None;
                for el in &c.pieces[*k] {
                    match *el {
                        H::Glyph { font, code, source, raise, .. } => {
                            let w = pt(font.width(code));
                            let source = (read.orig(source.0), read.orig(source.1));
                            glyphs.push(TextGlyph { font, code, source, x: cx, y: raise, advance: w });
                            last = Some(glyphs.len() - 1);
                        }
                        H::FontKern(k) => {
                            if let Some(g) = last.take() {
                                glyphs[g].advance += k;
                            }
                        }
                        H::Kern(_) => last = None,
                        H::Boxed(i) => {
                            last = None;
                            for &(l, lx, ly) in &ctx.boxes[i].leaves {
                                let Leaf::Glyph { font, code, source, .. } = l else {
                                    return Err(refuse("a formula in a run of text is set by the math layout"));
                                };
                                let source = (read.orig(source.0), read.orig(source.1));
                                glyphs.push(TextGlyph { font, code, source, x: cx + lx, y: ly, advance: pt(font.width(code)) });
                            }
                        }
                        H::Math(_) => return Err(refuse("a formula in a run of text is set by the math layout")),
                    }
                    cx += ctx.dims(el).0;
                }
                x += metrics[*k].w;
                h = h.max(metrics[*k].h);
                d = d.max(metrics[*k].d);
            }
            PItem::Glue { w, .. } => x += w,
            PItem::ExHyphen => {}
            PItem::Break { .. } => return Err(refuse("a line break in a run of text is set by the math layout")),
        }
    }
    Ok(TextBox { w: x, h, d, glyphs })
}
