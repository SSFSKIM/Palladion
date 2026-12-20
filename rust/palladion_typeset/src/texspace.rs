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
use std::collections::{HashMap, HashSet};

use mitex_parser::spec::{ArgPattern, ArgShape};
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
    /// The style's size against the text size (cmr7 and cmr5 against cmr10; Palladion
    /// Math's script scale-downs): a length of the text font in em of the style's size is
    /// its em at the text size divided by this.
    fn size(self) -> f64 {
        match self {
            Style::D | Style::T => 1.0,
            Style::S => 0.7,
            Style::SS => 0.5,
        }
    }
}

/// A TeX length as `\kern` and `\mkern` read it from the text after them (The TeXbook,
/// chapter 24): signs, a decimal number (`.` or `,` its point), optional spaces, a unit
/// (`mu` for `\mkern`, else TeX's units with em and ex of cmr10), and the one optional
/// space after a unit, which in the source is a run of white space. The value, in points
/// (mu for `mu`), the bytes read, and whether the unit is the font's (em, ex).
pub(crate) fn scan_length(s: &str, mu: bool) -> Option<(f64, usize, bool)> {
    let b = s.as_bytes();
    let space = |i: usize| i < b.len() && b[i].is_ascii_whitespace();
    let mut i = 0;
    let mut neg = false;
    loop {
        while space(i) {
            i += 1;
        }
        match b.get(i) {
            Some(b'+') => i += 1,
            Some(b'-') => {
                neg = !neg;
                i += 1
            }
            _ => break,
        }
    }
    let n0 = i;
    while i < b.len() && (b[i].is_ascii_digit() || matches!(b[i], b'.' | b',')) {
        i += 1;
    }
    let num = s[n0..i].replace(',', ".");
    if !num.bytes().any(|c| c.is_ascii_digit()) {
        return None;
    }
    let v: f64 = num.parse().ok()?;
    while space(i) {
        i += 1;
    }
    let unit = s.get(i..i + 2)?.to_ascii_lowercase();
    let per = if mu {
        if unit != "mu" {
            return None;
        }
        1.0
    } else {
        crate::textmode::dimen_pt(&format!("1{unit}"))?
    };
    i += 2;
    while space(i) {
        i += 1;
    }
    Some((if neg { -v } else { v } * per, i, matches!(unit.as_str(), "em" | "ex")))
}

/// The text after `el` that a command may read as its value: the white space, words and
/// commas that follow it (into a run of text), as one string and the offset it starts at.
fn text_after(el: &El) -> (String, u32) {
    let start: u32 = el.text_range().end().into();
    let mut s = String::new();
    let mut sib = el.next_sibling_or_token();
    'outer: while let Some(e) = sib {
        let mut last = false;
        let leaves: Vec<mitex_parser::syntax::SyntaxToken> = match &e {
            El::Token(t) => vec![t.clone()],
            El::Node(n) if n.kind() == K::ItemText => n.descendants_with_tokens().filter_map(|x| x.into_token()).collect(),
            // a run of text that is a script's nucleus (`\kern1em b^2`): its base, then stop
            El::Node(n) if n.kind() == K::ItemAttachComponent => {
                last = true;
                match n.first_child().filter(|a| a.kind() == K::ClauseArgument) {
                    Some(a) => a.descendants_with_tokens().filter_map(|x| x.into_token()).collect(),
                    None => break,
                }
            }
            El::Node(_) => break,
        };
        for t in leaves {
            if !matches!(t.kind(), K::TokenWhiteSpace | K::TokenLineBreak | K::TokenWord | K::TokenComma) {
                break 'outer;
            }
            s.push_str(t.text());
        }
        if last {
            break;
        }
        sib = e.next_sibling_or_token();
    }
    (s, start)
}

