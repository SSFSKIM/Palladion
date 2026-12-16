//! TeX's spacing model for the emitter (S2 3.2, extended by the closed list of S2 3.5).
//!
//! Typst and TeX disagree on inter-atom spacing in systematic ways that S2's layout
//! comparison against real LaTeX exposed:
//!  1. explicit spacing (`\,` `\;` `\ ` `\quad`) disables Typst's automatic spacing,
//!     while TeX adds both;
//!  2. characters and commands carry different classes (TeX's mathcodes and symbol
//!     declarations against Unicode's math classes): `?` `!` are Close in TeX, `|` `\|`
//!     ordinary (Typst treats them as fences and pairs them);
//!  3. TeX turns a binary operator into an ordinary atom at the start or end of a list
//!     and next to relations, opening delimiters and punctuation (TeXbook rules 5 and 6);
//!  4. amsmath pads `\iff`, `\implies` and `\impliedby` with `\;` on both sides;
//!  5. `\left…\right` and the delimited matrices are Inner atoms, while LaTeX's
//!     `\frac` and `\binom` are ordinary (LaTeX wraps them in braces; measured with
//!     `latex`, see the crate's README).
//! This pass walks the mitex syntax tree once, classifies every atom of every math list
//! as TeX would, and returns per-offset decisions the emitter applies: a class override
//! for an atom, the total width (explicit + TeX's automatic spacing) of an explicit
//! space, or the space Typst omits next to an Inner atom.
use std::collections::HashMap;

use mitex_parser::syntax::{SyntaxElement as El, SyntaxKind as K, SyntaxNode};
use typst::utils::default_math_class;
use unicode_math_class::MathClass;

use crate::dots_table::{DOTS_B, DOTS_I};
use crate::texclass_table::{CHARS, COMMANDS};

/// TeX's atom classes.
#[derive(Clone, Copy, PartialEq, Debug)]
pub(crate) enum TC {
    Ord,
    Op,
    Bin,
    Rel,
    Open,
    Close,
    Punct,
    Inner,
}

impl TC {
    fn typst_name(self) -> &'static str {
        match self {
            TC::Ord | TC::Inner => "normal",
            TC::Op => "large",
            TC::Bin => "binary",
            TC::Rel => "relation",
            TC::Open => "opening",
            TC::Close => "closing",
            TC::Punct => "punctuation",
        }
    }
}

/// TeX's styles (cramping aside): display, text, script, scriptscript.
#[derive(Clone, Copy, PartialEq, Debug)]
pub(crate) enum Style {
    D,
    T,
    S,
    SS,
}

impl Style {
    fn script(self) -> bool {
        matches!(self, Style::S | Style::SS)
    }
    /// The style of a script of a nucleus in this style (TeXbook, Appendix G rule 18).
    fn sup(self) -> Style {
        if self.script() { Style::SS } else { Style::S }
    }
    /// The style of a fraction's numerator and denominator (rule 15b).
    fn frac(self) -> Style {
        match self {
            Style::D => Style::T,
            Style::T => Style::S,
            _ => Style::SS,
        }
    }
    /// The math unit's scale, in ems of the style's own size: 1/18 of the quad of the
    /// symbol font of the size (The TeXbook, ch. 18), cmsy7's 1.170641 of its 7 pt and
    /// cmsy5's 1.472241 of its 5 pt (`tftopl`). The vendored layout scales Typst's class
    /// spacing the same way (`mu_scale`).
    pub(crate) fn mu(self) -> f64 {
        match self {
            Style::D | Style::T => 1.0,
            Style::S => 1.170641,
            Style::SS => 1.472241,
        }
    }
}

#[derive(Default)]
pub(crate) struct Decisions {
    /// CST offset of an atom -> Typst class to force with `class(...)`.
    pub class: HashMap<u32, &'static str>,
    /// CST offset of an explicit space -> total width in em.
    pub space: HashMap<u32, f64>,
    /// CST offset of an atom with explicit spaces of its own on either side (amsmath's
    /// `\iff`, the `\dots` family) -> their total widths in em, before and after.
    pub pad: HashMap<u32, (Option<f64>, Option<f64>)>,
    /// CST offset of an atom -> the space to put before it, where TeX spaces an Inner
    /// atom from its neighbour and Typst, which has no Inner class, would not.
    pub gap: HashMap<u32, f64>,
    /// CST offset of an alignment point that starts the second column of a pair in an
    /// aligned body -> the space TeX puts between that column's `{}` and its first atom, in
    /// em. The emitter writes it after the point: Typst would otherwise move the first
    /// atom's own space before the point, and space it from the column before.
    pub glue: HashMap<u32, f64>,
    /// CST offset of an ellipsis command -> how LaTeX composes it.
    pub dots: HashMap<u32, Dots>,
    /// CST offset of a command in a script style -> the style, for what the emitter writes
    /// in math units or per size (long arrows' `\joinrel`, operator names); of an
    /// environment outside display style -> the style (the emitter sets it in display).
    pub style: HashMap<u32, Style>,
}

