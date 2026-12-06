//! S2 prototype of a TeX spacing model for the emitter (the "extended emitter").
//!
//! Typst and TeX disagree on inter-atom spacing in four systematic ways that the layout
//! comparison against real LaTeX exposed:
//!  1. explicit spacing (`\,` `\;` `\ ` `\quad`) disables Typst's automatic spacing, while TeX
//!     adds both;
//!  2. a few characters carry a different class (TeX mathcodes vs Unicode math classes):
//!     `?` `!` are Close in TeX, `|` `\|` are Ord (Typst treats them as fences and pairs them);
//!  3. TeX turns a binary operator into an ordinary atom at the start or end of a list and
//!     next to relations, opening delimiters and punctuation (TeXbook rules 5 and 6);
//!  4. TeX's generalized fractions are Inner atoms.
//! This pass walks the mitex syntax tree once, classifies every atom of every math list as
//! TeX would, and returns per-offset decisions the emitter applies: a class override for an
//! atom, or the total width (explicit + TeX's automatic spacing) of an explicit space.
use std::collections::HashMap;

use mitex_parser::syntax::{SyntaxElement as El, SyntaxKind as K, SyntaxNode};
use typst::utils::default_math_class;
use unicode_math_class::MathClass;

#[derive(Clone, Copy, PartialEq, Debug)]
pub enum TC {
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

#[derive(Default)]
pub struct Decisions {
    /// CST offset of an atom -> Typst class to force with `class(...)`.
    pub class: HashMap<u32, &'static str>,
    /// CST offset of an explicit space -> total width in em.
    pub space: HashMap<u32, f64>,
}

/// TeX inter-atom spacing in mu/18 em units (TeXbook p. 170); negative = only in
/// display/text style.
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
    // 0 none, 1 thin, 2 med, 3 thick; negative = (n) suppressed in script styles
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

/// TeX class of a character typed directly (plain TeX / LaTeX mathcodes; unicode-math
/// classes for non-ASCII input).
fn char_class(c: char) -> TC {
    match c {
        '=' | '<' | '>' | ':' => TC::Rel,
        '+' | '-' | '*' => TC::Bin,
        '(' | '[' => TC::Open,
        ')' | ']' | '!' | '?' => TC::Close,
        ',' | ';' => TC::Punct,
        c if c.is_ascii() => TC::Ord,
        c => from_unicode(c),
    }
}

const OPS: &[&str] = &[
    "sum", "prod", "coprod", "int", "iint", "iiint", "oint", "bigcup", "bigcap", "bigoplus",
    "bigotimes", "bigodot", "bigvee", "bigwedge", "bigsqcup", "biguplus", "lim", "liminf", "limsup",
    "sup", "inf", "max", "min", "sin", "cos", "tan", "cot", "sec", "csc", "sinh", "cosh", "tanh",
    "coth", "arcsin", "arccos", "arctan", "arg", "deg", "det", "dim", "exp", "gcd", "hom", "ker",
    "lg", "ln", "log", "Pr", "operatorname", "argmax", "argmin",
];
const ORD: &[&str] = &[
    "triangle", "|", "Vert", "vert", "backslash", "infty", "partial", "nabla", "ell", "hbar",
    "prime", "emptyset", "varnothing", "angle", "neg", "lnot", "forall", "exists", "top", "bot",
    "big", "Big", "bigg", "Bigg", "dots", "ldots", "cdots", "vdots", "ddots",
];
const OPEN: &[&str] = &["langle", "lfloor", "lceil", "{", "lbrace", "lvert", "lVert", "bigl", "Bigl", "biggl", "Biggl"];
const CLOSE: &[&str] = &["rangle", "rfloor", "rceil", "}", "rbrace", "rvert", "rVert", "bigr", "Bigr", "biggr", "Biggr"];
const INNER: &[&str] = &["frac", "dfrac", "tfrac", "cfrac", "binom", "dbinom", "tbinom", "genfrac"];
/// Explicit spaces: name -> width in em (`\ ` and `~` take the text font's interword space).
fn explicit_space(name: &str) -> Option<f64> {
    Some(match name {
        "," | "thinspace" => 3.0 / 18.0,
        ":" | ">" | "medspace" => 4.0 / 18.0,
        ";" | "thickspace" => 5.0 / 18.0,
        "!" | "negthinspace" => -3.0 / 18.0,
        "" | " " => 1.0 / 3.0,
        "quad" => 1.0,
        "qquad" => 2.0,
        _ => return None,
    })
}

/// Class TeX gives a command atom, and whether Typst would infer something else.
fn cmd_class(name: &str, emitted: Option<char>) -> TC {
    if OPS.contains(&name) {
        TC::Op
    } else if ORD.contains(&name) {
        TC::Ord
    } else if OPEN.contains(&name) {
        TC::Open
    } else if CLOSE.contains(&name) {
        TC::Close
    } else if INNER.contains(&name) {
        TC::Inner
    } else if let Some(c) = emitted {
        from_unicode(c)
    } else {
        TC::Ord
    }
}

/// What Typst would make of the atom by itself (before its own spacing logic).
#[derive(Clone, Copy, PartialEq)]
enum TyC {
    Equivalent,  // same spacing behaviour as TeX's class
    Differs,     // needs an override
}

struct Atom {
    key: u32,
    tc: TC,
    /// Typst's inferred class for overridable atoms (chars and symbol commands).
    typst: Option<TC>,
    fence: bool,
    vary: bool,
    space: Option<f64>,
}

pub fn analyze(root: &SyntaxNode, sym_char: &dyn Fn(&str) -> Option<char>) -> Decisions {
    let mut d = Decisions::default();
    list(root, false, &mut d, sym_char);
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

/// Collect the atoms of the math list formed by `node`'s children, recursing into nested
/// lists, then apply TeX's rules and record decisions.
fn list(node: &SyntaxNode, script: bool, d: &mut Decisions, sym_char: &dyn Fn(&str) -> Option<char>) {
    let mut atoms: Vec<Atom> = Vec::new();
    let mut seg_starts = vec![0usize];
    collect(node, script, &mut atoms, &mut seg_starts, d, sym_char);
    seg_starts.push(atoms.len());
    for w in seg_starts.windows(2) {
        apply(&mut atoms[w[0]..w[1]], script, d);
    }
}

fn collect(
    node: &SyntaxNode,
    script: bool,
    atoms: &mut Vec<Atom>,
    segs: &mut Vec<usize>,
    d: &mut Decisions,
    sym_char: &dyn Fn(&str) -> Option<char>,
) {
    for c in node.children_with_tokens() {
        let start: u32 = c.text_range().start().into();
        match c.kind() {
            K::TokenWhiteSpace | K::TokenLineBreak | K::TokenComment | K::ItemBlockComment => {}
            K::TokenAmpersand | K::ItemNewLine => segs.push(atoms.len()),
            // \left / \right delimiters and environment heads are not atoms of the list
            K::ClauseLR | K::ItemBegin | K::ItemEnd => {}
            K::ItemText => {
                if let El::Node(n) = &c {
                    collect(n, script, atoms, segs, d, sym_char);
                }
            }
            K::TokenWord => {
                let t = c.as_token().unwrap();
                for (o, ch) in t.text().char_indices() {
                    atoms.push(Atom { key: start + o as u32, tc: char_class(ch), typst: Some(from_unicode(ch)), fence: matches!(default_math_class(ch), Some(MathClass::Fence)), vary: matches!(default_math_class(if ch == '-' { '\u{2212}' } else { ch }), Some(MathClass::Vary)), space: None });
                }
            }
            K::TokenComma | K::TokenSemicolon => atoms.push(Atom { key: start, tc: TC::Punct, typst: None, fence: false, vary: false, space: None }),
            K::TokenLParen | K::TokenLBracket => atoms.push(Atom { key: start, tc: TC::Open, typst: None, fence: false, vary: false, space: None }),
            K::TokenRParen | K::TokenRBracket => atoms.push(Atom { key: start, tc: TC::Close, typst: None, fence: false, vary: false, space: None }),
            K::TokenTilde => atoms.push(Atom { key: start, tc: TC::Ord, typst: None, fence: false, vary: false, space: Some(1.0 / 3.0) }),
            K::TokenCommandSym => {
                let name = c.as_token().unwrap().text().trim_start_matches('\\').to_string();
                if let Some(w) = explicit_space(&name) {
                    atoms.push(Atom { key: start, tc: TC::Ord, typst: None, fence: false, vary: false, space: Some(w) });
                } else {
                    let ch = sym_char(&name);
                    let fence = ch.map(|x| matches!(default_math_class(x), Some(MathClass::Fence))).unwrap_or(false);
                    atoms.push(Atom { key: start, tc: cmd_class(&name, ch), typst: ch.map(from_unicode), fence, vary: false, space: None });
                }
            }
            K::ItemCmd => {
                let n = c.as_node().unwrap();
                let name = cmd_name(n).unwrap_or_default();
                let has_args = n.children().any(|x| x.kind() == K::ClauseArgument);
                if let Some(w) = explicit_space(&name).filter(|_| !has_args) {
                    atoms.push(Atom { key: start, tc: TC::Ord, typst: None, fence: false, vary: false, space: Some(w) });
                } else {
                    let ch = if has_args { None } else { sym_char(&name) };
                    let fence = ch.map(|x| matches!(default_math_class(x), Some(MathClass::Fence))).unwrap_or(false);
                    atoms.push(Atom { key: start, tc: cmd_class(&name, ch), typst: if has_args { None } else { ch.map(from_unicode) }, fence, vary: false, space: None });
                }
                for a in n.children().filter(|x| x.kind() == K::ClauseArgument) {
                    list(&a, script, d, sym_char);
                }
            }
            K::ItemAttachComponent => {
                // base atoms belong to this list (mitex groups a preceding text run into the
                // base); scripts are their own lists in script style
                let n = c.as_node().unwrap();
                let mut seen_script = false;
                for part in n.children_with_tokens() {
                    match part.kind() {
                        K::TokenCaret | K::TokenUnderscore => seen_script = true,
                        K::ClauseArgument if !seen_script => {
                            collect(part.as_node().unwrap(), script, atoms, segs, d, sym_char)
                        }
                        K::ClauseArgument => list(part.as_node().unwrap(), true, d, sym_char),
                        K::TokenWord if seen_script => {}
                        _ if !seen_script => {}
                        _ => {}
                    }
                }
                // a scripted atom keeps its class; scripts never become fences
                if let Some(last) = atoms.last_mut() {
                    last.fence = false;
                }
            }
            K::ItemLR => {
                atoms.push(Atom { key: start, tc: TC::Inner, typst: None, fence: false, vary: false, space: None });
                list(c.as_node().unwrap(), script, d, sym_char);
            }
            K::ItemCurly => {
                atoms.push(Atom { key: start, tc: TC::Ord, typst: None, fence: false, vary: false, space: None });
                list(c.as_node().unwrap(), script, d, sym_char);
            }
            K::ItemEnv => {
                atoms.push(Atom { key: start, tc: TC::Inner, typst: None, fence: false, vary: false, space: None });
                list(c.as_node().unwrap(), script, d, sym_char);
            }
            _ => {
                if let El::Node(n) = &c {
                    atoms.push(Atom { key: start, tc: TC::Ord, typst: None, fence: false, vary: false, space: None });
                    list(n, script, d, sym_char);
                }
            }
        }
    }
}

fn apply(atoms: &mut [Atom], script: bool, d: &mut Decisions) {
    use TC::*;
    if std::env::var("S2_DEBUG").is_ok() {
        eprintln!("list script={} {:?}", script, atoms.iter().map(|a| (a.key, a.tc, a.space)).collect::<Vec<_>>());
    }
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
        } else if ty == Bin {
            let prev = if k > 0 { Some(atoms[idx[k - 1]].tc) } else { None };
            // Typst: a Vary char (+, -) is binary only after an ordinary-like atom; a
            // Binary char always is.
            let typst_bin = !a.vary || matches!(prev, Some(Ord) | Some(Close) | Some(Inner));
            let tex_bin = a.tc == Bin;
            tex_bin != typst_bin || (!tex_bin && a.tc != Ord)
        } else {
            ty != a.tc && !(a.tc == Inner && ty == Ord)
        };
        if differs {
            d.class.insert(a.key, a.tc.typst_name());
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
            (Some(l), Some(r)) => tex_space(l, r, script),
            _ => 0.0,
        };
        for (n, j) in (run_start..k).enumerate() {
            let w = atoms[j].space.unwrap() + if n == 0 { auto } else { 0.0 };
            d.space.insert(atoms[j].key, w);
        }
    }
    let _ = TyC::Equivalent;
    let _ = TyC::Differs;
}