/// amsmath's `\\[len]` or `\\*[len]` after a row break: the range of the `*` and the
/// brackets, and the length in em (NaN when the brackets hold no length the library reads);
/// None when neither follows. amsmath reads them only right after the command
/// (`\new@ifnextchar`): after a space a bracket is the next row's text, as LaTeX draws it.
fn row_skip(el: &El) -> Option<((u32, u32), f64)> {
    let mut sib = el.next_sibling_or_token();
    let mut from = None;
    let mut inner = String::new();
    let mut open = false;
    while let Some(e) = sib {
        let at: u32 = e.text_range().start().into();
        match e.kind() {
            K::TokenAsterisk if !open && from.is_none() => from = Some(at),
            K::ItemBracket if !open => {
                let t = e.as_node()?.text().to_string();
                inner = t.trim_start_matches('[').trim_end_matches(']').to_string();
                return Some(((from.unwrap_or(at), e.text_range().end().into()), length_em(&inner)));
            }
            K::TokenLBracket if !open => {
                from.get_or_insert(at);
                open = true;
            }
            K::TokenRBracket if open => return Some(((from?, e.text_range().end().into()), length_em(&inner))),
            _ if open => inner.push_str(&e.to_string()),
            _ => break,
        }
        sib = e.next_sibling_or_token();
    }
    // `\\*` alone: the star is read, no skip
    from.filter(|_| !open).map(|a| ((a, a + 1), 0.0))
}

/// A node's children that are neither trivia nor its own braces.
fn solid(n: &SyntaxNode) -> Vec<El> {
    n.children_with_tokens()
        .filter(|c| !c.kind().is_trivia() && !matches!(c.kind(), K::TokenLBrace | K::TokenRBrace))
        .collect()
}

/// A node's children that emit something: [`solid`] without the argumentless commands
/// the specification writes as nothing (`\relax`, `\mathstrut`).
fn atoms_of(n: &SyntaxNode) -> Vec<El> {
    solid(n).into_iter().filter(|c| !silent(c)).collect()
}

/// Whether an item is an argumentless command the specification writes as nothing.
fn silent(el: &El) -> bool {
    let name = match el {
        El::Token(t) if t.kind() == K::TokenCommandSym => t.text().trim_start_matches('\\').to_string(),
        El::Node(n) if n.kind() == K::ItemCmd && !n.children().any(|x| x.kind() == K::ClauseArgument) => cmd_name(n).unwrap_or_default(),
        _ => return false,
    };
    crate::spec::spec().get_cmd(&name).is_some_and(|c| {
        c.alias.as_deref() == Some("") && matches!(c.args, ArgShape::Right { pattern: ArgPattern::None })
    })
}

/// Whether a script's base argument is a braced group that TeX sets as one box
/// ([`boxed_group`]).
fn boxed_nucleus(base: &SyntaxNode, sym_char: &dyn Fn(&str) -> Option<char>) -> bool {
    let [El::Node(g)] = &solid(base)[..] else { return false };
    g.kind() == K::ItemCurly && boxed_group(g, sym_char)
}