/// An ellipsis as LaTeX composes it: `\mathinner` of three punctuation dots (plain.tex's
/// `\cdots`, LaTeX's `\mathellipsis`; fontmath.ltx), a thin space after each of the first
/// two (TeX's Punct-Punct space, none in script styles), and the explicit spaces amsmath's
/// `\dots` family adds around it (amsmath.sty, `\mdots@@`, `\extrap@`, `\dotsi`).
#[derive(Clone, Copy, Debug, PartialEq)]
pub(crate) struct Dots {
    /// `\cdotp` (cmsy '001, U+00B7, the glyph of `\cdot`) or `\ldotp` (cmmi '072, the period).
    pub dot: char,
    /// The space after each of the first two dots, in em.
    pub inner: f64,
}

/// The token after a command, as amsmath's `\dots` looks at it (`\FN@`: spaces skipped).
enum Next {
    Char(char),
    Cmd(String),
    Dollar,
    Other,
}

fn next_token(c: &El) -> Next {
    let mut sib = c.next_sibling_or_token();
    while let Some(e) = sib {
        if !matches!(e.kind(), K::TokenWhiteSpace | K::TokenLineBreak | K::TokenComment | K::ItemBlockComment) {
            let first = match &e {
                El::Token(t) => Some(t.clone()),
                El::Node(n) => n
                    .descendants_with_tokens()
                    .filter_map(|x| x.into_token())
                    .find(|t| !matches!(t.kind(), K::TokenWhiteSpace | K::TokenLineBreak | K::TokenComment)),
            };
            let Some(t) = first else { return Next::Other };
            // amsmath looks through \boldsymbol to its argument's first token
            // (\boldsymboldots@)
            if t.text().trim_end() == "\\boldsymbol" {
                if let El::Node(n) = &e {
                    let inner = n
                        .children()
                        .filter(|x| x.kind() == K::ClauseArgument)
                        .flat_map(|a| a.descendants_with_tokens().filter_map(|x| x.into_token()).collect::<Vec<_>>())
                        .find(|t| !matches!(t.kind(), K::TokenWhiteSpace | K::TokenLineBreak | K::TokenComment | K::TokenLBrace));
                    if let Some(t) = inner {
                        return token_next(&t);
                    }
                }
                return Next::Other;
            }
            return token_next(&t);
        }
        sib = e.next_sibling_or_token();
    }
    Next::Other
}

fn token_next(t: &mitex_parser::syntax::SyntaxToken) -> Next {
    match t.kind() {
        K::TokenCommandSym | K::ClauseCommandName => Next::Cmd(t.text().trim_start_matches('\\').trim_end().to_string()),
        K::TokenDollar => Next::Dollar,
        K::TokenLBrace => Next::Other,
        _ => t.text().chars().next().map(Next::Char).unwrap_or(Next::Other),
    }
}

/// The ellipsis LaTeX makes of `name` before `next` (amsmath's definitions), with the
/// explicit spaces before (`\dotsi`'s `\!`) and after it (amsmath's `\,`), in em.
fn dots(name: &str, next: &Next, style: Style) -> Option<(Dots, f64, f64)> {
    const THIN: f64 = 3.0 / 18.0;
    const CDOTP: char = '\u{B7}';
    const LDOTP: char = '.';
    // \extra@: a right delimiter or the end of the formula follows
    let extra = match next {
        Next::Char(')' | ']') | Next::Dollar => true,
        Next::Cmd(c) => matches!(
            c.as_str(),
            "rbrack" | "}" | "rbrace" | "rangle" | "rceil" | "rfloor" | "rgroup" | "rmoustache" | "right"
                | "bigr" | "biggr" | "Bigr" | "Biggr"
        ),
        _ => false,
    };
    let punct = matches!(next, Next::Char(',' | ';' | '.'));
    let mu = style.mu();
    let make = |dot, before: f64, after: bool| {
        (Dots { dot, inner: if style.script() { 0.0 } else { THIN } }, before * mu, if after { THIN * mu } else { 0.0 })
    };
    Some(match name {
        "ldots" | "mathellipsis" => make(LDOTP, 0.0, false),
        // amsmath: \cdots is \extrap@\@cdots, and \dotsb and \dotsm are \cdots
        "cdots" | "dotsb" | "dotsm" => make(CDOTP, 0.0, punct || extra),
        "dotsi" => make(CDOTP, -THIN, false),
        "dotso" => make(LDOTP, 0.0, punct || extra),
        "dotsc" => make(LDOTP, 0.0, matches!(next, Next::Char(';' | '.')) || extra),
        // amsmath's \mdots@@: `,` gives \dotsc; `\not` and \keybin@'s characters give
        // \dotsb@; a command as amsmath judges its meaning (generated: DOTS_B, DOTS_I);
        // anything else \dotso
        "dots" => match next {
            Next::Char(',') => make(LDOTP, 0.0, false),
            Next::Char('+' | '=' | '<' | '>' | '-' | '*' | ':') => make(CDOTP, 0.0, false),
            Next::Cmd(c) if c == "not" || DOTS_B.binary_search(&c.as_str()).is_ok() => make(CDOTP, 0.0, false),
            Next::Cmd(c) if DOTS_I.binary_search(&c.as_str()).is_ok() => make(CDOTP, -THIN, false),
            _ => make(LDOTP, 0.0, extra),
        },
        _ => return None,
    })
}