/// Whether a math group `{…}` is a box in TeX: a group becomes an ordinary atom whose
/// nucleus is its list (The TeXbook, ch. 17), which TeX sets as one box, unless the list
/// is a lone ordinary atom without scripts, which TeX unpacks (§1186). So a group that is
/// not empty and not that (through groups that hold only a group) is one box.
fn boxed_group(g: &SyntaxNode, sym_char: &dyn Fn(&str) -> Option<char>) -> bool {
    let mut inner = atoms_of(g);
    while let [El::Node(n)] = &inner[..] {
        match n.kind() {
            K::ItemCurly => inner = atoms_of(&n.clone()),
            K::ItemCmd => match arg_shape(&cmd_name(n).unwrap_or_default()) {
                // a style or colour declaration and the list it holds (`{\displaystyle =b}`):
                // a list that is not a lone atom
                // (unless what it holds is a lone large operator, which a box would set at
                // its text size: [`lone_large_operator`])
                Some(ArgShape::Right { pattern: ArgPattern::Greedy } | ArgShape::InfixGreedy) => return !lone_large_operator(g, sym_char),
                // a postfix command (`\limits`) keeps the class of the atom before it
                Some(ArgShape::Left1) if lone_large_operator(g, sym_char) => return false,
                Some(ArgShape::Left1) => {
                    let Some(a) = n.children().find(|x| x.kind() == K::ClauseArgument) else { break };
                    inner = atoms_of(&a);
                }
                _ => break,
            },
            _ => break,
        }
    }
    match &inner[..] {
        [] => false,
        [one] => {
            let chars: Vec<char> = one.to_string().chars().filter(|c| !c.is_whitespace()).collect();
            match one.kind() {
                K::TokenWord | K::ItemText => chars.len() != 1 || char_class(chars[0]) != TC::Ord,
                K::ItemCmd => {
                    let Some(n) = one.as_node() else { return false };
                    let has_args = n.children().any(|x| x.kind() == K::ClauseArgument);
                    let name = cmd_name(n).unwrap_or_default();
                    // a decorated relation (`\overset{A}{=}`)
                    if relation_base(n, &name, sym_char) {
                        return true;
                    }
                    cmd_class(&name, if has_args { None } else { sym_char(&name) }) != TC::Ord
                }
                K::ItemAttachComponent => true,
                K::TokenCommandSym => {
                    let name = one.to_string().trim_start_matches('\\').to_string();
                    cmd_class(&name, sym_char(&name)) != TC::Ord
                }
                // Inner atoms: `\left…\right`, a delimited matrix
                K::ItemLR => true,
                K::ItemEnv => one.as_node().is_some_and(|n| delimited_env(&env_name(n))),
                _ => one.as_token().is_some(),
            }
        }
        _ => true,
    }
}

/// Whether a group in a math list is a bare group that TeX sets as one box
/// ([`boxed_group`]). The braces that are all of an argument are the argument's (a
/// command's `\frac{a}{b}`, a nucleus's, which [`boxed_nucleus`] decides, a script's
/// `x^{2}`); a group among other items of an argument (a greedy one, `\displaystyle a{=}b`,
/// or a nucleus with the run before it) is bare. A group holding a row or column break is
/// a matrix cell's (`x{\\}x`), which the emitter sets otherwise.
fn bare_group(g: &SyntaxNode, sym_char: &dyn Fn(&str) -> Option<char>) -> bool {
    if let Some(p) = g.parent() {
        match p.kind() {
            K::ItemAttachComponent => return false,
            K::ClauseArgument => {
                let owner = p.parent();
                let list = match owner.as_ref().map(|o| (o.kind(), o)) {
                    // a greedy command's argument and an infix command's sides are lists
                    // (`\displaystyle{=}`, `{=}\over 2`); its other arguments are not
                    Some((K::ItemCmd, o)) => {
                        let name = cmd_name(o).unwrap_or_default();
                        matches!(arg_shape(&name), Some(ArgShape::InfixGreedy | ArgShape::Right { pattern: ArgPattern::Greedy }))
                    }
                    // a nucleus with the run before it (`2{,}5^2`)
                    _ => p.children_with_tokens().filter(|c| !c.kind().is_trivia()).count() > 1,
                };
                if !list {
                    return false;
                }
            }
            _ => {}
        }
    }
    // (the parser counts a row break as trivia)
    let breaks = g.children_with_tokens().any(|c| matches!(c.kind(), K::ItemNewLine | K::TokenAmpersand));
    !breaks && !lone_large_operator(g, sym_char) && boxed_group(g, sym_char)
}