/// TeX inter-atom spacing in em (TeXbook p. 170).
fn tex_space(l: TC, r: TC, script: bool) -> f64 {
    use TC::*;
    let idx = |c: TC| match c {
        Ord => 0,
        Op => 1,
        Bin => 2,
        Rel => 3,
        Open => 4,
        Close => 5,
        Punct => 6,
        Inner => 7,
    };
    // 0 none, 1 thin, 2 med, 3 thick; negative = suppressed in script styles
    const T: [[i8; 8]; 8] = [
        [0, 1, -2, -3, 0, 0, 0, -1],
        [1, 1, 0, -3, 0, 0, 0, -1],
        [-2, -2, 0, 0, -2, 0, 0, -2],
        [-3, -3, 0, 0, -3, 0, 0, -3],
        [0, 0, 0, 0, 0, 0, 0, 0],
        [0, 1, -2, -3, 0, 0, 0, -1],
        [-1, -1, 0, -1, -1, -1, -1, -1],
        [-1, 1, -2, -3, -1, 0, -1, -1],
    ];
    let v = T[idx(l)][idx(r)];
    if v < 0 && script {
        return 0.0;
    }
    match v.abs() {
        1 => 3.0 / 18.0,
        2 => 4.0 / 18.0,
        3 => 5.0 / 18.0,
        _ => 0.0,
    }
}

fn from_unicode(c: char) -> TC {
    let c = if c == '-' { '\u{2212}' } else { c }; // Typst sets a hyphen in math as a minus
    match default_math_class(c) {
        Some(MathClass::Large) => TC::Op,
        Some(MathClass::Binary) | Some(MathClass::Vary) => TC::Bin,
        Some(MathClass::Relation) => TC::Rel,
        Some(MathClass::Opening) => TC::Open,
        Some(MathClass::Closing) => TC::Close,
        Some(MathClass::Punctuation) => TC::Punct,
        _ => TC::Ord,
    }
}

/// TeX class of a character typed directly: its LaTeX mathcode, or Unicode's math
/// class for characters LaTeX gives no mathcode (non-ASCII input).
fn char_class(c: char) -> TC {
    match CHARS.binary_search_by(|(k, _)| k.cmp(&c)) {
        Ok(i) => CHARS[i].1,
        Err(_) if c.is_ascii() => TC::Ord,
        Err(_) => from_unicode(c),
    }
}

/// LaTeX's named operators (`\mathop` in `\operator@font`), which no symbol table lists.
const OPERATORS: &[&str] = &[
    "lim", "liminf", "limsup", "sup", "inf", "max", "min", "sin", "cos", "tan", "cot", "sec",
    "csc", "sinh", "cosh", "tanh", "coth", "arcsin", "arccos", "arctan", "arg", "deg", "det",
    "dim", "exp", "gcd", "hom", "ker", "lg", "ln", "log", "Pr", "operatorname", "argmax", "argmin",
];
/// Explicit spaces: name -> width in em (`\ ` and `~` take the text font's interword space).
fn explicit_space(name: &str, style: Style) -> Option<f64> {
    // math-unit skips (\thinmuskip and kin) scale with the style's quad; the others are
    // lengths of the text font
    let mu = style.mu();
    Some(match name {
        "," | "thinspace" => 3.0 / 18.0 * mu,
        ":" | ">" | "medspace" => 4.0 / 18.0 * mu,
        ";" | "thickspace" => 5.0 / 18.0 * mu,
        "!" | "negthinspace" => -3.0 / 18.0 * mu,
        "" | " " => 1.0 / 3.0,
        "quad" => 1.0,
        "qquad" => 2.0,
        _ => return None,
    })
}
/// The style of a command's arguments: a fraction's (rule 15b; amsmath's `\dfrac` and
/// `\dbinom` are display fractions, `\tfrac` and `\tbinom` text ones, `\cfrac` sets its
/// parts in display style); the style a style command selects for what follows it (mitex
/// gives `\scriptstyle` and its kin the rest of the group as their argument); others keep
/// the style.
fn arg_style(name: &str, style: Style) -> Style {
    match name {
        "frac" | "binom" | "genfrac" | "over" | "choose" => style.frac(),
        "dfrac" | "dbinom" => Style::T,
        "tfrac" | "tbinom" => Style::S,
        "cfrac" | "displaystyle" => Style::D,
        "textstyle" => Style::T,
        "scriptstyle" => Style::S,
        "scriptscriptstyle" => Style::SS,
        _ => style,
    }
}
/// amsmath's relations padded with `\;` on both sides.
pub(crate) fn padded_relation(name: &str) -> bool {
    matches!(name, "iff" | "implies" | "impliedby")
}
/// Environments amsmath wraps in `\left…\right` (Inner atoms); the others are ordinary.
fn delimited_env(name: &str) -> bool {
    matches!(
        name.trim(),
        "pmatrix" | "bmatrix" | "Bmatrix" | "vmatrix" | "Vmatrix" | "cases" | "dcases" | "rcases"
            | "pmatrix*" | "bmatrix*" | "Bmatrix*" | "vmatrix*" | "Vmatrix*"
    )
}

/// amsmath's sized delimiters.
pub(crate) fn big_delimiter(name: &str) -> bool {
    matches!(
        name,
        "big" | "Big" | "bigg" | "Bigg" | "bigl" | "Bigl" | "biggl" | "Biggl" | "bigr" | "Bigr"
            | "biggr" | "Biggr" | "bigm" | "Bigm" | "biggm" | "Biggm"
    )
}

/// Arguments the emitted Typst reads as source text (a length, a label), not as a math
/// list: a decision there would wrap their characters (`\hspace{-.2em}`, `\mathscr{-A}`).
fn raw_argument(name: &str, index: usize) -> bool {
    index == 0 && matches!(name.trim_end_matches('*'), "hspace" | "vspace" | "raisebox" | "cite" | "ref" | "mathscr")
}

/// Whether `\overset` or `\underset` decorates a single relation (amsmath's `\binrel@` makes
/// the whole a relation): the glue after an aligned column's `{}` then puts it where the
/// column's other relations are (`&= …` beside `&\overset{A}{\le} …`). Other bases keep the
/// fallback class.
fn relation_base(n: &SyntaxNode, name: &str, sym_char: &dyn Fn(&str) -> Option<char>) -> bool {
    if !matches!(name, "overset" | "underset") {
        return false;
    }
    let Some(arg) = n.children().filter(|x| x.kind() == K::ClauseArgument).nth(1) else { return false };
    let parts = |n: &SyntaxNode| -> Vec<El> {
        n.children_with_tokens()
            .filter(|c| !matches!(c.kind(), K::TokenWhiteSpace | K::TokenLineBreak | K::TokenComment | K::TokenLBrace | K::TokenRBrace))
            .collect()
    };
    // the argument's own braces may be a group node; a group inside them is an ordinary atom
    let mut inner = parts(&arg);
    if let [El::Node(g)] = inner.as_slice() {
        if g.kind() == K::ItemCurly {
            inner = parts(&g.clone());
        }
    }
    // (the parser gives a braced run of characters a text node of its own)
    if let [El::Node(t)] = inner.as_slice() {
        if t.kind() == K::ItemText {
            inner = parts(&t.clone());
        }
    }
    let tc = match inner.as_slice() {
        [El::Token(t)] if t.kind() == K::TokenWord && t.text().chars().count() == 1 => char_class(t.text().chars().next().unwrap()),
        [El::Token(t)] if t.kind() == K::TokenCommandSym => {
            let c = t.text().trim_start_matches('\\');
            cmd_class(c, sym_char(c))
        }
        [El::Node(c)] if c.kind() == K::ItemCmd && !c.children().any(|x| x.kind() == K::ClauseArgument) => {
            let c = cmd_name(c).unwrap_or_default();
            cmd_class(&c, sym_char(&c))
        }
        _ => return false,
    };
    tc == TC::Rel
}