/// Whether a group holds only a large operator's symbol (`{\sum}`, `{\int\limits}`).
/// Typst's `class` on a lone item reclasses the item itself rather than boxing it, and a
/// symbol that is no longer a large operator is not set at its display size; left in the
/// list, it keeps that size and is spaced as an operator (TeX: an ordinary box).
fn lone_large_operator(g: &SyntaxNode, sym_char: &dyn Fn(&str) -> Option<char>) -> bool {
    let mut inner = atoms_of(g);
    while let [El::Node(n)] = &inner[..] {
        match n.kind() {
            K::ItemCurly => inner = atoms_of(&n.clone()),
            // a postfix command (`\limits`) holds the atom before it, a declaration
            // (`\displaystyle`) the list after it
            K::ItemCmd
                if matches!(
                    arg_shape(&cmd_name(n).unwrap_or_default()),
                    Some(ArgShape::Left1 | ArgShape::Right { pattern: ArgPattern::Greedy })
                ) =>
            {
                let Some(a) = n.children().find(|x| x.kind() == K::ClauseArgument) else { break };
                inner = atoms_of(&a);
            }
            _ => break,
        }
    }
    let name = match &inner[..] {
        [El::Token(t)] if t.kind() == K::TokenCommandSym => t.text().trim_start_matches('\\').to_string(),
        [El::Node(n)] if n.kind() == K::ItemCmd && !n.children().any(|x| x.kind() == K::ClauseArgument) => cmd_name(n).unwrap_or_default(),
        _ => return false,
    };
    let ch = sym_char(&name);
    ch.is_some() && cmd_class(&name, ch) == TC::Op
}

/// How mitex's specification reads a command's arguments.
fn arg_shape(name: &str) -> Option<ArgShape> {
    crate::spec::spec().get_cmd(name).map(|c| c.args.clone())
}

fn length_em(s: &str) -> f64 {
    crate::textmode::dimen_pt(s.trim()).map_or(f64::NAN, |pt| pt / 10.0)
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
    /// Source ranges a command reads as its value and that are not atoms: a `\kern` or
    /// `\mkern` length (with the one optional space TeX reads after it), and the `*` and
    /// `[len]` after a `\\`.
    pub consumed: Vec<(u32, u32)>,
    /// CST offset of a `\\` -> the extra skip `[len]` puts below its row, in em; NaN when
    /// the brackets hold no length the library reads.
    pub rowskip: HashMap<u32, f64>,
    /// CST offset of a `\kern` -> its length in points and whether its unit is the font's
    /// (em, ex), for text mode.
    pub kern: HashMap<u32, (f64, bool)>,
    /// CST offsets of braced groups that are a script's nucleus and are one box in TeX:
    /// not a lone ordinary atom (TeX unpacks only that, §1186).
    pub boxed_nucleus: HashSet<u32>,
    /// CST offsets of math groups that are not a command's argument, a script or a
    /// nucleus (those have their own rules) and are one box in TeX ([`boxed_group`]): an
    /// ordinary atom to their neighbours whatever their atoms' classes (`1{,}000`,
    /// `4{:}58`, `a{=}b`).
    pub boxed_group: HashSet<u32>,
    /// CST offsets of relations that carry a script: TeX sets it to their right (it gives
    /// limits only to `\mathop` atoms), where Typst would set it above.
    pub script_rel: HashSet<u32>,
}

impl Decisions {
    /// Whether the source at `off` is read as a command's value (`consumed`), and the end
    /// of the range holding it.
    pub(crate) fn consumed_at(&self, off: u32) -> Option<u32> {
        // the ranges are disjoint and kept in order (`consume`)
        let i = self.consumed.partition_point(|&(a, _)| a <= off);
        self.consumed[..i].last().filter(|&&(_, b)| off < b).map(|&(_, b)| b)
    }