/// The class TeX gives a command atom.
fn cmd_class(name: &str, emitted: Option<char>) -> TC {
    match name {
        // amsmath's \big etc. are braced (ordinary); the l/r/m forms set their class.
        "big" | "Big" | "bigg" | "Bigg" => return TC::Ord,
        "bigl" | "Bigl" | "biggl" | "Biggl" => return TC::Open,
        "bigr" | "Bigr" | "biggr" | "Biggr" => return TC::Close,
        "bigm" | "Bigm" | "biggm" | "Biggm" => return TC::Rel,
        // braket.sty: \bra, \ket, \braket are \mathinner; \Bra, \Ket, \Braket are
        // \left…\right groups, so Inner as well.
        "bra" | "ket" | "braket" | "Bra" | "Ket" | "Braket" => return TC::Inner,
        // the class commands, and the relations amsmath and LaTeX build (`\stackrel` is
        // `\mathrel`, amsmath's extensible arrows too)
        "mathord" => return TC::Ord,
        "mathop" => return TC::Op,
        "mathbin" => return TC::Bin,
        "mathrel" | "stackrel" => return TC::Rel,
        "mathopen" => return TC::Open,
        "mathclose" => return TC::Close,
        "mathpunct" => return TC::Punct,
        _ if crate::spec::X_ARROWS.contains(&name) => return TC::Rel,
        _ => {}
    }
    if OPERATORS.contains(&name) {
        return TC::Op;
    }
    if let Ok(i) = COMMANDS.binary_search_by(|(k, _)| (*k).cmp(name)) {
        return COMMANDS[i].1;
    }
    emitted.map(from_unicode).unwrap_or(TC::Ord)
}

#[derive(Clone, Copy, PartialEq)]
enum Pad {
    Before(u32),
    After(u32),
}

struct Atom {
    key: u32,
    tc: TC,
    /// Typst's inferred class for overridable atoms (chars and symbol commands).
    typst: Option<TC>,
    fence: bool,
    vary: bool,
    space: Option<f64>,
    /// For the padding spaces of a padded relation: which side of which relation.
    pad: Option<Pad>,
    /// An Inner atom emitted as Typst's `lr`, which Typst spaces as an opening delimiter
    /// on its left and a closing one on its right.
    lr: bool,
    /// The empty ordinary atom amsmath's aligned family puts at the start of every second
    /// column (`$\displaystyle{{}##}$`): classified and spaced against, never emitted.
    virt: bool,
}

impl Atom {
    fn plain(key: u32, tc: TC) -> Self {
        Atom { key, tc, typst: None, fence: false, vary: false, space: None, pad: None, lr: false, virt: false }
    }
    fn space(key: u32, w: f64, pad: Option<Pad>) -> Self {
        Atom { key, tc: TC::Ord, typst: None, fence: false, vary: false, space: Some(w), pad, lr: false, virt: false }
    }
    fn lr(key: u32) -> Self {
        Atom { lr: true, ..Atom::plain(key, TC::Inner) }
    }
}

pub(crate) fn analyze(root: &SyntaxNode, sym_char: &dyn Fn(&str) -> Option<char>) -> Decisions {
    let mut d = Decisions::default();
    // Manim sets a MathTex body in `align*`
    list_in(root, Style::D, true, &mut d, sym_char);
    d
}

fn cmd_name(n: &SyntaxNode) -> Option<String> {
    n.children_with_tokens()
        .find(|c| c.kind() == K::ClauseCommandName)
        .map(|c| match c {
            El::Node(x) => x.text().to_string(),
            El::Token(t) => t.text().to_string(),
        })
        .map(|s| s.trim_start_matches('\\').trim_end().to_string())
}

fn env_name(n: &SyntaxNode) -> String {
    n.children()
        .find(|c| c.kind() == K::ItemBegin)
        .and_then(|b| {
            b.children_with_tokens()
                .find(|t| t.kind() == K::TokenCommandSym)
                .and_then(|t| t.as_token().map(|t| t.text().to_string()))
        })
        .unwrap_or_default()
}

/// amsmath's aligned family, whose every second column starts with `{}` (amsmath.sty's
/// preambles: `$\m@th\displaystyle{{}##}$`).
fn aligned_env(name: &str) -> bool {
    matches!(name.trim(), "align" | "align*" | "aligned" | "alignedat" | "split")
}

/// Where a list's rows and cells are: whether it is an aligned body, and the column of the
/// current row (0 the first).
struct Cols {
    aligned: bool,
    col: usize,
}

/// Collect the atoms of the math list formed by `node`'s children, recursing into nested
/// lists, then apply TeX's rules and record decisions.
fn list(node: &SyntaxNode, style: Style, d: &mut Decisions, sym_char: &dyn Fn(&str) -> Option<char>) {
    list_in(node, style, false, d, sym_char)
}

/// [`list`], for a list that is an aligned body (`aligned_env`) when `aligned`.
fn list_in(node: &SyntaxNode, style: Style, aligned: bool, d: &mut Decisions, sym_char: &dyn Fn(&str) -> Option<char>) {
    let mut atoms: Vec<Atom> = Vec::new();
    let mut seg_starts = vec![0usize];
    let mut cols = Cols { aligned, col: 0 };
    collect(node, style, &mut atoms, &mut seg_starts, &mut cols, d, sym_char);
    seg_starts.push(atoms.len());
    for w in seg_starts.windows(2) {
        apply(&mut atoms[w[0]..w[1]], style, d);
    }
}

/// A command's atom, with the explicit spaces it carries before and after (`pad`).
fn push_command(
    atoms: &mut Vec<Atom>,
    start: u32,
    name: &str,
    has_args: bool,
    pad: (f64, f64),
    style: Style,
    sym_char: &dyn Fn(&str) -> Option<char>,
) {
    if let Some(w) = explicit_space(name, style).filter(|_| !has_args) {
        atoms.push(Atom::space(start, w, None));
        return;
    }
    let ch = if has_args { None } else { sym_char(name) };
    let fence = ch.map(|x| matches!(default_math_class(x), Some(MathClass::Fence))).unwrap_or(false);
    let (before, after) = if !has_args && padded_relation(name) {
        (5.0 / 18.0 * style.mu(), 5.0 / 18.0 * style.mu())
    } else if !has_args && name == "bmod" {
        // amsmath: \nonscript\mskip-\medmuskip\mkern5mu\mathbin{mod}\penalty900
        // \mkern5mu\nonscript\mskip-\medmuskip (\nonscript drops the skip in scripts)
        let w = if style.script() { 5.0 } else { 1.0 } / 18.0 * style.mu();
        (w, w)
    } else {
        pad
    };
    if before != 0.0 {
        atoms.push(Atom::space(start, before, Some(Pad::Before(start))));
    }
    atoms.push(Atom {
        key: start,
        tc: cmd_class(name, ch),
        // the emitter sets \bmod in the binary class, so where TeX's rule 5 makes it
        // ordinary (after another binary atom) the class is overridden
        typst: if !has_args && name == "bmod" { Some(TC::Bin) } else { ch.map(from_unicode) },
        fence,
        // `\pm` and `\mp` are Vary in Typst, as typed signs are
        vary: ch.is_some_and(|x| matches!(default_math_class(x), Some(MathClass::Vary))),
        space: None,
        pad: None,
        // braket's sized \Bra, \Ket and \Braket are emitted as `lr`
        lr: matches!(name, "Bra" | "Ket" | "Braket"),
        virt: false,
    });
    if after != 0.0 {
        atoms.push(Atom::space(start, after, Some(Pad::After(start))));
    }
}