    fn consume(&mut self, range: (u32, u32)) {
        let i = self.consumed.partition_point(|&(a, _)| a < range.0);
        self.consumed.insert(i, range);
    }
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
/// The style of an argument TeX sets as a script of the command: the labels of an
/// extensible arrow and the upper or lower argument of `\overset`, `\underset` and
/// `\stackrel`, limits of a `\mathop` (rule 18; amsmath's `\ext@arrow` uses `\scriptstyle`
/// only to measure the arrow), and a radical's index (`\root` sets it in
/// `\scriptscriptstyle`). None for the others, which take `arg_style`.
fn label_style(name: &str, k: usize, n: usize, style: Style) -> Option<Style> {
    match name {
        _ if crate::emitter::x_arrow(name).is_some() => Some(style.sup()),
        "overset" | "underset" | "stackrel" if k == 0 && n == 2 => Some(style.sup()),
        "sqrt" if k == 0 && n == 2 => Some(Style::SS),
        _ => None,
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
        // mitex sets \mathrel's argument in Typst's relation class
        "mathrel" => return TC::Rel,
        // braket.sty: \bra, \ket, \braket are \mathinner; \Bra, \Ket, \Braket are
        // \left…\right groups, so Inner as well.
        "bra" | "ket" | "braket" | "Bra" | "Ket" | "Braket" => return TC::Inner,
        // the class commands, and the relations amsmath and LaTeX build (`\stackrel` is
        // `\mathrel`, amsmath's extensible arrows too)
        "mathord" => return TC::Ord,
        "mathop" => return TC::Op,
        "mathbin" => return TC::Bin,
        "stackrel" => return TC::Rel,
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

/// The decisions for a list that starts in `style`: display for a MathTex body (Manim sets
/// it in `align*`), text for a Tex paragraph's `$…$`.
pub(crate) fn analyze_in(root: &SyntaxNode, style: Style, sym_char: &dyn Fn(&str) -> Option<char>) -> Decisions {
    let mut d = Decisions::default();
    list_in(root, style, true, &mut d, sym_char);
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
        // read as a command's value (a kern's length, a row's skip): not an atom
        if d.consumed_at(start).is_some_and(|end| u32::from(c.text_range().end()) <= end) {
            continue;
        }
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
                if let Some((range, em)) = row_skip(&c) {
                    d.consume(range);
                    d.rowskip.insert(start, em);
                }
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
                    if d.consumed_at(start + o as u32).is_some() {
                        continue;
                    }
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
                if !has_args && matches!(name.as_str(), "kern" | "mkern") {
                    // a kern: an explicit space of the length that follows (the emitter
                    // refuses a kern with none it reads). \kern's em and pt are the text
                    // font's at every style; \mkern's mu the style's.
                    let (text, at) = text_after(&c);
                    if let Some((v, used, relative)) = scan_length(&text, name == "mkern") {
                        d.consume((at, at + used as u32));
                        let w = if name == "mkern" { v / 18.0 * style.mu() } else { v / 10.0 / style.size() };
                        if name == "kern" {
                            d.kern.insert(start, (v, relative));
                        }
                        atoms.push(Atom::space(start, w, None));
                    }
                    continue;
                }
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
                    let args: Vec<_> = n.children().filter(|x| x.kind() == K::ClauseArgument).collect();
                    for (k, a) in args.iter().enumerate() {
                        if !raw_argument(&name, k) {
                            list(a, label_style(&name, k, args.len(), style).unwrap_or_else(|| arg_style(&name, style)), d, sym_char);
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
                                if boxed_nucleus(p, sym_char) {
                                    if let Some(g) = p.children().find(|g| g.kind() == K::ItemCurly) {
                                        d.boxed_nucleus.insert(g.text_range().start().into());
                                    }
                                }
                                let from = atoms.len();
                                collect(p, style, atoms, segs, cols, d, sym_char);
                                // the script's nucleus: the base's last atom
                                if let Some(a) = atoms[from..].iter().rev().find(|a| a.space.is_none()) {
                                    if a.tc == TC::Rel {
                                        d.script_rel.insert(a.key);
                                    }
                                }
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
                    if bare_group(n, sym_char) {
                        d.boxed_group.insert(start);
                    }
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