fn collect(
    node: &SyntaxNode,
    style: Style,
    atoms: &mut Vec<Atom>,
    segs: &mut Vec<usize>,
    cols: &mut Cols,
    d: &mut Decisions,
    sym_char: &dyn Fn(&str) -> Option<char>,
) {
    for c in node.children_with_tokens() {
        let start: u32 = c.text_range().start().into();
        match c.kind() {
            K::TokenWhiteSpace | K::TokenLineBreak | K::TokenComment | K::ItemBlockComment => {}
            K::TokenAmpersand => {
                segs.push(atoms.len());
                cols.col += 1;
                // an aligned body's second column of a pair starts with `{}`, so a binary
                // atom first in it stays binary (rule 5) and a relation is spaced from it
                if cols.aligned && cols.col % 2 == 1 {
                    atoms.push(Atom { virt: true, ..Atom::plain(start, TC::Ord) });
                }
            }
            K::ItemNewLine => {
                segs.push(atoms.len());
                cols.col = 0;
            }
            // \left / \right delimiters and environment heads are not atoms of the list
            K::ClauseLR | K::ItemBegin | K::ItemEnd => {}
            K::ItemText => {
                if let El::Node(n) = &c {
                    collect(n, style, atoms, segs, cols, d, sym_char);
                }
            }
            K::TokenWord => {
                let Some(t) = c.as_token() else { continue };
                for (o, ch) in t.text().char_indices() {
                    let minus = if ch == '-' { '\u{2212}' } else { ch };
                    atoms.push(Atom {
                        key: start + o as u32,
                        tc: char_class(ch),
                        typst: Some(from_unicode(ch)),
                        fence: matches!(default_math_class(ch), Some(MathClass::Fence)),
                        vary: matches!(default_math_class(minus), Some(MathClass::Vary)),
                        space: None,
                        pad: None,
                        lr: false,
                        virt: false,
                    });
                }
            }
            K::TokenComma | K::TokenSemicolon => atoms.push(Atom::plain(start, TC::Punct)),
            // characters the parser gives tokens of their own, ordinary in TeX (mathcodes)
            // and in Typst (the emitter escapes them)
            K::TokenSlash | K::TokenDitto | K::TokenAtSign => atoms.push(Atom::plain(start, TC::Ord)),
            // fontmath.ltx: `*` is cmsy's '003, the asterisk operator the emitter sets
            K::TokenAsterisk => atoms.push(Atom { typst: Some(from_unicode('\u{2217}')), ..Atom::plain(start, TC::Bin) }),
            K::TokenLParen | K::TokenLBracket => atoms.push(Atom::plain(start, TC::Open)),
            K::TokenRParen | K::TokenRBracket => atoms.push(Atom::plain(start, TC::Close)),
            K::TokenTilde => atoms.push(Atom::space(start, 1.0 / 3.0, None)),
            K::TokenCommandSym => {
                let Some(t) = c.as_token() else { continue };
                let name = t.text().trim_start_matches('\\').to_string();
                let mut pad = (0.0, 0.0);
                if let Some((x, before, after)) = dots(&name, &next_token(&c), style) {
                    d.dots.insert(start, x);
                    pad = (before, after);
                }
                if style.script() {
                    d.style.insert(start, style);
                }
                push_command(atoms, start, &name, false, pad, style, sym_char);
            }
            K::ItemCmd => {
                let Some(n) = c.as_node() else { continue };
                let name = cmd_name(n).unwrap_or_default();
                let has_args = n.children().any(|x| x.kind() == K::ClauseArgument);
                let mut pad = (0.0, 0.0);
                if !has_args {
                    if let Some((x, before, after)) = dots(&name, &next_token(&c), style) {
                        d.dots.insert(start, x);
                        pad = (before, after);
                    }
                }
                if style.script() {
                    d.style.insert(start, style);
                }
                push_command(atoms, start, &name, has_args, pad, style, sym_char);
                if relation_base(n, &name, sym_char) {
                    if let Some(a) = atoms.iter_mut().rev().find(|a| a.key == start && a.space.is_none()) {
                        a.tc = TC::Rel;
                    }
                }
                // The argument of the \big family is the delimiter itself, which must keep
                // the class Typst scales; every other argument is a list of its own. (A style
                // command after other atoms, `a=\scriptstyle b`, is residue: TeX spaces the
                // atom after it in the new style, here the command is one ordinary atom of
                // the outer list.)
                if !big_delimiter(&name) {
                    let inner = arg_style(&name, style);
                    for (i, a) in n.children().filter(|x| x.kind() == K::ClauseArgument).enumerate() {
                        if !raw_argument(&name, i) {
                            list(&a, inner, d, sym_char);
                        }
                    }
                }
            }
            K::ItemAttachComponent => {
                // base atoms belong to this list (mitex groups a preceding text run into the
                // base); scripts are their own lists in script style
                let Some(n) = c.as_node() else { continue };
                let mut seen_script = false;
                for part in n.children_with_tokens() {
                    match part.kind() {
                        K::TokenCaret | K::TokenUnderscore => seen_script = true,
                        // a braced script is an ItemCurly of its own, not an argument
                        K::ItemCurly if seen_script => {
                            if let Some(p) = part.as_node() {
                                list(p, style.sup(), d, sym_char);
                            }
                        }
                        K::ClauseArgument => {
                            let Some(p) = part.as_node() else { continue };
                            if seen_script {
                                list(p, style.sup(), d, sym_char);
                            } else {
                                collect(p, style, atoms, segs, cols, d, sym_char);
                            }
                        }
                        _ => {}
                    }
                }
            }
            K::ItemLR => {
                atoms.push(Atom::lr(start));
                if let Some(n) = c.as_node() {
                    list(n, style, d, sym_char);
                }
            }
            K::ItemCurly => {
                atoms.push(Atom::plain(start, TC::Ord));
                if let Some(n) = c.as_node() {
                    list(n, style, d, sym_char);
                }
            }
            K::ItemEnv => {
                let Some(n) = c.as_node() else { continue };
                // amsmath's delimited matrices and cases are emitted as `lr`
                atoms.push(if delimited_env(&env_name(n)) { Atom::lr(start) } else { Atom::plain(start, TC::Ord) });
                // amsmath's environments set their cells in \hbox{$…$} with an explicit
                // style (text, display for the aligned family, script for smallmatrix),
                // whatever the context. Typst sets a matrix's cells one style below the
                // matrix's, so outside display style the emitter sets the environment in
                // display style (its record here); the cells are analysed in their own style.
                let name = env_name(n);
                let cells = match name.trim().trim_end_matches('*') {
                    "aligned" | "alignedat" | "gathered" | "split" => Style::D,
                    "smallmatrix" => Style::S,
                    _ => Style::T,
                };
                if style != Style::D && cells != Style::S {
                    d.style.insert(start, style);
                }
                list_in(n, cells, aligned_env(&name), d, sym_char);
            }
            _ => {
                if let El::Node(n) = &c {
                    atoms.push(Atom::plain(start, TC::Ord));
                    list(n, style, d, sym_char);
                }
            }
        }
    }
}

fn apply(atoms: &mut [Atom], style: Style, d: &mut Decisions) {
    let script = style.script();
    use TC::*;
    // indices of real atoms (not spaces)
    let idx: Vec<usize> = (0..atoms.len()).filter(|&i| atoms[i].space.is_none()).collect();
    // TeX rules 5 and 6: Bin -> Ord
    for (k, &i) in idx.iter().enumerate() {
        if atoms[i].tc != Bin {
            continue;
        }
        let prev = if k > 0 { Some(atoms[idx[k - 1]].tc) } else { None };
        let next = idx.get(k + 1).map(|&j| atoms[j].tc);
        if matches!(prev, None | Some(Bin) | Some(Op) | Some(Rel) | Some(Open) | Some(Punct))
            || matches!(next, None | Some(Rel) | Some(Close) | Some(Punct))
        {
            atoms[i].tc = Ord;
        }
    }
    // class overrides where Typst's own class would space differently
    for (k, &i) in idx.iter().enumerate() {
        let a = &atoms[i];
        let Some(ty) = a.typst else { continue };
        let differs = if a.fence {
            true // Typst pairs fences into lr(); TeX treats them as ordinary atoms
        } else if a.vary && (k == 0 || atoms[idx[k - 1]].virt) {
            // A Vary char (+, -) first in its segment: what Typst sees before it is not in
            // this list (a row's strut, the column before an alignment point), so TeX's
            // class is always explicit.
            true
        } else if ty == Bin {
            let prev = if k > 0 { Some(atoms[idx[k - 1]].tc) } else { None };
            // Typst: a Vary char (+, -) is binary only right after an ordinary-like atom
            // (an explicit space between them leaves it unary); a Binary char always is.
            let spaced = i > 0 && atoms[i - 1].space.is_some();
            let typst_bin = !a.vary || (!spaced && matches!(prev, Some(Ord) | Some(Close) | Some(Inner)));
            let tex_bin = a.tc == Bin;
            tex_bin != typst_bin || (!tex_bin && a.tc != Ord)
        } else {
            ty != a.tc && !(a.tc == Inner && ty == Ord)
        };
        if differs {
            d.class.insert(a.key, a.tc.typst_name());
        }
    }
    // The second column of a pair: the space after its `{}` is written after the
    // alignment point (none when an explicit space comes first: it carries the space).
    // Where texspace finds no space there, nothing is written and Typst spaces the atom
    // itself, so a command whose class is not known here (`\overset{!}{=}`) keeps it.
    if atoms.first().is_some_and(|a| a.virt) {
        let glue = match idx.get(1) {
            Some(&j) if j == 1 => tex_space(Ord, atoms[j].tc, script) * style.mu(),
            _ => 0.0,
        };
        if glue != 0.0 {
            d.glue.insert(atoms[0].key, glue);
        }
    }
    // Inner atoms: Typst sees them as ordinary, so where TeX spaces an Inner atom from
    // a neighbour that it would not space from an ordinary one, the space is explicit.
    let ord = |c: TC| if c == Inner { Ord } else { c };
    for w in idx.windows(2) {
        let (l, r) = (atoms[w[0]].tc, atoms[w[1]].tc);
        if w[1] != w[0] + 1 || (l != Inner && r != Inner) || atoms[w[0]].virt {
            continue; // explicit spaces between them already carry TeX's spacing, as the glue after a `{}` does
        }
        let tex = tex_space(l, r, script);
        // Typst puts no space between a large operator and an opening delimiter, which is
        // how it sees an `lr`; TeX spaces Op and Inner thinly (Appendix G's table)
        let typst = if l == Op && atoms[w[1]].lr { 0.0 } else { tex_space(ord(l), ord(r), script) };
        if tex != typst {
            d.gap.insert(atoms[w[1]].key, tex * style.mu());
        }
    }
    // explicit spaces: explicit width + TeX's automatic spacing between the neighbours
    let mut k = 0;
    while k < atoms.len() {
        if atoms[k].space.is_none() {
            k += 1;
            continue;
        }
        let run_start = k;
        while k < atoms.len() && atoms[k].space.is_some() {
            k += 1;
        }
        let prev = (0..run_start).rev().find(|&j| atoms[j].space.is_none()).map(|j| atoms[j].tc);
        let next = (k..atoms.len()).find(|&j| atoms[j].space.is_none()).map(|j| atoms[j].tc);
        let auto = match (prev, next) {
            (Some(l), Some(r)) => tex_space(l, r, script) * style.mu(),
            _ => 0.0,
        };
        for (n, j) in (run_start..k).enumerate() {
            let w = atoms[j].space.unwrap_or(0.0) + if n == 0 { auto } else { 0.0 };
            match atoms[j].pad {
                Some(Pad::Before(key)) => d.pad.entry(key).or_default().0 = Some(w),
                Some(Pad::After(key)) => d.pad.entry(key).or_default().1 = Some(w),
                None => {
                    d.space.insert(atoms[j].key, w);
                }
            }
        }
    }
}
